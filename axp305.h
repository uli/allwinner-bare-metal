// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// AXP305 PMIC of the H616 TV boxes, on the R-domain RSB bus. See axp305.c.
#ifndef __AXP305_H__
#define __AXP305_H__

#include <stdbool.h>
#include <stdint.h>

// Bring up the RSB bus and identify the PMIC behind it. True when an AXP305
// answers; the register accessors below then work.
bool axp305_init(void);

// AXP305 register access. axp305_read returns 0 when the PMIC is unreachable.
uint8_t axp305_read(uint8_t reg);
bool axp305_write(uint8_t reg, uint8_t val);

// ALDO1 at 3.3 V: the analog supply of the built-in AC300 EPHY (the dts
// phy-supply of emac1). Its enable bit is OTP-customizable and may be off at
// power-up, so the EPHY driver calls this before its MDIO power-up sequence.
bool axp305_aldo1_enable(void);

#endif  // __AXP305_H__
