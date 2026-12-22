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
// The clock, reset and PHY bring-up differs completely between the two
// SoCs: the H3 has one bus gating register plus a SYSCON USBPHY_CFG, the
// H616 has one clock register per port in the CCU. Only the bring-up is
// split; the tinyusb / diskio init, the interrupt plumbing, the class
// callbacks and the mass storage dispatch below are shared.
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

}

#else	/* AWBM_PLATFORM_h616 */

// Base addresses of the three host port modules. They are *not* uniformly
// spaced on the H616 (0x05200000, 0x05310000, 0x05311000), so the H3
// arithmetic "USB0_BASE + n * 0x1000" is replaced by this table.
static const uint32_t h616_port_base[3] = { USB1_BASE, USB2_BASE, USB3_BASE };

// Bring-up of one host port (port = 1..3); the H616 equivalent of the H3
// sequence above:
//  - open the bus gates and de-assert the resets of the port in
//    USB_BGR_REG: OHCI gate bit port-1, OHCI reset bit 16+port-1, EHCI gate
//    bit 4+port-1, EHCI reset bit 20+port-1. Reading a gated block stalls
//    the AHB, so this has to happen before any module register is touched.
//    The EHCI block is opened although no EHCI driver is built (high-speed
//    devices do not enumerate on either platform): the module's gates are
//    interdependent - mainline's sun50i-h616.dtsi gives the *ehci* nodes
//    CLK_BUS_OHCIn as a clock they need - and the PHY / HCI control window
//    at module +0x800 sits outside both the EHCI (0x000) and OHCI (0x400)
//    register files. The H3 sequence likewise opens all six gates.
//  - in USBn_CLK_REG: enable the PHY clock (bit 29, osc24M), de-assert the
//    PHY reset (bit 30) and enable the 12 MHz OHCI function clock
//    (bit 31, parent osc12M = OSC24M/2; the OHCI frame counter runs off
//    it), and force OHCI_12M_SRC_SEL (bits 25:24) to 0 as mainline's
//    ccu-sun50i-h616.c does at probe ("12M divided from 48M").
//  - power the PHY: bit 3 SIDDQ of the PHY control register (module
//    +0x810) resets to 1. Clearing the whole register on *every* port also
//    covers mainline's "needs_phy2_siddq" quirk, in which the other ports
//    need PHY2's SIDDQ cleared as well.
//  - configure the AHB master (INCR8, INCR4, INCRX align) and select the
//    UTMI (non-ULPI) PHY interface in the HCI interface register
//    (module +0x800), exactly as the H3 code does.
// The PHY has to be running before the OHCI core is reset, and tinyusb's
// ohci init() performs that reset right after usb_init().
static void h616_usb_port_init(int port)
{
  uint32_t base = h616_port_base[port - 1];
  uint32_t clk;

  USB_BGR_REG |= BIT(port - 1) | BIT(4 + port - 1) |
                 BIT(16 + port - 1) | BIT(20 + port - 1);

  clk = USBn_CLK_REG(port);
  clk &= ~(BIT(24) | BIT(25));
  clk |= BIT(29) | BIT(30) | BIT(31);
  USBn_CLK_REG(port) = clk;

  udelay(1000);

  *(volatile uint32_t *)(base + 0x810) = 0;	// PHY control: clear SIDDQ
  *(volatile uint32_t *)(base + 0x800) = 0x701;	// bursts + UTMI PHY

  // Diagnostic, and the first thing to look at when the bring-up does not
  // work: a gated / unclocked Allwinner block reads 0, so HcRevision 0x00
  // means the gates, the resets or the clocks are missing (tinyusb's
  // ohci_init() would then hang in its "controller_reset" loop). A module
  // that is alive reports the OHCI revision (reset value 0x10 = 1.0a,
  // manual 9.5.5.1) and the host-controller functional state in
  // HcCommandStatus bits 2:0 (0 = suspended, 2 = operational; tinyusb's
  // reset sequence puts it into the reset state 6 first).
  // uint32_t is "unsigned long" in this newlib, so the 32 bit value needs
  // the "l" length modifier (this is a -Wall -Wextra build).
  printf("usb%d: HcRevision 0x%02x HcCommandStatus 0x%08lx\n", port,
         *(volatile uint8_t *)(base + 0x400),
         (unsigned long)*(volatile uint32_t *)(base + 0x408));
}

static void h616_usb_bringup(void)
{
  // BOARD-SPECIFIC (board.h): the number of host ports the board has. The
  // H616 has three OHCI/EHCI modules (USB1..3); a board that wires only some
  // of them to connectors can reduce this and save the bring-up time.
  for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++) {
    h616_usb_port_init(port);
    // VBUS of a host port is a board regulator (board.h): on the OrangePi
    // Zero2 only port 1 has a socket with a switched supply.
    usb_vbus_enable(port);
  }
}
#endif	/* AWBM_PLATFORM_h3 / AWBM_PLATFORM_h616 */

void usb_init() {
  // clock, reset, PHY power-up of all three host ports (plus VBUS on the
  // H616, where the ports are not hard-wired on)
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

// The OHCI interrupt of each host port: the H3 numbers come from the H3
// datasheet interrupt table (107, 109, 111), the H616 ones from
// interrupts.h (user manual 3.8.1: 61, 63, 65).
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
 * VBUS of a host port is switched by a board regulator, so the pin is board
 * data. This is the weak default and it comes from board.h: on the OrangePi
 * Zero2 the only port wired to a USB-A socket is port 1, whose regulator is
 * enabled by PC16 ("reg_usb1_vbus: regulator@0 { ... }, gpio = <&pio 2 16
 * GPIO_ACTIVE_HIGH>, enable-active-high" in its dts); ports 2 and 3 expose
 * D+/D- on the expansion header and have no VBUS switch. A board whose VBUS
 * is active low sets AWBM_BOARD_USB_VBUS_ACTIVE_LOW, a board without a
 * switch sets AWBM_BOARD_USB_VBUS_ENABLED to 0, and an application can
 * override this weak function entirely.
 */
void __attribute__((weak)) usb_vbus_enable(int port)
{
#ifdef AWBM_PLATFORM_h616
#if AWBM_BOARD_USB_VBUS_ENABLED
  // BOARD-SPECIFIC (board.h): port, port base and pin of the regulator, and
  // the level that switches it on.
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

static void keyboard_mounted(uint8_t hcd, uint8_t dev_addr)
{
  // application set-up
  printf("\na Keyboard device (hcd %d, address %d) is mounted\n", hcd, dev_addr);
  keyboard_get_report(hcd, dev_addr, (uint8_t*) &usb_keyboard_report); // first report
}

void usb1_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(1, dev_addr); }
void usb2_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(2, dev_addr); }
void usb3_tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(3, dev_addr); }

static void keyboard_unmounted(uint8_t hcd, uint8_t dev_addr)
{
  // application tear-down
  printf("\na Keyboard device (hcd %d, address %d) is unmounted\n", hcd, dev_addr);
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

/*
 * The OHCI data stage of a SCSI read10 / write10 uses the caller's address
 * as the transfer buffer (tinyusb's gtd_init() stores it in the TD), and
 * fatfs passes an ordinary application buffer here - write-back cached DRAM
 * that the USB master does not snoop. The cache therefore has to be
 * maintained by hand:
 *   - before a read: clean + invalidate, so the CPU sees what the controller
 *     writes (the clean keeps the data of neighbours sharing the first and
 *     the last cache line of the range),
 *   - before a write: clean, so the controller reads the CPU's data.
 * "count" counts fatfs sectors, which are 512 bytes here (FF_MIN_SS ==
 * FF_MAX_SS == 512 in fatfs/ffconf.h), and the MSC backend transfers
 * 512-byte blocks. mmu_flush_dcache_range() is the MVA-to-PoC maintenance
 * mmu.c provides (its cache line size comes from CTR_EL0), the same call
 * display.c uses for the framebuffers.
 * Only the H616 build does this. The H3 build is kept exactly as it always
 * behaved - the structure is identical there (AGENT_PROGRESS.txt 4.4).
 */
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
