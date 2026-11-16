// DRAM controller bring-up for the Allwinner H616, used by the SD-card SPL
// (h616_spl.c). See h616_dram.h for the interface and the caveats.
//
// Port of the u-boot driver
//   arch/arm/mach-sunxi/dram_sun50i_h616.c            (init sequence)
//   arch/arm/mach-sunxi/dram_timings/h616_ddr3_1333.c (DDR3-1333 timings)
//   arch/arm/mach-sunxi/dram_timings/h616_lpddr4_2133.c (LPDDR4-2133 timings)
//   arch/arm/mach-sunxi/dram_dw_helpers.c             (rank/width/size detect)
//   arch/arm/mach-sunxi/dram_helpers.c                (register waits, memtest)
//   arch/arm/include/asm/arch-sunxi/dram_sun50i_h616.h (register layouts)
// GPL-2.0+ (C) 2015 Hans de Goede, (C) 2017-2020 Jernej Skrabec, Icenowy
// Zheng. The driver carries the two memory types the boards of this tree
// have: DDR3-1333 (u-boot CONFIG_SUNXI_DRAM_H616_DDR3_1333, the OrangePi
// Zero2 and the X96Q) and LPDDR4-2133 (CONFIG_SUNXI_DRAM_H616_LPDDR4, the
// OrangePi Zero 2W and Zero 3). u-boot's runtime switch on dram_t->type is
// the compile-time AWBM_H616_DRAM_LPDDR4 knob of the board file here, so
// every image carries exactly its own path. The LPDDR3 and DDR4 branches
// of the u-boot driver are left out.
//
// Three adaptations for this environment, all deliberate:
//  - u-boot's panic()/debug() become spl_fatal()/nothing, and
//    mctl_await_completion() is bounded by an iteration count instead of
//    timer_get_us(), because the SPL has no timer running.
//  - No 64-bit runtime arithmetic: this toolchain has no AArch32 libgcc for
//    -mcpu=cortex-a53, so a 64-bit division by a variable would be an
//    undefined symbol. u-boot's 1ULL << (cols + rows + 3) shifts fold to
//    constants here (the loop bounds are constant), and the size arithmetic
//    is done in 32 bits, which is enough for the sizes the H616 maps.
//  - The training/detection helpers take the board parameters as const data
//    (u-boot's mctl_phy_bit_delay_compensation() shifts the caller's
//    dram_para fields, which is impossible with a const pointer; the field
//    indexing is spelled out here instead).

#ifdef AWBM_PLATFORM_h616

#include "h616_dram.h"
#include "h616_spl.h"

#include "h616_spl_ccu.h"  // ccu.h, in the SPL's plain-address spelling
#include "system.h"
#include "util.h"

#include <stdbool.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// Volatile MMIO access, and the read-modify-write helpers u-boot uses under
// these names.
// ---------------------------------------------------------------------------

// Volatile MMIO access comes from h616_spl.h (rd32/wr32); the
// read-modify-write helpers u-boot uses under these names are defined here.
#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))
#define clrbits_le32(addr, mask) wr32(addr, rd32(addr) & ~(uint32_t)(mask))
#define clrsetbits_le32(addr, clear, set)                                      \
  wr32(addr, (rd32(addr) & ~(uint32_t)(clear)) | (uint32_t)(set))

// Full data barrier: the DRAM controller/PHY/MBUS blocks live on other clock
// domains, so every write has to reach the device before the next access.
static inline void dmb(void) { __asm__ __volatile__("dmb sy" ::: "memory"); }

// ---------------------------------------------------------------------------
// Register layouts, byte-exact copies of u-boot's dram_sun50i_h616.h structs
// (the padding arrays carry the offsets; the names are the ones the vendor
// boot0/libdram disassembly uses).
// ---------------------------------------------------------------------------

struct mctl_com_reg {
  uint32_t cr;                // 0x000 control register
  uint8_t reserved_0x004[4];  // 0x004
  uint32_t unk_0x008;         // 0x008
  uint32_t tmr;               // 0x00c bandwidth window timer
  uint8_t reserved_0x010[4];  // 0x010
  uint32_t unk_0x014;         // 0x014
  uint8_t reserved_0x018[8];  // 0x018
  uint32_t maer0;             // 0x020 master enable register 0
  uint32_t maer1;             // 0x024 master enable register 1
  uint32_t maer2;             // 0x028 master enable register 2
  uint8_t reserved_0x02c[36]; // 0x02c
  uint32_t unk_0x050;         // 0x050 - u-boot's mctl_ctrl_init() writes 1
                              //         here for LPDDR4 and nothing else
  uint8_t reserved_0x054[428];// 0x054
  uint32_t bwcr;              // 0x200 bandwidth control register
  uint8_t reserved_0x204[12]; // 0x204
  struct {                     // 0x210 + index * 0x10: 41 MBUS ports
    uint32_t cfg0;
    uint32_t cfg1;
    uint8_t reserved_0x8[8];
  } master[41];
  uint8_t reserved_0x4a0[96]; // 0x4a0
  uint32_t unk_0x500;         // 0x500 - writes to this register are what
                              //         makes the DRAM controller and the
                              //         PHY MMIO window accessible
};

struct mctl_ctl_reg {
  uint32_t mstr;              // 0x000 master register
  uint32_t statr;             // 0x004
  uint32_t mstr1;             // 0x008
  uint32_t clken;             // 0x00c - "enables access of mctl_ctl regs"
  uint32_t mrctrl0;           // 0x010 mode register control
  uint32_t mrctrl1;           // 0x014 mode register value
  uint32_t mrstatr;           // 0x018
  uint32_t mrctrl2;           // 0x01c
  uint32_t derateen;          // 0x020
  uint32_t derateint;         // 0x024
  uint8_t reserved_0x028[8];  // 0x028
  uint32_t pwrctl;            // 0x030
  uint32_t pwrtmg;            // 0x034
  uint32_t hwlpctl;           // 0x038
  uint8_t reserved_0x03c[20]; // 0x03c
  uint32_t rfshctl0;          // 0x050
  uint32_t rfshctl1;          // 0x054
  uint8_t reserved_0x058[8];  // 0x05c
  uint32_t rfshctl3;          // 0x060
  uint32_t rfshtmg;           // 0x064
  uint8_t reserved_0x068[104];// 0x068 (reserved for ECC/CRC)
  uint32_t init[8];           // 0x0d0 SDRAM init command sequence
  uint32_t dimmctl;           // 0x0f0
  uint32_t rankctl;           // 0x0f4
  uint8_t reserved_0x0f8[8];  // 0x0f8
  uint32_t dramtmg[17];       // 0x100 DRAM timing registers
  uint8_t reserved_0x144[60]; // 0x144
  uint32_t zqctl[3];          // 0x180
  uint32_t zqstat;            // 0x18c
  uint32_t dfitmg0;           // 0x190
  uint32_t dfitmg1;           // 0x194
  uint32_t dfilpcfg[2];       // 0x198
  uint32_t dfiupd[3];         // 0x1a0
  uint32_t reserved_0x1ac;    // 0x1ac
  uint32_t dfimisc;           // 0x1b0
  uint32_t dfitmg2;           // 0x1b4
  uint32_t dfitmg3;           // 0x1b8
  uint32_t dfistat;           // 0x1bc DFI status (bit 0 = DFI init done)
  uint32_t dbictl;            // 0x1c0
  uint8_t reserved_0x1c4[60]; // 0x1c4
  uint32_t addrmap[12];       // 0x200 address mapping
  uint8_t reserved_0x230[16]; // 0x230
  uint32_t odtcfg;            // 0x240
  uint32_t odtmap;            // 0x244
  uint8_t reserved_0x248[8];  // 0x248
  uint32_t sched[2];          // 0x250
  uint8_t reserved_0x258[180];// 0x258
  uint32_t dbgcmd;            // 0x30c
  uint32_t dbgstat;           // 0x310
  uint8_t reserved_0x314[12]; // 0x314
  uint32_t swctl;             // 0x320 software command register
  uint32_t swstat;            // 0x324 software command status (bit 0 = done)
  uint8_t reserved_0x328[7768];// 0x328 - the controller has four channel
  uint32_t unk_0x2180;        // 0x2180 blocks; the per-channel copies of
  uint8_t reserved_0x2184[188];//0x2184 zqctl/dfitmg1/rfshctl3/dfimisc/odtcfg
  uint32_t unk_0x2240;        // 0x2240 are programmed for all of them, as
  uint8_t reserved_0x2244[3900];//0x2244 the vendor software does.
  uint32_t unk_0x3180;        // 0x3180
  uint8_t reserved_0x3184[188];//0x3184
  uint32_t unk_0x3240;        // 0x3240
  uint8_t reserved_0x3244[3900];//0x3244
  uint32_t unk_0x4180;        // 0x4180
  uint8_t reserved_0x4184[188];//0x4184
  uint32_t unk_0x4240;        // 0x4240
};

#define MCTL ((volatile struct mctl_ctl_reg *)(uintptr_t)H616_DRAM_CTL0_BASE)
#define MCTL_COM                                                     \
  ((volatile struct mctl_com_reg *)(uintptr_t)H616_DRAM_COM_BASE)

// DRAM PHY MMIO window. Accessible only after mctl_ctrl_init() enabled it
// through MCTL_COM->unk_0x500 (u-boot: "this write seems to enable PHY MMIO
// region").
#define PHY0(offset) (H616_DRAM_PHY0_BASE + (offset))

// The R_PRCM registers of the DRAM bring-up (u-boot CCU_PRCM_RES_CAL_CTRL /
// CCU_PRCM_OHMS240, R_PRCM offsets 0x310 / 0x318).
#define PRCM_RES_CAL_CTRL_REG (H616_PRCM_BASE + 0x310)
#define PRCM_OHMS240_CTRL_REG (H616_PRCM_BASE + 0x318)

// Controller register fields (u-boot dram_sun50i_h616.h).
#define MSTR_DEVICETYPE_DDR3 BIT(0)
#define MSTR_DEVICETYPE_LPDDR4 BIT(5) // the type field of the LPDDR4 sets
#define MSTR_2TMODE BIT(10)
#define MSTR_BUSWIDTH_FULL (0 << 12)
#define MSTR_BUSWIDTH_HALF (1 << 12)
#define MSTR_ACTIVE_RANKS(ranks) (((ranks) == 2) ? (3u << 24) : (1u << 24))
#define MSTR_BURST_LENGTH(len) (((len) >> 1) << 16)

// Training steps, selected through the board parameter TPR10.
#define TPR10_CA_BIT_DELAY BIT(16)
#define TPR10_DX_BIT_DELAY0 BIT(17)
#define TPR10_DX_BIT_DELAY1 BIT(18)
#define TPR10_WRITE_LEVELING BIT(20)
#define TPR10_READ_CALIBRATION BIT(21)
#define TPR10_READ_TRAINING BIT(22)
#define TPR10_WRITE_TRAINING BIT(23)
// u-boot tests BIT(30) of TPR10 to switch the bit delay compensation to the
// field encoding the LPDDR3/LPDDR4 boot0 parameter sets use. None of the
// DDR3-1333 parameter sets of this framework's boards sets it.
#define TPR10_ALT_FIELD_ENCODING BIT(30)

// Board DRAM parameters; the field names are u-boot's struct dram_para ones,
// the values come from the AWBM_H616_DRAM_* knobs in h616_dram.h.
struct dram_para {
  uint32_t clk; // DRAM clock in MHz
  uint32_t dx_odt, dx_dri, ca_dri, odt_en;
  uint32_t tpr0, tpr2, tpr6, tpr10, tpr11, tpr12;
};

// The configuration the last h616_dram_init() detected.
static struct h616_dram_config sDRAMConfig;

// DRAM clock in MHz (for the ns -> controller cycle conversion).
#define DRAM_CLK_MHZ AWBM_H616_DRAM_CLK

#define MAX(a, b) ((a) > (b) ? (a) : (b))

// A time in nanoseconds in controller clock cycles. The controller runs at
// half the DRAM clock rate (DDR), u-boot ns_to_t().
static inline uint32_t ns_to_t(uint32_t nanoseconds) {
  const uint32_t ctrl_freq = DRAM_CLK_MHZ / 2;
  return (ctrl_freq * nanoseconds + 999) / 1000;
}

// Wait until (register & mask) == value. u-boot mctl_await_completion()
// allows 1 s; the SPL has no timer, so the bound is an iteration count,
// which at the 24 MHz the SPL runs at is on the order of seconds. Reaching
// it means the DRAM blocks stopped answering (reset not released, clock off,
// or dead memory), which is fatal - the SPL says so on the console.
static void mctl_await_completion(volatile uint32_t* reg, uint32_t mask,
                                  uint32_t value) {
  uint32_t remaining = 40000000u;

  while ((*reg & mask) != value) {
    if (remaining-- == 0)
      spl_fatal("DRAM register", (uint32_t)(uintptr_t)reg);
  }
}

// ---------------------------------------------------------------------------
// MBUS QoS / bandwidth limiting for every master (u-boot
// mctl_set_master_priority(), values from the vendor boot0). Not strictly
// required for DRAM to work, but without it every peripheral of the
// framework (DMA, DE, USB, ...) runs with the reset QoS.
// ---------------------------------------------------------------------------

#define MBUS_QOS_LOWEST 0
#define MBUS_QOS_LOW 1
#define MBUS_QOS_HIGH 2
#define MBUS_QOS_HIGHEST 3

static void mbus_configure_port(uint8_t port, bool bwlimit, bool priority,
                                uint8_t qos, uint8_t waittime, uint8_t acs,
                                uint16_t bwl0, uint16_t bwl1, uint16_t bwl2) {
  const uint32_t cfg0 = ((bwlimit ? (1u << 0) : 0u) |
                         (priority ? (1u << 1) : 0u) | ((qos & 0x3) << 2) |
                         ((waittime & 0xf) << 4) | ((acs & 0xff) << 8) |
                         ((uint32_t)bwl0 << 16));
  const uint32_t cfg1 = ((uint32_t)bwl2 << 16) | (bwl1 & 0xffff);

  wr32(&MCTL_COM->master[port].cfg0, cfg0);
  wr32(&MCTL_COM->master[port].cfg1, cfg1);
}

#define MBUS_CONF(port, priority, qos, acs, bwl0, bwl1, bwl2)                 \
  mbus_configure_port(port, true, priority, MBUS_QOS_##qos, 0, acs, bwl0,     \
                      bwl1, bwl2)

static void mctl_set_master_priority(void) {
  // Enable the bandwidth limit windows, window size 1 us.
  wr32(&MCTL_COM->tmr, 399);
  wr32(&MCTL_COM->bwcr, BIT(16));

  MBUS_CONF(0, false, HIGHEST, 0, 256, 128, 100);
  MBUS_CONF(1, false, HIGH, 0, 1536, 1400, 256);
  MBUS_CONF(2, false, HIGHEST, 0, 512, 256, 96);
  MBUS_CONF(3, false, HIGH, 0, 256, 100, 80);
  MBUS_CONF(4, false, HIGH, 2, 8192, 5500, 5000);
  MBUS_CONF(5, false, HIGH, 2, 100, 64, 32);
  MBUS_CONF(6, false, HIGH, 2, 100, 64, 32);
  MBUS_CONF(8, false, HIGH, 0, 256, 128, 64);
  MBUS_CONF(11, false, HIGH, 0, 256, 128, 100);
  MBUS_CONF(14, false, HIGH, 0, 1024, 256, 64);
  MBUS_CONF(16, false, HIGHEST, 6, 8192, 2800, 2400);
  MBUS_CONF(21, false, HIGHEST, 6, 2048, 768, 512);
  MBUS_CONF(22, false, HIGH, 0, 256, 128, 100);
  MBUS_CONF(25, true, HIGHEST, 0, 100, 64, 32);
  MBUS_CONF(26, false, HIGH, 2, 8192, 5500, 5000);
  MBUS_CONF(37, false, HIGH, 0, 256, 128, 64);
  MBUS_CONF(38, false, HIGH, 2, 100, 64, 32);
  MBUS_CONF(39, false, HIGH, 2, 8192, 5500, 5000);
  MBUS_CONF(40, false, HIGH, 2, 100, 64, 32);

  dmb();
}

// ---------------------------------------------------------------------------
// Clock and reset bring-up (u-boot mctl_sys_init()). This is what makes the
// DRAM/MBUS/PHY register windows answer at all: PLL_DDR0, the DRAM mod clock
// and gate, the MBUS clock and reset, the controller clock enable hack.
// ---------------------------------------------------------------------------

static void mctl_sys_init(uint32_t clk_rate) {
  clrbits_le32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_ENABLE);
  clrbits_le32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_RESET);
  clrbits_le32(CCU_H616_DRAM_BGR_REG, CCU_H616_GATE_ENABLE);
  udelay(5);
  clrbits_le32(CCU_H616_DRAM_BGR_REG, CCU_H616_GATE_RESET);
  clrbits_le32(CCU_H616_PLL_DDR0_CTRL_REG, CCU_H616_PLL_ENABLE);
  clrbits_le32(CCU_H616_DRAM_CLK_REG, CCU_H616_DRAM_CLK_MODULE_RESET);

  udelay(5);

  // PLL_DDR0 to twice the DRAM clock rate, from the 24 MHz oscillator
  // (manual 5.3.5.73: output = 24 MHz * N, 2 <= N <= 255).
  wr32(CCU_H616_PLL_DDR0_CTRL_REG,
       CCU_H616_PLL_ENABLE | CCU_H616_PLL_LOCK_ENABLE |
           CCU_H616_PLL_OUTPUT_ENABLE |
           CCU_H616_PLL_FACTOR_N(clk_rate * 2 / 24));
  mctl_await_completion((volatile uint32_t *)(uintptr_t)CCU_H616_PLL_DDR0_CTRL_REG,
                        CCU_H616_PLL_LOCK, CCU_H616_PLL_LOCK);

  // DRAM mod clock: source PLL_DDR0, divider 1 (manual 5.3.5.1); then
  // release the module reset and open the module gate (manual 5.3.5.72).
  wr32(CCU_H616_DRAM_CLK_REG, CCU_H616_DRAM_CLK_SRC_PLL_DDR0);
  wr32(CCU_H616_DRAM_BGR_REG, CCU_H616_GATE_RESET);
  udelay(5);
  setbits_le32(CCU_H616_DRAM_BGR_REG, CCU_H616_GATE_ENABLE);

  // No MBUS master may talk to the DRAM while the PHY comes up.
  wr32(&MCTL_COM->maer0, 0);
  wr32(&MCTL_COM->maer1, 0);
  wr32(&MCTL_COM->maer2, 0);

  setbits_le32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_RESET);
  setbits_le32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_ENABLE);

  clrbits_le32(&MCTL_COM->unk_0x500, BIT(25));

  setbits_le32(CCU_H616_DRAM_CLK_REG, CCU_H616_DRAM_CLK_MODULE_RESET);
  udelay(5);

  // "Unknown hack, which enables access of mctl_ctl regs" (u-boot).
  wr32(&MCTL->clken, 0x8000);
}

// ---------------------------------------------------------------------------
// SDRAM address mapping (u-boot mctl_set_addrmap()): rank, bank, column and
// row bit positions in the DRAM address space.
// ---------------------------------------------------------------------------

static void mctl_set_addrmap(const struct h616_dram_config* config) {
  uint8_t cols = config->cols;
  uint8_t rows = config->rows;
  uint8_t ranks = config->ranks;

  if (!config->bus_full_width)
    cols -= 1;

  // Ranks.
  if (ranks == 2)
    MCTL->addrmap[0] = rows + cols - 3;
  else
    MCTL->addrmap[0] = 0x1F;

  // Banks, hardcoded to 8 banks.
  MCTL->addrmap[1] = (cols - 2) | ((cols - 2) << 8) | ((cols - 2) << 16);

  // Columns.
  MCTL->addrmap[2] = 0;
  switch (cols) {
  case 7:
    MCTL->addrmap[3] = 0x1F1F1F00;
    MCTL->addrmap[4] = 0x1F1F;
    break;
  case 8:
    MCTL->addrmap[3] = 0x1F1F0000;
    MCTL->addrmap[4] = 0x1F1F;
    break;
  case 9:
    MCTL->addrmap[3] = 0x1F000000;
    MCTL->addrmap[4] = 0x1F1F;
    break;
  case 10:
    MCTL->addrmap[3] = 0;
    MCTL->addrmap[4] = 0x1F1F;
    break;
  case 11:
    MCTL->addrmap[3] = 0;
    MCTL->addrmap[4] = 0x1F00;
    break;
  case 12:
    MCTL->addrmap[3] = 0;
    MCTL->addrmap[4] = 0;
    break;
  default:
    spl_fatal("DRAM: bad column count", cols);
  }

  // Rows.
  MCTL->addrmap[5] = (cols - 3) | ((cols - 3) << 8) | ((cols - 3) << 16) |
                     ((cols - 3) << 24);
  switch (rows) {
  case 13:
    MCTL->addrmap[6] = (cols - 3) | 0x0F0F0F00;
    MCTL->addrmap[7] = 0x0F0F;
    break;
  case 14:
    MCTL->addrmap[6] = (cols - 3) | ((cols - 3) << 8) | 0x0F0F0000;
    MCTL->addrmap[7] = 0x0F0F;
    break;
  case 15:
    MCTL->addrmap[6] = (cols - 3) | ((cols - 3) << 8) | ((cols - 3) << 16) |
                       0x0F000000;
    MCTL->addrmap[7] = 0x0F0F;
    break;
  case 16:
    MCTL->addrmap[6] = (cols - 3) | ((cols - 3) << 8) | ((cols - 3) << 16) |
                       ((cols - 3) << 24);
    MCTL->addrmap[7] = 0x0F0F;
    break;
  case 17:
    MCTL->addrmap[6] = (cols - 3) | ((cols - 3) << 8) | ((cols - 3) << 16) |
                       ((cols - 3) << 24);
    MCTL->addrmap[7] = (cols - 3) | 0x0F00;
    break;
  case 18:
    MCTL->addrmap[6] = (cols - 3) | ((cols - 3) << 8) | ((cols - 3) << 16) |
                       ((cols - 3) << 24);
    MCTL->addrmap[7] = (cols - 3) | ((cols - 3) << 8);
    break;
  default:
    spl_fatal("DRAM: bad row count", rows);
  }

  // Bank groups, DDR4 only.
  MCTL->addrmap[8] = 0x3F3F;
}

// The DQ<->DQS pin mapping the PHY uses (u-boot's CONFIG_DRAM_SUNXI_PHY_
// ADDR_MAP_0 table, the default for the H616 family: SUN50I_GEN_H6 selects
// map 0, Kconfig). It is the byte-permuted wiring of the Zero2-class boards;
// map 1 is the alternative board wiring, select it with
// AWBM_H616_DRAM_PHY_MAP1 in the board file (it is an override knob of its
// section 7). u-boot has one map pair PER MEMORY TYPE (the vendor boot0 of
// each type wires the pads differently), so the table depends on
// AWBM_H616_DRAM_LPDDR4 as well.
#if AWBM_H616_DRAM_LPDDR4
#ifdef AWBM_H616_DRAM_PHY_MAP1
static const uint8_t phy_init[] = {
    0x03, 0x00, 0x17, 0x05, 0x02, 0x19, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x01,
    0x18, 0x04, 0x1a};
#else
static const uint8_t phy_init[] = {
    0x02, 0x00, 0x17, 0x05, 0x04, 0x19, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x01,
    0x18, 0x03, 0x1a};
#endif
#else // DDR3
#ifdef AWBM_H616_DRAM_PHY_MAP1
static const uint8_t phy_init[] = {
    0x08, 0x02, 0x12, 0x05, 0x15, 0x17, 0x18, 0x0b, 0x14, 0x07, 0x04, 0x13,
    0x0c, 0x00, 0x16, 0x1a, 0x0a, 0x11, 0x03, 0x10, 0x0e, 0x01, 0x0d, 0x19,
    0x06, 0x09, 0x0f};
#else
static const uint8_t phy_init[] = {
    0x07, 0x0b, 0x02, 0x16, 0x0d, 0x0e, 0x14, 0x19, 0x0a, 0x15, 0x03, 0x13,
    0x04, 0x0c, 0x10, 0x06, 0x0f, 0x11, 0x1a, 0x01, 0x12, 0x17, 0x00, 0x08,
    0x09, 0x05, 0x18};
#endif
#endif // AWBM_H616_DRAM_LPDDR4
#define PHY_INIT_COUNT (sizeof(phy_init) / sizeof(phy_init[0]))

// Output driver impedance / termination per DQ byte lane and for the
// command/address lines: each byte of dx_dri / ca_dri / dx_odt carries the
// code for one lane, and the PHY has one register per signal of a lane.
#define MASK_BYTE(reg, nr) (((reg) >> ((nr) * 8)) & 0x1f)

static void mctl_phy_configure_odt(const struct dram_para* para) {
  uint32_t val;
#if AWBM_H616_DRAM_LPDDR4
  // u-boot's LPDDR4 case: one register per DQ byte group takes BIT(4)
  // instead of BIT(5) (undocumented, only the LPDDR4 boot0 writes it), the
  // SECOND register of every driver-impedance pair takes the fixed code
  // 0x04040404, from which MASK_BYTE() yields 4 for every lane, and the
  // second register of every ODT pair takes 0, i.e. LPDDR4 terminates
  // nothing on those signals.
  const uint32_t dri_hi = 0x04040404;
  const uint32_t odt_hi = 0;

  clrsetbits_le32(PHY0(0x390), BIT(5), BIT(4));
  clrsetbits_le32(PHY0(0x3d0), BIT(5), BIT(4));
  clrsetbits_le32(PHY0(0x410), BIT(5), BIT(4));
  clrsetbits_le32(PHY0(0x450), BIT(5), BIT(4));
#else
  // DDR3: both registers of a pair take the code of the same lane, which is
  // what the writes below did before the LPDDR4 path existed.
  const uint32_t dri_hi = para->dx_dri;
  const uint32_t odt_hi = para->dx_odt;
#endif

  val = para->dx_dri;
  wr32(PHY0(0x388), MASK_BYTE(val, 0));
  wr32(PHY0(0x38c), MASK_BYTE(dri_hi, 0));
  wr32(PHY0(0x3c8), MASK_BYTE(val, 1));
  wr32(PHY0(0x3cc), MASK_BYTE(dri_hi, 1));
  wr32(PHY0(0x408), MASK_BYTE(val, 2));
  wr32(PHY0(0x40c), MASK_BYTE(dri_hi, 2));
  wr32(PHY0(0x448), MASK_BYTE(val, 3));
  wr32(PHY0(0x44c), MASK_BYTE(dri_hi, 3));

  val = para->ca_dri;
  wr32(PHY0(0x340), MASK_BYTE(val, 0));
  wr32(PHY0(0x344), MASK_BYTE(val, 0));
  wr32(PHY0(0x348), MASK_BYTE(val, 1));
  wr32(PHY0(0x34c), MASK_BYTE(val, 1));

  val = para->dx_odt;
  wr32(PHY0(0x380), MASK_BYTE(val, 0));
  wr32(PHY0(0x384), MASK_BYTE(odt_hi, 0));
  wr32(PHY0(0x3c0), MASK_BYTE(val, 1));
  wr32(PHY0(0x3c4), MASK_BYTE(odt_hi, 1));
  wr32(PHY0(0x400), MASK_BYTE(val, 2));
  wr32(PHY0(0x404), MASK_BYTE(odt_hi, 2));
  wr32(PHY0(0x440), MASK_BYTE(val, 3));
  wr32(PHY0(0x444), MASK_BYTE(odt_hi, 3));

  dmb();
}


// ---------------------------------------------------------------------------
// PHY training (u-boot mctl_phy_*()). All of these run against the PHY MMIO
// window, which mctl_ctrl_init() has to enable first.
// ---------------------------------------------------------------------------

// DQS write leveling: the PHY measures the DQS trace length of every byte
// lane while the controller drives CLK and the DQ lines are terminated. The
// measured delays must be inside the (0, 0x3f) range, 0 and 0x3f mean that
// no delay was found.
static bool mctl_phy_write_leveling(const struct h616_dram_config* config) {
  bool result = true;
  uint32_t val;
  // The mode register values the PHY writes during leveling. DDR3: MR2 with
  // the write-leveling-enable bit. LPDDR4: u-boot's 0x1b/0 pair - the
  // vendor LPDDR4 boot0 has no write-leveling mode for this IP (u-boot
  // carries the same "check if this is possible at all" TODO), so no LPDDR4
  // parameter set of this tree enables TPR10_WRITE_LEVELING.
#if AWBM_H616_DRAM_LPDDR4
  const uint32_t wl_mr_value = 0x1b, wl_mr_ctrl = 0;
#else
  const uint32_t wl_mr_value = 4, wl_mr_ctrl = 0x40;
#endif

  clrsetbits_le32(PHY0(8), 0xc0, 0x80);

  // The mode register values the PHY writes during leveling.
  wr32(PHY0(0xc), wl_mr_value);
  wr32(PHY0(0x10), wl_mr_ctrl);

  setbits_le32(PHY0(8), 4);

  val = config->bus_full_width ? 0xf : 3;
  mctl_await_completion((volatile uint32_t*)PHY0(0x188), val, val);

  clrbits_le32(PHY0(8), 4);

  val = rd32(PHY0(0x258));
  if (val == 0 || val == 0x3f)
    result = false;
  val = rd32(PHY0(0x25c));
  if (val == 0 || val == 0x3f)
    result = false;
  val = rd32(PHY0(0x318));
  if (val == 0 || val == 0x3f)
    result = false;
  val = rd32(PHY0(0x31c));
  if (val == 0 || val == 0x3f)
    result = false;

  clrbits_le32(PHY0(8), 0xc0);

  if (config->ranks == 2) {
    clrsetbits_le32(PHY0(8), 0xc0, 0x40);

    setbits_le32(PHY0(8), 4);

    // The completion mask of THIS pass: 0x188 reports one bit per byte lane
    // of the leveling state machine, so the mask is the bus width again, not
    // the last measured delay read above (that one carries bits 4..5, which
    // 0x188 never sets - the wait would then always run into its bound).
    val = config->bus_full_width ? 0xf : 3;

    mctl_await_completion((volatile uint32_t*)PHY0(0x188), val, val);

    clrbits_le32(PHY0(8), 4);
  }

  clrbits_le32(PHY0(8), 0xc0);

  return result;
}

// RX DQS gate calibration: the PHY searches the window in which the read
// DQS strobe arrives (one bit lane group at a time) and reports the widest
// window it found; the maximum of the four result registers is written back
// as the sample point offset. The loop ends either with all lanes done
// (== val) or with the error bit (0x20) set.
//
// u-boot lets this loop run unbounded; the SPL bounds it, because a broken
// board must produce a console message, not silence.
static bool mctl_phy_read_calibration(const struct h616_dram_config* config) {
  bool result = true;
  uint32_t val, tmp, attempts;
  volatile uint32_t* status = (volatile uint32_t*)PHY0(0x184);

  clrsetbits_le32(PHY0(8), 0x30, 0x20);

  setbits_le32(PHY0(8), 1);

  val = config->bus_full_width ? 0xf : 3;

  attempts = 40000000u;
  while ((*status & val) != val) {
    if (*status & 0x20) {
      result = false;
      break;
    }
    if (attempts-- == 0)
      spl_fatal("DRAM: read calibration", 0);
  }

  clrbits_le32(PHY0(8), 1);

  clrbits_le32(PHY0(8), 0x30);

  if (config->ranks == 2) {
    clrsetbits_le32(PHY0(8), 0x30, 0x10);

    setbits_le32(PHY0(8), 1);

    attempts = 40000000u;
    while ((*status & val) != val) {
      if (*status & 0x20) {
        result = false;
        break;
      }
      if (attempts-- == 0)
        spl_fatal("DRAM: read calibration rank 2", 0);
    }

    clrbits_le32(PHY0(8), 1);
  }

  clrbits_le32(PHY0(8), 0x30);

  val = rd32(PHY0(0x274)) & 7;
  tmp = rd32(PHY0(0x26c)) & 7;
  if (val < tmp)
    val = tmp;
  tmp = rd32(PHY0(0x32c)) & 7;
  if (val < tmp)
    val = tmp;
  tmp = rd32(PHY0(0x334)) & 7;
  if (val < tmp)
    val = tmp;
  clrsetbits_le32(PHY0(0x38), 0x7, (val + 2) & 7);

  setbits_le32(PHY0(4), 0x20);

  return result;
}

// Read DQ/DQS delay line training. The PHY walks the read delay lines
// (0x190/0x198 select the rank and the training mode) and reports the start
// and the end of the window for every line in the pairs of result registers
// below; a window narrower than 6 delay steps is a failure.
static bool mctl_phy_read_training(const struct h616_dram_config* config) {
  uint32_t val1, val2, *ptr1, *ptr2;
  bool result = true;
  int i;

#if AWBM_H616_DRAM_LPDDR4
  // u-boot's LPDDR4 case: the read training of LPDDR4 starts from a zeroed
  // window register pair.
  wr32(PHY0(0x800), 0);
  wr32(PHY0(0x81c), 0);
#endif
  clrsetbits_le32(PHY0(0x198), 3, 2);
  clrsetbits_le32(PHY0(0x804), 0x3f, 0xf);
  clrsetbits_le32(PHY0(0x808), 0x3f, 0xf);
  clrsetbits_le32(PHY0(0xa04), 0x3f, 0xf);
  clrsetbits_le32(PHY0(0xa08), 0x3f, 0xf);

  setbits_le32(PHY0(0x190), 6);
  setbits_le32(PHY0(0x190), 1);

  mctl_await_completion((volatile uint32_t*)PHY0(0x840), 0xc, 0xc);
  if (rd32(PHY0(0x840)) & 3)
    result = false;

  if (config->bus_full_width) {
    mctl_await_completion((volatile uint32_t*)PHY0(0xa40), 0xc, 0xc);
    if (rd32(PHY0(0xa40)) & 3)
      result = false;
  }

  ptr1 = (uint32_t*)PHY0(0x898);
  ptr2 = (uint32_t*)PHY0(0x850);
  for (i = 0; i < 9; i++) {
    val1 = ptr1[i];
    val2 = ptr2[i];
    if (val1 - val2 <= 6)
      result = false;
  }
  ptr1 = (uint32_t*)PHY0(0x8bc);
  ptr2 = (uint32_t*)PHY0(0x874);
  for (i = 0; i < 9; i++) {
    val1 = ptr1[i];
    val2 = ptr2[i];
    if (val1 - val2 <= 6)
      result = false;
  }

  if (config->bus_full_width) {
    ptr1 = (uint32_t*)PHY0(0xa98);
    ptr2 = (uint32_t*)PHY0(0xa50);
    for (i = 0; i < 9; i++) {
      val1 = ptr1[i];
      val2 = ptr2[i];
      if (val1 - val2 <= 6)
        result = false;
    }
    ptr1 = (uint32_t*)PHY0(0xabc);
    ptr2 = (uint32_t*)PHY0(0xa74);
    for (i = 0; i < 9; i++) {
      val1 = ptr1[i];
      val2 = ptr2[i];
      if (val1 - val2 <= 6)
        result = false;
    }
  }

  clrbits_le32(PHY0(0x190), 3);

  if (config->ranks == 2) {
    clrsetbits_le32(PHY0(0x198), 3, 2);

    setbits_le32(PHY0(0x190), 6);
    setbits_le32(PHY0(0x190), 1);

    // The rank is selected by PHY0(0x198) bits[1:0] alone: the PHY has ONE
    // read-training status register per byte group, 0x840 / 0xa40, and both
    // rank passes poll it (0x8e0 is the WRITE training status, which the
    // read-training state machine never sets - polling it always runs into
    // the wait bound). u-boot and the A523 port poll 0x840/0xa40 here too.
    mctl_await_completion((volatile uint32_t*)PHY0(0x840), 0xc, 0xc);
    if (rd32(PHY0(0x840)) & 3)
      result = false;

    if (config->bus_full_width) {
      mctl_await_completion((volatile uint32_t*)PHY0(0xa40), 0xc, 0xc);
      if (rd32(PHY0(0xa40)) & 3)
        result = false;
    }

    clrbits_le32(PHY0(0x190), 3);
  }

  clrbits_le32(PHY0(0x198), 3);

  return result;
}

// Write DQ/DQS delay line training; same structure as the read training, on
// the write delay lines and the second set of result registers.
static bool mctl_phy_write_training(const struct h616_dram_config* config) {
  uint32_t val1, val2, *ptr1, *ptr2;
  bool result = true;
  int i;

  wr32(PHY0(0x134), 0);
  wr32(PHY0(0x138), 0);
  wr32(PHY0(0x19c), 0);
  wr32(PHY0(0x1a0), 0);

  clrsetbits_le32(PHY0(0x198), 0xc, 8);

  setbits_le32(PHY0(0x190), 0x10);
  setbits_le32(PHY0(0x190), 0x20);

  mctl_await_completion((volatile uint32_t*)PHY0(0x8e0), 3, 3);
  if (rd32(PHY0(0x8e0)) & 0xc)
    result = false;

  if (config->bus_full_width) {
    mctl_await_completion((volatile uint32_t*)PHY0(0xae0), 3, 3);
    if (rd32(PHY0(0xae0)) & 0xc)
      result = false;
  }

  ptr1 = (uint32_t*)PHY0(0x938);
  ptr2 = (uint32_t*)PHY0(0x8f0);
  for (i = 0; i < 9; i++) {
    val1 = ptr1[i];
    val2 = ptr2[i];
    if (val1 - val2 <= 6)
      result = false;
  }
  ptr1 = (uint32_t*)PHY0(0x95c);
  ptr2 = (uint32_t*)PHY0(0x914);
  for (i = 0; i < 9; i++) {
    val1 = ptr1[i];
    val2 = ptr2[i];
    if (val1 - val2 <= 6)
      result = false;
  }

  if (config->bus_full_width) {
    ptr1 = (uint32_t*)PHY0(0xb38);
    ptr2 = (uint32_t*)PHY0(0xaf0);
    for (i = 0; i < 9; i++) {
      val1 = ptr1[i];
      val2 = ptr2[i];
      if (val1 - val2 <= 6)
        result = false;
    }
    ptr1 = (uint32_t*)PHY0(0xb5c);
    ptr2 = (uint32_t*)PHY0(0xb14);
    for (i = 0; i < 9; i++) {
      val1 = ptr1[i];
      val2 = ptr2[i];
      if (val1 - val2 <= 6)
        result = false;
    }
  }

  clrbits_le32(PHY0(0x190), 0x60);

  if (config->ranks == 2) {
    clrsetbits_le32(PHY0(0x198), 0xc, 4);

    setbits_le32(PHY0(0x190), 0x10);
    setbits_le32(PHY0(0x190), 0x20);

    // Same as in the read training: the rank is PHY0(0x198) bits[3:2] only,
    // and the write-training status of BOTH ranks is 0x8e0 / 0xae0 (0x890 is
    // a delay-result register next to the 0x898 window end, it never reaches
    // the "done" bits - the wait would always run into its bound).
    mctl_await_completion((volatile uint32_t*)PHY0(0x8e0), 3, 3);
    if (rd32(PHY0(0x8e0)) & 0xc)
      result = false;

    if (config->bus_full_width) {
      mctl_await_completion((volatile uint32_t*)PHY0(0xae0), 3, 3);
      if (rd32(PHY0(0xae0)) & 0xc)
        result = false;
    }

    clrbits_le32(PHY0(0x190), 0x60);
  }

  clrbits_le32(PHY0(0x198), 0xc);

  return result;
}



// ---------------------------------------------------------------------------
// Static delay-line compensation of the write data strobe (DQS) and the data
// lines (DQ). The vendor boot0 parameter set encodes eight delay fields per
// group in TPR11 (DQS group) and TPR12 (DQ group); the "alt" encoding the
// LPDDR3/LPDDR4 parameter sets use (TPR10 bit 30) widens the four loop fields
// to 6 bits in place and moves the four quad fields to ODT_EN.
//
// Each of the eight fields goes to either a block of nine delay lines (the
// loop: two adjacent registers per lane plus a copy 0x30 bytes above) or a
// quad of four registers (the DQS/DQ lines of the second byte group). One
// table entry per field keeps the two encodings and the two groups from
// multiplying into 32 hand-written blocks.
// ---------------------------------------------------------------------------

struct dx_field {
  uint16_t norm_shift, norm_mask, norm_lshift; // field in TPR11/TPR12
  uint16_t alt_shift, alt_mask, alt_lshift;    // the alt encoding's field:
                                               // in TPR11/TPR12 (loop) or in
                                               // ODT_EN (quad), see DX_*()
  uint16_t alt_from_tpr;                       // 1 = alt field is in TPR11/12
  uint16_t loop_base;                          // 0 = no loop
  uint16_t quad[4];                            // { 0,0,0,0 } = no quad
};

// The nine-line blocks: registers [base + i*8] and [base + 0x30 + i*8]. Their
// delay field is at the SAME bit position in both encodings, the alt one is
// just 6 bits wide instead of 5.
#define DX_LOOP(base) \
  .alt_from_tpr = 1, .loop_base = (base), .quad = { 0, 0, 0, 0 }
// The quads: the alt encoding takes these from ODT_EN, at its own positions.
#define DX_QUAD(a, b, c, d) \
  .alt_from_tpr = 0, .loop_base = 0, .quad = { (a), (b), (c), (d) }

#define DX_FIELD(nshift, nmask, nlshift, ashift, amask, alshift, rest)        \
  {                                                                           \
    .norm_shift = (nshift), .norm_mask = (nmask),                             \
    .norm_lshift = (nlshift), .alt_shift = (ashift),                          \
    .alt_mask = (amask), .alt_lshift = (alshift), rest                        \
  }

// DQS group: TPR11, TPR10_DX_BIT_DELAY1, handshake through PHY0(0x60) bit 0.
static const struct dx_field dx_delay_fields_1[] = {
    DX_FIELD(0, 0xf, 1, 0, 0x3f, 0, DX_LOOP(0x484)),
    DX_FIELD(15, 0x1e, 0, 15, 0x1e, 0, DX_QUAD(0x4d0, 0x590, 0x4cc, 0x58c)),
    DX_FIELD(3, 0x1e, 0, 8, 0x3f, 0, DX_LOOP(0x4d8)),
    DX_FIELD(19, 0x1e, 0, 19, 0x1e, 0, DX_QUAD(0x524, 0x5e4, 0x520, 0x5e0)),
    DX_FIELD(7, 0x1e, 0, 16, 0x3f, 0, DX_LOOP(0x604)),
    DX_FIELD(23, 0x1e, 0, 23, 0x1e, 0, DX_QUAD(0x650, 0x710, 0x64c, 0x70c)),
    DX_FIELD(11, 0x1e, 0, 24, 0x3f, 0, DX_LOOP(0x658)),
    DX_FIELD(27, 0x1e, 0, 27, 0x1e, 0, DX_QUAD(0x6a4, 0x764, 0x6a0, 0x760)),
};

// DQ group: TPR12, TPR10_DX_BIT_DELAY0, handshake through PHY0(0x54) bit 7.
static const struct dx_field dx_delay_fields_0[] = {
    DX_FIELD(0, 0xf, 1, 0, 0x3f, 0, DX_LOOP(0x480)),
    DX_FIELD(15, 0x1e, 0, 0, 0xf, 1, DX_QUAD(0x528, 0x5e8, 0x4c8, 0x588)),
    DX_FIELD(3, 0x1e, 0, 8, 0x3f, 0, DX_LOOP(0x4d4)),
    DX_FIELD(19, 0x1e, 0, 3, 0x1e, 0, DX_QUAD(0x52c, 0x5ec, 0x51c, 0x5dc)),
    DX_FIELD(7, 0x1e, 0, 16, 0x3f, 0, DX_LOOP(0x600)),
    DX_FIELD(23, 0x1e, 0, 7, 0x1e, 0, DX_QUAD(0x6a8, 0x768, 0x648, 0x708)),
    DX_FIELD(11, 0x1e, 0, 24, 0x3f, 0, DX_LOOP(0x654)),
    DX_FIELD(27, 0x1e, 0, 11, 0x1e, 0, DX_QUAD(0x6ac, 0x76c, 0x69c, 0x75c)),
};

#define DX_FIELD_COUNT(table) (sizeof(table) / sizeof((table)[0]))

// The value of one delay field, right-aligned by a shift and then shifted
// back to the width the PHY register wants.
//
// The normal encoding always comes from TPR11/TPR12. The alt encoding the
// LPDDR3/LPDDR4 parameter sets use splits the eight fields by their
// destination: the four loop fields stay in TPR11/TPR12 (at bits 0, 8, 16,
// 24) and only grow from 5 to 6 bits, the four quad fields move to ODT_EN.
// .alt_from_tpr is what selects the source register.
static uint32_t dx_field_value(const struct dram_para* para, uint32_t tpr,
                               const struct dx_field* field) {
  if (para->tpr10 & TPR10_ALT_FIELD_ENCODING) {
    const uint32_t src = field->alt_from_tpr ? tpr : para->odt_en;
    return ((src >> field->alt_shift) & field->alt_mask) << field->alt_lshift;
  }
  return ((tpr >> field->norm_shift) & field->norm_mask) << field->norm_lshift;
}

// A group of eight fields: clear the handshake bit, take the DQS/DQ lines out
// of the training mux, write every field, then set the handshake bit again -
// which is what applies the delay lines in the PHY.
//
// setup_reg 0 = none (PHY0(0) is the PHY ID register, never written).
//
// extra_clear_reg/mask is the clear u-boot's LPDDR4 case adds to the DQS
// group, after the setup write and before the delay lines (PHY0(4) BIT(7)).
// 0 = none, which is what the DDR3 sets pass; the test folds away.
static void mctl_phy_dx_delay_group(const struct dram_para* para,
                                    const struct dx_field* fields,
                                    uint32_t field_count, uint32_t tpr,
                                    uint32_t handshake_reg,
                                    uint32_t handshake_bit,
                                    uint32_t training_mux_bit,
                                    uint32_t setup_reg, uint32_t setup_val,
                                    uint32_t extra_clear_reg,
                                    uint32_t extra_clear_mask) {
  clrbits_le32(PHY0(handshake_reg), handshake_bit);
  if (setup_reg)
    setbits_le32(PHY0(setup_reg), setup_val);
  clrbits_le32(PHY0(0x190), training_mux_bit);
  if (extra_clear_reg)
    clrbits_le32(PHY0(extra_clear_reg), extra_clear_mask);

  for (uint32_t f = 0; f < field_count; f++) {
    const struct dx_field* field = &fields[f];
    uint32_t val = dx_field_value(para, tpr, field);

    if (field->loop_base) {
      for (uint32_t i = 0; i < 9; i++) {
        wr32(PHY0(field->loop_base + i * 8), val);
        wr32(PHY0(field->loop_base + 0x30 + i * 8), val);
      }
    } else {
      wr32(PHY0(field->quad[0]), val);
      wr32(PHY0(field->quad[1]), val);
      wr32(PHY0(field->quad[2]), val);
      wr32(PHY0(field->quad[3]), val);
    }
  }

  dmb();

  setbits_le32(PHY0(handshake_reg), handshake_bit);
}

static void mctl_phy_bit_delay_compensation(const struct dram_para* para) {
  if (para->tpr10 & TPR10_DX_BIT_DELAY1) {
    // DQS: PHY0(8) bit 3 selects the write-leveling pad the lines feed.
#if AWBM_H616_DRAM_LPDDR4
    mctl_phy_dx_delay_group(para, dx_delay_fields_1,
                            DX_FIELD_COUNT(dx_delay_fields_1), para->tpr11,
                            0x60, 1, 0x10, 8, 8, 4, 0x80);
#else
    mctl_phy_dx_delay_group(para, dx_delay_fields_1,
                            DX_FIELD_COUNT(dx_delay_fields_1), para->tpr11,
                            0x60, 1, 0x10, 8, 8, 0, 0);
#endif
  }

  if (para->tpr10 & TPR10_DX_BIT_DELAY0)
    mctl_phy_dx_delay_group(para, dx_delay_fields_0,
                            DX_FIELD_COUNT(dx_delay_fields_0), para->tpr12,
                            0x54, 0x80, 4, 0, 0, 0, 0);
}

// Command/address and clock delay lines, from TPR10 (and the two extra fields
// in TPR0, which the vendor sets encode in TPR0 bits 31/30). Written before
// the DQ/DQS groups: the CKE/CK/CS lines have one delay line per pin, the
// register at PHY0(0x780) is the block of 32 for the data/clock pair.
static void mctl_phy_ca_bit_delay_compensation(
    const struct dram_para* para, const struct h616_dram_config* config) {
  uint32_t val;

  if (para->tpr0 & BIT(30))
    val = (para->tpr0 >> 7) & 0x3e;
  else
    val = (para->tpr10 >> 3) & 0x1e;

  for (uint32_t i = 0; i < 32; i++)
    wr32(PHY0(0x780) + i * 4, val);

  val = (para->tpr10 << 1) & 0x1e;
  wr32(PHY0(0x7d8), val);
  wr32(PHY0(0x7dc), val);
  wr32(PHY0(0x7e0), val);
  wr32(PHY0(0x7f4), val);

  // TPR0 bit 31 adds the CS/CKE pair, TPR2 bit 0 says which pin set the board
  // wires CK/CKE to (the two halves of the PHY's CA block).
  val = (para->tpr10 >> 7) & 0x1e;
#if AWBM_H616_DRAM_LPDDR4
  // u-boot's LPDDR4 case: the CK/CKE/CS delay lines are ONE register here,
  // TPR0 bit 31 and TPR2 bit 0 select nothing, and rank 2 takes one more
  // register. Note this is also where the LPDDR4 TPR10 CA delay field (the
  // same (tpr10 >> 7) & 0x1e value) goes to PHY0(0x788) instead of the DDR3
  // pin-set-dependent register.
  wr32(PHY0(0x788), val);
  if (config->ranks == 2) {
    val = (para->tpr10 >> 11) & 0x1e;
    wr32(PHY0(0x794), val);
  }
#else
  if (para->tpr2 & 1) {
    wr32(PHY0(0x794), val);
    if (config->ranks == 2) {
      val = (para->tpr10 >> 11) & 0x1e;
      wr32(PHY0(0x7e4), val);
    }
    if (para->tpr0 & BIT(31)) {
      val = (para->tpr0 << 1) & 0x3e;
      wr32(PHY0(0x790), val);
      wr32(PHY0(0x7b8), val);
      wr32(PHY0(0x7cc), val);
    }
  } else {
    wr32(PHY0(0x7d4), val);
    if (config->ranks == 2) {
      val = (para->tpr10 >> 11) & 0x1e;
      wr32(PHY0(0x79c), val);
    }
    if (para->tpr0 & BIT(31)) {
      val = (para->tpr0 << 1) & 0x3e;
      wr32(PHY0(0x78c), val);
      wr32(PHY0(0x7a4), val);
      wr32(PHY0(0x7b8), val);
    }
  }
#endif

  dmb();
}



// ---------------------------------------------------------------------------
// PHY init: the ZQ/ODT/DLL setup, the DQ<->DQS pin map, the DFI init
// handshake, the SDRAM mode-register writes and the training sequence.
// The sites u-boot switches on the memory type are the ZQ/DLL times, the
// TPR6 byte that carries the DQ read gate value, the PHY type field, the CA
// bit delay register and the mode-register sequence; all of them are
// compile-time selected by AWBM_H616_DRAM_LPDDR4. The u-boot LPDDR3 and
// DDR4 cases are absent here.
// ---------------------------------------------------------------------------

static bool mctl_phy_init(const struct dram_para* para,
                          const struct h616_dram_config* config) {
  uint32_t val, val2;
#if !AWBM_H616_DRAM_LPDDR4
  uint32_t mr0, mr2;
#endif
  unsigned int i;

#if AWBM_H616_DRAM_LPDDR4
  // u-boot's LPDDR4 case: the PHY comes up with the second DX delay group
  // pad mux (PHY0(4) BIT(7)) cleared.
  clrbits_le32(PHY0(4), 0x80);
#endif

  // Byte-lane width: 0xf = four lanes, 3 = two (the half-width bus).
  val = config->bus_full_width ? 0xf : 3;
  clrsetbits_le32(PHY0(0x3c), 0xf, val);

#if AWBM_H616_DRAM_LPDDR4
  // ZQ calibration / DLL lock times, LPDDR4: one pair for every part.
  val = 20;
  val2 = 10;
#else
  // DDR3 at CL 6/7 (tpr2 bit 8 = the "extended" set the faster parts need).
  if (para->tpr2 & 0x100) {
    val = 9;
    val2 = 7;
  } else {
    val = 13;
    val2 = 9;
  }
#endif

  wr32(PHY0(0x14), val);
  wr32(PHY0(0x35c), val);
  wr32(PHY0(0x368), val);
  wr32(PHY0(0x374), val);

  wr32(PHY0(0x18), 0);
  wr32(PHY0(0x360), 0);
  wr32(PHY0(0x36c), 0);
  wr32(PHY0(0x378), 0);

  wr32(PHY0(0x1c), val2);
  wr32(PHY0(0x364), val2);
  wr32(PHY0(0x370), val2);
  wr32(PHY0(0x37c), val2);

  // DQ<->DQS byte-lane map (one register per byte lane, DDR3 uses 27 of the
  // 32 entries: DQ0..DQ31, DM, DQS pairs).
  for (i = 0; i < PHY_INIT_COUNT; i++)
    wr32(PHY0(0xc0) + i * 4, phy_init[i]);

  if (para->tpr10 & TPR10_CA_BIT_DELAY)
    mctl_phy_ca_bit_delay_compensation(para, config);

  // DQ read gate / drive-strength byte from TPR6, which of the four bytes
  // of TPR6 carries it depends on the memory type (u-boot's switch).
#if AWBM_H616_DRAM_LPDDR4
  val = (para->tpr6 >> 24) & 0xff;
#else
  val = para->tpr6 & 0xff;
#endif
  wr32(PHY0(0x3dc), val);
  wr32(PHY0(0x45c), val);

  mctl_phy_configure_odt(para);

  // PHY type field: 0x0a = DDR3, 0x0d = LPDDR4.
#if AWBM_H616_DRAM_LPDDR4
  clrsetbits_le32(PHY0(4), 0x7, 0x0d);
#else
  clrsetbits_le32(PHY0(4), 0x7, 0x0a);
#endif

  if (para->clk <= 672)
    wr32(PHY0(0x20), 0xf);
  if (para->clk > 500) {
    clrbits_le32(PHY0(0x144), BIT(7));
    clrbits_le32(PHY0(0x14c), 0xe0);
  } else {
    setbits_le32(PHY0(0x144), BIT(7));
    clrsetbits_le32(PHY0(0x14c), 0xe0, 0x20);
  }

  clrbits_le32(&MCTL_COM->unk_0x500, 0x200);
  udelay(1);

  clrbits_le32(PHY0(0x14c), 8);

  mctl_await_completion((volatile uint32_t*)PHY0(0x180), 4, 4);

  udelay(1000);

  wr32(PHY0(0x58), 0x37);

  // DFI init handshake between the controller and the PHY.
  wr32(&MCTL->swctl, 0);
  setbits_le32(&MCTL->dfimisc, 1);

  setbits_le32(&MCTL->dfimisc, 0x20);
  wr32(&MCTL->swctl, 1);
  mctl_await_completion(&MCTL->swstat, 1, 1);
  mctl_await_completion(&MCTL->dfistat, 1, 1);
  wr32(&MCTL->swctl, 0);
  clrbits_le32(&MCTL->dfimisc, 0x20);

  // ZQ calibration: the controller drives the ZQ pin and measures.
  clrbits_le32(&MCTL->pwrctl, 0x20);
  wr32(&MCTL->swctl, 1);
  mctl_await_completion(&MCTL->swstat, 1, 1);
  mctl_await_completion(&MCTL->statr, 3, 1);

  udelay(200);

  wr32(&MCTL->swctl, 0);
  clrbits_le32(&MCTL->dfimisc, 1);

  wr32(&MCTL->swctl, 1);
  mctl_await_completion(&MCTL->swstat, 1, 1);

#if !AWBM_H616_DRAM_LPDDR4
  // SDRAM mode registers MR0..MR3 through the controller's mode-register
  // command path (mrctrl0 bit 31 = "command in progress", the writes are
  // MR0, MR1, MR2, MR3 = 0x8000n030).
  if (para->tpr2 & 0x100) {
    mr0 = 0x1b50; // CL 6, DLL reset
    mr2 = 0x10;   // CWL 5, normal driver strength
  } else {
    mr0 = 0x1f14; // CL 7, DLL reset
    mr2 = 0x20;   // CWL 6
  }

  wr32(&MCTL->mrctrl1, mr0);
  wr32(&MCTL->mrctrl0, 0x80000030);
  mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);

  wr32(&MCTL->mrctrl1, 4); // MR1: OTT off, AL 0
  wr32(&MCTL->mrctrl0, 0x80001030);
  mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);

  wr32(&MCTL->mrctrl1, mr2);
  wr32(&MCTL->mrctrl0, 0x80002030);
  mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);

  wr32(&MCTL->mrctrl1, 0); // MR3: AOP off
  wr32(&MCTL->mrctrl0, 0x80003030);
  mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);
#else
  // LPDDR4 mode registers: the "mrctrl1 = (register << 8) | value, mrctrl0 =
  // 0x80000030" pair writes one LPDDR4 mode register, and the last four
  // extended-mode writes need the 10 us delay on BOTH sides of the command
  // (the vendor LPDDR4 boot0 sequence u-boot reproduces; MR11 and MR12
  // change the ODT and the DQ-RW pulse width, which need tMRD + the LPDDR4
  // mode-register set time before the next command).
  static const uint32_t lpddr4_mr[] = {0x0, 0x134, 0x21b, 0x333, 0x403};

  for (uint32_t m = 0; m < sizeof(lpddr4_mr) / sizeof(lpddr4_mr[0]); m++) {
    wr32(&MCTL->mrctrl1, lpddr4_mr[m]);
    wr32(&MCTL->mrctrl0, 0x80000030);
    mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);
  }

  // MR11 0x34, MR12 0x72, MR22 0x9, MR22 0x624 with the delays.
  static const uint32_t lpddr4_mr_delayed[] = {0xb04, 0xc72, 0xe09, 0x1624};

  for (uint32_t m = 0; m < sizeof(lpddr4_mr_delayed) /
                           sizeof(lpddr4_mr_delayed[0]); m++) {
    wr32(&MCTL->mrctrl1, lpddr4_mr_delayed[m]);
    udelay(10);
    wr32(&MCTL->mrctrl0, 0x80000030);
    udelay(10);
    mctl_await_completion(&MCTL->mrctrl0, BIT(31), 0);
  }
#endif

  wr32(PHY0(0x54), 0);

  // Refresh on, then the four training steps. Each is retried up to five
  // times: the measurements are statistical (the PHY walks delay lines), so
  // a single run can report a too-narrow window on an otherwise good board.
  wr32(&MCTL->swctl, 0);
  clrbits_le32(&MCTL->rfshctl3, 1);
  wr32(&MCTL->swctl, 1);

  if (para->tpr10 & TPR10_WRITE_LEVELING) {
    for (i = 0; i < 5; i++)
      if (mctl_phy_write_leveling(config))
        break;
    if (i == 5) {
      spl_puts("DRAM: write leveling failed\r\n");
      return false;
    }
  }

  if (para->tpr10 & TPR10_READ_CALIBRATION) {
    for (i = 0; i < 5; i++)
      if (mctl_phy_read_calibration(config))
        break;
    if (i == 5) {
      spl_puts("DRAM: read calibration failed\r\n");
      return false;
    }
  }

  if (para->tpr10 & TPR10_READ_TRAINING) {
    for (i = 0; i < 5; i++)
      if (mctl_phy_read_training(config))
        break;
    if (i == 5) {
      spl_puts("DRAM: read training failed\r\n");
      return false;
    }
  }

  if (para->tpr10 & TPR10_WRITE_TRAINING) {
    for (i = 0; i < 5; i++)
      if (mctl_phy_write_training(config))
        break;
    if (i == 5) {
      spl_puts("DRAM: write training failed\r\n");
      return false;
    }
  }

  mctl_phy_bit_delay_compensation(para);

  clrbits_le32(PHY0(0x60), 4);

  return true;
}



// ---------------------------------------------------------------------------
// SDRAM timing parameters. Exactly ONE of the two functions below is built,
// for the memory type of the board: the DDR3-1333 set of the vendor boot0
// (u-boot dram_timings/h616_ddr3_1333.c, values with their JEDEC source), or
// the LPDDR4-2133 set (u-boot dram_timings/h616_lpddr4_2133.c, the boot0
// values for the H618 + LPDDR4 OrangePi Zero 3). Both are programmed for the
// clock rate of AWBM_H616_DRAM_CLK, so a board that raises that clock has to
// provide its own timing set.
// ---------------------------------------------------------------------------

#if !AWBM_H616_DRAM_LPDDR4
static void mctl_set_timing_params(const struct dram_para* para) {
  uint32_t tccd = 2;            /* JEDEC: 4nCK */
  uint32_t tfaw = ns_to_t(50);  /* JEDEC: 30 ns w/ 1K pages */
  uint32_t trrd = MAX(ns_to_t(6), 4);  /* JEDEC: max(6 ns, 4nCK) */
  uint32_t trcd = ns_to_t(15);  /* JEDEC: 13.5 ns */
  uint32_t trc = ns_to_t(53);   /* JEDEC: 49.5 ns */
  uint32_t txp = MAX(ns_to_t(6), 3);   /* JEDEC: max(6 ns, 3nCK) */
  uint32_t trtp = MAX(ns_to_t(8), 2);  /* JEDEC: max(7.5 ns, 4nCK) */
  uint32_t trp = ns_to_t(15);   /* JEDEC: >= 13.75 ns */
  uint32_t tras = ns_to_t(38);  /* JEDEC: >= 36 ns, <= 9*trefi */
  uint32_t trefi = ns_to_t(7800) / 32; /* JEDEC: 7.8 us @ Tcase <= 85 C */
  uint32_t trfc = ns_to_t(350); /* JEDEC: 160 ns for 2 Gb */
  uint32_t txsr = 4;

  uint32_t tmrw = 0;
  uint32_t tmrd = 4;            /* JEDEC: 4nCK */
  uint32_t tmod = MAX(ns_to_t(15), 12);  /* JEDEC: max(15 ns, 12nCK) */
  uint32_t tcke = MAX(ns_to_t(6), 3);    /* JEDEC: max(5.625 ns, 3nCK) */
  uint32_t tcksrx = MAX(ns_to_t(10), 4); /* JEDEC: max(10 ns, 5nCK) */
  uint32_t tcksre = MAX(ns_to_t(10), 4);
  uint32_t tckesr = tcke + 1;   /* JEDEC: tCKE(min) + 1nCK */
  uint32_t trasmax = (para->clk / 2) / 15; /* JEDEC: tREFI * 9 */
  uint32_t txs = ns_to_t(360) / 32;       /* max(5nCK, tRFC+10 ns) */
  uint32_t txsdll = 16;         /* JEDEC: 512 nCK */
  uint32_t txsabort = 4;
  uint32_t txsfast = 4;
  uint32_t tcl = 7;
  uint32_t tcwl = 5;
  uint32_t t_rdata_en = 9;
  uint32_t t_wr_lat = 5;

  uint32_t twtp;   /* (WL + BL/2 + tWR) / 2 */
  uint32_t twr2rd; /* (WL + BL/2 + tWTR) / 2 */
  uint32_t trd2wr; /* (RL + BL/2 + 2 - WL) / 2 */

  // The "extended" DDR3 parameter set (TPR2 bit 8) runs CL 6 / CWL 4.
  if (para->tpr2 & 0x100) {
    tcl = 5;
    tcwl = 4;
    t_rdata_en = 5;
    t_wr_lat = 3;
  }

  twtp = tcl + 2 + tcwl;
  twr2rd = trtp + 2 + tcwl;
  trd2wr = tcl + 3 - tcwl;

  // SDRAM timings.
  wr32(&MCTL->dramtmg[0], (twtp << 24) | (tfaw << 16) | (trasmax << 8) | tras);
  wr32(&MCTL->dramtmg[1], (txp << 16) | (trtp << 8) | trc);
  wr32(&MCTL->dramtmg[2], (tcwl << 24) | (tcl << 16) | (trd2wr << 8) | twr2rd);
  wr32(&MCTL->dramtmg[3], (tmrw << 20) | (tmrd << 12) | tmod);
  wr32(&MCTL->dramtmg[4], (trcd << 24) | (tccd << 16) | (trrd << 8) | trp);
  wr32(&MCTL->dramtmg[5],
       (tcksrx << 24) | (tcksre << 16) | (tckesr << 8) | tcke);
  // txp + 2, and the two 8-bit fields libdram/ZynqMP program as 2.
  wr32(&MCTL->dramtmg[6], (txp + 2) | 0x02020000);
  wr32(&MCTL->dramtmg[8],
       (txsfast << 24) | (txsabort << 16) | (txsdll << 8) | txs);
  wr32(&MCTL->dramtmg[9], 0x00020208);
  wr32(&MCTL->dramtmg[10], 0xE0C05);
  wr32(&MCTL->dramtmg[11], 0x440C021C);
  wr32(&MCTL->dramtmg[12], 8);
  wr32(&MCTL->dramtmg[13], 0xA100002);
  wr32(&MCTL->dramtmg[14], txsr);

  // The SDRAM init command sequence the controller runs (MRS, ZQCS, ...).
  clrbits_le32(&MCTL->init[0], 3 << 30);
  wr32(&MCTL->init[1], 0x420000);
  wr32(&MCTL->init[2], 5);
  wr32(&MCTL->init[3], 0x1f140004);
  wr32(&MCTL->init[4], 0x00200000);

  wr32(&MCTL->dfimisc, 0);
  clrsetbits_le32(&MCTL->rankctl, 0xff0, 0x660);

  // DFI timing: write/read latency and the read-data-enable window.
  wr32(&MCTL->dfitmg0, t_wr_lat | 0x2000000 | (t_rdata_en << 16) | 0x808000);
  wr32(&MCTL->dfitmg1, 0x100202);

  // Refresh timing: tREFI in the upper half, tRFC in the lower one.
  wr32(&MCTL->rfshtmg, (trefi << 16) | trfc);
}

#else // AWBM_H616_DRAM_LPDDR4

static void mctl_set_timing_params(const struct dram_para* para) {
  // LPDDR4-2133, the Allwinner boot0 values of an H618 board with LPDDR4
  // (u-boot dram_timings/h616_lpddr4_2133.c). The nCK values of LPDDR4 are
  // twice the DDR3 ones in parts per burst: LPDDR4 is x16 per channel and
  // runs BL16, so tCCD (the write-to-write gap on the same bank) is 4nCK.
  (void)para; // the LPDDR4 boot0 set is a fixed list, no TPR2 variants

  uint32_t tccd = 4;            /* LPDDR4: 4nCK */
  uint32_t tfaw = ns_to_t(40);  /* 20 ns x 2, one activation per channel */
  uint32_t trrd = MAX(ns_to_t(10), 2);
  uint32_t trcd = MAX(ns_to_t(18), 2);
  uint32_t trc = ns_to_t(65);
  uint32_t txp = MAX(ns_to_t(8), 2);
  uint32_t trtp = 4;
  uint32_t trp = ns_to_t(21);
  uint32_t tras = ns_to_t(42);
  uint32_t trefi = ns_to_t(3904) / 32; /* LPDDR4: 3.9 us / 32 */
  uint32_t trfc = ns_to_t(280);
  uint32_t txsr = ns_to_t(190);

  uint32_t tmrw = MAX(ns_to_t(14), 5);
  uint32_t tmrd = tmrw;
  uint32_t tmod = 12;
  uint32_t tcke = MAX(ns_to_t(15), 2);
  uint32_t tcksrx = MAX(ns_to_t(2), 2);
  uint32_t tcksre = MAX(ns_to_t(5), 2);
  uint32_t tckesr = tcke;
  uint32_t trasmax = (trefi * 9) / 32; /* JEDEC: tREFI * 9 */
  uint32_t txs = 4;
  uint32_t txsdll = 16;
  uint32_t txsabort = 4;
  uint32_t txsfast = 4;
  uint32_t tcl = 10;            /* the CL the MR0 of the MR sequence sets */
  uint32_t tcwl = 5;
  uint32_t t_rdata_en = 17;
  uint32_t tphy_wrlat = 5;

  uint32_t twtp = 24;
  uint32_t twr2rd = MAX(trrd, 4) + 14;
  uint32_t trd2wr = (ns_to_t(4) + 17) - ns_to_t(1);

  wr32(&MCTL->dramtmg[0], (twtp << 24) | (tfaw << 16) | (trasmax << 8) | tras);
  wr32(&MCTL->dramtmg[1], (txp << 16) | (trtp << 8) | trc);
  wr32(&MCTL->dramtmg[2], (tcwl << 24) | (tcl << 16) | (trd2wr << 8) | twr2rd);
  wr32(&MCTL->dramtmg[3], (tmrw << 20) | (tmrd << 12) | tmod);
  wr32(&MCTL->dramtmg[4], (trcd << 24) | (tccd << 16) | (trrd << 8) | trp);
  wr32(&MCTL->dramtmg[5],
       (tcksrx << 24) | (tcksre << 16) | (tckesr << 8) | tcke);
  // txp + 2, and the two 8-bit fields libdram/ZynqMP program as 2.
  wr32(&MCTL->dramtmg[6], (txp + 2) | 0x02020000);
  wr32(&MCTL->dramtmg[8],
       (txsfast << 24) | (txsabort << 16) | (txsdll << 8) | txs);
  wr32(&MCTL->dramtmg[9], 0x00020208);
  wr32(&MCTL->dramtmg[10], 0xE0C05);
  wr32(&MCTL->dramtmg[11], 0x440C021C);
  wr32(&MCTL->dramtmg[12], 8);
  wr32(&MCTL->dramtmg[13], 0xA100002);
  wr32(&MCTL->dramtmg[14], txsr);

  // The SDRAM init command sequence of the LPDDR4 boot0: MRS writes with
  // the mode-register address/value pairs of the MR sequence above, and
  // the ZQCS / power-down entries in init[6] and init[7].
  clrsetbits_le32(&MCTL->init[0], 0xC0000FFF, 0x3f0);
  wr32(&MCTL->init[1], 0x01f20000);
  wr32(&MCTL->init[2], 0x00000d05);
  wr32(&MCTL->dfimisc, 0);
  wr32(&MCTL->init[3], 0x0034001b);
  wr32(&MCTL->init[4], 0x00330000);
  wr32(&MCTL->init[6], 0x00040072);
  wr32(&MCTL->init[7], 0x00240009);

  clrsetbits_le32(&MCTL->rankctl, 0xff0, 0x660);

  // DFI timing: write latency and the read-data-enable window.
  wr32(&MCTL->dfitmg0,
       tphy_wrlat | 0x2000000 | (t_rdata_en << 16) | 0x808000);
  wr32(&MCTL->dfitmg1, 0x100202);

  // Refresh timing: tREFI in the upper half, tRFC in the lower one.
  wr32(&MCTL->rfshtmg, (trefi << 16) | trfc);
}
#endif // AWBM_H616_DRAM_LPDDR4

// ---------------------------------------------------------------------------
// Controller init: everything that has to be set before the PHY comes up
// (device type/rank/bus width, ODT map, address map, timings), then the PHY
// init above, then the master enables that let traffic through the MBUS.
// ---------------------------------------------------------------------------

static bool mctl_ctrl_init(const struct dram_para* para,
                           const struct h616_dram_config* config) {
  uint32_t reg_val;

  clrsetbits_le32(&MCTL_COM->unk_0x500, BIT(24), 0x200);
  wr32(&MCTL->clken, 0x8000);

  setbits_le32(&MCTL_COM->unk_0x008, 0xff00);

#if AWBM_H616_DRAM_LPDDR4
  // u-boot's LPDDR4 case: DRAM_COM 0x50 = 1. The manual does not document
  // this register, and only the LPDDR4 boot0 writes it (it sits in the
  // MBUS block's reserved window, next to the "make the window accessible"
  // bits of unk_0x500).
  wr32(&MCTL_COM->unk_0x050, 1);
#endif
  clrsetbits_le32(&MCTL->sched[0], 0xff00, 0x3000);

  wr32(&MCTL->hwlpctl, 0);

  setbits_le32(&MCTL_COM->unk_0x008, 0xff00);

  // Master register: active ranks, burst length, device type, bus width.
  // LPDDR4 runs BL16 and has no 2T mode (u-boot's type switch).
#if AWBM_H616_DRAM_LPDDR4
  reg_val = MSTR_ACTIVE_RANKS(config->ranks) | MSTR_BURST_LENGTH(16) |
            MSTR_DEVICETYPE_LPDDR4;
#else
  reg_val = MSTR_ACTIVE_RANKS(config->ranks) | MSTR_BURST_LENGTH(8) |
            MSTR_DEVICETYPE_DDR3 | MSTR_2TMODE;
#endif
  reg_val |= config->bus_full_width ? MSTR_BUSWIDTH_FULL : MSTR_BUSWIDTH_HALF;
  // u-boot writes this as writel(BIT(31) | BIT(30) | reg_val, &mctl_ctl->mstr)
  // - u-boot's writel takes (value, address), this file's wr32 takes
  // (address, value). Bits 31:30 are part of the VALUE u-boot writes (the
  // undocumented top pair of the master register), and the address of
  // MCTL->mstr is not a value that belongs in it.
  wr32(&MCTL->mstr, BIT(31) | BIT(30) | reg_val);

  // ODT: which rank terminates which (0x0201 = rank 0 terminates rank 0, ...).
  wr32(&MCTL->odtmap, config->ranks == 2 ? 0x0303 : 0x0201);

#if AWBM_H616_DRAM_LPDDR4
  reg_val = 0x04000400; // LPDDR4
#else
  reg_val = 0x06000400; // DDR3
#endif
  wr32(&MCTL->odtcfg, reg_val);
  wr32(&MCTL->unk_0x2240, reg_val);
  wr32(&MCTL->unk_0x3240, reg_val);
  wr32(&MCTL->unk_0x4240, reg_val);

  // u-boot's writel(BIT(31), &mctl_com->cr) - (value, address) there, so the
  // pair is (address, value) here, as everywhere in this file: BIT(31) of the
  // MBUS/common control register enables it.
  wr32(&MCTL_COM->cr, BIT(31));

  mctl_set_addrmap(config);

  mctl_set_timing_params(para);

  wr32(&MCTL->pwrctl, 0);

  // DFI update / ZQ / refresh request intervals for all four channel blocks.
  setbits_le32(&MCTL->dfiupd[0], BIT(31) | BIT(30));
  setbits_le32(&MCTL->zqctl[0], BIT(31) | BIT(30));
  setbits_le32(&MCTL->unk_0x2180, BIT(31) | BIT(30));
  setbits_le32(&MCTL->unk_0x3180, BIT(31) | BIT(30));
  setbits_le32(&MCTL->unk_0x4180, BIT(31) | BIT(30));

  setbits_le32(&MCTL->rfshctl3, BIT(0));
  clrbits_le32(&MCTL->dfimisc, BIT(0));

  // No MBUS master may talk to the DRAM while the PHY comes up.
  wr32(&MCTL_COM->maer0, 0);
  wr32(&MCTL_COM->maer1, 0);
  wr32(&MCTL_COM->maer2, 0);

  wr32(&MCTL->pwrctl, 0x20);
  setbits_le32(&MCTL->clken, BIT(8));

  clrsetbits_le32(&MCTL_COM->unk_0x500, BIT(24), 0x300);
  udelay(1);
  // "This write seems to enable the PHY MMIO region" (u-boot).
  setbits_le32(&MCTL_COM->unk_0x500, BIT(24));
  udelay(1);

  if (!mctl_phy_init(para, config))
    return false;

  wr32(&MCTL->swctl, 0);
  clrbits_le32(&MCTL->rfshctl3, BIT(0));

  // Refresh management on, and every MBUS master allowed through.
  setbits_le32(&MCTL_COM->unk_0x014, BIT(31));
  wr32(&MCTL_COM->maer0, 0xffffffff);
  wr32(&MCTL_COM->maer1, 0x7ff);
  wr32(&MCTL_COM->maer2, 0xffff);

  wr32(&MCTL->swctl, 1);
  mctl_await_completion(&MCTL->swstat, 1, 1);

  return true;
}

// The two steps every detection pass runs: clocks/resets, then the controller
// and the PHY (u-boot mctl_core_init()). The rank/width detection calls this
// repeatedly with different configurations and looks at the result, so it
// reports failure instead of stopping the SPL.
static bool mctl_core_init(const struct dram_para* para,
                           const struct h616_dram_config* config) {
  mctl_sys_init(para->clk);

  return mctl_ctrl_init(para, config);
}



// ---------------------------------------------------------------------------
// Rank / bus-width / size detection (u-boot dram_dw_helpers.c). The controller
// has to be told how the DRAM is wired, and nothing in the SID/eFuse says so:
// the driver *probes*. The rank/width probe simply tries the four shapes in
// decreasing order of demand, and the size probe writes a pattern of address
// words at the start of DRAM and looks for the aliasing that a missing address
// bit produces: reading the pattern back at 1 << (cols + shift) means that
// column bit is not connected, so the first offset that does NOT alias is the
// real column count (same for the rows).
//
// The pattern is 16 words, chosen so that a bit which is stuck shows up: the
// even words hold their own address, the odd words its complement.
// ---------------------------------------------------------------------------

static void mctl_write_pattern(void) {
  volatile uint32_t* ptr = (volatile uint32_t*)H616_DRAM_BASE;

  for (uint32_t i = 0; i < 16; i++, ptr++)
    wr32(ptr, (i & 1) ? ~(uint32_t)(uintptr_t)ptr : (uint32_t)(uintptr_t)ptr);
}

// Does the pattern still read back at "offset" bytes above it?
static bool mctl_check_pattern(uint32_t offset) {
  volatile uint32_t* ptr = (volatile uint32_t*)H616_DRAM_BASE;
  const uint32_t words = offset / 4;

  for (uint32_t i = 0; i < 16; i++, ptr++) {
    uint32_t val =
        (i & 1) ? ~(uint32_t)(uintptr_t)ptr : (uint32_t)(uintptr_t)ptr;
    if (val != rd32(ptr + words))
      return false;
  }

  return true;
}

// A single read/write/restore round trip at an absolute address: is that
// address backed by memory? (u-boot mctl_check_memory().)
static bool mctl_check_memory(uint32_t addr) {
  uint32_t orig = rd32((volatile uint32_t*)(uintptr_t)addr);
  uint32_t val;

  wr32((volatile uint32_t*)(uintptr_t)addr, ~orig);
  val = rd32((volatile uint32_t*)(uintptr_t)addr);
  wr32((volatile uint32_t*)(uintptr_t)addr, orig);

  return ~orig == val;
}

static void mctl_auto_detect_rank_width(const struct dram_para* para,
                                        struct h616_dram_config* config) {
  // 8 columns / 13 rows is the smallest shape the driver supports, and the
  // size detection starts from it.
  config->cols = 8;
  config->rows = 13;

  // Most demanding shape first: the half-width / single-rank shape would also
  // initialise on a 32-bit dual-rank part, but would make only a quarter of
  // the memory visible.
  struct {
    uint8_t bus_full_width;
    uint8_t ranks;
  } const shapes[] = {{1, 2}, {1, 1}, {0, 2}, {0, 1}};

  for (unsigned int i = 0; i < sizeof(shapes) / sizeof(shapes[0]); i++) {
    spl_puts("DRAM: probing ");
    spl_putdec(shapes[i].bus_full_width ? 32u : 16u);
    spl_puts("-bit, rank = ");
    spl_putdec(shapes[i].ranks);
    spl_puts("\r\n");

    config->bus_full_width = shapes[i].bus_full_width;
    config->ranks = shapes[i].ranks;
    if (mctl_core_init(para, config))
      return;
  }

  spl_fatal("DRAM: no usable rank/width", 0);
}

static void mctl_auto_detect_dram_size(const struct dram_para* para,
                                       struct h616_dram_config* config) {
  uint32_t buffer[16];
  uint32_t shift, cols, rows;

  // Maximum column count, minimum row count: the row probe below needs every
  // row accessible, the column probe only needs the first 8 columns.
  config->cols = 11;
  config->rows = 13;
  mctl_core_init(para, config);

  // Keep the first 64 bytes of DRAM (the SPL runs from SRAM, so this is
  // scratch, and restoring it keeps the vendor boot0's eGON head intact).
  for (unsigned int i = 0; i < 16; i++)
    buffer[i] = rd32((volatile uint32_t*)(uintptr_t)(H616_DRAM_BASE + i * 4));

  mctl_write_pattern();

  // A bus word is 4 bytes (full width) or 2 (half width), so the column
  // address bits start one/two lower than the word index the pattern uses.
  shift = config->bus_full_width + 1;

  for (cols = 8; cols < 11; cols++)
    if (mctl_check_pattern(1u << (cols + shift)))
      break;

  spl_puts("DRAM: detected ");
  spl_putdec(cols);
  spl_puts(" columns\r\n");

  for (unsigned int i = 0; i < 16; i++)
    wr32((volatile uint32_t*)(uintptr_t)(H616_DRAM_BASE + i * 4), buffer[i]);

  // Reconfigure for the row probe: with 17 rows every row the part has is
  // addressable, so the aliasing test below sees the part's own last row.
  config->cols = 8;
  config->rows = 17;
  mctl_core_init(para, config);

  for (unsigned int i = 0; i < 16; i++)
    buffer[i] = rd32((volatile uint32_t*)(uintptr_t)(H616_DRAM_BASE + i * 4));

  mctl_write_pattern();

  // 8 columns + 3 bank bits + 1 rank bit, plus the bus-width bit.
  shift = config->bus_full_width + 4 + config->cols;
  for (rows = 13; rows < 17; rows++)
    if (mctl_check_pattern(1u << (rows + shift)))
      break;

  spl_puts("DRAM: detected ");
  spl_putdec(rows);
  spl_puts(" rows\r\n");

  for (unsigned int i = 0; i < 16; i++)
    wr32((volatile uint32_t*)(uintptr_t)(H616_DRAM_BASE + i * 4), buffer[i]);

  config->cols = cols;
  config->rows = rows;
}

// Bytes of DRAM the detected shape addresses, capped at
// AWBM_H616_DRAM_MAX_SIZE.
static uint32_t mctl_calc_size(const struct h616_dram_config* config) {
  // 8 banks, so 3 bank bits on top of the column and row bits.
  uint64_t size = (uint64_t)1 << (config->cols + config->rows + 3);
  size *= config->bus_full_width ? 4u : 2u;
  size *= config->ranks;

  // Boards with a 1.5 GB / 3 GB part are detected as the next power of two,
  // because the top quarter of the address space aliases: probe it.
  if (size / 4 * 3 < (uint64_t)AWBM_H616_DRAM_MAX_SIZE) {
    const uint64_t probe =
        (uint64_t)H616_DRAM_BASE + size / 4 * 3;

    if (!mctl_check_memory((uint32_t)probe)) {
      if (mctl_check_memory((uint32_t)(probe - 64))) {
        size = size / 4 * 3;
        spl_puts("DRAM: capping at ");
        spl_putdec((uint32_t)(size >> 20));
        spl_puts(" MB\r\n");
      } else {
        spl_puts("DRAM: memory test failed at 0x");
        spl_puthex((uint32_t)probe);
        spl_puts("\r\n");
        return 0;
      }
    }
  }

  if (size > AWBM_H616_DRAM_MAX_SIZE)
    size = AWBM_H616_DRAM_MAX_SIZE;

  return (uint32_t)size;
}

// ---------------------------------------------------------------------------
// Public entry point.
// ---------------------------------------------------------------------------

uint32_t h616_dram_init(void) {
  // The board's DDR3 parameters (u-boot orangepi_zero2_defconfig values, the
  // vendor boot0 parameter set of that class of boards).
  static const struct dram_para para = {
      .clk = AWBM_H616_DRAM_CLK,
      .dx_odt = AWBM_H616_DRAM_DX_ODT,
      .dx_dri = AWBM_H616_DRAM_DX_DRI,
      .ca_dri = AWBM_H616_DRAM_CA_DRI,
      .odt_en = AWBM_H616_DRAM_ODT_EN,
      .tpr0 = AWBM_H616_DRAM_TPR0,
      .tpr2 = AWBM_H616_DRAM_TPR2,
      .tpr6 = AWBM_H616_DRAM_TPR6,
      .tpr10 = AWBM_H616_DRAM_TPR10,
      .tpr11 = AWBM_H616_DRAM_TPR11,
      .tpr12 = AWBM_H616_DRAM_TPR12,
  };
  uint32_t size;

  // R_PRCM: enable the external ZQ calibration resistor block and clear the
  // 240 Ohm pad-calibration code, which the vendor boot0 does before touching
  // the DRAM blocks (u-boot sunxi_dram_init()).
  setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(8));
  clrbits_le32(PRCM_OHMS240_CTRL_REG, 0x3f);

  mctl_auto_detect_rank_width(&para, &sDRAMConfig);
  mctl_auto_detect_dram_size(&para, &sDRAMConfig);

  // Final configuration, programmed for real this time.
  mctl_core_init(&para, &sDRAMConfig);

  size = mctl_calc_size(&sDRAMConfig);

  mctl_set_master_priority();

  return size;
}

const struct h616_dram_config* h616_dram_get_config(void) {
  return &sDRAMConfig;
}

#endif // AWBM_PLATFORM_h616

