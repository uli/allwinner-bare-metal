// ============================================================================
//  BOARD-SPECIFIC SETTINGS - one board per file
// ============================================================================
//
// This file is the board layer of the framework. It holds no board value of
// its own: it selects the board file of the current configuration, prepares
// what every board file needs, and ends with the few fallbacks that are the
// same on every board of a SoC. The boards are the board_*.h files of this
// directory; board_opiz2.h is the built-in board of PLATFORM=h616 and the
// reference a new board file is written against, board_h3.h the built-in
// board of PLATFORM=h3.
//
// A board is selected with "BOARD=x96q PLATFORM=h616 ./configure.sh", which
// passes -DAWBM_BOARD_HEADER="<board_...h>" to every compile; without BOARD=
// the built-in board of the platform is used.
//
// Everything a board file describes is the BOARD, not the SoC: which pin a
// peripheral signal is wired to, which polarity a regulator has, which MDIO
// address the Ethernet PHY answers on, how long the RGMII delay lines have to
// be, which LED blinks, where the console is, which display output the board
// has and with which timing it comes up. Nothing in a board file is a property
// of the SoC itself - the SoC definitions live in ccu.h / ports.h / the driver
// headers, guarded by AWBM_PLATFORM_h616 / AWBM_PLATFORM_h3.
//
// A board file REPLACES the built-in board of its platform completely, so it
// must describe the whole board: a knob it does not name has no value, and an
// undefined macro reads as 0 in an "#if" and is a syntax error where a number
// is expected. Only the fallback section at the very end applies to every
// board, and only for the knobs that are the same on all boards of a SoC.
//
// It stays assembly-safe: boot.S and aarch64_shim.S include this file, so a
// board file contains #define directives only - no code, no #include, no
// #error, no C types. The PORTx names and the AWBM_BOARD_EMAC_PHY_MODE_*
// constants are prepared for it below.
//
// The DRAM parameters decide whether a board boots at all: read them from the
// board's u-boot defconfig (CONFIG_DRAM_CLK and the CONFIG_DRAM_SUNXI_* /
// TPR* words). A board file whose DRAM parameters are the reference board's
// does not boot, and says nothing while doing so. The DRAM type is board data
// too: a board file names AWBM_H616_DRAM_LPDDR4 and the eleven
// AWBM_H616_DRAM_* CLK / DX_* / CA_DRI / ODT_EN / TPR* words (h616_dram.h);
// the DDR3 words default to the reference board's defconfig, an LPDDR4 board
// names every one.
//
// A board file states its values with plain "#define"s - for every knob it
// describes, the board file IS the value. "#ifndef" guards are used in one
// place only, the fallback section at the end of this file (plus the DRAM and
// codec defaults of h616_dram.h and audio.h), and a board file overrides them
// by naming the knob itself.
//
// A board that has no LED, no HDMI, no panel, no Ethernet PHY, no VBUS switch
// or no analog codec says so with the HAS_* / _ENABLED knobs, so a driver
// never has to ask; every knob a driver reads as a number has to come from
// the board file.

#ifndef __BOARD_H__
#define __BOARD_H__

// ---------------------------------------------------------------------------
// What every board header needs, prepared here, before the AWBM_BOARD_HEADER
// split, so that a board file is a plain data file:
//
// AWBM_BOARD_ASSEMBLY_TRANSLATION - 1 when this header is compiled as
//   assembly (boot.S includes it for the console knobs). ports.h pulls in
//   <stdint.h> and led.h's helpers are C, so neither is visible there;
//   __ASSEMBLER__ (gcc) and __ASSEMBLY__ (Linux) name the same thing.
//
// ports.h - the PORTx macros the pin knobs name; C only, because of its
//   <stdint.h>.
//
// AWBM_BOARD_EMAC_PHY_MODE_* - the encoding of the dts "phy-mode", i.e. which
//   end of an RGMII link adds the clock/data delay; emac_h616.c translates it
//   into the MAC's EMAC_SYS_CFG field, the RX/TX delay taps and the PHY's
//   delay cells. They are defined for every board file, like the PORTx names.
//   The last two modes have no RGMII delay cells at all: "rmii" = 100 MBit
//   with one 25 MHz REF_CLK from the PHY to the MAC (the X96Q), "mii" = the
//   plain 100 MBit MII bus, everything at its reset value.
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
// THE BOARD OF THIS CONFIGURATION: -DAWBM_BOARD_HEADER=<file> (configure.sh's
// BOARD=) selects it, otherwise the built-in board of the platform. A board
// file replaces the built-in board completely and is data only, so including
// one here cannot pull in a header, code or a #error.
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
// framework code read (boot.S / aarch64_shim.S, startup.c, h616_spl_sys.c,
// audio_i2s.c, ...). They follow the "#ifdef AWBM_BOARD_HEADER" split, so they
// apply to the built-in board and to a board selected with BOARD= alike, and
// each is #ifndef-guarded so a board file keeps its own value. Without them a
// board file that says nothing about one of these knobs would leave boot.S /
// aarch64_shim.S unassemblable (an undefined macro reads as 0 in an "#if", a
// syntax error where a number is expected). Only knobs that are the same on
// every board of this SoC belong here.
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
// Does this board have an eMMC on mmc2? mmc_sunxi.c drives it (pdrv 1,
// FatFs volume "emmc") when this is 1, and the SPLs load the application
// image from it - the same raw sector the SD card image lives on - when the
// BROM booted from it; a boot from one device never loads an image from the
// other. Which controller carries the eMMC (mmc2 on both H3 and H616) and
// the pin mux are properties of the SoC, not of the board: the driver
// hardcodes them, so a board only states that its eMMC exists. A board
// without eMMC leaves this at the fallback 0.
#ifndef AWBM_BOARD_HAS_EMMC
#define AWBM_BOARD_HAS_EMMC 0
#endif
// Does this board have an Ethernet MAC/PHY wired at all? network.c brings the
// EMAC, its MDIO bus and lwIP up only when this is 1. A board with no
// Ethernet must say so here: phy_probe() scans MDIO 0..31, and an unpopulated
// MDIO bus costs ~3 s of boot time (every mdio_read() waits its 50 ms
// timeout); the EMAC register block must stay untouched on a board whose PHY
// does not exist (reading a gated Allwinner module can stall the AHB).
#ifndef AWBM_BOARD_HAS_EMAC
#define AWBM_BOARD_HAS_EMAC 1
#endif
// The highest CPU clock (MHz) the framework may run the cores at. A clock is
// only allowed with the core voltage that buys it: sun50i-h616-cpu-opp.dtsi
// asks 820 mV for 480/600 MHz, 860 mV for 792, 900 mV for 1008, 960 mV for
// 1200 and 1120 mV from 1344 up, and this framework drives NO PMIC (no
// RSB/TWI driver), so the AXP305/AXP313 rail stays where the boot loader left
// it. PLL_CPUX reaches 1.8 GHz electrically (manual table 3-2). The default
// is the frequency the SPL already switched to (AWBM_BOARD_APP_CPU_FREQ_MHZ,
// else AWBM_BOARD_SPL_CPU_FREQ_MHZ) - no clock higher than the boot loader
// was configured for. A board with a stronger CPU rail may name a higher
// value, up to 1800. sys_set_cpu_multiplier() clamps to this (system.h).
#ifndef AWBM_BOARD_CPU_FREQ_MAX_MHZ
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0
#define AWBM_BOARD_CPU_FREQ_MAX_MHZ AWBM_BOARD_APP_CPU_FREQ_MHZ
#else
#define AWBM_BOARD_CPU_FREQ_MAX_MHZ AWBM_BOARD_SPL_CPU_FREQ_MHZ
#endif
#endif
// 1 = the board's first host port is the USB0 OTG companion controller (the
// EHCI0/OHCI0 pair at 0x05101000) instead of HOST1: usb.c maps port 1 onto
// the companion and usb_h616.c brings PHY0 up as a host and routes it away
// from the MUSB. Unlike on the H3, where the companion is the board's only
// host port, an H616 board can keep HOST1..3 as well, so its port count
// (AWBM_BOARD_USB_HOST_PORTS) runs past 1. A board that wires only HOST1..3
// leaves this at 0.
#ifndef AWBM_BOARD_USB_OTG_HOST
#define AWBM_BOARD_USB_OTG_HOST 0
#endif
#endif  // AWBM_PLATFORM_h616
#ifdef AWBM_PLATFORM_h3
// The H3 values of the shared knobs - the console UART base address and
// AWBM_BOARD_HAS_HDMI_AUDIO - are those of the built-in H3 board file, so
// include it here as well: it has an include guard of its own, which makes
// the include above (an H3 build without BOARD=) a no-op and gives an H3 board
// file selected with BOARD= the same fallbacks.
#include "board_h3.h"
// How many host ports usb.c brings up (ports 1..n). An H3 board wires the
// USB1..3 OHCI/EHCI pairs; a board whose only host connector is the USB0 OTG
// companion (the M2 Zero) names 1 and sets AWBM_BOARD_USB_OTG_HOST. There is
// no VBUS switch to describe on an H3.
#ifndef AWBM_BOARD_USB_HOST_PORTS
#define AWBM_BOARD_USB_HOST_PORTS 3
#endif
// 1 = the board's first host port is the USB0 OTG companion controller
// (ehci0/ohci0 at 0x01c1a000) instead of USB1: usb.c maps port 1 onto the
// companion, usb_h3.c brings its PHY0 up as a host and routes it away from
// the MUSB, and the port count must be 1. A board that wires USB1..3 leaves
// this at 0.
#ifndef AWBM_BOARD_USB_OTG_HOST
#define AWBM_BOARD_USB_OTG_HOST 0
#endif
#endif  // AWBM_PLATFORM_h3

#endif  // __BOARD_H__
