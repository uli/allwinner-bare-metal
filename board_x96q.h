// ---------------------------------------------------------------------------
// board_x96q.h - board description of the "X96Q" TV box.
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=x96q PLATFORM=h616 ./configure.sh        (or BOARD=board_x96q.h)
//
// and board.h then skips its built-in reference board (the OrangePi Zero2)
// completely. A board file therefore has to describe the whole board: every
// knob whose value a driver reads is defined here, section by section, in the
// order in which board.h documents them. The rules for a board file, the
// meaning of each knob and the checklist for a new board are in board.h.
//
// A board file contains data only - no code and no #include. The PORTx
// addresses and the AWBM_BOARD_EMAC_PHY_MODE_* constants arrive from board.h,
// which includes this file (and, for C, its ports.h), so this file is also
// usable from the assembly of boot.S and aarch64_shim.S.
//
// The board:  "Shenzhen Amediatech Technology Co., Ltd X96Q TV Box",
//             compatible = "amediatech,x96q", "allwinner,sun50i-h616".
// Its SoC is the Allwinner H313, the BGA package variant of the H616 with a
// reduced pin-out: same die and same manual
// (H616_User_Manual_V1.0_cleaned.txt), and the H616's EMAC1 pads on Port A
// are bonded out while the EMAC0 pads on Port I are not.
//
// Sources of every value in this file - the board has no documentation of its
// own beyond these:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h313-x96q.dts, with the
//     sun50i-h616.dtsi it includes: the pin groups, the PHY, the LEDs, the
//     regulators, the PMIC, the display pipeline
//   u-boot/configs/x96q_defconfig: the DRAM parameters (they differ from the
//     reference board's, which is the main reason this board needs a file of
//     its own)
//   the &cpu_opp_table override of the dts, which carries the comment
//     "adjust opp table for the h313 a bit so that it still runs stable"
//
// Not supported by this framework, and therefore not described here: the
// WiFi module on mmc1 (XR819/BCM4329, PG18 = WL_REG_ON, PG15 = WL_HOSTWAKE),
// the eMMC on mmc2 (8 bit, Port C), the AXP305 PMIC on r_rsb (address 0x745),
// the GPU (mali-supply = reg_dcdcc), i2c3, and the IR receiver (the dts
// enables &ir with rc-beelink-gs1, this framework has no H616 IR driver).
//
// Sibling boards of this family: sun50i-h313-x96-q-lpddr3.dts (the same box
// with LPDDR3, so its own DRAM parameters) and TV boxes with the EMAC0 pads
// of Port I wired. Each of them is one board file with its own knobs.
// ---------------------------------------------------------------------------

#ifndef AWBM_BOARD_NAME
#define AWBM_BOARD_NAME "X96Q TV box (Allwinner H313)"
#endif

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: aliases { serial0 = &uart0; }, chosen { stdout-path =
//    "serial0:115200n8"; }, and the H616 dtsi's &uart0 uses the
//    uart0_ph_pins group: PH0 = TX, PH1 = RX, function select 2.
//    The console is therefore identical to the reference board's: the same
//    pads, the same 115200 8N1, derived from the 24 MHz oscillator (the
//    per-port UART clock mux 0 = osc24M, manual 9.2), RX pulled up because
//    nothing is attached at power-on.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_UART_INDEX
#define AWBM_BOARD_UART_INDEX 0
#endif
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
// 2. LEDs
//    dts:
//      power  = LED_FUNCTION_POWER,  blue, <&pio 7 6 GPIO_ACTIVE_LOW>  (PH6),
//               default-state = "on"
//      status = LED_FUNCTION_STATUS, red,  <&pio 7 7 GPIO_ACTIVE_HIGH> (PH7)
//    The two LEDs of this board are not wired the same way - the power LED
//    is active low, the status LED active high - which is what the two
//    per-LED polarity knobs of board.h section 2 are for, and the reason one
//    board-wide polarity knob is not enough. The framework's "status" LED is
//    the red one, its "mmc" activity LED the blue one, which is already lit
//    at power-on (the dts's default-state).
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_LED_STATUS_PORT
#define AWBM_BOARD_LED_STATUS_PORT PORTH
#endif
#ifndef AWBM_BOARD_LED_STATUS_PIN
#define AWBM_BOARD_LED_STATUS_PIN 7
#endif
#ifndef AWBM_BOARD_LED_MMC_PORT
#define AWBM_BOARD_LED_MMC_PORT PORTH
#endif
#ifndef AWBM_BOARD_LED_MMC_PIN
#define AWBM_BOARD_LED_MMC_PIN 6
#endif
// The power LED is active low, the status LED is not.
#ifndef AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_ACTIVE_LOW 1
#endif
#ifndef AWBM_BOARD_LED_STATUS_ACTIVE_LOW
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 0
#endif
#ifndef AWBM_BOARD_LED_MMC_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 1
#endif
#ifndef AWBM_BOARD_HAS_LEDS
#define AWBM_BOARD_HAS_LEDS 1
#endif

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: &mmc0 { cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW> /* PF6 */;
//                  bus-width = <4>; vmmc-supply = <&reg_dcdce>; }
//    and the sdc0 pin group of the kernel's H616 pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2.
//    That is the slot wiring of the reference board, one pad for one pad,
//    including the card-detect switch on PF6 (no pull is configured by the
//    boot loader, so sd_emmc.c pulls it up).
//
//    &mmc1 is the WiFi module (PG0..PG5 + PG8..PG12, bus-width 4,
//    non-removable, vqmmc = reg_vcc_wifi, mmc-pwrseq = wifi_pwrseq with
//    PG18 = WL_REG_ON, PG15 = WL_HOSTWAKE) and &mmc2 the on-board eMMC
//    (8 bit, Port C, cap-mmc-hw-reset). SDIO and eMMC access is not
//    implemented in this framework; the AWBM_BOARD_WIFI_* knobs below
//    document the module that the board does have.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_SDMMC_CONTROLLER
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0 at 0x04020000 (manual 5.1)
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
// What the slot is wired for (documentation; the driver deliberately runs a
// 1-bit bus at 6 MHz, see board.h section 3).
#ifndef AWBM_BOARD_SDMMC_BUS_WIDTH
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
#endif
#ifndef AWBM_BOARD_WIFI_SDMMC_CONTROLLER
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#endif
#ifndef AWBM_BOARD_WIFI_POWER_PORT
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#endif
#ifndef AWBM_BOARD_WIFI_POWER_PIN
#define AWBM_BOARD_WIFI_POWER_PIN 18  // WL_REG_ON, active high
#endif

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC1 with an external 100 MBit RMII PHY
//    dts: aliases { ethernet0 = &emac1; }
//         &emac1 { pinctrl-0 = <&rmii_pins>; phy-mode = "rmii";
//                  phy-handle = <&rmii_phy>; phy-supply = <&reg_aldo1>;
//                  allwinner,rx-delay-ps = <3100>;
//                  allwinner,tx-delay-ps = <700>; }
//         &mdio1 { rmii_phy: ethernet-phy@1 { reg = <1>; }; }
//    The rmii_pins group of the H616 dtsi is PA0..PA9 at function select 2
//    with drive-strength 40 mA (PA0 RMII_TXCLK, PA1 TXEN, PA2 TXD0, PA3
//    TXD1, PA4 RXDV, PA5 RXD0, PA6 RXD1, PA7 RXCLK/REFCLK_IN, PA8 MDIO,
//    PA9 MDC - the MDIO pair is part of the group, so there are no extra
//    MDIO pins), and the dtsi labels PA10 as "ethernet0-1x1-ref-clk".
//
//    This is the opposite of the reference board in every respect the knobs
//    of board.h section 4 cover: the second MAC instance (EMAC1 at
//    0x05030000, whose interface settings live in the second SYS_CFG
//    register, 0x34), RMII instead of RGMII, Port A instead of Port I, an
//    MDIO bus of its own, and a PHY with its own 25 MHz crystal instead of
//    the reference clock the SoC supplies on the reference board.
//
//    The dts's allwinner,{tx,rx}-delay-ps pair is not used for an RMII link:
//    mainline's dwmac-sun8i.c applies the delay fields of its syscon
//    description to the RGMII modes only (the H616's tap chains sit in the
//    RGMII clock path), and the PHY chips of that class have no delay cells
//    of their own. So the taps are 0 and PHY_RGMII_DELAYS stays at -1, which
//    derives the PHY side from the phy-mode and finds that RMII has none -
//    the two ends cannot disagree that way.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_EMAC_INSTANCE
#define AWBM_BOARD_EMAC_INSTANCE 1
#endif
#ifndef AWBM_BOARD_EMAC_PHY_ADDRESS
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1  // reg = <1> in &mdio1
#endif
#ifndef AWBM_BOARD_EMAC_PHY_MODE
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#endif
#ifndef AWBM_BOARD_EMAC_PIN_PORT
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#endif
#ifndef AWBM_BOARD_EMAC_PIN_FIRST
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#endif
#ifndef AWBM_BOARD_EMAC_PIN_LAST
#define AWBM_BOARD_EMAC_PIN_LAST 9
#endif
#ifndef AWBM_BOARD_EMAC_PIN_MUX
#define AWBM_BOARD_EMAC_PIN_MUX 2
#endif
// 40 mA of the dts group = level 3 of the Pn_DRV0 fields (board.h section 4
// for the encoding; u-boot's H616 pinctrl driver does not program drive
// strength at all, so this is left to the board file).
#ifndef AWBM_BOARD_EMAC_PIN_DRIVE
#define AWBM_BOARD_EMAC_PIN_DRIVE 3
#endif
// The PHY has its own 25 MHz crystal, which is also the MAC's REF_CLK input
// (PA7) - the classic RMII wiring. The SoC supplies no reference clock: no
// PA10 output is muxed, no 25 MHz clock is enabled, and the syscon
// "24 MHz / 25 MHz" label (AWBM_BOARD_EMAC_REF_IS_24MHZ) is of no
// consequence. The reference pin is named for documentation only.
#ifndef AWBM_BOARD_EMAC_SUPPLY_25MHZ
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 0
#endif
#ifndef AWBM_BOARD_EMAC_REF_CLK_PIN_PORT
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTA
#endif
#ifndef AWBM_BOARD_EMAC_REF_CLK_PIN
#define AWBM_BOARD_EMAC_REF_CLK_PIN 10
#endif
#ifndef AWBM_BOARD_EMAC_REF_IS_24MHZ
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 0
#endif
#ifndef AWBM_BOARD_EMAC_TX_DELAY_TAPS
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 0
#endif
#ifndef AWBM_BOARD_EMAC_RX_DELAY_TAPS
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 0
#endif
// -1 = the PHY's RGMII delay cells follow AWBM_BOARD_EMAC_PHY_MODE: for RMII
// that means "off", which is all this link can mean.
#ifndef AWBM_BOARD_EMAC_PHY_RGMII_DELAYS
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
#endif
// The dts binds the PHY with the generic "ethernet-phy-ieee802.3-c22"
// binding, so the PHY chip of this board family is not identified. The
// RTL8211F-style addressing (0) is harmless here because an RMII link has no
// delay cells to program. A board whose PHY is known sets 0 (RTL8211F/FS) or
// 1 (RTL8211E); a PHY of another family needs its addressing taught to
// emac.h / emac.c.
#ifndef AWBM_BOARD_EMAC_PHY_DELAY_REGS
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
#endif
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#ifndef AWBM_BOARD_EMAC_INVERT_TX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#endif
#ifndef AWBM_BOARD_EMAC_INVERT_RX_CLOCK
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
#endif
// Not the SoC's "internal" 100 MBit PHY (which on the H6 is the co-packaged
// AC200): this board's PHY is an external chip on EMAC1's pads.
#ifndef AWBM_BOARD_EMAC_USE_INTERNAL_PHY
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
#endif
// SYS_CFG bit 27 XMII_SEL: 0 = the SoC's internal SMI/MII routing, which is
// what mainline leaves it at for both instances.
#ifndef AWBM_BOARD_EMAC_XMII_EXTERNAL
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
#endif
// No MAC address is programmed into this board family's SID, so the driver
// derives a locally administered address from the SoC id. Set these six
// bytes to give the board an address of its own (even first byte = unicast,
// stored big-endian, mac[0] first).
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
//    dts: reg_vcc5v = "board wide 5V supply directly from the USB-C socket",
//    reg_usb1_vbus = a fixed 5V regulator whose enabling gpio (PC16) is
//    commented out, with &usbphy getting usb1_vbus-supply = <&reg_usb1_vbus>;
//    &ehci0..3 and &ohci0..3 are "okay", &usb2/_3 are "peripheral" without a
//    connector (usb2_id = PG12 is the pin the H616 dtsi names for
//    controller 2).
//    So: host ports, and VBUS is not switched by the SoC at all - the
//    reference board's switch on PC16 is exactly the pin this board does not
//    have wired, so AWBM_BOARD_USB_VBUS_ENABLED is 0 and the pin knobs
//    below document the wiring that a board with a switch would need.
//    The framework drives host controllers only, so the USB-C socket
//    (dr_mode = "peripheral") stays unused.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_USB_HOST_PORTS
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#endif
#ifndef AWBM_BOARD_USB_VBUS_ENABLED
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#endif
#ifndef AWBM_BOARD_USB_VBUS_PORT
#define AWBM_BOARD_USB_VBUS_PORT 1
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
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: &de = "okay", &hdmi = "okay" (hvcc-supply = <&reg_bldo1>, the
//    AXP305 rail a boot loader leaves on) and a top-level
//      connector { compatible = "hdmi-connector"; type = "d"; }
//    on &hdmi_out: a full-size HDMI Type-A socket, no panel, no LVDS, no
//    CVBS, no backlight. The pipeline is the same as on the reference board,
//    DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX, and so is the mode: CEA-861
//    1080p60. The HDMI PHY words that h616_hdmi_init() writes are the
//    148.5 MHz set, so these macros stay together (board.h section 6).
//
//    Audio: the dts's &codec has no "allwinner,audio-routing" property, the
//    box has no analog line output - its audio goes out over the HDMI
//    connector - so AWBM_BOARD_HAS_ANALOG_CODEC is 0 and the codec register
//    block of the audio hub stays untouched. That matters on this SoC: no
//    clock gate for the codec block is documented, and touching a gated
//    Allwinner module can stall the bus.
// ---------------------------------------------------------------------------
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
#define AWBM_BOARD_HAS_ANALOG_CODEC 0
#endif
#ifndef AWBM_BOARD_HAS_IR
#define AWBM_BOARD_HAS_IR 0
#endif
//
// CEA-861 1080p60: 1920x1080 at a 148.5 MHz TMDS clock, htotal =
// 1920+88+44+148 = 2200, vtotal = 1080+4+5+36 = 1125, 148.5e6/(2200*1125) =
// 60 Hz, HSYNC and VSYNC active low.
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
#ifndef AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW
#define AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW 1
#endif

// ---------------------------------------------------------------------------
// 7. Where the application is loaded
//    DRAM is at 0x40000000 on this SoC family as well, and the load address
//    is that DRAM base (the framework-wide one: the ". =" of linker_h616.ld,
//    AWBM_BASE_ADDR in fixed_addr.h and configure.sh's AWBM_LOAD_ADDR have to
//    agree with AWBM_BOARD_LOAD_ADDR; the shim address likewise, 3.2).
//    AWBM_BOARD_DRAM_SIZE_MIN deliberately stays at the 512 MB of the
//    reference board: an X96Q is built with 1 GB DDR3, the H313 is sold with
//    up to 4 GB, the sibling dts of the family has LPDDR3, and h616_spl.c
//    turns a probe result below this floor into a fatal error - a low floor
//    keeps every variant of the family bootable, the SPL detects the real
//    size.
// ---------------------------------------------------------------------------
#ifndef AWBM_BOARD_DRAM_BASE
#define AWBM_BOARD_DRAM_BASE 0x40000000
#endif
#ifndef AWBM_BOARD_DRAM_SIZE_MIN
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#endif
#ifndef AWBM_BOARD_LOAD_ADDR
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#endif
#ifndef AWBM_BOARD_SHIM_ADDR
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000
#endif

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot: the SPL of h616_spl_head.S / h616_spl.c
//     The SD-card layout and the SRAM addresses are the framework-wide
//     values: the H616/H313 BROM is AArch32 at EL3, loads the SPL from SD
//     sector 16 (byte 8 KiB) into SRAM A1 at 0x00020000 and runs it there,
//     and the SPL loads the application from byte 40 KiB and enters it at
//     EL1. Same for the SPL console: the BROM leaves the PH0/PH1 pads in
//     their reset state, so the SPL muxes them itself (h616_spl_sys.c reads
//     the console knobs of section 1).
// ---------------------------------------------------------------------------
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
// sizeof(struct boot_file_head) of u-boot/include/sunxi_image.h.
#ifndef AWBM_BOARD_SPL_HEAD_SIZE
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
#endif
// The sector the BROM reads the head from (8 KiB), and the slot of the
// application image (40 KiB) - the same layout the H3 image uses.
#ifndef AWBM_BOARD_SPL_SD_SECTOR
#define AWBM_BOARD_SPL_SD_SECTOR 16
#endif
#ifndef AWBM_BOARD_APP_SD_BYTE
#define AWBM_BOARD_APP_SD_BYTE 0xa000
#endif
#ifndef AWBM_BOARD_APP_SD_SECTOR
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
#endif
// dram_size of the vendor head, in MiB: 1 GB, what an X96Q is built with.
// Not read by this SoC's BROM; the SPL detects the real size itself.
#ifndef AWBM_BOARD_SPL_DRAM_SIZE_MIB
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
#endif
// The frequency the SPL runs at (u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses; PLL_CPUX is a
// multiple of the 24 MHz oscillator).
#ifndef AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
#endif
// The frequency the SPL switches to before it enters the application, and
// therefore the frequency the application runs at (the framework never
// changes the CPU clock).
//
// The CPU rail of this board is reg_dcdca of the AXP305 (dts: &cpu0
// cpu-supply = <&reg_dcdca>, "vdd-cpu" 0.81-1.16 V), and u-boot's
// x96q_defconfig enables CONFIG_AXP305_POWER without any
// CONFIG_AXP_DCDC*_VOLT: no boot loader sets that rail, and this SPL drives
// no PMIC. The dts's own &cpu_opp_table override - "adjust opp table for the
// h313 a bit so that it still runs stable" - enables 480 MHz and 600 MHz at
// 820 mV, 792 MHz at 860 mV, and 1008 MHz only at 900 mV. Without a driven
// rail the framework cannot assume 900 mV, so it stays at the dts's 600 MHz
// point, the highest frequency the board's own operating-points table
// documents at the 820 mV a rail that nobody programs settles at. A board
// with a measured vdd-cpu of >= 900 mV can raise this to 1008.
#ifndef AWBM_BOARD_APP_CPU_FREQ_MHZ
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
#endif
// 1 = the SPL prints its progress on the console UART of section 1.
#ifndef AWBM_BOARD_SPL_DEBUG
#define AWBM_BOARD_SPL_DEBUG 1
#endif

// ---------------------------------------------------------------------------
// 7c. The DDR3 parameters of the SPL's DRAM bring-up (h616_dram.h, which
//     includes board.h and therefore this file, documents them as board
//     settings).
//     u-boot's x96q_defconfig, with CONFIG_SUNXI_DRAM_H616_DDR3_1333: the
//     same DDR3-1333 timing class as the reference board, at a lower clock
//     (600 MHz, not 720) and with the bit-delay, ODT and training values of
//     this board's DRAM wiring. The H313 of an X96Q is a 1 GB DDR3 part.
//     AWBM_H616_DRAM_ODT_EN and AWBM_H616_DRAM_MAX_SIZE stay at the defaults
//     of h616_dram.h (the defconfig sets no CONFIG_DRAM_ODT_EN either).
// ---------------------------------------------------------------------------
#ifndef AWBM_H616_DRAM_CLK
#define AWBM_H616_DRAM_CLK 600  // DRAM clock in MHz (PLL5 = 2x this)
#endif
#ifndef AWBM_H616_DRAM_DX_ODT
#define AWBM_H616_DRAM_DX_ODT 0x03030303
#endif
#ifndef AWBM_H616_DRAM_DX_DRI
#define AWBM_H616_DRAM_DX_DRI 0x0e0e0e0e
#endif
#ifndef AWBM_H616_DRAM_CA_DRI
#define AWBM_H616_DRAM_CA_DRI 0x1f12
#endif
#ifndef AWBM_H616_DRAM_TPR0
#define AWBM_H616_DRAM_TPR0 0xc0001002
#endif
#ifndef AWBM_H616_DRAM_TPR2
#define AWBM_H616_DRAM_TPR2 0x00000100
#endif
#ifndef AWBM_H616_DRAM_TPR6
#define AWBM_H616_DRAM_TPR6 0x33808080
#endif
#ifndef AWBM_H616_DRAM_TPR10
#define AWBM_H616_DRAM_TPR10 0x002f0107
#endif
#ifndef AWBM_H616_DRAM_TPR11
#define AWBM_H616_DRAM_TPR11 0xddddcccc
#endif
#ifndef AWBM_H616_DRAM_TPR12
#define AWBM_H616_DRAM_TPR12 0xeddc7665
#endif

