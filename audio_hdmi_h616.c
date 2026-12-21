// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#include "audio.h"
#include "display.h"
#include "ccu.h"
#include "dma.h"
#include "interrupts.h"
#include "system.h"
#include <stdio.h>

// Audio hub (AHUB, 0x05097000) bring-up for the HDMI audio stream, mirroring
// the vendor driver snd_sunxi_ahub.c of the 6.1.55 tree: the H616 dts card
// "HDMI" (sun50i-h616.dtsi: ahub1_plat) is apb_num = 1, tdm_num = 1, i.e.
//   CPU/DMA -> APBIF_TXDIF1 TX FIFO -> I2S1 -> HDMI_TX
//
// Format, same as that card: i2s, 2 slots x 32 bit, 16 bit samples, CPU is the
// BCLK/LRCK master, MCLK off (mclk-fs = 0), 48 kHz. BCLK = 64 * 48 kHz =
// 3.072 MHz = PLL_AUDIO(1X, 24.576 MHz) / 8, which is what the HDMI sampler's
// HDMI_AUD_INPUTCLKFS = 64FS expects.
static void h616_ahub_i2s_init(void)
{
	const int apb = AHUB_HDMI_APBIF;	// APBIF_TXDIF1
	const int i2s = AHUB_HDMI_I2S;		// I2S1, the HDMI interface

	audio_pll_init();

	// Module clock and bus reset (manual 8.1.4.1): clear both registers
	// first, then let PLL_AUDIO(1X) through and de-assert the bus reset.
	AUDIO_HUB_CLK_REG = 0;
	AUDIO_HUB_BGR_REG = 0;
	udelay(10);
	AUDIO_HUB_CLK_REG = BIT(31);		// SCLK_GATING on, PLL_AUDIO(1X)
	AUDIO_HUB_BGR_REG = BIT(16) | BIT(0);	// RST de-asserted, gating on
	udelay(10);

	// Ungate and release the reset of the two clients of this stream
	// (manual 8.1.4.2 / 8.1.4.3, vendor startup()).
	AHUB_RST |= AHUB_CLIENT_APBIF_TXDIF1 | AHUB_CLIENT_I2S1;
	AHUB_GAT |= AHUB_CLIENT_APBIF_TXDIF1 | AHUB_CLIENT_I2S1;
	udelay(10);

	// GEN first; GEN=0 overrides every other enable (manual 8.1.7.18).
	AHUB_I2S_CTRL(i2s) = AHUB_I2S_CTRL_GEN;

	// SDOUT0 slot -> sample mapping: slot 0 = L, slot 1 = R.
	AHUB_I2S_SDOUT_CHMAP0(i2s, 0) = 0x76543210;
	AHUB_I2S_SDOUT_CHMAP1(i2s, 0) = 0xfedcba98;
	// MSB first, SEXT = 11 "transfer 0 after each sample in each slot"
	// (fills the 32 bit slot behind a 16 bit sample), linear PCM - the
	// vendor probe() writes the reset value 0x30 explicitly.
	AHUB_I2S_FMT1(i2s) = 0x30;
	// The I2S1 transmit path takes its data from APBIF_TXDIF1.
	AHUB_I2S_RXDIF_CONT(i2s) = AHUB_I2S_RXDIF_TXDIF1;
	// Two channels between the AHUB and the I2S1 block.
	AHUB_I2S_CHCFG(i2s) = AHUB_I2S_CHCFG_RX_CHAN(1) |
			      AHUB_I2S_CHCFG_TX_CHAN(1);
	// 16 bit samples (SR = 011) in 32 bit slots (SW = 111), 32 BCLK per
	// channel = a 64 BCLK frame; LRCK/BCLK polarity normal (left channel
	// while LRCK low, drive on the falling edge).
	AHUB_I2S_FMT0(i2s) = AHUB_I2S_FMT0_LRCK_PERIOD(31) |
			     AHUB_I2S_FMT0_SR(3) | AHUB_I2S_FMT0_SW(7);
	// BCLK = PLL_AUDIO(1X) / 8 = 3.072 MHz. MCLKO stays disabled.
	AHUB_I2S_CLKD(i2s) = AHUB_I2S_CLKD_BCLKDIV(5);
	// Two slots on SDOUT0, both enabled (SLOT_EN resets to no slot), data
	// offset 1 BCLK after LRCK = the I2S standard.
	AHUB_I2S_SDOUT0_SLOTCTR(i2s) = AHUB_I2S_SDOUT_OFFSET(1) |
				       AHUB_I2S_SDOUT_SLOT_NUM(1) |
				       AHUB_I2S_SDOUT_SLOT_EN(0x3);

	// APBIF_TXDIF1: 16 bit samples, two channels (vendor hw_params).
	AHUB_APBIF_TX_CTRL(apb) = AHUB_APBIF_TX_CTRL_WS(3) |
				  AHUB_APBIF_TX_CTRL_CHAN(1);
	// Trigger level 0x20 words, TXIM = 1: the 16 bit sample is taken from
	// the LSB of the FIFO word (manual 8.1.7.6, vendor hw_params for
	// S16_LE). START is set in audio_ahub_start().
	AHUB_APBIF_TXFIFO_CTRL(apb) = AHUB_APBIF_TXFIFO_CTRL_TL(0x20) |
				      AHUB_APBIF_TXFIFO_CTRL_IM;

	// Clock master: CLK_OUT = 1 makes BCLK/LRCK outputs, which the HDMI
	// sampler needs as its 64FS input clock. I2S mode = MODE 01 plus the
	// slot offset of 1 set above. SDOUT0/TXEN come at start, as the
	// vendor's trigger() does.
	AHUB_I2S_CTRL(i2s) = AHUB_I2S_CTRL_GEN | AHUB_I2S_CTRL_MODE(1) |
			     AHUB_I2S_CTRL_CLK_OUT;
}

// dw_hdmi.c hdmi_set_clk_regenerator() + hdmi_set_cts_n().
//
// This controller has no AHB-audio/GPA interface (HDMI_CONFIG3_ID reads 0),
// which is exactly the case in which mainline writes CTS = 0 and lets the IP's
// Cycle time counter derive the CTS from the measured input clock. That is the
// vendor way, and the only one that keeps the ACR packets consistent with the
// clock the AHUB actually supplies: a hand written CTS declares a nominal
// 48 kHz, and a sink mutes when the stream it measures deviates from that
// declaration by more than its tolerance.
static uint32_t hdmi_audio_cts, hdmi_audio_n;

static unsigned int hdmi_compute_n(unsigned int fs, unsigned long tmds_hz)
{
	unsigned int n = (128 * fs) / 1000;	// 48 kHz -> 6144

	if (fs == 48000)
		switch (tmds_hz) {
		case 25175000:  n = 6864; break;
		case 74176000:  n = 11648; break;
		case 148352000: n = 5824; break;
		case 297000000: n = 5120; break;
		}
	return n;
}

static void hdmi_set_cts_n(uint32_t cts, uint32_t n)
{
	// hdmi_set_cts_n(): CTS_manual and n_shift must be cleared first. With
	// cts = 0 the Cycle time counter owns aud_cts1..3, so their contents
	// read back as the measured values, not as the zeros written here.
	HDMI_AUD_CTS3 &= ~(HDMI_AUD_CTS3_CTS_MANUAL |
			   HDMI_AUD_CTS3_N_SHIFT_MASK);
	HDMI_AUD_CTS3 = cts ? (((cts >> 16) & HDMI_AUD_CTS3_AUDCTS19_16_MASK) |
			       HDMI_AUD_CTS3_CTS_MANUAL) : 0;
	HDMI_AUD_CTS2 = (cts >> 8) & 0xff;
	HDMI_AUD_CTS1 = cts & 0xff;

	HDMI_AUD_N3 = (n >> 16) & HDMI_AUD_N3_AUDN19_16_MASK;
	HDMI_AUD_N2 = (n >> 8) & 0xff;
	HDMI_AUD_N1 = n & 0xff;
}

static void hdmi_set_clk_regenerator(unsigned long tmds_hz, unsigned int fs)
{
	const unsigned int n = hdmi_compute_n(fs, tmds_hz);
	const uint8_t config3 = HDMI_CONFIG3_ID;
	uint32_t cts = 0;

	if (config3 & (HDMI_CONFIG3_AHBAUDDMA | HDMI_CONFIG3_GPAUD))
		cts = (uint32_t)((unsigned long long)tmds_hz * n /
				 (128ULL * fs));

	hdmi_audio_n = n;
	hdmi_audio_cts = cts;
	hdmi_set_cts_n(cts, n);
}

// One period of the DMA ring: stereo 16 bit samples from the app's producer.
#define HDMI_AUDIO_PERIODS		8
#define HDMI_AUDIO_PERIOD_FRAMES	256	// 5.33 ms at 48 kHz
#define HDMI_AUDIO_PERIOD_BYTES		(HDMI_AUDIO_PERIOD_FRAMES * 4)

// Both the ring and its descriptors are in "UNCACHED" = Normal Non-cacheable
// (0x41000000), the region the DMA controller can read without any cache
// maintenance.
static int16_t hdma_ring[HDMI_AUDIO_PERIODS][HDMI_AUDIO_PERIOD_FRAMES][2]
	__attribute__((section("UNCACHED")));
static volatile struct dma_desc hdma_desc[HDMI_AUDIO_PERIODS]
	__attribute__((section("UNCACHED")));
static int hdma_fill_next;
// The analog codec's read position into this same ring, as a frame index.
// With the HDMI stream up the codec is the ring's second consumer, and
// hdma_fill_period() below stays the only caller of hook_audio_get_sample().
static unsigned hdma_read_frame;
// Frames the analog codec has pulled from the ring; printed by
// audio_dump_status() to show the codec path is running alongside the HDMI.
static unsigned hdma_codec_frames;
// Stream progress, printed by audio_dump_status()
static unsigned hdma_service_calls, hdma_periods_filled;

static void hdma_fill_period(int idx)
{
	for (int i = 0; i < HDMI_AUDIO_PERIOD_FRAMES; ++i) {
		int16_t l, r;

		hook_audio_get_sample(&l, &r);
		hdma_ring[idx][i][0] = l;
		hdma_ring[idx][i][1] = r;
	}
	hdma_periods_filled++;
}

// Refill the periods the DMA controller is not using. Called from the DMA
// "package" interrupt (one descriptor transferred) and from the display
// vblank, so a lost interrupt costs at most a frame. Idempotent: it writes
// each period exactly once per ring lap.
void audio_hdmi_dma_service(void)
{
	hdma_service_calls++;
	const int pos = dma_cyclic_pos(AHUB_HDMI_DMA_CHANNEL, hdma_desc,
				       HDMI_AUDIO_PERIODS);
	if (pos < 0)
		return;
	// The channel's descriptor address register names the descriptor it is
	// transferring now, so that period is off limits; refill the others,
	// stopping one period short of the head.
	if (hdma_fill_next == pos)
		hdma_fill_next = (pos + 1) % HDMI_AUDIO_PERIODS;
	const int stop = (pos + HDMI_AUDIO_PERIODS - 1) % HDMI_AUDIO_PERIODS;

	while (hdma_fill_next != stop) {
		hdma_fill_period(hdma_fill_next);
		hdma_fill_next = (hdma_fill_next + 1) % HDMI_AUDIO_PERIODS;
	}
}

// The analog codec is the HDMI ring's second consumer: audio_queue_samples()
// pulls the frames it plays from here instead of calling
// hook_audio_get_sample(), so hdma_fill_period() stays the single source.
// Called from the codec FIFO-empty interrupt; the read position runs at the
// codec DAC's 48 kHz, the same rate as the producer's write head, and
// audio_hdmi_start() fills the whole ring before either consumer runs, so the
// frame read is always one that has been filled and is not being refilled.
void audio_hdmi_codec_sample(int16_t *l, int16_t *r)
{
	const unsigned frame = hdma_read_frame;
	const unsigned period = frame / HDMI_AUDIO_PERIOD_FRAMES;
	const unsigned sample = frame % HDMI_AUDIO_PERIOD_FRAMES;

	*l = hdma_ring[period][sample][0];
	*r = hdma_ring[period][sample][1];
	hdma_read_frame = (frame + 1) %
			  (HDMI_AUDIO_PERIODS * HDMI_AUDIO_PERIOD_FRAMES);
	hdma_codec_frames++;
}

// Start the codec in phase with the HDMI stream: point its read position at
// the period the DMA controller is transferring now. Called by audio_start()
// after audio_hdmi_start().
void audio_hdmi_sync_codec_pos(void)
{
	const int pos = dma_cyclic_pos(AHUB_HDMI_DMA_CHANNEL, hdma_desc,
				       HDMI_AUDIO_PERIODS);

	if (pos >= 0)
		hdma_read_frame = (unsigned)pos * HDMI_AUDIO_PERIOD_FRAMES;
}

// Samples/s the TX FIFO drains in a window of win_us: APBIF_TXnFIFO_CNT counts
// the samples the DMA wrote into the FIFO, and because the DMA only fills on
// the FIFO's "empty" request the write rate equals the I2S transmitter's drain
// rate. The interrupts stay enabled while this spins, so the DMA package
// interrupt keeps the ring fed.
static long long audio_hdmi_measure_rate(uint64_t win_us)
{
	const int apb = AHUB_HDMI_APBIF;
	const uint32_t cnt = AHUB_APBIF_TXFIFO_CNT(apb);
	const uint64_t t0 = sys_get_usec();

	while (sys_get_usec() - t0 < win_us)
		;
	const uint32_t c = AHUB_APBIF_TXFIFO_CNT(apb);
	const uint64_t dt = sys_get_usec() - t0;

	if (!dt)
		return 0;
	return (uint64_t)(c - cnt) * 1000000ULL / dt;
}

// PLL_AUDIO's fraction comes from a sigma-delta pattern whose transfer
// function the manual does not give - its own "24.576 MHz" factor/pattern pair
// measures 0.68 % fast - and the LRCK rate is what the sink recovers its audio
// clock from, so the stream rate is trimmed in a closed loop against
// audio_hdmi_measure_rate() by moving PAT0's WAVE_BOT. Measured slope
// ~0.035 samples/s per WAVE_BOT step, so the loop's gain is ~24x the error;
// six 100 ms passes converge from every rate observed on hardware so far.
static void audio_hdmi_calibrate_rate(void)
{
	const long long want = 2LL * AUDIO_SAMPLE_RATE_HZ;	// L + R

	for (int pass = 0; pass < 6; ++pass) {
		const long long rate = audio_hdmi_measure_rate(100000);
		const long long err = rate - want;

		if (err > -50 && err < 50)
			break;
		long long step = -24 * err;

		if (step > 40000)
			step = 40000;
		else if (step < -40000)
			step = -40000;
		audio_pll_trim_wave_bot((int)step);
	}
}

// Bring the stream up: audio_hdmi_init() has configured the audio hub and the
// HDMI transmitter, this starts the data flow (vendor prepare() + trigger()).
void audio_hdmi_start(void)
{
	const int apb = AHUB_HDMI_APBIF, i2s = AHUB_HDMI_I2S;

	// Vendor prepare(): flush the TX FIFO, clear the pending status bits,
	// reset the transferred-sample counter.
	AHUB_APBIF_TXFIFO_CTRL(apb) = AHUB_APBIF_TXFIFO_CTRL_TL(0x20) |
				      AHUB_APBIF_TXFIFO_CTRL_IM |
				      AHUB_APBIF_TXFIFO_CTRL_FLUSH;
	AHUB_APBIF_TXIRQ_STS(apb) = AHUB_APBIF_TXIRQ_STS_ALL;
	AHUB_APBIF_TXFIFO_CNT(apb) = 0;
	AHUB_I2S_IRQ_STS(i2s) = AHUB_I2S_IRQ_STS_ALL;

	for (int i = 0; i < HDMI_AUDIO_PERIODS; ++i) {
		// 16 bit samples, one fixed destination port, 8 samples per
		// burst, DRQ port 4 = AHUB_drqt1; the source is DRAM
		// (AHUB_HDMI_DMA_REQ is the vendor card's dmas = <&dma 4>).
		hdma_desc[i].config = DMA_DST_WIDTH(1) | DMA_DST_IO |
				      DMA_DST_BURST(2) |
				      DMA_DRQ_DST(AHUB_HDMI_DMA_REQ) |
				      DMA_SRC_WIDTH(1) | DMA_SRC_BURST(2) |
				      DMA_DRQ_SRC(DMA_DRQ_DRAM);
		hdma_desc[i].src_addr = (uint32_t)hdma_ring[i];
		hdma_desc[i].dest_addr = AHUB_APBIF_TXFIFO_ADDR(apb);
		hdma_desc[i].count = HDMI_AUDIO_PERIOD_BYTES;
		hdma_desc[i].param = 8;	// wait cycles between DRQ blocks
	}
	for (int i = 0; i < HDMI_AUDIO_PERIODS; ++i)
		hdma_fill_period(i);
	hdma_fill_next = 0;

	// Vendor trigger(): the data line and the transmitter on, unmuted
	// (bit 6 resets to 0 = unmuted), then the APBIF stream.
	AHUB_I2S_CTRL(i2s) |= AHUB_I2S_CTRL_SDO0_EN | AHUB_I2S_CTRL_TXEN;
	AHUB_I2S_CTRL(i2s) &= ~AHUB_I2S_CTRL_MUTE;
	AHUB_APBIF_TX_CTRL(apb) |= AHUB_APBIF_TX_CTRL_START;
	// Let the FIFO's "empty" condition drive the DMA, and only then start
	// the channel: the ASoC core triggers the DAI before the DMA engine.
	AHUB_APBIF_TXIRQ_CTRL(apb) = AHUB_APBIF_TXIRQ_CTRL_DRQ;

	irq_enable(DMA_IRQ);
	dma_start_cyclic(AHUB_HDMI_DMA_CHANNEL, hdma_desc, HDMI_AUDIO_PERIODS);

	audio_hdmi_calibrate_rate();
	printf("audio hdmi: trimmed rate to %ld samples/s, wave_bot %u\n",
	       (long)audio_hdmi_measure_rate(100000), audio_pll_wave_bot());
}

void audio_dump_status(void)
{
	struct dma_channel_state ds;

	if (!audio_hdmi_enabled) {
		printf("audio: HDMI stream not enabled\n");
		return;
	}
	printf("audio ccu: pll %08lx pat0 %08lx hubclk %08lx hubbgr %08lx dmabgr %08lx mbusgat %08lx\n",
	       PLL_AUDIO_CTRL_REG, PLL_AUDIO_PAT0_CTRL_REG, AUDIO_HUB_CLK_REG,
	       AUDIO_HUB_BGR_REG, DMA_BGR_REG, MBUS_MAT_CLK_GATING_REG);
	dma_get_state(AHUB_HDMI_DMA_CHANNEL, &ds);
	printf("audio dma: sta %08lx pend %08lx en %lu desc %08lx left %lu pos %d/%d fill %d svc %u periods %u\n",
	       ds.status, ds.irq_pend, ds.enable, ds.desc_addr, ds.bcnt_left,
	       dma_cyclic_pos(AHUB_HDMI_DMA_CHANNEL, hdma_desc,
			      HDMI_AUDIO_PERIODS),
	       HDMI_AUDIO_PERIODS, hdma_fill_next, hdma_service_calls,
	       hdma_periods_filled);
	// The analog codec's consumption of the same ring: its rate must track the
	// producer's (~48000 frames/s) for both outputs to run; 0 = the codec path
	// is not consuming. read pos is the codec's frame index into the ring.
	printf("audio codec: frames %u readpos %u/%u\n", hdma_codec_frames,
	       hdma_read_frame,
	       HDMI_AUDIO_PERIODS * HDMI_AUDIO_PERIOD_FRAMES);
	// APBIF_TXnFIFO_CNT counts the samples written to the TX FIFO; the
	// stream rate must be 96000/s (48 kHz x 2ch). 0 = the I2S transmitter
	// has no BCLK, far above 96000 = the FIFO is never drained.
	static uint32_t cnt_prev;
	static unsigned long long msec_prev;
	const uint32_t cnt = AHUB_APBIF_TXFIFO_CNT(AHUB_HDMI_APBIF);
	const unsigned long long msec = sys_get_msec();
	unsigned long long rate = 0;

	if (msec > msec_prev)
		rate = (uint32_t) (cnt - cnt_prev) * 1000
		       / (unsigned long long) (msec - msec_prev);
	cnt_prev = cnt;
	msec_prev = msec;
	printf("audio ahub: rst %08lx gat %08lx ctl %08lx fmt0 %08lx fmt1 %08lx clkd %08lx rxcont %08lx chcfg %08lx slot %08lx i2sirqs %08lx\n",
	       AHUB_RST, AHUB_GAT, AHUB_I2S_CTRL(AHUB_HDMI_I2S),
	       AHUB_I2S_FMT0(AHUB_HDMI_I2S), AHUB_I2S_FMT1(AHUB_HDMI_I2S),
	       AHUB_I2S_CLKD(AHUB_HDMI_I2S),
	       AHUB_I2S_RXDIF_CONT(AHUB_HDMI_I2S),
	       AHUB_I2S_CHCFG(AHUB_HDMI_I2S),
	       AHUB_I2S_SDOUT0_SLOTCTR(AHUB_HDMI_I2S),
	       AHUB_I2S_IRQ_STS(AHUB_HDMI_I2S));
	printf("audio tx%d: ctl %08lx irqctl %08lx irqsts %08lx fifoctl %08lx sts %08lx cnt %08lx\n",
	       AHUB_HDMI_APBIF, AHUB_APBIF_TX_CTRL(AHUB_HDMI_APBIF),
	       AHUB_APBIF_TXIRQ_CTRL(AHUB_HDMI_APBIF),
	       AHUB_APBIF_TXIRQ_STS(AHUB_HDMI_APBIF),
	       AHUB_APBIF_TXFIFO_CTRL(AHUB_HDMI_APBIF),
	       AHUB_APBIF_TXFIFO_STS(AHUB_HDMI_APBIF),
	       cnt);
	printf("audio tx%d: rate %llu samples/s\n", AHUB_HDMI_APBIF, rate);
	printf("audio hdmi: conf0 %02x conf1 %02x conf2 %02x clkfs %02x dither %02x swrstz %02x audint %02x/%02x\n",
	       HDMI_AUD_CONF0, HDMI_AUD_CONF1, HDMI_AUD_CONF2,
	       HDMI_AUD_INPUTCLKFS, HDMI_AUD_CTS_DITHER,
	       HDMI_MC_SWRSTZ, HDMI_AUD_INT, HDMI_AUD_INT1);
	printf("audio hdmi: n %02x/%02x/%02x cts %02x/%02x/%02x cc %02x auto3 %02x pkten %02x mc %02x audsstat %02x fcstat2 %02x\n",
	       HDMI_AUD_N1, HDMI_AUD_N2, HDMI_AUD_N3,
	       HDMI_AUD_CTS1, HDMI_AUD_CTS2, HDMI_AUD_CTS3,
	       HDMI_FC_AUDICONF0, HDMI_FC_DATAUTO3, HDMI_FC_PACKET_TX_EN,
	       HDMI_MC_CLKDIS, HDMI_FC_AUDSSTAT, HDMI_IH_FC_STAT2);
	printf("audio hdmi: want n %lu cts %lu cfg1 %02x cfg2 %02x cfg3 %02x chnls %02x/%02x gcp %02x\n",
	       (unsigned long)hdmi_audio_n, (unsigned long)hdmi_audio_cts,
	       HDMI_CONFIG1_ID, HDMI_CONFIG2_ID, HDMI_CONFIG3_ID,
	       HDMI_FC_AUDSCHNLS7, HDMI_FC_AUDSCHNLS8, HDMI_FC_GCP);
	// Sticky event bits (write 1 to clear): ihfc0 ACR = bit 1, AUDS = bit 2,
	// AUDI = bit 7; ihas0 bits 0..4 are the sampler FIFO overflow/underflow
	// conditions. ihphy/phy = sink HPD / 5V / TMDS lock. They are cleared
	// here, so each dump reports only what happened since the previous one:
	// a repeating ihas0 underflow means the sampler drains faster than the
	// AHUB feeds it, and ihfc0 bit 2 shows the audio sample packets going
	// out (the frame composer masks that event by default).
	const uint8_t ihfc0 = HDMI_IH_FC_STAT0, ihfc1 = HDMI_IH_FC_STAT1;
	const uint8_t ihas0 = HDMI_IH_AS_STAT0;

	printf("audio hdmi: ihfc0 %02x ihfc1 %02x ihas0 %02x ihphy %02x phy %02x mute0 %02x\n",
	       ihfc0, ihfc1, ihas0, HDMI_IH_PHY_STAT0, HDMI_PHY_STAT0,
	       HDMI_IH_MUTE_FC_STAT0);
	HDMI_IH_FC_STAT0 = ihfc0;
	HDMI_IH_FC_STAT1 = ihfc1;
	HDMI_IH_AS_STAT0 = ihas0;
	fflush(stdout);
}

// HDMI controller audio config: sampler, infoframes, N/CTS, AVMUTE cycle.
// Touches no audio hub register, so it is safe to re-run while the DMA
// stream runs.
static void h616_hdmi_audio_init(void)
{
	// dw_hdmi_bridge_enable() mutes the sink for the whole setup, and
	// clears AVMUTE only once the clock regenerator is running.
	HDMI_FC_GCP = HDMI_FC_GCP_SET_AVMUTE;

	// Stop the audio clock while the sampler is configured
	// (h616_hdmi_init() enabled all clock domains, so read-modify-write).
	HDMI_MC_CLKDIS |= HDMI_MC_CLKDIS_AUDCLK_DISABLE;
	// dw_hdmi_i2s_hw_params(): reset the sampler's FIFOs (self-clearing)
	// and the I2S input path before programming it.
	HDMI_AUD_CONF0 = HDMI_AUD_CONF0_SW_RESET;
	HDMI_MC_SWRSTZ = (uint8_t)~HDMI_MC_SWRSTZ_I2SSWRST_REQ;
	udelay(20);

	// Frame composer audio infoframe fields, 2 channel layout, and the
	// IEC958 channel status of a 48 kHz / 16 bit consumer stream.
	HDMI_FC_AUDSCONF = 0x00;	// audio packet layout 0 (2 channels)
	HDMI_FC_AUDSV = 0xEE;		// V0l/V0r = 0: the lane 0 samples are valid
	HDMI_FC_AUDSU = 0x00;
	// hdmi_audio_setup(); AUDSCHNLS7/8 are the IEC60958 channel status
	// bytes 3 and 4 that dw_hdmi_set_channel_status() copies verbatim
	HDMI_FC_AUDSCHNLS0 = 0x01;	// category: general consumer
	HDMI_FC_AUDSCHNLS1 = 0x00;
	HDMI_FC_AUDSCHNLS2 = 2;		// channels
	HDMI_FC_AUDSCHNLS3 = 0x22;
	HDMI_FC_AUDSCHNLS4 = 0x22;
	HDMI_FC_AUDSCHNLS5 = 0x11;
	HDMI_FC_AUDSCHNLS6 = 0x11;
	HDMI_FC_AUDSCHNLS7 = HDMI_FC_AUDSCHNLS7_ACCURACY_1000PPM |
			     HDMI_FC_AUDSCHNLS7_FREQUENCY_48KHZ;
	HDMI_FC_AUDSCHNLS8 = HDMI_FC_AUDSCHNLS8_ORIGSAMPFREQ_NOTID |
			     HDMI_FC_AUDSCHNLS8_WORDLEGNTH_20_16;

	// dw_hdmi_set_channel_count(): CC = channels - 1, fc_audiconf0[6:4]
	HDMI_FC_AUDICONF0 = 1 << HDMI_FC_AUDICONF0_CC_OFFSET;
	HDMI_FC_AUDICONF1 = HDMI_FC_AUDICONF1_SS_16BIT;
	HDMI_FC_AUDICONF2 = 0x00;	// channel allocation 0
	HDMI_FC_AUDICONF3 = 0x00;
	// hdmi_audio_setup(): insert the AUDI and the ACR packets automatically
	HDMI_FC_DATAUTO3 |= 0x3;

	HDMI_AUD_INPUTCLKFS = HDMI_AUD_INPUTCLKFS_64FS;
	// I2S lanes selected by I2S_SELECT, and stereo needs lane 0 only -
	// enabling more lanes makes the sampler expect more channels than the
	// AHUB sends.
	HDMI_AUD_CONF0 = HDMI_AUD_CONF0_I2S_SELECT | HDMI_AUD_CONF0_I2S_EN0;
	HDMI_AUD_CONF1 = HDMI_AUD_CONF1_MODE_I2S | HDMI_AUD_CONF1_WIDTH_16;
	// The AHUB sends plain L-PCM in a 32 bit slot, so the controller has
	// to generate the B/P/C/U/V bits of the audio packets itself (its
	// reset setting). With insert_pcuv = 0 the sample's five MSBs are
	// consumed as PCUV, and a 16 bit width setting then leaves the
	// packet with the sample's low 11 bits.
	HDMI_AUD_CONF2 = HDMI_AUD_CONF2_INSERT_PCUV;

	// The frame composer masks the ihfc0 AUDS and NULL events at reset, so
	// the audio sample packets are invisible until bit 2 is unmasked.
	HDMI_IH_MUTE_FC_STAT0 = 0;

	// dw_hdmi_i2s_audio_enable() + dw_hdmi_bridge_enable(): the audio clock
	// has to run before the Cycle time counter can measure the sampler's
	// input clock, and before the N bytes cross into that domain.
	HDMI_MC_CLKDIS &= ~HDMI_MC_CLKDIS_AUDCLK_DISABLE;
	udelay(200);
	hdmi_set_clk_regenerator(default_timing.pixelclock.typ, 48000);
	printf("audio hdmi: cts/n with audclk on: n %02x/%02x/%02x cts %02x/%02x/%02x dither %02x\n",
	       HDMI_AUD_N1, HDMI_AUD_N2, HDMI_AUD_N3,
	       HDMI_AUD_CTS1, HDMI_AUD_CTS2, HDMI_AUD_CTS3,
	       HDMI_AUD_CTS_DITHER);

	// dw_hdmi_bridge_enable(): mainline mutes while the path is set up and
	// clears AVMUTE ~100 ms later; GCP packets go out automatically.
	udelay(100000);
	HDMI_FC_GCP = HDMI_FC_GCP_CLEAR_AVMUTE;
}

void audio_hdmi_init(void)
{
	// Only the audio *source* differs from the H3 setup: the audio hub's
	// I2S1 feeds the HDMI transmitter, not an I2S2 block.
	h616_ahub_i2s_init();
	h616_hdmi_audio_init();

	audio_hdmi_enabled = 1;
	printf("audio_hdmi: HDMI audio via audio hub I2S1 (48 kHz stereo)\n");
}

// Restore the controller audio config a display re-init reset; no-op unless a
// stream is up. The hub side must not be re-run here: it survives the display
// reset, and gating it while the DMA writes its TX FIFO can stall the bus.
void audio_hdmi_reinit(void)
{
	if (audio_hdmi_enabled)
		h616_hdmi_audio_init();
}
