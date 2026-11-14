// Fixed addresses that we want to keep consistent

#ifdef JAILHOUSE

// start of application memory
#define AWBM_BASE_ADDR		0x49000000

// Jailhouse root cell communication shared memory areas
#define JAILHOUSE_COMM_BASE	0x488f0000
#define SDL_EVENT_BUFFER_ADDR	(JAILHOUSE_COMM_BASE + 0x1000)
#define LIBC_CALL_BUFFER_ADDR	(JAILHOUSE_COMM_BASE + 0xc000)
#define GDBSTUB_PORT_ADDR	(JAILHOUSE_COMM_BASE + 0xa000)
#define VIDEO_ENCODER_PORT_ADDR	(JAILHOUSE_COMM_BASE + 0xb000)

// application exception vectors
#define AWBM_IRQ_HANDLER_VECTOR	0xfffc
#define GDBSTUB_IRQ_HANDLER_VECTOR 0xfff8
#define GDBSTUB_SVC_HANDLER_VECTOR 0xfff4
#define AWBM_DABT_HANDLER_VECTOR 0xfff0

// The loader program has set the stack up for us.
#define AWBM_STACK_ADDR		0x0000f000

#define AWBM_DRAM_START		AWBM_BASE_ADDR
#define AWBM_DRAM_MAX		0xb0000000

#else

#ifdef AWBM_PLATFORM_h616

// start of application memory. The application is loaded by u-boot and entered
// through the AArch64 -> AArch32 shim (aarch64_shim.S), which jumps to
// 0x49000000.
#define AWBM_BASE_ADDR		0x49000000

// H616 SRAM A1 (32K, 0x00020000-0x00027fff) is used for the initial stack.
// H616 has no writable memory at 0x0000c000 (that is the BROM), so the H3
// addresses cannot be used.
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

#endif

// uncached memory area for DMA buffers
#define AWBM_UNCACHED_ADDR	(AWBM_BASE_ADDR + 0x01000000)