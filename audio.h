#ifdef __cplusplus
extern "C" {
#endif

#include "board.h"  // AWBM_BOARD_HAS_ANALOG_CODEC (see AUDIO_ANALOG_CODEC below)
#include "display.h"

#ifdef AWBM_PLATFORM_h3
#define HDMI_AUDIO_IRQ 47	// I2S
#elif defined(AWBM_PLATFORM_h616)
#define HDMI_AUDIO_IRQ 56	// AHUB
#endif

void audio_hdmi_init(void);
void audio_i2s2_init(void);
void audio_i2s2_on(void);

// Set once the platform's HDMI audio stream is up, and read by an
// application to report it. On H616 that stream is fed by the DMA controller
// (audio_hdmi_start()); while it is up, audio_queue_samples() reads the
// analog codec's samples from the same DMA ring (audio_hdmi_codec_sample())
// instead of calling hook_audio_get_sample() itself, so the producer stays
// single. On H3 the stream comes from the I2S2 controller, which audio_start()
// brings up, so the flag stays 0 before that call.
extern int audio_hdmi_enabled;

void audio_queue_samples(void);

#ifdef AWBM_PLATFORM_h3

#define I2S_BASE_BASE	0x01c22000
#define I2S_BASE(n)	(I2S_BASE_BASE + (n) * 0x400)

#define I2S_REG(n, reg)	*(volatile uint32_t*)(I2S_BASE(n) + (reg))

#define I2S_CTL(n)		I2S_REG(n, 0x00)
#define I2S_CTL_BCLK_OUT	(1 << 18)
#define I2S_CTL_LRCK_OUT	(1 << 17)
#define I2S_CTL_LRCKR_OUT	(1 << 16)
#define I2S_CTL_SDO0_EN		(1 << 8)
#define I2S_CTL_MODE_SEL(n)	((n) << 4)
#define I2S_CTL_TXEN		(1 << 2)
#define I2S_CTL_RXEN		(1 << 1)
#define I2S_CTL_GEN		(1 << 0)

#define I2S_FAT0(n)		I2S_REG(n, 0x04)
#define I2S_FAT0_SW(n)		((n) << 0)
#define I2S_FAT0_SR(n)		((n) << 4)
#define I2S_FAT0_LRCK_PERIOD(n)	((n) << 8)
#define I2S_FAT0_LRCKR_PERIOD(n) ((n) << 20)

#define I2S_FAT1(n)		I2S_REG(n, 0x08)

#define I2S_FCTL(n)		I2S_REG(n, 0x14)
#define I2S_FCTL_TXTL(n)	((n) << 12)
#define I2S_FCTL_RXTL(n)	((n) << 4)
#define I2S_FCTL_TXIM(n)	((n) << 2)
#define I2S_FCTL_RXOM(n)	((n) << 0)
#define I2S_FCTL_FRX		(1 << 24)
#define I2S_FCTL_FTX		(1 << 25)

#define I2S_FSTA(n)		I2S_REG(n, 0x18)
#define I2S_FSTA_TXE		(1 << 28)

#define I2S_TXFIFO(n)		I2S_REG(n, 0x20)

#define I2S_INT(n)		I2S_REG(n, 0x1c)
#define I2S_INT_TXEI_EN		(1 << 4)

#define I2S_CLKD(n)		I2S_REG(n, 0x24)
#define I2S_CLKD_MCLKDIV(n)	((n) << 0)
#define I2S_CLKD_BCLKDIV(n)	((n) << 4)
#define I2S_CLKD_MCLKO_EN	(1 << 8)

#define I2S_TXCNT(n)		I2S_REG(n, 0x28)
#define I2S_RXCNT(n)		I2S_REG(n, 0x2c)

#define I2S_TXCHCFG_H3(n)	I2S_REG(n, 0x30)
#define I2S_CHCFG_RX_SLOT_NUM(n)	((n) << 4)
#define I2S_CHCFG_TX_SLOT_NUM(n)	((n) << 0)

#define I2S_TX0CHSEL_H3(n)	I2S_REG(n, 0x34)
#define I2S_TXnCHSEL_OFFSET_1	(1 << 12)
#define I2S_TXnCHSEL_CHSEL_2	(1 << 0)
#define I2S_TXnCHSEL_CHEN_0	(1 << 4)
#define I2S_TXnCHSEL_CHEN_1	(1 << 5)

#define I2S_TX0CHMAP_H3(n)	I2S_REG(n, 0x44)
#define I2S_TXnCHMAP_CH0_SAMPLE(n)	((n) << 0)
#define I2S_TXnCHMAP_CH1_SAMPLE(n)	((n) << 4)

#define I2S_RXCHSEL(n)		I2S_REG(n, 0x54)
#define I2S_RXCHSEL_OFFSET(n)	((n) << 12)
#define I2S_RXCHSEL_CHSEL(n)	((n) << 0)

#define I2S_RXCHMAP(n)		I2S_REG(n, 0x58)
#define I2S_RXCHMAP_CH_SAMPLE(ch, n)	((n) << ((ch) * 4))

#endif

#ifdef AWBM_PLATFORM_h616

// BOARD-SPECIFIC (board.h): AWBM_BOARD_HAS_ANALOG_CODEC = 0 is a board whose
// codec has no analog output wired out at all - the X96Q dts has no &codec
// node. Its register file must not be touched, not even read: opening the
// clock gate is what audio_codec_init() (audio_i2s.c) does, and a gated
// Allwinner block can stall the bus. All codec code is compiled out then; the
// audio hub is a separate block with its own gate and is the only output.
#ifndef AWBM_BOARD_HAS_ANALOG_CODEC
#define AWBM_BOARD_HAS_ANALOG_CODEC 1  // the SoC's codec is the default output
#endif
#define AUDIO_ANALOG_CODEC (AWBM_BOARD_HAS_ANALOG_CODEC)

#define AHUB_BASE_BASE		0x5097000
// AHUB_BASE(n) is the base of the APBIF TXn client: the TXn registers live at
// 0x0010 + n*0x30 of the audio hub (manual 8.1.6).
#define AHUB_BASE(n)		(AHUB_BASE_BASE + (n) * 0x30)
// The I2Sn block starts at 0x0200 + n*0x100 and the DAMn block at
// 0x0a00 + n*0x80 (manual 8.1.6).
#define AHUB_I2S_BASE(n)	(AHUB_BASE_BASE + 0x200 + (n) * 0x100)
#define AHUB_DAM_BASE(n)	(AHUB_BASE_BASE + 0xa00 + (n) * 0x80)

// AHUB_RST / AHUB_GAT (manual 8.1.7.1 / 8.1.7.2): one bit per client,
//   31 APBIF_TXDIF0, 30 APBIF_TXDIF1, 29 APBIF_TXDIF2,
//   27 APBIF_RXDIF0, 26 RXDIF1, 25 RXDIF2,
//   23 I2S0, 22 I2S1, 21 I2S2, 20 I2S3, 15 DAM0, 14 DAM1
// RST: 0 = reset asserted, 1 = de-asserted. GAT: 0 = clock off, 1 = clock on.
// The AHUB is only usable after the CCU clock (AUDIO_HUB_CLK_REG) and the bus
// gate (AUDIO_HUB_BGR_REG) are enabled *and* the client bits below are set
// (manual 8.1.4.1 .. 8.1.4.3).
#define AHUB_RST			MEM(AHUB_BASE_BASE + 0x08)
#define AHUB_GAT			MEM(AHUB_BASE_BASE + 0x0c)
#define AHUB_CLIENT_APBIF_TXDIF0	BIT(31)
#define AHUB_CLIENT_APBIF_TXDIF1	BIT(30)
#define AHUB_CLIENT_I2S1		BIT(22)

#define AHUB_APBIF_TXIRQ_CTRL(n)	MEM(AHUB_BASE(n) + 0x14)
#define AHUB_APBIF_TXIRQ_CTRL_DRQ	BIT(3)		// TX FIFO empty DRQ
#define AHUB_APBIF_TXIRQ_CTRL_OI_EN	BIT(1)		// overrun IRQ enable
#define AHUB_APBIF_TXIRQ_CTRL_EI_EN	BIT(0)		// FIFO empty IRQ enable
#define AHUB_APBIF_TXIRQ_STS(n)		MEM(AHUB_BASE(n) + 0x18)
#define AHUB_APBIF_TXIRQ_STS_OI		BIT(1)		// W1C overrun
#define AHUB_APBIF_TXIRQ_STS_EI		BIT(0)		// W1C FIFO empty
// W1C of everything: the manual's overrun bit is 1, the vendor driver clears
// bit 2 as well (its APBIF_TX_OV_PEND), so clear all three.
#define AHUB_APBIF_TXIRQ_STS_ALL	0x7
#define AHUB_APBIF_TX_CTRL(n)		MEM(AHUB_BASE(n) + 0x10)
#define AHUB_APBIF_TX_CTRL_WS(n)	((n) << 16)	// sample width in the FIFO:
						// 011 16bit, 101 24bit, 111 32bit
#define AHUB_APBIF_TX_CTRL_CHAN(n)	((n) << 8)	// channels: 0 = 1, 1 = 2, ...
#define AHUB_APBIF_TX_CTRL_START	BIT(4)		// streaming start
#define AHUB_APBIF_TXFIFO_CTRL(n)	MEM(AHUB_BASE(n) + 0x20)
#define AHUB_APBIF_TXFIFO_CTRL_FLUSH	BIT(12)		// W1C, self clearing
#define AHUB_APBIF_TXFIFO_CTRL_TL(n)	((n) << 4)	// empty trigger level
#define AHUB_APBIF_TXFIFO_CTRL_IM	BIT(0)		// 0 = sample at the MSB of the
							// FIFO word, 1 = at the LSB
#define AHUB_APBIF_TXFIFO_STS(n)	MEM(AHUB_BASE(n) + 0x24)
#define AHUB_APBIF_TXFIFO_STS_TXE	BIT(8)		// >= 1 free word
#define AHUB_APBIF_TXFIFO_STS_CNT	0x7f		// free words (bits 6:0); the
							// TX FIFO holds 128 words
#define AHUB_APBIF_TXFIFO_ADDR(n)	(AHUB_BASE(n) + 0x30)
#define AHUB_APBIF_TXFIFO(n)		MEM(AHUB_APBIF_TXFIFO_ADDR(n))
#define AHUB_APBIF_TXFIFO_CNT(n)	MEM(AHUB_BASE(n) + 0x34)

// AHUB I2Sn (manual 8.1.7.18 .. 8.1.7.26). I2S1 (n = 1) is the interface that
// is connected to the HDMI transmitter: the description of bit 26 of
// I2Sn_RXDIF_CONT names it "I2S1_TXDIF(HDMI)".
#define AHUB_I2S_CTRL(n)		MEM(AHUB_I2S_BASE(n) + 0x00)
// BCLK/LRCK direction, manual 8.1.7.18: 1 = we drive BCLK/LRCK (I2S is the
// clock master), 0 = they are inputs (slave); the reset value is 1. The
// vendor driver reaches the same value: its HDMI card declares the CPU as
// frame/bitclock master, which ASoC encodes as SND_SOC_DAIFMT_CBS_CFS
// (codec = consumer) and set_fmt() maps to CLK_OUT = 1
// (snd_sunxi_ahub.c:399-411). Clearing it leaves the transmitter with no
// bit clock, so the APBIF TX FIFO is never drained.
#define AHUB_I2S_CTRL_CLK_OUT		BIT(18)
#define AHUB_I2S_CTRL_SDI0_EN		BIT(12)	// serial data input 0
#define AHUB_I2S_CTRL_SDO0_EN		BIT(8)	// serial data output 0
#define AHUB_I2S_CTRL_MUTE		BIT(6)	// 1 = force DOUT to 0
#define AHUB_I2S_CTRL_MODE(n)		((n) << 4)	// 00 PCM, 01 left/I2S (offset),
						// 10 right justified
#define AHUB_I2S_CTRL_TXEN		BIT(2)	// transmitter block enable
#define AHUB_I2S_CTRL_RXEN		BIT(1)	// receiver block enable
#define AHUB_I2S_CTRL_GEN		BIT(0)	// global enable (overrides TX/RX)
#define AHUB_I2S_FMT0(n)		MEM(AHUB_I2S_BASE(n) + 0x04)
#define AHUB_I2S_FMT0_LRCK_POL		BIT(19)	// 0: left channel while LRCK is low
#define AHUB_I2S_FMT0_LRCK_PERIOD(n)	((n) << 8)	// BCLKs per channel - 1
#define AHUB_I2S_FMT0_BCLK_POL		BIT(7)
#define AHUB_I2S_FMT0_SR(n)		((n) << 4)	// sample resolution: 011 16bit,
						// 101 24bit, 111 32bit
#define AHUB_I2S_FMT0_SW(n)		(n)		// slot width, same coding
#define AHUB_I2S_FMT1(n)		MEM(AHUB_I2S_BASE(n) + 0x08)
#define AHUB_I2S_FMT1_SEXT(n)		((n) << 4)	// 01 = sign extension at the MSB
						// of the slot (sample resolution < width)
#define AHUB_I2S_CLKD(n)		MEM(AHUB_I2S_BASE(n) + 0x0c)
#define AHUB_I2S_CLKD_MCLKO_EN		BIT(8)	// MCLK output enable
#define AHUB_I2S_CLKD_BCLKDIV(n)	((n) << 4)	// PLL_AUDIO divider:
						// 0001 /1, 0010 /2, 0011 /4, 0100 /6,
						// 0101 /8, 0110 /12, 0111 /16, 1000 /24,
						// 1001 /32, 1010 /48, 1011 /64, 1100 /96,
						// 1101 /128, 1110 /176, 1111 /192
#define AHUB_I2S_CLKD_MCLKDIV(n)	(n)		// same coding for MCLK
#define AHUB_I2S_RXDIF_CONT(n)		MEM(AHUB_I2S_BASE(n) + 0x20)
// The HDMI path's APBIF client: the vendor audio driver's HDMI card
// (sun50i-h616.dtsi ahub1_plat) pairs apb_num = 1 with tdm_num = 1, so the
// HDMI stream is fed by APBIF_TXDIF1, not TXDIF0.
#define AHUB_HDMI_APBIF			1
#define AHUB_HDMI_I2S			1
// The stream's data source is the DMA controller, as in the vendor driver:
// the HDMI card's dmas = <&dma 4> is destination DRQ port 4 = AHUB_drqt1,
// the APBIF_TXDIF1 request (manual table 3-7). The channel number is free
// to pick, no other driver in this framework uses the H616 DMA controller.
#define AHUB_HDMI_DMA_REQ		4
#define AHUB_HDMI_DMA_CHANNEL		4
#define AHUB_I2S_RXDIF_TXDIF0		BIT(31)	// APBIF_TXDIF0 feeds this I2S
#define AHUB_I2S_RXDIF_TXDIF1		BIT(30)	// APBIF_TXDIF1 feeds this I2S
#define AHUB_I2S_RXDIF_TXDIF_I2S1	BIT(26)	// "I2S1_TXDIF(HDMI)" - names the
						// HDMI-connected interface
#define AHUB_I2S_CHCFG(n)		MEM(AHUB_I2S_BASE(n) + 0x24)
#define AHUB_I2S_CHCFG_RX_CHAN(n)	((n) << 4)	// channels/slots: 0 = 1, 1 = 2 ...
#define AHUB_I2S_CHCFG_TX_CHAN(n)	(n)
#define AHUB_I2S_CHCFG_TX_HIZ		BIT(8)	// Hi-Z between the slots (TDM)
// I2Sn_IRQ_CTRL 0x0228 / I2Sn_IRQ_STS 0x022C (manual 8.1.7.24/25): the I2S
// block's own FIFOs, i.e. the RXDIF (APBIF -> serializer) side. A TX
// underrun means the serializer ran the clocks with no sample available.
#define AHUB_I2S_IRQ_CTRL(n)		MEM(AHUB_I2S_BASE(n) + 0x28)
#define AHUB_I2S_IRQ_STS(n)		MEM(AHUB_I2S_BASE(n) + 0x2c)
#define AHUB_I2S_IRQ_STS_ALL		0x3	// W1C: RX overrun, TX underrun
#define AHUB_I2S_SDOUT0_SLOTCTR(n)	MEM(AHUB_I2S_BASE(n) + 0x30)
#define AHUB_I2S_SDOUT_CHMAP0(i, m)	MEM(AHUB_I2S_BASE(i) + 0x34 + (m) * 0x10)
#define AHUB_I2S_SDOUT_CHMAP1(i, m)	MEM(AHUB_I2S_BASE(i) + 0x38 + (m) * 0x10)
#define AHUB_I2S_SDOUT_OFFSET(n)	((n) << 20)	// data offset to LRCK in BCLKs
						// (1 = the I2S standard offset)
#define AHUB_I2S_SDOUT_SLOT_NUM(n)	((n) << 16)	// slots on this line - 1
#define AHUB_I2S_SDOUT_SLOT_EN(n)	(n)		// bit map of enabled slots

// The stream format the audio hub's I2S1 and the HDMI sampler are configured
// for: 48 kHz stereo, 16 bit samples in 32 bit slots. The APBIF TX FIFO sees
// 2 samples (L, R) per frame.
#define AUDIO_SAMPLE_RATE_HZ	48000

// PLL_AUDIO (24.576 MHz = 512 * 48 kHz) bring-up; shared by the codec and the
// HDMI/audio hub path (defined in audio_i2s.c).
void audio_pll_init(void);
// The sigma-delta pattern level that carries PLL_AUDIO's fractional part
// (PAT0 WAVE_BOT). audio_pll_trim_wave_bot() changes it at run time; the
// stream rate moves by ~0.035 samples/s per step, so the HDMI path closes the
// loop on the measured TX-FIFO drain rate (audio_hdmi.c).
void audio_pll_trim_wave_bot(int delta);
unsigned audio_pll_wave_bot(void);

// Start the DMA-fed HDMI stream, after audio_hdmi_init() has configured the
// audio hub and the HDMI transmitter (audio_hdmi.c), and keep the DMA ring
// fed; audio_hdmi_dma_service() is called from the DMA package interrupt and
// from the display vblank as a safety net.
void audio_hdmi_start(void);
void audio_hdmi_dma_service(void);

// Re-run the HDMI controller audio config after a display_init() reset the
// controller (H616); no-op unless a stream is up.
void audio_hdmi_reinit(void);

// The analog codec is a second consumer of the HDMI DMA ring: when the HDMI
// stream is up, audio_queue_samples() pulls its frames from here instead of
// calling hook_audio_get_sample(), so the producer stays single (audio.h's
// audio_hdmi_enabled note). audio_hdmi_sync_codec_pos() points the codec's
// read position at the DMA's current period so both outputs start in phase;
// audio_start() calls it after audio_hdmi_start().
void audio_hdmi_codec_sample(int16_t *l, int16_t *r);
void audio_hdmi_sync_codec_pos(void);

#define AC_BASE		0x5096000
#define AC_DAC_TXDATA	MEM(AC_BASE + 0x20)

#define AC_DAC_DPC	MEM(AC_BASE + 0x00)	// DAC digital part control
#define AC_DAC_DPC_EN_DA		(1 << 31)	// digital part enable
#define AC_DAC_DPC_MODQU(n)		((n) << 25)	// quantization levels
#define AC_DAC_DPC_DWA			(1 << 24)	// 1 = DWA disabled
#define AC_DAC_DPC_HPF_EN		(1 << 18)	// DC blocking high-pass
#define AC_DAC_DPC_DVOL(n)		((n) << 12)	// ATT = n * -1.16 dB
#define AC_DAC_DPC_HUB_EN		(1 << 0)	// input from the audio hub

#define AC_DAC_FIFOC	MEM(AC_BASE + 0x10)	// DAC FIFO control
#define AC_DAC_FIFOC_DAC_FS(n)		((n) << 29)	// 000 48k, 001 32k,
						// 010 24k, 011 16k, 100 12k,
						// 101 8k, 110 192k, 111 96k
#define AC_DAC_FIFOC_SEND_LASAT		(1 << 26)	// underrun: repeat last
#define AC_DAC_FIFOC_FIFO_MODE(n)	((n) << 24)	// sample alignment, see below
#define AC_DAC_FIFOC_DRQ_CLR_CNT(n)	((n) << 21)
#define AC_DAC_FIFOC_TXTL(n)		((n) << 8)	// TX FIFO empty trigger
#define AC_DAC_FIFOC_MONO		(1 << 6)	// 1 = mono (L=R)
#define AC_DAC_FIFOC_TX_24BIT		(1 << 5)	// 0 = 16 bit samples
#define AC_DAC_FIFOC_DAC_DRQ_EN		(1 << 4)	// DMA request enable
#define AC_DAC_FIFOC_DAC_IRQ_EN		(1 << 3)	// FIFO empty IRQ enable
#define AC_DAC_FIFOC_UNDERRUN_IRQ_EN	(1 << 2)
#define AC_DAC_FIFOC_OVERRUN_IRQ_EN	(1 << 1)
#define AC_DAC_FIFOC_FLUSH		(1 << 0)	// W1C, self-clearing

#define AC_DAC_FIFOS	MEM(AC_BASE + 0x14)	// DAC FIFO status
#define AC_DAC_FIFOS_TX_EMPTY		(1 << 23)	// >= 1 free word
#define AC_DAC_FIFOS_TXE_CNT		0x7fff		// free words in the FIFO
						// (bits 22:8, read & 0x7fff >> 8)
#define AC_DAC_FIFOS_TXE_INT		(1 << 3)	// W1C FIFO empty
#define AC_DAC_FIFOS_TXU_INT		(1 << 2)	// W1C underrun
#define AC_DAC_FIFOS_TXO_INT		(1 << 1)	// W1C overrun

#define AC_DAC_DAC_REG	MEM(AC_BASE + 0x310)	// analog DAC control
#define AC_DAC_DACLEN			(1 << 15)	// DACL enable
#define AC_DAC_DACREN			(1 << 14)	// DACR enable
#define AC_DAC_LINEOUTLEN		(1 << 13)	// LINEOUTL buffer enable
#define AC_DAC_LMUTE			(1 << 12)	// 1 = not mute
#define AC_DAC_LINEOUTREN		(1 << 11)	// LINEOUTR buffer enable
#define AC_DAC_RMUTE			(1 << 10)	// 1 = not mute
#define AC_DAC_L_SRC_MIXER_BOTH		(1 << 6)	// L = L+R mixer
#define AC_DAC_R_SRC_DIFF		(1 << 5)	// R = L LINEOUT (diff.)
#define AC_DAC_LINEOUT_VOL(n)		(n)		// 0x1f 0 dB ... 0x02
						// -43.5 dB, 0/1 = mute

#define AC_DAC_MIXER_REG	MEM(AC_BASE + 0x314)	// analog mixer
#define AC_DAC_LMIXMUTE(n)		((n) << 20)	// bit1 = Left DAC,
						// bit0 = Right DAC -> L mixer
#define AC_DAC_RMIXMUTE(n)		((n) << 16)	// bit1 = Right DAC,
						// bit0 = Left DAC -> R mixer
#define AC_DAC_LMIXEN			(1 << 11)	// left mixer enable
#define AC_DAC_RMIXEN			(1 << 10)	// right mixer enable

#endif

void hook_audio_get_sample(int16_t *l, int16_t *r);

void audio_start(int buf_len);

// Console snapshot of the audio output path's registers and stream counters;
// the pipeline has no other feedback when a sink stays silent.
void audio_dump_status(void);

#ifdef __cplusplus
}
#endif
