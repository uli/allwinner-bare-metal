// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#include "audio.h"

// The flag of audio.h: set once this platform's HDMI audio stream is up.
// audio_hdmi_init() below sets it on the H616; on the H3 the stream comes from
// the I2S2 controller, so this definition is all this file provides there.
int audio_hdmi_enabled;
