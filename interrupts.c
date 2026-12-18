#include <stdint.h>

#include "audio.h"
#include "display.h"
#include "interrupts.h"
#include "ports.h"
#include "system.h"
#include "uart.h"
#include "util.h"
#include "fixed_addr.h"

extern uint32_t _ivt;

void usb1_hal_hcd_isr(uint8_t hostid);
void usb2_hal_hcd_isr(uint8_t hostid);
void usb3_hal_hcd_isr(uint8_t hostid);

int irq_pending(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  if (gicd->ispendr[irq / 32] & (1 << (irq % 32)))
    return 1;
  return 0;
}

void irq_unpend(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  gicd->icpendr[irq / 32] = (1 << (irq % 32));
}

void __attribute__((weak)) hook_display_vblank(void)
{
}

// analog audio codec interrupt handler
extern void codec_fiq_handler(void);

#ifdef AWBM_PLATFORM_h616

// H616 (Cortex-A53 + GIC-400): the interrupt controller is pure
// memory-mapped I/O - Distributor at 0x03021000, CPU interface at
// 0x03022000. The H616 manual (2.2.6.4 / 3.8) describes the block as
// 0x03020000-0x0302FFFF and says "For complete GIC information, refer to the
// GIC PL400 technical reference manual and ARM GIC Architecture
// Specification V2.0" (PL400 = GIC-400, a GICv2 implementation);
// linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi describes it
// as compatible = "arm,gic-400" with reg = <0x03021000 0x1000>,
// <0x03022000 0x2000>, ... Both are ordinary RAM-like MMIO from AArch32 EL1,
// exactly like the H3's GIC-400, which the H3 path of this file drives
// through struct gicc_reg / struct gicd_reg. The GIC-400 CPU-interface
// register layout of the Cortex-A53 TRM (GICC_CTLR 0x000, GICC_PMR 0x004,
// GICC_BPR 0x008, GICC_IAR 0x00C, GICC_EOIR 0x010, ..., GICC_DIR 0x1000) is
// what struct gicc_reg in interrupts.h describes.
// The core's CP15 "ICC_*" system registers must NOT be used on this SoC:
// they are the Cortex-A53's GICv3/GICv4 CPU interface, which "interfaces
// with an external GICv3 or GICv4 interrupt distributor component" (DDI
// 0500J ch. 9) - the H616 attaches a GIC-400, and the TRM's configuration
// signal for that case is "GICCDISABLE: ... Drive this signal HIGH when
// using a legacy interrupt controller such as GIC-400 which does not support
// GICv3 or GICv4", which "at reset removes access to the memory-mapped and
// system GIC CPU Interface registers" (DDI 0500J Table A-4). Every
// "mrc/mcr p15, ..., c12, c12, n" is therefore an Undefined Instruction
// here, at EL3 as well as at EL1 - boot.S prints MPIDR[31:28], the "GIC CPU
// support" field that reports this configuration, at every H616 boot.
// The GIC keeps a "running priority" from the moment the interrupt is
// acknowledged by reading GICC_IAR until the priority drop / deactivation
// performed by writing GICC_EOIR (GICC_CTLR.EOImode = 0 does both), so the
// handler must do the IAR/EOI handshake. The CPU interface is banked per
// core, so every core acknowledges its own instance.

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

// External interrupt hook: called with the port base address of the port
// that has a pending pin interrupt (the Pn_INT_STA bits are already
// acknowledged). There is no per-pin dispatch, so this default
// implementation is empty; an application overrides it with a strong
// definition, and that one is the user of port_addr.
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
    // Acknowledge the codec FIFO interrupts first (AC_DAC_FIFOS bits 3:1 are
    // W1C): TXE_INT also clears itself when the FIFO is above the trigger
    // level again, but writing the clear makes sure the handler does not
    // re-enter immediately when the refill below cannot lift the FIFO above
    // TXTL (which happens when no audio source is running).
    AC_DAC_FIFOS = AC_DAC_FIFOS_TXE_INT | AC_DAC_FIFOS_TXU_INT |
		   AC_DAC_FIFOS_TXO_INT;
    audio_queue_samples();
    break;

  case HDMI_AUDIO_IRQ: // audio hub (SPI 56): the APBIF_TXDIF0 TX FIFO of the
		       // HDMI audio stream fell to its empty trigger level
		       // (only enabled by audio_ahub_start(), audio_i2s.c).
    // Acknowledge first: APBIF_TXnIRQ_STS bits 1:0 are W1C (manual 8.1.7.5);
    // the empty interrupt also clears itself once the FIFO is above the
    // trigger level again, so a refill that keeps the FIFO above the level
    // cannot re-trigger this handler immediately.
    AHUB_APBIF_TXIRQ_STS(0) = AHUB_APBIF_TXIRQ_STS_OI |
			      AHUB_APBIF_TXIRQ_STS_EI;
    if (audio_hdmi_enabled)
      audio_queue_samples();
    // Both outputs run together (audio_start(), audio_i2s.c): this handler
    // keeps the HDMI stream's audio hub FIFO full, the codec case above
    // (SPI 90) the analog DAC FIFO, and every refill writes the samples
    // hook_audio_get_sample() produces to *both* FIFOs, so the two outputs
    // stay sample-locked.
    break;

  case LCD0_IRQ:
  case LCD1_IRQ:
    tick_counter++;
    LCD0_GINT0 &= ~(1 << 14);
    LCD1_GINT0 &= ~(1 << 14);
    hook_display_vblank();
    break;

  // USB OHCI host controllers (one per port). The tinyusb handler
  // acknowledges the source itself (it writes HcInterruptStatus back), so
  // the GICC_EOIR at the end of this function is all the GIC needs.
  case USB1_OHCI_IRQ: usb1_hal_hcd_isr(0); break;
  case USB2_OHCI_IRQ: usb2_hal_hcd_isr(0); break;
  case USB3_OHCI_IRQ: usb3_hal_hcd_isr(0); break;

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

  // A watchdog an earlier stage armed, which sys_wdt_guard() (startup.c)
  // could not disarm because WDOG_MODE_REG bit0 is the documented R/W1S
  // (manual 3.6.6.13), is fed from here: every interrupt counts as "the
  // application is alive", and with the 16s interval that sys_wdt_guard()
  // picked, the 60Hz tick (HSTIMER0_IRQ / LCD0_IRQ above) feeds it 960 times
  // per interval. The framework arms the watchdog itself only in sys_reset().
  if (sys_wdt_armed)
    sys_wdt_feed();

  // deactivate again (EOImode = 0: priority drop and deactivation)
  gic_write_eoir(vector);
}

#else	// H3

// Called when an interrupt is triggered
void __attribute__((interrupt("IRQ"))) interrupt(void)
{
  // PL EINT (reset button)
  if (irq_pending(77)) {
    gpio_irq_ack(PORTL);
    sys_reset();
  }

  // digital audio
  if (irq_pending(HDMI_AUDIO_IRQ))
    audio_queue_samples();

#ifdef AWBM_PLATFORM_h3
  // analog audio
  if (irq_pending(82))
    codec_fiq_handler();
#endif

#ifdef AWBM_PLATFORM_h3
  // USB controllers
  if (irq_pending(107))
    usb1_hal_hcd_isr(0);

  if (irq_pending(109))
    usb2_hal_hcd_isr(0);

  if (irq_pending(111))
    usb3_hal_hcd_isr(0);
#endif

  // LCD controllers 0 and 1
  // NB: Only one of these will be enabled at any time.
  if (irq_pending(LCD0_IRQ)) {
    tick_counter++;
    LCD0_GINT0 &= ~(1 << 14);
    hook_display_vblank();
  }
  if (irq_pending(LCD1_IRQ)) {
    tick_counter++;
    LCD1_GINT0 &= ~(1 << 14);
    hook_display_vblank();
  }

#ifdef AWBM_PLATFORM_h3
  // RT-WB
  if (irq_pending(127)) {
    // XXX: notify somebody???
    DE_WB_STATUS |= 1;
  }
#endif
}

#endif	// AWBM_PLATFORM_h616

// XXX: Something is really wrong here.
// Enabling _any_ interrupt enables all of them, and disabling them does not
// seem to have any effect. This is not much of a problem in practice
// because the device drivers silence the interrupts at the source, but
// something needs fixing here.

void irq_enable(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
#ifdef AWBM_PLATFORM_h616
  // Keep the distributor enabled for the group this framework uses: a
  // GIC-400's GICD_CTLR is bit 0 EnableGrp0 (Secure, RAZ/WI for a
  // Non-secure access), bit 1 EnableGrp1NS, bit 2 ARE_S and bit 3 ARE_NS
  // (both fixed at 1 by the GIC's configuration and not writable), bit 4 RWP
  // (self-clearing) and RES0 above - see install_ivt(). The ARE bits
  // therefore cannot be destroyed by this write, and the value is the one
  // install_ivt() programs, so enabling one source never changes the mode of
  // the distributor. (The earlier value, BIT(5) | BIT(4) | BIT(2) | BIT(1),
  // came from the GICv3 bit numbering of a distributor this SoC does not
  // have; in GIC-400 numbering it is EnableGrp1NS plus RES0 / read-only /
  // self-clearing bits.)
  gicd->ctlr = BIT(1) | BIT(0);
#else
#ifdef GDBSTUB
  gicd->ctlr = BIT(1) | BIT(0);
#else
  gicd->ctlr = BIT(1);
#endif
#endif	// AWBM_PLATFORM_h616
  gicd->igroupr[irq / 32] |= 1UL << (irq % 32);  // set to group 1
  gicd->isenabler[irq / 32] = 1UL << (irq % 32);
  gicd->itargetsr[irq]      = 1;  // target core 0
  gicd->ipriorityr[irq]     = 2;  // lower than FIQ
}

void irq_enable_fiq(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;

  irq_enable(irq);

  gicd->igroupr[irq / 32] &= ~(1UL << (irq % 32));  // set to group 0
  gicd->ipriorityr[irq] = 1;                        // higher than IRQ
}

void irq_disable(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  gicd->icenabler[irq / 32]      = 1 << (irq % 32);
}

void __attribute__((weak)) hook_data_abort(void)
{
  for (;;);
}

#ifdef AWBM_PLATFORM_h616
// H616: the exception vectors cannot be copied to 0x0 (the BROM is
// read-only there); VBAR points to _ivt.
//
// The GIC setup below is the H3 setup: the H616's GIC-400 (GICv2) is driven
// entirely through its memory-mapped Distributor (GICD_BASE, 0x03021000) and
// its memory-mapped CPU interface (GICC_BASE, 0x03022000), which are plain
// MMIO for AArch32 EL1 on this SoC (H616 manual 2.2.6.4 / 3.8 refers to "the
// GIC PL400 technical reference manual and ARM GIC Architecture
// Specification V2.0"; linux-6.1.55/arch/arm64/boot/dts/allwinner/
// sun50i-h616.dtsi: compatible = "arm,gic-400", reg = <0x03021000 0x1000>,
// <0x03022000 0x2000>, ...). GICC is banked per core, so each core programs
// its own CPU interface.
// The framework runs Non-secure (SCR.NS = 1) and puts every interrupt into
// group 1, the group a Non-secure access owns; the group-0 (Secure) enable
// bits of GICD_CTLR / GICC_CTLR are RAZ/WI for it, and both bits are written
// below because that is what the in-tree GIC-400 drivers do (u-boot, Linux).
//
// There is no CP15 "ICC_*" access anywhere in this file: those registers are
// the Cortex-A53's GICv3/GICv4 CPU interface, which the H616 does not
// integrate (it attaches a GIC-400, so GICCDISABLE is HIGH and the
// registers "are removed", DDI 0500J ch. 9 / Table A-4), and every
// "mrc/mcr p15, ..., c12, c12, n" is an Undefined Instruction at every EL.
// The SD-boot trace the board reported - a "mcr ..., c12, c12, 5" at
// 0x201d8, printed as "PC 0x000201dc" because the report prints the faulting
// address + 4 - is exactly that fault. See the comment at the top of the
// interrupt handler, and the MPIDR[31:28] "GIC CPU support" line boot.S
// prints, which reports this core's GIC configuration on every boot.

void __attribute__((no_sanitize("all"))) install_ivt()
{
  asm volatile("mcr p15, 0, %0, c12, c0, 0" : : "r"(&_ivt) : "memory"); // VBAR

  // No CP15 GIC access at all here (the earlier version of this function
  // read/modified/wrote "ICC_SRE c12, c12, 5" and checked it back): on this
  // SoC that register does not exist, the access is an Undefined Instruction
  // and, at this point in the boot, it would have taken the exception vector
  // with IRQ and FIQ masked and no console driver yet. The CPU interface is
  // programmed through MMIO below, as on H3.

  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;

  // A GIC-400 with security extensions comes out of reset with
  // GICD_CTLR.ARE_S and .ARE_NS set (asymmetric / multiple security state):
  // group 0 = Secure, group 1 = Non-secure. All interrupts are put into
  // group 1, the group this Non-secure software owns.
  // U-Boot leaves its own interrupt sources enabled (EMAC, MMC, ...), so
  // disable everything first; the drivers of this framework enable what they
  // need. GICD_ICENABLER clears (W1C), GICD_ISENABLER sets, writing all 1s
  // to GICD_IGROUPR selects group 1 for SPIs, PPIs and SGIs (bank 0 covers
  // SGIs/PPIs).
  for (int i = 0; i < 32; ++i) {
    gicd->icenabler[i]  = 0xffffffff;
    gicd->igroupr[i]    = 0xffffffff;
  }
  // Lowest priority and CPU 0 as the target for every interrupt; writes to
  // unimplemented interrupt IDs are ignored by the GIC. ipriorityr /
  // itargetsr are byte-wide registers, the struct uses uint8_t for them.
  // With ARE_S / ARE_NS set (the GIC-400 reset state) GICD_ITARGETSR is
  // RAZ/WI and the target comes from the affinity routing registers, whose
  // reset value names core 0 - what the framework wants anyway.
  for (int i = 0; i < 1024; ++i) {
    gicd->ipriorityr[i] = 0x80;
    gicd->itargetsr[i]  = 1;
  }
  // GICD_CTLR, in GIC-400 (GICv2 with security extensions) numbering:
  //   bit 0 EnableGrp0    the Secure group's enable, RAZ/WI for a Non-secure
  //                       access such as this one
  //   bit 1 EnableGrp1NS  the enable of the group this framework uses - the
  //                       bit that makes interrupt delivery happen
  //   bit 2 ARE_S         fixed by the GIC's configuration (reset 1), not
  //                       writable
  //   bit 3 ARE_NS        likewise fixed at reset
  //   bit 4 RWP           register write in progress, self-clearing
  //   bits 31:5           RES0
  // Writing bit 0 | bit 1 is what the in-tree GIC-400 code does:
  // u-boot/arch/arm/lib/gic_64.S "mov w9, #0x3 /* EnableGrp0 | EnableGrp1 */;
  // str w9, [x0, GICD_CTLR]" and linux-6.1.55/drivers/irqchip/irq-gic.c
  // "writel_relaxed(GICD_ENABLE, base + GIC_DIST_CTRL)" with GICD_ENABLE =
  // 0x1 (include/linux/irqchip/arm-gic.h). Clearing ARE_S / ARE_NS is not
  // possible (they are read-only) and writing them has no effect, so this
  // write cannot put the distributor into GICv1-compatible mode.
  // The value this function used to write, BIT(5) | BIT(2) | BIT(1), was
  // taken from the GICv3 numbering of a distributor this SoC does not have
  // (there bits 4/5 are ARE_NS/ARE_S); in GIC-400 numbering it is
  // EnableGrp1NS plus three RES0 / read-only / self-clearing bits, i.e. it
  // worked by accident, and the comment said the opposite of what the
  // hardware does.
  gicd->ctlr = BIT(1) | BIT(0);

  // CPU interface: the memory-mapped one, exactly like the H3 path at the
  // bottom of this file (struct gicc_reg covers the GIC-400 CPU interface:
  // GICC_CTLR 0x000, GICC_PMR 0x004, GICC_BPR 0x008, GICC_IAR 0x00C,
  // GICC_EOIR 0x010 - DDI 0500J ch. 9's GIC-400 CPU interface table).
  // u-boot/arch/arm/cpu/armv7/nonsec_virt.S does "mov r1, #3 @ Enable both
  // groups / str r1, [r3, #GICC_CTLR] / mov r1, #0xff / str r1,
  // [r3, #GICC_PMR]" on a GIC-400; the framework's own H3 code writes
  // GICC_CTLR = BIT(1). Group 1 is the group that matters here, bit 0 is the
  // Secure group's enable and RAZ/WI for a Non-secure access.
  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
  gicc->ctlr = BIT(1) | BIT(0);
  gicc->pmr  = 0xff;  // signal every interrupt with a priority < 0xff (the
                      // distributor default set above is 0x80, the drivers
                      // use 1 for FIQ and 2 for IRQ)
  // GICC_CTLR.EOImode (bit 10 of a security-enabled GIC-400) is left 0, so
  // the GICC_EOIR write of the handler does the priority drop *and* the
  // deactivation, and GICC_BPR is left at its Non-secure reset value 3 (4
  // preemption bits, 1 subpriority bit) - the H3 path installs neither, and
  // the framework's priorities 1 and 2 are in different preemption groups
  // that way, so an FIQ preempts an IRQ.
  asm volatile("dsb" ::: "memory");  // let the GIC writes reach the device

  asm("cpsie if;");  // Enable interrupts
}
#endif	// H616 bare metal

#ifndef AWBM_PLATFORM_h616
// Copy the interrupt table from _ivt to 0x0
void __attribute__((no_sanitize("all"))) install_ivt()
{
  uint32_t *source      = &_ivt;
  uint32_t *destination = (uint32_t *)(0);
  for (int n = 0; n < 2 * 8; n++)
    destination[n] = source[n];

  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
#ifdef GDBSTUB
  // enable interrupt groups 0 and 1, signal group 0 as FIQ
  gicc->ctlr = BIT(3) | BIT(1) | BIT(0);
#else
  // enable interrupt group 1 only
  gicc->ctlr = BIT(1);
#endif
  gicc->pmr = 10;

  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  // set all interrupts to group 1
  for (int i = 0; i < 32; ++i)
    gicd->igroupr[i] = 0xffffffff;

  asm("cpsie if;");  // Enable interrupts
}
#endif	// H3 bare metal