#ifdef __cplusplus
extern "C" {
#endif

#include "util.h"

#ifdef AWBM_PLATFORM_h3

// The CCU registers.
#define CCU_BASE 0x01C20000

#define PLL_CPUX_CTRL         MEM(CCU_BASE + 0X000)
#define PLL_AUDIO_CTRL        MEM(CCU_BASE + 0X008)
#define PLL_VIDEO_CTRL        MEM(CCU_BASE + 0X010)
#define PLL_VE_CTRL           MEM(CCU_BASE + 0X018)
#define PLL_DDR_CTRL          MEM(CCU_BASE + 0X020)
#define PLL_PERIPH0_CTRL      MEM(CCU_BASE + 0X028)
#define PLL_GPU_CTRL          MEM(CCU_BASE + 0X038)
#define PLL_PERIPH1_CTRL      MEM(CCU_BASE + 0X044)
#define PLL_DE_CTRL           MEM(CCU_BASE + 0X048)
#define CPUX_AXI_CFG          MEM(CCU_BASE + 0X050)
#define AHB1_APB1_CFG         MEM(CCU_BASE + 0X054)
#define APB2_CFG              MEM(CCU_BASE + 0X058)
#define AHB2_CFG              MEM(CCU_BASE + 0X05C)
#define BUS_CLK_GATING0       MEM(CCU_BASE + 0X060)
#define BUS_CLK_GATING1       MEM(CCU_BASE + 0X064)
#define BUS_CLK_GATING2       MEM(CCU_BASE + 0X068)
#define BUS_CLK_GATING3       MEM(CCU_BASE + 0X06C)
#define BUS_CLK_GATING4       MEM(CCU_BASE + 0X070)
#define THS_CLK               MEM(CCU_BASE + 0X074)
#define NAND_CLK              MEM(CCU_BASE + 0X080)
#define SDMMC0_CLK            MEM(CCU_BASE + 0X088)
#define SDMMC1_CLK            MEM(CCU_BASE + 0X08C)
#define SDMMC2_CLK            MEM(CCU_BASE + 0X090)
#define CE_CLK                MEM(CCU_BASE + 0X09C)
#define SPI0_CLK              MEM(CCU_BASE + 0X0A0)
#define SPI1_CLK              MEM(CCU_BASE + 0X0A4)
#define I2S_PCM0_CLK          MEM(CCU_BASE + 0X0B0)
#define I2S_PCM1_CLK          MEM(CCU_BASE + 0X0B4)
#define I2S_PCM2_CLK          MEM(CCU_BASE + 0X0B8)
#define OWA_CLK               MEM(CCU_BASE + 0X0C0)
#define USBPHY_CFG            MEM(CCU_BASE + 0X0CC)
#define DRAM_CFG              MEM(CCU_BASE + 0X0F4)
#define MBUS_RST              MEM(CCU_BASE + 0X0FC)
#define DRAM_CLK_GATING       MEM(CCU_BASE + 0X100)
#define DE_CLK                MEM(CCU_BASE + 0X104)
#define TCON0_CLK             MEM(CCU_BASE + 0X118)
#define TVE_CLK               MEM(CCU_BASE + 0X120)
#define DEINTERLACE_CLK       MEM(CCU_BASE + 0X124)
#define CSI_MISC_CLK          MEM(CCU_BASE + 0X130)
#define CSI_CLK               MEM(CCU_BASE + 0X134)
#define VE_CLK                MEM(CCU_BASE + 0X13C)
#define AC_DIG_CLK            MEM(CCU_BASE + 0X140)
#define AVS_CLK               MEM(CCU_BASE + 0X144)
#define HDMI_CLK              MEM(CCU_BASE + 0X150)
#define HDMI_SLOW_CLK         MEM(CCU_BASE + 0X154)
#define MBUS_CLK              MEM(CCU_BASE + 0X15C)
#define GPU_CLK               MEM(CCU_BASE + 0X1A0)
#define PLL_STABLE_TIME0      MEM(CCU_BASE + 0X200)
#define PLL_STABLE_TIME1      MEM(CCU_BASE + 0X204)
#define PLL_CPUX_BIAS         MEM(CCU_BASE + 0X220)
#define PLL_AUDIO_BIAS        MEM(CCU_BASE + 0X224)
#define PLL_VIDEO_BIAS        MEM(CCU_BASE + 0X228)
#define PLL_VE_BIAS           MEM(CCU_BASE + 0X22C)
#define PLL_DDR_BIAS          MEM(CCU_BASE + 0X230)
#define PLL_PERIPH0_BIAS      MEM(CCU_BASE + 0X234)
#define PLL_GPU_BIAS          MEM(CCU_BASE + 0X23C)
#define PLL_PERIPH1_BIAS      MEM(CCU_BASE + 0X244)
#define PLL_DE_BIAS           MEM(CCU_BASE + 0X248)
#define PLL_CPUX_TUN          MEM(CCU_BASE + 0X250)
#define PLL_DDR_TUN           MEM(CCU_BASE + 0X260)
#define PLL_CPUX_PAT_CTRL     MEM(CCU_BASE + 0X280)
#define PLL_AUDIO_PAT_CTRL0   MEM(CCU_BASE + 0X284)
#define PLL_VIDEO_PAT_CTRL0   MEM(CCU_BASE + 0X288)
#define PLL_VE_PAT_CTRL       MEM(CCU_BASE + 0X28C)
#define PLL_DDR_PAT_CTRL0     MEM(CCU_BASE + 0X290)
#define PLL_GPU_PAT_CTRL      MEM(CCU_BASE + 0X29C)
#define PLL_PERIPH1_PAT_CTRL1 MEM(CCU_BASE + 0X2A4)
#define PLL_DE_PAT_CTRL       MEM(CCU_BASE + 0X2A8)
#define BUS_SOFT_RST0         MEM(CCU_BASE + 0X2C0)
#define BUS_SOFT_RST1         MEM(CCU_BASE + 0X2C4)
#define BUS_SOFT_RST2         MEM(CCU_BASE + 0X2C8)
#define BUS_SOFT_RST3         MEM(CCU_BASE + 0X2D0)
#define BUS_SOFT_RST4         MEM(CCU_BASE + 0X2D8)
#define CCU_SEC_SWITCH        MEM(CCU_BASE + 0X2F0)
#define PS_CTRL               MEM(CCU_BASE + 0X300)
#define PS_CNT                MEM(CCU_BASE + 0X304)

#define R_PRCM_BASE 0x01F01400
#define APB0_CLK_GATING       MEM(R_PRCM_BASE + 0x28)

#define PLL_CPUX_FACTOR_K_SHIFT 4
#define PLL_CPUX_FACTOR_N_SHIFT 8

#define PLL_CPUX_FACTOR_K_MASK	0x00000030UL
#define PLL_CPUX_FACTOR_N_MASK  0x00001f00UL

#elif defined(AWBM_PLATFORM_h616)

#define CCU_BASE 0x03001000

#define UART_BGR_REG		MEM(CCU_BASE + 0x90c)

#define HSTIMER_BGR_REG		MEM(CCU_BASE + 0x73c)
#define DMA_BGR_REG		MEM(CCU_BASE + 0x70c)

// MBUS (the main DRAM interconnect) clock control; its registers live in the
// CCU register file.
//   MBUS_CFG_REG (manual 3.3.5.50, reset value 0xC000_0000): bit31
//     CLK_GATING (1 = clock on), bit30 MBUS_RST (1 = de-asserted),
//     bits25:24 CLK_SRC_SEL (0 = OSC24M, 1 = PLL_PERI0(2X), 2 = PLL_DDR0,
//     3 = PLL_DDR1), bits2:0 FACTOR_M (M = value + 1); MBUS CLK = source/M.
//   MBUS_MAT_CLK_GATING_REG (manual 3.3.5.72, reset value 0 = the MBUS
//     clock of *every* master is masked!): bit10 G2D, bit5 NAND0, bit3 TS0,
//     bit2 CE, bit1 VE, bit0 DMA (1 = "pass"). A master whose bit is 0
//     cannot access the DRAM through the MBUS: e.g. a DMA transfer started
//     with bit0 = 0 is started but never completes. CLK_MBUS_DMA
//     ("mbus-dma") is exactly this gate at 0x804 bit0.
#define MBUS_CFG_REG			MEM(CCU_BASE + 0x540)
#define MBUS_MAT_CLK_GATING_REG		MEM(CCU_BASE + 0x804)

// DRAM bring-up clocks - manual 3.3.5.2 (PLL_DDR0_CTRL_REG), 3.3.5.71
// (DRAM_CLK_REG), 3.3.5.73 (DRAM_BGR_REG). These are the registers the SPL
// (h616_dram.c) has to drive itself, because the BROM does no DRAM bring-up.
//
// PLL_DDR0_CTRL_REG (0x0010, reset 0x08002301): bit31 PLL_ENABLE, bit29
//   LOCK_ENABLE (bit28 LOCK is only valid with it), bit28 PLL_LOCK (R),
//   bit27 PLL_OUTPUT_ENABLE, bits15:8 PLL_FACTOR_N (N = value + 1), bits4:0
//   PLL_FACTOR_M; clock = 24 MHz * N / M. The DRAM controller runs at half
//   the DRAM clock, so PLL_DDR0 = 2 * the DRAM clock.
// DRAM_CLK_REG (0x0800, reset 0): bits25:24 CLK_SRC_SEL (00 = PLL_DDR0,
//   01 = PLL_DDR1), bits1:0 FACTOR_M (M = value + 1, 1..4), bit30 MODULE_RST
//   (1 = de-asserted); the module is enabled through DRAM_BGR_REG, not
//   through bit31, which the manual documents as unused.
// DRAM_BGR_REG (0x080c, reset 0): bit16 DRAM_RST (1 = de-asserted), bit0
//   DRAM_GATING (1 = clock on). The register window of the DRAM controller,
//   the DRAM core and the PHY answers only with these two bits set - reading
//   the blocks without them stalls the AHB.
#define CCU_H616_PLL_DDR0_CTRL_REG	MEM(CCU_BASE + 0x010)
#define CCU_H616_DRAM_CLK_REG		MEM(CCU_BASE + 0x800)
#define CCU_H616_DRAM_BGR_REG		MEM(CCU_BASE + 0x80c)

#define CCU_H616_PLL_ENABLE		BIT(31)
#define CCU_H616_PLL_LOCK_ENABLE	BIT(29)
#define CCU_H616_PLL_LOCK		BIT(28)
#define CCU_H616_PLL_OUTPUT_ENABLE	BIT(27)
#define CCU_H616_PLL_FACTOR_N(n)	(((n) - 1) << 8)
#define CCU_H616_PLL_FACTOR_N_MASK	(0xff << 8)

#define CCU_H616_DRAM_CLK_SRC_PLL_DDR0	(0 << 24)
#define CCU_H616_DRAM_CLK_MODULE_RESET	BIT(30)

#define CCU_H616_GATE_RESET		BIT(16)
#define CCU_H616_GATE_ENABLE		BIT(0)

// MBUS_CFG_REG bits (manual 3.3.5.50, u-boot MBUS_ENABLE/MBUS_RESET).
#define CCU_H616_MBUS_ENABLE		BIT(31)
#define CCU_H616_MBUS_RESET		BIT(30)
#define CCU_H616_MBUS_CFG_REG		MBUS_CFG_REG

// MBUS clock source (bits25:24) and factor (bits1:0, M = value + 1) in
// MBUS_CFG_REG. u-boot clock_init_safe() programs source PLL_PERIPH0 X2
// with M = 3 and leaves the gate to the DRAM code, which is what
// h616_spl.c does.
#define CCU_H616_MBUS_CLK_SRC_PLL6X2	(1 << 24)
#define CCU_H616_MBUS_CLK_M(m)		(((m) - 1) << 0)

// System clock bring-up of the SPL (h616_spl.c setup_clocks()). The BROM
// leaves the whole tree on the 24 MHz oscillator, which is far too slow for
// the DRAM training and SD polling loops, so the SPL raises it with the
// values of u-boot's clock_sun50i_h6.c (clock_init_safe(), clock_set_pll1(),
// clock_init_uart()) for CONFIG_MACH_SUN50I_H616. Manual 3.3.5.1 (PLL_CPUX),
// 3.3.5.4 (PLL_PERI0), 3.3.5.45..49 (CPUX_AXI / PSI_AHB1_AHB2 / AHB3 / APB1
// / APB2).
//
// PLL_CPUX_CTRL_REG (0x000, reset 0x0A001000): bit31 PLL_ENABLE (reset 0 -
//   the PLL starts disabled), bit29 LOCK_ENABLE (bit28 LOCK, read-only, is
//   only meaningful with it set), bit27 PLL_OUTPUT_ENABLE, bits26:24
//   PLL_LOCK_TIME (left at its reset 0), bits17:16 PLL_OUT_EXT_DIVP, the
//   output divider P (00 /1, 01 /2, 10 /4, 11 undefined), bits15:8 N
//   (N = value + 1; the manual requires N >= 11, so the smallest usable N is
//   12), bits1:0 M ("only for testing", stays 0). Clock = 24 MHz * N / P, so
//   the reset N = 0x10 is 408 MHz, and the PLL's stable range starts at
//   288 MHz.
// PLL_PERIPH0_CTRL_REG (0x020): the same EN / LOCK_ENABLE / LOCK /
//   OUTPUT_ENABLE bits, bit24 = PLL_SDM_ENABLE, bits15:8 N (N = value + 1,
//   minimum 12), bit1 M1 and bit0 M0. PLL_PERI0(2X) = 24 MHz * N / M0 / M1
//   and PLL_PERI0(1X) = that / 2, so the reset value 0x08003100 (N = 50) is
//   1.2 GHz for 2X and 600 MHz for 1X - "it is not recommended to modify
//   the value", and CCU_H616_PLL_PERIPH0_VALUE below keeps it with EN,
//   LOCK_ENABLE, LOCK and OUTPUT_ENABLE set.
// CPUX_AXI_CFG_REG (0x500, reset 0x00000301): bits26:24 CLK_SRC_SEL - THREE
//   bits (u-boot masks only two, which covers the OSC24M and PLL_CPUX values
//   it uses and not PLL_PERI0(1X)): 000 = OSC24M, 011 = PLL_CPUX,
//   100 = PLL_PERI0(1X). CPUX clock = the source, CPUX_AXI = source / M
//   (bits1:0, M = value + 1) and CPUX_APB = source / N (bits9:8, N = value
//   + 1), so the reset pair 0x301 (/4 and /2) keeps both on the CPU clock.
// PSI_AHB1_AHB2_CFG_REG (0x510), AHB3_CFG_REG (0x51c), APB1_CFG_REG (0x520),
//   APB2_CFG_REG (0x524): bits25:24 source, bits9:8 N (N = value + 1, with
//   powers of two), bits1:0 M (M = value + 1).
#define CCU_H616_PLL_CPUX_CTRL_REG	MEM(CCU_BASE + 0x000)
#define CCU_H616_PLL_PERIPH0_CTRL_REG	MEM(CCU_BASE + 0x020)
#define CCU_H616_CPU_AXI_CFG_REG	MEM(CCU_BASE + 0x500)
#define CCU_H616_AHB3_CFG_REG		MEM(CCU_BASE + 0x51c)
#define CCU_H616_APB1_CFG_REG		MEM(CCU_BASE + 0x520)
#define CCU_H616_APB2_CFG_REG		MEM(CCU_BASE + 0x524)

#define CCU_H616_CPU_AXI_MUX_MASK	(0x7 << 24)
#define CCU_H616_CPU_AXI_MUX_OSC24M	(0 << 24)
#define CCU_H616_CPU_AXI_MUX_PLL_CPUX	(3 << 24)
#define CCU_H616_CPU_AXI_MUX_PLL_PERI0_1X (4 << 24)
#define CCU_H616_CPU_AXI_APB_MASK	0x300
#define CCU_H616_CPU_AXI_AXI_MASK	0x3
#define CCU_H616_CPU_AXI_FACTORS	0x301
#define CCU_H616_PLL_PERIPH0_VALUE	0xa8003100
#define CCU_H616_PSI_AHB1_AHB2_VALUE	0x03000002
#define CCU_H616_AHB3_VALUE		0x03000002
#define CCU_H616_APB1_VALUE		0x03000102

// PLL_CPUX's output divider P, bits17:16 of PLL_CPUX_CTRL_REG: /1, /2, /4.
// It is the only way below the PLL's 288 MHz floor (24 * 12 / 4 = 72 MHz is
// the most the CPU can get at the N minimum). Nothing in this tree programs
// it - u-boot's clock_set_pll1() refuses the low clocks outright ("Do not
// support clocks < 288MHz as they need factor P") - so these two macros
// only name the field.
#define CCU_H616_PLL_CPUX_DIVP(p)	((p) << 16)
#define CCU_H616_PLL_CPUX_DIVP_MASK	(0x3 << 16)

// Audio - manual 3.3.5.12 (PLL_AUDIO), 3.3.5.31/32 (PLL_AUDIO_PAT0/PAT1),
// 3.3.5.95..99 (codec / hub clocks and resets). All offsets are from CCU_BASE
// (0x03001000).
//
// PLL_AUDIO_CTRL_REG:
//   31 PLL_ENABLE, 29 LOCK_ENABLE, 28 LOCK (R, valid with bit29 = 1),
//   27 PLL_OUTPUT_ENABLE, 24 PLL_SDM_ENABLE (spread spectrum / fractional),
//   21:16 PLL_POST_DIV_P (P = val + 1), 15:8 PLL_FACTOR_N (N = val + 1),
//    1 PLL_INPUT_DIV_M1 (M1 = val + 1), 0 PLL_OUTPUT_DIV_M0 (M0 = val + 1)
//   PLL_AUDIO(4X) = 24 MHz * N / M0 / M1 / P, PLL_AUDIO(1X) = 4X / 4
//   Constraints: 12 <= N, 7.5 <= N/M0/M1 <= 125, 180 MHz <= 24 MHz*N/M0/M1
//   <= 3 GHz. NOTE: there is no "M" field at 23:16 - mainline's
//   ccu-sun50i-h616.c models 21:16 as M and divides by 8 instead of by 4*P,
//   so its factor table is unusable here (it sets the I2S clock 15 % low).
//   Recommended for 48 kHz (PLL_AUDIO(1X) = 24.576 MHz):
//     PLL_AUDIO_CTRL_REG      = 0xa8010f01   (N 16, M0 2, M1 1, P 2,
//                                             OUT_EN, LOCK_EN, ENABLE)
//     PLL_AUDIO_PAT0_CTRL_REG = 0xe000c49b   (sigma-delta pattern that makes
//                                             the fractional 24.576 MHz)
//   The recommended pair is not exact: 24 MHz -> 24.576 MHz needs the factor
//   1.024 = 128/125, which N/M0/M1/P cannot express (125 = 5^3), so the
//   fraction comes from the sigma-delta pattern, whose average division ratio
//   is undocumented (that pair measures 24.74 MHz, +0.68 %).
//   Manual 3.3.2 (line "PLL_AUDIO"): set N/M1/M0/P with PLL_ENABLE = 0, set
//   PLL_SDM_ENABLE = 1, program PAT0, toggle LOCK_ENABLE 0 -> 1, wait for
//   LOCK (bit 28), then PLL_ENABLE = 1.
#define PLL_AUDIO_CTRL_REG	MEM(CCU_BASE + 0x78)
#define PLL_AUDIO_PAT0_CTRL_REG	MEM(CCU_BASE + 0x178)
// PLL_AUDIO_PAT1_CTRL_REG: 24 DITHER_EN, 20 FRAC_EN, 16:0 FRAC_IN. Unused
// here - the fraction is produced by PAT0's sigma-delta pattern.
#define PLL_AUDIO_PAT1_CTRL_REG	MEM(CCU_BASE + 0x17c)

// Field encoders for PLL_AUDIO_CTRL_REG (every field stores value - 1)
#define PLL_AUDIO_N(n)		(((n) - 1) << 8)
#define PLL_AUDIO_P(p)		(((p) - 1) << 16)
#define PLL_AUDIO_M0(m)		((m) - 1)
#define PLL_AUDIO_M1(m)		(((m) - 1) << 1)
#define PLL_AUDIO_ENABLE	BIT(31)
#define PLL_AUDIO_LOCK_ENABLE	BIT(29)
#define PLL_AUDIO_LOCK		BIT(28)
#define PLL_AUDIO_OUT_ENABLE	BIT(27)
#define PLL_AUDIO_SDM_ENABLE	BIT(24)

// PLL_AUDIO_PAT0_CTRL_REG: 31 SIG_DELT_PAT_EN, 30:29 SPR_FREQ_MODE
// (00 DC=0, 01 DC=1, 10 Triangular(1 bit), 11 Triangular(n bit)), 28:20
// WAVE_STEP, 19 SDM_CLK_SEL (1 if PLL_INPUT_DIV_M1 == 1), 18:17 FREQ
// (spread), 16:0 WAVE_BOT - the pattern's level, i.e. the fractional part
// of N in units of 1/2^17 (nominal).
#define PLL_AUDIO_PAT0_EN	BIT(31)
#define PLL_AUDIO_PAT0_TRIG_N	(3U << 29)
#define PLL_AUDIO_PAT0_BOT(x)	((x) & 0x1ffff)
#define PLL_AUDIO_PAT0_BOT_MAX	0x1ffff

// AUDIO_CODEC_1X/4X_CLK_REG: 31 SCLK_GATING, 25:24 CLK_SRC_SEL
// (00 PLL_AUDIO(1X), 01 PLL_AUDIO(2X), 10 PLL_AUDIO(4X), 11 PLL_AUDIO(hs)),
// 3:0 FACTOR_M (M = val + 1); SCLK = source / M.
// The codec DAC divides its module clock by 1024, so 48 kHz needs 49.152 MHz
// = PLL_AUDIO(2X) (0x81000000); the 1X source (manual 8.4.3.2) gives 24 kHz.
#define AUDIO_CODEC_1X_CLK_REG	MEM(CCU_BASE + 0xa50)
#define AUDIO_CODEC_4X_CLK_REG	MEM(CCU_BASE + 0xa54)
// AUDIO_CODEC_BGR_REG / AUDIO_HUB_BGR_REG: 16 RST (1 = de-assert),
// 0 GATING (1 = clock passes).
#define AUDIO_CODEC_BGR_REG	MEM(CCU_BASE + 0xa5c)
// AUDIO_HUB_CLK_REG: 31 SCLK_GATING, 25:24 CLK_SRC_SEL, 9:8 FACTOR_N
// (0/1/2/3 -> 1/2/4/8).
#define AUDIO_HUB_CLK_REG	MEM(CCU_BASE + 0xa60)
#define AUDIO_HUB_BGR_REG	MEM(CCU_BASE + 0xa6c)

// AHB1 clock (the working clock of HSTIMER and of the APB1 peripherals):
// manual 3.3.5.46, reset value 0 = OSC24M / M 1 / N 1.
//   25:24 CLK_SRC_SEL  00 OSC24M, 01 RTC_32K, 10 RC16M, 11 PLL_PERI0(1X)
//    9:8  FACTOR_N     00 1, 01 2, 10 4, 11 8
//    1:0  FACTOR_M     M = value + 1
// Boot loader setups differ here, so the users of the AHB1 clock have to
// read this register instead of hardcoding 24 MHz.
#define PSI_AHB1_AHB2_CFG_REG	MEM(CCU_BASE + 0x510)

// Gate register of the AHB1/AHB2 clock at 0x514, which the H616 user manual
// does not document: bit 0 = AHB1 and bit 5 = PIO ("1 = pass"). The PIO /
// UART / TWI / SPI / EMAC register files hang off AHB1, and a gated
// Allwinner block can stall the bus, so gpio_init() turns the gates on -
// enabling a clock is harmless.
#define PSI_AHB1_AHB2_GATING_REG MEM(CCU_BASE + 0x514)

// SD/MMC (SMHC) - manual 3.3.5.77..80
//   SMHCn_CLK_REG: bit31 SCLK_GATING, bits25:24 CLK_SRC_SEL (0 = OSC24M,
//   1 = PLL_PERI0(2X), 2 = PLL_PERI1(2X)), bits9:8 FACTOR_N (0/1/2/3 ->
//   div 1/2/4/8), bits3:0 FACTOR_M (M = value + 1); SCLK = src / M / N.
//   NOTE: the N field is at bits 17:16 on the H3, at bits 9:8 on the H616.
//   SMHC_BGR_REG: bit18/17/16 = SMHC2/1/0_RST (1 = de-assert),
//                 bit2/1/0 = SMHC2/1/0_GATING (1 = clock passes).
#define SMHC0_CLK_REG		MEM(CCU_BASE + 0x830)
#define SMHC1_CLK_REG		MEM(CCU_BASE + 0x834)
#define SMHC2_CLK_REG		MEM(CCU_BASE + 0x838)

#define SMHC_BGR_REG		MEM(CCU_BASE + 0x84c)
// Display clocks (H616), used by display.c.
//   HDMI0_CLK_REG: bit31 SCLK_GATING, 25:24 CLK_SRC_SEL (0 =
//     PLL_VIDEO0(1X), 1 = PLL_VIDEO0(4X), 2/3 = PLL_VIDEO2), 3:0 FACTOR_M
//     (M = value + 1). This is the TMDS character-rate clock
//     (PLL_VIDEO0(1X) / 2 = 148.5 MHz for 1080p60).
//   HDMI0_SLOW_CLK_REG: bit31 GATE, bit24 SRC (0 = OSC24M) - the "slow"
//     register/I2C clock of the HDMI controller.
//   HDMI_CEC_CLK_REG: bit31 GATE, bit30 PLL_PERI0(600M) GATE, 25:24 SRC,
//     9:8 FACTOR_N, 3:0 FACTOR_M.
//   HDMI_BGR_REG: bit17 SUB_RST, bit16 MAIN_RST, bit0 GATING.
//   HDMI_HDCP_CLK_REG (manual 3.3.5.116): bit31 GATE, 25:24 SRC
//     (00 = PLL_PERI0(1X), 01 = PLL_PERI1(1X)), 3:0 M (M = value + 1).
//   HDMI_HDCP_BGR_REG (manual 3.3.5.117): bit16 RST (1 = de-assert),
//     bit0 GATE. The HDMI TX has an HDCP block in its video path; its
//     clocks and reset are separate from HDMI_BGR_REG (the hdmi node of
//     sun50i-h616.dtsi lists CLK_HDCP/CLK_BUS_HDCP and RST_BUS_HDCP).
//   DISPLAY_IF_TOP_BGR_REG ("display_top"): bit16 RST, bit0 GATE. Gates the
//     HDMI_TX / TCON_TV / DE interface logic; must be enabled before any of
//     them is accessed.
//   TCON_TV0/1_CLK_REG (manual 7.1): bit31 GATE, 26:24 CLK_SRC_SEL (0 =
//     PLL_VIDEO0(1X), 1 = PLL_VIDEO0(4X), 2/3 = PLL_VIDEO1), 9:8 FACTOR_N
//     (0/1/2/3 -> 1/2/4/8), 3:0 FACTOR_M (M = value + 1) -> pixel clock.
//   TCON_TV_BGR_REG: bit17 TV1_RST, bit16 TV0_RST, bit1 TV1_GATE,
//     bit0 TV0_GATE.
//   PLL_VIDEO0_CTRL_REG / PLL_DE_CTRL_REG (manual 5.1.2.6 / 5.1.2.8):
//     bit31 EN, bit29 LOCK_EN, bit28 LOCK, bit27 OUT_EN, 15:8 N (N+1),
//     4:0 M1 (M1+1), PLL_DE additionally M0 (M0+1) in 19:16;
//     f(4X) = 24 MHz * (N+1) / M1 / M0, f(1X) = f(4X) / 4. The documented
//     enable sequence is 0 -> EN -> EN|LOCK_EN -> EN|LOCK_EN|OUT_EN with a
//     short delay (0x80006202 = 1188/297 MHz, 0x80001800 = 624 MHz).
//   DE_CLK_REG: bit31 GATE, bit24 SRC (0 = PLL_DE, 1 = PLL_PERI0(2X)),
//     3:0 M; DE_BGR_REG: bit16 RST, bit0 GATE. The per-mixer gates are in
//     the DE block itself (DE_SCLK_GATE & friends in display.h).


#define HDMI0_CLK_REG		MEM(CCU_BASE + 0xb00)
#define HDMI0_SLOW_CLK_REG	MEM(CCU_BASE + 0xb04)
#define HDMI_CEC_CLK_REG	MEM(CCU_BASE + 0xb10)
#define HDMI_BGR_REG		MEM(CCU_BASE + 0xb1c)

#define HDMI_HDCP_CLK_REG	MEM(CCU_BASE + 0xc40)
#define HDMI_HDCP_BGR_REG	MEM(CCU_BASE + 0xc4c)

#define DISPLAY_IF_TOP_BGR_REG	MEM(CCU_BASE + 0xb5c)

#define TCON_TV0_CLK_REG	MEM(CCU_BASE + 0xb80)
#define TCON_TV1_CLK_REG	MEM(CCU_BASE + 0xb84)
#define TCON_TV_BGR_REG		MEM(CCU_BASE + 0xb9c)

#define PLL_VIDEO0_CTRL_REG	MEM(CCU_BASE + 0x040)
#define PLL_VIDEO1_CTRL_REG	MEM(CCU_BASE + 0x048)
#define PLL_DE_CTRL_REG		MEM(CCU_BASE + 0x060)

// TVE (TV encoder) clocks, manual 3.3.5.114/115. TVE0_CLK_REG has the same
// source/N/M layout as TCON_TV0/1_CLK_REG; TVE_BGR_REG gates TVE0 (bit 1) and
// the TVE_TOP block (bit 0) and resets each (bits 17/16). The TVE runs at
// 216 MHz (manual Table 7-4), so TVE0 is clocked from PLL_VIDEO1(4X).
#define TVE0_CLK_REG		MEM(CCU_BASE + 0xbb0)
#define TVE_BGR_REG		MEM(CCU_BASE + 0xbbc)

#define DE_CLK_REG		MEM(CCU_BASE + 0x600)
#define DE_BGR_REG		MEM(CCU_BASE + 0x60c)

// USB host controller clocks and resets (manual 3.3.5). Unlike the H3, every
// host port has its own clock register and the PHY reset is part of it:
//   USBn_CLK_REG (n = 0..3; n = 0 is the OTG port): bit31 SCLK_GATING_OHCIn
//     (12 MHz OHCI function clock, parent osc12M = OSC24M/2), bit30
//     USBPHYn_RST (1 = de-assert), bit29 SCLK_GATING_USBPHY (osc24M),
//     bits 25:24 OHCI_12M_SRC_SEL (0 = 12 MHz divided from the 48 MHz PHY
//     clock).
//   USB_BGR_REG: gates bit0..3 USBOHCI0..3, bit4..7 USBEHCI0..3, bit8 OTG;
//     resets bit16..19 USBOHCI0..3, bit20..23 USBEHCI0..3, bit24 OTG.
// The gate has to be opened and the reset de-asserted before any register
// of the module is read (a gated block stalls the AHB).
#define USB0_CLK_REG		MEM(CCU_BASE + 0xa70)
#define USB1_CLK_REG		MEM(CCU_BASE + 0xa74)
#define USB2_CLK_REG		MEM(CCU_BASE + 0xa78)
#define USB3_CLK_REG		MEM(CCU_BASE + 0xa7c)
#define USB_BGR_REG		MEM(CCU_BASE + 0xa8c)
// Same register, indexed: USBn_CLK_REG(n) with n = 1..3 is the register of
// host port n (n = 0 is the OTG port).
#define USBn_CLK_REG(n)		MEM(CCU_BASE + 0xa70 + (n) * 4)

// The watchdog lives in the "Timer" module, not in the CCU.
// Module register offsets from the manual 3.6.6.9 .. 3.6.6.13; the DTS node
// of mainline (linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi,
// watchdog@30090a0, reg = <0x030090a0 0x20>) covers the same three control
// registers as 0x10/0x14/0x18, i.e. the sun6i-a31 layout, which is what its
// fallback compatible "allwinner,sun6i-a31-wdt" binds in
// linux-6.1.55/drivers/watchdog/sunxi_wdt.c (sun6i_wdt_reg: ctrl 0x10,
// cfg 0x14, mode 0x18, wdt_key_val = 0).
#define WDOG_BASE		0x03009000
#define WDOG_IRQ_EN_REG		MEM(WDOG_BASE + 0xa0)
#define WDOG_IRQ_STA_REG	MEM(WDOG_BASE + 0xa4)
#define WDOG_CTRL_REG		MEM(WDOG_BASE + 0xb0)
#define WDOG_CFG_REG		MEM(WDOG_BASE + 0xb4)
#define WDOG_MODE_REG		MEM(WDOG_BASE + 0xb8)
// manual 3.6.6.11: bits 12:1 of CTRL are a key field, "It should be written
// to 0xA57. Writing any other value in this field aborts the write
// operation.", bit0 = WDOG_RESTART (R/W1S). Same constants in
// u-boot/arch/arm/include/asm/arch-sunxi/watchdog.h (WDT_CTRL_KEY,
// WDT_CTRL_RESTART), used by mach-sunxi/board.c reset_cpu().
#define WDOG_CTRL_KEY		(0x0a57u << 1)
#define WDOG_CTRL_RESTART	BIT(0)
// manual 3.6.6.13: MODE bits 7:4 = WDOG_INTV_VALUE, clock OSC24M/750 =
// 32 kHz: 0 = 16000 cycles (0.5 s), 1 = 1 s, ... 0xb = 512000 cycles (16 s);
// bit0 = WDOG_EN, documented as R/W1S ("0: No effect"). Mainline still writes
// plain 0 to clear it (sunxi_wdt_stop(), called from sunxi_wdt_probe()), so
// clearing is attempted that way and a read-back tells whether it worked.
#define WDOG_MODE_EN		BIT(0)
#define WDOG_MODE_INTV_SHIFT	4
#define WDOG_MODE_INTV(v)	((uint32_t)(v) << WDOG_MODE_INTV_SHIFT)
#define WDOG_INTV_0_5S		0
#define WDOG_INTV_16S		0xb
// manual 3.6.6.12: CFG bits 1:0, default 1 = "To whole system" (a timeout
// resets the SoC), 2 = interrupt only.
#define WDOG_CFG_TO_WHOLE_SYSTEM 1
#define WDOG_CFG_IRQ_ONLY	2

#else
#error unknown platform
#endif

#ifdef __cplusplus
}
#endif
