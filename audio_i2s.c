// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#include "audio.h"
#include <stdio.h>

int sample_count;

void __attribute__((weak)) hook_audio_get_sample(int16_t *l, int16_t *r)
{
	// Create a pilot tone.
	*l = ((sample_count / 50) & 1) * 0x007f;
	*r = ((sample_count / 50) & 1) * 0x007f;
	sample_count++;
}
