#ifndef __USB_H
#define __USB_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include <tusb.h>

/*
 * Host controller module base addresses.
 *
 * H3:   USB0 (OTG) at 0x01c1a000, the three host ports at 0x01c1b000,
 *       0x01c1c000, 0x01c1d000 - a uniform 0x1000 spacing. On a board that
 *       names AWBM_BOARD_USB_OTG_HOST (the M2 Zero) the first host port is
 *       the USB0 OTG companion instead of USB1 (usb.c maps it); its OHCI
 *       block and HCI interface sit at the same offsets as the other ports.
 * H616: the user manual (9.5.3 "USB Host Register List") puts the three host
 *       ports at 0x05200000, 0x05310000 and 0x05311000 - NOT uniformly
 *       spaced (ports 2 and 3 share one 0x10000 block), so the H3 formula
 *       must not be used. The OTG companion is 0x05100000 (PHY control) /
 *       0x05101000 (its EHCI/OHCI + HCI interface); on a board that names
 *       AWBM_BOARD_USB_OTG_HOST (the H96 Max) it is host port 1 instead of
 *       being left to the device mode, and its OHCI block and HCI interface
 *       sit at the same offsets as the other ports.
 *
 * The layout *inside* a host module is the same on both SoCs (H616 manual
 * 9.5.3 / 9.5.6): +0x000 EHCI, +0x400 OHCI, +0x800 HCI interface (AHB burst
 * configuration, ULPI bypass), +0x810 PHY control (bit 3 SIDDQ = PHY power
 * down, resets to 1 and has to be cleared; on H3 the equivalent bit is 1).
 */
#ifdef AWBM_PLATFORM_h3
#define USB0_BASE 0x01C1A000
#define USB1_BASE 0x01C1B000
#define USB2_BASE 0x01C1C000
#define USB3_BASE 0x01C1D000
#elif defined(AWBM_PLATFORM_h616)
#define USB0_BASE 0x05101000		// OTG companion; host port 1 on an OTG_HOST board
#define USB1_BASE 0x05200000
#define USB2_BASE 0x05310000
#define USB3_BASE 0x05311000
#else
#error "AWBM_PLATFORM_h3 or AWBM_PLATFORM_h616 must be defined"
#endif

/* OHCI register block of a host port: module base + 0x400. */
#define USB1_OHCI_BASE             (USB1_BASE + 0x400)
#define USB2_OHCI_BASE             (USB2_BASE + 0x400)
#define USB3_OHCI_BASE             (USB3_BASE + 0x400)

#define USB1_E_CAPLENGTH           *(volatile uint8_t  *)(USB1_BASE + 0x000)
#define USB1_E_HCIVERSION          *(volatile uint16_t *)(USB1_BASE + 0x002)
#define USB1_E_HCSPARAMS           *(volatile uint32_t *)(USB1_BASE + 0x004)
#define USB1_E_HCCPARAMS           *(volatile uint32_t *)(USB1_BASE + 0x008)
#define USB1_E_HCSPPORTROUTE       *(volatile uint32_t *)(USB1_BASE + 0x00C)

#define USB1_E_USBCMD              *(volatile uint32_t *)(USB1_BASE + 0x010)
#define USB1_E_USBSTS              *(volatile uint32_t *)(USB1_BASE + 0x014)
#define USB1_E_USBINTR             *(volatile uint32_t *)(USB1_BASE + 0x018)
#define USB1_E_FRINDEX             *(volatile uint32_t *)(USB1_BASE + 0x01C)
#define USB1_E_CTRLDSSEGMENT       *(volatile uint32_t *)(USB1_BASE + 0x020)
#define USB1_E_PERIODICLISTBASE    *(volatile uint32_t *)(USB1_BASE + 0x024)
#define USB1_E_ASYNCLISTADDR       *(volatile uint32_t *)(USB1_BASE + 0x028)
#define USB1_E_CONFIGFLAG          *(volatile uint32_t *)(USB1_BASE + 0x050)
#define USB1_E_PORTSC              *(volatile uint32_t *)(USB1_BASE + 0x054)

#define USB1_O_HCREVISION          *(volatile uint32_t *)(USB1_BASE + 0x400)
#define USB1_O_HCCONTROL           *(volatile uint32_t *)(USB1_BASE + 0x404)
#define USB1_O_HCCOMMANDSTATUS     *(volatile uint32_t *)(USB1_BASE + 0x408)
#define USB1_O_HCINTERRUPTSTATUS   *(volatile uint32_t *)(USB1_BASE + 0x40C)
#define USB1_O_HCINTERRUPTENABLE   *(volatile uint32_t *)(USB1_BASE + 0x410)
#define USB1_O_HCINTERRUPTDISABLE  *(volatile uint32_t *)(USB1_BASE + 0x414)

#define USB1_O_HCHCCA              *(volatile uint32_t *)(USB1_BASE + 0x418)
#define USB1_O_HCPERIODCURRENTED   *(volatile uint32_t *)(USB1_BASE + 0x41C)
#define USB1_O_HCCONTROLHEADED     *(volatile uint32_t *)(USB1_BASE + 0x420)
#define USB1_O_HCCONTROLCURRENTED  *(volatile uint32_t *)(USB1_BASE + 0x424)
#define USB1_O_HCBULKHEADED        *(volatile uint32_t *)(USB1_BASE + 0x428)
#define USB1_O_HCBULKCURRENTED     *(volatile uint32_t *)(USB1_BASE + 0x42C)
#define USB1_O_HCDONEHEAD          *(volatile uint32_t *)(USB1_BASE + 0x430)

#define USB1_O_HCFMINTERVAL        *(volatile uint32_t *)(USB1_BASE + 0x434)
#define USB1_O_HCFMREMAINING       *(volatile uint32_t *)(USB1_BASE + 0x438)
#define USB1_O_HCFMNUMBER          *(volatile uint32_t *)(USB1_BASE + 0x43C)
#define USB1_O_HCPERIODDICSTART    *(volatile uint32_t *)(USB1_BASE + 0x440)
#define USB1_O_HCLSTHRESHOLD       *(volatile uint32_t *)(USB1_BASE + 0x444)

#define USB1_O_HCRHDESCRIPTORA     *(volatile uint32_t *)(USB1_BASE + 0x448)
#define USB1_O_HCRHDESCRIPTORB     *(volatile uint32_t *)(USB1_BASE + 0x44C)
#define USB1_O_HCRHSTATUS          *(volatile uint32_t *)(USB1_BASE + 0x450)
#define USB1_O_HCRHPORTSTATUS      *(volatile uint32_t *)(USB1_BASE + 0x454)

#define USB1_HCI_ICR               *(volatile uint32_t *)(USB1_BASE + 0x800)
#define USB1_HSIC_STATUS           *(volatile uint32_t *)(USB1_BASE + 0x804)
#define USB1_HCI_UNK1              *(volatile uint32_t *)(USB1_BASE + 0x810)

#define USB2_HCI_ICR               *(volatile uint32_t *)(USB2_BASE + 0x800)
#define USB2_HSIC_STATUS           *(volatile uint32_t *)(USB2_BASE + 0x804)
#define USB2_HCI_UNK1              *(volatile uint32_t *)(USB2_BASE + 0x810)

#define USB3_HCI_ICR               *(volatile uint32_t *)(USB3_BASE + 0x800)
#define USB3_HSIC_STATUS           *(volatile uint32_t *)(USB3_BASE + 0x804)
#define USB3_HCI_UNK1              *(volatile uint32_t *)(USB3_BASE + 0x810)

// Most host ports a board can wire up: the three HOST controllers plus the
// USB0 OTG companion (host port 1 on a board that names
// AWBM_BOARD_USB_OTG_HOST). Boards with three host ports leave the OTG slot
// unused; the tables are sized for the maximum.
#define USB_HOST_PORT_MAX 4

// Module base address of each host port, indexed by port number - 1. The H3
// modules are uniformly spaced, the H616's (0x05200000, 0x05310000,
// 0x05311000) are not, so the H3 formula "USB0_BASE + n * 0x1000" must not
// be used; a table serves both SoCs.
extern const uint32_t usb_port_base[USB_HOST_PORT_MAX];

// OHCI interrupt number of each host port, indexed by port number - 1; the
// platform files define it.
extern const uint8_t usb_ohci_irq[USB_HOST_PORT_MAX];

/*
 * Clock, reset and PHY bring-up of the host ports is SoC-specific: the H3 has
 * one bus gating register plus a SYSCON USBPHY_CFG, the H616 one clock
 * register per port in the CCU (and the board's VBUS switches). usb_h3.c /
 * usb_h616.c implement this hook; everything else in usb.c - tinyusb / diskio
 * init, the interrupt plumbing, the class callbacks and the mass storage
 * dispatch - is shared.
 */
void usb_hw_init();

// Gates and clocks of one host port, the first line usb_dump_status() prints.
void usb_hw_dump_ccu(int port);

/*
 * Cache maintenance around an MSC data transfer: usb_h616.c flushes the
 * write-back D-cache (the USB master does not snoop it), the H3 has nothing
 * to do. "count" counts 512-byte fatfs sectors.
 */
void usb_storage_flush_read(const void *buff, unsigned int count);
void usb_storage_flush_write(const void *buff, unsigned int count);

void usb_init();
void usb_task();

/*
 * VBUS of a host port is switched by a board-level regulator, usually a GPIO,
 * so the pin is board data, not SoC data. The platform files have a weak
 * default (H616: PC16 active high, the OrangePi Zero2 regulator; H3: the
 * Type-A ports are hard-wired on) which applications override.
 */
void usb_vbus_enable(int port);

/*
 * Enumeration events of a host port (hcd = 1..3). usb.c has weak defaults
 * that print them, so "did the device enumerate, and if not, why" is on the
 * console without any application code; an application overrides a hook to
 * react to the device. hook_usb_device_failed() is reached when tinyusb
 * detects a device on a port and then aborts its enumeration.
 */
void hook_usb_device_attached(int hcd, const tusb_desc_device_t *desc);
void hook_usb_device_enumerated(int hcd, uint8_t dev_addr);
void hook_usb_device_failed(int hcd, tusb_error_t error);

/*
 * Console snapshot of the host ports: the gates and clocks, the controller
 * and root hub port state of each port and the devices tinyusb enumerated.
 */
void usb_dump_status(void);

/*
 * Cycle the root hub port power of one host port: the attach edge of a
 * device that was already plugged when the controller came up can be lost,
 * and re-powering the port is what makes it show up as a connect.
 */
void usb_port_power_cycle(int port);

bool usb_keyboard_set_leds(int hcd, uint8_t dev_addr, uint8_t leds);

void hook_usb_keyboard_mounted(int hcd, uint8_t dev_addr);
void hook_usb_keyboard_unmounted(int hcd, uint8_t dev_addr);
void hook_usb_keyboard_report(int hcd, uint8_t dev_addr, hid_keyboard_report_t *);
void hook_usb_mouse_report(int hcd, uint8_t dev_addr, hid_mouse_report_t *r);
void hook_usb_generic_report(int hcd, uint8_t dev_addr, hid_generic_report_t *data);

typedef struct {
    int hcd;
    uint8_t dev_addr;
    uint8_t *report_desc;
    int report_desc_len;
    int report_len;
    uint16_t vendor_id;
    uint16_t product_id;
} usb_generic_device_t;

void hook_usb_generic_mounted(const usb_generic_device_t *dev);
void hook_usb_generic_unmounted(const usb_generic_device_t *dev);

#ifdef __cplusplus
}
#endif

#endif

