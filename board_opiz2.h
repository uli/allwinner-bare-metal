// ---------------------------------------------------------------------------
// board_opiz2.h - board description of the "OrangePi Zero2", the framework's
// reference board (Allwinner H616, 4x Cortex-A53, 512 MB DDR3 at 0x40000000).
//
// This file is the built-in board of PLATFORM=h616: board.h includes it when
// no BOARD= is given,
//
//   PLATFORM=h616 ./configure.sh              -> this file (the default)
//   BOARD=opiz2 PLATFORM=h616 ./configure.sh  -> this file, spelled out
//   BOARD=x96q  PLATFORM=h616 ./configure.sh  -> board_x96q.h instead
//
// and it is the description every new board file is written against: each
// value below carries the dts, defconfig or manual line it came from, which is
// how a board file is written in the first place.
//
// Like every board file of this framework this file is data only - no code, no
// #include, no #error, no C types. The PORTx names arrive from the ports.h
// that board.h includes for C, and the AWBM_BOARD_EMAC_PHY_MODE_* constants
// from board.h itself, both before this file is included, so it is also usable
// from the assembly of boot.S and aarch64_shim.S. The rules for a board file,
// the meaning of each knob and the checklist for a new board are in board.h;
// the knobs that are the same on every board of this SoC (the console base
// address of the early boot trace, the early-boot trace itself, the HAS_*
// flags) are the fallback section at the end of board.h. Every value below is
// a plain "#define": for the knobs it describes, a board file IS the value.
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-orangepi-zero2.dts
//     and the sun50i-h616.dtsi it includes: the pin groups, the PHY, the LEDs,
//     the regulators, the PMIC, the display pipeline
//   linux-6.1.55/drivers/pinctrl/sunxi/pinctrl-sun50i-h616.c: the function
//     select values of the pin groups
//   u-boot/configs/orangepi_zero2_defconfig: the DRAM parameters and the
//     CPU-clock values
//   H616_User_Manual_V1.0_cleaned.txt: the SoC side of every knob
//
// BOARD SUMMARY (source: the dts above):
//
//   SoC          Allwinner H616, 4x Cortex-A53, 512 MB DDR3 at 0x40000000
//                (DRAM size comes from U-Boot's devicetree at run time,
//                system.c, so it needs no board setting)
//   console      uart0, PH0/PH1, 115200 8N1 ("stdout-path" in the dts)
//   SD card      SD-CART on mmc0 (SMHC0): PF0..PF5, card detect PF6,
//                4 bit wired (the driver runs 1 bit, see section 3)
//   WiFi         SDIO on mmc1 (AP6216A/aw859a), PG0..PG5, PG18 = WL_REG_ON
//   Bluetooth    uart1 + PL4/PL5/PL6 (R_PIO)
//   Ethernet     EMAC0, external Realtek RTL8211FS on RGMII, MDIO address 1,
//                PI0..PI16, PHY supplied by the SoC's 25 MHz reference
//   USB          port 0 = USB-C device (not driven), port 1 = USB-A host with
//                a GPIO-switched VBUS (PC16), ports 2/3 = pins on the header,
//                no VBUS switching
//   LEDs         PC12 red  (activity, "mmc0"), PC13 green (status),
//                both active-high
//   display      HDMI-A connector, driven by DE33 -> TCON TOP -> TCON-TV0 ->
//                HDMI TX, default mode 1080p60 (see section 6). No LCD panel,
//                no CVBS output; the HDMI core's DDC/EDID is not reachable
//                from this framework, so the mode has to be known
//   audio        3.5 mm jack on the codec's LINEOUT (the framework drives the
//                audio hub)
//   PMIC         AXP305 on the RSB bus (r_rsb); its regulators are left to
//                the boot loader, this framework never changes a voltage.
//                A peripheral supply that is off at boot cannot be enabled.
//   SPI NOR      onboard 16 MB chip on spi0 (not driven)
//
// Not driven by this framework, and therefore only documented above: the WiFi
// SDIO module on mmc1, the Bluetooth UART, the AXP305 PMIC on r_rsb, the SPI
// NOR on spi0, and the eMMC (mmc2, whose PC13..PC16 pads collide with the
// status LED and the USB VBUS pin of this board).
// ---------------------------------------------------------------------------

#ifndef __BOARD_OPIZ2_H__
#define __BOARD_OPIZ2_H__

#define AWBM_BOARD_NAME "OrangePi Zero2 (Allwinner H616)"

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: chosen { stdout-path = "serial0:115200n8" }, &uart0 with
//    uart0_ph_pins  =>  PH0 = TX, PH1 = RX, function select 2
// ---------------------------------------------------------------------------
#define AWBM_BOARD_UART_INDEX 0  // uart_init()/uart_putc() use UART0
// A UART running from the 24 MHz oscillator needs 24000000/(16*115200) = 13.
// UART0's periph clock is left at its reset default, mux 0 = osc24M.
#define AWBM_BOARD_UART_BAUD 115200
#define AWBM_BOARD_UART_CLK_HZ 24000000
#define AWBM_BOARD_UART_DIVISOR \
  (AWBM_BOARD_UART_CLK_HZ / (16 * AWBM_BOARD_UART_BAUD))
#define AWBM_BOARD_UART_TX_PORT PORTH
#define AWBM_BOARD_UART_TX_PIN 0
#define AWBM_BOARD_UART_RX_PORT PORTH
#define AWBM_BOARD_UART_RX_PIN 1
#define AWBM_BOARD_UART_PIN_MUX 2
// RX must not float when nothing is attached.
#define AWBM_BOARD_UART_RX_PULL_UP 1
// Register base of the console UART as a plain number. uart.h's UART_BASE(n)
// is the C view of the same thing (0x05000000 = manual 3.1 "UART0..5
// 0x05000000 (+0x400)"); this macro exists so that the earliest boot code -
// the AArch64 shim and the AArch32 _reset in boot.S - can name the console
// without pulling in uart.h/ports.h (both include <stdint.h>).
// THR is at offset 0x0000, gated by LSR[5] = THRE (manual 9.2.6.2/9.2.6.10);
// that is what uart.c's UART_THR(n) uses and what the early console writes.
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x05000000 + AWBM_BOARD_UART_INDEX * 0x400)
// 1 = the H616 boot path prints progress markers on the console UART from the
// first instruction on: the AArch64 shim (aarch64_shim.S), the AArch32
// _reset/start_secondary (boot.S) and every stage of startup() (startup.c).
// The output needs no driver: U-Boot leaves the console UART and its pins
// configured, so polling LSR[5] and writing THR is enough, and uart.c's
// uart_print() works before uart_init() for the same reason.
// Set to 0 to silence the boot trace (production / timing-critical boot).
#define AWBM_BOARD_EARLY_DEBUG 1

// ---------------------------------------------------------------------------
// 2. LEDs.  dts: led-0 = PC12 red, trigger "mmc0"; led-1 = PC13 green,
//    trigger "heartbeat"; both GPIO_ACTIVE_HIGH.
//    The framework drives two logical LEDs, a "status" LED and an "mmc"
//    (activity) LED, and the knobs below say which pin each of them is on
//    and how it is wired. A board with a single LED maps both logical ones
//    to that pin; a board with more LEDs uses these two and leaves the rest
//    to an application, which can drive any pin with set_pin_*().
//    The code is led.h (static inline helpers driven by the macros below, so
//    a board file contains no code at all):
//      led_status_setup() / led_status(1 | 0) / led_status_toggle()
//      led_mmc_setup()    / led_mmc(1 | 0)    / led_mmc_toggle()
//    A LED that is never set up never lights, and the argument is logical:
//    led_status(1) means "lit", whatever the polarity of the board.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#define AWBM_BOARD_LED_STATUS_PIN 13
#define AWBM_BOARD_LED_MMC_PORT PORTC
#define AWBM_BOARD_LED_MMC_PIN 12
// 0 = a written 1 lights the LED (the Zero2's LEDs are GPIO_ACTIVE_HIGH),
// 1 = active low, a written 0 lights it. This is the default of both LEDs;
// each of them can be set against it, for a board whose two LEDs are not
// wired the same way, which a single knob cannot express (the X96Q has an
// ACTIVE_HIGH status LED and an ACTIVE_LOW power LED).
#define AWBM_BOARD_LED_ACTIVE_LOW 0
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
// 0 = the board has no controllable LED: led.h then turns every helper into
// a no-op, so an application can blink an LED unconditionally.
#define AWBM_BOARD_HAS_LEDS 1


// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0)
//    dts: &mmc0 { cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW>; bus-width = <4>; }
//    and the sdc0 pin group in the kernel's pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2
//    (a 1-bit bus uses PF1; the driver muxes all six pins).
//    The card detect switch is wired to PF6 with no pull resistor configured
//    by the SoC at reset, so the input needs an internal pull-up here.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#define AWBM_BOARD_SDMMC_CD_ENABLED 1
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
// What the slot is wired for. The driver deliberately runs a 1-bit bus at
// 6 MHz (SD_CMD6 and the high-speed modes need sample-delay calibration of
// SMHC_SAMP_DL, which is not implemented), so this is documentation, not a
// setting the driver reads.
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
// The WiFi module sits on mmc1 (PG0..PG5, PG8..PG12, PG18 = WL_REG_ON,
// 3.3 V on PG15). Not driven - SDIO is not implemented.
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#define AWBM_BOARD_WIFI_POWER_PIN 18

// ---------------------------------------------------------------------------
// 4. Ethernet (one EMAC instance and the PHY behind it)
//    Reference board, OrangePi Zero2:
//      dts: &emac0 { phy-mode = "rgmii"; phy-handle = <&ext_rgmii_phy>;
//                    allwinner,rx-delay-ps = <3100>;
//                    allwinner,tx-delay-ps = <700>; }
//          &mdio0 { ext_rgmii_phy: ethernet-phy@1 { reg = <1>; }; }
//      Its PHY is a Realtek RTL8211FS (PHYID1 0x001c) at MDIO address 1, all
//      RGMII signals are on PI0..PI16 function select 2, and PI16 is the
//      SoC's 25 MHz reference output to the PHY.
//    Second board, X96Q (an H313 TV box): the same MAC driver, a completely
//      different wiring - &emac1, phy-mode "rmii" on PA0..PA9, a 100 MBit PHY
//      at MDIO address 1, and its own 25 MHz crystal, so the SoC feeds no
//      reference clock. Everything that differs is a knob below.
// ---------------------------------------------------------------------------
// Which EMAC instance the board's PHY hangs on. It selects the MAC register
// block, the SYS_CFG register carrying the interface settings (0x30 for
// instance 0, 0x34 for instance 1) and the MDIO bus:
//   0 = EMAC0 at 0x05020000, the pads on Port I (the Zero2)
//   1 = EMAC1 at 0x05030000, the pads on Port A (the X96Q, and the H6's
//       AC200 "internal PHY" connection)
#define AWBM_BOARD_EMAC_INSTANCE 0
// The MDIO address the PHY answers on; -1 = scan the whole bus.
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1
//
// The pad group of the MAC's MII / RMII / RGMII signals: the port, the first
// and the last pin of the group, the function-select value, and the drive
// strength (0 = keep the pin's reset value, 1 / 2 / 3 = 20 / 30 / 40 mA).
// The MDIO signals (EMDC / EMDIO) are part of the group - PI14 / PI15 on the
// Zero2, PA8 / PA9 on the X96Q - so there is no separate MDIO pin setting.
//   Zero2: the dts's emac0_pins group, PI0..PI15 at function 2.
//   X96Q:  its rmii_pins group, PA0..PA9 at function 2, drive-strength 40 mA.
#define AWBM_BOARD_EMAC_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 15
#define AWBM_BOARD_EMAC_PIN_MUX 2
#define AWBM_BOARD_EMAC_PIN_DRIVE 0
//
// RGMII CLOCK DELAYS - the next settings belong together and have to stay
// consistent. An RGMII link needs about 2 ns between the clock and the data
// in both directions, and that delay is added either by the MAC (the H616's
// tap chains, AWBM_BOARD_EMAC_*_DELAY_TAPS) or by the PHY's internal delay
// cells - never by both, that puts the link out of spec at 1 GBit/s (the
// classic "link is up, no RX data" symptom). The dts "phy-mode" property
// decides who adds it; AWBM_BOARD_EMAC_PHY_MODE selects the same split:
//
//   phy-mode = "rgmii"       MAC adds both, PHY cells off   (the Zero2)
//   phy-mode = "rgmii-id"    PHY adds both, MAC taps 0 / 0
//   phy-mode = "rgmii-txid"  PHY adds TX,   MAC adds RX
//   phy-mode = "rgmii-rxid"  PHY adds RX,   MAC adds TX
//
// The Zero2 has "phy-mode = rgmii" with allwinner,tx-delay-ps = <700> and
// allwinner,rx-delay-ps = <3100>, i.e. the MAC adds everything.
// The value of AWBM_BOARD_EMAC_PHY_MODE is one of the
// AWBM_BOARD_EMAC_PHY_MODE_* constants, which are the encoding of that dts
// property and live in board.h, together with the description of the two
// non-RGMII modes.
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RGMII
// RGMII delay taps in the MAC, in 100 ps steps (the dts *-delay-ps values
// divided by 100). The TX field is 3 bits wide (EMAC_EPHY_CLK_REG0 bits
// 12:10 -> max 7 = 700 ps), the RX field is 5 bits (bits 9:5 -> max 31 =
// 3100 ps). A "rgmii-id" board wants 0 / 0 here.
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31
// -1 = program the PHY's delay cells from AWBM_BOARD_EMAC_PHY_MODE (the
// recommended setting: the two ends cannot disagree then), 0 = always off,
// 1 = always on (both cells).
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
// Which extended PHY registers hold the PHY's delay cells. The addressing
// mechanism is the same (write the page to register 0x1f, then read / write
// the extended register directly), only page, register and bits differ:
//   0 = RTL8211F / RTL8211FS, the Zero2's PHY (PHYID1 0x001c): page 0xd08,
//       extended register 0x11 bit 8 = TX delay, extended register 0x15
//       bit 3 = RX delay
//   1 = RTL8211E: page 0xd20, extended register 0x1e, bits 11:10 (RGIGA1 /
//       RGIGA2, both set = 2 ns on both directions)
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
// EMAC_EPHY_CLK_REG0 bits 4 / 3, the RX and TX clock inverters (manual
// 3.5.4.2). Reset value 0; set for a board that needs the clock edge moved.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
// The Zero2's PHY takes its 25 MHz reference from the SoC (PI16 =
// EMAC0_EPHY_CLK output), which the CCU derives from the 24 MHz oscillator -
// that is why the syscon CLK_SEL bit says "24 MHz". A board whose PHY has its
// own crystal - the X96Q, an RMII PHY with a 25 MHz crystal, which is the
// classic RMII wiring because the REF_CLK goes from the PHY to the MAC - sets
// AWBM_BOARD_EMAC_SUPPLY_25MHZ to 0: no reference pin is muxed, no 25 MHz
// clock is enabled, and AWBM_BOARD_EMAC_REF_IS_24MHZ becomes irrelevant (it
// only labels the syscon CLK_SEL bit for the case that the SoC feeds the PHY).
// The reference output is a pin of its own, outside the data group above:
// EMAC0_EPHY_CLK is PI16.
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 1
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_REF_CLK_PIN 16
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
// 1 = the board's PHY is the SoC's "internal" 100 MBit PHY: syscon bit 15
// PHY_SELECT routes EMAC1 to it, it has no MDIO access of its own, and on the
// H6 it is the co-packaged AC200 chip (a plain H616 has nothing behind that
// bit, and the X96Q's PHY is an external RMII chip on EMAC1). Setting enables
// the driver's run-time fallback - if no PHY answers on MDIO, EMAC1 and that
// PHY are used - which costs nothing on a board with an external PHY, so it
// stays 0 by default.
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
// Bit 27 "XMII_SEL" of the instance's SYS_CFG register: 0 = the SoC's
// internal SMI and MII pads, 1 = the external ones (MDC / MDIO on
// PI14 / PI15 plus the RGMII pads of EMAC0). Linux leaves it 0 on both
// boards; set it to 1 on a board that shows no MDIO activity at all.
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
// MAC address: no MAC is programmed into this board's SID, so the driver
// derives a locally administered address from it. Force an address here: an
// even first byte is unicast, the framework stores it big-endian (mac[0]
// first).
#define AWBM_BOARD_EMAC_FORCE_MAC0 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC1 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC2 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC3 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC4 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC5 (-1)
// Network defaults for an application that does not use DHCP.
#define AWBM_BOARD_NETWORK_USE_DHCP 1
#define AWBM_BOARD_IP_ADDRESS0 192
#define AWBM_BOARD_IP_ADDRESS1 168
#define AWBM_BOARD_IP_ADDRESS2 1
#define AWBM_BOARD_IP_ADDRESS3 100


// ---------------------------------------------------------------------------
// 5. USB host ports
//    dts: reg_usb1_vbus: gpio = <&pio 2 16 GPIO_ACTIVE_HIGH> /* PC16 */,
//         enable-active-high, vin = vcc-5v; &usbphy { usb1_vbus-supply }.
//    Port 0 is the USB-C socket in device mode (dr_mode = "peripheral") and
//    is not driven by this framework (it only does host controllers).
//    Ports 2 and 3 are D+/D- on the expansion header, their VBUS is not
//    switched at all.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#define AWBM_BOARD_USB_VBUS_ENABLED 1
#define AWBM_BOARD_USB_VBUS_PORT 1  // the port the VBUS switch feeds
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display
//    What the board has wired to the display engine, and the mode it comes up
//    in. dts: &de = "okay", &hdmi = "okay" (hvcc-supply = <&reg_bldo1>, the
//    AXP305 rail the bootloader leaves on) and a top-level node
//      connector { compatible = "hdmi-connector"; type = "d"; ... }
//    wired to &hdmi_out, i.e. a full-size HDMI Type-A socket. There is no
//    panel, no LVDS, no CVBS and no backlight node, so the TCON's LCD pad
//    blocks stay unused and the only sink of the pipeline
//    DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX is the HDMI connector.
//
//    There is no EDID reader: the connector's DDC lines are driven by the
//    HDMI controller's own I2C master, so an application has to know its
//    mode. The macros below are the mode that display_init(NULL) selects.
//
//    KEEP THESE MACROS TOGETHER: the HDMI PHY's analog settings (bias
//    current, symbol clock, output swing, programmed in h616_hdmi_init())
//    depend on the TMDS clock, and the words written are the 148.5 MHz
//    (CEA-861 1080p60) set. Another fixed mode needs new PHY words;
//    display.c prints a warning when the mode's pixel clock is not
//    AWBM_BOARD_DISPLAY_PIXCLK_HZ.
// ---------------------------------------------------------------------------
// HDMI-A connector present (and driven):
#define AWBM_BOARD_HAS_HDMI 1
// The HDMI TX has an audio input (I2S from the audio hub) that the board
// wires to the connector:
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
// No LCD / DSI / CVBS panel. This is the setting of the TCON pad mux:
// LCD0_GCTL bit 0 "IOMAP" selects between the HDMI pads (0) and the LCD
// pads (1). A board with a panel on the LCD pads sets this to 1, then the
// HDMI pads stay unconnected.
#define AWBM_BOARD_HAS_PANEL 0
// Audio codec: dts &codec { allwinner,audio-routing = "Line Out", "LINEOUT" },
// i.e. the 3.5 mm jack hangs on the audio hub's codec LINEOUT pins.
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
// No IR receiver node in the dts, and the framework has no H616 IR driver.
#define AWBM_BOARD_HAS_IR 0
//
// Default video mode: CEA-861 1080p60 = 1920x1080, 74.25 MHz pixel clock
// doubled to a 148.5 MHz TMDS clock. htotal = 1920+88+44+148 = 2200,
// vtotal = 1080+4+5+36 = 1125, 148.5e6 / (2200 * 1125) = 60 Hz.
#define AWBM_BOARD_DISPLAY_PIXCLK_HZ 148500000  // TMDS clock, 1080p60
#define AWBM_BOARD_DISPLAY_HACTIVE 1920
#define AWBM_BOARD_DISPLAY_HFRONT_PORCH 88
#define AWBM_BOARD_DISPLAY_HSYNC 44
#define AWBM_BOARD_DISPLAY_HBACK_PORCH 148
#define AWBM_BOARD_DISPLAY_VACTIVE 1080
#define AWBM_BOARD_DISPLAY_VFRONT_PORCH 4
#define AWBM_BOARD_DISPLAY_VSYNC 5
#define AWBM_BOARD_DISPLAY_VBACK_PORCH 36
// CEA-861 1080p60 has active low HSYNC and VSYNC. 1 = active low; the TCON
// pad polarity and the HDMI frame composer polarity form a pair and are
// derived from this (h616_tcon_tv_init() / h616_hdmi_init()).
#define AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW 1

// ---------------------------------------------------------------------------
// 7. Where the application is loaded, and the SD-card boot layout
//    Not compiled into the code (the linker script fixes it); this is the
//    matching documentation for the "loadaddr" you use in U-Boot and it must
//    agree with AWBM_BASE_ADDR in fixed_addr.h, the ". =" of linker_h616.ld
//    and AWBM_LOAD_ADDR in configure.sh. The load address is the DRAM base,
//    the H3 value: the old 0x49000000 only stayed out of Jailhouse's range.
//    An H616 application can be started in two ways:
//      - from an AArch64 U-Boot: fatload + "go", with aarch64_shim.S at
//        AWBM_BOARD_SHIM_ADDR converting U-Boot's EL2/AArch64 state into the
//        framework's AArch32 EL1 state,
//      - directly from the SD card with no boot loader at all: the vendor
//        BROM runs in AArch32 at EL3, loads the SPL (h616_spl_head.S) from
//        AWBM_BOARD_SPL_SD_SECTOR into SRAM A1, and that SPL initializes DRAM,
//        loads the application from AWBM_BOARD_APP_SD_SECTOR and enters it at
//        EL1 (see h616_spl.c). The H616 BROM is AArch32: u-boot's H616 SPL is
//        AArch32 code at the very same address, linked for armv7.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000  // 512 MB parts on the Zero2
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot, the SPL of h616_spl_head.S / h616_spl.c.
//     The vendor BROM loads the first stage from SD-card sector
//     AWBM_BOARD_SPL_SD_SECTOR (byte 8 KiB) into SRAM A1 at
//     AWBM_BOARD_SPL_LOAD_ADDR and executes it there when the 96-byte head it
//     finds says "eGON.BT0" (struct boot_file_head,
//     u-boot/include/sunxi_image.h; u-boot/board/sunxi/README.sunxi64;
//     u-boot/arch/arm/include/asm/arch-sunxi/Kconfig SUNXI_SRAM_ADDRESS =
//     0x20000 for SUN50I_GEN_H6). Those are the same byte offsets rule sdimg
//     uses for the H3 image, so both platforms share one SD-card layout:
//       byte 8 KiB   = the SPL,
//       byte 40 KiB  = the application (a legacy uImage, rule uimg),
//       byte 4 MiB   = the FAT32 partition.
//     The H616 BROM does no DRAM bring-up, so the SPL must do it
//     (h616_dram.c), and it runs at the 24 MHz oscillator.
// ---------------------------------------------------------------------------
// SRAM A1 is 0x00020000-0x00027fff (manual 3.1). The SPL image occupies the
// bottom, the stack grows down from the top.
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00020000
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000  // 32 KiB SRAM A1
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
// The vendor head, in bytes: sizeof(struct boot_file_head) of
// u-boot/include/sunxi_image.h. The BROM executes the image's first
// instruction, which must be a branch over this head.
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
// 8 KiB / 512 = sector 16, where the BROM looks for the head.
#define AWBM_BOARD_SPL_SD_SECTOR 16
// Byte offset and sector of the application image, the slot rule sdimg writes
// it to and the slot the SPL's second stage comes from.
#define AWBM_BOARD_APP_SD_BYTE 0xa000  // 40 KiB
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
// dram_size of the vendor head, in MiB (u-boot/include/sunxi_image.h: "in
// MiB, since v0.3"). Not read by this SoC's BROM, written for the vendor
// tools; the SPL detects the real size by itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 512
// CPU frequency the SPL runs at, in MHz, a multiple of the 24 MHz oscillator
// (PLL_CPUX factor N = MHz / 24, minimum 12): u-boot's
// clock_init_safe() -> clock_set_pll1(408000000). With
// AWBM_BOARD_APP_CPU_FREQ_MHZ below at 0 this is also the frequency the
// application runs at.
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// CPU frequency (MHz) the SPL switches to right before it enters the
// application, and therefore the frequency the application runs at (and the
// ceiling sys_set_cpu_multiplier() gets, through board.h's fallback of
// AWBM_BOARD_CPU_FREQ_MAX_MHZ). Constraints of PLL_CPUX: a
// multiple of the 24 MHz oscillator, and >= 288 MHz, below which the PLL needs
// factor P, which u-boot's clock_set_pll1() also refuses to program
// (arch/arm/mach-sunxi/clock_sun50i_h6.c: "Do not support clocks < 288MHz as
// they need factor P"). 0 = keep AWBM_BOARD_SPL_CPU_FREQ_MHZ.
// 1008 MHz is what the U-Boot path ran the framework at: its SPL ends with
// clock_set_pll1(get_board_sys_clk()) (board/sunxi/board.c: "Only clock up the
// CPU to full speed if we are reasonably assured it's being powered with
// suitable core voltage") and CONFIG_SYS_CLK_FREQ is 1008000000 for this SoC
// (arch/arm/mach-sunxi/Kconfig, the default that applies to the H616). u-boot
// raises the clock only when it believes the core voltage is right, and on the
// reference board it is: configs/orangepi_zero2_defconfig enables
// CONFIG_AXP305_POWER=y (the PMIC hangs off the RSB/TWI bus) but sets no
// CONFIG_AXP_DCDC*_VOLT, i.e. u-boot never touches the CPU rail (reg_dcdca
// "vdd-cpu", 0.81-1.16 V, sun50i-h616-orangepi-zero2.dts) and runs 1008 MHz on
// the voltage that rail powers up with. This SPL drives no PMIC at all, so it
// inherits exactly that assumption; a board whose CPU rail is below the 1008
// MHz operating point (900 mV minimum per sun50i-h616-cpu-opp.dtsi,
// opp-1008000000) must lower this knob, e.g. to AWBM_BOARD_SPL_CPU_FREQ_MHZ.
// BOARD-SPECIFIC (depends on the CPU core rail)
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 1008
// 1 = the SPL prints its progress on the console UART (the SPL sets the pin
// mux and the divisor itself, the BROM leaves the pins in their reset state).
// 0 = a silent SPL: h616_spl.h turns the print functions into inline no-ops
// and the console code of h616_spl_sys.c is not compiled, ~2.4 KiB of the
// 32 KiB of SRAM A1. spl_uart_init() still runs, so the console the
// application's uart_init() takes over is configured on both settings.
// The framework's own trace is the AWBM_BOARD_EARLY_DEBUG knob.
#define AWBM_BOARD_SPL_DEBUG 1


#endif  // __BOARD_OPIZ2_H__

