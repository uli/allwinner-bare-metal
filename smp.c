// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

//#define SMP_DEBUG

#include <stdint.h>

#include "mmu.h"
#include "smp.h"
#include "util.h"
#include "system.h"            // udelay() - needed for the H616 reset sequence

#ifdef AWBM_PLATFORM_h616

// H616: cluster 0 configuration module (C0_CPUX_CFG, 0x09010000).
// Cores are started by setting their reset vector base address (RVBAR) and
// de-asserting the per-core reset bit in C0_RST_CTRL. Since the H616 boots
// in AArch64 (u-boot is 64-bit), a released core comes out of reset in
// AArch64 EL3, so RVBAR points to a tiny AArch64 trampoline that switches
// the core to AArch32 SVC mode and jumps to the AArch32 secondary entry.

#define C0_CPUX_BASE     0x09010000
#define C0_RST_CTRL      MEM(C0_CPUX_BASE + 0x00)  // bits 3:0 = core reset (1 = de-assert)
#define C0_CTRL_REG0     MEM(C0_CPUX_BASE + 0x10)  // bits 27:24 = AA64NAA32 per core
#define RVBARADDR_L(n)   MEM(C0_CPUX_BASE + 0x40 + (n) * 8)
#define RVBARADDR_H(n)   MEM(C0_CPUX_BASE + 0x44 + (n) * 8)

extern uint32_t _smp_trampoline_a64; // boot.S, AArch64 code
extern void start_secondary(void);   // boot.S, AArch32 secondary entry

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
#else
  _smp_secondary_sp        = (uint32_t)stack + stack_size - 0x400;
#endif

#ifdef JAILHOUSE
  // Use PSCI to bring up the core
  // We use the "unused" vector in the loader program as entry point.
#ifdef SMP_DEBUG
  printf("%s starting core %d stack %p size %d (0x%x)\n", __FUNCTION__, cpuid, stack, stack_size, _smp_secondary_sp);
#endif
  asm("movw r0, #0xba60\n"
      "movt r0, #0x95c1\n"	// PSCI_CPU_ON_V0_1_UBOOT
      "mov r1, %0\n"		// cpuid
      "mov r2, %1\n"		// start address
      "mov r3, #0\n"		// "context", but that context doesn't
                                // include the SP for some reason, so it's pretty useless
      "smc #0\n" : : "r"(cpuid), "r"(0x00000014) : "r0", "r1", "r2", "r3");
#elif defined(AWBM_PLATFORM_h616)
  // Reset vector and AA64NAA32 are sampled *while the core is in reset*, so
  // the core is put in reset first, the registers are programmed, and the
  // reset is released afterwards. (H616 manual 3.2.5.1 / 3.2.5.2, the
  // C0_CPUX_CFG module at 0x09010000: C0_RST_CTRL bits[3:0] CORE_RESET,
  // 0 = assert, 1 = de-assert; C0_CTRL_REG0 bits[27:24] AA64NAA32
  // "sampled only during reset of the processor", 0 = AArch32,
  // 1 = AArch64.)
  //
  // AA64NAA32 = 1 is what the framework needs: the H616 runs a 64-bit
  // U-Boot, the core then comes out of reset in AArch64 EL3 at RVBARADDRn,
  // and _smp_trampoline_a64 (boot.S) switches it to AArch32 SVC mode (EL1),
  // enables ICC_SRE_EL3 (the GICv2 CP15 CPU interface of the lower ELs) and
  // jumps to start_secondary. With AA64NAA32 = 0 the core would come out in
  // AArch32 Monitor mode (EL3) at the AArch32 reset vector and the
  // AArch32/EL1 assumptions of start_secondary() (SVC mode, EL1 view of the
  // GIC system registers) would not hold.
  C0_RST_CTRL &= ~BIT(cpuid);   // assert core reset
  udelay(10);
  C0_CTRL_REG0 |= BIT(24 + cpuid);
  RVBARADDR_H(cpuid) = 0;       // app runs at 0x49000000, bits [39:32] = 0
  RVBARADDR_L(cpuid) = (uint32_t)&_smp_trampoline_a64;
  asm volatile("dsb");
  udelay(10);
  C0_RST_CTRL |= BIT(cpuid);    // de-assert core reset
  asm volatile("dsb");
#else
  CPU_RST_CTRL_REG(cpuid) = 0x3;
#endif
}

void smp_stop_secondary_core(int cpuid)
{
#ifdef AWBM_PLATFORM_h616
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

#ifndef JAILHOUSE
  mmu_init();
#endif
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