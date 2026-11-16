#ifndef __H616_SPL_CCU_H__
#define __H616_SPL_CCU_H__

#ifdef AWBM_PLATFORM_h616
// ---------------------------------------------------------------------------
// ccu.h for the first stage: the same registers as plain *addresses*.
//
// ccu.h spells every H616 register as util.h's MEM():
//
//   util.h:  #define MEM(a) (*(volatile uint32_t *)(a))
//
// i.e. as an lvalue, the form the app-side files use when they write a
// register directly ("HSTIMER_BGR_REG |= BIT(16);").
//
// The SPL never writes a register directly. It drives them through the
// accessors of h616_spl.h (rd32(), wr32()) and through the read-modify-write
// helpers h616_spl.c and h616_dram.c define on top of those
// (setbits_le32(), clrbits_le32(), clrsetbits_le32()), and all of those take
// an *address* and dereference it themselves:
//
//   wr32(addr, v)  ==  (*(volatile uint32_t *)(addr)) = (v)
//
// Feeding a ccu.h macro to them therefore dereferences the *register value*
// and uses that as an address. Reads come from an arbitrary address and
// writes go to it: a device register whose reset value is not a valid,
// writable address takes a data abort on the first access (this is exactly
// how setup_clocks() died at "setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(1))":
// 0x07010310 reads back as a value that is not a writable address), and where
// the bus tolerates it, the write silently lands in DRAM or in an unrelated
// block instead of in the CCU register that had to be programmed.
//
// The convention of the SPL is the plain-address one - h616_dram.c, the
// u-boot port, has always defined its offsets that way
// ("#define PRCM_RES_CAL_CTRL_REG (H616_PRCM_BASE + 0x310)"), which is why
// the same accessors work there. This header keeps the whole register set at
// that convention: it includes ccu.h and redefines its register macros as the
// addresses they name, so the SPL's use sites read as
// "wr32(CCU_H616_AHB3_CFG_REG, ...)" and perform a single dereference.
//
// Scope: this file is included by h616_spl.c, h616_spl_sys.c and h616_dram.c
// only - all three are AWBM_PLATFORM_h616 files - so the lvalue spelling of
// ccu.h stays exactly as it is for every app-side user (system.c, uart.c,
// dma.c, ports.c, display.c, audio_*.c, usb.c, emac_h616.c, ...) and for the
// H3 half of ccu.h.
//
// Keep the list complete: every register macro of the h616 section of ccu.h
// has an address spelling here, so a new SPL use site cannot silently fall
// back into the MEM() form. Offsets and comments live in ccu.h; the offsets
// are repeated here, so a change to ccu.h has to be mirrored.
// ---------------------------------------------------------------------------

#include "ccu.h"

// ---- CCU (CCU_BASE = 0x03001000 on the H616) ----

// PLL control registers.
#undef CCU_H616_PLL_CPUX_CTRL_REG
#define CCU_H616_PLL_CPUX_CTRL_REG (CCU_BASE + 0x000)
#undef CCU_H616_PLL_DDR0_CTRL_REG
#define CCU_H616_PLL_DDR0_CTRL_REG (CCU_BASE + 0x010)
#undef CCU_H616_PLL_PERIPH0_CTRL_REG
#define CCU_H616_PLL_PERIPH0_CTRL_REG (CCU_BASE + 0x020)
#undef PLL_VIDEO0_CTRL_REG
#define PLL_VIDEO0_CTRL_REG (CCU_BASE + 0x040)
#undef PLL_DE_CTRL_REG
#define PLL_DE_CTRL_REG (CCU_BASE + 0x060)
#undef PLL_AUDIO_CTRL_REG
#define PLL_AUDIO_CTRL_REG (CCU_BASE + 0x078)
#undef PLL_AUDIO_PAT0_CTRL_REG
#define PLL_AUDIO_PAT0_CTRL_REG (CCU_BASE + 0x178)

// Bus clocks and their gates.
#undef CCU_H616_CPU_AXI_CFG_REG
#define CCU_H616_CPU_AXI_CFG_REG (CCU_BASE + 0x500)
#undef PSI_AHB1_AHB2_CFG_REG
#define PSI_AHB1_AHB2_CFG_REG (CCU_BASE + 0x510)
#undef PSI_AHB1_AHB2_GATING_REG
#define PSI_AHB1_AHB2_GATING_REG (CCU_BASE + 0x514)
#undef CCU_H616_AHB3_CFG_REG
#define CCU_H616_AHB3_CFG_REG (CCU_BASE + 0x51c)
#undef CCU_H616_APB1_CFG_REG
#define CCU_H616_APB1_CFG_REG (CCU_BASE + 0x520)
#undef CCU_H616_APB2_CFG_REG
#define CCU_H616_APB2_CFG_REG (CCU_BASE + 0x524)
#undef MBUS_CFG_REG
#define MBUS_CFG_REG (CCU_BASE + 0x540)
// ... and the register that names it in the SPL (ccu.h defines it as
// MBUS_CFG_REG, so it follows the redefinition above; spelled out to keep
// the SPL's set complete).
#undef CCU_H616_MBUS_CFG_REG
#define CCU_H616_MBUS_CFG_REG (CCU_BASE + 0x540)

// Display, DE and TCON clocks.
#undef DE_CLK_REG
#define DE_CLK_REG (CCU_BASE + 0x600)
#undef DE_BGR_REG
#define DE_BGR_REG (CCU_BASE + 0x60c)
#undef HDMI0_CLK_REG
#define HDMI0_CLK_REG (CCU_BASE + 0xb00)
#undef HDMI0_SLOW_CLK_REG
#define HDMI0_SLOW_CLK_REG (CCU_BASE + 0xb04)
#undef HDMI_CEC_CLK_REG
#define HDMI_CEC_CLK_REG (CCU_BASE + 0xb10)
#undef HDMI_BGR_REG
#define HDMI_BGR_REG (CCU_BASE + 0xb1c)
#undef DISPLAY_IF_TOP_BGR_REG
#define DISPLAY_IF_TOP_BGR_REG (CCU_BASE + 0xb5c)
#undef TCON_TV0_CLK_REG
#define TCON_TV0_CLK_REG (CCU_BASE + 0xb80)
#undef TCON_TV1_CLK_REG
#define TCON_TV1_CLK_REG (CCU_BASE + 0xb84)
#undef TCON_TV_BGR_REG
#define TCON_TV_BGR_REG (CCU_BASE + 0xb9c)

// DMA, HSTIMER and the UART gate/reset registers.
#undef DMA_BGR_REG
#define DMA_BGR_REG (CCU_BASE + 0x70c)
#undef HSTIMER_BGR_REG
#define HSTIMER_BGR_REG (CCU_BASE + 0x73c)
#undef UART_BGR_REG
#define UART_BGR_REG (CCU_BASE + 0x90c)

// DRAM clocks and the MBUS master gate.
#undef CCU_H616_DRAM_CLK_REG
#define CCU_H616_DRAM_CLK_REG (CCU_BASE + 0x800)
#undef MBUS_MAT_CLK_GATING_REG
#define MBUS_MAT_CLK_GATING_REG (CCU_BASE + 0x804)
#undef CCU_H616_DRAM_BGR_REG
#define CCU_H616_DRAM_BGR_REG (CCU_BASE + 0x80c)

// SD/MMC (the SPL's boot device).
#undef SMHC0_CLK_REG
#define SMHC0_CLK_REG (CCU_BASE + 0x830)
#undef SMHC1_CLK_REG
#define SMHC1_CLK_REG (CCU_BASE + 0x834)
#undef SMHC2_CLK_REG
#define SMHC2_CLK_REG (CCU_BASE + 0x838)
#undef SMHC_BGR_REG
#define SMHC_BGR_REG (CCU_BASE + 0x84c)

// Audio.
#undef AUDIO_CODEC_1X_CLK_REG
#define AUDIO_CODEC_1X_CLK_REG (CCU_BASE + 0xa50)
#undef AUDIO_CODEC_4X_CLK_REG
#define AUDIO_CODEC_4X_CLK_REG (CCU_BASE + 0xa54)
#undef AUDIO_CODEC_BGR_REG
#define AUDIO_CODEC_BGR_REG (CCU_BASE + 0xa5c)
#undef AUDIO_HUB_CLK_REG
#define AUDIO_HUB_CLK_REG (CCU_BASE + 0xa60)
#undef AUDIO_HUB_BGR_REG
#define AUDIO_HUB_BGR_REG (CCU_BASE + 0xa6c)

// USB.
#undef USB0_CLK_REG
#define USB0_CLK_REG (CCU_BASE + 0xa70)
#undef USB1_CLK_REG
#define USB1_CLK_REG (CCU_BASE + 0xa74)
#undef USB2_CLK_REG
#define USB2_CLK_REG (CCU_BASE + 0xa78)
#undef USB3_CLK_REG
#define USB3_CLK_REG (CCU_BASE + 0xa7c)
#undef USBn_CLK_REG
#define USBn_CLK_REG(n) (CCU_BASE + 0xa70 + (n) * 4)
#undef USB_BGR_REG
#define USB_BGR_REG (CCU_BASE + 0xa8c)

// ---- The watchdog, in the "Timer" module at WDOG_BASE (0x03009000) ----
// spl_wdt_probe() / spl_wdt_feed() in h616_spl_sys.c read and program these.

#undef WDOG_IRQ_EN_REG
#define WDOG_IRQ_EN_REG (WDOG_BASE + 0xa0)
#undef WDOG_IRQ_STA_REG
#define WDOG_IRQ_STA_REG (WDOG_BASE + 0xa4)
#undef WDOG_CTRL_REG
#define WDOG_CTRL_REG (WDOG_BASE + 0xb0)
#undef WDOG_CFG_REG
#define WDOG_CFG_REG (WDOG_BASE + 0xb4)
#undef WDOG_MODE_REG
#define WDOG_MODE_REG (WDOG_BASE + 0xb8)

#endif // AWBM_PLATFORM_h616

#endif // __H616_SPL_CCU_H__
