#include "usb.h"
#include "uart.h"
#include "ccu.h"
#include "ports.h"
#include "board.h"  // BOARD-SPECIFIC: VBUS regulator of the host ports
#include "system.h"
#include "mmu.h"

/*
 * This uses tinyusb in an especially hacky way. Tinyusb only supports one
 * host controller, and the codebase is not easy to fix regarding that. The
 * host stack has been described as "under rework" for years, so that is not
 * likely to get fixed anytime soon.
 *
 * As a workaround, this implementation uses some preprocessor trickery to
 * compile (almost) the entire tinyusb library once for each host
 * controller, each time redefining its function names with a different
 * prefix (usb#_). Is this hacky? Yes. Is it worse than having to fix the
 * host stack code? No.
 */

#include <tusb.h>

bool usb1_tusb_init(void);
bool usb2_tusb_init(void);
bool usb3_tusb_init(void);

void usb1_diskio_init(void);
void usb2_diskio_init(void);
void usb3_diskio_init(void);

tusb_error_t usb1_tuh_hid_keyboard_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb2_tuh_hid_keyboard_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb3_tuh_hid_keyboard_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb1_tuh_hid_mouse_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb2_tuh_hid_mouse_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb3_tuh_hid_mouse_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb1_tuh_hid_generic_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb2_tuh_hid_generic_get_report(uint8_t dev_addr, void * p_report);
tusb_error_t usb3_tuh_hid_generic_get_report(uint8_t dev_addr, void * p_report);
int usb1_tuh_hid_generic_get_report_size(uint8_t dev_addr);
int usb2_tuh_hid_generic_get_report_size(uint8_t dev_addr);
int usb3_tuh_hid_generic_get_report_size(uint8_t dev_addr);
bool usb1_tuh_hidh_interface_set_report(uint8_t dev_addr, uint8_t data);
bool usb2_tuh_hidh_interface_set_report(uint8_t dev_addr, uint8_t data);
bool usb3_tuh_hidh_interface_set_report(uint8_t dev_addr, uint8_t data);

void usb1_tusb_task(void);
void usb2_tusb_task(void);
void usb3_tusb_task(void);

// Module base address of each host port, indexed by port number - 1. The H3
// modules are uniformly spaced, the H616's (0x05200000, 0x05310000,
// 0x05311000) are not, so the H3 formula "USB0_BASE + n * 0x1000" must not
// be used; a table serves both SoCs.
static const uint32_t usb_port_base[3] = { USB1_BASE, USB2_BASE, USB3_BASE };

/*
 * HcControl.InterruptRouting (bit 8) tags the HC as owned by "SMM" software:
 * while it is set the core ignores HCD writes to HcControl, HcCommandStatus
 * and the HcInterrupt* registers, so an init that does not take ownership
 * leaves the controller in USBReset - no SOFs (HcFmNumber frozen), no
 * interrupts, no TD completion, and enumeration stalls. The H616's firmware
 * leaves IR set (HcControl read 0x101 after the init writes, and
 * HcInterruptEnable stayed 0). Ask for ownership like Linux's ohci_init():
 * HcCommandStatus bit 3 = OwnershipChangeRequest is one of the few writes the
 * core accepts while IR is set, and the H616 core has no OwnershipChange
 * interrupt-enable bit (HcInterruptEnable 30:7 is reserved), so poll.
 * Nothing acknowledges the request when no SMM is running, and a software
 * reset keeps IR while a hardware reset clears HcControl (manual 9.5.5.2 /
 * 9.5.5.3) - hence the module reset fallback (bgr_reset_bit, 0 = none).
 */
static void usb_ohci_take_ownership(uint32_t module_base, uint32_t bgr_reset_bit)
{
  volatile uint32_t *hcontrol = (volatile uint32_t *)(module_base + 0x404);
  volatile uint32_t *hcommand = (volatile uint32_t *)(module_base + 0x408);

  if ((*hcontrol & BIT(8)) == 0)
    return;

  *hcommand = BIT(3);			// OwnershipChangeRequest
  for (int i = 0; i < 30 && (*hcontrol & BIT(8)); i++)
    udelay(1000);

#ifdef AWBM_PLATFORM_h616
  if (bgr_reset_bit && (*hcontrol & BIT(8))) {
    USB_BGR_REG &= ~bgr_reset_bit;	// hard reset, clears HcControl
    udelay(10);
    USB_BGR_REG |= bgr_reset_bit;
    udelay(10);
  }
#else
  (void)bgr_reset_bit;
#endif

  if (*hcontrol & BIT(8))
    printf("usb: port at 0x%lx keeps HcControl.InterruptRouting set, HcControl 0x%08lx\n",
           (unsigned long)module_base, (unsigned long)*hcontrol);
}

// Clock, reset and PHY bring-up is SoC-specific: the H3 has one bus gating
// register plus a SYSCON USBPHY_CFG, the H616 one clock register per port in
// the CCU. Everything below - tinyusb / diskio init, the interrupt plumbing,
// the class callbacks and the mass storage dispatch - is shared.
#ifdef AWBM_PLATFORM_h3

// BUS_CLK gating bits
#define USBEHCI1_GATING (1 << 25)
#define USBEHCI2_GATING (1 << 26)
#define USBEHCI3_GATING (1 << 27)
#define USBOHCI1_GATING (1 << 29)
#define USBOHCI2_GATING (1 << 30)
#define USBOHCI3_GATING (1 << 31)

// USBPHY_CFG bits
#define USBPHY1_RST (1 << 1)
#define USBPHY2_RST (1 << 2)
#define USBPHY3_RST (1 << 3)

#define SCLK_GATING_USBPHY1 (1 << 9)
#define SCLK_GATING_USBPHY2 (1 << 10)
#define SCLK_GATING_USBPHY3 (1 << 11)

#define SCLK_GATING_OHCI1 (1 << 17)
#define SCLK_GATING_OHCI2 (1 << 18)
#define SCLK_GATING_OHCI3 (1 << 19)

static void h3_usb_bringup(void) {
  // Disable clocks and wait a moment. This helps with devices not connecting on boot.
  BUS_CLK_GATING0 &= ~(USBOHCI3_GATING | USBOHCI2_GATING | USBOHCI1_GATING |
                       USBEHCI3_GATING | USBEHCI2_GATING | USBEHCI1_GATING);
  BUS_SOFT_RST0   &= ~(USBOHCI3_GATING | USBOHCI2_GATING | USBOHCI1_GATING |
                       USBEHCI3_GATING | USBEHCI2_GATING | USBEHCI1_GATING);
  USBPHY_CFG      &= ~(SCLK_GATING_OHCI3 | SCLK_GATING_OHCI2 | SCLK_GATING_OHCI1 |
                       SCLK_GATING_USBPHY3 | SCLK_GATING_USBPHY2 | SCLK_GATING_USBPHY1 |
                       USBPHY3_RST | USBPHY2_RST | USBPHY1_RST);
  udelay(10000);

  // Enable clocks
  BUS_CLK_GATING0 |= USBOHCI3_GATING | USBOHCI2_GATING | USBOHCI1_GATING |
                     USBEHCI3_GATING | USBEHCI2_GATING | USBEHCI1_GATING;
  BUS_SOFT_RST0   |= USBOHCI3_GATING | USBOHCI2_GATING | USBOHCI1_GATING |
                     USBEHCI3_GATING | USBEHCI2_GATING | USBEHCI1_GATING;
  USBPHY_CFG      |= SCLK_GATING_OHCI3 | SCLK_GATING_OHCI2 | SCLK_GATING_OHCI1 |
                     SCLK_GATING_USBPHY3 | SCLK_GATING_USBPHY2 | SCLK_GATING_USBPHY1 |
                     USBPHY3_RST | USBPHY2_RST | USBPHY1_RST;

  // Enable INCR16, INCR8, INCR4
  USB1_HCI_ICR  = 0x00000701;
  USB1_HCI_UNK1 = 0;
  USB2_HCI_ICR  = 0x00000701;
  USB2_HCI_UNK1 = 0;
  USB3_HCI_ICR  = 0x00000701;
  USB3_HCI_UNK1 = 0;

  for (int i = 0; i < 3; i++)
    usb_ohci_take_ownership(usb_port_base[i], 0);
}

#else	/* AWBM_PLATFORM_h616 */

// Bring-up of one host port (port = 1..3); the H616 equivalent of the H3
// sequence above:
//  - open the bus gates and de-assert the resets of the port in
//    USB_BGR_REG: OHCI gate bit port, EHCI gate bit 4+port, OHCI reset bit
//    16+port, EHCI reset bit 20+port. The gate / reset index is the index of
//    the controller, and host port n is controller n (port 1 is the module
//    at 0x05200000, USB2.0_HOST1, IRQ 61); bit 0 and bit 4 belong to the
//    OTG controller at 0x05101000, which no host port uses. Reading a gated
//    block stalls the AHB, so this has to happen before any module register
//    is touched.
//    The EHCI block is opened although no EHCI driver is built (high-speed
//    devices do not enumerate on either platform): the module's gates are
//    interdependent (the EHCI block needs the OHCI bus clock) and the PHY /
//    HCI control window at module +0x800 sits outside both the EHCI (0x000)
//    and OHCI (0x400) register files. The H3 sequence likewise opens all
//    six gates.
//  - in USBn_CLK_REG: enable the PHY clock (bit 29, osc24M), de-assert the
//    PHY reset (bit 30) and enable the 12 MHz OHCI function clock
//    (bit 31, parent osc12M = OSC24M/2; the OHCI frame counter runs off
//    it), and force OHCI_12M_SRC_SEL (bits 25:24) to 0 (= 12 MHz divided
//    from the 48 MHz PHY clock).
//  - power the PHY: bit 3 SIDDQ of the PHY control register (module
//    +0x810) resets to 1. Clearing the whole register on *every* port also
//    covers the case that the other ports need PHY2's SIDDQ cleared as
//    well.
//  - configure the AHB master (INCR8, INCR4, INCRX align) and select the
//    UTMI (non-ULPI) PHY interface in the HCI interface register
//    (module +0x800), exactly as the H3 code does.
//  - take the OHCI core away from the "SMM" owner (HcControl.InterruptRouting).
// The PHY has to be running before the OHCI core is reset, and tinyusb's
// ohci init() performs that reset right after usb_init().
static void h616_usb_port_init(int port)
{
  uint32_t base = usb_port_base[port - 1];
  uint32_t clk;

  USB_BGR_REG |= BIT(port) | BIT(4 + port) |
                 BIT(16 + port) | BIT(20 + port);

  clk = USBn_CLK_REG(port);
  clk &= ~(BIT(24) | BIT(25));
  clk |= BIT(29) | BIT(30) | BIT(31);
  USBn_CLK_REG(port) = clk;

  udelay(1000);

  // Before the PHY / HCI window is set up: taking ownership may hard-reset the
  // module, which also clears those registers.
  usb_ohci_take_ownership(base, BIT(16 + port));

  *(volatile uint32_t *)(base + 0x810) = 0;	// PHY control: clear SIDDQ
  *(volatile uint32_t *)(base + 0x800) = 0x701;	// bursts + UTMI PHY

  // A gated / unclocked Allwinner block reads 0: HcRevision 0x00 here means
  // gates, resets or clocks are missing, and tinyusb's ohci_init() would
  // then hang in its controller_reset loop. A live module reports the OHCI
  // revision (reset value 0x10 = 1.0a, manual 9.5.5.1). HcControl must read 0
  // at this point: a non-zero bit 8 means the ownership handover failed, and
  // every write of the tinyusb init that follows is dropped.
  // uint32_t is "unsigned long" in this newlib, so the 32 bit value needs
  // the "l" length modifier (-Wall -Wextra build).
  printf("usb%d: HcRevision 0x%02x HcControl 0x%08lx HcCommandStatus 0x%08lx\n", port,
         *(volatile uint8_t *)(base + 0x400),
         (unsigned long)*(volatile uint32_t *)(base + 0x404),
         (unsigned long)*(volatile uint32_t *)(base + 0x408));
}

static void h616_usb_bringup(void)
{
  // BOARD-SPECIFIC (board.h): the number of host ports the board wires up.
  for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++) {
    h616_usb_port_init(port);
    usb_vbus_enable(port);
  }
}
#endif	/* AWBM_PLATFORM_h3 / AWBM_PLATFORM_h616 */

void usb_init() {
  // clock, reset, PHY power-up of the host ports
#ifdef AWBM_PLATFORM_h3
  h3_usb_bringup();
#else
  h616_usb_bringup();
#endif

  // tinyusb core + classes and the fatfs glue, all compiled once per port
  usb1_tusb_init();
  usb2_tusb_init();
  usb3_tusb_init();

  usb1_diskio_init();
  usb2_diskio_init();
  usb3_diskio_init();
}

#include <common/binary.h>
#include <common/tusb_types.h>
#include "interrupts.h"

// OHCI interrupt number of each host port (H616: interrupts.h, manual
// 3.8.1).
#ifdef AWBM_PLATFORM_h616
#define USB1_OHCI_INT USB1_OHCI_IRQ
#define USB2_OHCI_INT USB2_OHCI_IRQ
#define USB3_OHCI_INT USB3_OHCI_IRQ
#else
#define USB1_OHCI_INT 107
#define USB2_OHCI_INT 109
#define USB3_OHCI_INT 111
#endif

/*
 * Weak default: VBUS of a host port is switched by a board regulator, so the
 * port, the pin and the active level are board data (board.h). A board
 * without a switch sets AWBM_BOARD_USB_VBUS_ENABLED to 0, an application can
 * override this function.
 */
void __attribute__((weak)) usb_vbus_enable(int port)
{
#ifdef AWBM_PLATFORM_h616
#if AWBM_BOARD_USB_VBUS_ENABLED
  // BOARD-SPECIFIC (board.h): port, pin and active level of the regulator.
  if (port == AWBM_BOARD_USB_VBUS_PORT) {
    set_pin_mode(AWBM_BOARD_USB_VBUS_PIN_PORT, AWBM_BOARD_USB_VBUS_PIN,
                 1);                     // 1 = output
    set_pin_drive(AWBM_BOARD_USB_VBUS_PIN_PORT, AWBM_BOARD_USB_VBUS_PIN, 1);
    set_pin_data(AWBM_BOARD_USB_VBUS_PIN_PORT, AWBM_BOARD_USB_VBUS_PIN,
                 !AWBM_BOARD_USB_VBUS_ACTIVE_LOW);
  }
#else
  (void)port;   // no VBUS switching on this board
#endif
#else
  (void)port;
#endif
}

void usb1_hcd_int_enable(uint8_t rhport)
{
  (void)rhport;		// bogus, always zero
  irq_enable(USB1_OHCI_INT);
}

void usb1_hcd_int_disable(uint8_t rhport)
{
  (void)rhport;
  irq_disable(USB1_OHCI_INT);
}

void usb2_hcd_int_enable(uint8_t rhport)
{
  (void)rhport;
  irq_enable(USB2_OHCI_INT);
}

void usb2_hcd_int_disable(uint8_t rhport)
{
  (void)rhport;
  irq_disable(USB2_OHCI_INT);
}

void usb3_hcd_int_enable(uint8_t rhport)
{
  (void)rhport;
  irq_enable(USB3_OHCI_INT);
}

void usb3_hcd_int_disable(uint8_t rhport)
{
  (void)rhport;
  irq_disable(USB3_OHCI_INT);
}

uint32_t tusb_hal_millis(void)
{
  return sys_get_msec();
}

static hid_keyboard_report_t usb_keyboard_report __attribute__ ((section ("UNCACHED")));

static void keyboard_get_report(int hcd, uint8_t dev_addr, uint8_t *report) {
  switch (hcd) {
  case 1: usb1_tuh_hid_keyboard_get_report(dev_addr, report); break;
  case 2: usb2_tuh_hid_keyboard_get_report(dev_addr, report); break;
  case 3: usb3_tuh_hid_keyboard_get_report(dev_addr, report); break;
  default: break;
  }
}

/*
 * Weak defaults: the framework has no use for the keyboard, an application
 * takes it over by defining the hook.
 */
void __attribute__((weak)) hook_usb_keyboard_mounted(int hcd, uint8_t dev_addr)
{
  printf("\na Keyboard device (hcd %d, address %d) is mounted\n", hcd, dev_addr);
}

void __attribute__((weak)) hook_usb_keyboard_unmounted(int hcd, uint8_t dev_addr)
{
  printf("\na Keyboard device (hcd %d, address %d) is unmounted\n", hcd, dev_addr);
}

static void keyboard_mounted(uint8_t hcd, uint8_t dev_addr)
{
  // application set-up
  hook_usb_keyboard_mounted(hcd, dev_addr);
  keyboard_get_report(hcd, dev_addr, (uint8_t*) &usb_keyboard_report); // first report
}

void usb1_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(1, dev_addr); }
void usb2_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(2, dev_addr); }
void usb3_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(3, dev_addr); }

static void keyboard_unmounted(uint8_t hcd, uint8_t dev_addr)
{
  // application tear-down
  hook_usb_keyboard_unmounted(hcd, dev_addr);
}

void usb1_tuh_hid_keyboard_unmounted_cb(uint8_t dev_addr) { keyboard_unmounted(1, dev_addr); }
void usb2_tuh_hid_keyboard_unmounted_cb(uint8_t dev_addr) { keyboard_unmounted(2, dev_addr); }
void usb3_tuh_hid_keyboard_unmounted_cb(uint8_t dev_addr) { keyboard_unmounted(3, dev_addr); }

bool usb_keyboard_set_leds(int hcd, uint8_t dev_addr, uint8_t leds)
{
  switch (hcd) {
    case 1: return usb1_tuh_hidh_interface_set_report(dev_addr, leds);
    case 2: return usb2_tuh_hidh_interface_set_report(dev_addr, leds);
    case 3: return usb3_tuh_hidh_interface_set_report(dev_addr, leds);
    default: return false;;
  }
}

void __attribute__((weak)) hook_usb_keyboard_report(int hcd, uint8_t dev_addr, hid_keyboard_report_t *r)
{
  printf("kbdrep %d/%d %02X %02X %02X %02X\n",
         hcd, dev_addr,
	 r->keycode[0],
	 r->keycode[1],
	 r->keycode[2],
	 r->keycode[3]
  );
}

// invoked ISR context
static void keyboard_isr(int hcd, uint8_t dev_addr, xfer_result_t event)
{
  switch(event)
  {
    case XFER_RESULT_SUCCESS:
      hook_usb_keyboard_report(hcd, dev_addr, &usb_keyboard_report);
      keyboard_get_report(hcd, dev_addr, (uint8_t*) &usb_keyboard_report);
      break;

    case XFER_RESULT_FAILED:
      keyboard_get_report(hcd, dev_addr, (uint8_t*) &usb_keyboard_report); // ignore & continue
      break;

    default :
    break;
  }
}
void usb1_tuh_hid_keyboard_isr(uint8_t dev_addr, xfer_result_t event) { keyboard_isr(1, dev_addr, event); }
void usb2_tuh_hid_keyboard_isr(uint8_t dev_addr, xfer_result_t event) { keyboard_isr(2, dev_addr, event); }
void usb3_tuh_hid_keyboard_isr(uint8_t dev_addr, xfer_result_t event) { keyboard_isr(3, dev_addr, event); }

static hid_mouse_report_t usb_mouse_report __attribute__ ((section ("UNCACHED")));

static void mouse_get_report(int hcd, uint8_t dev_addr, uint8_t *report) {
  switch (hcd) {
  case 1: usb1_tuh_hid_mouse_get_report(dev_addr, report); break;
  case 2: usb2_tuh_hid_mouse_get_report(dev_addr, report); break;
  case 3: usb3_tuh_hid_mouse_get_report(dev_addr, report); break;
  default: break;
  }
}

static void mouse_mounted(int hcd, uint8_t dev_addr)
{
  // application set-up
  printf("\na Mouse device (hcd %d, address %d) is mounted\n", hcd, dev_addr);
  mouse_get_report(hcd, dev_addr, (uint8_t*) &usb_mouse_report); // first report
}
void usb1_tuh_hid_mouse_mounted_cb(uint8_t dev_addr) { mouse_mounted(1, dev_addr); }
void usb2_tuh_hid_mouse_mounted_cb(uint8_t dev_addr) { mouse_mounted(2, dev_addr); }
void usb3_tuh_hid_mouse_mounted_cb(uint8_t dev_addr) { mouse_mounted(3, dev_addr); }

static void mouse_unmounted(int hcd, uint8_t dev_addr)
{
  // application tear-down
  printf("\na Mouse device (hcd %d, address %d) is unmounted\n", hcd, dev_addr);
}
void usb1_tuh_hid_mouse_unmounted_cb(uint8_t dev_addr) { mouse_unmounted(1, dev_addr); }
void usb2_tuh_hid_mouse_unmounted_cb(uint8_t dev_addr) { mouse_unmounted(2, dev_addr); }
void usb3_tuh_hid_mouse_unmounted_cb(uint8_t dev_addr) { mouse_unmounted(3, dev_addr); }

void __attribute__((weak)) hook_usb_mouse_report(int hcd, uint8_t dev_addr, hid_mouse_report_t *r)
{
  printf("mouserep %d/%d btn 0x%x dx %d dy %d w %d\n",
         hcd, dev_addr,
	 r->buttons,
	 r->x,
	 r->y,
	 r->wheel
  );
}

// invoked ISR context
void mouse_isr(int hcd, uint8_t dev_addr, xfer_result_t event)
{
  switch(event)
  {
    case XFER_RESULT_SUCCESS:
      hook_usb_mouse_report(hcd, dev_addr, &usb_mouse_report);
      mouse_get_report(hcd, dev_addr, (uint8_t*) &usb_mouse_report);
    break;

    case XFER_RESULT_FAILED:
      mouse_get_report(hcd, dev_addr, (uint8_t*) &usb_mouse_report); // ignore & continue
    break;

    default :
    break;
  }
}
void usb1_tuh_hid_mouse_isr(uint8_t dev_addr, xfer_result_t event) { mouse_isr(1, dev_addr, event); }
void usb2_tuh_hid_mouse_isr(uint8_t dev_addr, xfer_result_t event) { mouse_isr(2, dev_addr, event); }
void usb3_tuh_hid_mouse_isr(uint8_t dev_addr, xfer_result_t event) { mouse_isr(3, dev_addr, event); }

void usb_task(void)
{
  usb1_tusb_task();
  usb2_tusb_task();
  usb3_tusb_task();
}

static hid_generic_report_t usb_generic_report __attribute__ ((section ("UNCACHED")));

static void generic_get_report(int hcd, uint8_t dev_addr, uint8_t *report) {
  switch (hcd) {
  case 1: usb1_tuh_hid_generic_get_report(dev_addr, report); break;
  case 2: usb2_tuh_hid_generic_get_report(dev_addr, report); break;
  case 3: usb3_tuh_hid_generic_get_report(dev_addr, report); break;
  default: break;
  }
}

static int generic_report_size(uint8_t hcd, uint8_t dev_addr)
{
  switch (hcd) {
  case 1: return usb1_tuh_hid_generic_get_report_size(dev_addr); break;
  case 2: return usb2_tuh_hid_generic_get_report_size(dev_addr); break;
  case 3: return usb3_tuh_hid_generic_get_report_size(dev_addr); break;
  default: return -1;
  }
}

void __attribute__((weak)) hook_usb_generic_mounted(const usb_generic_device_t *dev)
{
  (void)dev;
}

// God, why is there no API for that? :(
#include <host/usbh_hcd.h>
extern usbh_device_t usb1__usbh_devices[CFG_TUSB_HOST_DEVICE_MAX+1];
extern usbh_device_t usb2__usbh_devices[CFG_TUSB_HOST_DEVICE_MAX+1];
extern usbh_device_t usb3__usbh_devices[CFG_TUSB_HOST_DEVICE_MAX+1];

/*
 * Enumeration diagnostics. Tinyusb reports a device only once one of its
 * class drivers has mounted it: a device that is detected on a port and then
 * fails a control transfer aborts enum_task() with a bare
 * "enum_task: <line>: failed" line that names no port. The per-port
 * instantiation of tinyusb's application callbacks (tinyusb/src/redef.h
 * prefixes them) reports attach, enumeration and failure; the weak hooks can
 * be overridden by an application.
 */
#if CFG_TUSB_DEBUG
extern char const *const usb1_tusb_strerr[TUSB_ERROR_COUNT];   // tusb.c, once per port
#define usb_error_name(e) usb1_tusb_strerr[e]
#else
#define usb_error_name(e) "unknown error"
#endif

// HcRHPortStatus bits (OHCI 7.4.4)
enum {
  RHPORT_CONNECT = BIT_(0), RHPORT_ENABLE = BIT_(1),
  RHPORT_SUSPEND = BIT_(2), RHPORT_OVERCURRENT = BIT_(3),
  RHPORT_RESET = BIT_(4), RHPORT_POWER = BIT_(8),
  RHPORT_LOWSPEED = BIT_(9),
  RHPORT_CONNECT_CHANGE = BIT_(16), RHPORT_ENABLE_CHANGE = BIT_(17),
  RHPORT_SUSPEND_CHANGE = BIT_(18), RHPORT_OVERCURRENT_CHANGE = BIT_(19),
  RHPORT_RESET_CHANGE = BIT_(20),
};

// tinyusb is instantiated per port, so each port has its own device table
static usbh_device_t *usb_device_table(int hcd)
{
  switch (hcd) {
  case 1: return usb1__usbh_devices;
  case 2: return usb2__usbh_devices;
  case 3: return usb3__usbh_devices;
  }
  return NULL;
}

static const char *usb_speed_name(uint8_t speed)
{
  static const char *const names[] = { "full", "low", "high" };

  return speed < (int)sizeof(names) / (int)sizeof(names[0]) ? names[speed]
                                                             : "unknown";
}

static const char *usb_state_name(uint8_t state)
{
  static const char *const names[] = {
    "unplugged", "addressed", "configured", "removing"
  };

  return state < (int)sizeof(names) / (int)sizeof(names[0]) ? names[state]
                                                             : "unknown";
}

// flag_supported_class, indexed by usbh.c's std_class_code_to_index()
static void usb_print_classes(uint32_t flags)
{
  static const struct { uint8_t index; const char *name; } classes[] = {
    { TUSB_CLASS_CDC, "cdc" }, { TUSB_CLASS_HID, "hid" },
    { TUSB_CLASS_MSC, "msc" }, { TUSB_CLASS_HUB, "hub" },
  };
  bool printed = false;

  for (unsigned int i = 0; i < sizeof(classes) / sizeof(classes[0]); i++)
    if (flags & BIT_(classes[i].index)) {
      printf(" %s", classes[i].name);
      printed = true;
    }
  if (!printed)
    printf(" none");
}

// address 0 is the enumeration address and is never a mounted device
static void usb_dump_devices(int hcd)
{
  usbh_device_t *table = usb_device_table(hcd);

  if (!table)
    return;
  for (uint8_t addr = 1; addr <= CFG_TUSB_HOST_DEVICE_MAX; addr++) {
    usbh_device_t *dev = &table[addr];

    if (dev->state == TUSB_DEVICE_STATE_UNPLUG)
      continue;
    printf("usb%d: addr %u %04x:%04x %s speed, %s, %u interface(s), classes:",
           hcd, addr, dev->vendor_id, dev->product_id,
           usb_speed_name(dev->speed), usb_state_name(dev->state),
           dev->interface_count);
    usb_print_classes(dev->flag_supported_class);
    printf("\n");
  }
}

/*
 * Controller side of one host port. A gated or unclocked module reads 0, a
 * port without VBUS never reports a connect, and a connect whose port never
 * enables is a device that does not answer the reset - the three ways a
 * keyboard can be dead. Offsets are inside the OHCI register block (usb.h).
 */
static void usb_dump_port(int hcd)
{
  static const char *const hc_state[] = {
    "reset", "resume", "operational", "suspend"	// HcControl HCFS 7:6 encodings
  };
  uint32_t const module = usb_port_base[hcd - 1];
  uint32_t const ohci = module + 0x400;		// OHCI register block
  uint32_t const hcr = *(volatile uint32_t *)(ohci + 0x004);
  uint32_t const rhp = *(volatile uint32_t *)(ohci + 0x054);

  printf("usb%d: phy %08lx ctrl %08lx\n", hcd,
         (unsigned long)*(volatile uint32_t *)(module + 0x810),
         (unsigned long)*(volatile uint32_t *)(module + 0x800));
  printf("usb%d: ohci rev %02lx state %s hcr %08lx hcs %08lx int %08lx/%08lx fmnum %08lx\n",
         hcd, (unsigned long)*(volatile uint8_t *)(ohci),
         hc_state[(hcr >> 6) & 3], (unsigned long)hcr,
         (unsigned long)*(volatile uint32_t *)(ohci + 0x008),
         (unsigned long)*(volatile uint32_t *)(ohci + 0x00c),
         (unsigned long)*(volatile uint32_t *)(ohci + 0x010),
         (unsigned long)*(volatile uint32_t *)(ohci + 0x03c));	// HcFmNumber
  printf("usb%d: rh desc %08lx/%08lx status %08lx\n", hcd,
         (unsigned long)*(volatile uint32_t *)(ohci + 0x048),	// HcRhDescriptorA
         (unsigned long)*(volatile uint32_t *)(ohci + 0x04c),	// HcRhDescriptorB
         (unsigned long)*(volatile uint32_t *)(ohci + 0x050));	// HcRhStatus
  printf("usb%d: port %08lx connect %d enable %d suspend %d reset %d overcurrent %d lowspeed %d power %d\n",
         hcd, (unsigned long)rhp, !!(rhp & RHPORT_CONNECT),
         !!(rhp & RHPORT_ENABLE), !!(rhp & RHPORT_SUSPEND),
         !!(rhp & RHPORT_RESET), !!(rhp & RHPORT_OVERCURRENT),
         !!(rhp & RHPORT_LOWSPEED), !!(rhp & RHPORT_POWER));
  printf("usb%d: change %08lx connect %d enable %d suspend %d overcurrent %d reset %d\n",
         hcd, (unsigned long)rhp, !!(rhp & RHPORT_CONNECT_CHANGE),
         !!(rhp & RHPORT_ENABLE_CHANGE), !!(rhp & RHPORT_SUSPEND_CHANGE),
         !!(rhp & RHPORT_OVERCURRENT_CHANGE), !!(rhp & RHPORT_RESET_CHANGE));
}

void __attribute__((weak)) hook_usb_device_attached(int hcd,
                                                    const tusb_desc_device_t *desc)
{
  printf("usb%d: device attached, %04x:%04x class %02x.%02x, ep0 size %u, %u configuration(s)\n",
         hcd, desc->idVendor, desc->idProduct, desc->bDeviceClass,
         desc->bDeviceSubClass, desc->bMaxPacketSize0,
         desc->bNumConfigurations);
}

void __attribute__((weak)) hook_usb_device_enumerated(int hcd, uint8_t dev_addr)
{
  usbh_device_t *table = usb_device_table(hcd);
  usbh_device_t *dev = table ? &table[dev_addr] : NULL;

  if (!dev)
    return;
  printf("usb%d: device %u enumerated, %04x:%04x %s speed, %u interface(s), classes:",
         hcd, dev_addr, dev->vendor_id, dev->product_id,
         usb_speed_name(dev->speed), dev->interface_count);
  usb_print_classes(dev->flag_supported_class);
  printf("\n");
  fflush(stdout);
}

void __attribute__((weak)) hook_usb_device_failed(int hcd, tusb_error_t error)
{
  printf("usb%d: enumeration failed: %s\n", hcd, usb_error_name(error));
  usb_dump_port(hcd);   // says why: no connect, no power, reset not answered
  fflush(stdout);
}

/*
 * tinyusb's per-port application callbacks. attached_cb runs while the
 * device descriptor is being read and picks the configuration (1 is the only
 * one the framework handles); mount_succeed_cb runs once the class drivers
 * of the device have opened; mount_failed_cb is entered by usbh.c when
 * enum_task() aborts.
 */
uint8_t usb1_tuh_device_attached_cb(tusb_desc_device_t const *desc)
{ hook_usb_device_attached(1, desc); return 1; }
uint8_t usb2_tuh_device_attached_cb(tusb_desc_device_t const *desc)
{ hook_usb_device_attached(2, desc); return 1; }
uint8_t usb3_tuh_device_attached_cb(tusb_desc_device_t const *desc)
{ hook_usb_device_attached(3, desc); return 1; }

void usb1_tuh_device_mount_succeed_cb(uint8_t dev_addr)
{ hook_usb_device_enumerated(1, dev_addr); }
void usb2_tuh_device_mount_succeed_cb(uint8_t dev_addr)
{ hook_usb_device_enumerated(2, dev_addr); }
void usb3_tuh_device_mount_succeed_cb(uint8_t dev_addr)
{ hook_usb_device_enumerated(3, dev_addr); }

void usb1_tuh_device_mount_failed_cb(tusb_error_t error, tusb_desc_device_t const *desc)
{ (void)desc; hook_usb_device_failed(1, error); }
void usb2_tuh_device_mount_failed_cb(tusb_error_t error, tusb_desc_device_t const *desc)
{ (void)desc; hook_usb_device_failed(2, error); }
void usb3_tuh_device_mount_failed_cb(tusb_error_t error, tusb_desc_device_t const *desc)
{ (void)desc; hook_usb_device_failed(3, error); }

static void generic_mounted(uint8_t hcd, uint8_t dev_addr, uint8_t *report_desc, int report_desc_len, usbh_device_t *usbh_dev)
{
  // application set-up
  printf("\na generic device (hcd %d, address %d, vid %x, pid %x) is mounted\n",
         hcd, dev_addr, usbh_dev->vendor_id, usbh_dev->product_id);

  usb_generic_device_t dev = {
    .hcd = hcd,
    .dev_addr = dev_addr,
    .report_desc = report_desc,
    .report_desc_len = report_desc_len,
    .report_len = generic_report_size(hcd, dev_addr),
    .vendor_id = usbh_dev->vendor_id,
    .product_id = usbh_dev->product_id,
  };
  hook_usb_generic_mounted(&dev);

  generic_get_report(hcd, dev_addr, (uint8_t*) &usb_generic_report); // first report
}

void usb1_tuh_hid_generic_mounted_cb(uint8_t dev_addr, uint8_t *report_desc, int report_desc_len) { generic_mounted(1, dev_addr, report_desc, report_desc_len, &usb1__usbh_devices[dev_addr]); }
void usb2_tuh_hid_generic_mounted_cb(uint8_t dev_addr, uint8_t *report_desc, int report_desc_len) { generic_mounted(2, dev_addr, report_desc, report_desc_len, &usb2__usbh_devices[dev_addr]); }
void usb3_tuh_hid_generic_mounted_cb(uint8_t dev_addr, uint8_t *report_desc, int report_desc_len) { generic_mounted(3, dev_addr, report_desc, report_desc_len, &usb3__usbh_devices[dev_addr]); }

void __attribute__((weak)) hook_usb_generic_unmounted(const usb_generic_device_t *dev)
{
  (void)dev;
}

static void generic_unmounted(uint8_t hcd, uint8_t dev_addr)
{
  // application tear-down
  printf("\na generic device (hcd %d, address %d) is unmounted\n", hcd, dev_addr);
  usb_generic_device_t dev = {
    .hcd = hcd,
    .dev_addr = dev_addr,
  };
  hook_usb_generic_unmounted(&dev);
}

void usb1_tuh_hid_generic_unmounted_cb(uint8_t dev_addr) { generic_unmounted(1, dev_addr); }
void usb2_tuh_hid_generic_unmounted_cb(uint8_t dev_addr) { generic_unmounted(2, dev_addr); }
void usb3_tuh_hid_generic_unmounted_cb(uint8_t dev_addr) { generic_unmounted(3, dev_addr); }

void __attribute__((weak)) hook_usb_generic_report(int hcd, uint8_t dev_addr, hid_generic_report_t *r)
{
  printf("genrep %d/%d sz %d %02X %02X %02X %02X\n", hcd, dev_addr, generic_report_size(hcd, dev_addr),
	 r->data[0],
	 r->data[1],
	 r->data[2],
	 r->data[3]
  );
}

// invoked ISR context
static void generic_isr(int hcd, uint8_t dev_addr, xfer_result_t event)
{
  switch(event)
  {
    case XFER_RESULT_SUCCESS:
      hook_usb_generic_report(hcd, dev_addr, &usb_generic_report);
      generic_get_report(hcd, dev_addr, (uint8_t*) &usb_generic_report);
      break;

    case XFER_RESULT_FAILED:
      generic_get_report(hcd, dev_addr, (uint8_t*) &usb_generic_report); // ignore & continue
      break;

    default :
    break;
  }
}
void usb1_tuh_hid_generic_isr(uint8_t dev_addr, xfer_result_t event) { generic_isr(1, dev_addr, event); }
void usb2_tuh_hid_generic_isr(uint8_t dev_addr, xfer_result_t event) { generic_isr(2, dev_addr, event); }
void usb3_tuh_hid_generic_isr(uint8_t dev_addr, xfer_result_t event) { generic_isr(3, dev_addr, event); }

static void msc_isr(int hcd, uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes)
{
  (void) hcd;  (void) dev_addr;  (void) event;  (void) xferred_bytes;
}

void usb1_tuh_msc_isr(uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes) { msc_isr(1, dev_addr, event, xferred_bytes); }
void usb2_tuh_msc_isr(uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes) { msc_isr(2, dev_addr, event, xferred_bytes); }
void usb3_tuh_msc_isr(uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes) { msc_isr(3, dev_addr, event, xferred_bytes); }

#include "fatfs/ff.h"

// one mount point per host controller;
static FATFS fatfs[4];
static struct usb_drive_t {
  const char *name;
  int hcd;
  uint8_t dev_addr;
} usb_drives[] = {
  { "/usb0", 0, 0 },
  { "/usb1", 0, 0 },
  { "/usb2", 0, 0 },
  { "/usb3", 0, 0 },
};

uint8_t usb1_disk_initialize(BYTE pdrv);
uint8_t usb2_disk_initialize(BYTE pdrv);
uint8_t usb3_disk_initialize(BYTE pdrv);
uint8_t usb1_disk_deinitialize(BYTE pdrv);
uint8_t usb2_disk_deinitialize(BYTE pdrv);
uint8_t usb3_disk_deinitialize(BYTE pdrv);

void msc_mounted_cb(int hcd, uint8_t dev_addr)
{
  printf("\na MassStorage device is mounted, hcd %d, dev_addr %d\n", hcd, dev_addr);
  int logical_vol = -1;
  for (int i = 0; i < 4; i++) {
    if (usb_drives[i].dev_addr == 0) {
      logical_vol = i;
      break;
    }
  }

  if (logical_vol == -1) {
    printf("max number of USB drives reached\n");
    return;
  }

  usb_drives[logical_vol].dev_addr = dev_addr;
  usb_drives[logical_vol].hcd = hcd;

  switch (hcd) {
    case 1: usb1_disk_initialize(dev_addr - 1); break;
    case 2: usb2_disk_initialize(dev_addr - 1); break;
    case 3: usb3_disk_initialize(dev_addr - 1); break;
  };

  // XXX: cannot use disk_is_ready(), it's an inline function and not prefixed with usb?_
  int res;
  if ((res = f_mount(&fatfs[logical_vol], usb_drives[logical_vol].name, 1)) != FR_OK) {
    printf("mount failed, %d\n", res);
  }
}

void usb1_tuh_msc_mounted_cb(uint8_t dev_addr) { msc_mounted_cb(1, dev_addr); }
void usb2_tuh_msc_mounted_cb(uint8_t dev_addr) { msc_mounted_cb(2, dev_addr); }
void usb3_tuh_msc_mounted_cb(uint8_t dev_addr) { msc_mounted_cb(3, dev_addr); }

static struct usb_drive_t *get_logical_volume(int hcd, uint8_t dev_addr)
{
  for (int i = 0; i < 4; i++) {
    if (usb_drives[i].hcd == hcd && usb_drives[i].dev_addr == dev_addr)
      return &usb_drives[i];
  }

  printf("unknown drive\n");
  return NULL;
}

void msc_unmounted_cb(int hcd, uint8_t dev_addr)
{
  printf("\na MassStorage device is unmounted, hcd %d, dev_addr %d\n", hcd, dev_addr);

  struct usb_drive_t *dr = get_logical_volume(hcd, dev_addr);
  if (!dr)
    return;

  f_unmount(dr->name);
  dr->dev_addr = 0;

  switch (hcd) {
    case 1: usb1_disk_deinitialize(dev_addr - 1); break;
    case 2: usb2_disk_deinitialize(dev_addr - 1); break;
    case 3: usb3_disk_deinitialize(dev_addr - 1); break;
  };
}

void usb1_tuh_msc_unmounted_cb(uint8_t dev_addr) { msc_unmounted_cb(1, dev_addr); }
void usb2_tuh_msc_unmounted_cb(uint8_t dev_addr) { msc_unmounted_cb(2, dev_addr); }
void usb3_tuh_msc_unmounted_cb(uint8_t dev_addr) { msc_unmounted_cb(3, dev_addr); }

#include "fatfs/diskio.h"

DRESULT usb1_disk_read ( BYTE pdrv, BYTE *buff, DWORD sector, UINT count );
DRESULT usb2_disk_read ( BYTE pdrv, BYTE *buff, DWORD sector, UINT count );
DRESULT usb3_disk_read ( BYTE pdrv, BYTE *buff, DWORD sector, UINT count );

// The OHCI data stage DMAs into / from the fatfs application buffer, and the
// USB master does not snoop the write-back cache, so the range has to be
// maintained by hand: clean + invalidate before a read (the clean keeps the
// neighbours of the first and the last partial cache line), clean before a
// write. "count" counts 512-byte fatfs sectors (FF_MIN_SS == FF_MAX_SS ==
// 512 in fatfs/ffconf.h), which is also the MSC backend's block size.
#ifdef AWBM_PLATFORM_h616
#define USB_STORAGE_FLUSH_READ(buff, count) \
  mmu_flush_dcache_range((void *)(buff), (count) * 512, MMU_DCACHE_CLEAN_INVALIDATE)
#define USB_STORAGE_FLUSH_WRITE(buff, count) \
  mmu_flush_dcache_range((void *)(buff), (count) * 512, MMU_DCACHE_CLEAN)
#else
#define USB_STORAGE_FLUSH_READ(buff, count)
#define USB_STORAGE_FLUSH_WRITE(buff, count)
#endif

DRESULT usb_disk_read ( BYTE pdrv, BYTE *buff, DWORD sector, UINT count )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  USB_STORAGE_FLUSH_READ(buff, count);

  switch (dr->hcd) {
    case 1: return usb1_disk_read(dr->dev_addr - 1, buff, sector, count);
    case 2: return usb2_disk_read(dr->dev_addr - 1, buff, sector, count);
    case 3: return usb3_disk_read(dr->dev_addr - 1, buff, sector, count);
  }

  return RES_NOTRDY;
}

DRESULT usb1_disk_write ( BYTE pdrv, const BYTE *buff, DWORD sector, UINT count );
DRESULT usb2_disk_write ( BYTE pdrv, const BYTE *buff, DWORD sector, UINT count );
DRESULT usb3_disk_write ( BYTE pdrv, const BYTE *buff, DWORD sector, UINT count );

DRESULT usb_disk_write ( BYTE pdrv, const BYTE *buff, DWORD sector, UINT count )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  USB_STORAGE_FLUSH_WRITE(buff, count);

  switch (dr->hcd) {
    case 1: return usb1_disk_write(dr->dev_addr - 1, buff, sector, count);
    case 2: return usb2_disk_write(dr->dev_addr - 1, buff, sector, count);
    case 3: return usb3_disk_write(dr->dev_addr - 1, buff, sector, count);
  }

  return RES_NOTRDY;
}

DSTATUS usb1_disk_status(BYTE pdrv);
DSTATUS usb2_disk_status(BYTE pdrv);
DSTATUS usb3_disk_status(BYTE pdrv);

DSTATUS usb_disk_status(BYTE pdrv)
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  switch (dr->hcd) {
    case 1: return usb1_disk_status(dr->dev_addr - 1);
    case 2: return usb2_disk_status(dr->dev_addr - 1);
    case 3: return usb3_disk_status(dr->dev_addr - 1);
  }

  return STA_NOINIT;
}

DSTATUS usb1_disk_initialize(BYTE pdrv);
DSTATUS usb2_disk_initialize(BYTE pdrv);
DSTATUS usb3_disk_initialize(BYTE pdrv);

DSTATUS usb_disk_initialize(BYTE pdrv)
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  switch (dr->hcd) {
    case 1: return usb1_disk_initialize(dr->dev_addr - 1);
    case 2: return usb2_disk_initialize(dr->dev_addr - 1);
    case 3: return usb3_disk_initialize(dr->dev_addr - 1);
  }

  return STA_NOINIT;
}

DRESULT usb1_disk_ioctl ( BYTE pdrv, BYTE cmd, void *buff );
DRESULT usb2_disk_ioctl ( BYTE pdrv, BYTE cmd, void *buff );
DRESULT usb3_disk_ioctl ( BYTE pdrv, BYTE cmd, void *buff );

DRESULT usb_disk_ioctl ( BYTE pdrv, BYTE cmd, void *buff )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  switch (dr->hcd) {
    case 1: return usb1_disk_ioctl(dr->dev_addr - 1, cmd, buff);
    case 2: return usb2_disk_ioctl(dr->dev_addr - 1, cmd, buff);
    case 3: return usb3_disk_ioctl(dr->dev_addr - 1, cmd, buff);
  }

  return RES_NOTRDY;
}

/*
 * Console snapshot of the host ports: the gates and clocks the framework
 * opened, the controller and root hub port state of every port and the
 * devices tinyusb has enumerated. A port that reports a connect but no
 * configured device is the "keyboard plugged in, nothing happens" case.
 */
void usb_dump_status(void)
{
  for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++) {
#ifdef AWBM_PLATFORM_h616
    printf("usb%d: ccu bgr %08lx clk %08lx\n", port,
           (unsigned long)USB_BGR_REG, (unsigned long)USBn_CLK_REG(port));
#else
    printf("usb%d: ccu gating %08lx rst %08lx phy_cfg %08lx\n", port,
           (unsigned long)BUS_CLK_GATING0, (unsigned long)BUS_SOFT_RST0,
           (unsigned long)USBPHY_CFG);
#endif
    usb_dump_port(port);
    usb_dump_devices(port);
  }
  fflush(stdout);
}

/*
 * Cycle the root hub port power of one host port. The attach edge of a
 * device that was already plugged when the controller came up can be lost,
 * and a power cycle is what makes the controller report a connect again.
 * Which register takes the command depends on the root hub's power
 * switching: HcRhDescriptorA bit 8 = no power switching (nothing to cycle),
 * bit 9 = per-port mode, and the port answers the per-port commands only if
 * HcRhDescriptorB bit 1 is set (that is the mask bit of this core's single
 * port, bit 0 is reserved) - the reset defaults DescriptorA 0x02001201 and
 * DescriptorB 0 leave it on the global switch (manual 9.5.5.19 / 9.5.5.20).
 * Write-1 forms: HcRhPortStatus 7 = clear power, 8 = set power; in
 * HcRhStatus, ClearGlobalPower is bit 0 and SetGlobalPower bit 16, not the
 * OHCI spec's 9 / 8 (bit 17 there only clears the over-current change bit).
 * 100 ms off covers the OHCI 7.4.4 discharge time.
 */
void usb_port_power_cycle(int port)
{
  uint32_t const ohci = usb_port_base[port - 1] + 0x400;
  uint32_t const desc_a = *(volatile uint32_t *)(ohci + 0x048);
  uint32_t const desc_b = *(volatile uint32_t *)(ohci + 0x04c);

  if (desc_a & BIT_(8)) {			// NoPowerSwitching
    printf("usb%d: root hub has no power switching, cannot cycle the port\n", port);
    return;
  }

  if ((desc_a & BIT_(9)) && (desc_b & BIT_(1))) {	// port 1 has per-port power
    *(volatile uint32_t *)(ohci + 0x054) = BIT_(7);
    udelay(100000);
    *(volatile uint32_t *)(ohci + 0x054) = BIT_(8);
  } else {
    *(volatile uint32_t *)(ohci + 0x050) = BIT_(0);	// ClearGlobalPower
    udelay(100000);
    *(volatile uint32_t *)(ohci + 0x050) = BIT_(16);
  }
  udelay(100000);
  usb_dump_port(port);
}
