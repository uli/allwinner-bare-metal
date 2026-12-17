// H3 (sun8i, Cortex-A7) secondary-core support: the secondary stack pointer
// layout. Included by smp.h for the H3 build only; the release and stop
// sequences are in smp_h3.c, the shared parts in smp.c.

#ifndef __SMP_H3_H__
#define __SMP_H3_H__

#include <stdint.h>

// boot.S: the secondary-core stack pointer, a single word in .text - the H3
// path of boot.S loads it without a core index, so SMP_SECONDARY_SP()
// ignores cpuid.
extern volatile uint32_t _smp_secondary_sp;

#define SMP_SECONDARY_SP(cpuid) (_smp_secondary_sp)

#endif
