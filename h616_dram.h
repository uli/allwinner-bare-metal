#ifndef __H616_DRAM_H__
#define __H616_DRAM_H__

#ifdef __cplusplus
extern "C" {
#endif

// DRAM controller bring-up for the Allwinner H616, for the SD-card SPL
// (h616_spl*.S/.c). This is what replaces the u-boot/ATF stages: the H616
// BROM is AArch32 and does no DRAM bring-up at all, so the first stage
// loaded by the BROM must program the DRAM controller itself before
// anything can be placed in DRAM.
//
// The register layouts, constants and the init sequence are a port of
// u-boot (arch/arm/mach-sunxi/dram_sun50i_h616.c, dram_dw_helpers.c,
// dram_helpers.c, dram_timings/h616_ddr3_1333.c and
// asm/arch-sunxi/dram_sun50i_h616.h), GPL-2.0+,
// (C) 2015 Hans de Goede, (C) 2017-2020 Jernej Skrabec, reduced to the
// two memory types the boards of this tree carry: DDR3 (the DDR3-1333
// boot0 timing set of dram_timings/h616_ddr3_1333.c, the OrangePi Zero2
// and the X96Q) and LPDDR4 (the LPDDR4-2133 timing set of
// dram_timings/h616_lpddr4_2133.c, the OrangePi Zero 2W and Zero 3).
// u-boot's LPDDR3 and DDR4 paths are dropped.
//
// H616 specifics worth knowing:
//  - The DRAM controller/MBUS/PHY register block (0x047f_xxxx/0x048x_xxxx)
//    is behind the MBUS clock and the "DRAM mod reset": mctl_sys_init()
//    opens them in the right order. Reading/writing those registers (and
//    touching the PHY MMIO at 0x0480_0000) before that stalls the bus -
//    the usual "bootloader hangs, no output" symptom.
//  - DRAM is mapped at 0x40000000 on the H616 (H3: 0x40000000 as well,
//    u-boot cpu_sun50i_h6.h / cpu_sun8iw7.h CONFIG_SYS_SDRAM_BASE).
//  - Every wait loop in the port is bounded; a board with broken DRAM
//    halts with a message on the debug UART instead of spinning.
//  - DDR3 and LPDDR4 need a different controller setup (beats per burst,
//    2T mode, the ZQ/ODT register, a DRAM_COM write only LPDDR4 needs),
//    different PHY delay map tables, a different PHY init sequence and
//    different MR registers. Every one of those sites is selected at
//    compile time by AWBM_H616_DRAM_LPDDR4, so a board's SPL image carries
//    exactly its own path and the DDR3 boards are untouched by the LPDDR4
//    code.

#ifdef AWBM_PLATFORM_h616

#include <stdint.h>
// The DRAM parameters below are board settings, and one board is one header
// (board_opiz2.h, board_x96q.h, ..., selected with BOARD=..., see board.h).
// Including board.h here is what makes the AWBM_H616_DRAM_* knobs of a board
// file reachable; this header is C-only (h616_dram.c, h616_spl.c) and the board
// files' assembly-safety rules apply to it unchanged.
#include "board.h"

// Module base addresses - u-boot arch/arm/include/asm/arch-sunxi/cpu_sun50i_h6.h.
#define H616_CCM_BASE 0x03001000 // CCU (manual 3.3.4)
#define H616_PRCM_BASE 0x07010000 // R_PRCM (manual 3.15/32)
#define H616_DRAM_COM_BASE 0x047fa000 // MBUS / DRAM common
#define H616_DRAM_CTL0_BASE 0x047fb000 // DRAM controller 0
#define H616_DRAM_PHY0_BASE 0x04800000 // DRAM PHY 0
#define H616_DRAM_BASE 0x40000000 // SDRAM base

// Memory type of the board: 0 = DDR3 (u-boot SUNXI_DRAM_DDR3_1333), 1 =
// LPDDR4 (u-boot SUNXI_DRAM_H616_LPDDR4). This is the site where u-boot
// switches on dram_t->type: the controller setup (MSTR beats per burst,
// 2T mode, the odtcfg value, the DRAM_COM write only LPDDR4 needs), the
// PHY delay map tables, the PHY init sequence and its MR registers, the CA
// bit delay register and the timing set.
#ifndef AWBM_H616_DRAM_LPDDR4
#define AWBM_H616_DRAM_LPDDR4 0
#endif

// DDR3-1333 boot0 parameters. The values below are u-boot's
// orangepi_zero2_defconfig (OrangePi Zero2, 512 MB DDR3), which is the
// reference board of this framework; a board file overrides them with its
// own AWBM_H616_DRAM_* definitions, so the DRAM of that board runs at the
// frequency and with the bit-delay/ODT settings its wiring needs (see
// board_x96q.h, which takes its set from u-boot's x96q_defconfig).
//
// The LPDDR4 path deliberately has NO defaults: u-boot's H616 LPDDR4
// boards force SUNXI_DRAM_LPDDR4_TRAINING and its Kconfig gives a value for
// every one of these words under SUNXI_DRAM_H616_LPDDR4, so such a board
// names every knob (board_opiz2w.h, board_opiz3.h). TPR0/TPR2 = 0 is a
// legal LPDDR4 setting, which an "#ifndef" default cannot tell apart from a
// forgotten knob - a missing word has to be a compile error.
#if !AWBM_H616_DRAM_LPDDR4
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
#endif // !AWBM_H616_DRAM_LPDDR4

// The same eleven words drive the LPDDR4 path. There, TPR10 names the
// TPR10_ALT_FIELD_ENCODING bit (0x40000000 in u-boot's LPDDR4 TPR10): the
// DX bit-delay fields of LPDDR4 use the second, wider encoding of the PHY
// delay registers, which is also why the LPDDR4 CA bit delay value goes to
// a different PHY register (0x788, not 0x780). A board may leave out the
// training bits its vendor boot0 does not run - the LPDDR4 boot0 of both
// boards here runs read calibration and the two bit-delay sets, and
// neither the write leveling (which has no LPDDR4 MR encoding on this IP)
// nor the read/write training.

// Largest DRAM size the SPL accepts (the H616 maps 4 GB of DRAM space,
// u-boot SUNXI_DRAM_MAX_SIZE; boards have far less).
#ifndef AWBM_H616_DRAM_MAX_SIZE
#define AWBM_H616_DRAM_MAX_SIZE 0x40000000u
#endif

// Bring up the DRAM controller: clock/reset bring-up, rank & bus width
// detection, size detection, PHY training, MBUS QoS setup.
// Returns the detected size in bytes (0 = no usable DRAM), the detected
// configuration is available from h616_dram_get_config().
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

