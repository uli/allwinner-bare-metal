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
// BOARD SUMMARY (OrangePi Zero2; source:
// linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-orangepi-zero2.dts
// and sun50i-h616.dtsi):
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
//   PMIC         AXP305 on the RSB bus (r_rsb); its regulators are left to
//                the boot loader, this framework never changes a voltage.
//                A peripheral supply that is off at boot cannot be enabled.
//   SPI NOR      onboard 16 MB chip on spi0 (not driven)
//
// The H3 build never sees any of this: the whole file is inside
// "#ifdef AWBM_PLATFORM_h616", and the H3 board signals are hard-wired in the
// H3 code paths.

#ifndef __BOARD_H__
#define __BOARD_H__

#ifdef AWBM_BOARD_HEADER
#include AWBM_BOARD_HEADER  // -DAWBM_BOARD_HEADER="<board_myboard.h>"
#else

#ifdef AWBM_PLATFORM_h616
#ifndef AWBM_BOARD_NAME
#define AWBM_BOARD_NAME "OrangePi Zero2 (Allwinner H616)"
#endif
// ports.h is included for C only: it pulls in <stdint.h>, which is not
// assembly safe, and boot.S includes this header to read the console knobs.
// Assembly translation of this header (boot.S includes it for the console
// knobs) must see the plain #define's only: ports.h pulls in <stdint.h>, and
// the static inline LED helpers below are C. gcc defines __ASSEMBLER__ for .S
// files, the Linux convention is __ASSEMBLY__, so accept both spellings.
#if defined(__ASSEMBLY__) || defined(__ASSEMBLER__)
#define AWBM_BOARD_ASSEMBLY_TRANSLATION 1
#else
#define AWBM_BOARD_ASSEMBLY_TRANSLATION 0
#endif
// The PORTx macros are used by C code (and by the inline helpers below) only,
// so the assembly translation of this file does not need them.
#if !AWBM_BOARD_ASSEMBLY_TRANSLATION
#include "ports.h"  // PORTC, PORTF, PORTH, ... for the pin macros below
#endif

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: chosen { stdout-path = "serial0:115200n8" }, &uart0 with
//    uart0_ph_pins  =>  PH0 = TX, PH1 = RX, function select 2
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_INDEX
#define AWBM_BOARD_UART_INDEX 0  // uart_init()/uart_putc() use UART0
#endif
// A UART running from the 24 MHz oscillator needs 24000000/(16*115200) = 13.
// UART0's periph clock is left at its reset default, mux 0 = osc24M.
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
// Register base of the console UART as a plain number. uart.h's UART_BASE(n)
// is the C view of the same thing (0x05000000 = manual 3.1 "UART0..5
// 0x05000000 (+0x400)"); this macro exists so that the earliest boot code -
// the AArch64 shim and the AArch32 _reset in boot.S - can name the console
// without pulling in uart.h/ports.h (both include <stdint.h>).
// THR is at offset 0x0000, gated by LSR[5] = THRE (manual 9.2.6.2/9.2.6.10);
// that is what uart.c's UART_THR(n) uses and what the early console writes.
#ifndef AWBM_BOARD_UART_BASE_ADDR
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x05000000 + AWBM_BOARD_UART_INDEX * 0x400)
#endif
// 1 = the H616 boot path prints progress markers on the console UART from the
// first instruction on: the AArch64 shim (aarch64_shim.S), the AArch32
// _reset/start_secondary (boot.S) and every stage of startup() (startup.c).
// The output needs no driver: U-Boot leaves the console UART and its pins
// configured, so polling LSR[5] and writing THR is enough, and uart.c's
// uart_print() works before uart_init() for the same reason.
// Set to 0 to silence the boot trace (production / timing-critical boot).
#ifndef AWBM_BOARD_EARLY_DEBUG
#define AWBM_BOARD_EARLY_DEBUG 1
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

#if !AWBM_BOARD_ASSEMBLY_TRANSLATION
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
#endif  // !AWBM_BOARD_ASSEMBLY_TRANSLATION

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
// These four are the encoding of "phy-mode", they are not per-board knobs:
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII 0
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID 1
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID 2
#define AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID 3
#ifndef AWBM_BOARD_EMAC_PHY_MODE
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RGMII
#endif
// RGMII delay taps in the MAC, in 100 ps steps (the dts *-delay-ps values
// divided by 100). The TX field is 3 bits wide (EMAC_EPHY_CLK_REG0 bits
// 12:10 -> max 7 = 700 ps), the RX field is 5 bits (bits 9:5 -> max 31 =
// 3100 ps). A "rgmii-id" board wants 0 / 0 here.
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
//   0 = RTL8211F / RTL8211FS, the Zero2's PHY (PHYID1 0x001c): page 0xd08,
//       extended register 0x11 bit 8 = TX delay, extended register 0x15
//       bit 3 = RX delay
//   1 = RTL8211E: page 0xd20, extended register 0x1e, bits 11:10 (RGIGA1 /
//       RGIGA2, both set = 2 ns on both directions)
#ifndef AWBM_BOARD_EMAC_PHY_DELAY_REGS
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
#endif
// EMAC_EPHY_CLK_REG0 bits 4 / 3, the RX and TX clock inverters (manual
// 3.5.4.2). Reset value 0; set for a board that needs the clock edge moved.
#ifndef AWBM_BOARD_EMAC_INVERT_TX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#endif
#ifndef AWBM_BOARD_EMAC_INVERT_RX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
#endif
// The Zero2's PHY takes its 25 MHz reference from the SoC (PI16 =
// EMAC0_EPHY_CLK output), which the CCU derives from the 24 MHz oscillator -
// that is why the syscon CLK_SEL bit says "24 MHz". A board with its own
// crystal at the PHY sets both to 0, which also leaves PI16 alone.
#ifndef AWBM_BOARD_EMAC_SUPPLY_25MHZ
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 1
#endif
#ifndef AWBM_BOARD_EMAC_REF_IS_24MHZ
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
#endif
// The H616 has an internal 100 MBit PHY behind EMAC1 (syscon bit 15 selects
// it); the Zero2 does not use it. On a board whose PHY is the internal one,
// set AWBM_BOARD_EMAC_INSTANCE to 1.
#ifndef AWBM_BOARD_EMAC_USE_INTERNAL_PHY
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
#endif
// EMAC_EPHY_CLK_REG0 bit 27 "XMII_SEL": 0 = the SoC's internal SMI and MII
// pads, 1 = the external ones (MDC / MDIO on PI14 / PI15 plus the RGMII
// pads). Linux leaves it 0 on this board; set it to 1 on a board that shows
// no MDIO activity at all.
#ifndef AWBM_BOARD_EMAC_XMII_EXTERNAL
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
#endif
// MAC address: no MAC is programmed into this board's SID, so the driver
// derives a locally administered address from it. Force an address here: an
// even first byte is unicast, the framework stores it big-endian (mac[0]
// first).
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
#ifndef AWBM_BOARD_HAS_HDMI
#define AWBM_BOARD_HAS_HDMI 1
#endif
// The HDMI TX has an audio input (I2S from the audio hub) that the board
// wires to the connector:
#ifndef AWBM_BOARD_HAS_HDMI_AUDIO
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#endif
// No LCD / DSI / CVBS panel. This is the setting of the TCON pad mux:
// LCD0_GCTL bit 0 "IOMAP" selects between the HDMI pads (0) and the LCD
// pads (1). A board with a panel on the LCD pads sets this to 1, then the
// HDMI pads stay unconnected.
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
// CEA-861 1080p60 has active low HSYNC and VSYNC. 1 = active low; the TCON
// pad polarity and the HDMI frame composer polarity form a pair and are
// derived from this (h616_tcon_tv_init() / h616_hdmi_init()).
#ifndef AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW
#define AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW 1
#endif

// ---------------------------------------------------------------------------
// 7. Where the application is loaded, and the SD-card boot layout
//    Not compiled into the code (the linker script fixes it); this is the
//    matching documentation for the "loadaddr" you use in U-Boot and it must
//    agree with AWBM_LOAD_ADDR in linker_h616.ld.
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
#ifndef AWBM_BOARD_SPL_LOAD_ADDR
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00020000
#endif
#ifndef AWBM_BOARD_SPL_SRAM_SIZE
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000  // 32 KiB SRAM A1
#endif
#ifndef AWBM_BOARD_SPL_STACK_TOP
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
#endif
// The vendor head, in bytes: sizeof(struct boot_file_head) of
// u-boot/include/sunxi_image.h. The BROM executes the image's first
// instruction, which must be a branch over this head.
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
#define AWBM_BOARD_APP_SD_BYTE 0xa000  // 40 KiB
#endif
#ifndef AWBM_BOARD_APP_SD_SECTOR
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
#endif
// dram_size of the vendor head, in MiB (u-boot/include/sunxi_image.h: "in
// MiB, since v0.3"). Not read by this SoC's BROM, written for the vendor
// tools; the SPL detects the real size by itself.
#ifndef AWBM_BOARD_SPL_DRAM_SIZE_MIB
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 512
#endif
// CPU frequency the SPL runs at, in MHz, a multiple of the 24 MHz oscillator
// (PLL_CPUX factor N = MHz / 24, minimum 12): u-boot's
// clock_init_safe() -> clock_set_pll1(408000000). The framework never changes
// the CPU frequency (5.4), so this is also the frequency the application
// inherits.
#ifndef AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
#endif
// CPU frequency (MHz) the SPL switches to right before it enters the
// application, and therefore the frequency the application runs at (the
// framework never touches the CPU clock, 5.4). Constraints of PLL_CPUX: a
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
#ifndef AWBM_BOARD_APP_CPU_FREQ_MHZ
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 1008
#endif
// 1 = the SPL prints its progress on the console UART (the SPL sets the pin
// mux and the divisor itself, the BROM leaves the pins in their reset state).
// 0 = a silent SPL: h616_spl.h turns the print functions into inline no-ops
// and the console code of h616_spl_sys.c is not compiled, ~2.4 KiB of the
// 32 KiB of SRAM A1. spl_uart_init() still runs, so the console the
// application's uart_init() takes over is configured on both settings.
// The framework's own trace is the AWBM_BOARD_EARLY_DEBUG knob.
#ifndef AWBM_BOARD_SPL_DEBUG
#define AWBM_BOARD_SPL_DEBUG 1
#endif

#else  // AWBM_PLATFORM_h616

// The H3 build keeps its board signals in the drivers; the "BOARD-SPECIFIC
// (H3)" comments in startup.c, uart.c, fs.c, display.c, ... point at them.
#define AWBM_BOARD_NAME "generic Allwinner H3 board"

#endif  // AWBM_PLATFORM_h616

// ---------------------------------------------------------------------------
// Fallbacks for the two console knobs the earliest boot code reads
// (aarch64_shim.S / boot.S). They are defined here - after the
// "#ifdef AWBM_BOARD_HEADER" split - so that a board file which supplies its
// own AWBM_BOARD_* set but says nothing about them still leaves boot.S
// assemblable. The Zero2 defaults are in section 1 above.
// ---------------------------------------------------------------------------
#ifdef AWBM_PLATFORM_h616
#ifndef AWBM_BOARD_UART_INDEX
#define AWBM_BOARD_UART_INDEX 0
#endif
#ifndef AWBM_BOARD_UART_BASE_ADDR
#define AWBM_BOARD_UART_BASE_ADDR \
  (0x05000000 + AWBM_BOARD_UART_INDEX * 0x400)
#endif
#ifndef AWBM_BOARD_EARLY_DEBUG
#define AWBM_BOARD_EARLY_DEBUG 1
#endif
#endif  // AWBM_PLATFORM_h616

#endif  // AWBM_BOARD_HEADER
#endif  // __BOARD_H__

