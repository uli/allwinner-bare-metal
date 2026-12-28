// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// The H616-specific half of the SPL support code: the console UART bring-up
// and the watchdog guard. The platform-independent half (the printers, the
// fatal-error exit, the C-library replacements, udelay(), disk_status()) is in
// spl_support.c, shared with the H3 SPL; the API and the constraints are in
// spl.h (via h616_spl.h).

#ifdef AWBM_PLATFORM_h616

#include "h616_spl.h"

#include "board.h"
#include "h616_spl_ccu.h"  // ccu.h, in the SPL's plain-address spelling
#include "ports.h"
#include "util.h"

#include <stdint.h>

// Bring the console UART up from scratch. The BROM does not touch the pins
// (they come up in their reset state, mux 0xf "IO disable" on port H), so
// without the pin mux there is no output at all. The clock source of UART0 is
// the 24 MHz oscillator on both platforms (board_opiz2.h section 1), so this
// works before and after setup_clocks() alike.
void spl_uart_init(void) {
  // BOARD-SPECIFIC (the board file's section 1, board_opiz2.h): console pins
  // and function select.
  set_pin_mode(AWBM_BOARD_UART_TX_PORT, AWBM_BOARD_UART_TX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
  set_pin_mode(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
#if AWBM_BOARD_UART_RX_PULL_UP
  set_pin_pull(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN, PIO_PULL_UP);
#endif

  // Module clock: UART_BGR_REG (manual 3.3.5.90) bit16 = reset de-assert,
  // bit0 = gating. Both, because reading a gated Allwinner block stalls the
  // bus and spl_putc() reads LSR. Written through the accessors, not with the
  // register macro as an lvalue: h616_spl_ccu.h gives this translation unit
  // the plain-address spelling of the ccu.h registers.
  wr32(UART_BGR_REG, rd32(UART_BGR_REG) | BIT(16) | BIT(0));

  // 115200 8N1 from 24 MHz: divisor 24e6 / (16 * 115200) = 13
  // (AWBM_BOARD_UART_DIVISOR), programmed behind DLAB.
  wr32(SPL_UART_LCR, (1u << 7) | 3u);
  wr32(SPL_UART_DLL, AWBM_BOARD_UART_DIVISOR);
  wr32(SPL_UART_LCR, 3u);
  wr32(SPL_UART_FCR, 1u); // FIFO enable, which also resets both FIFOs
}

// ---- Watchdog ----
//
// WDOG_MODE_REG bit0 (the enable) is documented as R/W1S, "0: No effect"
// (manual 3.6.6.13), and WDOG_CFG_REG comes out of reset as 1 = "to whole
// system" (manual 3.6.6.12), so an armed watchdog resets the board and
// software is not documented to be able to disarm it again.
//
// The H616 BROM does not arm it: the mainline chain (u-boot SPL -> u-boot
// proper -> Linux) never touches 0x030090b8 - u-boot's
// configs/orangepi_zero2_defconfig has no CONFIG_WDT, and mach-sunxi uses the
// watchdog only in reset_cpu() - and boots and runs stably. A vendor boot0, a
// FEL-loaded 1st stage, a U-Boot built with CONFIG_WDT, or this framework's
// own sys_reset() on the U-Boot path can leave it armed, and DRAM init plus a
// several-hundred-kilobyte SD load is exactly the kind of work that can exceed
// the 0.5 s default interval, so the SPL checks the state before it starts.
static int wdt_armed;

void spl_wdt_guard(void) {
  // Open the clock gate and de-assert the reset of the register file the three
  // watchdog registers live in, BEFORE the first read.
  //
  // WDOG_CTRL/CFG/MODE are offsets 0x00b0/0x00b4/0x00b8 of the module whose
  // base the manual's 3.6.5 register list gives as "Timer 0x03009000" - the
  // same register file as TMR0/TMR1, i.e. the HSTIMER block. HSTIMER_BGR_REG
  // (manual 3.3.5.65, CCU + 0x73c) gates and resets it, and its Default Value
  // is 0x0000_0000 = HSTIMER_GATING bit0 "0: Mask" and HSTIMER_RST bit16
  // "0: Assert". The BROM leaves that register at its reset value, and reading
  // a gated / held-in-reset Allwinner block stalls the AHB - so the read of
  // WDOG_MODE_REG below, the SPL's FIRST access to this block, is enough to
  // stop the boot with no further output at all.
  //
  // No known-good chain proves the read is safe: u-boot compiles
  // mach-sunxi/timer.c only for a non-ARM64 CPU ("ifndef CONFIG_ARM64" in
  // arch/arm/mach-sunxi/Makefile) and its sun50i-h616 SPL is an ARM64 build
  // that uses the architected timer, so it never touches 0x03009000; mainline
  // has no H616 timer node at all and its sunxi_wdt only writes the block,
  // which is driven by the gate/reset pair this SoC's clock driver names
  // (linux-6.1.55/drivers/clk/sunxi-ng/ccu-sun50i-h616.c: bus_hstimer_clk at
  // 0x73c BIT(0), RST_BUS_HSTIMER at 0x73c BIT(16)). Opening both is a no-op
  // when an earlier stage already did it. Accessors, not an lvalue: see the
  // UART_BGR_REG site above (h616_spl_ccu.h, address spelling).
  wr32(HSTIMER_BGR_REG, rd32(HSTIMER_BGR_REG) | BIT(16) | BIT(0));
  udelay(1); // let the block come out of reset before its registers are read

  if ((rd32(WDOG_MODE_REG) & WDOG_MODE_EN) == 0)
    return;

  // The mainline way out: linux-6.1.55/drivers/watchdog/sunxi_wdt.c's
  // sunxi_wdt_stop() is writel(0, mode) (sun6i_wdt_reg, wdt_key_val = 0) and
  // sunxi_wdt_probe() calls it on every H616 board, whose DTS node is
  // status = "okay".
  wr32(WDOG_MODE_REG, 0);
  if ((rd32(WDOG_MODE_REG) & WDOG_MODE_EN) == 0) {
    spl_puts("wdt: was armed, disabled\r\n");
    return;
  }

  // The documented R/W1S case: the interval and the enable bit are the only
  // writable bits of MODE (7:4 and 0), so take the longest interval (16 s)
  // and feed the counter for the rest of the boot. A reset is not an option
  // here: the SPL is the thing that has to bring the board up.
  wr32(WDOG_CFG_REG, WDOG_CFG_TO_WHOLE_SYSTEM);
  wr32(WDOG_MODE_REG, WDOG_MODE_INTV(WDOG_INTV_16S) | WDOG_MODE_EN);
  wr32(WDOG_CTRL_REG, WDOG_CTRL_KEY | WDOG_CTRL_RESTART);
  wdt_armed = 1;
  spl_puts("wdt: armed and not clearable, feeding (16s interval)\r\n");
}

// WDOG_CTRL_REG: bits 12:1 must hold 0xA57, bit0 restarts the counter
// (manual 3.6.6.11, and the same write in manual 3.6.4.3, in u-boot's
// WDT_CTRL_KEY | WDT_CTRL_RESTART and in Linux's WDT_CTRL_RELOAD).
void spl_wdt_feed(void) {
  if (wdt_armed)
    wr32(WDOG_CTRL_REG, WDOG_CTRL_KEY | WDOG_CTRL_RESTART);
}

// The BROM's FEL loop never feeds the watchdog, so a stage that hands the
// board to it has to know when an alive watchdog will reset the board.
int spl_wdt_is_armed(void) { return wdt_armed; }

#endif // AWBM_PLATFORM_h616
