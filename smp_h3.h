// H3 (sun8i, Cortex-A7) secondary-core support: the secondary stack pointer.
// Included by smp.h for the H3 build only.

#ifndef __SMP_H3_H__
#define __SMP_H3_H__

#include <stdint.h>

// boot.S: one .text word for all cores - the H3 path loads it without a core index.
extern volatile uint32_t _smp_secondary_sp;

#define SMP_SECONDARY_SP(cpuid) (_smp_secondary_sp)

#endif
