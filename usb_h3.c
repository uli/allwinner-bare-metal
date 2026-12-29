// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// H3 (sun8i) USB host backend: the clock, reset and PHY bring-up of the host
// modules - USB1..3, or, on a board that names AWBM_BOARD_USB_OTG_HOST, the
// USB0 OTG companion. Compiled for the H3 only; the tinyusb init, the class
// callbacks and the mass storage dispatch are shared in usb.c.

#include <stdint.h>

#include "usb.h"
#include "ccu.h"
#include "board.h"  // BOARD-SPECIFIC: AWBM_BOARD_USB_OTG_HOST, port count
#include "system.h"

// usb.c: the OHCI ownership hand-over, returns non-zero if HcControl's
// InterruptRouting bit is still set afterwards.
bool usb_ohci_take_ownership(uint32_t module_base);

// OHCI interrupt numbers of the host ports; the H3 drivers number their
// sources by hand (datasheet interrupt table: 105 = the OTG companion OHCI0,
// 107/109/111 = OHCI1..3). interrupts_h3.c dispatches them to hal_hcd_isr.
const uint8_t usb_ohci_irq[USB_HOST_PORT_MAX] = {
#if AWBM_BOARD_USB_OTG_HOST
  105,  // the USB0 OTG companion OHCI, the board's host port 1
  107,
  109,
  111,
#else
  107,  // USB1 OHCI
  109,
  111,
  111,	// unused: the board has three host ports
#endif
};

// The H3's Type-A ports are hard-wired: no VBUS switch to enable. An
// application can override this weak default.
void __attribute__((weak)) usb_vbus_enable(int port)
{
  (void)port;
}

// The H3 needs no cache maintenance around an MSC transfer; the H616 does
// (see usb_h616.c).
void usb_storage_flush_read(const void *buff, unsigned int count)
{
  (void)buff;
  (void)count;
}

void usb_storage_flush_write(const void *buff, unsigned int count)
{
  (void)buff;
  (void)count;
}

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

// H3 shared PHY control block ("phy_ctrl" of the sun8i-h3-usb-phy node). The
// per-PHY analogue registers are reached through an indirect window at +0x10:
// bits 8:15 select the register, bit 7 is the data bit, bit 2*phy latches the
// write into the chosen PHY. Values are the ones Linux and u-boot program.
#define USB_PHY_CTRL_BASE 0x01C19400

static void h3_phy_tune(int phy, unsigned addr, unsigned data, int len)
{
  volatile uint32_t *reg  = (volatile uint32_t *)(USB_PHY_CTRL_BASE + 0x10);
  volatile uint8_t  *byte = (volatile uint8_t  *)(USB_PHY_CTRL_BASE + 0x10);
  unsigned usbc = 1u << (2 * phy);

  *reg = 0;
  for (int i = 0; i < len; i++) {
    unsigned v = *reg;
    *reg = (v & ~(0xffu << 8)) | ((addr + i) << 8);
    v = *byte;
    *byte = (uint8_t)((data & 1u) ? (v | 0x80u) : (v & ~0x80u)) & (uint8_t)~usbc;
    v = *byte;
    *byte = (uint8_t)(v | usbc);
    v = *byte;
    *byte = (uint8_t)(v & ~usbc);
    data >>= 1;
  }
}

// ---------------------------------------------------------------------------
// USB0 OTG companion as a host port (AWBM_BOARD_USB_OTG_HOST, the M2 Zero).
//
// PHY0 dual-routes its D+/D- lines: to the MUSB controller in device mode,
// to the EHCI0/OHCI0 companions in host mode (OTGCTL bit 0; Linux
// phy-sun4i-usb.c sun4i_usb_phy0_reroute(), sun8i_h3_cfg phy0_dual_route).
// The framework has no device mode, so the port comes up as a fixed host.
// The PHY's ID/VBUS sense pins are not wired on the H3 (Linux: "sunxi has
// the phy id/vbus pins not connected, so we use the force bits"), the state
// is forced through ISCR - ID low (A-device), VBUS high; on the M2 Zero the
// VBUS rail is common with the power-only connector and present whenever the
// board is powered. Register values and order follow Linux.
// ---------------------------------------------------------------------------
#if AWBM_BOARD_USB_OTG_HOST

// PHY0's own registers in the shared PHY control block (Linux REG_ISCR /
// REG_PHY_OTGCTL); the analogue registers go through the window above.
#define USB_PHY_ISCR       MEM(USB_PHY_CTRL_BASE + 0x00)
#define USB_PHY_OTGCTL     MEM(USB_PHY_CTRL_BASE + 0x20)

// ISCR bits: the D+/D- and ID pull-ups, and the forced ID/VBUS state (the
// two force fields are 2 bits wide, so they are written through a mask).
#define ISCR_DPDM_PULLUP_EN  BIT(16)
#define ISCR_ID_PULLUP_EN    BIT(17)
#define ISCR_FORCE_ID_MASK   (3 << 14)
#define ISCR_FORCE_ID_LOW    (2 << 14)
#define ISCR_FORCE_VBUS_MASK (3 << 12)
#define ISCR_FORCE_VBUS_HIGH (3 << 12)

// OTGCTL bit 0: 1 routes PHY0 to the MUSB (device mode), 0 to EHCI0/OHCI0.
#define OTGCTL_ROUTE_MUSB BIT(0)

// BUS_CLK_GATING0 / BUS_SOFT_RST0 bits of the OTG companions (datasheet
// 4.3.5.30 / 4.3.5.66): bit 24 EHCI0, bit 28 OHCI0; 1 = gate on / de-assert.
#define USBEHCI0_GATING BIT(24)
#define USBOHCI0_GATING BIT(28)

// The CCU's USBPHY_CFG register (ccu.h, 0x1C200CC): bit 0 USBPHY0_RST,
// bit 8 SCLK_GATING_USBPHY0, bit 16 SCLK_GATING_OTG_OHCI0 (datasheet
// 4.3.5.32).
#define USBPHY0_RST           BIT(0)
#define SCLK_GATING_USBPHY0   BIT(8)
#define SCLK_GATING_OTG_OHCI0 BIT(16)

// The companion's HCI interface / PHY control block (pmu0): +0x00 the same
// burst/ULPI-bypass enables USBn_HCI_ICR carries, +0x10 bit 1 SIDDQ (PHY
// power down, set at reset; Linux PHY_CTL_H3_SIDDQ).
#define USB0_PMU_BASE 0x01C1A800

static void h3_otg_host_init(void)
{
  // The same disable/enable sequence as the USB1..3 path below: the
  // companions and PHY0 come up from a defined state whatever the boot
  // loader left behind.
  BUS_CLK_GATING0 &= ~(USBOHCI0_GATING | USBEHCI0_GATING);
  BUS_SOFT_RST0   &= ~(USBOHCI0_GATING | USBEHCI0_GATING);
  USBPHY_CFG      &= ~(SCLK_GATING_OTG_OHCI0 | SCLK_GATING_USBPHY0 | USBPHY0_RST);
  udelay(10000);

  BUS_CLK_GATING0 |= USBEHCI0_GATING | USBOHCI0_GATING;
  BUS_SOFT_RST0   |= USBEHCI0_GATING | USBOHCI0_GATING;
  USBPHY_CFG      |= SCLK_GATING_OTG_OHCI0 | SCLK_GATING_USBPHY0 | USBPHY0_RST;
  udelay(10000);  // let the clocks and resets settle before the first access

  // PHY0 analogue tuning through the window (h3_phy_tune), the values Linux
  // programs for every PHY: 45 Ohm calibration, TX amplitude/rate,
  // disconnect threshold.
  h3_phy_tune(0, 0x28, 0x01, 1);
  h3_phy_tune(0, 0x20, 0x14, 5);
  h3_phy_tune(0, 0x2a, 3, 2);

  MEM(USB0_PMU_BASE + 0x00) = 0x00000701;	// burst / ULPI-bypass enables
  MEM(USB0_PMU_BASE + 0x10) &= ~BIT(1);		// SIDDQ off

  // Pull-ups, then force the OTG state machine into A-device/host mode.
  uint32_t iscr = USB_PHY_ISCR;
  iscr &= ~(ISCR_FORCE_ID_MASK | ISCR_FORCE_VBUS_MASK);
  USB_PHY_ISCR = iscr | ISCR_DPDM_PULLUP_EN | ISCR_ID_PULLUP_EN |
                 ISCR_FORCE_ID_LOW | ISCR_FORCE_VBUS_HIGH;

  // Route PHY0 to the EHCI0/OHCI0 companions.
  USB_PHY_OTGCTL &= ~OTGCTL_ROUTE_MUSB;

  // Give the PHY time to settle before the OHCI checks port status.
  udelay(50000);
}

#endif  // AWBM_BOARD_USB_OTG_HOST

void usb_hw_init(void) {
#if AWBM_BOARD_USB_OTG_HOST
  // The board's host port is the OTG companion; USB1..3 are not wired and
  // stay in reset.
  h3_otg_host_init();
#else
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
  udelay(10000);	// let PHY/OHCI clocks and resets settle before first access, as H616 does

  // Enable INCR16, INCR8, INCR4
  USB1_HCI_ICR  = 0x00000701;
  USB1_HCI_UNK1 = 0;
  USB2_HCI_ICR  = 0x00000701;
  USB2_HCI_UNK1 = 0;
  USB3_HCI_ICR  = 0x00000701;
  USB3_HCI_UNK1 = 0;

  for (int phy = 1; phy <= 3; phy++) {
    h3_phy_tune(phy, 0x20, 0x14, 5);	// TX amplitude / rate
    h3_phy_tune(phy, 0x2a, 3, 2);		// disconnect threshold
  }

  // Give the PHY time to settle after tuning before OHCI checks port status
  udelay(50000);
#endif

  for (int i = 0; i < AWBM_BOARD_USB_HOST_PORTS; i++)
    if (usb_ohci_take_ownership(usb_port_base[i]))
      printf("usb: port at 0x%lx keeps HcControl.InterruptRouting set, HcControl 0x%08lx\n",
             (unsigned long)usb_port_base[i],
             (unsigned long)*(volatile uint32_t *)(usb_port_base[i] + 0x404));
}

void usb_hw_dump_ccu(int port)
{
  printf("usb%d: ccu gating %08lx rst %08lx phy_cfg %08lx\n", port,
         (unsigned long)BUS_CLK_GATING0, (unsigned long)BUS_SOFT_RST0,
         (unsigned long)USBPHY_CFG);
}
