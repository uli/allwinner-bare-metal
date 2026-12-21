// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// H3 (sun8i) USB host backend: the clock, reset and PHY bring-up of the three
// host modules. Compiled for the H3 only; the tinyusb init, the class
// callbacks and the mass storage dispatch are shared in usb.c.

#include <stdint.h>

#include "usb.h"
#include "ccu.h"
#include "system.h"

// usb.c: the OHCI ownership hand-over, returns non-zero if HcControl's
// InterruptRouting bit is still set afterwards.
bool usb_ohci_take_ownership(uint32_t module_base);

// OHCI interrupt numbers of the host ports; the H3 drivers number their
// sources by hand (interrupts_h3.c dispatches 107/109/111 to hal_hcd_isr).
const uint8_t usb_ohci_irq[3] = { 107, 109, 111 };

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

// SYSCON USB_PHY_CFG register, H3 only (the H616 has no such register; its
// per-port PHY/clock control lives in the CCU, see USB1_CLK_REG in ccu.h).
#define USB_PHY_CFG                *(volatile uint32_t *)0x01c19410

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

void usb_hw_init(void) {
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

  for (int i = 0; i < 3; i++)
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
