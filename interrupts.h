#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef AWBM_PLATFORM_h3
  #define GIC_BASE 0x01c80000
#elif defined(AWBM_PLATFORM_h616)
  #define GIC_BASE 0x03020000
#endif

// H616: the GIC is a GIC-400 (GICv2.1) at 0x03020000; the distributor
// (GICD_BASE, 0x03021000) is ordinary MMIO, the memory-mapped CPU interface
// at 0x03022000 (GICC_BASE) is a Non-secure/Group-1 page that AArch32 EL1
// cannot access on ARMv8 - use the CP15 "ICC_*" system registers there.
//
// Shared Peripheral Interrupt numbers (H616 user manual, 3.8.1 "IRQ Table").
// HDMI_AUDIO_IRQ (56, Audio Hub) and LCD0/LCD1_IRQ (98/99, TCON_TV) are in
// audio.h / display.h.
#ifdef AWBM_PLATFORM_h616
  #define UART0_IRQ    32
  // EMAC0: the manual's table entry 46 is the dts' GIC_SPI 14 + 32
  // (sun50i-h616.dtsi: emac0 interrupts = <GIC_SPI 14>, emac1 <GIC_SPI 15>
  // -> 47). It is documentation here: emac_h616.c is a polled driver and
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
  // USB 2.0 host ports (manual 3.8.1: 60..65 = the dts GIC_SPI number + 32).
  // The OHCI numbers are the ones usb.c enables and that the dispatch in
  // interrupts.c handles. The EHCI numbers are listed for completeness only:
  // the vendored tinyusb has no EHCI host driver for this SoC, so a
  // high-speed device does not enumerate on any platform (unchanged).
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
