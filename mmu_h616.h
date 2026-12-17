// H616 (sun50i, Cortex-A53) MMU support: the DRAM probe cap.
// Included by mmu.h for the H616 build only.

#ifndef __MMU_H616_H__
#define __MMU_H616_H__

// H616 boards carry 1-2 GB of DRAM; accesses beyond the installed memory
// generate bus errors, and this probe walks the address space in DRAM_STEP
// (32 MiB) steps from DRAM_START, so probing is capped at
// DRAM_START + 1 GB = 0x80000000: the framework never probes the 1-2 GB
// range (a 2 GB board is seen as a 1 GB one, which only limits the heap).
// The wraparound test at DRAM_STEP granularity detects the smaller boards
// (512 MB), i.e. the probe normally stops there, before the cap.
//
// Why the walk is safe and why it must stay where startup.c calls it: the
// probe runs *before* mmu_init(), and on H616 the MMU and the caches are off at
// that point (aarch64_shim.S clears SCTLR_EL1.M/.C/.I on the U-Boot path,
// the SD-card SPL never turns them on), so every probe address is seen flat
// on the bus and an access beyond the installed memory is the bus error the
// test relies on. After mmu_init() the same addresses would go through the
// write-back mapping with the D-cache enabled: the store of
// 0xcafebabe could be absorbed by a cache line, the read-back of
// dram_start would come from the cache as well, and the probe would report
// the DRAM_MAX cap instead of the installed size - a silent over-report,
// and the heap would then run off the end of DRAM.
//
// mmu_init() maps the whole DRAM window 1:1 (0x40000000..0x40ffffff
// write-back, 0x41000000..0x41ffffff Non-cacheable for the .uncached/DMA
// region, 0x42000000..0xbfffffff write-back), so the heap, which
// startup() sets to 0x42000000 .. the probe result, is always inside the
// mapping: the DRAM_MAX cap below is what bounds it, never the page tables.
#define DRAM_MAX   0x80000000

#endif
