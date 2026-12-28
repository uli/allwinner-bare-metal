// SPDX-License-Identifier: GPL-2.0+
/*
 * DRAM controller bring-up for the Allwinner H3 SPL (h3_spl.c); see
 * h3_dram.h for the interface and the caveats.
 *
 * The H3 DRAM controller is a Synopsys DesignWare uDRCC (DDR3), not the sun6i
 * MCTL. This is a port of the H3 path of u-boot's DesignWare driver:
 *   arch/arm/mach-sunxi/dram_sunxi_dw.c          (init sequence)
 *   arch/arm/mach-sunxi/dram_timings/ddr3_1333.c (DDR3-1333 timings)
 *   arch/arm/mach-sunxi/dram_helpers.c           (register waits, memtest)
 *   arch/arm/include/asm/arch-sunxi/dram_sunxi_dw.h (register layouts)
 *
 * (C) Copyright 2007-2015 Allwinner Technology Co. (Jerry Wang)
 * (C) Copyright 2015      Vishnu Patekar
 * (C) Copyright 2014-2015 Hans de Goede
 * (C) Copyright 2015      Jens Kuske
 * (C) Copyright 2026      Ulrich Hecht
 *
 * The register waits are bounded by an iteration count: the SPL has no timer
 * running. No 64-bit runtime arithmetic: this toolchain has no AArch32 libgcc
 * for the SPL to call.
 */

#ifdef AWBM_PLATFORM_h3

#include "h3_dram.h"

#include "spl.h"       // rd32/wr32, spl_fatal, udelay
#include "h3_spl_ccu.h" // ccu.h, in the SPL's plain-address spelling

#include <stdbool.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// Read-modify-write helpers (the MMIO accessors come from spl.h).
// ---------------------------------------------------------------------------

#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))
#define clrbits_le32(addr, mask) wr32(addr, rd32(addr) & ~(uint32_t)(mask))
#define clrsetbits_le32(addr, clear, set)                                      \
  wr32(addr, (rd32(addr) & ~(uint32_t)(clear)) | (uint32_t)(set))

#define DIV_ROUND_UP(x, n) ((((x) + (n) - 1) / (n)))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define REPEAT_BYTE(x) ((uint32_t)(x) * 0x01010101u)

// Full data barrier: the DRAM controller lives on another clock domain, so a
// write has to reach the device before the next access.
static inline void dsb(void) { __asm__ __volatile__("dsb sy" ::: "memory"); }

// find-last-set, 1-based (u-boot's fls); __builtin_clz is the ARM clz
// instruction, no libgcc call.
static inline int fls(uint32_t x) { return x ? 32 - __builtin_clz(x) : 0; }

// ---------------------------------------------------------------------------
// Register layouts, byte-exact copies of u-boot's dram_sunxi_dw.h structs (the
// padding arrays carry the offsets).
// ---------------------------------------------------------------------------

struct h3_mctl_com {
  uint32_t cr;          // 0x000 control register
  uint32_t cr_r1;       // 0x004 rank 1 control (R40 only, unused here)
  uint8_t res0[0x4];    // 0x008
  uint32_t tmr;         // 0x00c (unused on H3)
  uint32_t mcr[16][2];  // 0x010 MBUS master port config
  uint32_t bwcr;        // 0x090 bandwidth control
  uint32_t maer;        // 0x094 master enable
  uint32_t mapr;        // 0x098 master priority
  uint32_t mcgcr;       // 0x09c
  uint32_t cpu_bwcr;    // 0x0a0
  uint32_t gpu_bwcr;    // 0x0a4
  uint32_t ve_bwcr;     // 0x0a8
  uint32_t disp_bwcr;   // 0x0ac
  uint32_t other_bwcr;  // 0x0b0
  uint32_t total_bwcr;  // 0x0b4
  uint8_t res1[0x8];    // 0x0b8
  uint32_t swonr;       // 0x0c0
  uint32_t swoffr;      // 0x0c4
  uint8_t res2[0x8];    // 0x0c8
  uint32_t cccr;        // 0x0d0 credit control
  uint8_t res3[0x54];   // 0x0d4
  uint32_t mdfs_bwlr[3];// 0x128 (unused on H3)
  uint8_t res4[0x6cc];  // 0x134
  uint32_t protect;     // 0x800 register-write protect
};

struct h3_datx8 {
  uint32_t mdlr;      // 0x00 master delay line
  uint32_t lcdlr[3];  // 0x04 local calibrated delay line
  uint32_t bdlr[11];  // 0x10 bit delay line (DQ0-7, DM, DQS, DQSN)
  uint32_t sdlr;      // 0x3c output enable bit delay
  uint32_t gtr;       // 0x40 general timing
  uint32_t gcr;       // 0x44 general configuration
  uint32_t gsr[3];    // 0x48 general status
  uint8_t res0[0x2c]; // 0x54
};

struct h3_mctl_ctl {
  uint32_t pir;         // 0x000 PHY initialization
  uint32_t pwrctl;      // 0x004
  uint32_t mrctrl;      // 0x008
  uint32_t clken;       // 0x00c clock enable
  uint32_t pgsr[2];     // 0x010 PHY general status
  uint32_t statr;       // 0x018 controller status
  uint8_t res1[0x10];   // 0x01c
  uint32_t lp3mr11;     // 0x02c
  uint32_t mr[4];       // 0x030 mode registers
  uint32_t pllgcr;      // 0x040
  uint32_t ptr[5];      // 0x044 PHY timing
  uint32_t dramtmg[9];  // 0x058 DRAM timing
  uint32_t odtcfg;      // 0x07c ODT config
  uint32_t pitmg[2];    // 0x080 PHY interface timing
  uint8_t res2[0x4];    // 0x088
  uint32_t rfshctl0;    // 0x08c refresh control
  uint32_t rfshtmg;     // 0x090 refresh timing
  uint32_t rfshctl1;    // 0x094
  uint32_t pwrtmg;      // 0x098
  uint8_t res3[0x1c];   // 0x09c
  uint32_t vtfcr;       // 0x0b8 (unused on H3)
  uint32_t dqsgmr;      // 0x0bc
  uint32_t dtcr;        // 0x0c0 data training config
  uint32_t dtar[4];     // 0x0c4
  uint32_t dtdr[2];     // 0x0d4
  uint32_t dtmr[2];     // 0x0dc
  uint32_t dtbmr;       // 0x0e4
  uint32_t catr[2];     // 0x0e8
  uint32_t dtedr[2];    // 0x0f0
  uint8_t res4[0x8];    // 0x0f8
  uint32_t pgcr[4];     // 0x100 PHY general configuration
  uint32_t iovcr[2];    // 0x110
  uint32_t dqsdr;       // 0x118
  uint32_t dxccr;       // 0x11c
  uint32_t odtmap;      // 0x120 ODT map
  uint32_t zqctl[2];    // 0x124
  uint8_t res6[0x14];   // 0x12c
  uint32_t zqcr;        // 0x140 ZQ control
  uint32_t zqsr;        // 0x144 ZQ status
  uint32_t zqdr[3];     // 0x148 ZQ data
  uint8_t res7[0x6c];   // 0x154
  uint32_t sched;       // 0x1c0
  uint32_t perfhpr[2];  // 0x1c4
  uint32_t perflpr[2];  // 0x1cc
  uint32_t perfwr[2];   // 0x1d4
  uint8_t res8[0x24];   // 0x1dc
  uint32_t acmdlr;      // 0x200 AC master delay line
  uint32_t aclcdlr;     // 0x204 AC local calibrated delay line
  uint32_t aciocr;      // 0x208 AC I/O config
  uint8_t res9[0x4];    // 0x20c
  uint32_t acbdlr[31];  // 0x210 AC bit delay line
  uint8_t res10[0x74];  // 0x28c
  struct h3_datx8 dx[4];// 0x300 DATX8 modules
  uint8_t res11[0x388]; // 0x500
  uint32_t upd2;        // 0x888 DFI PHY update
};

#define MCTL_COM ((struct h3_mctl_com*)(uintptr_t)H3_DRAM_COM_BASE)
#define MCTL_CTL0 ((struct h3_mctl_ctl*)(uintptr_t)H3_DRAM_CTL0_BASE)

// ---------------------------------------------------------------------------
// Controller constants (dram_sunxi_dw.h).
// ---------------------------------------------------------------------------

#define MCTL_CR_BL8 (0x4 << 20)
#define MCTL_CR_2T (0x0 << 19)
#define MCTL_CR_DDR3 (0x3 << 16)
#define MCTL_CR_INTERLEAVED (0x0 << 15)
#define MCTL_CR_BUS_FULL_WIDTH(x) ((x) << 12)
#define MCTL_CR_PAGE_SIZE(x) ((fls(x) - 4) << 8)
#define MCTL_CR_ROW_BITS(x) (((x)-1) << 4)
#define MCTL_CR_EIGHT_BANKS (0x1 << 2)
#define MCTL_CR_FOUR_BANKS (0x0 << 2)
#define MCTL_CR_DUAL_RANK (0x1 << 0)
#define MCTL_CR_SINGLE_RANK (0x0 << 0)

#define PROTECT_MAGIC (0x94be6fa3)

#define PIR_CLRSR (0x1 << 27)     // clear status registers
#define PIR_QSGATE (0x1 << 10)    // read DQS gate training
#define PIR_DRAMINIT (0x1 << 8)   // DRAM initialization
#define PIR_DRAMRST (0x1 << 7)    // DRAM reset
#define PIR_PHYRST (0x1 << 6)     // PHY reset
#define PIR_DCAL (0x1 << 5)       // DDL calibration
#define PIR_PLLINIT (0x1 << 4)    // PLL initialization
#define PIR_ZCAL (0x1 << 1)       // ZQ calibration
#define PIR_INIT (0x1 << 0)       // PHY initialization trigger
#define PGSR_INIT_DONE (0x1 << 0) // PHY init done
#define ZQCR_PWRDOWN (1u << 31)   // ZQ power down

#define ACBDLR_WRITE_DELAY(x) ((x) << 8)
#define DXBDLR_WRITE_DELAY(x) ((x) << 8)
#define DXBDLR_READ_DELAY(x) ((x) << 0)

#define NR_OF_BYTE_LANES 4        // 32-bit bus / 8
#define LINES_PER_BYTE_LANE 11    // DQ0-7 + DM + DQS + DQSN

// ODT drive strength for the DATX8 general configuration register (guessed
// from Allwinner code; dynamic termination for DDR3).
#define DX_GCR_ODT_DYNAMIC (0x0 << 4)
#define DX_GCR_ODT_OFF (0x2 << 4)

// Timing register field encoders (dram_sunxi_dw.h).
#define PTR3_TDINIT1(x) ((x) << 20)
#define PTR3_TDINIT0(x) ((x) << 0)
#define PTR4_TDINIT3(x) ((x) << 20)
#define PTR4_TDINIT2(x) ((x) << 0)
#define DRAMTMG0_TWTP(x) ((x) << 24)
#define DRAMTMG0_TFAW(x) ((x) << 16)
#define DRAMTMG0_TRAS_MAX(x) ((x) << 8)
#define DRAMTMG0_TRAS(x) ((x) << 0)
#define DRAMTMG1_TXP(x) ((x) << 16)
#define DRAMTMG1_TRTP(x) ((x) << 8)
#define DRAMTMG1_TRC(x) ((x) << 0)
#define DRAMTMG2_TCWL(x) ((x) << 24)
#define DRAMTMG2_TCL(x) ((x) << 16)
#define DRAMTMG2_TRD2WR(x) ((x) << 8)
#define DRAMTMG2_TWR2RD(x) ((x) << 0)
#define DRAMTMG3_TMRW(x) ((x) << 16)
#define DRAMTMG3_TMRD(x) ((x) << 12)
#define DRAMTMG3_TMOD(x) ((x) << 0)
#define DRAMTMG4_TRCD(x) ((x) << 24)
#define DRAMTMG4_TCCD(x) ((x) << 16)
#define DRAMTMG4_TRRD(x) ((x) << 8)
#define DRAMTMG4_TRP(x) ((x) << 0)
#define DRAMTMG5_TCKSRX(x) ((x) << 24)
#define DRAMTMG5_TCKSRE(x) ((x) << 16)
#define DRAMTMG5_TCKESR(x) ((x) << 8)
#define DRAMTMG5_TCKE(x) ((x) << 0)
#define RFSHTMG_TREFI(x) ((x) << 16)
#define RFSHTMG_TRFC(x) ((x) << 0)

// CCU field encoders for the DRAM clock and PLL5 (clock_sun6i.h). The H3
// DRAM divider is DRAM_DIV_M at bits 3:0 (DRAM_CFG_REG, datasheet 4.3.5.33);
// bits 11:8 (DIV0, used by the sun6i MCTL) are reserved on the H3.
#define CCM_DRAMCLK_CFG_DIV(x) ((x - 1) << 0)
#define CCM_DRAMCLK_CFG_DIV_MASK (0xf << 0)
#define CCM_DRAMCLK_CFG_SRC_PLL5 (0x0 << 20)
#define CCM_DRAMCLK_CFG_SRC_MASK (0x3 << 20)
#define CCM_DRAMCLK_CFG_UPD (0x1 << 16)
#define CCM_DRAMCLK_CFG_RST (0x1 << 31)
#define CCM_MBUS_RESET_RESET (0x1 << 31)
#define MBUS_CLK_GATE (0x1 << 31)

#define CCM_PLL5_TUN_LOCK_TIME(x) (((x)&0x7) << 24)
#define CCM_PLL5_TUN_LOCK_TIME_MASK CCM_PLL5_TUN_LOCK_TIME(0x7)
#define CCM_PLL5_TUN_INIT_FREQ(x) (((x)&0x7f) << 16)
#define CCM_PLL5_TUN_INIT_FREQ_MASK CCM_PLL5_TUN_INIT_FREQ(0x7f)
#define CCM_PLL5_CTRL_M(n) ((((n)-1) & 0x3) << 0)
#define CCM_PLL5_CTRL_K(n) ((((n)-1) & 0x3) << 4)
#define CCM_PLL5_CTRL_N(n) ((((n)-1) & 0x1f) << 8)
#define CCM_PLL5_CTRL_UPD (0x1 << 20)
#define CCM_PLL5_CTRL_EN (0x1 << 31)

#define AHB_RESET_OFFSET_MCTL 14
#define AHB_GATE_OFFSET_MCTL 14

// The DRAM clock the controller and the PHY are trained at (PLL5 = 2x this).
#define DRAM_CLK (AWBM_H3_DRAM_CLK * 1000000)

// Autodetect parameters (dram_sunxi_dw.h struct rank_para / dram_para).
struct rank_para {
  uint16_t page_size;
  uint8_t row_bits;
  uint8_t bank_bits;
};

struct dram_para {
  uint8_t dual_rank;
  uint8_t bus_full_width;
  struct rank_para ranks[2];
  // Pointers, not arrays: a struct initializer that copies the delay tables
  // would emit a memcpy() call, and the SPL links -nostdlib.
  const uint8_t (*dx_read_delays)[LINES_PER_BYTE_LANE];
  const uint8_t (*dx_write_delays)[LINES_PER_BYTE_LANE];
  const uint8_t* ac_delays;
};

// The geometry h3_dram_init() detected, for the SPL's banner.
static struct h3_dram_config h3_dram_cfg;

const struct h3_dram_config *h3_dram_get_config(void) { return &h3_dram_cfg; }

// Controller clocks per nanosecond, for the timing conversion (dram_sunxi_dw.h
// ns_to_t). The controller runs at half the DRAM clock.
static inline int ns_to_t(int nanoseconds) {
  const unsigned int ctrl_freq = AWBM_H3_DRAM_CLK / 2;
  return DIV_ROUND_UP(ctrl_freq * nanoseconds, 1000);
}

// ---------------------------------------------------------------------------
// Helpers (dram_helpers.c).
// ---------------------------------------------------------------------------

// Wait for a bit pattern in a register to be reached. u-boot waits a wall-clock
// second through the timer; the SPL has no timer running, so the wait is
// bounded by an iteration count instead - reaching the bound means the DRAM
// block stopped answering (reset not released, clock off, or dead memory).
static void mctl_await_completion(volatile uint32_t* reg, uint32_t mask,
                                  uint32_t value) {
  uint32_t remaining = 40000000u;

  while ((*reg & mask) != value) {
    if (remaining-- == 0) {
      uint32_t sctlr;
      __asm__ __volatile__("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
      spl_puts("[ SPL ] DRAM wait timeout: reg ");
      spl_puthex((uint32_t)(uintptr_t)reg);
      spl_puts(" = ");
      spl_puthex(*reg);
      spl_puts(", mask ");
      spl_puthex(mask);
      spl_puts(", want ");
      spl_puthex(value);
      spl_puts(" | SCTLR ");
      spl_puthex(sctlr);
      spl_puts(" PLL5 ");
      spl_puthex(rd32(PLL_DDR_CTRL));
      spl_puts(" DRAMCFG ");
      spl_puthex(rd32(DRAM_CFG));
      spl_puts(" GATE0 ");
      spl_puthex(rd32(BUS_CLK_GATING0));
      spl_puts(" RST0 ");
      spl_puthex(rd32(BUS_SOFT_RST0));
      spl_puts(" MBUS0 ");
      spl_puthex(rd32(MBUS_RST));
      spl_puts(" clken ");
      spl_puthex(rd32(&MCTL_CTL0->clken));
      spl_puts(" pgcr0 ");
      spl_puthex(rd32(&MCTL_CTL0->pgcr[0]));
      spl_puts("\r\n");
      spl_fatal("DRAM register", (uint32_t)(uintptr_t)reg);
    }
  }
}

// Test if the memory at base + offset aliases the memory at base: write two
// different values, read both back, they match only if the offset really is a
// distinct, working memory cell. (dram_helpers.c mctl_mem_matches_base.)
static bool mctl_mem_matches_base(uint32_t offset, uint32_t base) {
  uint32_t val_base;
  uint32_t val_offset;
  bool ret;

  val_base = rd32(base);
  val_offset = rd32(base + offset);

  wr32(base, 0);
  wr32(base + offset, 0xaa55aa55);
  dsb();
  ret = rd32(base) == rd32(base + offset);

  wr32(base, val_base);
  wr32(base + offset, val_offset);
  return ret;
}

// ---------------------------------------------------------------------------
// PLL5 (the DRAM PLL), clock_sun6i.c clock_set_pll5() for MACH_SUNXI_H3_H5.
// PLL5 = 24 MHz * n * k / m; the caller passes 2 * DRAM_CLK.
// ---------------------------------------------------------------------------

static void clock_set_pll5(uint32_t clk) {
  const uint32_t max_n = 32;
  uint32_t k = 1, m = 2;

  // The H3 PLL5 needs its tuning cell programmed before the PLL is started.
  clrsetbits_le32(PLL_DDR_TUN, CCM_PLL5_TUN_LOCK_TIME_MASK |
                                   CCM_PLL5_TUN_INIT_FREQ_MASK,
                  CCM_PLL5_TUN_LOCK_TIME(2) | CCM_PLL5_TUN_INIT_FREQ(16));

  // Pick the factors: m = 2 up to 384 MHz, m = 1 above, k = 2 above 768 MHz.
  if (clk > 24000000 * k * max_n / m) {
    m = 1;
    if (clk > 24000000 * k * max_n / m)
      k = 2;
  }

  wr32(PLL_DDR_CTRL, CCM_PLL5_CTRL_EN | CCM_PLL5_CTRL_UPD |
                         CCM_PLL5_CTRL_N(clk / (24000000 * k / m)) |
                         CCM_PLL5_CTRL_K(k) | CCM_PLL5_CTRL_M(m));
  udelay(5500);
}

// ---------------------------------------------------------------------------
// PHY / MBUS helpers (dram_sunxi_dw.c).
// ---------------------------------------------------------------------------

static void mctl_phy_init(uint32_t val) {
  wr32(&MCTL_CTL0->pir, val | PIR_INIT);
  mctl_await_completion(&MCTL_CTL0->pgsr[0], PGSR_INIT_DONE, 0x1);
}

static void mctl_set_bit_delays(struct dram_para* para) {
  int i, j;

  clrbits_le32(&MCTL_CTL0->pgcr[0], 1 << 26);

  for (i = 0; i < NR_OF_BYTE_LANES; i++)
    for (j = 0; j < LINES_PER_BYTE_LANE; j++)
      wr32(&MCTL_CTL0->dx[i].bdlr[j],
           DXBDLR_WRITE_DELAY(para->dx_write_delays[i][j]) |
               DXBDLR_READ_DELAY(para->dx_read_delays[i][j]));

  for (i = 0; i < 31; i++)
    wr32(&MCTL_CTL0->acbdlr[i], ACBDLR_WRITE_DELAY(para->ac_delays[i]));

  setbits_le32(&MCTL_CTL0->pgcr[0], 1 << 26);
}

// MBUS master port numbers (dram_sunxi_dw.c).
enum {
  MBUS_PORT_CPU = 0,
  MBUS_PORT_GPU = 1,
  MBUS_PORT_UNUSED = 2,
  MBUS_PORT_DMA = 3,
  MBUS_PORT_VE = 4,
  MBUS_PORT_CSI = 5,
  MBUS_PORT_NAND = 6,
  MBUS_PORT_SS = 7,
  MBUS_PORT_TS = 8,
  MBUS_PORT_DI = 9,
  MBUS_PORT_DE = 10,
  MBUS_PORT_DE_CFD = 11,
};

enum { MBUS_QOS_LOWEST = 0, MBUS_QOS_LOW, MBUS_QOS_HIGH, MBUS_QOS_HIGHEST };

static void mbus_configure_port(uint8_t port, bool bwlimit, bool priority,
                                uint8_t qos, uint8_t waittime, uint8_t acs,
                                uint16_t bwl0, uint16_t bwl1, uint16_t bwl2) {
  const uint32_t cfg0 = ((bwlimit ? (1 << 0) : 0) |
                         (priority ? (1 << 1) : 0) | ((qos & 0x3) << 2) |
                         ((waittime & 0xf) << 4) | ((acs & 0xff) << 8) |
                         ((uint32_t)bwl0 << 16));
  const uint32_t cfg1 = ((uint32_t)bwl2 << 16) | (bwl1 & 0xffff);

  wr32(&MCTL_COM->mcr[port][0], cfg0);
  wr32(&MCTL_COM->mcr[port][1], cfg1);
}

#define MBUS_CONF(port, bwlimit, qos, acs, bwl0, bwl1, bwl2)                   \
  mbus_configure_port(MBUS_PORT_##port, bwlimit, false, MBUS_QOS_##qos, 0,     \
                      acs, bwl0, bwl1, bwl2)

static void mctl_set_master_priority_h3(void) {
  // Enable bandwidth limit windows and set window size 1us.
  wr32(&MCTL_COM->bwcr, (1 << 16) | (400 << 0));

  // Set CPU high priority.
  wr32(&MCTL_COM->mapr, 0x00000001);

  MBUS_CONF(CPU, true, HIGHEST, 0, 512, 256, 128);
  MBUS_CONF(GPU, true, HIGH, 0, 1536, 1024, 256);
  MBUS_CONF(UNUSED, true, HIGHEST, 0, 512, 256, 96);
  MBUS_CONF(DMA, true, HIGHEST, 0, 256, 128, 32);
  MBUS_CONF(VE, true, HIGH, 0, 1792, 1600, 256);
  MBUS_CONF(CSI, true, HIGHEST, 0, 256, 128, 32);
  MBUS_CONF(NAND, true, HIGH, 0, 256, 128, 64);
  MBUS_CONF(SS, true, HIGHEST, 0, 256, 128, 64);
  MBUS_CONF(TS, true, HIGHEST, 0, 256, 128, 64);
  MBUS_CONF(DI, true, HIGH, 0, 1024, 256, 64);
  MBUS_CONF(DE, true, HIGHEST, 3, 8192, 6120, 1024);
  MBUS_CONF(DE_CFD, true, HIGH, 0, 1024, 288, 64);
}

static uint32_t bin_to_mgray(int val) {
  static const uint8_t lookup_table[32] = {
      0x00, 0x01, 0x02, 0x03, 0x06, 0x07, 0x04, 0x05, 0x0c, 0x0d, 0x0e,
      0x0f, 0x0a, 0x0b, 0x08, 0x09, 0x18, 0x19, 0x1a, 0x1b, 0x1e, 0x1f,
      0x1c, 0x1d, 0x14, 0x15, 0x16, 0x17, 0x12, 0x13, 0x10, 0x11,
  };

  return lookup_table[val < 0 ? 0 : (val > 31 ? 31 : val)];
}

static int mgray_to_bin(uint32_t val) {
  static const uint8_t lookup_table[32] = {
      0x00, 0x01, 0x02, 0x03, 0x06, 0x07, 0x04, 0x05, 0x0e, 0x0f, 0x0c,
      0x0d, 0x08, 0x09, 0x0a, 0x0b, 0x1e, 0x1f, 0x1c, 0x1d, 0x18, 0x19,
      0x1a, 0x1b, 0x10, 0x11, 0x12, 0x13, 0x16, 0x17, 0x14, 0x15,
  };

  return lookup_table[val & 0x1f];
}

// The H3 ZQ calibration differs from the generic path: depending on the SRAM
// controller version it either programs the ZQ value directly or runs a
// per-lane calibration loop (dram_sunxi_dw.c mctl_h3_zq_calibration_quirk).
static void mctl_h3_zq_calibration_quirk(void) {
  const int zq_count = 6; // 32-bit bus

  if ((rd32(H3_SRAMC_BASE + 0x24) & 0xff) == 0 &&
      (rd32(H3_SRAMC_BASE + 0xf0) & 0x1) == 0) {
    uint32_t reg_val;

    clrsetbits_le32(&MCTL_CTL0->zqcr, 0xffff, AWBM_H3_DRAM_ZQ & 0xffff);

    wr32(&MCTL_CTL0->pir, PIR_CLRSR);
    mctl_phy_init(PIR_ZCAL);

    reg_val = rd32(&MCTL_CTL0->zqdr[0]);
    reg_val &= (0x1f << 16) | (0x1f << 0);
    reg_val |= reg_val << 8;
    wr32(&MCTL_CTL0->zqdr[0], reg_val);

    reg_val = rd32(&MCTL_CTL0->zqdr[1]);
    reg_val &= (0x1f << 16) | (0x1f << 0);
    reg_val |= reg_val << 8;
    wr32(&MCTL_CTL0->zqdr[1], reg_val);
    wr32(&MCTL_CTL0->zqdr[2], reg_val);
  } else {
    int i;
    uint16_t zq_val[6];
    uint8_t val;

    wr32(&MCTL_CTL0->zqdr[2], 0x0a0a0a0a);

    for (i = 0; i < zq_count; i++) {
      uint8_t zq = (AWBM_H3_DRAM_ZQ >> (i * 4)) & 0xf;

      wr32(&MCTL_CTL0->zqcr,
           (zq << 20) | (zq << 16) | (zq << 12) | (zq << 8) | (zq << 4) |
               (zq << 0));

      wr32(&MCTL_CTL0->pir, PIR_CLRSR);
      mctl_phy_init(PIR_ZCAL);

      zq_val[i] = rd32(&MCTL_CTL0->zqdr[0]) & 0xff;
      wr32(&MCTL_CTL0->zqdr[2], REPEAT_BYTE(zq_val[i]));

      wr32(&MCTL_CTL0->pir, PIR_CLRSR);
      mctl_phy_init(PIR_ZCAL);

      val = rd32(&MCTL_CTL0->zqdr[0]) >> 24;
      zq_val[i] |= bin_to_mgray(mgray_to_bin(val) - 1) << 8;
    }

    wr32(&MCTL_CTL0->zqdr[0], (zq_val[1] << 16) | zq_val[0]);
    wr32(&MCTL_CTL0->zqdr[1], (zq_val[3] << 16) | zq_val[2]);
    if (zq_count > 4)
      wr32(&MCTL_CTL0->zqdr[2], (zq_val[5] << 16) | zq_val[4]);
  }
}

// ---------------------------------------------------------------------------
// Init sequence (dram_sunxi_dw.c, H3 path).
// ---------------------------------------------------------------------------

static void mctl_set_cr(struct dram_para* para) {
  wr32(&MCTL_COM->cr, MCTL_CR_BL8 | MCTL_CR_INTERLEAVED | MCTL_CR_DDR3 |
                          MCTL_CR_2T |
                          (para->ranks[0].bank_bits == 3 ? MCTL_CR_EIGHT_BANKS
                                                         : MCTL_CR_FOUR_BANKS) |
                          MCTL_CR_BUS_FULL_WIDTH(para->bus_full_width) |
                          (para->dual_rank ? MCTL_CR_DUAL_RANK
                                           : MCTL_CR_SINGLE_RANK) |
                          MCTL_CR_PAGE_SIZE(para->ranks[0].page_size) |
                          MCTL_CR_ROW_BITS(para->ranks[0].row_bits));
}

static void mctl_sys_init(void) {
  // Stop the MBUS and the controller, and switch PLL5 off, before reprogramming
  // the DRAM clock.
  clrbits_le32(MBUS_CLK, MBUS_CLK_GATE);
  clrbits_le32(MBUS_RST, CCM_MBUS_RESET_RESET);
  clrbits_le32(BUS_CLK_GATING0, 1 << AHB_GATE_OFFSET_MCTL);
  clrbits_le32(BUS_SOFT_RST0, 1 << AHB_RESET_OFFSET_MCTL);
  clrbits_le32(PLL_DDR_CTRL, CCM_PLL5_CTRL_EN);
  udelay(10);

  // Hold the controller in reset while the clock is reprogrammed.
  clrbits_le32(DRAM_CFG, CCM_DRAMCLK_CFG_RST);
  udelay(1000);

  clock_set_pll5(DRAM_CLK * 2);
  clrsetbits_le32(DRAM_CFG, CCM_DRAMCLK_CFG_DIV_MASK |
                                CCM_DRAMCLK_CFG_SRC_MASK,
                  CCM_DRAMCLK_CFG_DIV(1) | CCM_DRAMCLK_CFG_SRC_PLL5 |
                      CCM_DRAMCLK_CFG_UPD);
  mctl_await_completion((volatile uint32_t*)(uintptr_t)DRAM_CFG,
                        CCM_DRAMCLK_CFG_UPD, 0);

  // De-assert the MCTL reset, then enable its clock - in that order; the
  // controller MMIO window is behind both. Release the MBUS, then take the
  // controller out of reset and enable its clock pins.
  setbits_le32(BUS_SOFT_RST0, 1 << AHB_RESET_OFFSET_MCTL);
  setbits_le32(BUS_CLK_GATING0, 1 << AHB_GATE_OFFSET_MCTL);
  setbits_le32(MBUS_RST, CCM_MBUS_RESET_RESET);
  setbits_le32(MBUS_CLK, MBUS_CLK_GATE);

  setbits_le32(DRAM_CFG, CCM_DRAMCLK_CFG_RST);
  udelay(10);

  wr32(&MCTL_CTL0->clken, 0xc00e);
  udelay(500);
}

static void mctl_set_timing_params(void) {
  uint8_t tccd = 2;
  uint8_t tfaw = ns_to_t(50);
  uint8_t trrd = max(ns_to_t(10), 4);
  uint8_t trcd = ns_to_t(15);
  uint8_t trc = ns_to_t(53);
  uint8_t txp = max(ns_to_t(8), 3);
  uint8_t twtr = max(ns_to_t(8), 4);
  uint8_t trtp = max(ns_to_t(8), 4);
  uint8_t twr = max(ns_to_t(15), 3);
  uint8_t trp = ns_to_t(15);
  uint8_t tras = ns_to_t(38);
  uint16_t trefi = ns_to_t(7800) / 32;
  uint16_t trfc = ns_to_t(350);

  uint8_t tmrw = 0;
  uint8_t tmrd = 4;
  uint8_t tmod = 12;
  uint8_t tcke = 3;
  uint8_t tcksrx = 5;
  uint8_t tcksre = 5;
  uint8_t tckesr = 4;
  uint8_t trasmax = 24;

  uint8_t tcl = 6; /* CL 12 */
  uint8_t tcwl = 4; /* CWL 8 */
  uint8_t t_rdata_en = 4;
  uint8_t wr_latency = 2;

  uint32_t tdinit0 = (500 * AWBM_H3_DRAM_CLK) + 1;   /* 500us */
  uint32_t tdinit1 = (360 * AWBM_H3_DRAM_CLK) / 1000 + 1; /* 360ns */
  uint32_t tdinit2 = (200 * AWBM_H3_DRAM_CLK) + 1;   /* 200us */
  uint32_t tdinit3 = (1 * AWBM_H3_DRAM_CLK) + 1;     /* 1us */

  uint8_t twtp = tcwl + 2 + twr;     /* WL + BL / 2 + tWR */
  uint8_t twr2rd = tcwl + 2 + twtr;  /* WL + BL / 2 + tWTR */
  uint8_t trd2wr = tcl + 2 + 1 - tcwl; /* RL + BL / 2 + 2 - WL */

  // Mode registers.
  wr32(&MCTL_CTL0->mr[0], 0x1c70); /* CL=11, WR=12 */
  wr32(&MCTL_CTL0->mr[1], 0x40);
  wr32(&MCTL_CTL0->mr[2], 0x18); /* CWL=8 */
  wr32(&MCTL_CTL0->mr[3], 0x0);

  // DRAM timing.
  wr32(&MCTL_CTL0->dramtmg[0], DRAMTMG0_TWTP(twtp) | DRAMTMG0_TFAW(tfaw) |
                                   DRAMTMG0_TRAS_MAX(trasmax) |
                                   DRAMTMG0_TRAS(tras));
  wr32(&MCTL_CTL0->dramtmg[1],
       DRAMTMG1_TXP(txp) | DRAMTMG1_TRTP(trtp) | DRAMTMG1_TRC(trc));
  wr32(&MCTL_CTL0->dramtmg[2], DRAMTMG2_TCWL(tcwl) | DRAMTMG2_TCL(tcl) |
                                   DRAMTMG2_TRD2WR(trd2wr) |
                                   DRAMTMG2_TWR2RD(twr2rd));
  wr32(&MCTL_CTL0->dramtmg[3],
       DRAMTMG3_TMRW(tmrw) | DRAMTMG3_TMRD(tmrd) | DRAMTMG3_TMOD(tmod));
  wr32(&MCTL_CTL0->dramtmg[4], DRAMTMG4_TRCD(trcd) | DRAMTMG4_TCCD(tccd) |
                                   DRAMTMG4_TRRD(trrd) | DRAMTMG4_TRP(trp));
  wr32(&MCTL_CTL0->dramtmg[5], DRAMTMG5_TCKSRX(tcksrx) |
                                   DRAMTMG5_TCKSRE(tcksre) |
                                   DRAMTMG5_TCKESR(tckesr) |
                                   DRAMTMG5_TCKE(tcke));

  // Two-rank timing.
  clrsetbits_le32(&MCTL_CTL0->dramtmg[8], (0xff << 8) | (0xff << 0),
                  (0x66 << 8) | (0x10 << 0));

  // PHY interface timing, write latency and read latency configure.
  wr32(&MCTL_CTL0->pitmg[0],
       (0x2 << 24) | (t_rdata_en << 16) | (0x1 << 8) | (wr_latency << 0));

  // PHY timing, PTR0-2 use default.
  wr32(&MCTL_CTL0->ptr[3], PTR3_TDINIT0(tdinit0) | PTR3_TDINIT1(tdinit1));
  wr32(&MCTL_CTL0->ptr[4], PTR4_TDINIT2(tdinit2) | PTR4_TDINIT3(tdinit3));

  // Refresh timing.
  wr32(&MCTL_CTL0->rfshtmg, RFSHTMG_TREFI(trefi) | RFSHTMG_TRFC(trfc));
}

static int mctl_channel_init(struct dram_para* para) {
  unsigned int i;

  mctl_set_cr(para);
  mctl_set_timing_params();
  mctl_set_master_priority_h3();

  // Setting VTC, default disable all VT.
  clrbits_le32(&MCTL_CTL0->pgcr[0], (1 << 30) | 0x3f);
  clrsetbits_le32(&MCTL_CTL0->pgcr[1], 1 << 24, 1 << 26);

  // Increase DFI_PHY_UPD clock.
  wr32(&MCTL_COM->protect, PROTECT_MAGIC);
  udelay(100);
  clrsetbits_le32(&MCTL_CTL0->upd2, 0xfff << 16, 0x50 << 16);
  wr32(&MCTL_COM->protect, 0x0);
  udelay(100);

  // Set dramc ODT.
  for (i = 0; i < 4; i++) {
    uint32_t clearmask =
        (0x3 << 4) | (0x1 << 1) | (0x3 << 2) | (0x3 << 12) | (0x3 << 14);
    uint32_t setmask =
        AWBM_H3_DRAM_ODT ? DX_GCR_ODT_DYNAMIC : DX_GCR_ODT_OFF;

    clrsetbits_le32(&MCTL_CTL0->dx[i].gcr, clearmask, setmask);
  }

  // AC PDR should always be ON.
  clrsetbits_le32(&MCTL_CTL0->aciocr, 0, 0x1 << 1);

  // Set DQS auto gating PD mode.
  setbits_le32(&MCTL_CTL0->pgcr[2], 0x3 << 6);

  // dx ddr_clk & hdr_clk dynamic mode.
  clrbits_le32(&MCTL_CTL0->pgcr[0], (0x3 << 14) | (0x3 << 12));

  // dphy & aphy phase select 270 degree.
  clrsetbits_le32(&MCTL_CTL0->pgcr[2], (0x3 << 10) | (0x3 << 8),
                  (0x1 << 10) | (0x2 << 8));

  // Set half DQ.
  if (!para->bus_full_width) {
    wr32(&MCTL_CTL0->dx[2].gcr, 0x0);
    wr32(&MCTL_CTL0->dx[3].gcr, 0x0);
  }

  // Data training configuration.
  clrsetbits_le32(&MCTL_CTL0->dtcr, 0xf << 24,
                  (para->dual_rank ? 0x3 : 0x1) << 24);

  mctl_set_bit_delays(para);
  udelay(50);

  mctl_h3_zq_calibration_quirk();

  mctl_phy_init(PIR_PLLINIT | PIR_DCAL | PIR_PHYRST | PIR_DRAMRST |
                PIR_DRAMINIT | PIR_QSGATE);

  // Detect ranks and bus width.
  if (rd32(&MCTL_CTL0->pgsr[0]) & (0xfe << 20)) {
    // Only one rank.
    if (((rd32(&MCTL_CTL0->dx[0].gsr[0]) >> 24) & 0x2) ||
        ((rd32(&MCTL_CTL0->dx[1].gsr[0]) >> 24) & 0x2)) {
      clrsetbits_le32(&MCTL_CTL0->dtcr, 0xf << 24, 0x1 << 24);
      para->dual_rank = 0;
    }

    // Only half DQ width.
    if (((rd32(&MCTL_CTL0->dx[2].gsr[0]) >> 24) & 0x1) ||
        ((rd32(&MCTL_CTL0->dx[3].gsr[0]) >> 24) & 0x1)) {
      wr32(&MCTL_CTL0->dx[2].gcr, 0x0);
      wr32(&MCTL_CTL0->dx[3].gcr, 0x0);
      para->bus_full_width = 0;
    }

    mctl_set_cr(para);
    udelay(20);

    // Re-train.
    mctl_phy_init(PIR_QSGATE);
    if (rd32(&MCTL_CTL0->pgsr[0]) & (0xfe << 20))
      return 1;
  }

  // Check the dramc status.
  mctl_await_completion(&MCTL_CTL0->statr, 0x1, 0x1);

  // Refresh debug.
  setbits_le32(&MCTL_CTL0->rfshctl0, 0x1 << 31);
  udelay(10);
  clrbits_le32(&MCTL_CTL0->rfshctl0, 0x1 << 31);
  udelay(10);

  // Set PGCR3, CKE polarity.
  wr32(&MCTL_CTL0->pgcr[3], 0x00aa0060);

  // Power down zq calibration module for power save.
  setbits_le32(&MCTL_CTL0->zqcr, ZQCR_PWRDOWN);

  // Enable master access.
  wr32(&MCTL_COM->maer, 0xffffffff);

  return 0;
}

static void mctl_auto_detect_dram_size_rank(struct dram_para* para,
                                            uint32_t base,
                                            struct rank_para* rank) {
  // Detect row address bits.
  rank->page_size = 512;
  rank->row_bits = 16;
  rank->bank_bits = 2;
  mctl_set_cr(para);

  for (rank->row_bits = 11; rank->row_bits < 16; rank->row_bits++)
    if (mctl_mem_matches_base(
            (1 << (rank->row_bits + rank->bank_bits)) * rank->page_size, base))
      break;

  // Detect bank address bits.
  rank->bank_bits = 3;
  mctl_set_cr(para);

  for (rank->bank_bits = 2; rank->bank_bits < 3; rank->bank_bits++)
    if (mctl_mem_matches_base((1 << rank->bank_bits) * rank->page_size, base))
      break;

  // Detect page size.
  rank->page_size = 8192;
  mctl_set_cr(para);

  for (rank->page_size = 512; rank->page_size < 8192; rank->page_size *= 2)
    if (mctl_mem_matches_base(rank->page_size, base))
      break;
}

static uint32_t mctl_calc_rank_size(struct rank_para* rank) {
  return (1u << (rank->row_bits + rank->bank_bits)) * rank->page_size;
}

static void mctl_auto_detect_dram_size(struct dram_para* para) {
  mctl_auto_detect_dram_size_rank(para, H3_DRAM_BASE, &para->ranks[0]);
}

// The actual delay values are taken from Allwinner's provided boot0 binaries;
// they are probably board specific but a lot of boards copy from the Allwinner
// reference design, so these generic values are reasonable for most boards.
#define SUN8I_H3_DX_READ_DELAYS                                                \
  {{18, 18, 18, 18, 18, 18, 18, 18, 18, 0, 0},                                 \
   {14, 14, 14, 14, 14, 14, 14, 14, 14, 0, 0},                                 \
   {18, 18, 18, 18, 18, 18, 18, 18, 18, 0, 0},                                 \
   {14, 14, 14, 14, 14, 14, 14, 14, 14, 0, 0}}
#define SUN8I_H3_DX_WRITE_DELAYS                                               \
  {{0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10},                                        \
   {0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10},                                        \
   {0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10},                                        \
   {0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 6}}
#define SUN8I_H3_AC_DELAYS                                                     \
  {0,  0,  0,  0,  0,  0,  0,  0,                                              \
   0,  0,  0,  0,  0,  0,  0,  0,                                              \
   0,  0,  0,  0,  0,  0,  0,  0,                                              \
   0,  0,  0,  0,  0,  0,  0}

static const uint8_t h3_dx_read_delays[NR_OF_BYTE_LANES][LINES_PER_BYTE_LANE] =
    SUN8I_H3_DX_READ_DELAYS;
static const uint8_t h3_dx_write_delays[NR_OF_BYTE_LANES][LINES_PER_BYTE_LANE] =
    SUN8I_H3_DX_WRITE_DELAYS;
static const uint8_t h3_ac_delays[31] = SUN8I_H3_AC_DELAYS;

uint32_t h3_dram_init(void) {
  struct dram_para para = {
      .dual_rank = 1,
      .bus_full_width = 1,
      .ranks = {
          {.row_bits = 15, .bank_bits = 3, .page_size = 4096},
          {.row_bits = 15, .bank_bits = 3, .page_size = 4096},
      },
      .dx_read_delays = h3_dx_read_delays,
      .dx_write_delays = h3_dx_write_delays,
      .ac_delays = h3_ac_delays,
  };
  uint32_t size;

  mctl_sys_init();

#if AWBM_BOARD_SPL_DEBUG
  spl_puts("[ SPL ] DRAM: sys_init done, PLL5 ");
  spl_puthex(rd32(PLL_DDR_CTRL));
  spl_puts(", DRAMCFG ");
  spl_puthex(rd32(DRAM_CFG));
  spl_puts(", clken ");
  spl_puthex(rd32(&MCTL_CTL0->clken));
  spl_puts("\r\n");
#endif

  if (mctl_channel_init(&para))
    return 0;

  if (para.dual_rank)
    wr32(&MCTL_CTL0->odtmap, 0x00000303);
  else
    wr32(&MCTL_CTL0->odtmap, 0x00000201);
  udelay(1);

  // ODT delay.
  wr32(&MCTL_CTL0->odtcfg, 0x0c000400);

  // Clear credit value.
  setbits_le32(&MCTL_COM->cccr, 1 << 31);
  udelay(10);

  mctl_auto_detect_dram_size(&para);
  mctl_set_cr(&para);

  size = mctl_calc_rank_size(&para.ranks[0]);
  if (para.dual_rank)
    size *= 2;

  h3_dram_cfg.row_bits = para.ranks[0].row_bits;
  h3_dram_cfg.bank_bits = para.ranks[0].bank_bits;
  h3_dram_cfg.page_size = para.ranks[0].page_size;
  h3_dram_cfg.dual_rank = para.dual_rank;
  h3_dram_cfg.bus_full_width = para.bus_full_width;

  return size;
}

#endif // AWBM_PLATFORM_h3
