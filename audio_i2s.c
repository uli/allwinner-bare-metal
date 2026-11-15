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

// AUDIO_ANALOG_CODEC, the knob that takes the analog codec out of this file,
// is defined in audio.h from AWBM_BOARD_HAS_ANALOG_CODEC (board.h): a board
// with no codec output wired out (the X96Q) must not touch the codec's
// registers at all, because opening its clock gate is what audio_codec_init()
// below does and a gated Allwinner block can stall the bus.

int sample_count;

void __attribute__((weak)) hook_audio_get_sample(int16_t *l, int16_t *r)
{
	// Create a pilot tone.
	*l = ((sample_count / 50) & 1) * 0x007f;
	*r = ((sample_count / 50) & 1) * 0x007f;
	sample_count++;
}

#ifdef AWBM_PLATFORM_h616
// ROOM in the two TX FIFOs that audio_queue_samples() feeds. Both status
// registers count *free* words, and the sample loop has to stop as soon as
// the fuller of the two has (nearly) no room left, so that neither can be
// overrun (AC_DAC_FIFOS bit 1 TXO_INT, APBIF_TXnIRQ_STS bit 1 OI).
#if AUDIO_ANALOG_CODEC
static int audio_codec_has_room(void)
{
	// AC_DAC_FIFOS[22:8] TXE_CNT, the codec's DAC TX FIFO (manual
	// 8.4.6.3). Only readable once audio_codec_init() has opened the
	// codec's clock gate - see AUDIO_ANALOG_CODEC above.
	return ((AC_DAC_FIFOS >> 8) & 0x7fff) > 2;
}
#endif

static int audio_ahub_has_room(void)
{
	// AHUB_APBIF_TXFIFO_STS(0)[6:0], the audio hub's APBIF_TXDIF0 TX FIFO
	// (manual 8.1.7.7).
	return (AHUB_APBIF_TXFIFO_STS(0) & AHUB_APBIF_TXFIFO_STS_CNT) > 4;
}

static int audio_stream_has_room(void)
{
#if AUDIO_ANALOG_CODEC
	// The analog codec paces the stream; the audio hub joins the
	// condition only while an HDMI stream is up.
	return audio_codec_has_room() &&
	       (!audio_hdmi_enabled || audio_ahub_has_room());
#else
	// BOARD-SPECIFIC (board.h): this board has no analog codec, so the
	// audio hub alone paces the stream - and with no HDMI stream up, the
	// loop consumes no samples at all.
	return audio_hdmi_enabled && audio_ahub_has_room();
#endif
}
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
	// ONE loop feeds the analog codec TX FIFO and the audio hub
	// APBIF_TXDIF0 TX FIFO (I2S1 -> HDMI transmitter) with the *same*
	// sample pair, so the analog and the HDMI output are sample-locked.
	// Two separate loops would consume a different number of samples from
	// hook_audio_get_sample() on every refill and let the two outputs
	// drift apart.
	//
	// Both FIFOs are 128 words deep, and both status registers count
	// *free* words:
	//  - codec: AC_DAC_FIFOS[22:8] TXE_CNT (manual 8.4.6.3);
	//    AC_DAC_FIFOC.FIFO_MODE = 01 takes the 16 bit sample from
	//    AC_DAC_TXDATA[15:0], left channel first, then right
	//    (manual 8.4.6.4 "The left channel sample data is first and then
	//    the right channel sample"),
	//  - audio hub: AHUB_APBIF_TXFIFO_STS(0)[6:0] (manual 8.1.7.7);
	//    AHUB_APBIF_TXFIFO_CTRL.IM = 0 takes the sample from the MSB of
	//    the 32 bit FIFO word, i.e. bits 31:16 (manual 8.1.6,
	//    APBIF_TXDIFn_FIFODATA), again left channel first.
	//
	// audio_stream_has_room() stops the loop as soon as the *fuller* of
	// the two FIFOs has (nearly) no room left, so neither can be overrun
	// (AC_DAC_FIFOS bit 1 TXO_INT, APBIF_TXnIRQ_STS bit 1 OI); on a board
	// without an analog codec it is the audio hub alone (see
	// AUDIO_ANALOG_CODEC above).
	while (audio_stream_has_room()) {
		int16_t l, r;

		hook_audio_get_sample(&l, &r);

		if (AUDIO_ANALOG_CODEC) {
			AC_DAC_TXDATA = (uint32_t)(uint16_t)l;
			AC_DAC_TXDATA = (uint32_t)(uint16_t)r;
		}
		if (audio_hdmi_enabled) {
			AHUB_APBIF_TXFIFO(0) = (uint32_t)(uint16_t)l << 16;
			AHUB_APBIF_TXFIFO(0) = (uint32_t)(uint16_t)r << 16;
		}
	}
	// The interrupt handlers acknowledge their source before calling this
	// function (interrupts.c): AC_DAC_FIFOS bits 3:1 and
	// APBIF_TXnIRQ_STS bits 1:0 are W1C, and both "FIFO empty" flags clear
	// themselves as soon as the FIFO is above its trigger level again, so
	// a refill that lifts the FIFO cannot re-enter the handler
	// immediately.
#else
#warning unimplemented
#endif
}

#ifdef AWBM_PLATFORM_h616

// PLL_AUDIO bring-up (24.576 MHz = 512 * 48 kHz): the digital part of the
// codec is clocked directly by PLL_AUDIO(1X) (manual 8.4.3.2 "The clock of
// digital part is from PLL_AUDIO(1X)"), and the audio hub uses PLL_AUDIO(1X)
// as its clock source (AUDIO_HUB_CLK_REG source 00), so this is shared by
// both audio paths. 24.576 MHz = 512 * 48 kHz is the documented rate for
// 48 kHz. The factor/pattern pair is the recommendation of manual 3.3.5.12
// (N = 16, M0 = 2, M1 = 1, P = 2 -> 24 MHz, and the sigma-delta pattern of
// PLL_AUDIO_PAT0_CTRL_REG dithers it to the fractional 24.576 MHz).
// Programming order per manual 3.3.2: factors, pattern, restart the lock
// detector, wait for LOCK, enable.
void audio_pll_init(void)
{
	PLL_AUDIO_CTRL_REG = 0x08010f01;	// factors + OUT_EN + LOCK_EN, off
	PLL_AUDIO_PAT0_CTRL_REG = 0xe000c49b;	// sigma-delta pattern
	PLL_AUDIO_CTRL_REG &= ~BIT(29);		// LOCK_ENABLE 0 ...
	PLL_AUDIO_CTRL_REG |= BIT(29);		// ... -> 1, restart lock detect
	for (int i = 0; i < 100000 && !(PLL_AUDIO_CTRL_REG & BIT(28)); i++)
		;				// LOCK (bit 28); bounded on
						// purpose - a clock that never
						// locks must not hang the boot
	PLL_AUDIO_CTRL_REG |= BIT(31);		// PLL_ENABLE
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
	// (1) PLL_AUDIO: see audio_pll_init().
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

	// (2) MIX path (manual 8.4.3.4, figure 8-23): left output mixer <-
	// left DAC (MIXER_REG[23:20] bit 21), right output mixer <- right DAC
	// (MIXER_REG[19:16] bit 17), both mixers enabled. Read-modify-write
	// keeps the analog bias currents (reset value 0x133).
	AC_DAC_MIXER_REG |= AC_DAC_LMIXMUTE(2) | AC_DAC_RMIXMUTE(2) |
			   AC_DAC_LMIXEN | AC_DAC_RMIXEN;

	// (3) 48 kHz, 16 bit samples taken from AC_DAC_TXDATA[15:0]
	// (FIFO_MODE = 01), TX FIFO empty trigger level at the reset value
	// (0x40), FIFO-empty IRQ on (SPI 90). Stereo, no DMA request.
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

	// The FIFO prime is *not* done here: audio_start() primes the codec
	// and the audio hub FIFO with the same samples (one
	// audio_queue_samples() call), which starts the analog and the HDMI
	// output in phase. The codec's TXE_INT is set out of reset
	// (AC_DAC_FIFOS resets to "empty"), so the SPI 90 handler refills the
	// FIFO on its own right after irq_enable() above.
}
#endif  // AUDIO_ANALOG_CODEC

// Start the HDMI audio stream: the samples produced by
// hook_audio_get_sample() are written to the audio hub APBIF_TXDIF0 TX FIFO
// (see audio_queue_samples()), from where the I2S1 transmitter sends them to
// the HDMI transmitter (I2Sn_RXDIF_CONT bit 26 names that interface
// "I2S1_TXDIF(HDMI)"). The FIFO trigger level stays at the reset value
// (0x20 words) and IM stays 0 (sample at the MSB of the FIFO word).
static void audio_ahub_start(void)
{
	AHUB_APBIF_TXFIFO_CTRL(0) = AHUB_APBIF_TXFIFO_CTRL_TL(0x20);
	// No FIFO prime here: audio_start() primes the codec and the audio hub
	// FIFO with the same samples. The APBIF_TXn FIFO-empty interrupt is
	// pending out of reset (manual 8.1.7.5: the status resets to "empty"),
	// so the SPI 56 handler fires right after irq_enable() below and
	// refills the FIFO by itself.
	AHUB_APBIF_TXIRQ_CTRL(0) = AHUB_APBIF_TXIRQ_CTRL_EI_EN;
	irq_enable(HDMI_AUDIO_IRQ);
	AHUB_APBIF_TX_CTRL(0) |= AHUB_APBIF_TX_CTRL_START;
}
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
// The H616 has no I2S2 block, so the H3 I2S2 code above is not ported:
//  - audio_i2s2_init()/on()/off() program the H3 I2S2 block through the H3
//    CCU registers (I2S_PCM2_CLK, BUS_CLK_GATING2, BUS_SOFT_RST3) and the H3
//    I2S2 register set; the H616 has no I2S2 at the H3 offsets and its CCU
//    uses the BGR gating scheme,
//  - the H616 HDMI audio stream does not use an I2S controller wired to the
//    HDMI transmitter at all: audio_hdmi.c's h616_ahub_i2s_init() programs
//    the audio hub's I2S1 (APBIF_TXDIF0 -> I2S1 -> HDMI_TX, manual 8.1.4.2,
//    8.1.4.3, 8.1.7.18..26) and audio_start() below starts it through
//    audio_ahub_start(),
//  - I2S *capture* is not implemented for either platform.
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
  // buf_len is the DMA buffer length of the H3 codec path
  // (h3_codec_set_buffer_length()); the H616 codec is fed from its
  // FIFO-empty interrupt, so there is no buffer to configure.
  (void)buf_len;

  // Both outputs: the analog codec is brought up here, and
  // audio_queue_samples() feeds the codec TX FIFO and the audio hub TX FIFO
  // (I2S1 -> HDMI) with the same sample, so a sample is audible on the
  // 3.5 mm jack and on the HDMI stream at the same time.
  //
  // AC_DAC_DPC.HUB_EN stays 0, i.e. the DAC is fed from its own TX FIFO and
  // not from the audio hub - the two paths are independent and share only
  // the sample producer (hook_audio_get_sample()) and PLL_AUDIO.
  //
  // BOARD-SPECIFIC (board.h): AWBM_BOARD_HAS_ANALOG_CODEC = 0 (the X96Q, no
  // &codec node) skips the codec entirely; PLL_AUDIO is then still brought up
  // by audio_hdmi_init() (audio_hdmi.c), which is the only path left.
#if AUDIO_ANALOG_CODEC
  audio_codec_init();
#endif

  if (audio_hdmi_enabled)
    // The audio hub and the HDMI frame composer are already up
    // (audio_hdmi_init() ran during display setup): only start streaming.
    audio_ahub_start();

  // Prime both FIFOs from the same samples so the two outputs start in
  // phase; the loop stops when the *fuller* of the two FIFOs is full.
  audio_queue_samples();
#else
#warning unimplemented
#endif
}
