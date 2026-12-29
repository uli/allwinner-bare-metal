// H616 (Cortex-A53 + GIC-400): the IRQ handler and the vector table.

#include <stdint.h>

#include "audio.h"
#include "board.h"   // BOARD-SPECIFIC: AWBM_BOARD_USB_HOST_PORTS
#include "dma.h"
#include "display.h"
#include "interrupts.h"
#include "ports.h"
#include "system.h"
#include "usb.h"     // usb_ohci_irq[]
#include "util.h"

// tinyusb OHCI handler; the controller index selects the host port (0 = USB1,
// or the USB0 OTG companion on a board that names AWBM_BOARD_USB_OTG_HOST).
void hal_hcd_isr(uint8_t controller);

extern uint32_t _ivt;

// The controller is pure MMIO, the Distributor at GICD_BASE and the CPU
// interface at GICC_BASE, driven exactly like the H3's GIC-400 through
// struct gicd_reg / struct gicc_reg. The core's CP15 "ICC_*" system registers
// must NOT be used here: they are the GICv3/GICv4 CPU interface, whose access
// GICCDISABLE removes when a GIC-400 is attached (DDI 0500J ch. 9 /
// Table A-4), so every "mrc/mcr p15, ..., c12, c12, n" is an Undefined
// Instruction at every EL.
// The GIC keeps a running priority from the GICC_IAR read until the GICC_EOIR
// write (EOImode = 0 does the priority drop and the deactivation), so every
// handler must do the IAR/EOI handshake; GICC is banked per core.

static inline uint32_t gic_read_iar(void)
{
  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
  return gicc->iar;
}

static inline void gic_write_eoir(uint32_t vector)
{
  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
  gicc->eoir = vector;
}

#define HSTIMER_BASE       0x03005000
#define HS_TMR_IRQ_STAS    (*(volatile uint32_t *)(HSTIMER_BASE + 0x04))

// External interrupt hook: called with the base address of the GPIO port
// whose pin interrupt (Pn_INT_STA) has already been acknowledged. There is
// no per-pin dispatch, so this default implementation is empty.
void __attribute__((weak)) hook_gpio_irq(uint32_t port_addr)
{
  (void)port_addr;
}

// Called when an interrupt is triggered
void __attribute__((interrupt("IRQ"))) interrupt(void)
{
  uint32_t vector = gic_read_iar();  // acknowledge, drops the running priority
  uint32_t eint_port = 0;            // port index of a pending pin interrupt

  switch (vector) {
  case HSTIMER0_IRQ: // system tick
    HS_TMR_IRQ_STAS = BIT(0); // W1C
    tick_counter++;
    break;

  case AUDIO_CODEC_DAC_IRQ: // codec TX FIFO empty (manual 3.8.1: 90)
    // Acknowledge first (AC_DAC_FIFOS bits 3:1 are W1C): the refill below
    // cannot always lift the FIFO above TXTL (no audio source running), and
    // the clear keeps the handler from re-entering immediately.
    AC_DAC_FIFOS = AC_DAC_FIFOS_TXE_INT | AC_DAC_FIFOS_TXU_INT |
		   AC_DAC_FIFOS_TXO_INT;
    audio_queue_samples();
    break;

  case DMA_IRQ: // H616 DMA controller (manual 3.8.1: SPI 74): one descriptor
    // of the HDMI audio ring has been transferred, so a period of the ring is
    // free again. Acknowledge the channel's package bit first (write-back to
    // clear, H616_User_Manual 3.9.6.3); the AudioHub line (SPI 56) stays
    // unused: the vendor driver paces the stream with the DMA request, not
    // with the FIFO-empty interrupt.
    dma_irq_clear(AHUB_HDMI_DMA_CHANNEL);
    if (audio_hdmi_enabled)
      audio_hdmi_dma_service();
    break;

  // Acknowledge only the TCON that fired: TCON_TV1 (LCD1) has its clock gate
  // closed and its reset asserted by h616_tcon_tv_init(), and touching a gated
  // Allwinner block can stall the bus.
  case LCD0_IRQ:
    // H616: the display vblank is the framework's 60 Hz tick (startup.c arms
    // it in display_set_mode() and documents it as the tick source); the boot
    // log's frame-rate line counts the same events.
    tick_counter++;
    // Clear the flag that fired (write 0 to clear): the GIC input is
    // edge-triggered here, so a flag left set means no further edge.
    LCD0_GINT0 &= ~(LCD0_GINT0_LINE_FLAG | LCD0_GINT0_VB_FLAG);
    hook_display_vblank();
    if (audio_hdmi_enabled)
      audio_hdmi_dma_service();  // idempotent catch-up net for the audio ring
    break;

  case LCD1_IRQ:
    tick_counter++;
    LCD1_GINT0 &= ~LCD0_GINT0_VB_FLAG;
    hook_display_vblank();
    if (audio_hdmi_enabled)
      audio_hdmi_dma_service();  // idempotent catch-up net for the audio ring
    break;

  // USB OHCI host controllers: usb_ohci_irq[] maps the controller index to
  // its OHCI IRQ (port 1 is the USB0 OTG companion on a board that names
  // AWBM_BOARD_USB_OTG_HOST). The tinyusb handler acknowledges the source
  // itself (HcInterruptStatus), the GICC_EOIR below is all the GIC needs.
  case USB0_OHCI_IRQ:
  case USB1_OHCI_IRQ:
  case USB2_OHCI_IRQ:
  case USB3_OHCI_IRQ:
    for (int c = 0; c < AWBM_BOARD_USB_HOST_PORTS; c++)
      if (usb_ohci_irq[c] == vector) {
        hal_hcd_isr(c);
        break;
      }
    break;

  case GPIOC_IRQ: eint_port = 2; break;
  case GPIOF_IRQ: eint_port = 5; break;
  case GPIOG_IRQ: eint_port = 6; break;
  case GPIOH_IRQ: eint_port = 7; break;
  case GPIOI_IRQ: eint_port = 8; break;

  case 1023: // spurious
  default:
    break;
  }

  if (eint_port) {
    uint32_t port = PIO_PORT(eint_port);
    gpio_irq_ack(port);
    hook_gpio_irq(port);
  }

  // A watchdog an earlier stage armed cannot be disarmed (WDOG_MODE_REG bit0
  // is R/W1S, manual 3.6.6.13), so every interrupt feeds it as "the
  // application is alive". The framework arms one only in sys_reset().
  if (sys_wdt_armed)
    sys_wdt_feed();

  // deactivate again (EOImode = 0: priority drop and deactivation)
  gic_write_eoir(vector);
}

// The exception vectors cannot be copied to 0x0 (the BROM is read-only
// there), so VBAR points to _ivt.
//
// The GIC setup below is the H3 setup: MMIO only, and GICC is banked per
// core, so every core programs its own CPU interface. The framework runs
// Non-secure (SCR.NS = 1) and therefore owns group 1: the group-0 (Secure)
// enable bits of GICD_CTLR / GICC_CTLR are RAZ/WI for it, and both are
// written, as the in-tree GIC-400 drivers do. For any write below to have an
// effect the interrupts must already sit in group 1 - GICD_IGROUPRn is
// Secure-only (DDI 0471B 3.2.1) and IHI0048B 3.4 makes the GIC ignore a
// Non-secure write to the state of a group-0 interrupt - so the grouping is
// done at EL3: boot.S's el3_handover_to_el1, which every H616 entry goes
// through, and the EL3 path of aarch64_shim.S.
//
// No CP15 "ICC_*" access anywhere in this file: those registers are not
// implemented on this SoC, and every "mrc/mcr p15, ..., c12, c12, n" is an
// Undefined Instruction at every EL (see the comment at the top of this
// file).

void __attribute__((no_sanitize("all"))) install_ivt()
{
  asm volatile("mcr p15, 0, %0, c12, c0, 0" : : "r"(&_ivt) : "memory"); // VBAR

  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;

  // Disable everything (U-Boot leaves its own sources enabled: EMAC, MMC,
  // ...); GICD_ICENABLER is W1C. The GICD_IGROUPR write selects group 1 on
  // the H3 and is ignored on this SoC (Secure-only register, RAZ/WI for a
  // Non-secure access), where the EL3 hand-off hands the grouping over.
  for (int i = 0; i < 32; ++i) {
    gicd->icenabler[i]  = 0xffffffff;
    gicd->igroupr[i]    = 0xffffffff;
  }
  // Level-high for every SPI: the GIC-400 resets GICD_ICFGRn (0xC08-0xC7C) to
  // 0x55555555 = edge (DDI 0471B 3.3), and the Allwinner sources are status
  // bits that are already set when a driver enables them (TCON vblank flag,
  // audio hub TX FIFO empty), so an edge never arrives.  icfgr[0] (SGIs) and
  // icfgr[1] (PPIs) are read-only, the SPI groups start at icfgr[2].
  for (int i = 2; i < 32; ++i)
    gicd->icfgr[i] = 0;
  // Lowest priority for every interrupt; writes to unimplemented interrupt
  // IDs are ignored, and the SGI/PPI target bytes are read-only in the
  // GIC-400 (DDI 0471B 3.1, note h), so their target stays as configured.
  for (int i = 0; i < 1024; ++i) {
    gicd->ipriorityr[i] = 0x80;
    gicd->itargetsr[i]  = 1;
  }
  // GICD_CTLR: bit 1 EnableGrp1NS is the enable of the group this framework
  // uses, bit 0 EnableGrp0 is the Secure group's enable and RAZ/WI for a
  // Non-secure access. Writing both is what the in-tree GIC-400 drivers do
  // (u-boot/arch/arm/lib/gic_64.S, GICD_ENABLE in linux-6.1.55).
  gicd->ctlr = BIT(1) | BIT(0);

  // CPU interface, MMIO as on H3. In the Non-secure copy of GICC_CTLR
  // (IHI0048B 4.4.1, Figure 4-23) bit 0 is EnableGrp1, the enable of the group
  // this framework uses; bits 4:1 are reserved in that view.
  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
  gicc->ctlr = BIT(1) | BIT(0);
  // This takes effect only if the EL3 hand-off of this core put bit 7 into
  // GICC_PMR: IHI0048B 4.4.2 MaskRegWrite() ignores a Non-secure write while
  // bit 7 is 0, and the reset value 0 "masks all interrupts from being
  // signaled" (IHI0048B 3.3.2). The priming write is in boot.S's
  // el3_handover_to_el1, which every H616 core performs on its way to EL1,
  // and in the EL3 path of aarch64_shim.S.
  gicc->pmr  = 0xff;  // signal every interrupt: the distributor default set
                      // above is 0x80, the drivers use 1 (FIQ) and 2 (IRQ)
  // GICC_CTLR.EOImode and GICC_BPR are left at their Non-secure reset values
  // (EOImode = 0: GICC_EOIR does the priority drop and the deactivation;
  // BPR = 3 puts the framework's priorities 1 and 2 in different preemption
  // groups, so an FIQ preempts an IRQ).
  asm volatile("dsb" ::: "memory");  // let the GIC writes reach the device

  asm("cpsie if;");  // Enable interrupts
}
