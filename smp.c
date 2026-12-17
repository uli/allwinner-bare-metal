// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

//#define SMP_DEBUG

// The SMP parts both platforms share: the secondary task table and the entry
// point a released core reaches. The core release and stop sequences are
// SoC-specific: smp_h3.c / smp_h616.c.

#include <stdint.h>

#include "mmu.h"
#include "smp.h"
#include "uart.h"

volatile secondary_task_t tasks[4] = {};

void init_sp_irq(uint32_t addr);

void _smp_startup_secondary(int cpuid)
{
#ifdef SMP_DEBUG
  register volatile uint32_t sp asm("sp");
#endif
  init_sp_irq(SMP_SECONDARY_SP(cpuid) + 0x400);

  mmu_init();
  uart_print("Secondary boot\r\n");
#ifdef SMP_DEBUG
  uart_print_uint32(sp);
  uart_print_uint32(SMP_SECONDARY_SP(cpuid));
#endif
  while (1) {
    if (tasks[cpuid])
      tasks[cpuid]();
  }
}
