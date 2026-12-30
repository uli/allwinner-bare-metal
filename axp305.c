// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// AXP305 PMIC of the H616 TV boxes (the H96 Max and its relatives).
//
// The boxes wire the AXP305 to the R (always-on) domain's RSB controller on
// PL0 (SCK) / PL1 (SDA), R_PIO function 2; both mainline (sun50i-h616-box.dts,
// drivers/bus/sunxi-rsb.c) and TF-A (drivers/allwinner/sunxi_rsb.c) use this
// bus for the PMIC. The built-in AC300 EPHY of emac1 runs from ALDO1 (the dts
// phy-supply), whose enable bit is OTP-customizable and can be off at
// power-up - this driver turns it on so the EPHY has its analog rail.
//
// RSB is a parity-protected bus with runtime addresses; the controller is
// brought up and driven the way TF-A does it - polled status, no interrupts.

#include <stdbool.h>
#include <stdint.h>
#include "system.h"  // udelay()
#include <util.h>    // MEM(), BIT()
#include "ports.h"   // PORTL, set_pin_mode/drive/pull
#include "axp305.h"

// R-domain blocks (TF-A plat/allwinner/sun50i_h616/include/sunxi_mmap.h).
#define R_PIO_BASE  0x07022000
#define R_PRCM_BASE 0x07010000
#define RSB_BASE    0x07083000

// RSB controller registers (TF-A sunxi_rsb.c and Linux sunxi-rsb.c agree).
#define RSB_CTRL MEM(RSB_BASE + 0x00)  // bit0 soft reset, bit7 start transfer
#define RSB_CCR  MEM(RSB_BASE + 0x04)
#define RSB_INTE MEM(RSB_BASE + 0x08)
#define RSB_INTS MEM(RSB_BASE + 0x0c)  // bit0 done, bit1 error, bit2 busy
#define RSB_ADDR MEM(RSB_BASE + 0x10)  // slave register to read / write
#define RSB_DATA MEM(RSB_BASE + 0x1c)
#define RSB_DMCR MEM(RSB_BASE + 0x28)  // device-mode (init) control
#define RSB_CMD  MEM(RSB_BASE + 0x2c)
#define RSB_DAR  MEM(RSB_BASE + 0x30)  // 23:16 runtime, 15:0 hardware address

#define RSB_CTRL_SOFT_RST BIT(0)
#define RSB_CTRL_START    BIT(7)

#define RSB_CMD_RD8  0x8b
#define RSB_CMD_WR8  0x4e
#define RSB_CMD_STRA 0xe8

// RSB gate and reset in the R PRCM (Linux ccu-sun50i-h6-r.c: r_apb2_rsb_clk
// at 0x1bc bit0, RST_R_APB2_RSB at 0x1bc bit16). The H6/H616 leave the R_PIO
// clock on, so only the controller's own gate and reset are programmed.
#define RSB_BGR_REG MEM(R_PRCM_BASE + 0x1bc)
#define RSB_GATING  BIT(0)   // 1 = clock passes
#define RSB_RST     BIT(16)  // 1 = de-asserted

// 24 MHz source divided by 8 = 3 MHz, the AXP305's RSB maximum; bit8 adds one
// cycle of SDA output delay (TF-A rsb_set_bus_speed).
#define RSB_CCR_3MHZ 0x103

// AXP305 RSB addressing: hardware address 0x745, runtime address 0x3a (TF-A
// get_rsb_rt_address, Linux sunxi_rsb_addr_maps).
#define AXP305_RSB_HW_ADDR 0x745
#define AXP305_RSB_RT_ADDR 0x3a

// AXP305 registers (datasheet REG 03/10/17/3e, TF-A axp805.c regulator table).
#define AXP305_REG_CHIP_ID  0x03  // bits 7:6 = 01 identify the AXP305
#define AXP305_REG_OUT_ON_1 0x10  // bit5 ALDO1, bits 4:0 DCDC-A..E
#define AXP305_REG_ALDO1_V  0x17  // bits 4:0 = (mV - 700) / 100
#define AXP305_CHIP_ID_MASK 0xcf
#define AXP305_CHIP_ID_AXP305 0x40
#define AXP305_ALDO1_ENABLE BIT(5)
#define AXP305_ALDO1_MV 3300

static uint8_t rsb_rt_addr;  // 0 until axp305_init() succeeded

// Wait for `mask` in *reg to clear; false on timeout. Bounded so a missing
// controller clock cannot hang the boot.
static bool rsb_wait_clear(volatile uint32_t *reg, uint32_t mask)
{
  for (int i = 0; i < 100000; i++)
    if (!(*reg & mask))
      return true;
  return false;
}

// Start the transaction programmed into the controller and check its status
// (TF-A rsb_wait_stat). INTS is write-1-to-clear; clearing it keeps a stale
// error bit from failing later transactions.
static bool rsb_run(void)
{
  RSB_CTRL = RSB_CTRL_START;
  if (!rsb_wait_clear(&RSB_CTRL, RSB_CTRL_START))
    return false;
  uint32_t stat = RSB_INTS;
  RSB_INTS = stat;
  return stat == BIT(0);
}

static bool rsb_read8(uint8_t reg, uint8_t *val)
{
  RSB_CMD = RSB_CMD_RD8;
  RSB_DAR = (uint32_t)rsb_rt_addr << 16;
  RSB_ADDR = reg;
  if (!rsb_run())
    return false;
  *val = RSB_DATA & 0xff;
  return true;
}

static bool rsb_write8(uint8_t reg, uint8_t val)
{
  RSB_CMD = RSB_CMD_WR8;
  RSB_DAR = (uint32_t)rsb_rt_addr << 16;
  RSB_ADDR = reg;
  RSB_DATA = val;
  return rsb_run();
}

// Pins, controller clock/reset, soft reset and bus speed (TF-A
// sunxi_init_platform_r_twi + rsb_init_controller + rsb_set_bus_speed).
static void rsb_init_controller(void)
{
  set_pin_mode(PORTL, 0, 2);  // PL0 = s_rsb SCK
  set_pin_mode(PORTL, 1, 2);  // PL1 = s_rsb SDA
  set_pin_drive(PORTL, 0, 2);
  set_pin_drive(PORTL, 1, 2);
  set_pin_pull(PORTL, 0, PIO_PULL_UP);
  set_pin_pull(PORTL, 1, PIO_PULL_UP);

  RSB_BGR_REG |= RSB_GATING;
  udelay(1);
  RSB_BGR_REG &= ~RSB_RST;
  udelay(1);
  RSB_BGR_REG |= RSB_RST;

  RSB_CTRL = RSB_CTRL_SOFT_RST;
  rsb_wait_clear(&RSB_CTRL, RSB_CTRL_SOFT_RST);

  RSB_CCR = RSB_CCR_3MHZ;
}

// Broadcast "write 0x7c (RSB) to register 0x3e" so the PMIC leaves its
// power-on TWSI mode (TF-A rsb_set_device_mode, Linux sunxi_rsb_init_device_mode).
static bool rsb_set_device_mode(void)
{
  RSB_DMCR = BIT(31) | (0x7c << 16) | (0x3e << 8);
  bool ok = rsb_wait_clear(&RSB_DMCR, BIT(31));
  RSB_INTS = RSB_INTS;
  return ok;
}

static bool rsb_assign_runtime_address(void)
{
  RSB_DAR = AXP305_RSB_HW_ADDR | ((uint32_t)AXP305_RSB_RT_ADDR << 16);
  RSB_CMD = RSB_CMD_STRA;
  return rsb_run();
}

bool axp305_init(void)
{
  if (rsb_rt_addr)
    return true;

  rsb_init_controller();
  if (!rsb_set_device_mode())
    return false;

  // Best effort: a PMIC that already carries the runtime address (a warm
  // reboot that kept RSB mode) NACKs the re-assignment, so the chip-id read
  // below - not this command - decides whether the PMIC is reachable.
  rsb_assign_runtime_address();
  rsb_rt_addr = AXP305_RSB_RT_ADDR;

  uint8_t id;
  if (!rsb_read8(AXP305_REG_CHIP_ID, &id) ||
      (id & AXP305_CHIP_ID_MASK) != AXP305_CHIP_ID_AXP305)
  {
    rsb_rt_addr = 0;  // keep the guard above from claiming a failed init
    return false;
  }
  return true;
}

uint8_t axp305_read(uint8_t reg)
{
  uint8_t val;
  if (!rsb_rt_addr || !rsb_read8(reg, &val))
    return 0;
  return val;
}

bool axp305_write(uint8_t reg, uint8_t val)
{
  if (!rsb_rt_addr)
    return false;
  return rsb_write8(reg, val);
}

bool axp305_aldo1_enable(void)
{
  if (!rsb_rt_addr)
    return false;

  // Register 0x10 also carries the DCDC enables that power the SoC, so it is
  // read first and left untouched when the read fails - writing the 0 a failed
  // read returns would switch those rails off.
  uint8_t out_on_1;
  if (!rsb_read8(AXP305_REG_OUT_ON_1, &out_on_1))
    return false;

  // Voltage first, then the enable bit (TF-A axp_set_voltage).
  if (!rsb_write8(AXP305_REG_ALDO1_V, (AXP305_ALDO1_MV - 700) / 100))
    return false;
  return rsb_write8(AXP305_REG_OUT_ON_1, out_on_1 | AXP305_ALDO1_ENABLE);
}
