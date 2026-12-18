// H3 (sun8i, Cortex-A7 + GIC-400) interrupt controller: the controller base
// address. The H3 drivers number their sources by hand (GIC index = SPI + 32).
// Included by interrupts.h for the H3 build only.

#ifndef __INTERRUPTS_H3_H__
#define __INTERRUPTS_H3_H__

// The datasheet's "SCU" block: GIC_DIST at +0x1000, GIC_CPUIF at +0x2000
// (H3 datasheet, address map).
#define GIC_BASE 0x01c80000

#endif
