// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

typedef void (*secondary_task_t)(void);

// Secondary task table, indexed by core ID: written by
// smp_start_secondary_core() (smp_h3.c / smp_h616.c), run by
// _smp_startup_secondary() (smp.c).
extern volatile secondary_task_t tasks[4];

void smp_start_secondary_core(int cpuid, secondary_task_t task, void *stack,
                              uint32_t stack_size);
void smp_stop_secondary_core(int cpuid);

void smp_startup_secondary(int cpuid);

int smp_get_core_id(void);

#define smp_send_event() do { asm volatile("sev"); } while (0)
#define smp_wait_for_event() do { asm volatile("wfe"); } while (0)

// SoC-specific secondary-core support: the _smp_secondary_sp layout and the
// H616 die-revision query, see smp_h3.h / smp_h616.h.
#ifdef AWBM_PLATFORM_h3
  #include "smp_h3.h"
#elif defined(AWBM_PLATFORM_h616)
  #include "smp_h616.h"
#endif

#ifdef __cplusplus
}
#endif
