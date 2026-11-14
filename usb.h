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
 *       0x01c1c000, 0x01c1d000 - a uniform 0x1000 spacing, which is why the
 *       H3 code can derive a port address as "USB0_BASE + 0x400 + n*0x1000".
 * H616: the user manual (9.5.3 "USB Host Register List") puts the three host
 *       ports at 0x05200000, 0x05310000 and 0x05311000 - NOT uniformly
 *       spaced (ports 2 and 3 share one 0x10000 block), so the H3 formula
 *       must not be used. mainline's sun50i-h616.dtsi confirms it:
 *       ehci1 = 0x05200000, ohci1 = 0x05200400, and the "pmu1" syscon of the
 *       USB PHY is 0x05200800. The OTG port is 0x05100000 (PHY registers) /
 *       0x05101000 (MUSB + its EHCI/OHCI); this driver never uses it as a
 *       host, the framework has three host ports on both SoCs.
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

// SYSCON USB_PHY_CFG register, H3 only (the H616 has no such register; its
// per-port PHY/clock control lives in the CCU, see USB1_CLK_REG in ccu.h).
#define USB_PHY_CFG                *(volatile uint32_t *)0x01c19410
#elif defined(AWBM_PLATFORM_h616)
#define USB0_BASE 0x05101000		// OTG controller; not used as a host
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

/* The tinyusb OHCI driver is instantiated once per host port: the wrappers
 * tinyusb/src/host/ohci/ohci1.c .. ohci3.c define "USB" to 1, 2 or 3, and
 * AWBM_OHCI_BASE_FOR(USB) has to select the matching module above. The
 * macro name that gets pasted must *end* with the port number: pasting "1"
 * onto "_OHCI_BASE" yields the token "1_OHCI_BASE" (a number with an
 * invalid suffix), not "USB1_OHCI_BASE", so the paste-friendly aliases
 * AWBM_OHCI_BASE_1..3 are defined next to the readable USBn_OHCI_BASE
 * names. AWBM_PASTE() expands its arguments - that is how "USB" becomes 1 -
 * and AWBM_PASTE2() does the pasting; the two levels are required so that
 * the expansion happens before the paste. */
#define AWBM_PASTE2(a, b)     a##b
#define AWBM_PASTE(a, b)      AWBM_PASTE2(a, b)
#define AWBM_OHCI_BASE_1      USB1_OHCI_BASE
#define AWBM_OHCI_BASE_2      USB2_OHCI_BASE
#define AWBM_OHCI_BASE_3      USB3_OHCI_BASE
#define AWBM_OHCI_BASE_FOR(n) AWBM_PASTE(AWBM_OHCI_BASE_, n)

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

void usb_init();
void usb_task();

/*
 * VBUS of a host port is switched by a board-level regulator, usually a
 * GPIO, so the pin is board data, not SoC data. usb.c defines a weak
 * default (H616: PC16, active high - the "usb1-vbus" enable gpio of the
 * OrangePi Zero2 and friends; H3: the Type-A ports are hard-wired on, so
 * the default does nothing there) which applications override with their
 * own definition.
 */
void usb_vbus_enable(int port);

bool usb_keyboard_set_leds(int hcd, uint8_t dev_addr, uint8_t leds);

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

