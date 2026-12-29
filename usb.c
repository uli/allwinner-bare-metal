#include "usb.h"
#include "uart.h"
#include "util.h"
#include "board.h"  // BOARD-SPECIFIC: number of the host ports
#include "system.h"

#include <tusb.h>
#include <host/usbh_hcd.h>

/*
 * tinyusb is compiled once and serves all three host controllers. Device
 * addresses are unique across them, so the class callbacks only receive a
 * dev_addr; the controller, and with it the framework's 1-based hcd number,
 * is recovered from the device table (core_id is set during enumeration).
 */
static uint8_t usb_hcd_of(uint8_t dev_addr)
{
  return _usbh_devices[dev_addr].core_id + 1;
}

/*
 * Module base of host port n (n = 1..AWBM_BOARD_USB_HOST_PORTS), indexed by
 * n - 1. On a board that names AWBM_BOARD_USB_OTG_HOST the first port is the
 * USB0 OTG companion controller and the remaining slots hold the USB1..3
 * bases (the M2 Zero uses only the first slot, the H96 Max all four); every
 * other board has its three host ports in USB1..3 and leaves the OTG slot
 * unused.
 */
const uint32_t usb_port_base[USB_HOST_PORT_MAX] = {
#if AWBM_BOARD_USB_OTG_HOST
  USB0_BASE,
  USB1_BASE,
  USB2_BASE,
  USB3_BASE,
#else
  USB1_BASE,
  USB2_BASE,
  USB3_BASE,
  USB3_BASE,	// unused: the board has three host ports
#endif
};

/*
 * HcControl.InterruptRouting (bit 8) tags the HC as owned by "SMM" software:
 * while it is set the core ignores HCD writes to HcControl, HcCommandStatus
 * and the HcInterrupt* registers, so an init that does not take ownership
 * leaves the controller in USBReset - no SOFs (HcFmNumber frozen), no
 * interrupts, no TD completion, and enumeration stalls. Ask for ownership
 * like Linux's ohci_init(): HcCommandStatus bit 3 = OwnershipChangeRequest
 * is one of the few writes the core accepts while IR is set, so poll.
 * Nothing acknowledges the request when no SMM is running.
 * Returns non-zero if HcControl.InterruptRouting is still set afterwards;
 * the platform bring-up applies its fallback (the H616: a module reset,
 * see usb_h616.c).
 */
bool usb_ohci_take_ownership(uint32_t module_base)
{
  volatile uint32_t *hcontrol = (volatile uint32_t *)(module_base + 0x404);
  volatile uint32_t *hcommand = (volatile uint32_t *)(module_base + 0x408);

  if ((*hcontrol & BIT(8)) == 0)
    return false;

  *hcommand = BIT(3);			// OwnershipChangeRequest
  for (int i = 0; i < 30 && (*hcontrol & BIT(8)); i++)
    udelay(1000);

  return (*hcontrol & BIT(8)) != 0;
}

void usb_init() {
  // clock, reset, PHY power-up and VBUS of the host ports
  usb_hw_init();

  // tinyusb core, host stack and class drivers, compiled once for all ports
  tusb_init();
}

#include <common/binary.h>
#include <common/tusb_types.h>
#include "interrupts.h"

void hcd_int_enable(uint8_t controller)
{
  if (controller < USB_HOST_PORT_MAX)
    irq_enable(usb_ohci_irq[controller]);
}

void hcd_int_disable(uint8_t controller)
{
  if (controller < USB_HOST_PORT_MAX)
    irq_disable(usb_ohci_irq[controller]);
}

uint32_t tusb_hal_millis(void)
{
  return sys_get_msec();
}

static hid_keyboard_report_t usb_keyboard_report __attribute__ ((section ("UNCACHED")));

static void keyboard_get_report(uint8_t dev_addr, uint8_t *report) {
  tuh_hid_keyboard_get_report(dev_addr, report);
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
  keyboard_get_report(dev_addr, (uint8_t*) &usb_keyboard_report); // first report
}

void tuh_hid_keyboard_mounted_cb(uint8_t dev_addr) { keyboard_mounted(usb_hcd_of(dev_addr), dev_addr); }

static void keyboard_unmounted(uint8_t hcd, uint8_t dev_addr)
{
  // application tear-down
  hook_usb_keyboard_unmounted(hcd, dev_addr);
}

void tuh_hid_keyboard_unmounted_cb(uint8_t dev_addr) { keyboard_unmounted(usb_hcd_of(dev_addr), dev_addr); }

bool usb_keyboard_set_leds(int hcd, uint8_t dev_addr, uint8_t leds)
{
  (void) hcd;
  return tuh_hidh_interface_set_report(dev_addr, leds);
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
      keyboard_get_report(dev_addr, (uint8_t*) &usb_keyboard_report);
      break;

    case XFER_RESULT_FAILED:
      keyboard_get_report(dev_addr, (uint8_t*) &usb_keyboard_report); // ignore & continue
      break;

    default :
    break;
  }
}
void tuh_hid_keyboard_isr(uint8_t dev_addr, xfer_result_t event) { keyboard_isr(usb_hcd_of(dev_addr), dev_addr, event); }

static hid_mouse_report_t usb_mouse_report __attribute__ ((section ("UNCACHED")));

static void mouse_get_report(uint8_t dev_addr, uint8_t *report) {
  tuh_hid_mouse_get_report(dev_addr, report);
}

static void mouse_mounted(int hcd, uint8_t dev_addr)
{
  // application set-up
  printf("\na Mouse device (hcd %d, address %d) is mounted\n", hcd, dev_addr);
  mouse_get_report(dev_addr, (uint8_t*) &usb_mouse_report); // first report
}
void tuh_hid_mouse_mounted_cb(uint8_t dev_addr) { mouse_mounted(usb_hcd_of(dev_addr), dev_addr); }

static void mouse_unmounted(int hcd, uint8_t dev_addr)
{
  // application tear-down
  printf("\na Mouse device (hcd %d, address %d) is unmounted\n", hcd, dev_addr);
}
void tuh_hid_mouse_unmounted_cb(uint8_t dev_addr) { mouse_unmounted(usb_hcd_of(dev_addr), dev_addr); }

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
      mouse_get_report(dev_addr, (uint8_t*) &usb_mouse_report);
    break;

    case XFER_RESULT_FAILED:
      mouse_get_report(dev_addr, (uint8_t*) &usb_mouse_report); // ignore & continue
    break;

    default :
    break;
  }
}
void tuh_hid_mouse_isr(uint8_t dev_addr, xfer_result_t event) { mouse_isr(usb_hcd_of(dev_addr), dev_addr, event); }

void usb_task(void)
{
  tusb_task();
}

static hid_generic_report_t usb_generic_report __attribute__ ((section ("UNCACHED")));

static void generic_get_report(uint8_t dev_addr, uint8_t *report) {
  tusb_error_t rc = tuh_hid_generic_get_report(dev_addr, report);
  (void) rc;   // best-effort; a failed transfer is re-armed by the isr
}

static int generic_report_size(uint8_t dev_addr)
{
  return tuh_hid_generic_get_report_size(dev_addr);
}

void __attribute__((weak)) hook_usb_generic_mounted(const usb_generic_device_t *dev)
{
  (void)dev;
}

/*
 * Enumeration diagnostics. Tinyusb reports a device only once one of its
 * class drivers has mounted it: a device that is detected on a port and then
 * fails a control transfer aborts enum_task() with a bare
 * "enum_task: <line>: failed" line that names no port. The application
 * callbacks report attach, enumeration and failure; the weak hooks can be
 * overridden by an application.
 */
#if CFG_TUSB_DEBUG
extern char const *const tusb_strerr[TUSB_ERROR_COUNT];   // tusb.c
#define usb_error_name(e) tusb_strerr[e]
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

// address 0 is the enumeration address and is never a mounted device; the
// single global device table is filtered by the controller each entry belongs to
static void usb_dump_devices(int hcd)
{
  for (uint8_t addr = 1; addr <= CFG_TUSB_HOST_DEVICE_MAX; addr++) {
    usbh_device_t *dev = &_usbh_devices[addr];

    if (dev->state == TUSB_DEVICE_STATE_UNPLUG || dev->core_id != hcd - 1)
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
  usbh_device_t *dev = &_usbh_devices[dev_addr];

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
 * tinyusb's application callbacks, shared by all host controllers. The device
 * being enumerated is dev0, so attached_cb and mount_failed_cb read its
 * core_id for the controller; mount_succeed_cb's dev_addr already carries it.
 */
uint8_t tuh_device_attached_cb(tusb_desc_device_t const *desc)
{ hook_usb_device_attached(_usbh_devices[0].core_id + 1, desc); return 1; }

void tuh_device_mount_succeed_cb(uint8_t dev_addr)
{ hook_usb_device_enumerated(usb_hcd_of(dev_addr), dev_addr); }

void tuh_device_mount_failed_cb(tusb_error_t error, tusb_desc_device_t const *desc)
{ (void)desc; hook_usb_device_failed(_usbh_devices[0].core_id + 1, error); }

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
    .report_len = generic_report_size(dev_addr),
    .vendor_id = usbh_dev->vendor_id,
    .product_id = usbh_dev->product_id,
  };
  hook_usb_generic_mounted(&dev);

  generic_get_report(dev_addr, (uint8_t*) &usb_generic_report); // first report
}

void tuh_hid_generic_mounted_cb(uint8_t dev_addr, uint8_t *report_desc, int report_desc_len)
{ generic_mounted(usb_hcd_of(dev_addr), dev_addr, report_desc, report_desc_len, &_usbh_devices[dev_addr]); }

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

void tuh_hid_generic_unmounted_cb(uint8_t dev_addr) { generic_unmounted(usb_hcd_of(dev_addr), dev_addr); }

void __attribute__((weak)) hook_usb_generic_report(int hcd, uint8_t dev_addr, hid_generic_report_t *r)
{
  printf("genrep %d/%d sz %d %02X %02X %02X %02X\n", hcd, dev_addr, generic_report_size(dev_addr),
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
      generic_get_report(dev_addr, (uint8_t*) &usb_generic_report);
      break;

    case XFER_RESULT_FAILED:
      generic_get_report(dev_addr, (uint8_t*) &usb_generic_report); // ignore & continue
      break;

    default :
    break;
  }
}
void tuh_hid_generic_isr(uint8_t dev_addr, xfer_result_t event) { generic_isr(usb_hcd_of(dev_addr), dev_addr, event); }

static void msc_isr(int hcd, uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes)
{
  (void) hcd;  (void) dev_addr;  (void) event;  (void) xferred_bytes;
}

void tuh_msc_isr(uint8_t dev_addr, xfer_result_t event, uint32_t xferred_bytes)
{ msc_isr(usb_hcd_of(dev_addr), dev_addr, event, xferred_bytes); }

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

  int res;
  if ((res = f_mount(&fatfs[logical_vol], usb_drives[logical_vol].name, 1)) != FR_OK) {
    printf("mount failed, %d\n", res);
  }
}

void tuh_msc_mounted_cb(uint8_t dev_addr) { msc_mounted_cb(usb_hcd_of(dev_addr), dev_addr); }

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
}

void tuh_msc_unmounted_cb(uint8_t dev_addr) { msc_unmounted_cb(usb_hcd_of(dev_addr), dev_addr); }

#include "fatfs/diskio.h"

// The MSC read/write calls only queue the transfer; the OHCI data stage runs
// to completion in ISR context. udelay() in the poll also stops GCC from
// folding the loop into an endless empty loop.
static void usb_wait_for_io_complete(uint8_t dev_addr)
{
  while (tuh_msc_is_busy(dev_addr))
    udelay(10);
}

DRESULT usb_disk_read ( BYTE pdrv, BYTE *buff, DWORD sector, UINT count )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  if (!dr->dev_addr)
    return RES_NOTRDY;

  usb_storage_flush_read(buff, count);

  if (tuh_msc_read10(dr->dev_addr, 0, buff, sector, count) != TUSB_ERROR_NONE)
    return RES_ERROR;

  usb_wait_for_io_complete(dr->dev_addr);
  return RES_OK;
}

DRESULT usb_disk_write ( BYTE pdrv, const BYTE *buff, DWORD sector, UINT count )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  if (!dr->dev_addr)
    return RES_NOTRDY;

  usb_storage_flush_write(buff, count);

  if (tuh_msc_write10(dr->dev_addr, 0, buff, sector, count) != TUSB_ERROR_NONE)
    return RES_ERROR;

  usb_wait_for_io_complete(dr->dev_addr);
  return RES_OK;
}

DSTATUS usb_disk_status(BYTE pdrv)
{
  return (&usb_drives[pdrv - 2])->dev_addr ? 0 : STA_NOINIT;
}

// fatfs calls this from f_mount(), right after msc_mounted_cb() recorded the
// dev_addr; a drive with a mounted device is ready.
DSTATUS usb_disk_initialize(BYTE pdrv)
{
  return (&usb_drives[pdrv - 2])->dev_addr ? 0 : STA_NOINIT;
}

DRESULT usb_disk_ioctl ( BYTE pdrv, BYTE cmd, void *buff )
{
  struct usb_drive_t *dr = &usb_drives[pdrv - 2];

  if (!dr->dev_addr)
    return RES_NOTRDY;

  switch (cmd) {
  case CTRL_SYNC:
    return RES_OK;

  case GET_SECTOR_COUNT:
  {
    uint32_t last_lba, block_size;
    if (tuh_msc_get_capacity(dr->dev_addr, &last_lba, &block_size) != TUSB_ERROR_NONE)
      return RES_ERROR;
    // f_mkfs()/f_fdisk() count 512-byte sectors and the MSC block size is 512
    // (usb.h), so the sector count is last_lba + 1.
    *(DWORD*)buff = last_lba + 1;
    return RES_OK;
  }

  case GET_BLOCK_SIZE:
    // A USB mass storage device has no known erase block; 1 sector is a valid,
    // unaligned choice for f_mkfs().
    *(DWORD*)buff = 1;
    return RES_OK;

  default:
    return RES_ERROR;
  }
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
    usb_hw_dump_ccu(port);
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
