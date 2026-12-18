#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef AWBM_PLATFORM_h3
  #define GIC_BASE 0x01c80000
#elif defined(AWBM_PLATFORM_h616)
  #define GIC_BASE 0x03020000
#endif

// H616: the interrupt controller is a GIC-400, a GICv2 implementation
// (H616 manual 2.2.6.4 / 3.8, which refers to "the GIC PL400 technical
// reference manual and ARM GIC Architecture Specification V2.0";
// linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi:
// compatible = "arm,gic-400", reg = <0x03021000 0x1000>, <0x03022000 0x2000>,
// ...). The Distributor is at 0x03021000 (GICD_BASE) and the CPU interface
// at 0x03022000 (GICC_BASE), and both are ordinary MMIO that the framework's
// AArch32 EL1 code drives directly, like on the H3, whose GIC is a GIC-400
// as well: struct gicc_reg below is the GIC-400 CPU interface layout of the
// Cortex-A53 TRM (ctlr 0x000, pmr 0x004, bpr 0x008, iar 0x00C, eoir 0x010,
// ..., dir 0x1000), banked per core.
// The core's CP15 "ICC_*" system registers must NOT be used on this SoC:
// they are the Cortex-A53's GICv3/GICv4 CPU interface, and their
// configuration signal is "GICCDISABLE: ... Drive this signal HIGH when
// using a legacy interrupt controller such as GIC-400 which does not support
// GICv3 or GICv4", which "at reset removes access to the memory-mapped and
// system GIC CPU Interface registers" (DDI 0500J ch. 9 / Table A-4). Every
// "mrc/mcr p15, ..., c12, c12, n" is an Undefined Instruction here, at EL3
// as well as at EL1. boot.S prints MPIDR[31:28] - the "GIC CPU support"
// field of the Cortex-A53, 0 = the CP15 interface is disabled - on every
// H616 boot, so the configuration is visible on the console.
//
// Shared Peripheral Interrupt numbers (H616 user manual, 3.8.1 "IRQ Table").
// HDMI_AUDIO_IRQ (56, Audio Hub) and LCD0/LCD1_IRQ (98/99, TCON_TV) are in
// audio.h / display.h.
#ifdef AWBM_PLATFORM_h616
  #define UART0_IRQ    32
  // EMAC0: manual table entry 46 (= GIC SPI 14 + 32); emac1 is entry 47
  // (SPI 15). It is documentation here: emac_h616.c is a polled driver and
  // enables no EMAC interrupt, so a stack that wants interrupts has to
  // irq_enable(EMAC0_IRQ) and acknowledge it in interrupt() itself.
  #define EMAC0_IRQ    46
  #define DMA_IRQ      74
  #define HSTIMER0_IRQ 77
  #define HSTIMER1_IRQ 78
  #define WDOG_IRQ     82
  #define GPIOC_IRQ    84
  #define GPIOF_IRQ    86
  #define GPIOG_IRQ    87
  #define GPIOH_IRQ    88
  #define GPIOI_IRQ    89
  // Audio codec DAC FIFO (manual 3.8.1: 90 "AudioCodec_DAC"). The codec FIFO
  // status/ack bits are AC_DAC_FIFOS (see audio.h); the audio hub has its own
  // interrupt, HDMI_AUDIO_IRQ 56 (audio.h).
  #define AUDIO_CODEC_DAC_IRQ 90
  #define HDMI_TX0_IRQ 95
  #define DE_IRQ       120
  // USB 2.0 host ports (manual 3.8.1: 60..65).
  // The OHCI numbers are the ones usb.c enables and that the dispatch in
  // interrupts.c handles. The EHCI numbers are listed for completeness only:
  // tinyusb has no EHCI host driver for this SoC, so a high-speed device
  // does not enumerate.
  #define USB1_EHCI_IRQ 60
  #define USB1_OHCI_IRQ 61
  #define USB2_EHCI_IRQ 62
  #define USB2_OHCI_IRQ 63
  #define USB3_EHCI_IRQ 64
  #define USB3_OHCI_IRQ 65
  #define NMI_IRQ      135	// R_PIO (PL) EINT; arrives as an NMI
#endif

#define GICD_BASE (GIC_BASE + 0x1000)

struct gicd_reg {
  uint32_t ctlr;           /* 0x000 */
  uint32_t typer;          /* 0x004 */
  uint32_t iidr;           /* 0x008 */
  uint32_t rfu0[29];       /* 0x00C - 0x07C */
  uint32_t igroupr[32];    /* 0x080 - 0x0FC */
  uint32_t isenabler[32];
  uint32_t icenabler[32];
  uint32_t ispendr[32];
  uint32_t icpendr[32];
  uint32_t isactiver[32];
  uint32_t icactiver[32];
  uint8_t  ipriorityr[1024];
  uint8_t  itargetsr[1024];
  uint32_t icfgr[64];
  uint32_t rfu1[64];
  uint32_t nsacr[64];
  uint32_t sgir;
  uint32_t rfu2[3];
  uint32_t cpendsgir[4];
  uint32_t spendsgir[4];
  uint32_t rfu3[52];
};

#define GICC_BASE (GIC_BASE + 0x2000)

struct gicc_reg {
  uint32_t ctlr;         /* 0x000 */
  uint32_t pmr;          /* 0x004 */
  uint32_t bpr;          /* 0x008 */
  uint32_t iar;          /* 0x00C */
  uint32_t eoir;
  uint32_t rpr;
  uint32_t hppir;
  uint32_t abpr;
  uint32_t aiar;
  uint32_t aeoir;
  uint32_t ahppir;
  uint32_t rfu0[41];
  uint32_t apr[4];
  uint32_t nsapr[4];
  uint32_t rfu1[3];
  uint32_t iidr;
  uint32_t rfu2[960];
  uint32_t dir;
};

void install_ivt();

void irq_enable(uint32_t irq);
void irq_enable_fiq(uint32_t irq);
void irq_disable(uint32_t irq);
int irq_pending(uint32_t irq);
void irq_unpend(uint32_t irq);

void hook_data_abort(void);

// H616: weak hook, called from the IRQ handler with the base address of a
// GPIO port that has a pending pin interrupt (already acknowledged).
void hook_gpio_irq(uint32_t port_addr);

#ifdef __cplusplus
}
#endif
