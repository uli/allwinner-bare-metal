// H3 (sun8i, Cortex-A7) MMU support: the DRAM probe cap.
// Included by mmu.h for the H3 build only.

#ifndef __MMU_H3_H__
#define __MMU_H3_H__

// mmu_detect_dram_end() (mmu.c) stops here; the H3 mmu_init() mapping
// ends its top write-back region at the same address.
#define DRAM_MAX 0xc0000000

#endif
