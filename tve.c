// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

// TVE (analog TV out) shared parts: the PAL flag both backends use. The
// SoC-specific code is in tve_h3.c / tve_h616.c.

#include <stdint.h>

int display_is_pal;

// other platforms
#if !defined(AWBM_PLATFORM_h3) && !defined(AWBM_PLATFORM_h616)

void tve_init(int pal)
{
  display_is_pal = pal;
}

void tve_de2_init(void)
{
}

void tve_update_buffer(void)
{
}

void tve_set_visible_buffer(volatile uint32_t *buf)
{
  (void)buf;
}

#endif
