#include "audio.h"
#include "display.h"
#ifdef AWBM_PLATFORM_h616
#include "ccu.h"
#endif
#include "system.h"
#include <stdio.h>

#ifdef AWBM_PLATFORM_h616

// Set once the HDMI audio stream is up (see audio_hdmi_init() below): the
// sample producer in audio_i2s.c then feeds the audio hub APBIF TX FIFO
// instead of the codec DAC, and the audio hub FIFO empty interrupt (SPI 56)
// is serviced.
int audio_hdmi_enabled;

// Audio hub (AHUB, 0x05097000) bring-up for the HDMI audio stream, following
// manual 8.1.4.1 (PLL_AUDIO), 8.1.4.2 (TXDIF/RXDIF initialization) and
// 8.1.4.3 (I2S initialization) plus 8.1.7.3..8.1.7.9 (APBIF TXn) and
// 8.1.7.18..8.1.7.26 (I2Sn):
//   CPU -> APBIF_TXDIF0 TX FIFO -> I2S1 (RXDIF -> transmitter) -> HDMI_TX
// The "(HDMI)" annotation of bit 26 in I2Sn_RXDIF_CONT ("I2S1_TXDIF(HDMI)")
// identifies I2S1 as the interface that is wired to the HDMI transmitter.
//
// Format: 48 kHz stereo, 16 bit samples in 32 bit slots (the standard I2S
// alignment), so the bit clock is 64 * 48 kHz = 3.072 MHz = PLL_AUDIO/8 -
// which is also what HDMI_AUD_INPUTCLKFS = 64FS expects in the HDMI
// transmitter. The analog codec is not involved (its HUB_EN stays 0).
static void h616_ahub_i2s_init(void)
{
	// (1) PLL_AUDIO (24.576 MHz = 512 * 48 kHz, manual 8.1.4.1).
	audio_pll_init();

	// (2) Module clock and bus reset (manual 3.3.5.98/3.3.5.99): switch
	// everything off and assert the reset first, then let the clock
	// (source 00 = PLL_AUDIO(1X), FACTOR_N = 00 -> /1) and the bus clock
	// through and de-assert the reset.
	AUDIO_HUB_CLK_REG = 0;
	AUDIO_HUB_BGR_REG = 0;
	udelay(10);
	AUDIO_HUB_CLK_REG = BIT(31);		// SCLK_GATING on, PLL_AUDIO(1X)
	AUDIO_HUB_BGR_REG = BIT(16) | BIT(0);	// RST de-asserted, gating on
	udelay(10);

	// Ungate and release the reset of the two clients of this stream
	// (manual 8.1.4.2: "reset and open the gating clock of the TXDIFn by
	// writing 1 to AHUB Reset[31:29] and AHUB Gating[31:29]"; the I2S
	// clients are AHUB_RST/GAT bit 22 for I2S1).
	AHUB_RST |= AHUB_CLIENT_APBIF_TXDIF0 | AHUB_CLIENT_I2S1;
	AHUB_GAT |= AHUB_CLIENT_APBIF_TXDIF0 | AHUB_CLIENT_I2S1;
	udelay(10);

	// (3a) APBIF_TXDIF0: 16 bit samples (WS = 011), two channels
	// (CHAN_NUM = 1). START is set later, in audio_ahub_start().
	// TXFIFO_CTRL: trigger level at the reset value (0x20 words of the
	// 128 word FIFO) and TXnIM = 0, i.e. "valid data at the MSB of the
	// TXFIFO register" -> audio_queue_samples() writes the 16 bit sample
	// into bits 31:16 of the FIFO word.
	AHUB_APBIF_TX_CTRL(0) = AHUB_APBIF_TX_CTRL_WS(3) |
				AHUB_APBIF_TX_CTRL_CHAN(1);
	AHUB_APBIF_TXFIFO_CTRL(0) = AHUB_APBIF_TXFIFO_CTRL_TL(0x20);

	// (3b) I2S1 (manual 8.1.4.3: "Globe and TX/RX Disable" first, then
	// the contact/format setup, then the enables).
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
	// BCLK = PLL_AUDIO/8 = 3.072 MHz = 64 * 48 kHz (BCLKDIV 0101), MCLK =
	// PLL_AUDIO/1 (not routed out, MCLKO_EN stays off: the HDMI sampler
	// derives its audio clock from BCLK/LRCK and the CTS clock).
	AHUB_I2S_CLKD(1) = AHUB_I2S_CLKD_BCLKDIV(5) | AHUB_I2S_CLKD_MCLKDIV(1);
	// SDOUT0: 2 slots (SLOT_NUM = 1 means two), slots 0 and 1 enabled
	// (SLOT_EN defaults to 0, i.e. *no* slot enabled -> no data on the
	// line!), data offset 1 BCLK from LRCK = the I2S standard. The channel
	// mapping registers (SDOUTmCHMAP, reset 0x76543210) already map slot 0
	// -> channel 0 (L) and slot 1 -> channel 1 (R).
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
	// The DesignWare HDMI TX on the H616 is the same IP (the register
	// layout and the vendor sequence above apply unchanged); only the
	// audio *source* differs: on H3 the I2S2 block feeds it, here the
	// audio hub's I2S1 does.
	h616_ahub_i2s_init();

	// Stop the audio clock while the sampler is configured
	// (h616_hdmi_init() enabled all clock domains, so read-modify-write).
	HDMI_MC_CLKDIS |= HDMI_MC_CLKDIS_AUDCLK_DISABLE;

	// Frame composer audio infoframe fields, and the sampler format: I2S
	// mode with 16 bit samples (matching the AHUB setup above), N = 6144
	// for 48 kHz, and the 64FS input clock.
	// CTS: CTS3 = 0 leaves CTS_MANUAL = 0, so the hardware measures the
	// CTS clock (the TMDS character clock, 148.5 MHz here) against the
	// audio clock; with N = 6144 that yields CTS = 148500, the CEA-861
	// value for 48 kHz at 148.5 MHz. Programming it by hand (as the
	// mainline driver does) would need HDMI_AUD_CTS1 = 0x74,
	// HDMI_AUD_CTS2 = 0x44, HDMI_AUD_CTS3 = 0x22 (CTS[19:16] = 2,
	// N_SHIFT = 1 for 64FS) plus CTS_MANUAL (0x10) in CTS3.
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
	HDMI_FC_AUDSCHNLS7 = 0x01;	// yes, twice (vendor driver)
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
	// not documented (the H3 vendor driver enables all of them, together
	// with I2S_SELECT), so do the same here.
	HDMI_AUD_CONF0 = HDMI_AUD_CONF0_I2S_SELECT | HDMI_AUD_CONF0_I2S_EN0 |
			 HDMI_AUD_CONF0_I2S_EN1 | HDMI_AUD_CONF0_I2S_EN2 |
			 HDMI_AUD_CONF0_I2S_EN3 | HDMI_AUD_CONF0_SW_RESET;
	udelay(200);
	HDMI_MC_CLKDIS &= ~HDMI_MC_CLKDIS_AUDCLK_DISABLE;

	audio_hdmi_enabled = 1;
	printf("audio_hdmi: HDMI audio via audio hub I2S1 (48 kHz stereo)\n");
#endif	// AWBM_PLATFORM_h616
}
