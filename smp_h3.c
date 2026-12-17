// H3 (sun8i, Cortex-A7) secondary-core support: the CPUCFG block releases
// and stops the secondary cores. Compiled for the H3 only; the shared task
// table and the secondary entry point are in smp.c.

#include <stdint.h>

#include "smp.h"

// CPUCFG (H3 datasheet 4.4): per-core reset, control and status registers
// in 0x40-byte banks.
#define CPU_REG(n) (*(volatile uint32_t *)(0x01f01c00 + (n)))

#define CPU_RST_CTRL_REG(n) CPU_REG(0x40 + (n)*0x40)
#define CPU_CTRL_REG(n)     CPU_REG(0x44 + (n)*0x40)
#define CPU_STATUS_REG(n)   CPU_REG(0x48 + (n)*0x40)

void smp_start_secondary_core(int cpuid, secondary_task_t task, void *stack, uint32_t stack_size)
{
  tasks[cpuid] = task;
  _smp_secondary_sp = (uint32_t)stack + stack_size - 0x400;
  // Datasheet 4.4.3.2: bit 0 power-on reset, bit 1 core reset, 1 = de-assert.
  CPU_RST_CTRL_REG(cpuid) = 0x3;
}

void smp_stop_secondary_core(int cpuid)
{
  CPU_RST_CTRL_REG(cpuid) = 0;  // assert both resets: the core is held in reset
}
