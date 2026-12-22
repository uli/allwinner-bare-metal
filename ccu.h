#ifdef __cplusplus
extern "C" {
#endif

#include "util.h"

#ifdef AWBM_PLATFORM_h3

// The CCU registers base address.
#define CCU_BASE 0x01C20000

// Structure of CCU registers.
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
// CCU register file (mainline Linux has a "mbus@3001000" node in
// arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi that covers 0x03001000 +
// 0x800, and the clock gates below in drivers/clk/sunxi-ng/
// ccu-sun50i-h616.c).
//   MBUS_CFG_REG (manual 3.3.5.50, reset value 0xC000_0000): bit31
//     CLK_GATING (1 = clock on), bit30 MBUS_RST (1 = de-asserted),
//     bits25:24 CLK_SRC_SEL (0 = OSC24M, 1 = PLL_PERI0(2X), 2 = PLL_DDR0,
//     3 = PLL_DDR1), bits2:0 FACTOR_M (M = value + 1); MBUS CLK = source/M.
//   MBUS_MAT_CLK_GATING_REG (manual 3.3.5.72, reset value 0 = the MBUS
//     clock of *every* master is masked!): bit10 G2D, bit5 NAND0, bit3 TS0,
//     bit2 CE, bit1 VE, bit0 DMA (1 = "pass"). A master whose bit is 0
//     cannot access the DRAM through the MBUS: e.g. a DMA transfer started
//     with bit0 = 0 is started but never completes. Linux' DMA driver
//     (drivers/dma/sun6i-dma.c) therefore enables CLK_MBUS_DMA, which is
//     exactly this gate at 0x804 bit0 ("mbus-dma").
#define MBUS_CFG_REG			MEM(CCU_BASE + 0x540)
#define MBUS_MAT_CLK_GATING_REG		MEM(CCU_BASE + 0x804)

// Audio - manual 3.3.5.12 (PLL_AUDIO), 3.3.5.31 (PLL_AUDIO_PAT0),
// 3.3.5.95..99 (codec / hub clocks and resets). All offsets are from CCU_BASE
// (0x03001000).
//
// PLL_AUDIO_CTRL_REG:
//   31 PLL_ENABLE, 29 LOCK_ENABLE, 28 LOCK (R, valid with bit29 = 1),
//   27 PLL_OUTPUT_ENABLE, 24 PLL_SDM_ENABLE (spread spectrum / fractional),
//   21:16 PLL_POST_DIV_P (P = val + 1), 15:8 PLL_FACTOR_N (N = val + 1),
//    1 PLL_INPUT_DIV_M1 (M1 = val + 1), 0 PLL_OUTPUT_DIV_M0 (M0 = val + 1)
//   PLL_AUDIO(1X) = 24 MHz * N / M0 / M1 / P / 4
//   Recommended for 48 kHz (PLL_AUDIO(1X) = 24.576 MHz):
//     PLL_AUDIO_CTRL_REG      = 0xa8010f01   (N 16, M0 2, M1 1, P 2,
//                                             OUT_EN, LOCK_EN, ENABLE)
//     PLL_AUDIO_PAT0_CTRL_REG = 0xe000c49b   (sigma-delta pattern that makes
//                                             the fractional 24.576 MHz)
//   Manual 3.3.2 (line "PLL_AUDIO"): set N/M1/M0/P, set PLL_SDM_ENABLE = 1,
//   program PAT0, toggle LOCK_ENABLE 0 -> 1, wait for LOCK (bit 28), then
//   PLL_ENABLE = 1.
#define PLL_AUDIO_CTRL_REG	MEM(CCU_BASE + 0x78)
#define PLL_AUDIO_PAT0_CTRL_REG	MEM(CCU_BASE + 0x178)

// AUDIO_CODEC_1X/4X_CLK_REG: 31 SCLK_GATING, 25:24 CLK_SRC_SEL
// (00 PLL_AUDIO(1X), 01 PLL_AUDIO(2X), 10 PLL_AUDIO(4X), 11 PLL_AUDIO(hs)),
// 3:0 FACTOR_M (M = val + 1); SCLK = source / M.
// The codec digital part is clocked by PLL_AUDIO(1X) (manual 8.4.3.2), so
// 0x80000000 = 24.576 MHz = 512 * 48 kHz.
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
// Boot loader / kernel setups differ here (24 MHz at reset, PLL_PERI0(1X)
// with dividers in many U-Boot / Linux configurations), so the users of the
// AHB1 clock have to read this register instead of hardcoding 24 MHz.
#define PSI_AHB1_AHB2_CFG_REG	MEM(CCU_BASE + 0x510)

// Gate register belonging to the AHB1/AHB2 clock: 0x514, which
// H616_User_Manual_V1.0 does not document; mainline Linux
// (drivers/clk/sunxi-ng/ccu-sun50i-616.c,
// SUN50I_616_PSI_AHB1_AHB2_GATING_REG) uses it with bit 0 = AHB1 and
// bit 5 = PIO ("1 = pass"). The PIO / UART / TWI / SPI / EMAC register
// files hang off AHB1, and a gated Allwinner block can stall the bus, so
// gpio_init() turns the gates on - enabling a clock is harmless.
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
//     f(4X) = 24 MHz * (N+1) / M1 / M0, f(1X) = f(4X) / 4. The vendor
//     enable sequence is 0 -> EN -> EN|LOCK_EN -> EN|LOCK_EN|OUT_EN with a
//     short delay (0x80006202 = 1188/297 MHz, 0x80001800 = 624 MHz).
//   DE_CLK_REG: bit31 GATE, bit24 SRC (0 = PLL_DE, 1 = PLL_PERI0(2X)),
//     3:0 M; DE_BGR_REG: bit16 RST, bit0 GATE. The per-mixer gates are in
//     the DE block itself (DE_SCLK_GATE & friends in display.h).


#define HDMI0_CLK_REG		MEM(CCU_BASE + 0xb00)
#define HDMI0_SLOW_CLK_REG	MEM(CCU_BASE + 0xb04)
#define HDMI_CEC_CLK_REG	MEM(CCU_BASE + 0xb10)
#define HDMI_BGR_REG		MEM(CCU_BASE + 0xb1c)

#define DISPLAY_IF_TOP_BGR_REG	MEM(CCU_BASE + 0xb5c)

#define TCON_TV0_CLK_REG	MEM(CCU_BASE + 0xb80)
#define TCON_TV1_CLK_REG	MEM(CCU_BASE + 0xb84)
#define TCON_TV_BGR_REG		MEM(CCU_BASE + 0xb9c)

#define PLL_VIDEO0_CTRL_REG	MEM(CCU_BASE + 0x040)
#define PLL_DE_CTRL_REG		MEM(CCU_BASE + 0x060)

#define DE_CLK_REG		MEM(CCU_BASE + 0x600)
#define DE_BGR_REG		MEM(CCU_BASE + 0x60c)

// USB host controller clocks and resets (manual 3.3.5, and mainline's
// ccu-sun50i-h616.c). Unlike the H3, every host port has its own clock
// register and the PHY reset is part of it:
//   USBn_CLK_REG (n = 0..3; n = 0 is the OTG port): bit31 SCLK_GATING_OHCIn
//     (12 MHz OHCI function clock, parent osc12M = OSC24M/2), bit30
//     USBPHYn_RST (1 = de-assert), bit29 SCLK_GATING_USBPHY (osc24M),
//     bits 25:24 OHCI_12M_SRC_SEL - mainline forces these to 0 at probe
//     ("12M divided from 48M"), so do the same here.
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
#define WDOG_BASE		0x03009000
#define WDOG_CFG_REG		MEM(WDOG_BASE + 0xb4)
#define WDOG_MODE_REG		MEM(WDOG_BASE + 0xb8)

#else
#error unknown platform
#endif

#ifdef __cplusplus
}
#endif
