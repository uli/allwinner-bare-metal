// ---------------------------------------------------------------------------
// board_h3.h - board description of the framework's H3 build, a generic
// Allwinner H3 board (4x Cortex-A7, DRAM at 0x40000000).
//
// This file is the built-in board of PLATFORM=h3: board.h includes it for an
// H3 build, in both of the places where it includes a board file (the built-in
// board slot of the AWBM_BOARD_HEADER split, and its fallback section, so that
// an H3 board file can rely on the knobs below as well). It has an include
// guard of its own for exactly that reason.
//
// WHY IT IS SO MUCH SHORTER THAN A H616 BOARD FILE
//   The H3 support of this framework predates the board-layer mechanism, and
//   its board signals stay hard-wired in the H3 code paths of the drivers: the
//   "BOARD-SPECIFIC (H3)" comments in startup.c, uart.c, fs.c, display.c, ...
//   point at them. A new H3 board is written the way board_x96q.h is - one
//   file, every knob named, selected with "BOARD=<name> PLATFORM=h3" - and
//   needs the corresponding knobs to be read by the H3 code paths first. The
//   H3 knobs that exist today are the three named below, and nothing else.
//
// What the shared boot code and the board-neutral framework code read on H3 is
// the three knobs below: the console UART of the early boot trace
// (AWBM_BOARD_UART_INDEX / AWBM_BOARD_UART_BASE_ADDR, AWBM_BOARD_EARLY_DEBUG -
// boot.S, aarch64_shim.S, startup.c, h616_spl_sys.c) and
// AWBM_BOARD_HAS_HDMI_AUDIO (startup.c). AWBM_BOARD_UART_INDEX and
// AWBM_BOARD_EARLY_DEBUG are stated in board.h's fallback section, which
// applies to every board of every platform; the two H3-specific values are
// here.
//
// Like every board file of this framework this file is data only - no code, no
// #include, no #error, no C types. The rules for a board file, the meaning of
// each knob and the checklist for a new board are in board.h.
//
// The three knobs below keep the #ifndef guard that the two H616 board files
// no longer have: board.h includes this file TWICE, and its second include,
// inside the fallback section, runs after the board file that a BOARD= selects.
// The guard is what lets such an H3 board file name AWBM_BOARD_NAME,
// AWBM_BOARD_UART_BASE_ADDR and AWBM_BOARD_HAS_HDMI_AUDIO of its own - a plain
// "#define" at this place, the shape of board_opiz2.h and board_x96q.h, would
// be a redefinition there.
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
//    The console of the H3 boot path is the UART uart.c uses: uart0 at
//    0x01C28000, PA4 = TX / PA5 = RX, mux 2, running from the same 24 MHz
//    oscillator at the same divisor as the H616 one (the Sunxi UART block is
//    the same IP on both SoCs, THR at +0x000 gated by LSR[5] at +0x14).
//    boot.S and aarch64_shim.S need that base as a plain number, before any
//    driver header, and AWBM_BOARD_UART_INDEX (0 = uart0) comes from board.h's
//    fallback section.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_BASE_ADDR
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x01C28000 + AWBM_BOARD_UART_INDEX * 0x400)
#endif

// ---------------------------------------------------------------------------
// 6. Display, the audio the board wires to it
//    startup.c has always started the HDMI audio stream on H3 when
//    display_init() succeeded; the shared display block gates that on this
//    knob, so state it. The remaining HAS_* knobs stay unstated on H3: they
//    read as 0 in an "#if", which is the behaviour the H3 code paths have
//    always had.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_HDMI_AUDIO
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#endif

// ---------------------------------------------------------------------------
// 4. Ethernet
//    network.c gates the EMAC, its MDIO bus and lwIP on
//    AWBM_BOARD_HAS_EMAC, and the H3 build has always had its EMAC brought up
//    by network_init(), so the shared code needs the value 1 here: an
//    unstated macro reads as 0 in an "#if" and would switch the H3 network
//    stack off. board.h includes this file a second time from its fallback
//    section, which is why the knob is #ifndef-guarded here as well.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_EMAC
#define AWBM_BOARD_HAS_EMAC 1
#endif

#endif  // __BOARD_H3_H__

