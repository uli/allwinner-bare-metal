#include "audio.h"
#include "ccu.h"
#include "system.h"
#include "board.h"  // BOARD-SPECIFIC: AWBM_BOARD_HAS_ANALOG_CODEC
#include "interrupts.h"
#include <stdio.h>
#ifdef AWBM_PLATFORM_h3
// The H3 codec (and its DMA-fed driver) lives in lib-h3, which is not part
// of the H616 build; the H616 codec is driven by the register definitions in
// audio.h.
#include <h3_codec.h>
#endif

// AUDIO_ANALOG_CODEC, defined in audio.h from AWBM_BOARD_HAS_ANALOG_CODEC,
// takes the analog codec out of this file. A board with no codec output wired
// out must not touch the codec registers at all: opening a gated Allwinner
// block's clock gate can stall the bus.

int sample_count;

void __attribute__((weak)) hook_audio_get_sample(int16_t *l, int16_t *r)
{
	// Create a pilot tone.
	*l = ((sample_count / 50) & 1) * 0x007f;
	*r = ((sample_count / 50) & 1) * 0x007f;
	sample_count++;
}

#ifdef AWBM_PLATFORM_h616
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
#endif  // AWBM_PLATFORM_h616

void audio_queue_samples(void)
{
#ifdef AWBM_PLATFORM_h3
	while (((I2S_FSTA(2) >> 16) & 0xff) > 2) {
		int16_t l, r;
		hook_audio_get_sample(&l, &r);
		I2S_TXFIFO(2) = l;
		I2S_TXFIFO(2) = r;
	}
	// TXEI clears itself when the FIFO is full again
#elif defined(AWBM_PLATFORM_h616)
#if AUDIO_ANALOG_CODEC
	// The analog codec's DAC TX FIFO is fed by the CPU from its FIFO-empty
	// interrupt (SPI 90): left channel sample first, then right, the 16 bit
	// sample in the LSB half of AC_DAC_TXDATA
	// (AC_DAC_FIFOC.FIFO_MODE = 01, manual 8.4.6.4). The HDMI stream is
	// fed by the DMA controller (audio_hdmi.c), so it consumes samples
	// independently of this loop.
	//
	// The FIFO-empty status bit is acknowledged by the handler before it
	// calls this function (AC_DAC_FIFOS bits 3:1 are W1C); it clears itself
	// once the FIFO is above its trigger level again, so a refill that
	// lifts the FIFO cannot re-enter the handler immediately.
	while (audio_codec_has_room()) {
		int16_t l, r;

		hook_audio_get_sample(&l, &r);

		AC_DAC_TXDATA = (uint32_t)(uint16_t)l;
		AC_DAC_TXDATA = (uint32_t)(uint16_t)r;
	}
#else
	// BOARD-SPECIFIC (board.h): this board has no analog codec output, and
	// the audio hub's TX FIFO is fed by the DMA controller, so there is
	// nothing to feed from the CPU.
#endif
#else
#warning unimplemented
#endif
}

#ifdef AWBM_PLATFORM_h616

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
	audio_pll_init();

	// Codec module clock: source PLL_AUDIO(1X), FACTOR_M = 0 -> M = 1, so
	// 24.576 MHz; SCLK_GATING = 1 lets it through.
	AUDIO_CODEC_1X_CLK_REG = 0x80000000;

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

	// No FIFO prime here: audio_start() primes the codec and the audio hub
	// FIFO with the same samples, which starts both outputs in phase. The
	// codec's TXE_INT is set out of reset (AC_DAC_FIFOS resets to "empty"),
	// so the SPI 90 handler refills the FIFO right after irq_enable().
}
#endif  // AUDIO_ANALOG_CODEC

#endif

#ifdef AWBM_PLATFORM_h3

void audio_i2s2_init(void)
{
	// enable audio PLL, default value (24.571 MHz)
	// XXX: should be 24.576 MHz for 48 kHz
	PLL_AUDIO_CTRL = 0x80035514;
	while (!(PLL_AUDIO_CTRL & (1 << 28))) {
		// wait
	}

	// enable clock, source PLL_AUDIO (no multiplier)
	// XXX: correct?
	I2S_PCM2_CLK = 0x80030000;
	BUS_SOFT_RST3 &= ~(1 << 14);	// assert reset
	udelay(100);
	BUS_SOFT_RST3 |= 1 << 14;	// deassert reset
	udelay(100);
	BUS_CLK_GATING2 |= (1 << 14);	// pass clock
	udelay(100);
}

void audio_i2s2_on(void)
{
	I2S_TX0CHSEL_H3(2) = I2S_TXnCHSEL_OFFSET_1 | I2S_TXnCHSEL_CHSEL_2 |
			     I2S_TXnCHSEL_CHEN_0 | I2S_TXnCHSEL_CHEN_1; // 0x00001031

	I2S_TX0CHMAP_H3(2) = I2S_TXnCHMAP_CH0_SAMPLE(0) | I2S_TXnCHMAP_CH1_SAMPLE(1);

	// Set clock dividers.
	// BCLK/8 is good for both 44.1 and 48 kHz, must set input
	// clock accordingly (22.5792 or 24.576 MHz).
	I2S_CLKD(2) = I2S_CLKD_MCLKDIV(1) | I2S_CLKD_BCLKDIV(5) | I2S_CLKD_MCLKO_EN; // 0x00000151

	// TX/RX mode PCM, no sign extension
	I2S_FAT1(2) = 0;	// 0x00000000

	/* "normal bit clock + frame" (BCLK, LRCK polarity 0) */
	// LRCK period 32 BCLKs, LRCKR period 1 BCLK
	// slot width and sample resolution 16 bits
	I2S_FAT0(2) = I2S_FAT0_SW(3) | I2S_FAT0_SR(3) |
		      I2S_FAT0_LRCK_PERIOD(31) | I2S_FAT0_LRCKR_PERIOD(0);	// 0x00001F33

	I2S_TXCHCFG_H3(2) = I2S_CHCFG_RX_SLOT_NUM(1) | I2S_CHCFG_TX_SLOT_NUM(1);

	I2S_RXCHSEL(2) = I2S_RXCHSEL_OFFSET(1) | I2S_RXCHSEL_CHSEL(1);	// 0x00001001
	I2S_RXCHMAP(2) = I2S_RXCHMAP_CH_SAMPLE(0, 0) | I2S_RXCHMAP_CH_SAMPLE(1, 1); // 0x00000010

	// TX trigger level 0x40
	// RX trigger level 0x0f
	// TX FIFO input mode 1 (valid data aligned with LSB of sample)
	// RX FIFO output mode 1
	// ("Expanding received sample sign bit at MSB of OWA_RXFIFO register")
	I2S_FCTL(2) = I2S_FCTL_TXTL(0x40) | I2S_FCTL_RXTL(0x0f) |
		      I2S_FCTL_TXIM(1) | I2S_FCTL_RXOM(1) |
		      I2S_FCTL_FRX;	// 0x010400F5

	I2S_RXCNT(2) = 0;	// clear RX counter
	I2S_TXCNT(2) = 0;	// clear TX counter
	I2S_INT(2) = I2S_INT_TXEI_EN;		// enable TX FIFO empty IRQ
	irq_enable(HDMI_AUDIO_IRQ);

	// BCLK_OUT | LRCK_OUT: "codec clk & frm slave,ap is master"
	// MODE_SEL(1): "Left mode (offset 0: LJ mode; offset 1: I2S mode"
	I2S_CTL(2) = I2S_CTL_BCLK_OUT | I2S_CTL_LRCK_OUT | I2S_CTL_MODE_SEL(1) |
		     I2S_CTL_RXEN | I2S_CTL_TXEN | I2S_CTL_GEN | I2S_CTL_SDO0_EN;	// 0x00060117
}

void audio_i2s2_off(void)
{
	irq_disable(HDMI_AUDIO_IRQ);

	// disable RX
	I2S_FCTL(2) |= I2S_FCTL_FRX;	// flush RX FIFO
	I2S_RXCNT(2) = 0;		// clear RX count
	// don't have to disable DRQ, we don't enable it
	I2S_INT(2) = 0;

	// XXX: should we do a flush?
	// XXX: hub enable/disable? Not enabled in register trace.
}

#else	// AWBM_PLATFORM_h3
// The H616 has no I2S2 block, so the H3 I2S2 code above is not ported: it
// programs H3-specific CCU registers and the H3 I2S2 register set. The H616
// HDMI audio stream does not use an I2S controller at all; audio_hdmi.c's
// h616_ahub_i2s_init() programs the audio hub's I2S1 (APBIF_TXDIF1 -> I2S1 ->
// HDMI_TX). I2S capture is not implemented for either platform.
#endif	// AWBM_PLATFORM_h3

void audio_start(int buf_len)
{
#ifdef AWBM_PLATFORM_h3
  h3_codec_begin();
  h3_codec_set_buffer_length(buf_len);

  audio_i2s2_init();

  audio_i2s2_on();
  h3_codec_start();
#elif defined(AWBM_PLATFORM_h616)
  // buf_len is the DMA buffer length of the H3 codec path; the H616 codec is
  // fed from its FIFO-empty interrupt, so there is no buffer to configure.
  (void)buf_len;

  // The analog codec path (CPU-fed, SPI 90) and the HDMI path (DMA-fed,
  // SPI 74) share the sample producer hook_audio_get_sample(), which has one
  // position. Running both consumers advances that position at the sum of two
  // unrelated rates, so each output gets a garbled stream - only one of them
  // can run. BOARD-SPECIFIC (board.h): AWBM_BOARD_HAS_ANALOG_CODEC = 0 skips
  // the codec; audio_hdmi_init() brings up PLL_AUDIO for the HDMI path.
#if AUDIO_ANALOG_CODEC
  if (!audio_hdmi_enabled)
    audio_codec_init();
#endif

  if (audio_hdmi_enabled)
    // The audio hub and the HDMI frame composer are already up
    // (audio_hdmi_init() ran during display setup): only start streaming,
    // which also primes the DMA ring with the first samples.
    audio_hdmi_start();
#else
#warning unimplemented
#endif
}
