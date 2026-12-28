// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#ifndef __H3_DRAM_H__
#define __H3_DRAM_H__

// ---------------------------------------------------------------------------
// DRAM controller bring-up for the Allwinner H3 SPL (h3_spl.c): the BROM does
// no DRAM init, so the first stage it loads has to program the DRAM controller
// itself.
//
// The H3 DRAM controller is a Synopsys DesignWare uDRCC (DDR3), NOT the sun6i
// MCTL used by the A31 and earlier. The implementation (h3_dram.c) is a port
// of u-boot's DesignWare driver (GPL-2.0+); see that file's header for the
// sources and the copyright holders.
//
// The controller (COM 0x01c62000, CTL0 0x01c63000) sits behind the MCTL clock
// and reset, which mctl_sys_init() enables in that order; touching it earlier
// stalls the bus.
//
// The register waits are bounded by an iteration count: the SPL has no timer
// running. No 64-bit runtime arithmetic: this toolchain has no AArch32 libgcc
// for the SPL to call.
// ---------------------------------------------------------------------------

#ifdef AWBM_PLATFORM_h3

#include <stdint.h>
// The AWBM_H3_DRAM_* knobs are per-board settings, so board.h has to be
// included here. This header is C-only, the board files' assembly-safety
// rules apply unchanged.
#include "board.h"

// Module base addresses - u-boot arch/arm/include/asm/arch-sunxi/cpu_sun4i.h.
#define H3_CCM_BASE 0x01c20000     // CCU (datasheet 4.1)
#define H3_PRCM_BASE 0x01f01400    // R_PRCM
#define H3_SRAMC_BASE 0x01c00000   // SRAM controller (ZQ quirk reads its version)
#define H3_DRAM_COM_BASE 0x01c62000 // DRAM common (MBUS/credit/master config)
#define H3_DRAM_CTL0_BASE 0x01c63000 // DRAM controller 0 (DesignWare uDRCC)
#define H3_DRAM_BASE 0x40000000    // SDRAM base

// DRAM clock in MHz. The DRAM controller runs at half the DRAM clock, so
// u-boot's clock_set_pll5() programs PLL5 = 2x this. The default is the
// OrangePi One's (configs/orangepi_one_defconfig CONFIG_DRAM_CLK = 672); an
// H3 board runs 408 / 567 / 624 / 672 depending on its memory.
#ifndef AWBM_H3_DRAM_CLK
#define AWBM_H3_DRAM_CLK 672
#endif

// The ZQ calibration value of the PHY (u-boot CONFIG_DRAM_ZQ, whose Kconfig
// default for MACH_SUNXI_H3_H5 is 3881979).
#ifndef AWBM_H3_DRAM_ZQ
#define AWBM_H3_DRAM_ZQ 3881979
#endif

// On-die termination enable (u-boot CONFIG_DRAM_ODT_EN, default y for H3).
#ifndef AWBM_H3_DRAM_ODT
#define AWBM_H3_DRAM_ODT 1
#endif

// Bring up the DRAM controller. Returns the detected size in bytes, 0 if the
// DRAM is unusable; the geometry is in h3_dram_get_config().
uint32_t h3_dram_init(void);

// The configuration detected by h3_dram_init().
struct h3_dram_config {
  uint8_t row_bits;       // row address bits (11-15)
  uint8_t bank_bits;      // bank address bits (2-3)
  uint16_t page_size;     // page (column) size in bytes (512-8192)
  uint8_t dual_rank;      // 1 = two ranks detected
  uint8_t bus_full_width; // 1 = 32-bit bus, 0 = 16-bit
};

const struct h3_dram_config *h3_dram_get_config(void);

#endif // AWBM_PLATFORM_h3

#endif // __H3_DRAM_H__
