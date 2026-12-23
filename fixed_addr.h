// Fixed addresses; keep them in sync with the linker scripts, configure.sh
// and aarch64_shim.S.

#ifdef AWBM_PLATFORM_h616

// Start of application memory: the DRAM base. The SPL loads the app here,
// and from u-boot it is entered through the AArch64 -> AArch32 shim, which
// hard-codes the same address (AWBM_APP_BASE in aarch64_shim.S).
#define AWBM_BASE_ADDR		0x40000000

// Initial stack in SRAM A1 (32K, 0x00020000-0x00027fff); 0x00000000-0x0000ffff
// is the read-only BROM, so there is no writable memory at the low addresses.
#define AWBM_STACK_ADDR		0x00027f00

// IRQ stack the data abort handler of install_ivt() runs on, just below the
// SVC stack in SRAM A1.
#define AWBM_IRQ_STACK_ADDR	0x00025000

#define AWBM_DRAM_START		0x40000000
#define AWBM_DRAM_MAX		0xc0000000

#else

// start of application memory
#define AWBM_BASE_ADDR		0x40000000

// H3 SRAM A1 spans 0x00000000-0x0000ffff; stack and page table live there
// until the MMU is up.
#define AWBM_STACK_ADDR		0x0000c000

// IRQ stack the data abort handler of install_ivt() runs on, in the low SRAM
// above the ABT/UND/FIQ mode stacks boot.S places at 0x1400-0x1c00.
#define AWBM_IRQ_STACK_ADDR	0x00002000

#define AWBM_DRAM_START		0x40000000
#define AWBM_DRAM_MAX		0xc0000000

#endif

// uncached memory area for DMA buffers
#define AWBM_UNCACHED_ADDR	(AWBM_BASE_ADDR + 0x01000000)
