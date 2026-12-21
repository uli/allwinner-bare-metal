#ifndef __H616_DRAM_H__
#define __H616_DRAM_H__

#ifdef __cplusplus
extern "C" {
#endif

// DRAM controller bring-up for the H616 SPL: the BROM is AArch32 and does no
// DRAM init, so the first stage it loads has to program the DRAM controller
// itself.
//
// Port of u-boot's dram_sun50i_h616.c, dram_dw_helpers.c, dram_helpers.c,
// dram_timings/h616_ddr3_1333.c, dram_timings/h616_lpddr3.c,
// dram_timings/h616_lpddr4_2133.c and
// asm/arch-sunxi/dram_sun50i_h616.h (GPL-2.0+, (C) 2015 Hans de Goede,
// (C) 2017-2020 Jernej Skrabec), reduced to DDR3, LPDDR3 and LPDDR4, the only
// types the boards here carry.
//
// The DRAM controller/MBUS/PHY registers (0x047f_xxxx / 0x048x_xxxx) are
// behind the MBUS clock and the "DRAM mod reset", which mctl_sys_init()
// enables in that order; touching them earlier stalls the bus.
//
// The three memory types differ in controller setup, PHY delay maps, PHY init
// sequence and MR registers; the path is picked at compile time by the
// AWBM_H616_DRAM_LPDDR3 / _LPDDR4 knobs (both 0 = DDR3).

#ifdef AWBM_PLATFORM_h616

#include <stdint.h>
// The AWBM_H616_DRAM_* knobs are per-board settings, so board.h has to be
// included here. This header is C-only, the board files' assembly-safety
// rules apply unchanged.
#include "board.h"

// Module base addresses - u-boot arch/arm/include/asm/arch-sunxi/cpu_sun50i_h6.h.
#define H616_CCM_BASE 0x03001000 // CCU (manual 3.3.4)
#define H616_PRCM_BASE 0x07010000 // R_PRCM (manual 3.15/32)
#define H616_DRAM_COM_BASE 0x047fa000 // MBUS / DRAM common
#define H616_DRAM_CTL0_BASE 0x047fb000 // DRAM controller 0
#define H616_DRAM_PHY0_BASE 0x04800000 // DRAM PHY 0
#define H616_DRAM_BASE 0x40000000 // SDRAM base

// Memory type of the board, selected by the AWBM_H616_DRAM_LPDDR3 /
// _LPDDR4 knobs below (both 0 = DDR3, the built-in default). All type-dependent
// code (controller setup, PHY delay maps, PHY init and MR registers, CA bit
// delay, timing set) is selected on them. Exactly one of the two must be 1 on
// a board that is not DDR3; naming both leaves the LPDDR4 path in charge.
#ifndef AWBM_H616_DRAM_LPDDR4
#define AWBM_H616_DRAM_LPDDR4 0
#endif
#ifndef AWBM_H616_DRAM_LPDDR3
#define AWBM_H616_DRAM_LPDDR3 0
#endif

// DDR3-1333 boot0 parameters; the defaults are u-boot's orangepi_zero2
// defconfig, and a board file overrides the words its wiring needs.
//
// The LPDDR3 and LPDDR4 paths have NO defaults on purpose: TPR0/TPR2 = 0 is a
// legal setting of both that an "#ifndef" default cannot tell apart from a
// forgotten knob, so a missing word has to be a compile error.
#if !AWBM_H616_DRAM_LPDDR4 && !AWBM_H616_DRAM_LPDDR3
#ifndef AWBM_H616_DRAM_CLK
#define AWBM_H616_DRAM_CLK 720 // DRAM clock in MHz (PLL5 = 2x this)
#endif
#ifndef AWBM_H616_DRAM_DX_ODT
#define AWBM_H616_DRAM_DX_ODT 0x08080808
#endif
#ifndef AWBM_H616_DRAM_DX_DRI
#define AWBM_H616_DRAM_DX_DRI 0x0e0e0e0e
#endif
#ifndef AWBM_H616_DRAM_CA_DRI
#define AWBM_H616_DRAM_CA_DRI 0x0e0e
#endif
#ifndef AWBM_H616_DRAM_ODT_EN
#define AWBM_H616_DRAM_ODT_EN 0x1
#endif
#ifndef AWBM_H616_DRAM_TPR0
#define AWBM_H616_DRAM_TPR0 0x0
#endif
#ifndef AWBM_H616_DRAM_TPR2
#define AWBM_H616_DRAM_TPR2 0x0
#endif
#ifndef AWBM_H616_DRAM_TPR6
#define AWBM_H616_DRAM_TPR6 0x33808080
#endif
#ifndef AWBM_H616_DRAM_TPR10
// TPR10: TPR10_CA_BIT_DELAY | TPR10_DX_BIT_DELAY0 | TPR10_DX_BIT_DELAY1 |
// TPR10_WRITE_LEVELING | TPR10_READ_CALIBRATION | TPR10_READ_TRAINING |
// TPR10_WRITE_TRAINING = 0xf83000 plus the CA delay fields.
#define AWBM_H616_DRAM_TPR10 0xf83438
#endif
#ifndef AWBM_H616_DRAM_TPR11
#define AWBM_H616_DRAM_TPR11 0x0
#endif
#ifndef AWBM_H616_DRAM_TPR12
#define AWBM_H616_DRAM_TPR12 0x0
#endif
#endif // !AWBM_H616_DRAM_LPDDR4 && !AWBM_H616_DRAM_LPDDR3

// The same eleven words drive the LPDDR3 and LPDDR4 paths; on those the board
// file names every one (no defaults, see above). There TPR10's bit 30
// (TPR10_ALT_FIELD_ENCODING) selects the wider encoding of the DX bit-delay
// fields, and the LPDDR4 CA bit delay goes to PHY register 0x788 instead of
// 0x780. A board may leave out the training bits its boot0 does not run.

// Largest DRAM size the SPL accepts; the H616 maps 4 GB of DRAM space.
#ifndef AWBM_H616_DRAM_MAX_SIZE
#define AWBM_H616_DRAM_MAX_SIZE 0x40000000u
#endif

// Bring up the DRAM controller. Returns the detected size in bytes, 0 if the
// DRAM is unusable; the geometry is in h616_dram_get_config().
uint32_t h616_dram_init(void);

// The configuration detected by h616_dram_init().
struct h616_dram_config {
  uint8_t cols;           // column address bits
  uint8_t rows;           // row address bits
  uint8_t ranks;          // 1 or 2
  uint8_t bus_full_width; // 1 = 32 bit bus, 0 = 16 bit
};

const struct h616_dram_config *h616_dram_get_config(void);

#endif // AWBM_PLATFORM_h616

#ifdef __cplusplus
}
#endif

#endif // __H616_DRAM_H__

