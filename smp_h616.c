// The die revision picks the registers that release a secondary core:
// VER_REG (SYS_CFG 0x03000024) bits[7:0] = 0x00, the original die, uses
// C0_CPUX_CFG's cluster registers; 0x02 uses per-core registers in C0_CPUX_CFG
// and CPU_SUBSYS_CFG 0x08100000; R_CPUCFG carries the power sequence on both.
// The V1.0 manual documents neither the revision field nor the die-2 offsets;
// they come from the vendor BSP (u-boot's SUNXI_RVBAR_ALTERNATIVE, TF-A's
// sunxi_cpu_ops.c).
//
// The reset vector and the execution state are sampled only during reset of
// the processor, and the reset vector is only used in AArch64 (manual 3.2.5.2 /
// 3.2.5.6; DDI0500J Table A-3). The start sequences therefore hold the core
// in reset while they program both and release it in AArch64 at
// smp_a64_trampoline(), which ERETs to boot.S's _smp_trampoline_a32 in
// Non-secure AArch32 EL1.

#include <stdint.h>

#include "mmu.h"
#include "smp.h"
#include "util.h"
#include "system.h"

// SYS_CFG VER_REG; spelled out to avoid an emac_h616.h include.
#define SYS_CFG_VER_REG  0x03000024

// C0_CPUX_CFG (manual 3.2.4); the +0x60 per-core register is die 2's, from
// TF-A's sunxi_cpucfg_ncat.h (not in the manual's register list).
#define C0_CPUX_BASE     0x09010000
#define C0_RST_CTRL      MEM(C0_CPUX_BASE + 0x00)  // die 0: bits 3:0 = core reset (1 = de-assert)
#define C0_CTRL_REG0     MEM(C0_CPUX_BASE + 0x10)  // die 0: bits 27:24 = AA64NAA32 per core
#define RVBARADDR_L(n)   MEM(C0_CPUX_BASE + 0x40 + (n) * 8)
#define RVBARADDR_H(n)   MEM(C0_CPUX_BASE + 0x44 + (n) * 8)
// die 2: bit0 = core reset (0 = assert), bit8 = debug power-up request
#define C0_CPU_CTRL(n)   MEM(C0_CPUX_BASE + 0x60 + (n) * 4)
#define C0_DBG_REG0      MEM(C0_CPUX_BASE + 0xc0)  // DBGPWRDUP: bit n = core debug power
#define C0_CPU_STATUS    MEM(C0_CPUX_BASE + 0x80)  // per-core WFI/WFE standby status

#define CPU_SUBSYS_BASE  0x08100000
// die 2: bit0 = release the core in AArch64
#define CPUS_CPU_CTRL(n) MEM(CPU_SUBSYS_BASE + 0x20 + (n) * 4)
#define CPUS_RVBAR_L(n)  MEM(CPU_SUBSYS_BASE + 0x40 + (n) * 8)
#define CPUS_RVBAR_H(n)  MEM(CPU_SUBSYS_BASE + 0x44 + (n) * 8)

// R_CPUCFG, the power block: not in the V1.0 manual, base and offsets from
// TF-A's sun50i_h616 headers.
#define R_CPUCFG_BASE    0x07000400
#define R_CPUCFG_PWRON_RST  MEM(R_CPUCFG_BASE + 0x40)  // cluster: bit n = power-on reset
#define R_CPUCFG_GATING     MEM(R_CPUCFG_BASE + 0x44)  // cluster: bit n = output clamps (1 = clamped)
// 0xff = power removed, 0 = powered
#define R_CPUCFG_CLAMP(n) MEM(R_CPUCFG_BASE + 0x50 + (n) * 4)
// die 2: bit0 = power-on reset, bit1 = core output clamps
#define R_CPUCFG_PWR(n)  MEM(R_CPUCFG_BASE + 0x70 + (n) * 4)
// CPUIDLE power-off acts on the writing core (TF-A's sunxi_power.c), so
// smp_stop_secondary_core() cannot use it; kept for reference.
// Unlock CPUIDLE_EN: write 0x16aa0000, then 0xaa160001.
#define R_CPUCFG_CPUIDLE_EN MEM(R_CPUCFG_BASE + 0x100)
#define R_CPUCFG_CORE_CLOSE MEM(R_CPUCFG_BASE + 0x104)  // BIT(core) = power off the writing core

extern uint32_t _smp_trampoline_a32; // boot.S, entered in Non-secure AArch32 EL1
extern void start_secondary(void);   // boot.S, AArch32 secondary entry (EL1)

// The AArch64 trampoline the cores are released into: smp_a64_trampoline.S,
// assembled by the aarch64 toolchain and linked in as the data blob of
// configure.sh's a64_blob rule.
#include "smp_a64_trampoline.h"

extern const uint8_t _binary_smp_a64_trampoline_bin_start[];
extern const uint8_t _binary_smp_a64_trampoline_bin_end[];

// The released core fetches the blob with its MMU and caches off, so it has to
// sit in the UNCACHED section (mmu_h616.c maps it Non-cacheable - the copies go
// straight to DRAM). 2KB-aligned: the blob doubles as the core's VBAR_EL3
// vector table, whose base must be 2KB-aligned.
__attribute__((section("UNCACHED"), aligned(2048)))
static uint8_t smp_a64_trampoline_blob[SMP_A64_SIZE];

// The RVBARADDRn value: the blob with the AArch32 entry address patched in.
// Byte-wise copy: the source blob has no alignment guarantee.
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

// Read once; 0x00 is a legal revision, so the not-read-yet marker cannot be 0.
uint32_t h616_die_revision(void)
{
  static uint32_t revision = 0xffffffff;

  if (revision == 0xffffffff)
    revision = MEM(SYS_CFG_VER_REG) & 0xff;

  return revision;
}

// u-boot's rule: every H616 whose VER_REG[7:0] is not 0 releases its cores
// through the alternative CPU_SUBSYS_CFG block.
static int h616_die_uses_cpusubsys(void)
{
  return h616_die_revision() != 0;
}

// The clamp ramp and the udelay are the vendor sequence (TF-A's sunxi_cpu_ops.c).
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

// Die revision 0: C0_CPUX_CFG. The write order is TF-A's PSCI CPU_ON for this
// die revision (sunxi_cpu_ops.c, per-cluster-registers branch); the power
// registers are in R_CPUCFG, not in C0_CPUX_CFG.
static void h616_cpu_start_legacy(int cpuid)
{
  uint32_t vector = smp_a64_trampoline();

  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
  R_CPUCFG_PWRON_RST &= ~BIT(cpuid);    // assert power-on reset
  udelay(10);
  C0_CTRL_REG0 |= BIT(24 + cpuid);  // AA64NAA32: the core starts in AArch64
  RVBARADDR_H(cpuid) = 0;       // the blob is below 4 GB: bits [39:32] = 0
  RVBARADDR_L(cpuid) = vector;
  asm volatile("dsb");
  udelay(10);
  h616_cpu_set_power(cpuid, 1);
  R_CPUCFG_GATING &= ~BIT(cpuid);       // release the core output clamps
  R_CPUCFG_PWRON_RST |= BIT(cpuid);     // de-assert the power-on reset
  asm volatile("dsb");
  udelay(10);
  C0_RST_CTRL |= BIT(cpuid);    // de-assert core reset
  C0_DBG_REG0 |= BIT(cpuid);    // power up the core's debug block
  asm volatile("dsb");
}

// Die revision 2: the same through CPU_SUBSYS_CFG plus the R_CPUCFG power
// block, in the order of TF-A's PSCI CPU_ON (sunxi_cpu_ops.c); bit0 of
// CPUS_CPU_CTRL is the AArch64 start-state select (TF-A: "Set CPU to start in
// AArch64 mode"), set before the reset is released.
static void h616_cpu_start_cpusubsys(int cpuid)
{
  uint32_t vector = smp_a64_trampoline();

  C0_CPU_CTRL(cpuid) &= ~BIT(0);      // assert the core reset
  R_CPUCFG_PWR(cpuid) &= ~BIT(0);     // assert the power-on reset
  CPUS_CPU_CTRL(cpuid) |= BIT(0);     // select the AArch64 start state
  CPUS_RVBAR_H(cpuid) = 0;            // the blob is below 4 GB: bits [39:32] = 0
  CPUS_RVBAR_L(cpuid) = vector;
  asm volatile("dsb");
  udelay(10);
  h616_cpu_set_power(cpuid, 1);
  R_CPUCFG_PWR(cpuid) &= ~BIT(1);     // release the core output clamps
  R_CPUCFG_PWR(cpuid) |= BIT(0);      // de-assert the power-on reset
  asm volatile("dsb");
  udelay(10);
  C0_CPU_CTRL(cpuid) |= BIT(0);       // de-assert the core reset: it boots here
  C0_CPU_CTRL(cpuid) |= BIT(8);       // debug power-up request
  asm volatile("dsb");
}

void smp_start_secondary_core(int cpuid, secondary_task_t task, void *stack, uint32_t stack_size)
{
  tasks[cpuid] = task;
  _smp_secondary_sp[cpuid] = (uint32_t)stack + stack_size - 0x400;
  // The released core fetches its entry code with the MMU and caches off, so
  // the image has to be in DRAM: clean this cluster's caches, whatever the
  // loader left in them.
  mmu_flush_dcache();
  if (h616_die_uses_cpusubsys())
    h616_cpu_start_cpusubsys(cpuid);
  else
    h616_cpu_start_legacy(cpuid);
}

void smp_stop_secondary_core(int cpuid)
{
  if (h616_die_uses_cpusubsys()) {
    // Die revision 2: the exact mirror of h616_cpu_start_cpusubsys(). This
    // function runs on a *different* core than the one it shuts down, which
    // is why the CPUIDLE pair (the registers that act on the writing core)
    // cannot be used here. Core 0's output clamps stay off: clamping the boot
    // core takes the cluster down.
    C0_CPU_CTRL(cpuid) &= ~BIT(8);     // drop the debug power-up request
    if (cpuid != 0)
      R_CPUCFG_PWR(cpuid) |= BIT(1);   // activate the core output clamps
    R_CPUCFG_PWR(cpuid) &= ~BIT(0);    // assert the power-on reset
    h616_cpu_set_power(cpuid, 0);
  } else
  // Die revision 0: asserting the core reset is the complete stop; nothing
  // else needs unwinding.
  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
}
