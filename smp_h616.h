// H616 (sun50i, Cortex-A53) secondary-core support: the die-revision query
// that selects the core-release register block and the per-core secondary
// stack pointers. Included by smp.h for the H616 build only.

#ifndef __SMP_H616_H__
#define __SMP_H616_H__

#include <stdint.h>

// SYS_CFG VER_REG (0x03000024) bits[7:0] = die revision, which selects the
// block holding the secondary-core release registers: C0_CPUX_CFG 0x09010000
// (manual 3.2.4) on die 0x00, CPU_SUBSYS_CFG 0x08100000 on die 0x02.
uint32_t h616_die_revision(void);

// boot.S: one secondary-core stack pointer per core, in the UNCACHED section
// (a released core reads it with its MMU and caches off).
extern volatile uint32_t _smp_secondary_sp[4];

#define SMP_SECONDARY_SP(cpuid) (_smp_secondary_sp[cpuid])

#endif
