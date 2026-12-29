// H616 (sun50i, Cortex-A53 + GIC-400) interrupt controller: the controller
// base address and the Shared Peripheral Interrupt numbers.
// Included by interrupts.h for the H616 build only.

#ifndef __INTERRUPTS_H616_H__
#define __INTERRUPTS_H616_H__

// The H616's GIC-400 is pure MMIO: the Distributor is at 0x03021000
// (GICD_BASE) and the CPU interface at 0x03022000 (GICC_BASE), driven for the
// AArch32 EL1 code of this framework exactly like the H3's, through
// struct gicd_reg / struct gicc_reg.
//
// The core's CP15 "ICC_*" system registers must NOT be used on this SoC: they
// are the GICv3/GICv4 CPU interface, whose access GICCDISABLE removes when a
// GIC-400 is attached ("removes access to the memory-mapped and system GIC CPU
// Interface registers", DDI 0500J ch. 9 / Table A-4), so every
// "mrc/mcr p15, ..., c12, c12, n" is an Undefined Instruction, at EL3 as well
// as at EL1.
#define GIC_BASE 0x03020000

// Interrupt numbers (H616 user manual, 3.8.1 "IRQ Table").
// HDMI_AUDIO_IRQ (56, Audio Hub) and LCD0/LCD1_IRQ (98/99, TCON_TV) are in
// audio.h / display.h.
#define UART0_IRQ    32
// EMAC0 (manual table entry 46, emac1 is 47). emac_h616.c is a polled
// driver and enables no EMAC interrupt, so this number is documentation.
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
// Audio codec DAC FIFO (manual 3.8.1: 90 "AudioCodec_DAC"); its ack bits
// are the AC_DAC_FIFOS ones (audio.h). The audio hub has its own IRQ.
#define AUDIO_CODEC_DAC_IRQ 90
#define HDMI_TX0_IRQ 95
#define DE_IRQ       120
// USB 2.0 controllers (manual 3.8.1): 57..59 = the USB0 OTG companion
// (device / EHCI / OHCI), 60..65 = HOST1..3 (EHCI / OHCI). usb.c enables the
// OHCI ones only: tinyusb has no EHCI host driver for this SoC, so a
// high-speed device does not enumerate. On a board that names
// AWBM_BOARD_USB_OTG_HOST the OTG companion is host port 1 (its OHCI = 59).
#define USB0_EHCI_IRQ 58
#define USB0_OHCI_IRQ 59
#define USB1_EHCI_IRQ 60
#define USB1_OHCI_IRQ 61
#define USB2_EHCI_IRQ 62
#define USB2_OHCI_IRQ 63
#define USB3_EHCI_IRQ 64
#define USB3_OHCI_IRQ 65
#define NMI_IRQ      135	// R_PIO (PL) EINT; arrives as an NMI

// Weak hook, called from the IRQ handler with the base address of a GPIO port
// that has a pending pin interrupt (already acknowledged).
void hook_gpio_irq(uint32_t port_addr);

#endif
