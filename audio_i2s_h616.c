// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#include "audio.h"
#include "ccu.h"
#include "system.h"
#include "board.h"
#include "interrupts.h"
#include <stdio.h>

// AUDIO_ANALOG_CODEC, defined in audio.h from AWBM_BOARD_HAS_ANALOG_CODEC,
// takes the analog codec out of this file. A board with no codec output wired
// out must not touch the codec registers at all: opening a gated Allwinner
// block's clock gate can stall the bus.

#if AUDIO_ANALOG_CODEC
// Room in the codec DAC TX FIFO that audio_queue_samples() feeds:
// AC_DAC_FIFOS[22:8] TXE_CNT counts *free* words (manual 8.4.6.3). Only
// readable once audio_codec_init() has opened the codec's clock gate - see
// AUDIO_ANALOG_CODEC above. The audio hub is not in this loop: its TX FIFO is
// fed by the DMA controller (audio_hdmi.c).
static int audio_codec_has_room(void)
{
	return ((AC_DAC_FIFOS >> 8) & 0x7fff) > 2;
}
#endif

void audio_queue_samples(void)
{
#if AUDIO_ANALOG_CODEC
	// The analog codec's DAC TX FIFO is fed by the CPU from its FIFO-empty
	// interrupt (SPI 90): left channel sample first, then right, the 16 bit
	// sample in the LSB half of AC_DAC_TXDATA
	// (AC_DAC_FIFOC.FIFO_MODE = 01, manual 8.4.6.4).
	//
	// Sample source: with the HDMI stream up the codec reads the HDMI DMA
	// ring (audio_hdmi_codec_sample()), which the DMA producer fills from
	// hook_audio_get_sample() - one producer, two consumers. Without an HDMI
	// stream the codec pulls hook_audio_get_sample() directly. Calling the
	// hook from both paths at once would advance its single position at the
	// sum of two rates and garble both outputs.
	//
	// The FIFO-empty status bit is acknowledged by the handler before it
	// calls this function (AC_DAC_FIFOS bits 3:1 are W1C); it clears itself
	// once the FIFO is above its trigger level again, so a refill that
	// lifts the FIFO cannot re-enter the handler immediately.
	while (audio_codec_has_room()) {
		int16_t l, r;

		if (audio_hdmi_enabled)
			audio_hdmi_codec_sample(&l, &r);
		else
			hook_audio_get_sample(&l, &r);

		AC_DAC_TXDATA = (uint32_t)(uint16_t)l;
		AC_DAC_TXDATA = (uint32_t)(uint16_t)r;
	}
#else
	// BOARD-SPECIFIC (board.h): this board has no analog codec output, and
	// the audio hub's TX FIFO is fed by the DMA controller, so there is
	// nothing to feed from the CPU.
#endif
}

// PLL_AUDIO bring-up. The codec's digital part and the audio hub are both
// clocked from PLL_AUDIO(1X), so this PLL is shared by the two audio paths.
// The I2S link divides it by 512 (BCLKDIV /8, 64 BCLK per frame), so 48 kHz
// needs 1X = 24.576 MHz. Manual 3.3.5.12: 4X = 24 MHz*N/M0/M1/P, 1X = 4X/4,
// and the datasheet's recipe for that rate is N 16, M0 2, M1 1, P 2 plus the
// sigma-delta pattern 0xe000c49b - the integer factors give 24.000 MHz and
// the pattern adds the 0.384 factor (24.576/24), which no N/M0/M1/P can
// express (48 kHz from 24 MHz needs 128/125, and 125 = 5^3).
// That pattern is not exact: the effective fraction is not WAVE_BOT/2^17, so
// audio_pll_trim_wave_bot() below finds the value that makes the stream run
// at the measured rate.
// Programming order per manual 3.3.2: factors and PLL_SDM_ENABLE with
// PLL_ENABLE = 0, PAT0/PAT1, restart the lock detector, wait for LOCK,
// PLL_ENABLE.
static unsigned pll_audio_wave_bot = 0xc49b;	// the datasheet's 24.576 MHz
						// pattern level

static void audio_pll_write_pat0(void)
{
	// SIG_DELT_PAT_EN, SPR_FREQ_MODE 11 = "Triangular(n bit)", WAVE_BOT;
	// WAVE_STEP 0 and FREQ 0 as in the datasheet's value. PLL_INPUT_DIV_M1
	// is 1 here, for which the manual's note asks for SDM_CLK_SEL = 1
	// (12 MHz), but the datasheet's own 24.576 MHz value leaves it 0.
	PLL_AUDIO_PAT0_CTRL_REG = PLL_AUDIO_PAT0_EN | PLL_AUDIO_PAT0_TRIG_N |
				  PLL_AUDIO_PAT0_BOT(pll_audio_wave_bot);
}

void audio_pll_init(void)
{
	// N 16, M0 2, M1 1, P 2 -> VCO 192 MHz (in [180 MHz, 3 GHz]),
	// 4X 96 MHz, 1X 24 MHz before the fraction; PLL_SDM_ENABLE (24) is
	// what enables the fraction, which the datasheet's 0xa8010f01 leaves
	// disabled; PLL_OUTPUT_ENABLE (27), LOCK_ENABLE (29)
	PLL_AUDIO_CTRL_REG = PLL_AUDIO_LOCK_ENABLE | PLL_AUDIO_OUT_ENABLE |
			     PLL_AUDIO_SDM_ENABLE | PLL_AUDIO_P(2) |
			     PLL_AUDIO_N(16) | PLL_AUDIO_M1(1) |
			     PLL_AUDIO_M0(2);
	PLL_AUDIO_PAT1_CTRL_REG = 0;		// no dither, no FRAC_IN
	audio_pll_write_pat0();
	PLL_AUDIO_CTRL_REG &= ~PLL_AUDIO_LOCK_ENABLE;
	PLL_AUDIO_CTRL_REG |= PLL_AUDIO_LOCK_ENABLE;	// restart lock detect
	for (int i = 0; i < 100000 && !(PLL_AUDIO_CTRL_REG & PLL_AUDIO_LOCK); i++)
		;				// LOCK; bounded on purpose - a
						// clock that never locks must
						// not hang the boot
	PLL_AUDIO_CTRL_REG |= PLL_AUDIO_ENABLE;
}

unsigned audio_pll_wave_bot(void)
{
	return pll_audio_wave_bot;
}

// Nudge the sigma-delta pattern level, i.e. the fractional part of N. Writing
// PAT0 with the PLL running only changes the pattern's average level, which is
// what a spread-spectrum modulator does, so no re-lock is needed.
void audio_pll_trim_wave_bot(int delta)
{
	int v = (int)pll_audio_wave_bot + delta;

	if (v < 1)
		v = 1;
	if (v > (int)PLL_AUDIO_PAT0_BOT_MAX)
		v = (int)PLL_AUDIO_PAT0_BOT_MAX;
	pll_audio_wave_bot = (unsigned)v;
	audio_pll_write_pat0();
}

#if AUDIO_ANALOG_CODEC
// Audio codec (0x05096000) bring-up for bare metal, following the playback
// sequence of the H616 manual 8.4.4.1:
//   (1) bus clock/reset (AUDIO_CODEC_BGR_REG) + PLL_AUDIO (PLL_AUDIO_CTRL_REG)
//   (2) configure the MIX path
//   (3) set the sample rate and the data transfer format, enable the DAC
//   (4)/(5) "DMA configure and DMA request" - deliberately not used here: the
//           TX FIFO is fed by the CPU from the FIFO-empty interrupt
//           (SPI 90 "AudioCodec_DAC"), so no DMA channel is needed and the
//           audio hub stays out of the path (AC_DAC_DPC.HUB_EN = 0).
static void audio_codec_init(void)
{
	// PLL_AUDIO is shared with the HDMI stream. When that is up it already
	// runs (and is rate-calibrated); audio_pll_init() clears PLL_AUDIO_ENABLE
	// while it re-locks, which would glitch both outputs, so skip it.
	if (!audio_hdmi_enabled)
		audio_pll_init();

	// Codec module clock: the DAC divides it by 1024, so 48 kHz needs
	// 49.152 MHz = PLL_AUDIO(2X) (CLK_SRC_SEL 01), M = 1, SCLK_GATING on.
	// PLL_AUDIO(1X) = 24.576 MHz here would run the DAC at 24 kHz.
	AUDIO_CODEC_1X_CLK_REG = BIT(31) | BIT(24);

	// Bus clock and reset: the gate has to be open before the register
	// file is touched (a gated Allwinner block can stall the bus).
	AUDIO_CODEC_BGR_REG |= BIT(0);		// AUDIO_CODEC_GATING: pass
	udelay(10);
	AUDIO_CODEC_BGR_REG |= BIT(16);		// AUDIO_CODEC_RST: de-assert
	udelay(10);

	// MIX path (manual 8.4.3.4): the left / right output mixers take the
	// left / right DAC, both enabled. Read-modify-write keeps the analog
	// bias currents (reset value 0x133).
	AC_DAC_MIXER_REG |= AC_DAC_LMIXMUTE(2) | AC_DAC_RMIXMUTE(2) |
			   AC_DAC_LMIXEN | AC_DAC_RMIXEN;

	// 48 kHz, 16-bit samples taken from AC_DAC_TXDATA[15:0] (FIFO_MODE =
	// 01), the TX FIFO empty trigger level at its reset value (0x40), the
	// FIFO-empty IRQ on (SPI 90). Stereo, no DMA request.
	AC_DAC_FIFOC = AC_DAC_FIFOC_DAC_FS(0) |
		       AC_DAC_FIFOC_FIFO_MODE(1) |
		       AC_DAC_FIFOC_TXTL(0x40) |
		       AC_DAC_FIFOC_DAC_IRQ_EN;

	// Digital part on, DC blocking high-pass filter on, digital volume at
	// 0 dB (DVOL is an attenuation: ATT = DVOL * -1.16 dB) and HUB_EN = 0,
	// i.e. the DAC is fed from its own TX FIFO, not from the audio hub.
	AC_DAC_DPC = AC_DAC_DPC_EN_DA | AC_DAC_DPC_HPF_EN | AC_DAC_DPC_DVOL(0);

	// Analog part: both DACs and both LINEOUT buffers enabled, unmuted,
	// 0 dB (the field runs from 0x1f = 0 dB down to 0x02 = -43.5 dB,
	// 0 and 1 are mute). Read-modify-write keeps the bias currents
	// (reset value 0x150000).
	AC_DAC_DAC_REG |= AC_DAC_DACLEN | AC_DAC_DACREN |
			  AC_DAC_LINEOUTLEN | AC_DAC_LINEOUTREN |
			  AC_DAC_LMUTE | AC_DAC_RMUTE |
			  AC_DAC_LINEOUT_VOL(0x1f);

	irq_enable(AUDIO_CODEC_DAC_IRQ);

	// No FIFO prime here: the codec's TXE_INT is set out of reset (AC_DAC_FIFOS
	// resets to "empty"), so the SPI 90 handler refills the FIFO right after
	// irq_enable(). audio_start() points the codec's read position at the DMA
	// controller's current period first (audio_hdmi_sync_codec_pos()), so the
	// codec and the HDMI stream start in phase off the same ring.
}
#endif  // AUDIO_ANALOG_CODEC

void audio_start(int buf_len)
{
	// buf_len is the DMA buffer length of the H3 codec path; the H616 codec is
	// fed from its FIFO-empty interrupt, so there is no buffer to configure.
	(void)buf_len;

	// The analog codec (CPU-fed, SPI 90) and the HDMI stream (DMA-fed, SPI 74)
	// share the single sample producer hook_audio_get_sample(). With both
	// outputs up the codec becomes a second consumer of the HDMI DMA ring
	// (audio_hdmi_codec_sample()), so the ring's producer stays the only caller
	// of the hook. BOARD-SPECIFIC (board.h): AWBM_BOARD_HAS_ANALOG_CODEC = 0
	// skips the codec; audio_hdmi_init() brought up PLL_AUDIO for the HDMI path.
	if (audio_hdmi_enabled) {
		// The audio hub and the HDMI frame composer are already up
		// (audio_hdmi_init() ran during display setup): start streaming,
		// which primes the DMA ring, then bring the codec up reading it.
		audio_hdmi_start();
#if AUDIO_ANALOG_CODEC
		audio_hdmi_sync_codec_pos();
		audio_codec_init();
#endif
	}
#if AUDIO_ANALOG_CODEC
	else
		// No HDMI stream: the codec is the only output and pulls the hook.
		audio_codec_init();
#endif
}
