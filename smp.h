// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

typedef void (*secondary_task_t)(void);

void smp_start_secondary_core(int cpuid, secondary_task_t task, void *stack,
                              uint32_t stack_size);
void smp_stop_secondary_core(int cpuid);

#ifdef AWBM_PLATFORM_h616
// H616 only: SYS_CFG VER_REG (0x03000024) bits[7:0] = die revision, which
// selects the block holding the secondary-core release registers:
// C0_CPUX_CFG 0x09010000 (manual 3.2.4) on die 0x00, CPU_SUBSYS_CFG
// 0x08100000 on die 0x02.
uint32_t h616_die_revision(void);
#endif

void smp_startup_secondary(int cpuid);

int smp_get_core_id(void);

#define smp_send_event() do { asm volatile("sev"); } while (0)
#define smp_wait_for_event() do { asm volatile("wfe"); } while (0)

#ifdef __cplusplus
}
#endif
