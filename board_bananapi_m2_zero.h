// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// ---------------------------------------------------------------------------
// board_bananapi_m2_zero.h - board description of the "Banana Pi M2 Zero"
// (Allwinner H2+, the sun8i-h3 family member without the GPU, 4x Cortex-A7,
// 512 MB DDR3 at 0x40000000). The first H3 board file: board.h includes it
// for "BOARD=bananapi_m2_zero PLATFORM=h3" and then board_h3.h, whose
// #ifndef-guarded knobs fill in everything this file does not name.
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm/boot/dts/sun8i-h2-plus-bananapi-m2-zero.dts
//     (and the u-boot copy of it): the pins, the LEDs, the card-detect
//     polarity, the regulators, the USB controllers
//   u-boot/configs/bananapi_m2_zero_defconfig: CONFIG_DRAM_CLK = 408
//   Allwinner_H3_Datasheet_V1.2_clean.txt: the SoC side (the framework runs
//     the H2+ as PLATFORM=h3)
//
// BOARD SUMMARY (source: the dts above):
//
//   SoC          Allwinner H2+ (sun8i-h2-plus), 4x Cortex-A7, 512 MB DDR3
//   console      uart0, PA4 = TX / PA5 = RX, 115200 8N1 ("stdout-path" =
//                serial0, uart0_pa_pins) - the generic H3 board's values,
//                board_h3.h states them
//   SD card      mmc0 (SMHC0): PF0..PF5, 4 bit wired, card detect PF6;
//                the production batch's detect switch is ACTIVE HIGH
//                (card in = 1), the early samples were active low
//   Ethernet     none - the board has no PHY and no RJ45; its WiFi is an
//                SDIO module on mmc1 (brcm), which this framework does not
//                drive, so AWBM_BOARD_HAS_EMAC is 0
//   WiFi/BT      mmc1 SDIO (bcm43xxx) + uart1 with RTS/CTS; not driven
//   USB          two micro-USB connectors, power-only + OTG, VBUS tied
//                together; the OTG connector is the board's host port: the
//                USB0 OTG companion controller (module 0x01c1a000, its OHCI
//                at 0x01c1a400), AWBM_BOARD_USB_OTG_HOST below. No USB-A
//                socket. The MUSB device mode is not driven.
//   LEDs         PL10 (R_PIO) red power LED, ACTIVE LOW, lit at power-on
//   power key    PL3, active low - the pin the generic H3 code paths wire
//                their reset button to (interrupts_h3.c: R_PL_EINT, GIC 77)
//   display      HDMI-C connector (DE -> TCON -> HDMI TX, both "okay" in
//                the dts), audio over HDMI; no panel, no CVBS
//   audio        no analog output: the dts has no codec node, the audio
//                goes out over the HDMI connector
//   IR           receiver on PL11; no IR node in the dts and no H3 IR
//                driver, nothing to state
//   CPU rail     vdd-cpux is a GPIO regulator on PL1 (dts: 1.1 V / 1.3 V,
//                gpios-states = <1>); no boot loader of this framework
//                programs it, so the application keeps the SPL's 408 MHz
//                (board_h3.h: AWBM_BOARD_APP_CPU_FREQ_MHZ 0)
//
// Not driven by this framework: the WiFi SDIO module on mmc1, the
// Bluetooth UART, the IR receiver and the USB0 MUSB device mode; the OTG
// connector runs as a fixed host port (AWBM_BOARD_USB_OTG_HOST), the
// power-only micro-USB connector is the board's power input.
// ---------------------------------------------------------------------------

#ifndef __BOARD_BANANAPI_M2_ZERO_H__
#define __BOARD_BANANAPI_M2_ZERO_H__

#define AWBM_BOARD_NAME "Banana Pi M2 Zero (Allwinner H2+)"

// ---------------------------------------------------------------------------
// DRAM. The DRAM parameters decide whether a board boots at all: the
// u-boot defconfig (bananapi_m2_zero_defconfig) runs the memory at
// CONFIG_DRAM_CLK = 408, while the generic H3 board (and thus board_h3.h's
// default) runs 672 - this board's DDR3 would be mis-timed at that clock.
// h3_dram.h turns AWBM_H3_DRAM_CLK into the PLL5 word.
// ---------------------------------------------------------------------------
#define AWBM_H3_DRAM_CLK 408
// 512 MB DDR3, the board's only population. The generic floor is the
// reference board's 1 GiB halved; half of this board's size is the equally
// lenient floor here - h3_spl.c makes a probe result below it fatal, and
// the probe computes the size from the detected geometry, so an exact-fit
// floor has no margin.
#define AWBM_BOARD_DRAM_SIZE_MIN 0x10000000
// dram_size of the vendor head, in MiB: the board's 512 MB population. Not
// read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 512

// ---------------------------------------------------------------------------
// SD card detect (the slot itself, mmc0 on PF0..PF5 function 2, is the
// generic board's wiring and stays at board_h3.h's defaults). The dts names
//   cd-gpios = <&pio 5 6 GPIO_ACTIVE_HIGH>;  /* PF6 */
// with the comment "On the production batch of this board the card detect
// GPIO is high active (card inserted), although on the early samples it's
// low active" - the opposite of the generic board's switch. fs.c's
// sd_detect() polls the pin through these knobs.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CD_ENABLED 1
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// LEDs. The dts names one LED,
//   pwr_led { gpios = <&r_pio 0 10 GPIO_ACTIVE_LOW>; default-state = "on"; }
// PL10 in the R_PIO bank, the opposite polarity of the generic board's
// active-high PL10 LED. The logical "status" and "mmc" LEDs both map to it
// (board_opiz2.h section 2 for the mapping); startup.c lights the status
// LED through led.h's helpers.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_LEDS 1
#define AWBM_BOARD_LED_STATUS_PORT PORTL
#define AWBM_BOARD_LED_STATUS_PIN 10
#define AWBM_BOARD_LED_MMC_PORT PORTL
#define AWBM_BOARD_LED_MMC_PIN 10
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 1
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 1

// ---------------------------------------------------------------------------
// Ethernet: none. The board has no EMAC PHY - its wireless is an SDIO
// module on mmc1 - so network.c must leave the EMAC, its MDIO bus and
// lwIP's Ethernet interface untouched (a scan of a PHY-less MDIO bus costs
// seconds of timeouts, and reading a gated Allwinner module can stall the
// AHB; board.h documents the knob).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_EMAC 0

// ---------------------------------------------------------------------------
// USB. The board has two micro-USB connectors and no USB-A socket: a
// power-only one and an OTG one, and the dts ties their VBUS pins together,
// so a device on the OTG connector is powered from the board's power input
// ("the external USB device will be powered just by the power input from the
// power-only USB port"). The OTG connector's ID pin is PL6 (dts:
// usb0_id_det-gpios = <&r_pio 0 6 GPIO_ACTIVE_HIGH>).
//
// The dts enables usb_otg (the MUSB at 0x01c19000) together with ehci0/ohci0
// (0x01c1a000/0x01c1a400), the OTG port's host companions: in host mode the
// PHY routes D+/D- to the companions (Linux sun4i_usb_phy0_reroute(),
// phy0_dual_route) and ohci0 enumerates the device. This framework has no
// device mode, so the knob makes the OTG connector a fixed host port:
// usb_h3.c forces the PHY into A-device state (ID low, VBUS high) and routes
// it to ohci0, which becomes the framework's host port 1
// (AWBM_BOARD_USB_OTG_HOST, port count 1). USB1..3, the framework's usual H3
// host ports, are not wired on this board.
//
// An OTG adapter (ID grounded) is required in the connector; a plain B
// cable would tie the board's 5 V (from the power connector) to a PC's
// VBUS. The framework does not read PL6: the port is host-only either way.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_OTG_HOST 1
#define AWBM_BOARD_USB_HOST_PORTS 1  // the OTG companion, port 1

// The console UART, the HDMI output with its audio, the SPL layout and the
// CPU frequency are the generic board's values: board_h3.h states them and
// this board matches (uart0 on PA4/PA5, HDMI-C with HDMI audio, the 8 KiB /
// 40 KiB / 4 MiB SD-card layout, 408 MHz).

#endif  // __BOARD_BANANAPI_M2_ZERO_H__
