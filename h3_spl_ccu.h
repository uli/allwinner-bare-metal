// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#ifndef __H3_SPL_CCU_H__
#define __H3_SPL_CCU_H__

#ifdef AWBM_PLATFORM_h3
// ---------------------------------------------------------------------------
// The h3 register macros of ccu.h redefined as plain *addresses*, which is
// the SPL convention: its accessors (rd32(), wr32(), setbits_le32(), ...)
// take an address and dereference it themselves. Handing them a ccu.h macro,
// which is a MEM() lvalue, makes them dereference the register *value*: a
// data abort on the first write, or a write that lands in DRAM.
//
// Offsets are duplicated from ccu.h, so a change there has to be mirrored
// here. Included by h3_spl.c, h3_spl_sys.c and h3_dram.c only; ccu.h keeps
// its lvalue spelling for the app side and for the other SPL translation
// units (ports.c, fatfs/mmc_sunxi.c), which are compiled separately and use
// the lvalues as lvalues.
//
// The three registers the SPL needs that ccu.h does not name (MDFS, and the
// two PRCM security / pad-hold cells) are defined here as plain addresses.
// ---------------------------------------------------------------------------

#include "ccu.h"

// ---- CCU (CCU_BASE = 0x01C20000 on the H3) ----

// PLL control registers (clock_set_pll1 / clock_set_pll5 / clock_init_safe).
#undef PLL_CPUX_CTRL
#define PLL_CPUX_CTRL (CCU_BASE + 0x000)
#undef PLL_DDR_CTRL
#define PLL_DDR_CTRL (CCU_BASE + 0x020)
#undef PLL_PERIPH0_CTRL
#define PLL_PERIPH0_CTRL (CCU_BASE + 0x028)

// Bus clocks, their gates and resets.
#undef CPUX_AXI_CFG
#define CPUX_AXI_CFG (CCU_BASE + 0x050)
#undef AHB1_APB1_CFG
#define AHB1_APB1_CFG (CCU_BASE + 0x054)
#undef APB2_CFG
#define APB2_CFG (CCU_BASE + 0x058)
#undef AHB2_CFG // u-boot's axi_gate: the DRAM AXI clock gate
#define AHB2_CFG (CCU_BASE + 0x05C)
#undef BUS_CLK_GATING0
#define BUS_CLK_GATING0 (CCU_BASE + 0x060)
#undef BUS_CLK_GATING3 // u-boot's apb2_gate: the console UART clock gate
#define BUS_CLK_GATING3 (CCU_BASE + 0x06C)
#undef BUS_SOFT_RST0
#define BUS_SOFT_RST0 (CCU_BASE + 0x2C0)
#undef BUS_SOFT_RST4 // u-boot's apb2_reset_cfg: the console UART reset
#define BUS_SOFT_RST4 (CCU_BASE + 0x2D8)
#undef CCU_SEC_SWITCH
#define CCU_SEC_SWITCH (CCU_BASE + 0x2F0)

// DRAM and MBUS clocks.
#undef DRAM_CFG
#define DRAM_CFG (CCU_BASE + 0x0F4)
#undef MBUS_RST
#define MBUS_RST (CCU_BASE + 0x0FC)
#undef MBUS_CLK
#define MBUS_CLK (CCU_BASE + 0x15C)
#undef PLL_DDR_TUN
#define PLL_DDR_TUN (CCU_BASE + 0x260)
// MDFS (the DRAM self-refresh / frequency-scaling clock), ccu.h does not name
// it; u-boot's mdfs_clk_cfg at 0x0f0.
#define MDFS_CLK_CFG (CCU_BASE + 0x0F0)

// ---- PRCM (R_PRCM_BASE = 0x01F01400 on the H3) ----
// ccu.h names only APB0_CLK_GATING; the two cells below are the SPL's.
#define PRCM_VDD_SYS_PWROFF (R_PRCM_BASE + 0x110)
#define PRCM_SEC_SWITCH (R_PRCM_BASE + 0x1D0)

#endif // AWBM_PLATFORM_h3

#endif // __H3_SPL_CCU_H__
