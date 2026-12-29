// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// H616 (sun50i) USB host backend: the per-port clock, reset and PHY
// bring-up. Compiled for the H616 only; the tinyusb init, the class callbacks
// and the mass storage dispatch are shared in usb.c.

#include <stdint.h>

#include "usb.h"
#include "ccu.h"
#include "ports.h"
#include "board.h"  // BOARD-SPECIFIC: VBUS regulator and port count
#include "system.h"
#include "util.h"
#include "mmu.h"
#include "interrupts.h"

// usb.c: the OHCI ownership hand-over, returns non-zero if HcControl's
// InterruptRouting bit is still set afterwards.
bool usb_ohci_take_ownership(uint32_t module_base);

// The controller index of a module base: 0 = the USB0 OTG companion, 1..3 =
// HOST1..3. The H616 host modules are not uniformly spaced, so the CCU's
// per-controller gate / reset / clock bits are looked up from the base instead
// of being computed from the framework port number (the two differ once the
// OTG companion is host port 1).
static int usb_ctrl_of_base(uint32_t base)
{
  if (base == USB0_BASE) return 0;
  if (base == USB1_BASE) return 1;
  if (base == USB2_BASE) return 2;
  if (base == USB3_BASE) return 3;
  return -1;
}

// OHCI interrupt numbers of the host ports (interrupts.h, manual 3.8.1). On a
// board that names AWBM_BOARD_USB_OTG_HOST the first port is the OTG companion
// (its OHCI is USB0_OHCI_IRQ).
const uint8_t usb_ohci_irq[USB_HOST_PORT_MAX] = {
#if AWBM_BOARD_USB_OTG_HOST
  USB0_OHCI_IRQ,
  USB1_OHCI_IRQ,
  USB2_OHCI_IRQ,
  USB3_OHCI_IRQ,
#else
  USB1_OHCI_IRQ,
  USB2_OHCI_IRQ,
  USB3_OHCI_IRQ,
  USB3_OHCI_IRQ,	// unused: the board has three host ports
#endif
};

/*
 * Weak default: VBUS of a host port is switched by a board regulator, so the
 * port, the pin and the active level are board data (board.h). A board
 * without a switch sets AWBM_BOARD_USB_VBUS_ENABLED to 0, an application can
 * override this function.
 */
void __attribute__((weak)) usb_vbus_enable(int port)
{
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
}

// The OHCI data stage DMAs into / from the fatfs application buffer, and the
// USB master does not snoop the write-back cache, so the range has to be
// maintained by hand: clean + invalidate before a read (the clean keeps the
// neighbours of the first and the last partial cache line), clean before a
// write. "count" counts 512-byte fatfs sectors (FF_MIN_SS == FF_MAX_SS ==
// 512 in fatfs/ffconf.h), which is also the MSC backend's block size.
void usb_storage_flush_read(const void *buff, unsigned int count)
{
  mmu_flush_dcache_range((void *)buff, count * 512, MMU_DCACHE_CLEAN_INVALIDATE);
}

void usb_storage_flush_write(const void *buff, unsigned int count)
{
  mmu_flush_dcache_range((void *)buff, count * 512, MMU_DCACHE_CLEAN);
}

void usb_hw_dump_ccu(int port)
{
  int ctrl = usb_ctrl_of_base(usb_port_base[port - 1]);
  printf("usb%d: ccu bgr %08lx clk %08lx\n", port,
         (unsigned long)USB_BGR_REG, (unsigned long)USBn_CLK_REG(ctrl));
}

// Linux powers PHY2 before every non-PHY2 init (needs_phy2_siddq): the
// shared analog circuit in PHY2 must be running for the other PHYs to
// work. Enable PHY2's clock, deassert its reset, open the EHCI2 bus gate
// (the PMU register window at 0x05310800 needs it), then clear SIDDQ.
static void h616_phy2_power_up(void)
{
  USB_BGR_REG |= BIT(6);	// EHCI2 bus clock (pmu2_clk)
  uint32_t clk = USB2_CLK_REG;
  clk |= BIT(29) | BIT(30);	// PHY2 clock + deassert reset
  USB2_CLK_REG = clk;
  udelay(1000);
  *(volatile uint32_t *)(USB2_BASE + 0x810) = 0;	// clear PHY2 SIDDQ
}

// Bring-up of one host port; the H616 equivalent of the H3 sequence in
// usb_h3.c:
//  - open the bus gates and de-assert the resets of the port in
//    USB_BGR_REG: OHCI gate bit ctrl, EHCI gate bit 4+ctrl, OHCI reset bit
//    16+ctrl, EHCI reset bit 20+ctrl. The gate / reset index is the index of
//    the controller (usb_ctrl_of_base), not of the framework port: on a board
//    that names AWBM_BOARD_USB_OTG_HOST the first port is the OTG companion
//    (handled by h616_otg_host_init), so port 2 is HOST1 (the module at
//    0x05200000, IRQ 61). Reading a gated block stalls the AHB, so this has
//    to happen before any module register is touched.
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
//    +0x810) resets to 1. Each port clears its own SIDDQ here; PHY2's
//    SIDDQ is cleared separately by h616_phy2_power_up() before every
//    non-PHY2 init (Linux needs_phy2_siddq).
//  - configure the AHB master (INCR8, INCR4, INCRX align) and select the
//    UTMI (non-ULPI) PHY interface in the HCI interface register
//    (module +0x800), exactly as the H3 code does.
//  - take the OHCI core away from the "SMM" owner (HcControl.InterruptRouting).
// The PHY has to be running before the OHCI core is reset, and tinyusb's
// ohci init() performs that reset right after usb_init().
static void h616_usb_port_init(int port)
{
  uint32_t base = usb_port_base[port - 1];
  int ctrl = usb_ctrl_of_base(base);
  uint32_t clk;

  USB_BGR_REG |= BIT(ctrl) | BIT(4 + ctrl) |
                 BIT(16 + ctrl) | BIT(20 + ctrl);

  clk = USBn_CLK_REG(ctrl);
  clk &= ~(BIT(24) | BIT(25));
  clk |= BIT(29) | BIT(30) | BIT(31);
  USBn_CLK_REG(ctrl) = clk;

  udelay(1000);

  // Linux powers PHY2 before every non-PHY2 init (needs_phy2_siddq).
  if (base != USB2_BASE)
    h616_phy2_power_up();

  // Before the PHY / HCI window is set up: taking ownership may hard-reset the
  // module, which also clears those registers.
  // The H616's firmware leaves IR set (HcControl read 0x101 after the init
  // writes, and HcInterruptEnable stayed 0), and the H616 core has no
  // OwnershipChange interrupt-enable bit (HcInterruptEnable 30:7 is
  // reserved), so nothing acknowledges the request: a software reset keeps IR
  // while a hardware reset clears HcControl (manual 9.5.5.2 / 9.5.5.3) -
  // hence the module reset.
  if (usb_ohci_take_ownership(base)) {
    USB_BGR_REG &= ~BIT(16 + ctrl);	// hard reset, clears HcControl
    udelay(10);
    USB_BGR_REG |= BIT(16 + ctrl);
    udelay(10);
    if (*(volatile uint32_t *)(base + 0x404) & BIT(8))
      printf("usb: port at 0x%lx keeps HcControl.InterruptRouting set, HcControl 0x%08lx\n",
             (unsigned long)base,
             (unsigned long)*(volatile uint32_t *)(base + 0x404));
  }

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

// ---------------------------------------------------------------------------
// USB0 OTG companion as a host port (AWBM_BOARD_USB_OTG_HOST, the H96 Max).
//
// PHY0 dual-routes its D+/D- lines: to the MUSB controller in device mode, to
// the EHCI0/OHCI0 companions in host mode (OTGCTL bit 0; Linux
// phy-sun4i-usb.c sun4i_usb_phy0_reroute(), sun50i_h616_cfg phy0_dual_route).
// The framework has no device mode, so the port comes up as a fixed host. The
// PHY's ID/VBUS sense pins are not wired (Linux: "sunxi has the phy id/vbus
// pins not connected, so we use the force bits"), the state is forced through
// ISCR - ID low (A-device), VBUS high; on this board the VBUS rail is the
// board 5 V supply, present whenever the board is powered. The sun50i_h6_phy
// type needs no analogue tuning (that is only the older a83t/h3-style types);
// register values and order follow Linux.
// ---------------------------------------------------------------------------
#if AWBM_BOARD_USB_OTG_HOST

// PHY0's registers in the shared PHY control block (Linux REG_ISCR /
// REG_PHYCTL_A33 / REG_PHY_OTGCTL, the "phy_ctrl" of the usbphy node).
#define PHY0_ISCR       MEM(0x05100400 + 0x00)
#define PHY0_PHYCTL     MEM(0x05100400 + 0x10)
#define PHY0_OTGCTL     MEM(0x05100400 + 0x20)

#define PHY_CTL_VBUSVLDEXT  BIT(5)
#define PHY_CTL_SIDDQ       BIT(3)

// ISCR: the D+/D- and ID pull-ups, and the forced ID/VBUS state (the two
// force fields are 2 bits wide, so they are written through a mask).
#define ISCR_DPDM_PULLUP_EN BIT(16)
#define ISCR_ID_PULLUP_EN   BIT(17)
#define ISCR_FORCE_ID_MASK  (3 << 14)
#define ISCR_FORCE_ID_LOW   (2 << 14)
#define ISCR_FORCE_VBUS_MASK (3 << 12)
#define ISCR_FORCE_VBUS_HIGH (3 << 12)

// OTGCTL bit 0: 1 routes PHY0 to the MUSB (device mode), 0 to EHCI0/OHCI0.
#define OTGCTL_ROUTE_MUSB BIT(0)

static void h616_otg_host_init(int port)
{
  // The same disable/enable sequence as the host ports: the companions and
  // PHY0 come up from a defined state whatever the boot loader left behind.
  // Gates and resets: OHCI0 / EHCI0 / OTG (USB_BGR_REG bits 0/4/8 and
  // 16/20/24); PHY0 clock and reset and the 12 MHz OHCI clock (USB0_CLK_REG).
  USB_BGR_REG  &= ~(BIT(0) | BIT(4) | BIT(8) | BIT(16) | BIT(20) | BIT(24));
  USB0_CLK_REG &= ~(BIT(29) | BIT(30) | BIT(31));
  udelay(10000);

  USB_BGR_REG |= BIT(0) | BIT(4) | BIT(8) | BIT(16) | BIT(20) | BIT(24);
  uint32_t clk = USB0_CLK_REG;
  clk &= ~(BIT(24) | BIT(25));	// OHCI0_12M_SRC_SEL = 0
  clk |= BIT(29) | BIT(30) | BIT(31);
  USB0_CLK_REG = clk;
  udelay(10000);	// let the clocks and resets settle before the first access

  // Linux powers PHY2 before every non-PHY2 init (needs_phy2_siddq).
  h616_phy2_power_up();

  // HCI interface / PHY control window (pmu0 at module +0x800): bursts +
  // UTMI (non-ULPI) PHY, SIDDQ off - the same values the host ports use.
  *(volatile uint32_t *)(USB0_BASE + 0x800) = 0x701;
  *(volatile uint32_t *)(USB0_BASE + 0x810) = 0;

  // PHY0 as a fixed host: VBUS externally supplied, SIDDQ off, pull-ups on,
  // ID forced low / VBUS forced high.
  uint32_t phyctl = PHY0_PHYCTL;
  phyctl |= PHY_CTL_VBUSVLDEXT;
  phyctl &= ~PHY_CTL_SIDDQ;
  PHY0_PHYCTL = phyctl;

  uint32_t iscr = PHY0_ISCR;
  iscr &= ~(ISCR_FORCE_ID_MASK | ISCR_FORCE_VBUS_MASK);
  PHY0_ISCR = iscr | ISCR_DPDM_PULLUP_EN | ISCR_ID_PULLUP_EN |
               ISCR_FORCE_ID_LOW | ISCR_FORCE_VBUS_HIGH;

  // Route PHY0's D+/D- to the EHCI0/OHCI0 companions instead of the MUSB.
  PHY0_OTGCTL &= ~OTGCTL_ROUTE_MUSB;

  // Take the OHCI core away from the "SMM" owner, as the host ports do.
  if (usb_ohci_take_ownership(USB0_BASE)) {
    USB_BGR_REG &= ~BIT(16);	// hard reset, clears HcControl
    udelay(10);
    USB_BGR_REG |= BIT(16);
    udelay(10);
    if (*(volatile uint32_t *)(USB0_BASE + 0x404) & BIT(8))
      printf("usb: port at 0x%lx keeps HcControl.InterruptRouting set, HcControl 0x%08lx\n",
             (unsigned long)USB0_BASE,
             (unsigned long)*(volatile uint32_t *)(USB0_BASE + 0x404));
  }

  udelay(50000);	// give the PHY time to settle before the OHCI checks

  printf("usb%d: HcRevision 0x%02x HcControl 0x%08lx HcCommandStatus 0x%08lx\n", port,
         *(volatile uint8_t *)(USB0_BASE + 0x400),
         (unsigned long)*(volatile uint32_t *)(USB0_BASE + 0x404),
         (unsigned long)*(volatile uint32_t *)(USB0_BASE + 0x408));
}

#endif  // AWBM_BOARD_USB_OTG_HOST

void usb_hw_init(void)
{
  // BOARD-SPECIFIC (board.h): the number of host ports the board wires up.
  for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++) {
#if AWBM_BOARD_USB_OTG_HOST
    // The USB0 OTG companion needs the PHY0 host routing above; the HOST
    // ports do not.
    if (usb_port_base[port - 1] == USB0_BASE) {
      h616_otg_host_init(port);
      usb_vbus_enable(port);
      continue;
    }
#endif
    h616_usb_port_init(port);
    usb_vbus_enable(port);
  }
}
