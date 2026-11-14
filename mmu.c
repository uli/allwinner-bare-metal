#include <stdint.h>

#include <arm/synchronize.h>
#include "mmu.h"
#include "uart.h"
#include "fixed_addr.h"

#ifdef JAILHOUSE

#define DRAM_START AWBM_BASE_ADDR
#define DRAM_MAX   0xb0000000
// We are not allowed to access root cell or Hypervisor memory, so we have
// to take big steps over it.
#define DRAM_STEP  0x10000000

#else

#define DRAM_START 0x40000000

#ifdef AWBM_PLATFORM_h616
// H616 boards carry 1-2 GB of DRAM; accesses beyond the installed memory
// generate bus errors, and the page tables map write-back up to 0xc0000000,
// so probing stops at 1 GB. The wraparound test at DRAM_STEP granularity
// detects the smaller boards (512 MB).
#define DRAM_MAX   0x80000000
#else
#define DRAM_MAX   0xc0000000
#endif

#define DRAM_STEP  0x02000000

#endif

void *mmu_detect_dram_end(void)
{
  volatile uint32_t *dram_start = (uint32_t *)DRAM_START;
  volatile uint32_t *dram_end   = dram_start + DRAM_STEP / sizeof(uint32_t);

  uint32_t saved_dram_start = *dram_start;
  uint32_t saved_dram_end;

  *dram_start = 0xdeadbeef;

  while (dram_end < (volatile uint32_t *)DRAM_MAX) {
    // Check for wraparound by writing a value to DRAM, then checking
    // if it overwrote the value at the beginning.
    saved_dram_end = *dram_end;

    *dram_end = 0xcafebabe;
#ifdef JAILHOUSE
    // caches enabled
    mmu_flush_dcache_range((void *)dram_start, sizeof(*dram_start), MMU_DCACHE_INVALIDATE);
    mmu_flush_dcache_range((void *)dram_end, sizeof(*dram_end), MMU_DCACHE_CLEAN_INVALIDATE);
#else
    asm volatile("dsb");
#endif
    if (*dram_start == 0xcafebabe)
      break;

    *dram_end = saved_dram_end;
    dram_end += DRAM_STEP / sizeof(uint32_t);
  }
  *dram_start = saved_dram_start;

#ifdef JAILHOUSE
  // round down because we had to step over root cell/hypervisor memory
  dram_end = (volatile uint32_t *)((uint32_t)dram_end & 0xf0000000);
#endif

  uart_print_uint32((uint32_t)dram_end);
  uart_print(" RAM limit\r\n");
  return (void *)dram_end;
}

uint32_t cache_line_size;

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

#if defined(AWBM_PLATFORM_h616) && !defined(JAILHOUSE)

void mmu_flush_dcache(void); // clean + invalidate by set/way (cache.S)
extern uint32_t _ivt;        // exception vectors (boot.S)

// First-level page table (section mappings). Lives in .bss; H616 has no
// writable memory at 0x0000c000 (that is the BROM), unlike H3, where the
// table can be placed in SRAM A1 at 0xc000.
uint32_t pagetable[4096] __attribute__((aligned(16384)));

void mmu_init()
{
    uint32_t ctr;
    arm_read_sysreg(CTR_EL0, ctr);
    /* Extract the minimal cache line size */
    cache_line_size = 4 << (ctr >> 16 & 0xf);

    // Section descriptor bits common to all mappings: domain 3 (DACR marks
    // domain 3 as client), section type. The descriptor format and the
    // TEX/C/B encodings are identical to the H3 code above - ARMv7
    // short-descriptor, TEX remap disabled (SCTLR.TRE = 0), so MAIR is not
    // used and the memory type is derived directly from TEX[2:0], C, B:
    //   Strongly-ordered: TEX=000, C=0, B=0   (MMIO)
    //   Normal WB:        TEX2=1,   C=1, B=1  (inner WB, outer NC)
    //   Normal NC:        TEX2=1,   C=0, B=0  (non-cacheable, for DMA)
    const uint32_t common = (3 << 10) | 2;
    const uint32_t device = 0;
    const uint32_t wb     = (1 << 16) | (1 << 12) | (3 << 2);
    const uint32_t nc     = (1 << 16) | (1 << 12);

    for (uint32_t n = 0; n < 0x1000; n++) {
      uint32_t type;
      if (n == 0)
        type = wb;         // BROM + SRAM A1 (initial stack at 0x27f00)
      else if (n >= 0x010 && n < 0x020)
        type = device;     // DE, DI, G2D, GPU, VE
      else if (n >= 0x030 && n < 0x0c0)
        type = device;     // SYS_CFG, CCU, DMA, HSTIMER, SID, WDOG, PWM,
                           // GPIO, GIC, IOMMU, SMHC, EMAC, UART, TWI, SPI,
                           // USB, HDMI, TCON_TV, TVE, RTC, PRCM, R_PIO,
                           // CPU_SUBSYS, C0_CPUX
      else if (n >= 0x400 && n < 0x4a0)
        type = wb;         // DRAM up to and including the app at 0x49000000
      else if (n >= 0x4a0 && n < 0x4b0)
        type = nc;         // .uncached / DMA buffers (AWBM_UNCACHED_ADDR)
      else if (n >= 0x4b0 && n < 0xc00)
        type = wb;         // heap and the rest of DRAM
      else
        type = device;     // everything else: strictly non-cached
      pagetable[n] = (n << 20) | common | type;
    }

    // U-Boot runs with its AArch64 page tables and the caches enabled; all
    // dirty cache lines (including our freshly written page table) must
    // reach DRAM before the new tables go live.
    mmu_flush_dcache();

    // Disable MMU and caches, then set up the new translation regime.
    // NOTE: each instruction needs an explicit "\n\t" - adjacent string
    // literals are concatenated *without* a separator, which yields
    // "mcr ... c10, c0, 0ldr r8, =..." and the assembler rejects it
    // ("garbage following instruction").
    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c1, c0, 0\n\t"  // SCTLR: M=C=I=0
      :
      :
      : "r8");

    asm volatile(
      // MAIR0/1 only matter for long descriptors / TEX remap; with
      // short descriptors and SCTLR.TRE = 0 the attributes come from
      // TEX/C/B directly. Program them anyway (harmless, future-proof).
      "ldr r8, =0x0000ff00; mcr p15, 0, r8, c10, c0, 0\n\t" // MAIR0: attr0=NC, attr1=WB
      "ldr r8, =0x00000044; mcr p15, 0, r8, c10, c0, 1\n\t" // MAIR1: attr4=Device-nGnRE
      "ldr r8, =0x0;        mcr p15, 0, r8, c2, c0, 2\n\t"  // TTBCR: 4096 first-level entries
      "ldr r8, =0x3;        mcr p15, 0, r8, c3, c0, 0"      // DACR: domain 0+3 client, rest trapped
      :
      :
      : "r8");

    asm volatile(
      "ldr r8, =pagetable; mcr p15, 0, r8, c2, c0, 0\n\t"   // TTBR0
      "ldr r8, =0x0;       mcr p15, 0, r8, c2, c0, 1"       // TTBR1
      :
      :
      : "r8");

    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c8, c7, 0\n\t"   // invalidate all TLB entries
      "mcr p15, 0, r8, c7, c5, 0\n\t"                 // invalidate I-cache
      "dsb\n\t"
      "isb\n\t"
      "ldr r8, =_ivt; mcr p15, 0, r8, c12, c0, 0\n\t" // VBAR (BROM at 0 is read-only)
      "ldr r8, =0x1005; mcr p15, 0, r8, c1, c0, 0\n\t" // SCTLR: M | C | I
      "isb"
      :
      :
      : "r8");
}

#else	// JAILHOUSE: MMU setup is done by the loader program. H3: legacy code.

void mmu_init()
{
    uint32_t ctr;
    arm_read_sysreg(CTR_EL0, ctr);
    /* Extract the minimal cache line size */
    cache_line_size = 4 << (ctr >> 16 & 0xf);

#ifndef JAILHOUSE	// MMU setup is done by the loader program.
  // Disable MMU
  asm("ldr r8, =0x0;    mcr p15, 0, r8, c1, c0, 0;" : : : "r8");

  // Enable cache coherency
  asm(
    "mrc p15, 0, r8, c1, c0, 1;"
    "orr r8, r8, #0x40;"
    "mcr p15, 0, r8, c1, c0, 1;" ::
      : "r8");

  // Populate the pagetable
  volatile uint32_t *pagetable = (volatile uint32_t *)0xc000;
  for (uint32_t n = 0; n < 0x1000; n++) {
    if (n == 0) {
      // SRAM.  Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else if (n >= 0x400 && n < 0x410) {
      // First half of DRAM. Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else if (n >= 0x410 && n < 0x420) {
      // DMA buffers and such. Normal uncached.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (0 << 2) | 2;
    } else if (n >= 0x420 && n < 0xc00) {
      // Second half of DRAM. Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else {
      // Other stuff. Strictly ordered for safety.
      pagetable[n] = (n << 20) | (0 << 12) | (3 << 10) | (0 << 2) | 2;
    }
  }

  // Set up the pagetable
  asm("ldr r8, =0xc000; mcr p15, 0, r8, c2, c0, 0" : : : "r8");
  asm("ldr r8, =0x0;    mcr p15, 0, r8, c2, c0, 2" : : : "r8");
  asm("ldr r8, =0x3;    mcr p15, 0, r8, c3, c0, 0" : : : "r8");

  // Word on the street (i.e. in lib-h3) has it that it is necessary to
  // invalidate the L1 cache here because it comes out of reset
  // uninitialized and bogus data might be flushed to RAM. Any attempt to do
  // so at any place (by calling invalidate_data_cache_l1_only()) resulted
  // in crashes of secondary cores that would not be there otherwise, so I'm
  // ignoring this.

  // Enable MMU
  asm(
    "ldr r8, =0x0;"
    "MCR p15, 0, r8, c8, C3, 0;"
    "MCR p15, 0, r8, c8, C5, 0;"
    "MCR p15, 0, r8, c8, C6, 0;"
    "MCR p15, 0, r8, c8, C7, 0;"
    "mcr p15, 0, r8, c12, c0, 0;"

    "ldr r8, =0x1005;"
    "mcr p15, 0, r8, c1, c0, 0;"
    :
    :
    : "r8");
#endif
}

#endif	// platform-specific mmu_init

void mmu_flush_dcache_range(void *addr, unsigned long size, int flush)
{
        while (size > 0) {
                /* clean / invalidate by MVA to PoC */
                if (flush == MMU_DCACHE_CLEAN)
                        arm_write_sysreg(DCCMVAC, addr);
                else if (flush == MMU_DCACHE_INVALIDATE)
                        arm_write_sysreg(DCIMVAC, addr);
                else
                        arm_write_sysreg(DCCIMVAC, addr);
                size -= cache_line_size < size ? cache_line_size : size;
                addr += cache_line_size;
        }
}