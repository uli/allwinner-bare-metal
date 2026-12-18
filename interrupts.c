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

// H616 (Cortex-A53): the GIC-400 legacy CPU interface at 0x03022000 is not
// reachable from AArch32 EL1; the GICv2 system registers (CP15) have to be
// used instead. The distributor at 0x03021000 is normal MMIO.
// The GIC keeps a "running priority" from the moment the interrupt is
// acknowledged by reading ICC_IAR1 until the priority drop / deactivation
// performed by writing ICC_EOIR1 (ICC_CTLR.EOImode = 0 does both), so the
// handler must do the IAR/EOI handshake.

static inline uint32_t gic_read_iar(void)
{
  uint32_t vector;
  asm volatile("mrc p15, 0, %0, c12, c12, 0" : "=r"(vector)); // ICC_IAR1
  return vector;
}

static inline void gic_write_eoir(uint32_t vector)
{
  asm volatile("mcr p15, 0, %0, c12, c12, 1" : : "r"(vector) : "memory"); // ICC_EOIR1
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
  // the ICC_EOIR1 at the end of this function is all the GIC needs.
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

#else	// H3 / Jailhouse

// Called when an interrupt is triggered
void
#ifndef JAILHOUSE
     __attribute__((interrupt("IRQ")))
#endif
                                       interrupt(void)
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

#if !defined(JAILHOUSE) && defined(AWBM_PLATFORM_h3)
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
#ifndef JAILHOUSE
#ifdef AWBM_PLATFORM_h616
  // The GIC-400 reset value of GICD_CTLR is 0x38 (ARE_S = ARE_NS = 1).
  // The ARE bits select the mode in which Group 1 (Non-secure) interrupts
  // are forwarded to the CPU interface: clearing the ARE bit that the
  // Non-secure accesses see switches the distributor into GICv1-compatible
  // mode (every interrupt becomes a Secure Group 0 interrupt), and no
  // interrupt is ever delivered to this Non-secure EL1 again.
  // Which ARE bit the Non-secure view uses is layout dependent: the GIC-400
  // numbering (which the GIC-400 section of the ARMv8 GIC chapter follows)
  // has ARE_S = bit 4 and ARE_NS = bit 5, while the GICv3-architecture
  // numbering used by Linux (include/linux/irqchip/arm-gic-v3.h:
  // GICD_CTLR_ARE_NS = (1U << 4)) and by TF-A has bit 4 ARE_NS and bit 5
  // ARE_S. install_ivt() documents the discrepancy in detail; the summary is
  // that bit 4 is an ARE bit in every layout, is RAZ/WI for a Non-secure
  // access in the layouts where it is the Secure one, and is the bit Linux
  // writes (its init is "GICD_CTLR = ARE_NS | EnableGrp1NS | EnableGrp1S" =
  // 0x13). The framework therefore keeps bits 5 AND 4 set, which is
  // non-destructive in both layouts (the Allwinner H616 manual documents no
  // GICD_CTLR bits at all, so the manual cannot settle the numbering).
  // install_ivt() sets the same value, so irq_enable() must not undo it.
  gicd->ctlr = BIT(5) | BIT(4) | BIT(2) | BIT(1);
#else
#ifdef GDBSTUB
  gicd->ctlr = BIT(1) | BIT(0);
#else
  gicd->ctlr = BIT(1);
#endif
#endif	// AWBM_PLATFORM_h616
#endif	// !JAILHOUSE
  gicd->igroupr[irq / 32] |= 1UL << (irq % 32);  // set to group 1
  gicd->isenabler[irq / 32] = 1UL << (irq % 32);
#ifndef JAILHOUSE
  gicd->itargetsr[irq]      = 1;  // target core 0
#endif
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

#ifdef JAILHOUSE
#ifdef GDBSTUB
void _vec_jhirq(void);
void _vec_jhsvc(void);
#endif

void __attribute__((no_sanitize("all"))) install_ivt()
{
  // Jailhouse doesn't seem to like it if we use our interrupt handler. It
  // executes, but then the main thread seems to freeze, or is caught in an
  // endless loop or something like that. When bouncing off the handler in
  // the loader program, everything works. So we just do that.
  // XXX: Is that still true?
  *((void **)AWBM_IRQ_HANDLER_VECTOR) = interrupt;
#ifdef GDBSTUB
  *((void **)GDBSTUB_IRQ_HANDLER_VECTOR) = _vec_jhirq;
  *((void **)GDBSTUB_SVC_HANDLER_VECTOR) = _vec_jhsvc;
#endif
  *((void **)AWBM_DABT_HANDLER_VECTOR) = hook_data_abort;

  // XXX: Our exception handlers don't do much, so we just keep the ones
  // from the Jailhouse demos.

  // XXX: GIC seems to be set up reasonably well by Jailhouse.

  asm("cpsie if;");  // Enable interrupts
}
#endif	// JAILHOUSE

#if defined(AWBM_PLATFORM_h616) && !defined(JAILHOUSE)
// H616: the exception vectors cannot be copied to 0x0 (the BROM is
// read-only there); VBAR points to _ivt. The GIC CPU interface must be
// driven through the CP15 system registers (the memory-mapped one at
// 0x03022000 is a Group-1 secure page that AArch32 EL1 cannot reach on
// ARMv8), and it is *banked by interrupt group*: the framework runs
// Non-secure (SCR_EL3.NS = 1), so it owns group 1 and every access goes to
// the *_1 / group-1 instance (ICC_IAR1, ICC_EOIR1, ICC_BPR1, ICC_CTLR,
// ICC_IGRPEN1). The group-0 (Secure) instances must not be touched from
// Non-secure state.

// The CRm / op2 fields of an MRC/MCR must be assembler literals, so the
// encoding is built by the preprocessor and not in a register operand.
// Group-1 CPU interface (all CRn = c12):
//   ICC_BPR1   c12, c12, 3
//   ICC_CTLR   c12, c12, 4
//   ICC_SRE    c12, c12, 5
//   ICC_IGRPEN1 c12, c12, 7
// (ICC_IGRPEN0 c12, c12, 6 and the CRm = c8 bank - ICC_IAR0 c12, c8, 0,
//  ICC_EOIR0 c12, c8, 1, ICC_BPR0 c12, c8, 3 - belong to the Secure group 0
//  and are left alone by Non-secure code. ICC_PMR (c4, c6, 0) is common to
//  both groups.)
#define GIC_WRITE_ICC_C12(op2, value)                                        \
  asm volatile("mcr p15, 0, %0, c12, c12, " #op2 : : "r"(value) : "memory")
#define GIC_WRITE_ICC_PMR(value)                                             \
  asm volatile("mcr p15, 0, %0, c4, c6, 0" : : "r"(value) : "memory")

void __attribute__((no_sanitize("all"))) install_ivt()
{
  asm volatile("mcr p15, 0, %0, c12, c0, 0" : : "r"(&_ivt) : "memory"); // VBAR

  // GICv2.1: the CPU interface system registers generate an Undefined
  // Instruction exception until ICC_SRE.SRE is set (boot.S does this, do it
  // again here so that install_ivt() is self-contained). The master switch
  // ICC_SRE_EL3.{SRE,DFB,Enable} is programmed by whoever leaves EL3:
  // aarch64_shim.S (primary core, U-Boot path), spl_enter_el1_svc() in
  // h616_spl_head.S (primary core, SD-boot path) and _smp_trampoline_a32 in
  // boot.S (secondary cores, entered in AArch32 EL3); without the Enable bit
  // there, the write below reads back as 0 and no interrupt will ever be
  // delivered.
  uint32_t sre;
  asm volatile("mrc p15, 0, %0, c12, c12, 5" : "=r"(sre)); // ICC_SRE
  sre |= 3;                                                 // SRE | DFB
  asm volatile("mcr p15, 0, %0, c12, c12, 5" : : "r"(sre) : "memory");
  asm volatile("mrc p15, 0, %0, c12, c12, 5" : "=r"(sre));
  if (!(sre & 1)) {
    // ICC_SRE_EL3.Enable (bit 4) is 0 -> the ICC_* registers stay
    // inaccessible and no interrupt will ever be delivered. Nothing can be
    // reported here: install_ivt() runs before uart_init(), and touching the
    // UART registers with its clock gate still closed is not safe on H616.
    // The EL3 code (aarch64_shim.S, spl_enter_el1_svc, _smp_trampoline_a32)
    // has to set ICC_SRE_EL3.
  }

  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;

  // The GIC-400 comes out of reset with GICD_CTLR = 0x38, i.e. ARE_S (bit 4)
  // and ARE_NS (bit 5) set: multiple security state, group 0 = Secure, group
  // 1 = Non-secure. All interrupts are put into group 1, the group this
  // Non-secure software owns.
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
  for (int i = 0; i < 1024; ++i) {
    gicd->ipriorityr[i] = 0x80;
    gicd->itargetsr[i]  = 1;
  }
  // GICD_CTLR. The GIC-400 reset value is 0x38 (ARE_S = ARE_NS = 1, i.e.
  // "asymmetric/multiple security state"). Bits, from a Non-secure access:
  //   bit 0 EnableGrp0   RAZ/WI (the Secure group enable)
  //   bit 1 EnableGrp1NS the only real enable for this CPU interface
  //   bit 2 EnableGrp1S  RAZ/WI (Secure view)
  //   bit 4 ARE_S        RAZ/WI (Secure view)
  //   bit 5 ARE_NS       writable - MUST be kept set: clearing it puts the
  //                      distributor into GICv1-compatible mode, in which
  //                      every interrupt is a *Secure Group 0* interrupt
  //                      that a Non-secure EL1 using the Group-1 CPU
  //                      interface can never see. A plain "ctlr = BIT(1)"
  //                      destroys it.
  gicd->ctlr = BIT(5) | BIT(2) | BIT(1);

  // CPU interface (group 1) through the system registers.
  GIC_WRITE_ICC_C12(4, 0);    // ICC_CTLR:   EOImode = 0 -> writing ICC_EOIR1
                              // does the priority drop *and* the
                              // deactivation; APU = 0, PMR drop disabled
  GIC_WRITE_ICC_C12(3, 7);    // ICC_BPR1:   all priority bits are preemption
                              // bits, no subpriority split
  GIC_WRITE_ICC_C12(7, 1);    // ICC_IGRPEN1: enable the group-1 CPU
                              // interface - THIS is what makes interrupts
                              // arrive at all, the memory-mapped GICC_CTLR
                              // is not what a Non-secure 64-bit EL1 uses.
  GIC_WRITE_ICC_PMR(0xff);    // ICC_PMR: signal every interrupt with a
                              // priority < 0xff (the framework uses 1-2, the
                              // distributor default set above is 0x80)
  asm volatile("isb" ::: "memory");

  asm("cpsie if;");  // Enable interrupts
}
#endif	// H616 bare metal

#if !defined(JAILHOUSE) && !defined(AWBM_PLATFORM_h616)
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