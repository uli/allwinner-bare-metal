#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void mmu_init(void);
void mmu_flush_dcache(void);
void *mmu_detect_dram_end(void);

void mmu_flush_dcache_range(void *addr, unsigned long size, int flush);

#define MMU_DCACHE_CLEAN 0
#define MMU_DCACHE_INVALIDATE 1
#define MMU_DCACHE_CLEAN_INVALIDATE 2

// D-cache line size in bytes; mmu_init() sets it from CTR_EL0.DminLine,
// mmu_flush_dcache_range() strides by it.
extern uint32_t cache_line_size;

// XXX: These macros look awful, but make for much more readable code than
// the raw copro access insns. We might want to use them throughout.
// Lifted from Jailhouse code.
#define _arm_write_sysreg(size, ...) arm_write_sysreg_ ## size(__VA_ARGS__)
#define arm_write_sysreg(...) _arm_write_sysreg(__VA_ARGS__)

#define _arm_read_sysreg(size, ...) arm_read_sysreg_ ## size(__VA_ARGS__)
#define arm_read_sysreg(...) _arm_read_sysreg(__VA_ARGS__)

#define SYSREG_32(...) 32, __VA_ARGS__

#define arm_write_sysreg_32(op1, crn, crm, op2, val) \
        asm volatile ("mcr      p15, "#op1", %0, "#crn", "#crm", "#op2"\n" \
                        : : "r" ((uint32_t)(val)))

#define arm_read_sysreg_32(op1, crn, crm, op2, val) \
        asm volatile ("mrc      p15, "#op1", %0, "#crn", "#crm", "#op2"\n" \
                        : "=r" ((uint32_t)(val)))

#define CTR_EL0               SYSREG_32(0, c0, c0, 1)
#define DCIMVAC               SYSREG_32(0, c7, c6, 1)
#define DCCMVAC               SYSREG_32(0, c7, c10, 1)
#define DCCIMVAC      SYSREG_32(0, c7, c14, 1)

#ifdef AWBM_PLATFORM_h3
  #include "mmu_h3.h"
#elif defined(AWBM_PLATFORM_h616)
  #include "mmu_h616.h"
#endif

#ifdef __cplusplus
}
#endif
