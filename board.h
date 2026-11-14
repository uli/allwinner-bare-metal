// ============================================================================
//  BOARD-SPECIFIC SETTINGS - OrangePi Zero2 (Allwinner H616)
// ============================================================================
//
// Everything in this file describes the BOARD, not the SoC: which pin a
// peripheral signal is wired to, which polarity a regulator has, which MDIO
// address the Ethernet PHY answers on, how long the RGMII delay lines have to
// be, which LED blinks, where the console is, which display output the board
// has and with which timing it comes up. Nothing in here is a property of the
// H616 itself - the SoC definitions live in ccu.h / ports.h / the driver
// headers, guarded by AWBM_PLATFORM_h616 / AWBM_PLATFORM_h3.
//
// HOW TO FIND EVERY BOARD DEPENDENCY
//   grep -rn "AWBM_BOARD_" *            // the knobs and every use site
//   grep -rn "BOARD-SPECIFIC" *         // the use sites, with a comment
//
// HOW TO ADAPT THE FRAMEWORK TO ANOTHER BOARD
//   1. copy this file to board_<myboard>.h (the OrangePi Zero2 values are the
//      reference, they are documented below with their source),
//   2. adjust the AWBM_BOARD_* macros that differ,
//   3. select it: "PLATFORM=h616 BOARD=<file> ./configure.sh" adds
//      -DAWBM_BOARD_HEADER="<file>" to every compile,
//      without that option this file (the Zero2) is used.
//   Every knob below is an "#ifndef" default, so a single knob can also be
//   overridden from the command line, e.g.
//      -DAWBM_BOARD_EMAC_PHY_ADDRESS=0 -DAWBM_BOARD_LED_STATUS_PIN=13
//   in CFLAGS, in a Makefile, or in an IDE. A board file only has to redefine
//   what differs; anything it leaves out keeps the value from here.
//
// BOARD SUMMARY (OrangePi Zero2, all facts from linux-6.1.55:
// arch/arm64/boot/dts/allwinner/sun50i-h616-orangepi-zero2.dts and
// sun50i-h616.dtsi, cross-checked against H616_User_Manual_V1.0):
//
//   SoC          Allwinner H616, 4x Cortex-A53, 512 MB DDR3 at 0x40000000
//                (DRAM size comes from U-Boot's devicetree at run time,
//                system.c, so it needs no board setting)
//   console      uart0, PH0/PH1, 115200 8N1 ("stdout-path" in the dts)
//   SD card      SD-CART on mmc0 (SMHC0): PF0..PF5, card detect PF6,
//                4 bit wired (the driver runs 1 bit, see below)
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
//   PMIC         AXP305 on the RSB bus (r_rsb). Not driven by this framework:
//                U-Boot/Linux leaves its regulators on and the framework never
//                changes a voltage, so nothing needs it. If a board's
//                per- peripheral supply is behind a PMIC rail that is off at
//                boot, this framework cannot enable it.
//   SPI NOR      onboard 16 MB chip on spi0 (not driven)
//
// The H3 build never sees any of this: the whole file is inside
// "#ifdef AWBM_PLATFORM_h616", and the H3 board signals are hard-wired in the
// H3 code paths (OrangePi PC / NanoPi style), unchanged.

#ifndef __BOARD_H__
#define __BOARD_H__

#ifdef AWBM_BOARD_HEADER
#include AWBM_BOARD_HEADER  // -DAWBM_BOARD_HEADER="<board_myboard.h>"
#else

#ifdef AWBM_PLATFORM_h616
#ifndef AWBM_BOARD_NAME
#define AWBM_BOARD_NAME "OrangePi Zero2 (Allwinner H616)"
#endif
#include "ports.h"  // PORTC, PORTF, PORTH, ... for the pin macros below

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: chosen { stdout-path = "serial0:115200n8" }, &uart0 with
//    uart0_ph_pins  =>  PH0 = TX, PH1 = RX, function select 2
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_INDEX
#define AWBM_BOARD_UART_INDEX 0  // uart_init()/uart_putc() use UART0
#endif
// A UART running from the 24 MHz oscillator needs 24000000/(16*115200) = 13.
// The H616's UART0 periph clock comes out of the reset default (mux 0 =
// osc24M, ccu-sun50i-h616.c: uart0's parents are osc24M, osc32k, pll-peri0,
// msi); the H3's UART0 runs from APB2 = 24 MHz, which needs the same 13.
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
#define AWBM_BOARD_UART_TX_PORT PORTH
#endif
#ifndef AWBM_BOARD_UART_TX_PIN
#define AWBM_BOARD_UART_TX_PIN 0
#endif
#ifndef AWBM_BOARD_UART_RX_PORT
#define AWBM_BOARD_UART_RX_PORT PORTH
#endif
#ifndef AWBM_BOARD_UART_RX_PIN
#define AWBM_BOARD_UART_RX_PIN 1
#endif
#ifndef AWBM_BOARD_UART_PIN_MUX
#define AWBM_BOARD_UART_PIN_MUX 2
#endif
// RX must not float when nothing is attached.
#ifndef AWBM_BOARD_UART_RX_PULL_UP
#define AWBM_BOARD_UART_RX_PULL_UP 1
#endif

// ---------------------------------------------------------------------------
// 2. LEDs.  dts: led-0 = PC12 red, trigger "mmc0"; led-1 = PC13 green,
//    trigger "heartbeat"; both GPIO_ACTIVE_HIGH.
//    Use led_status_on()/off()/toggle() and led_mmc_blink() from an
//    application; they configure the pins on first use.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_LED_STATUS_PORT
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#endif
#ifndef AWBM_BOARD_LED_STATUS_PIN
#define AWBM_BOARD_LED_STATUS_PIN 13
#endif
#ifndef AWBM_BOARD_LED_MMC_PORT
#define AWBM_BOARD_LED_MMC_PORT PORTC
#endif
#ifndef AWBM_BOARD_LED_MMC_PIN
#define AWBM_BOARD_LED_MMC_PIN 12
#endif
// 0 = a written 1 lights the LED (Zero2), 1 = active low.
#ifndef AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_ACTIVE_LOW 0
#endif

#ifndef __ASSEMBLY__
// ports.h is already included above; the helpers below need set_pin_*().

static inline void led_status_setup(void)
{
  set_pin_mode(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN, 1);
  set_pin_data(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN,
               AWBM_BOARD_LED_ACTIVE_LOW);
}
static inline void led_status(int on)
{
  set_pin_data(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN,
               on ^ !!AWBM_BOARD_LED_ACTIVE_LOW);
}
static inline void led_mmc_setup(void)
{
  set_pin_mode(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN, 1);
  set_pin_data(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN,
               AWBM_BOARD_LED_ACTIVE_LOW);
}
static inline void led_mmc(int on)
{
  set_pin_data(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN,
               on ^ !!AWBM_BOARD_LED_ACTIVE_LOW);
}
#endif  // __ASSEMBLY__

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0)
//    dts: &mmc0 { cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW>; bus-width = <4>; }
//    and the sdc0 pin group in the kernel's pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2
//    (a 1-bit bus uses PF1; the driver muxes all six pins).
//    The card detect switch is wired to PF6 with no pull resistor configured
//    by the SoC at reset, so the input needs an internal pull-up here.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_SDMMC_CONTROLLER
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0
#endif
#ifndef AWBM_BOARD_SDMMC_PIN_PORT
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#endif
#ifndef AWBM_BOARD_SDMMC_FIRST_PIN
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#endif
#ifndef AWBM_BOARD_SDMMC_LAST_PIN
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#endif
#ifndef AWBM_BOARD_SDMMC_PIN_MUX
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#endif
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
// What the slot is wired for. The driver deliberately runs a 1-bit bus at
// 6 MHz (SD_CMD6 and the high-speed modes need sample-delay calibration of
// SMHC_SAMP_DL, which is not implemented), so this is documentation, not a
// setting the driver reads.
#ifndef AWBM_BOARD_SDMMC_BUS_WIDTH
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
#endif
// The WiFi module sits on mmc1 (PG0..PG5, PG8..PG12, PG18 = WL_REG_ON,
// 3.3 V on PG15). Not driven - SDIO is not implemented.
#ifndef AWBM_BOARD_WIFI_SDMMC_CONTROLLER
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#endif
#ifndef AWBM_BOARD_WIFI_POWER_PORT
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#endif
#ifndef AWBM_BOARD_WIFI_POWER_PIN
#define AWBM_BOARD_WIFI_POWER_PIN 18
#endif

// ---------------------------------------------------------------------------
// 4. Ethernet (EMAC0 + external RGMII PHY)
//    dts: &emac0 { phy-mode = "rgmii"; phy-handle = <&ext_rgmii_phy>;
//                   allwinner,rx-delay-ps = <3100>;
//                   allwinner,tx-delay-ps = <700>; }
//         &mdio0 { ext_rgmii_phy: ethernet-phy@1 { reg = <1>; }; }
//    The PHY is a Realtek RTL8211FS (PHYID1 0x001c) at MDIO address 1.
//    All RGMII signals are on PI0..PI16, function select 2, and PI16 is the
//    SoC's 25 MHz reference output to the PHY.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_EMAC_INSTANCE
#define AWBM_BOARD_EMAC_INSTANCE 0  // 0 = EMAC0 (RGMII pins), 1 = EMAC1
#endif
#ifndef AWBM_BOARD_EMAC_PHY_ADDRESS
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1
#endif
//
// RGMII CLOCK DELAYS - the next four settings belong together and have to
// stay consistent. An RGMII link needs about 2 ns between the clock and the
// data in both directions, and that delay is added either by the MAC (the
// H616's tap chains, AWBM_BOARD_EMAC_*_DELAY_TAPS) or by the PHY (its
// internal delay cells) - never by both, that puts the link out of spec at
// 1 GBit/s and is the classic "link is up, no RX data" symptom. Linux's dts
// "phy-mode" property decides who adds it, and emac_h616.c reproduces
// Linux's choice from AWBM_BOARD_EMAC_PHY_MODE:
//
//   phy-mode = "rgmii"       MAC adds both, PHY cells off   (the Zero2)
//   phy-mode = "rgmii-id"    PHY adds both, MAC taps 0 / 0
//   phy-mode = "rgmii-txid"  PHY adds TX,   MAC adds RX
//   phy-mode = "rgmii-rxid"  PHY adds RX,   MAC adds TX
//
// The Zero2's dts says "phy-mode = rgmii" with allwinner,tx-delay-ps = <700>
// and allwinner,rx-delay-ps = <3100>, i.e. the MAC adds everything: Linux's
// realtek.c rtl8211f_config_init() writes 0 to the PHY's TX delay bit and 0
// to its RX delay bit for "rgmii", and dwmac-sun8i.c programs the MAC from
// those two *-delay-ps properties. The values below are that combination.
// These four are the encoding of "phy-mode", they are not per-board knobs:
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII 0
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID 1
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID 2
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID 3
#ifndef AWBM_BOARD_EMAC_PHY_MODE
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RGMII
#endif
// RGMII delay taps in the MAC, in 100 ps steps. The H616's TX field is 3
// bits wide (EMAC_EPHY_CLK_REG0 bits 12:10 -> max 7 = 700 ps), the RX field
// is 5 bits (bits 9:5 -> max 31 = 3100 ps), which is exactly what the dts
// asks for: dwmac-sun8i.c divides allwinner,*-delay-ps by 100 and writes
// these two fields. A "rgmii-id" board wants 0 / 0 here.
#ifndef AWBM_BOARD_EMAC_TX_DELAY_TAPS
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7
#endif
#ifndef AWBM_BOARD_EMAC_RX_DELAY_TAPS
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31
#endif
// -1 = program the PHY's delay cells from AWBM_BOARD_EMAC_PHY_MODE (the
// recommended setting: the two ends cannot disagree then), 0 = always off,
// 1 = always on (both cells).
#ifndef AWBM_BOARD_EMAC_PHY_RGMII_DELAYS
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
#endif
// Which extended PHY registers hold the PHY's delay cells. The addressing
// mechanism is the same (write the page to register 0x1f, then read / write
// the extended register directly), only page, register and bits differ:
//   0 = RTL8211F / RTL8211FS, what Linux's realtek.c uses and the Zero2's
//       PHY (PHYID1 0x001c): page 0xd08, extended register 0x11 bit 8 = TX
//       delay, extended register 0x15 bit 3 = RX delay
//   1 = RTL8211E / the vendor boot code: page 0xd20, extended register 0x1e,
//       bits 11:10 (RGIGA1 / RGIGA2, both set = 2 ns on both directions)
#ifndef AWBM_BOARD_EMAC_PHY_DELAY_REGS
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
#endif
// EMAC_EPHY_CLK_REG0 bits 4 / 3, the RX and TX clock inverters (manual
// 3.5.4.2). Neither the dts nor dwmac-sun8i.c touches them, so they stay at
// their reset value 0 unless a board needs the clock edge moved.
#ifndef AWBM_BOARD_EMAC_INVERT_TX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#endif
#ifndef AWBM_BOARD_EMAC_INVERT_RX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
#endif
// The Zero2's PHY takes its 25 MHz reference from the SoC (PI16 =
// EMAC0_EPHY_CLK output), and the CCU derives it from the 24 MHz oscillator
// - that is why the syscon CLK_SEL bit says "24 MHz". A board with its own
// crystal at the PHY sets both to 0, which also leaves PI16 alone.
#ifndef AWBM_BOARD_EMAC_SUPPLY_25MHZ
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 1
#endif
#ifndef AWBM_BOARD_EMAC_REF_IS_24MHZ
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
#endif
// The H616 has an internal 100 MBit PHY behind EMAC1 (syscon bit 15 selects
// it). The Zero2 does not use it - an Ethernet frame never goes through it
// on this board - so the driver does not fall back to it. On a board whose
// PHY is the internal one, set AWBM_BOARD_EMAC_INSTANCE to 1.
#ifndef AWBM_BOARD_EMAC_USE_INTERNAL_PHY
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
#endif
// EMAC_EPHY_CLK_REG0 bit 27 "XMII_SEL": 0 = the SoC's internal SMI and MII
// pads, 1 = the external ones (MDC / MDIO on PI14 / PI15 plus the RGMII
// pads), so the manual reads as if an external PHY board needs 1. The
// reference kernel says otherwise for this board: dwmac-sun8i.c starts from
// emac_variant_h6's default_syscon_value 0x50000 and writes the whole
// 32 bit register, so on a Zero2 running Linux the bit is 0 - and a plain
// H616 has no internal PHY to switch away from, which makes the bit a no-op
// there. 0 therefore reproduces Linux; set it to 1 on a board that shows no
// MDIO activity at all (the driver prints the register value it wrote).
#ifndef AWBM_BOARD_EMAC_XMII_EXTERNAL
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
#endif
// MAC address: no MAC is programmed into this board's SID, so the driver
// derives a locally administered address from it (emac_h616.c). Force an
// address here for testing: an even first byte is unicast, the framework
// stores it big-endian (mac[0] first).
#ifndef AWBM_BOARD_EMAC_FORCE_MAC0
#define AWBM_BOARD_EMAC_FORCE_MAC0 (-1)
#endif
#ifndef AWBM_BOARD_EMAC_FORCE_MAC1
#define AWBM_BOARD_EMAC_FORCE_MAC1 (-1)
#endif
#ifndef AWBM_BOARD_EMAC_FORCE_MAC2
#define AWBM_BOARD_EMAC_FORCE_MAC2 (-1)
#endif
#ifndef AWBM_BOARD_EMAC_FORCE_MAC3
#define AWBM_BOARD_EMAC_FORCE_MAC3 (-1)
#endif
#ifndef AWBM_BOARD_EMAC_FORCE_MAC4
#define AWBM_BOARD_EMAC_FORCE_MAC4 (-1)
#endif
#ifndef AWBM_BOARD_EMAC_FORCE_MAC5
#define AWBM_BOARD_EMAC_FORCE_MAC5 (-1)
#endif
// Network defaults for an application that does not use DHCP.
#ifndef AWBM_BOARD_NETWORK_USE_DHCP
#define AWBM_BOARD_NETWORK_USE_DHCP 1
#endif
#ifndef AWBM_BOARD_IP_ADDRESS0
#define AWBM_BOARD_IP_ADDRESS0 192
#endif
#ifndef AWBM_BOARD_IP_ADDRESS1
#define AWBM_BOARD_IP_ADDRESS1 168
#endif
#ifndef AWBM_BOARD_IP_ADDRESS2
#define AWBM_BOARD_IP_ADDRESS2 1
#endif
#ifndef AWBM_BOARD_IP_ADDRESS3
#define AWBM_BOARD_IP_ADDRESS3 100
#endif

// ---------------------------------------------------------------------------
// 5. USB host ports
//    dts: reg_usb1_vbus: gpio = <&pio 2 16 GPIO_ACTIVE_HIGH> /* PC16 */,
//         enable-active-high, vin = vcc-5v; &usbphy { usb1_vbus-supply }.
//    Port 0 is the USB-C socket in device mode (dr_mode = "peripheral") and
//    is not driven by this framework (it only does host controllers).
//    Ports 2 and 3 are D+/D- on the expansion header, their VBUS is not
//    switched at all.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_USB_HOST_PORTS
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#endif
#ifndef AWBM_BOARD_USB_VBUS_ENABLED
#define AWBM_BOARD_USB_VBUS_ENABLED 1
#endif
#ifndef AWBM_BOARD_USB_VBUS_PORT
#define AWBM_BOARD_USB_VBUS_PORT 1  // the port the VBUS switch feeds
#endif
#ifndef AWBM_BOARD_USB_VBUS_PIN_PORT
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#endif
#ifndef AWBM_BOARD_USB_VBUS_PIN
#define AWBM_BOARD_USB_VBUS_PIN 16
#endif
#ifndef AWBM_BOARD_USB_VBUS_ACTIVE_LOW
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0
#endif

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
//    The framework has no EDID reader on this board: the connector's DDC
//    lines are driven by the HDMI controller's own I2C master (the H616's
//    PIO TWI masters are on PA/PE/PH, the Zero2 wires i2c3 to PH4/PH5 for
//    the header pins), so an application has to know its mode. The macros
//    below are the mode that display_init(NULL) selects.
//
//    KEEP THESE MACROS TOGETHER: the HDMI PHY's analog settings (bias
//    current, symbol clock, output swing - the vendor driver's
//    sun50i_hdmi_phy tables, used in h616_hdmi_init()) depend on the TMDS
//    clock, and the words the framework writes are the vendor's 148.5 MHz
//    set, which is CEA-861 1080p60. A board with a panel, or one that wants
//    another fixed mode, has to adjust the PHY words as well; display.c
//    prints a warning when the mode's pixel clock is not
//    AWBM_BOARD_DISPLAY_PIXCLK_HZ.
// ---------------------------------------------------------------------------
// HDMI-A connector present (and driven):
#ifndef AWBM_BOARD_HAS_HDMI
#define AWBM_BOARD_HAS_HDMI 1
#endif
// The HDMI TX has an audio input (I2S from the audio hub) that the board
// wires to the connector:
#ifndef AWBM_BOARD_HAS_HDMI_AUDIO
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#endif
// No LCD / DSI / CVBS panel. This is the one setting of the TCON pad mux:
// LCD0_GCTL bit 0 "IOMAP" selects between the HDMI pads and the LCD pads,
// and mainline sets it for the TCON1 -> HDMI path in sun4i_tcon1_mode_set()
// (sun4i_tcon.c), which is what an HDMI-only board wants. A board with a
// panel on the LCD pads sets this to 1, then the HDMI pads stay unconnected.
#ifndef AWBM_BOARD_HAS_PANEL
#define AWBM_BOARD_HAS_PANEL 0
#endif
// Audio codec: dts &codec { allwinner,audio-routing = "Line Out", "LINEOUT" },
// i.e. the 3.5 mm jack hangs on the audio hub's codec LINEOUT pins.
#ifndef AWBM_BOARD_HAS_ANALOG_CODEC
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
#endif
// No IR receiver node in the dts, and the framework has no H616 IR driver.
#ifndef AWBM_BOARD_HAS_IR
#define AWBM_BOARD_HAS_IR 0
#endif
//
// Default video mode: CEA-861 1080p60 = 1920x1080, 74.25 MHz pixel clock
// doubled to a 148.5 MHz TMDS clock. htotal = 1920+88+44+148 = 2200,
// vtotal = 1080+4+5+36 = 1125, 148.5e6 / (2200 * 1125) = 60 Hz.
// The vendor's register trace for the same mode (TCON_TV0_BASIC3/4:
// HT 2199 / HBP 191 = hsync 44 + hbp 148 - 1, VT 2250 = 2 * 1125 / VBP 40)
// is reproduced by these numbers.
#ifndef AWBM_BOARD_DISPLAY_PIXCLK_HZ
#define AWBM_BOARD_DISPLAY_PIXCLK_HZ 148500000  // TMDS clock, 1080p60
#endif
#ifndef AWBM_BOARD_DISPLAY_HACTIVE
#define AWBM_BOARD_DISPLAY_HACTIVE 1920
#endif
#ifndef AWBM_BOARD_DISPLAY_HFRONT_PORCH
#define AWBM_BOARD_DISPLAY_HFRONT_PORCH 88
#endif
#ifndef AWBM_BOARD_DISPLAY_HSYNC
#define AWBM_BOARD_DISPLAY_HSYNC 44
#endif
#ifndef AWBM_BOARD_DISPLAY_HBACK_PORCH
#define AWBM_BOARD_DISPLAY_HBACK_PORCH 148
#endif
#ifndef AWBM_BOARD_DISPLAY_VACTIVE
#define AWBM_BOARD_DISPLAY_VACTIVE 1080
#endif
#ifndef AWBM_BOARD_DISPLAY_VFRONT_PORCH
#define AWBM_BOARD_DISPLAY_VFRONT_PORCH 4
#endif
#ifndef AWBM_BOARD_DISPLAY_VSYNC
#define AWBM_BOARD_DISPLAY_VSYNC 5
#endif
#ifndef AWBM_BOARD_DISPLAY_VBACK_PORCH
#define AWBM_BOARD_DISPLAY_VBACK_PORCH 36
#endif
// CEA-861 1080p60 has active low HSYNC and VSYNC. 1 = active low, which is
// what the vendor's TCON pad polarity value 0x03000000 and its HDMI frame
// composer value 0x78 describe (see h616_tcon_tv_init() / h616_hdmi_init(),
// the two form a pair).
#ifndef AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW
#define AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW 1
#endif

// ---------------------------------------------------------------------------
// 7. Where the application is loaded
//    Not compiled into the code (the linker script fixes it); this is the
//    matching documentation for the "loadaddr" you use in U-Boot and it must
//    agree with AWBM_LOAD_ADDR in linker_h616.ld.
//    See aarch64_shim.S for the "go 0x4ff00000" shim address.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_DRAM_BASE
#define AWBM_BOARD_DRAM_BASE 0x40000000
#endif
#ifndef AWBM_BOARD_DRAM_SIZE_MIN
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000  // 512 MB parts on the Zero2
#endif
#ifndef AWBM_BOARD_LOAD_ADDR
#define AWBM_BOARD_LOAD_ADDR 0x49000000
#endif
#ifndef AWBM_BOARD_SHIM_ADDR
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000
#endif

#else  // AWBM_PLATFORM_h616

// The H3 build of this framework predates this file and keeps its board
// signals in the drivers (PORTL / PORTA pins in startup.c, uart.c, the
// display and audio bring-up, PF6 for the SD card detect, ...), and
// "BOARD-SPECIFIC" comments there point at them (OrangePi PC style: LED PL10,
// reset button PL3, console PA5/PA6, SD on PF1/PF2/PF4, EMAC on PA/PG, USB
// on PG10, VBUS hard-wired). Nothing is centralised there, so the H3 build
// stays exactly as it always behaved.
#define AWBM_BOARD_NAME "generic Allwinner H3 board"

#endif  // AWBM_PLATFORM_h616

#endif  // AWBM_BOARD_HEADER
#endif  // __BOARD_H__

