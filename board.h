// ============================================================================
//  BOARD-SPECIFIC SETTINGS - one board per file
// ============================================================================
//
// This file is the board layer of the framework. It holds no board value of
// its own: it selects the board file of the current configuration, prepares
// what every board file needs, and ends with the few fallbacks that are the
// same on every board of a SoC. The boards of this tree:
//
//   board_opiz2.h    OrangePi Zero2 (Allwinner H616) - the built-in board of
//                    PLATFORM=h616, and the reference every new board file is
//                    written against: it documents every value with the dts
//                    defconfig or manual line it came from
//   board_x96q.h     X96Q TV box (Allwinner H313, the H616 BGA variant with
//                    the EMAC1/RMII pads on Port A bonded out)
//   board_opiz2w.h   OrangePi Zero 2W (Allwinner H616/H618): LPDDR4 memory,
//                    no Ethernet at all, no HDMI connector, one LED, the
//                    analog codec on a 3.5 mm jack - the board that made the
//                    LPDDR4 DRAM path and the "no Ethernet" knob necessary
//   board_opiz3.h    OrangePi Zero 3 (Allwinner H616/H618): LPDDR4 memory,
//                    EMAC0 on RGMII behind a Motorcomm PHY, HDMI-A connector,
//                    two LEDs, SD card slot without a card-detect switch
//   board_h3.h       the built-in board of PLATFORM=h3. The H3 support predates
//                    this mechanism and its board signals are still hard-wired
//                    in the H3 code paths - the "BOARD-SPECIFIC (H3)" comments
//                    in startup.c, uart.c, fs.c, display.c, ... point at them
//                    - so this file states only the knobs the shared boot code
//                    reads.
//
// A board is selected with "BOARD=x96q PLATFORM=h616 ./configure.sh" (HOW TO
// ADD A BOARD below); without BOARD= the built-in board of the platform is
// used, board_opiz2.h for PLATFORM=h616 and board_h3.h for PLATFORM=h3.
//
// Everything a board file describes is the BOARD, not the SoC: which pin a
// peripheral signal is wired to, which polarity a regulator has, which MDIO
// address the Ethernet PHY answers on, how long the RGMII delay lines have to
// be, which LED blinks, where the console is, which display output the board
// has and with which timing it comes up. Nothing in a board file is a property
// of the SoC itself - the SoC definitions live in ccu.h / ports.h / the driver
// headers, guarded by AWBM_PLATFORM_h616 / AWBM_PLATFORM_h3.
//
// HOW TO FIND EVERY BOARD DEPENDENCY
//   grep -rn "AWBM_BOARD_" *            // the knobs and every use site
//   grep -rn "BOARD-SPECIFIC" *         // the use sites, with a comment
//
// HOW TO ADD A BOARD
//   1. copy board_x96q.h to board_<myboard>.h (it is a complete board
//      description; board_opiz2.h, the built-in Zero2, documents every value
//      with the dts or defconfig line it came from, which is how a board file
//      is written in the first place),
//   2. describe the board: state every knob of the sections below, with the
//      source of the value. A board file REPLACES the built-in board of its
//      platform (see the "#ifdef AWBM_BOARD_HEADER" split), so a knob the file
//      does not name has no value at all: in an "#if" an undefined macro
//      silently reads as 0, and where a number is expected it is a syntax
//      error. Only the fallback section at the very end applies to every
//      board, and only for the few knobs that are the same on all boards of
//      this SoC,
//   3. keep it assembly-safe: boot.S and aarch64_shim.S include this file, so
//      a board file contains #define directives only - no code, no #include,
//      no #error, and no C types. The PORTx names and the
//      AWBM_BOARD_EMAC_PHY_MODE_* constants are available to it (this file
//      includes ports.h for C, and defines the PHY mode constants before it
//      includes the board file),
//   4. select it: "BOARD=x96q PLATFORM=h616 ./configure.sh" - configure.sh
//      accepts a short name, a file name or a path, refuses a name that
//      resolves to no file, and prints which board a configuration describes.
//      It adds -DAWBM_BOARD_HEADER="<file>" to every compile; without that
//      option the built-in board of the platform is used.
//   5. build, and read the DRAM parameters of the board's u-boot defconfig
//      first (CONFIG_DRAM_CLK and the CONFIG_DRAM_SUNXI_* / TPR* values): a
//      board file whose DRAM parameters are the reference board's does not
//      boot, and says nothing while doing so.
//
//   A board file states its values with plain "#define"s: for every knob it
//   describes, the board file IS the value, and such a knob is tuned by
//   editing that board file. "#ifndef" guards are used in one place only, the
//   fallback section at the end of this file (and the DRAM and the codec
//   defaults of h616_dram.h and audio.h), which a board file overrides by
//   naming the knob itself.
//
//   WHAT A BOARD FILE HAS TO DESCRIBE (the section numbers of board_opiz2.h,
//   and the code that reads them):
//     1  console pins, baud rate      uart.c/uart.h, h616_spl_sys.c, boot.S,
//                                     aarch64_shim.S
//     2  LEDs, per LED                led.h, startup.c, h616_spl_sys.c
//     3  SD card slot, WiFi slot      fatfs/mmc_sunxi.c, fs.c, h616_spl.c
//     4  EMAC instance, pads, MDIO    emac_h616.c, emac_h616.h, network.c
//        address, phy-mode, taps
//     5  USB host ports, VBUS pin     usb.c, usb.h
//     6  HDMI / panel / codec / IR,   display.c, tve.c, audio_i2s.c,
//        video mode and timing         audio_hdmi.c, startup.c
//     7  DRAM base, load, shim        h616_spl.c, linker_h616.ld,
//                                     aarch64_shim.S
//     7b SD-card boot layout, SPL     h616_spl_head.S, h616_spl.c, h616_spl.h
//        addresses, CPU frequency
//     7c the SPL's DRAM type (DDR3   h616_dram.h / h616_dram.c, which include
//        and LPDDR4, the knob         this file: a board file names
//        AWBM_H616_DRAM_LPDDR4) and   AWBM_H616_DRAM_LPDDR4 and the eleven
//        the eleven AWBM_H616_DRAM_*  CLK/DX_*/CA_DRI/ODT_EN/TPR* words it
//        words                        needs. The DDR3 words default to the
//                                     reference board's u-boot defconfig
//                                     values, so board_x96q.h names only the
//                                     ones its wiring changes; an LPDDR4
//                                     board names every one of them.
//   A board that has no LED, no HDMI, no panel, no Ethernet PHY, no VBUS
//   switch or no analog codec says so with the HAS_* / _ENABLED knobs, so a
//   driver never has to ask. The only knobs that have a value without a board
//   file naming them are those of the fallback section at the end (the
//   console base address, the early-boot trace, the HAS_* flags); every knob
//   a driver reads as a number has to come from the board file.

#ifndef __BOARD_H__
#define __BOARD_H__

// ---------------------------------------------------------------------------
// What every board header needs, prepared here, before the AWBM_BOARD_HEADER
// split, so that a board file is a plain data file:
//
// AWBM_BOARD_ASSEMBLY_TRANSLATION - 1 when this header is compiled as
//   assembly (boot.S includes it for the console knobs, and that translation
//   must see plain #define's only: ports.h pulls in <stdint.h>, and the
//   static inline helpers of led.h are C). gcc defines __ASSEMBLER__ for .S
//   files, the Linux convention is __ASSEMBLY__, so accept both spellings.
//
// ports.h - the PORTx macros that the pin knobs of every board file name.
//   Used by C code only, because of its <stdint.h>.
//
// AWBM_BOARD_EMAC_PHY_MODE_* - the encoding of a board's "phy-mode", i.e. the
//   answer to "which end of an RGMII link adds the clock/data delay" (the
//   dts "phy-mode" property, section 4 of a board file). These six names are
//   not board values and tuning knobs of a single board, they are the spelling
//   a board value is written with - the same reason the PORTx names are here -
//   so they are defined for every board file, including one selected with
//   BOARD=, and before it is included. emac_h616.c translates them into the
//   MAC's EMAC_SYS_CFG field, the RX/TX delay taps and the PHY's delay cells.
//   The last two have no RGMII delay cells at all:
//     "rmii"  100 MBit, one 25 MHz REF_CLK from the PHY to the MAC, no
//             clock/data delay is specified, and the PHY chips of that class
//             have no delay cells (the X96Q).
//     "mii"   the plain 100 MBit MII bus, everything at its reset value.
// ---------------------------------------------------------------------------
#if defined(__ASSEMBLY__) || defined(__ASSEMBLER__)
#define AWBM_BOARD_ASSEMBLY_TRANSLATION 1
#else
#define AWBM_BOARD_ASSEMBLY_TRANSLATION 0
#endif
#if !AWBM_BOARD_ASSEMBLY_TRANSLATION
#include "ports.h"  // PORTA, PORTC, PORTF, PORTG, PORTH, PORTI, ...
#endif

#define AWBM_BOARD_EMAC_PHY_MODE_RGMII 0
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID 1
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID 2
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID 3
#define AWBM_BOARD_EMAC_PHY_MODE_RMII 4
#define AWBM_BOARD_EMAC_PHY_MODE_MII 5

// ---------------------------------------------------------------------------
// THE BOARD OF THIS CONFIGURATION. A -DAWBM_BOARD_HEADER=<file> (what
// configure.sh's BOARD= emits) selects that file; without it the built-in
// board of the platform is used. A board file replaces the built-in board
// completely - see HOW TO ADD A BOARD above - and the board files are data
// only, so including one here cannot pull in a header, code or a #error.
// ---------------------------------------------------------------------------
#ifdef AWBM_BOARD_HEADER
#include AWBM_BOARD_HEADER  // -DAWBM_BOARD_HEADER="<board_myboard.h>"
#elif defined(AWBM_PLATFORM_h616)
#include "board_opiz2.h"  // the built-in board of PLATFORM=h616
#elif defined(AWBM_PLATFORM_h3)
#include "board_h3.h"  // the built-in board of PLATFORM=h3
#endif

// ---------------------------------------------------------------------------
// Fallbacks for the knobs the earliest boot code and the board-neutral
// framework code read (aarch64_shim.S / boot.S, startup.c, h616_spl_sys.c,
// audio_i2s.c, ...). They follow the "#ifdef AWBM_BOARD_HEADER" split, so
// they apply to the built-in board file and to a board file selected with
// BOARD= alike; every one is #ifndef-guarded, so a board file that names a
// value of its own keeps it. Without this section a board file that says
// nothing about one of these knobs would leave boot.S / aarch64_shim.S
// unassemblable (an undefined macro reads as 0 in an "#if" and is a syntax
// error where a number is expected).
//
// This section is the exception, not the rule: it is only there for knobs that
// are the same for every board of this SoC. A board file has to describe the
// whole board - the console, the LEDs, the SD card, the Ethernet, the USB
// ports, the display, the memory map and the SPL - because a board file
// REPLACES the built-in board of its platform, so none of that board's
// values is visible to another board any more. board_x96q.h is written
// that way and is the template for a new board.
//
// The console knobs are the reason the section exists at all: boot.S and
// aarch64_shim.S run before any driver, so AWBM_BOARD_UART_BASE_ADDR is
// derived from AWBM_BOARD_UART_INDEX, and AWBM_BOARD_EARLY_DEBUG gates the
// whole early trace.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_INDEX
#define AWBM_BOARD_UART_INDEX 0
#endif
#ifndef AWBM_BOARD_EARLY_DEBUG
#define AWBM_BOARD_EARLY_DEBUG 1
#endif
#ifdef AWBM_PLATFORM_h616
#ifndef AWBM_BOARD_UART_BASE_ADDR
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x05000000 + AWBM_BOARD_UART_INDEX * 0x400)
#endif
// What this SoC drives by default: the HDMI TX with its audio input (startup.c
// brings the HDMI audio stream up only when AWBM_BOARD_HAS_HDMI_AUDIO is 1),
// no panel, the SoC's analog codec as the second audio output, no IR, at least
// one LED, and an Ethernet PHY behind the EMAC (network.c runs the EMAC, the
// MDIO bus and lwIP only when AWBM_BOARD_HAS_EMAC is 1).
#ifndef AWBM_BOARD_HAS_HDMI
#define AWBM_BOARD_HAS_HDMI 1
#endif
#ifndef AWBM_BOARD_HAS_HDMI_AUDIO
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#endif
#ifndef AWBM_BOARD_HAS_PANEL
#define AWBM_BOARD_HAS_PANEL 0
#endif
#ifndef AWBM_BOARD_HAS_ANALOG_CODEC
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
#endif
#ifndef AWBM_BOARD_HAS_IR
#define AWBM_BOARD_HAS_IR 0
#endif
#ifndef AWBM_BOARD_HAS_LEDS
#define AWBM_BOARD_HAS_LEDS 1
#endif
// Does this board have an Ethernet MAC/PHY wired at all? network.c brings the
// EMAC, its MDIO bus and lwIP up only when this is 1, which is what every
// board of this SoC family that has Ethernet needs. A board with no Ethernet
// says so here, and that is more than a string: phy_probe() scans MDIO 0..31,
// an unpopulated MDIO bus costs ~3 s of boot time (every mdio_read() waits
// its 50 ms timeout), and the EMAC register block must stay untouched on a
// board whose PHY does not exist (reading a gated Allwinner module can stall
// the AHB).
#ifndef AWBM_BOARD_HAS_EMAC
#define AWBM_BOARD_HAS_EMAC 1
#endif
// The highest CPU clock (MHz) the framework may run the cores at. PLL_CPUX
// electrically reaches 1.8 GHz on this SoC (manual table 3-2), but a clock is
// only allowed together with the core voltage that buys it:
// sun50i-h616-cpu-opp.dtsi asks for 820 mV for 480 and 600 MHz, 860 mV for
// 792, 900 mV for 1008, 960 mV for 1200 and 1120 mV from 1344 up, and this
// framework drives NO PMIC (no RSB/TWI driver, so the AXP305/AXP313 rail
// stays at the voltage the boot loader left on it). The default is the
// frequency the SPL already switched to - AWBM_BOARD_APP_CPU_FREQ_MHZ, or
// AWBM_BOARD_SPL_CPU_FREQ_MHZ when that is 0 - i.e. the framework may select
// any clock the boot loader was configured for and no higher. A board whose
// CPU rail is known to be stronger may name a value of its own, up to 1800.
// This is the ceiling sys_set_cpu_multiplier() (system.c) clamps to, and
// BOARD-SPECIFIC because it is a property of the core supply, not of the SoC.
#ifndef AWBM_BOARD_CPU_FREQ_MAX_MHZ
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0
#define AWBM_BOARD_CPU_FREQ_MAX_MHZ AWBM_BOARD_APP_CPU_FREQ_MHZ
#else
#define AWBM_BOARD_CPU_FREQ_MAX_MHZ AWBM_BOARD_SPL_CPU_FREQ_MHZ
#endif
#endif
#endif  // AWBM_PLATFORM_h616
#ifdef AWBM_PLATFORM_h3
// The H3 values of the shared knobs - the console UART base address and
// AWBM_BOARD_HAS_HDMI_AUDIO - are those of the built-in H3 board file, so
// include it here as well: it has an include guard of its own, which makes
// the include above (an H3 build without BOARD=) a no-op and gives an H3 board
// file selected with BOARD= the same fallbacks.
#include "board_h3.h"
#endif  // AWBM_PLATFORM_h3

#endif  // __BOARD_H__

