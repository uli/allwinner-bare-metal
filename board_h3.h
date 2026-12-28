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

//    The console pins and the baud rate, which the SPL (h3_spl_sys.c) and the
//    application's uart_init() both need. The H3 BROM leaves the pins in their
//    reset state, so a stage that prints has to mux them itself. UART0 is on
//    PA4 = TX / PA5 = RX, function 2, off the 24 MHz oscillator: divisor
//    24e6 / (16 * 115200) = 13. (uart.c hardcodes the same pins for the H3.)
#ifndef AWBM_BOARD_UART_BAUD
#define AWBM_BOARD_UART_BAUD 115200
#endif
#ifndef AWBM_BOARD_UART_CLK_HZ
#define AWBM_BOARD_UART_CLK_HZ 24000000
#endif
#ifndef AWBM_BOARD_UART_DIVISOR
#define AWBM_BOARD_UART_DIVISOR \
  (AWBM_BOARD_UART_CLK_HZ / (16 * AWBM_BOARD_UART_BAUD))
#endif
#ifndef AWBM_BOARD_UART_TX_PORT
#define AWBM_BOARD_UART_TX_PORT PORTA
#endif
#ifndef AWBM_BOARD_UART_TX_PIN
#define AWBM_BOARD_UART_TX_PIN 4
#endif
#ifndef AWBM_BOARD_UART_RX_PORT
#define AWBM_BOARD_UART_RX_PORT PORTA
#endif
#ifndef AWBM_BOARD_UART_RX_PIN
#define AWBM_BOARD_UART_RX_PIN 5
#endif
#ifndef AWBM_BOARD_UART_PIN_MUX
#define AWBM_BOARD_UART_PIN_MUX 2
#endif
// RX must not float when nothing is attached (u-boot's H3 gpio_init() pulls it
// up too).
#ifndef AWBM_BOARD_UART_RX_PULL_UP
#define AWBM_BOARD_UART_RX_PULL_UP 1
#endif

// ---------------------------------------------------------------------------
// 2. LEDs. The generic board's power LED is PL10 in the R_PIO bank, active
// high (the OrangePi One dts: pwr_led { gpios = <&r_pio 0 10
// GPIO_ACTIVE_HIGH>; }). The board has no second LED, so the logical "mmc"
// LED maps to the same pin (board_opiz2.h section 2 for the mapping).
// startup.c lights the status LED through led.h's helpers.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_HAS_LEDS
#define AWBM_BOARD_HAS_LEDS 1
#endif
#ifndef AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_ACTIVE_LOW 0
#endif
#ifndef AWBM_BOARD_LED_STATUS_PORT
#define AWBM_BOARD_LED_STATUS_PORT PORTL
#endif
#ifndef AWBM_BOARD_LED_STATUS_PIN
#define AWBM_BOARD_LED_STATUS_PIN 10
#endif
#ifndef AWBM_BOARD_LED_STATUS_ACTIVE_LOW
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#endif
#ifndef AWBM_BOARD_LED_MMC_PORT
#define AWBM_BOARD_LED_MMC_PORT PORTL
#endif
#ifndef AWBM_BOARD_LED_MMC_PIN
#define AWBM_BOARD_LED_MMC_PIN 10
#endif
#ifndef AWBM_BOARD_LED_MMC_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#endif

// ---------------------------------------------------------------------------
// 3. SD card detect. The generic board's slot (mmc0, PF0..PF5 function 2)
// has its card-detect switch on PF6, active low (the OrangePi One dts:
// cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW>): the pin reads 0 with a card in.
// fs.c's sd_detect() polls it through these knobs; the H3 PF pins come up
// as inputs, so unlike the H616 no pull has to be enabled to read them.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_SDMMC_CD_ENABLED
#define AWBM_BOARD_SDMMC_CD_ENABLED 1
#endif
#ifndef AWBM_BOARD_SDMMC_CD_PORT
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#endif
#ifndef AWBM_BOARD_SDMMC_CD_PIN
#define AWBM_BOARD_SDMMC_CD_PIN 6
#endif
#ifndef AWBM_BOARD_SDMMC_CD_ACTIVE_LOW
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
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

// ---------------------------------------------------------------------------
// 7. Where the application is loaded, and the SD-card boot layout
//    The H3 application is loaded at the DRAM base, the same as the H616 one.
//    Two ways to start an H3 application:
//      - from an AArch32 U-Boot: fatload + "go" (no shim: the H3 U-Boot is
//        AArch32 and enters the framework's state directly),
//      - straight from the SD card: the vendor BROM (AArch32 Secure SVC) loads
//        the SPL (h3_spl_head.S) from AWBM_BOARD_SPL_SD_SECTOR into SRAM A1;
//        that SPL brings up DRAM, loads the application from
//        AWBM_BOARD_APP_SD_SECTOR and enters it in Secure SVC mode (h3_spl.c).
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_DRAM_BASE
#define AWBM_BOARD_DRAM_BASE 0x40000000
#endif
// Sanity floor for the DRAM the SPL's probe has to find. The reference board
// (OrangePi One) has 1 GiB; half of that is a lenient floor that still catches
// a controller that came up with no memory at all.
#ifndef AWBM_BOARD_DRAM_SIZE_MIN
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#endif
#ifndef AWBM_BOARD_LOAD_ADDR
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#endif

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot, the SPL of h3_spl_head.S / h3_spl.c.
//     The BROM loads the first stage from sector AWBM_BOARD_SPL_SD_SECTOR
//     (byte 8 KiB) into SRAM A1 at AWBM_BOARD_SPL_LOAD_ADDR and runs it there
//     when the 96-byte head says "eGON.BT0" (struct boot_file_head,
//     u-boot/include/sunxi_image.h). Same byte offsets as rule sdimg uses, so
//     both platforms share one SD-card layout:
//       byte 8 KiB   = the SPL,
//       byte 40 KiB  = the application (a legacy uImage, rule uimg),
//       byte 4 MiB   = the FAT32 partition.
//     The H3 BROM does no DRAM bring-up, so the SPL must do it (h3_dram.c) and
//     runs at the 24 MHz oscillator.
// ---------------------------------------------------------------------------
// SRAM A1 is 0x00000000-0x0000ffff (datasheet 4.1); the BROM loads 32 KiB of
// the boot device into it. The SPL image occupies the bottom, the stack grows
// down from the top. (u-boot's SPL_MAX_SIZE for SRAM at 0 is 0x5fa0: 32 KiB
// minus the stack the BROM's hand-over leaves.)
#ifndef AWBM_BOARD_SPL_LOAD_ADDR
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00000000
#endif
#ifndef AWBM_BOARD_SPL_SRAM_SIZE
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000 // 32 KiB SRAM A1
#endif
#ifndef AWBM_BOARD_SPL_STACK_TOP
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
#endif
// sizeof(struct boot_file_head) of u-boot/include/sunxi_image.h. The BROM
// executes the image's first instruction, which must branch over this head.
#ifndef AWBM_BOARD_SPL_HEAD_SIZE
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
#endif
// 8 KiB / 512 = sector 16, where the BROM looks for the head.
#ifndef AWBM_BOARD_SPL_SD_SECTOR
#define AWBM_BOARD_SPL_SD_SECTOR 16
#endif
// Byte offset and sector of the application image, the slot rule sdimg writes
// it to and the slot the SPL's second stage comes from.
#ifndef AWBM_BOARD_APP_SD_BYTE
#define AWBM_BOARD_APP_SD_BYTE 0xa000 // 40 KiB
#endif
#ifndef AWBM_BOARD_APP_SD_SECTOR
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
#endif
// dram_size of the vendor head, in MiB. Not read by this SoC's BROM, written
// for the vendor tools; the SPL detects the real size by itself.
#ifndef AWBM_BOARD_SPL_DRAM_SIZE_MIB
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
#endif
// Frequency the SPL runs at, in MHz. u-boot's clock_init_safe() ->
// clock_set_pll1(408000000). At AWBM_BOARD_APP_CPU_FREQ_MHZ == 0 this is also
// the frequency the application runs at.
#ifndef AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
#endif
// CPU frequency (MHz) the SPL switches to right before it enters the
// application, hence the frequency the application runs at. 0 = keep
// AWBM_BOARD_SPL_CPU_FREQ_MHZ. u-boot's H3 SPL ends with
// clock_set_pll1(get_board_sys_clk()) at CONFIG_SYS_CLK_FREQ (1008 MHz by
// default for this SoC, arch/arm/mach-sunxi/Kconfig), but it does so behind an
// AXP152 PMIC it programs itself; this framework drives no PMIC, so the
// generic board stays at the SPL frequency and a board whose CPU rail is known
// to suit 1008 MHz names it here.
// BOARD-SPECIFIC (depends on the CPU core rail)
#ifndef AWBM_BOARD_APP_CPU_FREQ_MHZ
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 0
#endif
// 1 = the SPL prints its progress on the console UART. 0 = a silent SPL: spl.h
// turns the print functions into inline no-ops and the console code of
// h3_spl_sys.c / spl_support.c is not compiled. spl_uart_init() still runs.
#ifndef AWBM_BOARD_SPL_DEBUG
#define AWBM_BOARD_SPL_DEBUG 1
#endif

#endif  // __BOARD_H3_H__

