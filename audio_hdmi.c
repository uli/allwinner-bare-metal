#include "audio.h"
#include "display.h"
#ifdef AWBM_PLATFORM_h616
#include "ccu.h"
#endif
#include "system.h"
#include <stdio.h>

// The flag of audio.h: set once this platform's HDMI audio stream is up.
// audio_hdmi_init() below sets it on the H616; on the H3 the stream comes from
// the I2S2 controller, so this definition is all this file provides there.
int audio_hdmi_enabled;

#ifdef AWBM_PLATFORM_h616

// Audio hub (AHUB, 0x05097000) bring-up for the HDMI audio stream, following
// the TXDIF/RXDIF and I2S initialization sequences of manual 8.1.4.2 and
// 8.1.4.3:
//   CPU -> APBIF_TXDIF0 TX FIFO -> I2S1 (RXDIF -> transmitter) -> HDMI_TX
// I2S1 is the interface wired to the HDMI transmitter (manual:
// "I2S1_TXDIF(HDMI)" in I2Sn_RXDIF_CONT bit 26).
//
// Format: 48 kHz stereo, 16 bit samples in 32 bit slots, so the bit clock is
// 64 * 48 kHz = 3.072 MHz = PLL_AUDIO/8, which is what the HDMI sampler's
// HDMI_AUD_INPUTCLKFS = 64FS expects. The analog codec is not involved (its
// HUB_EN stays 0).
static void h616_ahub_i2s_init(void)
{
	audio_pll_init();

	// Module clock and bus reset: switch everything off and assert the reset
	// first, then let the clock (PLL_AUDIO(1X) / 1) and the bus clock through
	// and de-assert the reset.
	AUDIO_HUB_CLK_REG = 0;
	AUDIO_HUB_BGR_REG = 0;
	udelay(10);
	AUDIO_HUB_CLK_REG = BIT(31);		// SCLK_GATING on, PLL_AUDIO(1X)
	AUDIO_HUB_BGR_REG = BIT(16) | BIT(0);	// RST de-asserted, gating on
	udelay(10);

	// Ungate and release the reset of the two clients of this stream,
	// APBIF_TXDIF0 and I2S1 (manual 8.1.4.2).
	AHUB_RST |= AHUB_CLIENT_APBIF_TXDIF0 | AHUB_CLIENT_I2S1;
	AHUB_GAT |= AHUB_CLIENT_APBIF_TXDIF0 | AHUB_CLIENT_I2S1;
	udelay(10);

	// APBIF_TXDIF0: 16 bit samples (WS = 011), two channels. START is set
	// later, in audio_ahub_start(). TXFIFO_CTRL: the trigger level stays at
	// its reset value (0x20 of the 128 word FIFO) and TXnIM = 0, so the
	// 16-bit sample goes into bits 31:16 of the FIFO word.
	AHUB_APBIF_TX_CTRL(0) = AHUB_APBIF_TX_CTRL_WS(3) |
				AHUB_APBIF_TX_CTRL_CHAN(1);
	AHUB_APBIF_TXFIFO_CTRL(0) = AHUB_APBIF_TXFIFO_CTRL_TL(0x20);

	// I2S1 (manual 8.1.4.3): disable everything, set up the format, then
	// enable.
	AHUB_I2S_CTRL(1) = 0;
	// Data source of the I2S1 transmit path: APBIF_TXDIF0.
	AHUB_I2S_RXDIF_CONT(1) = AHUB_I2S_RXDIF_TXDIF0;
	// Two channels on the RX and the TX side.
	AHUB_I2S_CHCFG(1) = AHUB_I2S_CHCFG_RX_CHAN(1) |
			    AHUB_I2S_CHCFG_TX_CHAN(1);
	// LRCK_PERIOD = 31 -> 32 BCLKs per channel, i.e. a 64 BCLK frame;
	// sample resolution 16 bit (011) in a 32 bit slot (111).
	AHUB_I2S_FMT0(1) = AHUB_I2S_FMT0_LRCK_PERIOD(31) |
			   AHUB_I2S_FMT0_SR(3) | AHUB_I2S_FMT0_SW(7);
	// Sign-extend the 16 bit sample at the MSB of the 32 bit slot.
	AHUB_I2S_FMT1(1) = AHUB_I2S_FMT1_SEXT(1);
	// BCLK = PLL_AUDIO / 8 = 3.072 MHz = 64 * 48 kHz. MCLK is not routed out:
	// the HDMI sampler derives its audio clock from BCLK/LRCK.
	AHUB_I2S_CLKD(1) = AHUB_I2S_CLKD_BCLKDIV(5) | AHUB_I2S_CLKD_MCLKDIV(1);
	// SDOUT0: two slots (SLOT_NUM = 1 means two), slots 0 and 1 enabled --
	// SLOT_EN resets to *no* slot enabled, i.e. no data on the line. Data
	// offset 1 BCLK from LRCK = the I2S standard. SDOUTmCHMAP (reset
	// 0x76543210) already maps slot 0 -> L and slot 1 -> R.
	AHUB_I2S_SDOUT0_SLOTCTR(1) = AHUB_I2S_SDOUT_OFFSET(1) |
				     AHUB_I2S_SDOUT_SLOT_NUM(1) |
				     AHUB_I2S_SDOUT_SLOT_EN(0x3);
	// Master (BCLK/LRCK are outputs, reset default), I2S mode (offset 1),
	// SDO0 on, transmitter and global enable on.
	AHUB_I2S_CTRL(1) = AHUB_I2S_CTRL_DIR_OUT | AHUB_I2S_CTRL_SDO0_EN |
			   AHUB_I2S_CTRL_MODE(1) | AHUB_I2S_CTRL_TXEN |
			   AHUB_I2S_CTRL_RXEN | AHUB_I2S_CTRL_GEN;
}

#endif	// AWBM_PLATFORM_h616

void audio_hdmi_init(void)
{
#ifdef AWBM_PLATFORM_h3
	// Audio setup borrowed from Allwinner vendor HDMI driver for Linux.

#ifdef AWBM_PLATFORM_h3
	// Register addresses on H3 must be "descrambled" (see
	// https://linux-sunxi.org/DWC_HDMI_Controller for details).
	HDMI_PHY_UNSCRAMBLE = 0x42494E47;
#endif

	HDMI_FC_AUDSCONF = 0xF0;
	HDMI_FC_AUDSV = 0xEE;
	HDMI_FC_AUDSU = 0x00;
	HDMI_FC_AUDSCHNLS0 = 0x30;
	HDMI_FC_AUDSCHNLS1 = 0x00;
	HDMI_FC_AUDSCHNLS2 = 0x01;
	HDMI_FC_AUDSCHNLS3 = 0x42;
	HDMI_FC_AUDSCHNLS4 = 0x86;
	HDMI_FC_AUDSCHNLS5 = 0x31;
	HDMI_FC_AUDSCHNLS6 = 0x75;
	// Sampling frequency (unit?)
	HDMI_FC_AUDSCHNLS7 = 0x01;
	HDMI_FC_AUDSCHNLS7 = 0x02;	// yes, twice
	HDMI_FC_AUDSCHNLS8 = 0x02;

	HDMI_AUD_CONF1 = 0x10;

	/* Table of "n" values for various sample rates:
	   32000,		3072,		4096,
	   44100,		4704,		6272,
	   88200,		4704*2,		6272*2,
	   176400,		4704*4,		6272*4,
	   48000,		5120,		6144,
	   96000,		5120*2,		6144*2,
	   192000,		5120*4,		6144*4,
	 */
	// 48 kHz -> n = 6144
	HDMI_AUD_N1 = 0x00;
	HDMI_AUD_N2 = 0x18;
	HDMI_AUD_N3 = 0x00;
	HDMI_AUD_CTS3 = 0x00;
	HDMI_AUD_INPUTCLKFS = 0x04;

	HDMI_FC_AUDSCONF = 0x00;
	HDMI_FC_AUDICONF0 = 0x20;	// channel count: 2
	HDMI_FC_AUDICONF1 = 0x00;
	HDMI_FC_AUDICONF2 = 0x00;
	HDMI_FC_AUDICONF3 = 0x00;

	HDMI_AUD_CONF2 = 0x00;
	HDMI_AUD_CONF0 = 0x00;

	HDMI_MC_CLKDIS = 0x74 | 0x08;
	HDMI_MC_SWRSTZ = 0xF7;
	udelay(200);
	HDMI_AUD_CONF0 = 0xAF;
	udelay(200);
	HDMI_MC_CLKDIS = 0x74 | 0x00;

#ifdef AWBM_PLATFORM_h3
	HDMI_PHY_UNSCRAMBLE = 0;
#endif
#endif	// AWBM_PLATFORM_h3
#ifdef AWBM_PLATFORM_h616
	// Only the audio *source* differs from the H3 setup: the audio hub's
	// I2S1 feeds the HDMI transmitter, not an I2S2 block.
	h616_ahub_i2s_init();

	// Stop the audio clock while the sampler is configured
	// (h616_hdmi_init() enabled all clock domains, so read-modify-write).
	HDMI_MC_CLKDIS |= HDMI_MC_CLKDIS_AUDCLK_DISABLE;

	// Frame composer audio infoframe fields and the sampler format: I2S mode,
	// 16 bit samples (matching the AHUB setup), N = 6144 for 48 kHz, 64FS
	// input clock.
	// CTS: with CTS_MANUAL = 0 the hardware measures the TMDS character clock
	// (148.5 MHz here) against the audio clock, which with N = 6144 yields
	// CTS = 148500, the CEA-861 value for 48 kHz at 148.5 MHz. Writing it by
	// hand would need CTS1 = 0x74, CTS2 = 0x44, CTS3 = 0x22 (CTS[19:16] = 2)
	// plus CTS_MANUAL (0x10) in CTS3.
	HDMI_FC_AUDSCONF = 0xF0;
	HDMI_FC_AUDSV = 0xEE;
	HDMI_FC_AUDSU = 0x00;
	HDMI_FC_AUDSCHNLS0 = 0x30;
	HDMI_FC_AUDSCHNLS1 = 0x00;
	HDMI_FC_AUDSCHNLS2 = 0x01;
	HDMI_FC_AUDSCHNLS3 = 0x42;
	HDMI_FC_AUDSCHNLS4 = 0x86;
	HDMI_FC_AUDSCHNLS5 = 0x31;
	HDMI_FC_AUDSCHNLS6 = 0x75;
	HDMI_FC_AUDSCHNLS7 = 0x01;	// written twice on purpose
	HDMI_FC_AUDSCHNLS7 = 0x02;
	HDMI_FC_AUDSCHNLS8 = 0x02;

	HDMI_AUD_CONF1 = HDMI_AUD_CONF1_MODE_I2S | HDMI_AUD_CONF1_WIDTH_16;
	HDMI_AUD_N1 = 0x00;
	HDMI_AUD_N2 = 0x18;		// N = 6144 for 48 kHz
	HDMI_AUD_N3 = 0x00;
	HDMI_AUD_CTS3 = HDMI_AUD_CTS3_N_SHIFT_1;	// CTS measured by HW
	HDMI_AUD_INPUTCLKFS = HDMI_AUD_INPUTCLKFS_64FS;

	HDMI_FC_AUDSCONF = 0x00;
	HDMI_FC_AUDICONF0 = HDMI_FC_AUDICONF0_CC_MASK & (2 << HDMI_FC_AUDICONF0_CC_OFFSET);	// 2 channels
	HDMI_FC_AUDICONF1 = 0x00;
	HDMI_FC_AUDICONF2 = 0x00;
	HDMI_FC_AUDICONF3 = 0x00;

	HDMI_AUD_CONF2 = 0x00;		// no high bandwidth audio
	HDMI_AUD_CONF0 = 0x00;		// all I2S inputs off, no reset

	HDMI_MC_SWRSTZ = 0xF7;
	udelay(200);
	// Enable the I2S inputs of the sampler and pulse its self-clearing
	// software reset. Which of the four inputs is fed by the audio hub is
	// not documented, so all four are enabled together with I2S_SELECT.
	HDMI_AUD_CONF0 = HDMI_AUD_CONF0_I2S_SELECT | HDMI_AUD_CONF0_I2S_EN0 |
			 HDMI_AUD_CONF0_I2S_EN1 | HDMI_AUD_CONF0_I2S_EN2 |
			 HDMI_AUD_CONF0_I2S_EN3 | HDMI_AUD_CONF0_SW_RESET;
	udelay(200);
	HDMI_MC_CLKDIS &= ~HDMI_MC_CLKDIS_AUDCLK_DISABLE;

	audio_hdmi_enabled = 1;
	printf("audio_hdmi: HDMI audio via audio hub I2S1 (48 kHz stereo)\n");
#endif	// AWBM_PLATFORM_h616
}
