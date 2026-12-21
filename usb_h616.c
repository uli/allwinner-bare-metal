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

// OHCI interrupt numbers of the host ports (interrupts.h, manual 3.8.1).
const uint8_t usb_ohci_irq[3] = { USB1_OHCI_IRQ, USB2_OHCI_IRQ, USB3_OHCI_IRQ };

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
  printf("usb%d: ccu bgr %08lx clk %08lx\n", port,
         (unsigned long)USB_BGR_REG, (unsigned long)USBn_CLK_REG(port));
}

// Bring-up of one host port (port = 1..3); the H616 equivalent of the H3
// sequence in usb_h3.c:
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
  // The H616's firmware leaves IR set (HcControl read 0x101 after the init
  // writes, and HcInterruptEnable stayed 0), and the H616 core has no
  // OwnershipChange interrupt-enable bit (HcInterruptEnable 30:7 is
  // reserved), so nothing acknowledges the request: a software reset keeps IR
  // while a hardware reset clears HcControl (manual 9.5.5.2 / 9.5.5.3) -
  // hence the module reset.
  if (usb_ohci_take_ownership(base)) {
    USB_BGR_REG &= ~BIT(16 + port);	// hard reset, clears HcControl
    udelay(10);
    USB_BGR_REG |= BIT(16 + port);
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

void usb_hw_init(void)
{
  // BOARD-SPECIFIC (board.h): the number of host ports the board wires up.
  for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++) {
    h616_usb_port_init(port);
    usb_vbus_enable(port);
  }
}
