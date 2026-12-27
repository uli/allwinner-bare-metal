// ---------------------------------------------------------------------------
// board_h3.h - board description of the framework's H3 build, a generic
// Allwinner H3 board (4x Cortex-A7, DRAM at 0x40000000).
//
// The H3 support predates the board-layer mechanism: the board signals stay
// hard-wired in the H3 code paths of the drivers (the "BOARD-SPECIFIC (H3)"
// comments in startup.c, uart.c, fs.c, display.c, ... point at them), so only
// the knobs the shared boot code and the board-neutral code read are stated
// here - the console UART of the early boot trace (boot.S, aarch64_shim.S,
// startup.c), the HDMI audio and the EMAC.
//
// board.h includes this file TWICE: in the built-in-board slot of its
// AWBM_BOARD_HEADER split and again in the fallback section, the second time
// after the board file that a BOARD= selects. Hence the include guard of this
// file and the #ifndef guards of the knobs below: a plain "#define" (the
// shape of the H616 board files) would be a redefinition there, and the
// guards are what let an H3 board file name AWBM_BOARD_NAME,
// AWBM_BOARD_UART_BASE_ADDR, AWBM_BOARD_HAS_HDMI_AUDIO and
// AWBM_BOARD_HAS_EMAC of its own.
//
// Sources: Allwinner_H3_Datasheet_V1.2_clean.txt and the H3 code paths of this
// framework (uart.c, startup.c, display.c, fs.c), which are the origin of
// every value below.
// ---------------------------------------------------------------------------

#ifndef __BOARD_H3_H__
#define __BOARD_H3_H__

#ifndef AWBM_BOARD_NAME
#define AWBM_BOARD_NAME "generic Allwinner H3 board"
#endif

// ---------------------------------------------------------------------------
// 1. Console serial port, the register base of the early boot trace
//    uart0 at 0x01C28000, PA4 = TX / PA5 = RX, mux 2, the same 24 MHz
//    oscillator and divisor as the H616 one: the Sunxi UART IP is identical
//    (THR at +0x000, gated by LSR[5] at +0x14).
//    boot.S and aarch64_shim.S need this base as a plain number, before any
//    driver header; AWBM_BOARD_UART_INDEX (0 = uart0) comes from board.h.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_BASE_ADDR
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x01C28000 + AWBM_BOARD_UART_INDEX * 0x400)
#endif

// ---------------------------------------------------------------------------
// 6. Display, the audio the board wires to it
//    The shared display block gates the HDMI audio stream on this knob, so
//    state it. Unstated HAS_* knobs read as 0 in an "#if", which is what the
//    H3 code paths do.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_HDMI_AUDIO
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#endif

// ---------------------------------------------------------------------------
// 4. Ethernet
//    network.c gates the EMAC, its MDIO bus and lwIP on this knob: an
//    unstated macro reads as 0 in an "#if" and would switch the H3 network
//    stack off, so state 1.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_EMAC
#define AWBM_BOARD_HAS_EMAC 1
#endif

// ---------------------------------------------------------------------------
// eMMC
//    mmc_sunxi.c drives the eMMC on mmc2 when this is 1. No current H3 board
//    has one, so the fallback is 0. An H3 board with eMMC must be configured
//    with LIBH3_MMC=off, so that fatfs/mmc_sunxi.c (which drives the eMMC) is
//    built in place of the lib-h3 SD-only diskio; fs.c warns if that pairing
//    is missed.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_EMMC
#define AWBM_BOARD_HAS_EMMC 0
#endif

#endif  // __BOARD_H3_H__

