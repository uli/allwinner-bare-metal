// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

//#define SMP_DEBUG

#include <stdint.h>

#include "mmu.h"
#include "smp.h"
#include "util.h"
#include "system.h"            // udelay() - needed for the H616 reset sequence

#ifdef AWBM_PLATFORM_h616

// H616: releasing a secondary core. Two IP blocks provide that function and
// the die revision decides which one a board has: SYS_CFG VER_REG
// (0x03000024) bits[7:0] is 0x00 on the original die, which uses the cluster
// configuration module C0_CPUX_CFG at 0x09010000, and 0x02 on the die that
// uses CPU_SUBSYS_CFG at 0x08100000 plus a per-core power clamp in R_CPUCFG
// (the V1.0 manual documents neither the revision field nor the revision-2
// offsets, which come from the vendor BSP: u-boot's SUNXI_RVBAR_ALTERNATIVE
// and trusted-firmware-a's plat/allwinner/sun50i_h616).
// h616_die_revision() reads VER_REG once and the start/stop functions below
// pick the layout at runtime, so one image runs on both dies.
//
// Both blocks obey the rule that decides the order of the writes: the
// execution state and the reset vector are sampled only during the reset of
// the processor, so the core is put into reset first and they are programmed
// while it is held there.
//
// Both blocks also hand out the reset vector only in one execution state:
// RVBARADDRn_L/H (manual 3.2.5.6) and the Cortex-A53's RVBARADDRx[39:2] input
// are documented "for executing in 64-bit state (AArch64)", so a core released
// in AArch32 starts at 0 - the read-only BROM on H616 (manual 3.1: BROM
// 0x00000000-0x0000FFFF, SRAM A1 0x00020000-0x00027FFF) - and no register
// changes that. Cores are therefore released in AArch64 with
// RVBARADDRn = smp_a64_trampoline(), which performs the whole EL3 part of the
// hand-off (CPTR_EL3, GIC CPU interface, SCR/SPSR/ELR) and ERETs to the
// application's Non-secure AArch32 EL1 entry, boot.S's _smp_trampoline_a32.

// SYS_CFG VER_REG; the offsets are spelled out so smp.c needs no EMAC header.
#define SYS_CFG_VER_REG  0x03000024

// Die revision 2's per-core control register at +0x60 is not in the V1.0
// manual's register list; its offsets come from TF-A's sunxi_cpucfg_ncat.h.
#define C0_CPUX_BASE     0x09010000
#define C0_RST_CTRL      MEM(C0_CPUX_BASE + 0x00)  // die 0: bits 3:0 = core reset (1 = de-assert)
#define C0_CTRL_REG0     MEM(C0_CPUX_BASE + 0x10)  // die 0: bits 27:24 = AA64NAA32 per core
#define RVBARADDR_L(n)   MEM(C0_CPUX_BASE + 0x40 + (n) * 8)
#define RVBARADDR_H(n)   MEM(C0_CPUX_BASE + 0x44 + (n) * 8)
#define C0_CPU_CTRL(n)   MEM(C0_CPUX_BASE + 0x60 + (n) * 4)
                                                      // die 2: bit0 = core reset (0 = assert),
                                                      // bit8 = debug power-up request
#define C0_DBG_REG0      MEM(C0_CPUX_BASE + 0xc0)      // DBGPWRDUP: bit n = core debug power
#define C0_CPU_STATUS    MEM(C0_CPUX_BASE + 0x80)      // per-core WFI/running status

// CPU_SUBSYS_CFG, the block die revision 2 releases cores through.
#define CPU_SUBSYS_BASE  0x08100000
#define CPUS_CPU_CTRL(n) MEM(CPU_SUBSYS_BASE + 0x20 + (n) * 4)
                                                      // die 2: bit0 = release in AArch64
#define CPUS_RVBAR_L(n)  MEM(CPU_SUBSYS_BASE + 0x40 + (n) * 8)
#define CPUS_RVBAR_H(n)  MEM(CPU_SUBSYS_BASE + 0x44 + (n) * 8)

// R_CPUCFG, the power-domain-side CPU configuration block: not in the V1.0
// manual, base and offsets from TF-A's sun50i_h616 headers (the power clamp
// gates every core, on both die revisions).
#define R_CPUCFG_BASE    0x07000400
#define R_CPUCFG_PWRON_RST  MEM(R_CPUCFG_BASE + 0x40)  // cluster: bit n = power-on reset
#define R_CPUCFG_GATING     MEM(R_CPUCFG_BASE + 0x44)  // cluster: bit n = output clamps (1 = clamped)
#define R_CPUCFG_CLAMP(n) MEM(R_CPUCFG_BASE + 0x50 + (n) * 4)
                                                      // 0xff = power removed, 0 = powered
#define R_CPUCFG_PWR(n)  MEM(R_CPUCFG_BASE + 0x70 + (n) * 4)
                                                      // die 2: bit0 = power-on reset, bit1 = core output clamps
// Core power-off of the CPUIDLE hardware: these two act on the core that
// WRITES them, so smp_stop_secondary_core(), which runs on another core,
// cannot use them; they are kept as the documented way for a core to shut
// itself down.
#define R_CPUCFG_CPUIDLE_EN MEM(R_CPUCFG_BASE + 0x100)
                                                      // unlock: write 0x16aa0000, then 0xaa160001
#define R_CPUCFG_CORE_CLOSE MEM(R_CPUCFG_BASE + 0x104)
                                                      // BIT(core) = power off the writing core

extern uint32_t _smp_trampoline_a32; // boot.S, entered in AArch32 EL3
extern void start_secondary(void);   // boot.S, AArch32 secondary entry (EL1)

// The AArch64 trampoline the cores are released into: smp_a64_trampoline.S,
// assembled by the aarch64 toolchain and linked in as the data blob of
// configure.sh's a64_blob rule.
#include "smp_a64_trampoline.h"

extern const uint8_t _binary_smp_a64_trampoline_bin_start[];
extern const uint8_t _binary_smp_a64_trampoline_bin_end[];

// Copy of the blob. Uncached like _smp_secondary_sp: the released core fetches
// these instructions with its MMU and caches off, so the writes have to have
// left this core's caches - in the Non-cacheable mapping of mmu.c they go
// straight to DRAM and no D-cache clean is needed. 2KB-aligned because the blob
// doubles as the core's VBAR_EL3 table, whose base must be 2KB-aligned.
__attribute__((section("UNCACHED"), aligned(2048)))
static uint8_t smp_a64_trampoline_blob[SMP_A64_SIZE];

// The address to write to RVBARADDRn: the blob, with the AArch32 entry address
// patched into its first word (SMP_A64_A32_ENTRY_OFF). Byte-wise because the
// source is a data blob with no alignment guarantee.
static uint32_t smp_a64_trampoline(void)
{
  static uint32_t vector;
  uint32_t n, size = (uint32_t)(_binary_smp_a64_trampoline_bin_end -
                                _binary_smp_a64_trampoline_bin_start);

  if (vector)
    return vector;

  if (size > SMP_A64_SIZE)
    size = SMP_A64_SIZE;
  for (n = 0; n < size; n++)
    smp_a64_trampoline_blob[n] = _binary_smp_a64_trampoline_bin_start[n];

  *(volatile uint32_t *)&smp_a64_trampoline_blob[SMP_A64_A32_ENTRY_OFF] =
    (uint32_t)&_smp_trampoline_a32;
  asm volatile("dsb");

  vector = (uint32_t)smp_a64_trampoline_blob + SMP_A64_CODE_OFF;
  return vector;
}

// SYS_CFG VER_REG (die revision in bits[7:0]), read once. 0x00 is a legal
// value (the original die), so the "not read yet" marker cannot be 0.
uint32_t h616_die_revision(void)
{
  static uint32_t revision = 0xffffffff;

  if (revision == 0xffffffff)
    revision = MEM(SYS_CFG_VER_REG) & 0xff;

  return revision;
}

// 1 if this die releases cores through CPU_SUBSYS_CFG 0x08100000, 0 for
// C0_CPUX_CFG 0x09010000: u-boot's rule is "the alternative address for every
// H616 whose VER_REG[7:0] is not 0".
static int h616_die_uses_cpusubsys(void)
{
  return h616_die_revision() != 0;
}

// Die revision 2 puts every core behind an active-low power clamp in R_CPUCFG.
// The ramp steps are the vendor sequence (u-boot/trusted-firmware-a
// sunxi_cpu_ops.c); the final udelay(1) lets the supply settle before the core
// comes out of reset.
static void h616_cpu_set_power(int cpuid, int on)
{
  if (on) {
    if (R_CPUCFG_CLAMP(cpuid) == 0)
      return;
    R_CPUCFG_CLAMP(cpuid) = 0xfe;
    R_CPUCFG_CLAMP(cpuid) = 0xf8;
    R_CPUCFG_CLAMP(cpuid) = 0xe0;
    R_CPUCFG_CLAMP(cpuid) = 0x80;
    R_CPUCFG_CLAMP(cpuid) = 0x00;
    udelay(1);
  } else {
    if (R_CPUCFG_CLAMP(cpuid) == 0xff)
      return;
    R_CPUCFG_CLAMP(cpuid) = 0xff;
  }
}

// Die revision 0: release a core through C0_CPUX_CFG (manual 3.2.5).
//
// The reset vector and AA64Naa32 are sampled *while the core is in reset*,
// so the core is put in reset first, the registers are programmed, and the
// reset is released afterwards (manual 3.2.5.1 / 3.2.5.2: C0_RST_CTRL
// bits[3:0] CORE_RESET, 0 = assert, 1 = de-assert; C0_CTRL_REG0 bits[27:24]
// AA64NAA32, "sampled only during reset of the processor"). AA64NAA32 is set
// because the reset vector is only taken in AArch64 (see the comment at the top
// of this file), so the core starts at smp_a64_trampoline() and reaches
// _smp_trampoline_a32 (boot.S) in Non-secure AArch32 EL1 from there.
//
// Supply, output clamps and power-on reset are not in C0_CPUX_CFG but in
// R_CPUCFG; the order of the writes below is TF-A's PSCI CPU_ON for this die
// revision (sunxi_cpu_ops.c, per-cluster-registers branch).
static void h616_cpu_start_legacy(int cpuid)
{
  uint32_t vector = smp_a64_trampoline();

  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
  R_CPUCFG_PWRON_RST &= ~BIT(cpuid);    // assert power-on reset
  udelay(10);
  C0_CTRL_REG0 |= BIT(24 + cpuid);  // release the core in AArch64
  RVBARADDR_H(cpuid) = 0;       // app runs at 0x40000000, bits [39:32] = 0
  RVBARADDR_L(cpuid) = vector;
  asm volatile("dsb");
  udelay(10);
  h616_cpu_set_power(cpuid, 1); // ramp the core supply up
  R_CPUCFG_GATING &= ~BIT(cpuid);       // release the core output clamps
  R_CPUCFG_PWRON_RST |= BIT(cpuid);     // de-assert the power-on reset
  asm volatile("dsb");
  udelay(10);
  C0_RST_CTRL |= BIT(cpuid);    // de-assert core reset
  C0_DBG_REG0 |= BIT(cpuid);    // power up the core's debug block
  asm volatile("dsb");
}

// Die revision 2: the same operation through CPU_SUBSYS_CFG 0x08100000 plus
// the R_CPUCFG power block, in the order of the vendor's PSCI CPU_ON sequence
// (u-boot/trusted-firmware-a sunxi_cpu_ops.c). That code sets bit0 of the
// CPU_SUBSYS_CFG control register to release the core in AArch64, the state
// this SoC samples CPUS_RVBAR_L/H in, and does so before the reset is
// released; the AArch64 trampoline then hands the core to AArch32 EL3. The
// power ramp precedes the clamp release.
static void h616_cpu_start_cpusubsys(int cpuid)
{
  uint32_t vector = smp_a64_trampoline();

  C0_CPU_CTRL(cpuid) &= ~BIT(0);      // assert the core reset
  R_CPUCFG_PWR(cpuid) &= ~BIT(0);     // assert the power-on reset
  CPUS_CPU_CTRL(cpuid) |= BIT(0);     // release the core in AArch64
  CPUS_RVBAR_H(cpuid) = 0;            // app runs at 0x40000000, bits [39:32] = 0
  CPUS_RVBAR_L(cpuid) = vector;
  asm volatile("dsb");
  udelay(10);
  h616_cpu_set_power(cpuid, 1);       // ramp the core's supply up
  R_CPUCFG_PWR(cpuid) &= ~BIT(1);     // release the core output clamps
  R_CPUCFG_PWR(cpuid) |= BIT(0);      // de-assert the power-on reset
  asm volatile("dsb");
  udelay(10);
  C0_CPU_CTRL(cpuid) |= BIT(0);       // de-assert the core reset: it boots here
  C0_CPU_CTRL(cpuid) |= BIT(8);       // debug power-up request
  asm volatile("dsb");
}

#else

#define CPU_REG(n) (*(volatile uint32_t *)(0x01f01c00 + (n)))

#define CPU_RST_CTRL_REG(n) CPU_REG(0x40 + (n)*0x40)
#define CPU_CTRL_REG(n)     CPU_REG(0x44 + (n)*0x40)
#define CPU_STATUS_REG(n)   CPU_REG(0x48 + (n)*0x40)

#endif

#ifdef AWBM_PLATFORM_h616
// One stack pointer per core (boot.S; placed in the uncached section, so the
// value is visible to a core whose MMU and caches are still off).
extern volatile uint32_t _smp_secondary_sp[4];
#else
extern volatile uint32_t _smp_secondary_sp;
#endif
volatile secondary_task_t tasks[4] = {};

void smp_start_secondary_core(int cpuid, secondary_task_t task, void *stack, uint32_t stack_size)
{
  tasks[cpuid]            = task;
#ifdef AWBM_PLATFORM_h616
  _smp_secondary_sp[cpuid] = (uint32_t)stack + stack_size - 0x400;
  // A released core starts with its MMU and caches off, so everything it
  // fetches before mmu_init() - its code, starting with boot.S's entry - has
  // to be in DRAM. The image reached DRAM through the loader's cacheable
  // mapping (the BROM's FEL runs with its MMU off and its D-cache on, which
  // makes all of DRAM write-back), so it can still sit in this cluster's
  // caches; only the primary core, which shares them, would see it.
  mmu_flush_dcache();
  // The two die revisions release a core through two register blocks; the
  // layout is picked at runtime (see the comment at the top of this file).
  if (h616_die_uses_cpusubsys())
    h616_cpu_start_cpusubsys(cpuid);
  else
    h616_cpu_start_legacy(cpuid);
#else
  _smp_secondary_sp        = (uint32_t)stack + stack_size - 0x400;
  CPU_RST_CTRL_REG(cpuid) = 0x3;
#endif
}

void smp_stop_secondary_core(int cpuid)
{
#ifdef AWBM_PLATFORM_h616
  if (h616_die_uses_cpusubsys()) {
    // Die revision 2: the remote power-off, the exact mirror of
    // h616_cpu_start_cpusubsys(). This function runs on a *different* core
    // than the one it shuts down, which is why the CPUIDLE pair (the
    // registers that act on the writing core) cannot be used here. Core 0's
    // output clamps stay off: clamping the boot core takes the cluster down.
    C0_CPU_CTRL(cpuid) &= ~BIT(8);     // drop the debug power-up request
    if (cpuid != 0)
      R_CPUCFG_PWR(cpuid) |= BIT(1);   // activate the core output clamps
    R_CPUCFG_PWR(cpuid) &= ~BIT(0);    // assert the power-on reset
    h616_cpu_set_power(cpuid, 0);      // clamp to 0xff: power removed
  } else
  // Die revision 0: the mirror of h616_cpu_start_legacy(), which touches no
  // power register - asserting the core reset is the complete stop.
  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
#else
  CPU_RST_CTRL_REG(cpuid) = 0;
#endif
}

void init_sp_irq(uint32_t addr);

#include "system.h"
#include "uart.h"

void _smp_startup_secondary(int cpuid)
{
#ifdef SMP_DEBUG
  register volatile uint32_t sp asm("sp");
#endif
#ifdef AWBM_PLATFORM_h616
  init_sp_irq(_smp_secondary_sp[cpuid] + 0x400);
#else
  init_sp_irq(_smp_secondary_sp + 0x400);
#endif

  mmu_init();
  uart_print("Secondary boot\r\n");
#ifdef SMP_DEBUG
  uart_print_uint32(sp);
#ifdef AWBM_PLATFORM_h616
  uart_print_uint32(_smp_secondary_sp[cpuid]);
#else
  uart_print_uint32(_smp_secondary_sp);
#endif
#endif
  while (1) {
    if (tasks[cpuid])
      tasks[cpuid]();
  }
}