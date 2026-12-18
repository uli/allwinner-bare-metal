// Fixed addresses that we want to keep consistent

#ifdef AWBM_PLATFORM_h616

// start of application memory: the DRAM base, the same value H3 uses. The old
// 0x49000000 was only chosen to keep the app out of Jailhouse's reserved
// range; Jailhouse support is gone, so the app sits at the DRAM base now.
// The application is loaded by the SD-card SPL or by u-boot and in the latter
// case entered through the AArch64 -> AArch32 shim (aarch64_shim.S), which
// jumps to 0x40000000.
#define AWBM_BASE_ADDR		0x40000000

// Initial stack in SRAM A1 (32K, 0x00020000-0x00027fff); 0x00000000-0x0000ffff
// is the read-only BROM, so there is no writable memory at the low addresses.
#define AWBM_STACK_ADDR		0x00027f00

#define AWBM_DRAM_START		0x40000000
#define AWBM_DRAM_MAX		0xc0000000

#else

// start of application memory
#define AWBM_BASE_ADDR		0x40000000

// H3 SRAM A1 spans 0x00000000-0x0000ffff; stack and page table live there
// until the MMU is up.
#define AWBM_STACK_ADDR		0x0000c000

#define AWBM_DRAM_START		0x40000000
#define AWBM_DRAM_MAX		0xc0000000

#endif

// uncached memory area for DMA buffers
#define AWBM_UNCACHED_ADDR	(AWBM_BASE_ADDR + 0x01000000)