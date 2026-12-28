// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#ifndef __H616_SPL_H__
#define __H616_SPL_H__

#ifdef __cplusplus
extern "C" {
#endif

// The H616 first stage loader (SPL): h616_spl.c / h616_spl_sys.c /
// h616_spl_head.S. The constraints, the MMIO accessors, the console, the
// C-library replacements and the FEL hand-back are shared with the H3 SPL and
// live in spl.h (included below); this header adds the H616-only pieces.
//
// The SPL runs in AArch32 at EL3, straight out of the vendor BROM, with
//
//  - no C library (the toolchain's multilib has no AArch32 libgcc for
//    -mcpu=cortex-a53, so the SPL must not reference *any* compiler runtime
//    helper: no 64-bit divisions, no unaligned 64-bit shifts by a variable),
//  - DRAM not yet initialized (only the 32 KiB of SRAM A1 at 0x00020000 and
//    the MMIO region are usable),
//  - the core at the 24 MHz oscillator (the BROM leaves the clock tree in the
//    reset state; setup_clocks() in h616_spl.c raises CPUSYS_CFG0/APB2 and
//    PLL_PER0),
//  - MMU and caches off.

#ifdef AWBM_PLATFORM_h616

#include "spl.h"

// ---- Watchdog guard ----
//
// WDOG_MODE_REG bit0 is documented as R/W1S (manual 3.6.6.13) and
// WDOG_CFG_REG defaults to "to whole system" (manual 3.6.6.12), so a watchdog
// armed by an earlier stage (vendor boot0, a FEL image, a U-Boot with
// CONFIG_WDT, a previous sys_reset()) resets the board and cannot be
// disarmed. The H616 BROM does not arm it.
//
//  spl_wdt_guard() - disarm the watchdog (mainline's writel(0, MODE)); if the
//    enable bit turns out to be the documented R/W1S, set the interval to 16s
//    and remember that the counter has to be restarted. Call it before
//    anything that can take time.
//  spl_wdt_feed()  - restart the counter (KEY | RESTART) in that case, do
//    nothing otherwise. Call it at every stage boundary of the boot.
void spl_wdt_guard(void);
void spl_wdt_feed(void);
int spl_wdt_is_armed(void);

// ---- Hand the application over (h616_spl_head.S) ----

// Start the application at the AArch32 EL3 the BROM left the core in. The
// EL3 -> Non-secure EL1 hand-off, the Secure-only NSACR and GIC priming
// included, is the application's own: boot.S's el3_handover_to_el1 macro, the
// one every H616 entry (this SPL, the USB FEL load, the U-Boot shim) uses.
// Never returns.
void spl_enter_el3(uint32_t entry)
  __attribute__((noreturn));

#endif // AWBM_PLATFORM_h616

#ifdef __cplusplus
}
#endif

#endif // __H616_SPL_H__
