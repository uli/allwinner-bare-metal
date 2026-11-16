// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

//#define SMP_DEBUG

#include <stdint.h>

#include "mmu.h"
#include "smp.h"
#include "util.h"
#include "system.h"            // udelay() - needed for the H616 reset sequence

#ifdef AWBM_PLATFORM_h616

// H616: releasing a secondary core. Two different IP blocks provide that
// functionality and the die revision decides which one a board has. The die
// revision is in SYS_CFG VER_REG (0x03000024, manual 3.5.4.1) bits[7:0]
// (the manual documents bits 13:8 - the boot-source and FEL pins - and
// leaves 7:0 blank), and the vendor BSP distinguishes 0x00 from 0x02:
//   - die revision 0: the cluster 0 configuration module C0_CPUX_CFG at
//     0x09010000 (manual 3.2.4 / 3.2.5) - C0_RST_CTRL +0x00 bits[3:0]
//     per-core reset (0 = assert, 1 = de-assert), C0_CTRL_REG0 +0x10
//     bits[27:24] AA64NAA32 per core (0 = AArch32, 1 = AArch64),
//     RVBARADDRn_L/H +0x40 + n*8 / +0x44 + n*8.
//   - die revision 2: a different block at CPU_SUBSYS_CFG 0x08100000 -
//     a per-core control register at +0x20 + n*4 whose bit0 selects the
//     execution state to release the core into (1 = AArch64), the reset
//     vector base address registers at +0x40 + n*8 / +0x44 + n*8, and the
//     per-core reset bit moved to C0_CPUX_CFG +0x60 + n*4 bit0 (its bit8
//     is the debug power-up request). The V1.0 manual documents
//     0x08100000 only as CPU_SUBSYS_CTRL (GIC-400 and JTAG, up to +0x1c)
//     and C0_CPUX_CFG +0x60 not at all, so the revision-2 layout is the
//     BSP one: u-boot/trusted-firmware-a plat/allwinner/common/include/
//     sunxi_cpucfg_ncat.h (SUNXI_CPU_CTRL_REG, SUNXI_ALT_RVBAR_LO/HI_REG,
//     SUNXI_C0_CPU_CTRL_REG) with plat/allwinner/sun50i_h616/include/
//     sunxi_cpucfg.h, which selects it exactly when VER_REG[7:0] == 2, and
//     u-boot arch/arm/mach-sunxi/{Kconfig,rmr_switch.S}, which take
//     0x08100040 as the "alternative" RVBAR for every H616 whose
//     SRAM_VER_REG[7:0] is not 0 ("The H616 die exists in at least two
//     variants, with one having the RVBAR registers at a different
//     address").
// h616_die_revision() below reads VER_REG once, and smp_start_secondary_core()
// / smp_stop_secondary_core() pick the two layouts at runtime, so one image
// runs on both dies.
//
// Both blocks obey the same rule: the execution state and the reset vector
// are sampled only during the reset of the processor, so the core is put
// into reset first and they are programmed while it is held there. The
// framework releases its cores in AArch32 (AA64NAA32 = 0 on die 0,
// CPU_SUBSYS_CFG control bit0 cleared on die 2) because the application is
// AArch32; the AArch64 release (bit set) is what an AArch64 EL3 firmware
// asks for (u-boot/trusted-firmware-a's plat/allwinner/common/
// sunxi_cpu_ops.c sets it in its PSCI CPU_ON). That bit is a software
// choice, not a hardware requirement: u-boot's arch/arm/mach-sunxi/
// rmr_switch.S records that "All 64-bit capable Allwinner SoCs reset in
// AArch32 (and continue to execute the Boot ROM in this state)", and the
// reset default of CTRL_REG0 (0x80000000) has AA64NAA32 clear.

// SYS_CFG VER_REG. emac_h616.h names the same block's +0x30 register; the
// offsets are spelled out here so smp.c needs no EMAC header.
#define SYS_CFG_VER_REG  0x03000024

// die revision 2: C0_CPUX_CFG per-core control register, not in the V1.0
// manual's register list (it jumps from RVBARADDR3_H +0x5c to
// C0_CPU_STATUS +0x80); offsets from TF-A's sunxi_cpucfg_ncat.h.
#define C0_CPUX_BASE     0x09010000
#define C0_RST_CTRL      MEM(C0_CPUX_BASE + 0x00)  // die 0: bits 3:0 = core reset (1 = de-assert)
#define C0_CTRL_REG0     MEM(C0_CPUX_BASE + 0x10)  // die 0: bits 27:24 = AA64NAA32 per core
#define RVBARADDR_L(n)   MEM(C0_CPUX_BASE + 0x40 + (n) * 8)
#define RVBARADDR_H(n)   MEM(C0_CPUX_BASE + 0x44 + (n) * 8)
#define C0_CPU_CTRL(n)   MEM(C0_CPUX_BASE + 0x60 + (n) * 4)
                                                      // die 2: bit0 = core reset (0 = assert),
                                                      // bit8 = debug power-up request

// CPU_SUBSYS_CFG, the block die revision 2 releases cores through.
#define CPU_SUBSYS_BASE  0x08100000
#define CPUS_CPU_CTRL(n) MEM(CPU_SUBSYS_BASE + 0x20 + (n) * 4)
                                                      // die 2: bit0 = release in AArch64
#define CPUS_RVBAR_L(n)  MEM(CPU_SUBSYS_BASE + 0x40 + (n) * 8)
#define CPUS_RVBAR_H(n)  MEM(CPU_SUBSYS_BASE + 0x44 + (n) * 8)

// R_CPUCFG, the power-domain-side CPU configuration block. Not in the V1.0
// manual at all; base and offsets from TF-A plat/allwinner/sun50i_h616/
// include/sunxi_mmap.h and common/include/sunxi_cpucfg_ncat.h. Die
// revision 2 gates every core through the active-low power clamp here.
#define R_CPUCFG_BASE    0x07000400
#define R_CPUCFG_CLAMP(n) MEM(R_CPUCFG_BASE + 0x50 + (n) * 4)
                                                      // 0xff = power removed, 0 = powered
#define R_CPUCFG_PWR(n)  MEM(R_CPUCFG_BASE + 0x70 + (n) * 4)
                                                      // bit0 = power-on reset, bit1 = core output clamps
// Core power-off of the CPUIDLE hardware. Both are written the same way on
// every H616 die (trusted-firmware-a checks no die revision here), and they
// act on the core that WRITES them: sunxi_cpu_power_off_self() in
// plat/allwinner/sun50i_h616/sunxi_power.c derives the core number from
// read_mpidr(), and the remote case is the clamp/power-on-reset pair above
// (sunxi_cpu_off() in plat/allwinner/common/sunxi_cpu_ops.c: "We can't turn
// ourself off like this, but it works for other cores"). So this pair is
// NOT what smp_stop_secondary_core() runs - it runs on another core. Kept
// as the documented registers for a core shutting *itself* down.
#define R_CPUCFG_CPUIDLE_EN MEM(R_CPUCFG_BASE + 0x100)
                                                      // unlock: write 0x16aa0000, then 0xaa160001
#define R_CPUCFG_CORE_CLOSE MEM(R_CPUCFG_BASE + 0x104)
                                                      // BIT(core) = power off the writing core

extern uint32_t _smp_trampoline_a32; // boot.S, entered in AArch32 EL3
extern void start_secondary(void);   // boot.S, AArch32 secondary entry (EL1)

// SYS_CFG VER_REG (die revision in bits[7:0]), read once: it is read-only
// hardware state, and 0x00 is a legal value (the original die), so the
// "not read yet" marker cannot be 0.
uint32_t h616_die_revision(void)
{
  static uint32_t revision = 0xffffffff;

  if (revision == 0xffffffff)
    revision = MEM(SYS_CFG_VER_REG) & 0xff;

  return revision;
}

// The four helpers below drive the release registers directly; they are the
// core-release mechanism of this framework (no firmware call, no PSCI).

// 1 if this die releases cores through CPU_SUBSYS_CFG 0x08100000, 0 if it
// has them in C0_CPUX_CFG 0x09010000 (manual 3.2.4). The dies that exist
// are 0x00 (C0_CPUX_CFG) and 0x02 (CPU_SUBSYS_CFG, TF-A plat/allwinner/
// sun50i_h616/include/sunxi_cpucfg.h); any other value follows u-boot's
// rule (arch/arm/mach-sunxi/Kconfig, SUNXI_RVBAR_ALTERNATIVE: the
// CPU_SUBSYS_CFG address is the one to use "if the SoC variant ID (stored
// in SRAM_VER_REG[7:0]) is not 0").
static int h616_die_uses_cpusubsys(void)
{
  return h616_die_revision() != 0;
}

// Die revision 2 puts every core behind an active-low power clamp in
// R_CPUCFG: 0xff = power removed, 0 = full power. The ramp values are the
// vendor sequence that u-boot/trusted-firmware-a plat/allwinner/common/
// sunxi_cpu_ops.c records, and the ramp-up ends with udelay(1) so the
// supply settles before the core comes out of reset.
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
// The reset vector and AA64NAA32 are sampled *while the core is in reset*,
// so the core is put in reset first, the registers are programmed, and the
// reset is released afterwards (manual 3.2.5.1 / 3.2.5.2: C0_RST_CTRL
// bits[3:0] CORE_RESET, 0 = assert, 1 = de-assert; C0_CTRL_REG0 bits[27:24]
// AA64NAA32, "sampled only during reset of the processor", 0 = AArch32,
// 1 = AArch64; RVBARADDRn_L/H at 0x40 + n*8 is the reset vector of both
// states - the manual documents no separate AArch32 vector register, and
// u-boot programs this very register before triggering the reset with
// RMR_EL3.RR (arch/arm/mach-sunxi/rmr_switch.S)).
//
// AA64NAA32 = 0: the core comes out of reset in AArch32 Monitor mode
// (EL3) at RVBARADDRn, where _smp_trampoline_a32 (boot.S) performs the
// EL3 -> AArch32 EL1 (SVC) hand-off, the same sequence the SD-boot SPL
// uses (h616_spl_head.S, spl_enter_el1_svc), and jumps to
// start_secondary. The bit is *cleared* rather than left alone: it is the
// reset default of CTRL_REG0 (0x80000000), but a first stage that had
// already released this core in AArch64 (an AArch64 SPL, an EL3 firmware's
// CPU_ON) would have set it - and it is sampled only now, at this release.
//
// AA64NAA32 = 1 would need 64-bit entry code: ARM DDI0487M's RMR_EL3.AA64
// (the architectural view of this bit) says the PE starts at the
// "IMPLEMENTATION DEFINED reset vector address of the specified Execution
// state", and the AArch32 Reset pseudocode takes that same vector when the
// core boots in AArch32 with EL3 implemented, so one RVBARADDRn serves
// both states.
static void h616_cpu_start_legacy(int cpuid)
{
  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
  udelay(10);
  C0_CTRL_REG0 &= ~BIT(24 + cpuid);   // release the core into AArch32 (EL3)
  RVBARADDR_H(cpuid) = 0;       // app runs at 0x40000000, bits [39:32] = 0
  RVBARADDR_L(cpuid) = (uint32_t)&_smp_trampoline_a32;
  asm volatile("dsb");
  udelay(10);
  C0_RST_CTRL |= BIT(cpuid);    // de-assert core reset
  asm volatile("dsb");
}

// Die revision 2: the same operation through CPU_SUBSYS_CFG 0x08100000 plus
// the R_CPUCFG power block. The order of the writes is the vendor sequence
// that u-boot/trusted-firmware-a plat/allwinner/common/sunxi_cpu_ops.c uses
// for this die in its PSCI CPU_ON, with one deliberate change: that code
// SETS bit0 of the CPU_SUBSYS_CFG control register to release the core in
// AArch64, the framework CLEARS it, because the application is AArch32. The
// core therefore comes out of reset in AArch32 Monitor mode (EL3) at
// CPUS_RVBAR_L/H, exactly like the die-revision-0 path, and
// _smp_trampoline_a32 (boot.S) does the EL3 -> AArch32 EL1 (SVC) hand-off.
//
// The core reset bit and the execution-state bit are sampled during the
// reset of the processor, so they are programmed while the core is held in
// reset; the power ramp happens before the clamps and the power-on reset are
// released, so the core has supply before it can boot.
static void h616_cpu_start_cpusubsys(int cpuid)
{
  C0_CPU_CTRL(cpuid) &= ~BIT(0);      // assert the core reset
  R_CPUCFG_PWR(cpuid) &= ~BIT(0);     // assert the power-on reset
  CPUS_CPU_CTRL(cpuid) &= ~BIT(0);    // 0 = release the core in AArch32
  CPUS_RVBAR_H(cpuid) = 0;            // app runs at 0x40000000, bits [39:32] = 0
  CPUS_RVBAR_L(cpuid) = (uint32_t)&_smp_trampoline_a32;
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
  // The two H616 die revisions release a core through two different register
  // blocks (see the block comment at the top of this file), so the layout is
  // picked at runtime: h616_cpu_start_legacy() is the C0_CPUX_CFG sequence of
  // the original die, h616_cpu_start_cpusubsys() the CPU_SUBSYS_CFG sequence
  // of die revision 2.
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
    // Die revision 2 gates the core through the R_CPUCFG power controller,
    // and this function runs on a *different* core than the one it shuts
    // down (the boot core stopping a secondary), so the sequence is the
    // remote power-off of u-boot/trusted-firmware-a
    // plat/allwinner/common/sunxi_cpu_ops.c: sunxi_cpu_off(), non-cluster
    // branch - its comment states the split, "We can't turn ourself off
    // like this, but it works for other cores". It is the exact mirror of
    // h616_cpu_start_cpusubsys(): drop the debug power-up request, clamp
    // the core outputs (never for core 0, guarded the same way in TF-A:
    // clamping the boot core's outputs takes the running cluster down),
    // assert the power-on reset, remove power through the clamp.
    // The CPUIDLE pair (R_CPUCFG +0x100 / +0x104) is NOT the mechanism for
    // this case: sunxi_cpu_power_off_self() in
    // plat/allwinner/sun50i_h616/sunxi_power.c derives the core number
    // from read_mpidr() and powers off the core that WRITES the register.
    C0_CPU_CTRL(cpuid) &= ~BIT(8);     // drop the debug power-up request
    if (cpuid != 0)
      R_CPUCFG_PWR(cpuid) |= BIT(1);   // activate the core output clamps
    R_CPUCFG_PWR(cpuid) &= ~BIT(0);    // assert the power-on reset
    h616_cpu_set_power(cpuid, 0);      // clamp to 0xff: power removed
  } else
  // Die revision 0: the mirror of h616_cpu_start_legacy(), which touches
  // no power register: manual 3.2.2.4 has the cores powered and out of
  // their power-on reset from power-on, and C0_RST_CTRL (manual 3.2.4) is
  // the control the release uses, so asserting the core reset is the
  // complete stop. (TF-A's PSCI path additionally drives the per-cluster
  // pair R_CPUCFG +0x40/+0x44 and the 0xff clamp; this framework never
  // powers the die-0 cores down, so it has nothing to re-assert, and
  // clearing the cluster's power-on reset is exactly what must not happen
  // while core 0 runs.)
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