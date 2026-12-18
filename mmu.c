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
// write-back mapping below with the D-cache enabled: the store of
// 0xcafebabe could be absorbed by a cache line, the read-back of
// dram_start would come from the cache as well, and the probe would report
// the DRAM_MAX cap instead of the installed size - a silent over-report,
// and the heap would then run off the end of DRAM.
//
// mmu_init() maps the whole DRAM window 1:1 (0x40000000..0x49ffffff
// write-back, 0x4a000000..0x4affffff Non-cacheable for the .uncached/DMA
// region, 0x4b000000..0xbfffffff write-back), so the heap, which
// startup() sets to 0x4b000000 .. the probe result, is always inside the
// mapping: the DRAM_MAX cap below is what bounds it, never the page tables.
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

// First-level page table (section mappings). Lives in .bss: on the H616
// there is no writable memory at 0x0000c000 - that is the BROM.
//
// 4096 entries and 16 KB alignment are not free choices: with TTBCR.N = 0
// the TTBR0 table is indexed by VA[31:20] and must be 16 KB aligned
// (base field = bits[31:14], x = 14 - N; DDI0406C B3.5.4 Table B3-1,
// which also documents "N = 0b000: TTBR1 not used" - that is why TTBR1 is
// written with 0). The ARMv8 AArch32 short-descriptor regime with
// TTBCR.EAE = 0 uses the same table geometry (DDI0487M G5.5 Table G5-2).
uint32_t pagetable[4096] __attribute__((aligned(16384)));

void mmu_init()
{
    uint32_t ctr;
    arm_read_sysreg(CTR_EL0, ctr);
    /* Extract the minimal data cache line size. CTR.DminLine = bits[19:16]
     * is log2(number of words) in the *smallest* data/unified cache line,
     * and it is exactly the field the architecture documents as the
     * efficient stride for a sequence of VA-based cache maintenance
     * instructions (ARMv7 DDI0406C B4.1.42; ARMv8 in AArch32 DDI0487M G8.2
     * CTR and G4.4.6.2.1, where a VA-based maintenance instruction affects
     * at least the naturally-aligned DminLine region). 4 << 3 = 32 byte on
     * the Cortex-A7, 4 << 4 = 64 byte on the Cortex-A53. CTR is readable
     * at AArch32 EL1 on both, so the H616 needs no change here;
     * CWG[27:24]/ERG[23:20] are set/way granules and unneeded because
     * mmu_flush_dcache_range() works on virtual addresses.
     */
    cache_line_size = 4 << (ctr >> 16 & 0xf);

    // Section descriptor bits, ARMv7 short-descriptor format - and that
    // format is bit-for-bit the one the ARMv8 AArch32 VMSAv8-32 regime
    // uses when TTBCR.EAE = 0, which it is here (DDI0487M Fig. G5-4):
    //   [31:20] PA, [19] NS, [18] Supersection, [17] nG, [16] S,
    //   [15] AP[2], [14:12] TEX[2:0], [11:10] AP[1:0], [9] RES0,
    //   [8:5] Domain, [4] XN, [3] C, [2] B, [1:0] = 0b10 here: "0b10,
    //   Section ... This encoding also defines the PXN field as 0", while
    //   "0b11 ... is identical to 0b10, except that it defines the PXN
    //   field as 1" (DDI0487M G5.4.1.1). The difference matters: with
    //   0b11 every mapping, including the write-back mapping the
    //   application text runs from, would be privileged-execute-never.
    // common = AP[1:0] = 0b11 plus that 0b10 type tag; it is *not* a domain
    // number. With SCTLR.AFE = 0 (it is 0 here) AP[2] = 0 and
    // AP[1:0] = 0b11 = "Read/write at PL1 and unprivileged" (DDI0487M
    // Table G5-9). The Domain field is left 0, so every mapping is in
    // domain 0 and DACR = 0b11 = Manager is what makes them accessible;
    // adding a mapping with a non-zero Domain field would fault.
    // The memory type comes from TEX[2:0], C, B because SCTLR.TRE = 0
    // (no TEX remap, no MAIR). The ARMv8 decode of these encodings
    // (DDI0487M Table G5-11) is what the A53 actually sees:
    //   device: TEX=000, C=0, B=0 -> "Strongly-ordered" on ARMv7, and
    //           *Device-nGnRnE* on ARMv8, always Outer Shareable: the S
    //           bit is IGNORED for every Device type, and for Normal
    //           Inner+Outer Non-cacheable too (DDI0487M G5.7.2.2: the S
    //           bit "Is ignored if the entry refers to any type of
    //           Device memory, or to Normal memory that is Inner
    //           Non-cacheable, Outer Non-cacheable")
    //   wb:     TEX[0]=1, C=1, B=1 -> Normal Write-Back; S = 1 makes it
    //           Outer Shareable - without TEX remap "there is no
    //           distinction between Inner Shareable and Outer Shareable"
    //           (G5.7.2.2) - which is what the 4 cores of the A53 need
    //   nc:     TEX[0]=1, C=0, B=0 -> Normal *Non-cacheable*, always Outer
    //           Shareable (S ignored); Table G5-12 footnote b asks Armv7
    //           software to set S = 1, and it is set. That is a
    //           Normal type, so block data transfers (LDM/STM) and
    //           speculative accesses to it are allowed, which is why the
    //           DMA pool is "nc" and must never become "device":
    //           emac_h616.c memcpy()s into .uncached. See the SCTLR
    //           comment at the end of this function.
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
    //
    // This is not a no-op "because the MMU is off": cache maintenance acts
    // on the caches regardless of translation
    // ("Cache maintenance instructions act on the target cache whether
    // address translation is enabled or not. ... If a stage of translation
    // is disabled, they use the flat address mapping", DDI0487M G5.2.1.2),
    // and the set/way loop in cache.S is not address-based at all, so it
    // really does clean and invalidate L1D and L2 here. On the SD-boot
    // path (the SPL, caches off) it finds everything clean and is cheap;
    // on the U-Boot path it is what keeps the AArch64 kernel's dirty lines
    // from landing in DRAM after the new tables are live. The invalidate
    // half also guarantees no stale line is exposed when C is enabled.
    mmu_flush_dcache();

    // Disable MMU and caches, then set up the new translation regime.
    // Every asm instruction needs an explicit "\n\t": adjacent string
    // literals concatenate *without* a separator and the assembler rejects
    // the result ("garbage following instruction").
    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c1, c0, 0\n\t"  // SCTLR: M=C=I=0
      :
      :
      : "r8");

    asm volatile(
      // The c10,c0,0/1 encoding is MAIR0/MAIR1 *and* PRRR/NMZRR on an
      // ARMv8 core in AArch32: DDI0487M G8.2.111 says "MAIR0 and PRRR are
      // the same register, with a different view depending on the value of
      // TTBCR.EAE: When it is set to 0, the register is as described in
      // PRRR. When it is set to 1, the register is as described in MAIR0"
      // (G8.2.122 for NMZR/MAIR1). EAE stays 0, so these two writes land in
      // the short-descriptor TEX-remap view PRRR/NMZRR, not in the
      // long-descriptor MAIR view, and they are inert either way: TEX remap
      // is off (SCTLR.TRE = 0, bit[28] on ARMv8), and short descriptors take
      // the attributes from TEX/C/B. Keep it that way - PRRR = 0x0000ff00
      // would map every TEX code to Device the moment TRE is set. The two
      // values are Linux's (arch/arm/mm/proc-v7.S:174-177 loads PRRR =
      // 0x0000ff00 and NMRR = 0x00000044; same pair in the secondary-entry
      // path at 527-530), which writes them through the ARMv7 PAR-alias
      // encoding ("mcr p15, 0, r4, c10, c2, 0" / "c10, c2, 1") - on ARMv8 in
      // AArch32 both encodings reach this one register. Linux enables TRE
      // only for its 3-level (LPAE) build, whose crval sets bit[28], and
      // then programs the MAIR view.
      "ldr r8, =0x0000ff00; mcr p15, 0, r8, c10, c0, 0\n\t" // PRRR (alias MAIR0)
      "ldr r8, =0x00000044; mcr p15, 0, r8, c10, c0, 1\n\t" // NMZR (alias MAIR1)
      // TTBCR = 0: EAE = 0 (short descriptors) and N = 0b000, i.e. the
      // TTBR0 table has 4096 entries indexed by VA[31:20] and TTBR1 is not
      // used (see the pagetable declaration).
      "ldr r8, =0x0;        mcr p15, 0, r8, c2, c0, 2\n\t"  // TTBCR
      // DACR = 0b11 -> domain 0 = Manager. 0b11 does *not* mean "domain 3
      // client": the fields are 2 bits per domain, 0b00 = No access,
      // 0b01 = Client, 0b10 = UNPREDICTABLE, 0b11 = Manager (DDI0406C
      // B4.1.43). Every descriptor leaves its Domain field 0, so the two
      // are coupled: a mapping in any other domain would fault.
      "ldr r8, =0x3;        mcr p15, 0, r8, c3, c0, 0"      // DACR
      :
      :
      : "r8");

    // TTBR0: the base goes into bits[31:14] and the low bits are the
    // attributes of the memory the *walk* reads: IRGN[1:0] = {bit0,bit6},
    // RGN = bits[4:3], S = bit[1], NOS = bit[5] (DDI0406C B4.1.153; the
    // ARMv8 AArch32 view is identical, DDI0487M G8.2.167). Only the base is
    // written, so IRGN = 0b00, RGN = 0b00, S = 0: the table walk is
    // Non-cacheable and Non-shareable, so the walker can never read a
    // stale page-table line. That is deliberate - the table itself is
    // mapped Write-Back for software, and a software access and a walk
    // with mismatched memory attributes give UNIQUE, not CONSTRAINED,
    // behaviour (DDI0487M, "Mismatched memory attributes"). It is safe
    // because the table is built once, with the MMU off, and never
    // modified at runtime: a runtime descriptor update would need a
    // clean + invalidate (DCCIMVAC) of the written line and a TLBI, and
    // should set IRGN to Write-Back.
    asm volatile(
      "ldr r8, =pagetable; mcr p15, 0, r8, c2, c0, 0\n\t"   // TTBR0
      "ldr r8, =0x0;       mcr p15, 0, r8, c2, c0, 1"       // TTBR1 (N = 0: unused)
      :
      :
      : "r8");

    // TLBI (c8,c7,0) and the I-cache invalidate (c7,c5,0) are local
    // operations on ARMv8 in AArch32: they affect this PE only (DDI0487M
    // G4.4.7.7 for the TLB invalidation, D7.5.9.12 for ICIALLU). That is
    // fine, because every core runs mmu_init() itself - the boot core from
    // startup.c, each released core from _smp_startup_secondary() in
    // smp.c - and each core has its own MMU, TLB and I-cache. All cores
    // write the same descriptors into the one .bss page table, so their
    // concurrent stores are a benign race (identical values).
    asm volatile(
      "ldr r8, =0x0; mcr p15, 0, r8, c8, c7, 0\n\t"   // invalidate all TLB entries
      "mcr p15, 0, r8, c7, c5, 0\n\t"                 // invalidate I-cache
      "dsb\n\t"
      "isb\n\t"
      "ldr r8, =_ivt; mcr p15, 0, r8, c12, c0, 0\n\t" // VBAR (BROM at 0 is read-only)
      // SCTLR at Non-secure EL1 (DDI0487M G8.2.168). Set: M (bit0), C
      // (bit2), I (bit12) - the same three positions as on ARMv7 - plus
      // LSMAOE (bit4) and nTLSMD (bit3). Cleared, and note that the ARMv8
      // bit *numbers* differ from the ARMv7 ones: AFE is bit[29] (not
      // 21), TRE is bit[28], EE is bit[25] (0 = little-endian, including
      // the table walk), SPAN[23], UWXN[20], WXN[19], nTWI[16],
      // CP15BEN[5]. AFE = 0 keeps the AP[2]/AP[1:0] model the descriptors
      // use, TRE = 0 keeps the TEX/C/B encoding (see the PRRR write).
      //
      // LSMAOE and nTLSMD are the one place where writing the H3's 0x1005
      // unchanged would silently change behaviour on the A53. ARMv7 has no
      // such bits ("Bits[4:3] Reserved, RAO/SBOP", DDI0406C B4.1.149) and
      // the Cortex-A7 treats them as RES1, so the H3 ends up with them
      // set; on ARMv8 both exist (FEAT_LSMAOC, see ID_MMFR4.LSM) and both
      // "reset to 1" on a Warm reset. Writing 0 to them, as 0x1005 does:
      //   nTLSMD = 0: every A32/T32 Load Multiple / Store Multiple access
      //     that the stage 1 translation marks Device-nGRE / nGnRE /
      //     nGnRnE - which is the "device" mapping above, TEX=000,C=0,B=0
      //     = Device-nGnRnE - is *trapped* as a stage 1 Alignment fault
      //     (DDI0487M G8.2.168 and E2.6.5). A compiler-generated block
      //     copy into MMIO (a struct copy, an inlined memcpy over a FIFO
      //     window) works on the H3 and aborts on the H616.
      //   LSMAOE = 0: the same LDM/STM accesses become interruptible in
      //     the middle of the sequence and unordered (DDI0487M G8.2.168),
      //     i.e. register writes to a FIFO can arrive out of order.
      // Setting both restores the ARMv8 reset value, the behaviour the H3
      // has and the value the Linux AArch32 kernel uses (arch/arm/mm/
      // proc-v7-3level.S: crval mmuset = 0x30c03c7d, bits 3 and 4 set).
      // The audit of this framework found no LDM/STM into a Device
      // mapping (MMIO is reached through volatile scalar macros only, and
      // the DMA pool is Normal-Non-cacheable), so this is a
      // future-proofing / cross-SoC-consistency fix, not a live fix.
      "ldr r8, =0x101d; mcr p15, 0, r8, c1, c0, 0\n\t" // SCTLR: M | C | I | LSMAOE | nTLSMD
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