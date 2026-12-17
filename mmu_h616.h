#ifndef __MMU_H616_H__
#define __MMU_H616_H__

// Probe cap for mmu_detect_dram_end(): a 2 GB board is seen as a 1 GB one,
// which only limits the heap. The probe runs before mmu_init(), with the MMU
// and caches off, so its test stores reach the bus directly.
#define DRAM_MAX   0x80000000

#endif
