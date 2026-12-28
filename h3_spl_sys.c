// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// The H3-specific half of the SPL support code: the console UART bring-up.
// The platform-independent half (the printers, the fatal-error exit, the
// C-library replacements, udelay(), disk_status()) is in spl_support.c, shared
// with the H616 SPL; the API and the constraints are in spl.h.
//
// The H3 has no watchdog guard (unlike the H616): the H3 BROM does not arm
// the timer-block watchdog and u-boot's H3 SPL never touches it, so there is
// nothing to disarm or feed here.

#ifdef AWBM_PLATFORM_h3

#include "spl.h"

#include "board.h"
#include "h3_spl_ccu.h" // ccu.h, in the SPL's plain-address spelling
#include "ports.h"
#include "util.h"

#include <stdint.h>

// Read-modify-write helper (the MMIO accessors come from spl.h); the same
// spelling the H616 SPL files use locally.
#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))

// APB2 (the console UART) clock source: the 24 MHz oscillator, /1, /1. The
// reset value of APB2_CFG is the low-speed oscillator, far too slow for the
// UART, so this has to be programmed before the divisor below is right.
// (clock_sun6i.h APB2_CLK_SRC_OSC24M / APB2_CLK_RATE_N_1 / APB2_CLK_RATE_M.)
#define APB2_CLK_SRC_OSC24M (0x1 << 24)
#define APB2_CLK_RATE_N_1 (0x0 << 16)
#define APB2_CLK_RATE_M_1 (0x0 << 0)

// Bring the console UART up from scratch. The BROM does not touch the pins
// (they come up in their reset state), so without the pin mux there is no
// output at all. UART0 is on PA4 = TX / PA5 = RX, function 2, off the 24 MHz
// oscillator (board_h3.h section 1), so this works before and after
// setup_clocks() alike.
void spl_uart_init(void) {
  // BOARD-SPECIFIC (the board file's section 1, board_h3.h): console pins and
  // function select.
  set_pin_mode(AWBM_BOARD_UART_TX_PORT, AWBM_BOARD_UART_TX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
  set_pin_mode(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
#if AWBM_BOARD_UART_RX_PULL_UP
  set_pin_pull(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN, PIO_PULL_UP);
#endif

  // The UART clock: APB2 from the 24 MHz oscillator, then open the UART0
  // module clock and de-assert its reset. Reading a gated / held-in-reset
  // Allwinner block stalls the bus, and spl_putc() reads LSR, so both have to
  // be open before the first register access below. Written through the
  // accessors, not with the register macro as an lvalue: h3_spl_ccu.h gives
  // this translation unit the plain-address spelling of the ccu.h registers.
  wr32(APB2_CFG, APB2_CLK_SRC_OSC24M | APB2_CLK_RATE_N_1 | APB2_CLK_RATE_M_1);
  setbits_le32(BUS_CLK_GATING3, BIT(16)); // apb2_gate: UART0
  setbits_le32(BUS_SOFT_RST4, BIT(16));   // apb2_reset_cfg: UART0
  udelay(1);

  // 115200 8N1 from 24 MHz: divisor 24e6 / (16 * 115200) = 13
  // (AWBM_BOARD_UART_DIVISOR), programmed behind DLAB.
  wr32(SPL_UART_LCR, (1u << 7) | 3u);
  wr32(SPL_UART_DLL, AWBM_BOARD_UART_DIVISOR);
  wr32(SPL_UART_LCR, 3u);
  wr32(SPL_UART_FCR, 1u); // FIFO enable, which also resets both FIFOs
}

#endif // AWBM_PLATFORM_h3
