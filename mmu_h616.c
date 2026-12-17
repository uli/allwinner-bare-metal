#include <stdint.h>

#include "mmu.h"

extern uint32_t _ivt;        // exception vectors (boot.S)

// Level-1 table of section mappings. .bss because 0xc000 - where the H3
// keeps its table - is the read-only BROM on H616. 4096 entries / 16 KB
// alignment: TTBCR.N = 0, indexed by VA[31:20] (DDI0406C B3.5.4
// Table B3-1; DDI0487M G5.4.4 Table G5-1).
uint32_t pagetable[4096] __attribute__((aligned(16384)));

void mmu_init()
{
    uint32_t ctr;
    arm_read_sysreg(CTR_EL0, ctr);
    /* Extract the minimal cache line size */
    cache_line_size = 4 << (ctr >> 16 & 0xf);

    // Short-descriptor section bits: [1:0] = 0b10 (section), AP[1:0] = 0b11
    // = r/w at PL1 + unprivileged, AFE = 0 (DDI0487M Table G5-9); S = 1 on
    // wb/nc (Outer Shareable).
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
      else if (n >= 0x400 && n < 0x410)
        type = wb;         // start of DRAM, the app itself (AWBM_BASE_ADDR)
      else if (n >= 0x410 && n < 0x420)
        type = nc;         // .uncached / DMA buffers (AWBM_UNCACHED_ADDR)
      else if (n >= 0x420 && n < 0xc00)
        type = wb;         // heap and the rest of DRAM
      else
        type = device;     // everything else: strictly non-cached
      pagetable[n] = (n << 20) | common | type;
    }

    // The table was just written and may sit in a dirty cache line; the MMU
    // walk reads it Non-cacheable, so it must be in DRAM first. Cache
    // maintenance acts with translation off (DDI0487M G5.2.1.2).
    mmu_flush_dcache();

    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c1, c0, 0\n\t"  // SCTLR: M=C=I=0
      :
      :
      : "r8");

    asm volatile(
      // PRRR/NMRR reset to UNKNOWN (DDI0500J Table 4-141), so they are
      // programmed - via the ARMv8 encodings (DDI0487M G8.2.122, G8.2.119).
      // Inert here: TRE = 0 and EAE = 0, so the descriptors use TEX/C/B.
      "ldr r8, =0x0000ff00; mcr p15, 0, r8, c10, c2, 0\n\t" // PRRR
      "ldr r8, =0x00000044; mcr p15, 0, r8, c10, c2, 1\n\t" // NMRR
      "ldr r8, =0x0;        mcr p15, 0, r8, c2, c0, 2\n\t"  // TTBCR = 0: EAE = 0, N = 0
      // DACR: 2 bits per domain, 0b11 = Manager (DDI0406C B4.1.43); all
      // descriptors are in domain 0, so this makes them accessible.
      "ldr r8, =0x3;        mcr p15, 0, r8, c3, c0, 0"      // DACR
      :
      :
      : "r8");

    // TTBR0: only the base is written, so the table walk is Non-cacheable
    // and Non-shareable (DDI0487M G8.2.167). Safe: the table is built once,
    // with the MMU off, and never modified at runtime.
    asm volatile(
      "ldr r8, =pagetable; mcr p15, 0, r8, c2, c0, 0\n\t"   // TTBR0
      "ldr r8, =0x0;       mcr p15, 0, r8, c2, c0, 1"       // TTBR1 (N = 0: unused)
      :
      :
      : "r8");

    // Local TLBI / I-cache invalidate: every core runs mmu_init() itself
    // (boot core: startup.c; released cores: _smp_startup_secondary, smp.c),
    // and all cores store identical descriptors - a benign race.
    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c8, c7, 0\n\t"   // invalidate all TLB entries
      "mcr p15, 0, r8, c7, c5, 0\n\t"                 // invalidate I-cache
      "dsb\n\t"
      "isb\n\t"
      "ldr r8, =_ivt; mcr p15, 0, r8, c12, c0, 0\n\t" // VBAR (BROM at 0 is read-only)
      // SCTLR (Non-secure EL1, DDI0487M G8.2.127): M | C | I, plus LSMAOE
      // and nTLSMD (bits 4/3), which reset to 1 on ARMv8. Writing 0 to them
      // would trap LDM/STM to Device-mapped MMIO as alignment faults
      // (nTLSMD = 0) and make them interruptible and unordered (LSMAOE = 0).
      "ldr r8, =0x101d; mcr p15, 0, r8, c1, c0, 0\n\t" // SCTLR: M | C | I | LSMAOE | nTLSMD
      "isb"
      :
      :
      : "r8");
}
