// ---------------------------------------------------------------------------
// board_opiz2w.h - board description of the "OrangePi Zero 2W".
//
// A BOARD file: board.h includes it for "BOARD=opiz2w PLATFORM=h616" and then
// skips the platform's built-in board (board_opiz2.h) completely, so every
// knob whose value a driver reads has to be defined here. The knob meanings
// and the rules for a board file are in board.h.
//
// Data only - no code, no #include: the PORTx addresses and the
// AWBM_BOARD_EMAC_PHY_MODE_* constants arrive from board.h, which includes
// this file, so it is also usable from the assembly of boot.S and
// aarch64_shim.S. Plain "#define" only. Defaults come from board.h's fallback
// section and from h616_dram.h, which section 7c below overrides by naming.
//
// The board: "OrangePi Zero 2W",
//            compatible = "xunlong,orangepi-zero2w", "allwinner,sun50i-h618".
// Its SoC is the Allwinner H618, the package variant of the H616 with WiFi on
// board: same die, same manual (H616_User_Manual_V1.0_cleaned.txt), and its
// devicetree includes the very same sun50i-h616.dtsi, so every H616 pin,
// clock and register fact of the reference board applies unchanged.
//
// LPDDR4 memory: section 7c names AWBM_H616_DRAM_LPDDR4 and all eleven
// AWBM_H616_DRAM_* words, since h616_dram.h provides no LPDDR4 defaults.
//
// Ethernet: the board has none of its own PHY chip - it hangs the SoC's
// built-in 100 MBit EPHY (the AC300 of the H616/H618 package) off EMAC1 in
// RMII mode (manual chapter 6.1: "EMAC1 ... embedded with 100M EPHY", "EMAC1
// has no external pins"), so AWBM_BOARD_HAS_EMAC is 1 and section 4 names the
// AC300 knobs.
//
// Sources of every value in this file:
//   u-boot/dts/upstream/src/arm64/allwinner/sun50i-h618-orangepi-zero2w.dts,
//     with the sun50i-h616.dtsi it includes: the pin groups, the LED, the
//     regulators, the PMIC, the codec routing. That file is mainline's; the
//     linux-6.1.55 of this tree predates every sun50i-h618 board, so the
//     u-boot copy is the source here.
//   armbian_linux_patches/archive/sunxi-6.12 + sunxi-6.18 + sunxi-7.0: the
//     vendor DTS patches "arm64-dts-sun50i-h618-orangepi-zero2w: Add missing
//     nodes" (6.12) and "0302-...-add-emac-sound" (6.18/7.0) add what the
//     mainline dts lacks - the HDMI connector and the DE33/TCON/HDMI TX
//     pipeline, EMAC1 with the AC300 EPHY and the 100m link/activity LEDs,
//     mmc1 with the WiFi pwrseq, the USB 2/3 controllers - and the AC300 PHY
//     driver + stmmac H616-internal PHY support describe how the EPHY is
//     powered up. Those patches are the source for sections 2, 3, 4, 5 and 6.
//   u-boot/configs/orangepi_zero2w_defconfig: the LPDDR4 DRAM parameters
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-cpu-opp.dtsi, for
//     the operating points the dts's &cpu0 inherits
//
// Not supported by this framework, so not described: the WiFi/BT module on
// mmc1 (SDIO is not implemented; section 3 names its knobs anyway), the SPI
// NOR on spi0, the AXP313 PMIC on r_i2c at 0x36, the GPU (mali-supply =
// reg_dcdc1), i2c, the camera / MIPI-DSI FPC connectors and the USB-C socket
// (dr_mode = "peripheral"; only host controllers are driven).
// ---------------------------------------------------------------------------

#ifndef __BOARD_OPIZ2W_H__
#define __BOARD_OPIZ2W_H__

#define AWBM_BOARD_NAME "OrangePi Zero 2W (Allwinner H618)"

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: aliases { serial0 = &uart0; }, chosen { stdout-path =
//    "serial0:115200n8"; }, and &uart0 with the uart0_ph_pins group:
//    PH0 = TX, PH1 = RX, function select 2 - the reference board's console.
//    115200 8N1 from the 24 MHz oscillator (per-port clock mux 0 = osc24M);
//    RX pulled up, nothing is attached at power-on.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_UART_INDEX 0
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

// ---------------------------------------------------------------------------
// 2. LEDs
//    dts (Armbian): led-0 = LED_FUNCTION_STATUS, green, <&pio 2 13> (PC13),
//    trigger "heartbeat"; "100m_link" <&pio 2 15> (PC15) and "100m_act"
//    <&pio 2 16> (PC16), both GPIO_ACTIVE_HIGH, default off - the link and
//    activity indicators of the 100 MBit EPHY of section 4. All three start
//    dark (no default-state).
//    The framework has two logical LEDs, "status" and "mmc" (led.h); neither
//    of the two Ethernet LEDs is an mmc LED, so both logical LEDs point at
//    PC13 and the last writer wins. PC15 / PC16 have no knob and stay dark.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#define AWBM_BOARD_LED_STATUS_PIN 13
#define AWBM_BOARD_LED_MMC_PORT PORTC
#define AWBM_BOARD_LED_MMC_PIN 13  // no mmc LED on this board; see above
#define AWBM_BOARD_LED_ACTIVE_LOW 0  // GPIO_ACTIVE_HIGH: a written 1 lights it
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: &mmc0 { cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW> /* PF6 */;
//                  bus-width = <4>; vmmc-supply = <&reg_dldo1>;
//                  max-frequency = <50000000>; } - the Armbian patch moves
//    the slot supply from the SY8089 rail (reg_vcc3v3, mainline dts) to the
//    AXP313 DLDO1; both are always-on 3.3 V at power-on, so there is nothing
//    to enable either way.
//    and the sdc0 pin group of the kernel's H616 pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2.
//    Same pads as the reference board, card detect on PF6 (the boot loader
//    configures no pull there, so mmc_sunxi.c pulls it up).
//    mmc1 carries the on-board WiFi/BT module (Armbian dts: 4-bit,
//    non-removable, vmmc = reg_vcc3v3, vqmmc = 1.8 V reg_vcc_wifi_io,
//    mmc-pwrseq reset PG18 active low): SDIO is not implemented, but the
//    knobs below document the module and its power pin like the reference
//    board does. No eMMC on this board.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0 at 0x04020000 (manual 5.1)
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#define AWBM_BOARD_SDMMC_CD_ENABLED 1
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
// Wiring only: the driver runs a 1-bit bus at 6 MHz (why: board_opiz2.h
// section 3).
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
// The WiFi/BT module sits on mmc1; its power sequence is the mmc-pwrseq
// reset-gpios PG18, active low (Armbian dts wifi_pwrseq). Not driven - SDIO
// is not implemented.
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#define AWBM_BOARD_WIFI_POWER_PIN 18  // WL_REG_ON via wifi_pwrseq, active low

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC1 and the SoC's built-in 100 MBit EPHY (the AC300)
//    dts (Armbian 6.18/7.0): &emac1 { compatible =
//    "allwinner,sun50i-h616-internal-emac"; pinctrl-0 = <&rmii_pins>;
//    phy-mode = "rmii"; phy-handle = <&ac300_ephy>; phy-supply = <&reg_dldo1>;
//    allwinner,rx-delay-ps = <3100>; allwinner,tx-delay-ps = <700>; };
//    &mdio1 { mdio-mux { internal_mdio: mdio@1 { ac300_ephy:
//    ethernet-phy@0 { compatible = "ethernet-phy-id0044.1400",
//    "allwinner,sun50i-h618-ac300-ephy"; reg = <0>; clocks = <&ccu
//    CLK_EMAC_25M>, <&ac300_pwm_clk>; nvmem-cells = <&ephy_calibration>; };
//    }; }; };  and &sid { ephy-calibration@2c }.
//    The AC300 is the EPHY the manual hangs off EMAC1 ("embedded with 100M
//    EPHY", manual 6.1); it answers clause 22 at MDIO address 0 on EMAC1's
//    internal SMI bus, with its configuration registers at 16 + address, and
//    it starts powered down: the driver's internal-PHY path (emac_h616.c)
//    runs its power-up sequence - reset release, clock gating, bandgap
//    calibration from the SID word at 0x2c, SYS_IO and RMII mode - before
//    the PHY negotiates. The 2 MHz "pwm" clock of the dts (PWM5 output on
//    PA12) is optional for the PHY driver and is not generated here; the
//    PHY's supply is the AXP313 DLDO1, an always-on 3.3 V rail.
//    The rmii_pins group muxes PA0..PA9 (function 2, 40 mA) as the dts does,
//    although EMAC1 has no external pins per the manual - the group is kept
//    because the dts names it and nothing else on the board uses those pads.
//    PHY address 0 and the id 0x00441400 come from the dts / the AC300
//    driver; the 100m_link / 100m_act LEDs of section 2 belong to this PHY.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_EMAC 1
#define AWBM_BOARD_EMAC_INSTANCE 1  // EMAC1 at 0x05030000, SYS_CFG 0x34
#define AWBM_BOARD_EMAC_PHY_ADDRESS 0  // ac300_ephy: ethernet-phy@0
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 9
#define AWBM_BOARD_EMAC_PIN_MUX 2  // "emac1" on PA0..PA9
#define AWBM_BOARD_EMAC_PIN_DRIVE 3  // drive-strength = <40> in the dts group
// The dts's allwinner,{tx,rx}-delay-ps pair (700 / 3100 ps): the tap chains
// sit in the RGMII clock path and do nothing at RMII's 25 MHz, but the dts
// names them and mainline's dwmac-sun8i.c writes them for every mode.
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0  // RTL8211F/FS addressing; unused here
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
// The internal EPHY needs no 25 MHz reference output pin (the PHY hangs off
// EMAC1's internal SMI, not off a pad); the CCU's EPHY_25M clock the driver
// enables in emac_enable_clocks() feeds it. The reference pin is named for
// documentation only, as on the X96Q.
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 0
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_REF_CLK_PIN 10
// The AC300 runs from the 24 MHz reference (its driver selects
// EPHY_CLK_SEL_24M, and mainline forces the syscon CLK_SEL bit for an
// internal PHY).
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
// 1 = the board's PHY is the SoC's built-in 100 MBit EPHY: no PHY chip sits
// on any bus, the driver takes the internal-PHY path of emac_h616.c instead
// of scanning MDIO for a stranger.
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 1
// SYS_CFG bit 27 XMII_SEL: 0 = the SoC's internal SMI, which is how the
// AC300 is reached.
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
// No MAC address is programmed into this board's SID. Six bytes give a board an
// address of its own (even first byte = unicast, stored big-endian mac[0] first).
#define AWBM_BOARD_EMAC_FORCE_MAC0 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC1 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC2 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC3 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC4 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC5 (-1)
// Network defaults for an application without DHCP.
#define AWBM_BOARD_NETWORK_USE_DHCP 1
#define AWBM_BOARD_IP_ADDRESS0 192
#define AWBM_BOARD_IP_ADDRESS1 168
#define AWBM_BOARD_IP_ADDRESS2 1
#define AWBM_BOARD_IP_ADDRESS3 100

// ---------------------------------------------------------------------------
// 5. USB host ports
//    dts: &usbphy { usb1_vbus-supply = <&reg_vcc5v>; }, and reg_vcc5v is the
//    board's fixed 5 V taken straight from the USB-C socket: VBUS is not
//    switched by the SoC at all, so AWBM_BOARD_USB_VBUS_ENABLED is 0.
//    The Armbian dts puts &ehci1..3 and &ohci1..3 "okay" (only &ehci0 /
//    &ohci0, the USB-C socket in device mode, stay disabled): port 1 is the
//    board's USB-A socket, ports 2 and 3 are D+/D- on the FPC connector and
//    need the expansion board, their VBUS is not switched at all - the same
//    arrangement as the reference board's header ports.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#define AWBM_BOARD_USB_VBUS_PORT 1
// No VBUS switch on this board, so these knobs are never read (VBUS_ENABLED
// is 0) and name no real wiring: PC16 is the 100m_act LED of section 2, not
// a VBUS control.
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts (Armbian): connector { compatible = "hdmi-connector"; type = "d"; }
//    on &hdmi_out, and the pipeline behind it brought up: &de (display
//    engine, pipeline = mixer0), mixer0 / display_clocks (DE33 block at
//    0x01000000), tcon_top (0x06510000), tcon_tv (0x06515000), &hdmi
//    (0x06000000, hvcc-supply = <&reg_aldo1>, the AXP313 ALDO1 rail the
//    boot loader leaves on) and hdmi_phy (0x06010000). The only sink of
//    DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX is the full-size HDMI Type-A
//    socket: AWBM_BOARD_HAS_HDMI is 1, no panel, no CVBS.
//    startup.c still calls display_init() unconditionally; with the HDMI up,
//    HSTIMER0's vblank drives the system tick.
//    Audio: dts &codec { allwinner,audio-routing = "Line Out", "LINEOUT" },
//    the 3.5 mm output on the codec's LINEOUT pins: HAS_ANALOG_CODEC is 1.
//    The Armbian sound patches wire the audio hub's HDMI output to the HDMI
//    TX's I2S input (ahub1_mach, soundcard-mach "HDMI"), so the connector
//    carries audio too: HAS_HDMI_AUDIO is 1.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_HDMI 1
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#define AWBM_BOARD_HAS_PANEL 0
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
// The 6.12 Armbian dts enabled &ir (ir_rx_pin, PH10); the 6.18/7.0 ones do
// not, and the framework has no H616 IR driver, so the knob stays 0.
#define AWBM_BOARD_HAS_IR 0
//
// CEA-861 1080p60, the reference board's mode: 1920x1080 at a 148.5 MHz TMDS
// clock, htotal = 1920+88+44+148 = 2200, vtotal = 1080+4+5+36 = 1125,
// 148.5e6/(2200*1125) = 60 Hz, HSYNC and VSYNC active low. h616_hdmi_phy_setup()
// writes the sun50i_h616 table row for this pixel clock (board_opiz2.h s6).
#define AWBM_BOARD_DISPLAY_PIXCLK_HZ 148500000  // TMDS clock, 1080p60
#define AWBM_BOARD_DISPLAY_HACTIVE 1920
#define AWBM_BOARD_DISPLAY_HFRONT_PORCH 88
#define AWBM_BOARD_DISPLAY_HSYNC 44
#define AWBM_BOARD_DISPLAY_HBACK_PORCH 148
#define AWBM_BOARD_DISPLAY_VACTIVE 1080
#define AWBM_BOARD_DISPLAY_VFRONT_PORCH 4
#define AWBM_BOARD_DISPLAY_VSYNC 5
#define AWBM_BOARD_DISPLAY_VBACK_PORCH 36
#define AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW 1

// ---------------------------------------------------------------------------
// 7. Where the application is loaded
//    DRAM is at 0x40000000 on this SoC family as well, and the load address is
//    that DRAM base; it has to agree with the ". =" of linker_h616.ld,
//    AWBM_BASE_ADDR in fixed_addr.h and configure.sh's AWBM_LOAD_ADDR, as does
//    the shim address.
//    AWBM_BOARD_DRAM_SIZE_MIN stays at the 512 MB floor: a Zero 2W is sold with
//    1 GB and with 2 GB LPDDR4, and h616_spl.c turns a probe result below this
//    floor into a fatal error, so a low floor keeps every variant bootable (the
//    SPL detects the real size itself, 7c).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot: the SPL of h616_spl_head.S / h616_spl.c
//     Framework-wide values: the H616/H618 BROM (AArch32 at EL3) loads the SPL
//     from SD sector 16 (byte 8 KiB) into SRAM A1 at 0x00020000 and runs it
//     there; the SPL loads the application from byte 40 KiB and enters it at
//     EL1. The BROM leaves the PH0/PH1 pads at their reset state, so the SPL
//     muxes the console itself (h616_spl_sys.c reads section 1's knobs).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00020000
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000  // 32 KiB SRAM A1
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
// sizeof(struct boot_file_head) of u-boot/include/sunxi_image.h.
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
// The sector the BROM reads the head from (8 KiB), and the slot of the
// application image (40 KiB) - the same layout the H3 image uses.
#define AWBM_BOARD_SPL_SD_SECTOR 16
#define AWBM_BOARD_APP_SD_BYTE 0xa000
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
// dram_size of the vendor head, in MiB: 1 GB, the common Zero 2W population.
// Not read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
// The frequency the SPL runs at (u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses; PLL_CPUX is a
// multiple of the 24 MHz oscillator).
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// Frequency the SPL switches to before it enters the application, hence the
// frequency the application runs at, and the ceiling sys_set_cpu_multiplier()
// clamps to (board.h's fallback of AWBM_BOARD_CPU_FREQ_MAX_MHZ).
// The CPU rail is reg_dcdc2 of the AXP313 ("vdd-cpu", 0.81-1.10 V,
// regulator-always-on). u-boot's orangepi_zero2w_defconfig enables
// CONFIG_AXP313_POWER without any CONFIG_AXP_DCDC*_VOLT and this SPL drives no
// PMIC, so nothing sets that rail: the frequency has to be one its power-up
// setting supports. The &cpu_opp_table the dts inherits from
// sun50i-h616-cpu-opp.dtsi gives 480/600 MHz at 820 mV, 792 MHz at 860 mV and
// 1008 MHz only at 900 mV, so the framework stays at 600 MHz - the highest
// point documented for the 820 mV an unprogrammed rail settles at. A board
// with a measured vdd-cpu of >= 900 mV can raise this to 1008.
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
// 1 = the SPL prints its progress on the console UART of section 1.
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The DRAM parameters of the SPL's DRAM bring-up (documented in
//     h616_dram.h, which includes board.h and therefore this file).
//     From u-boot's orangepi_zero2w_defconfig with CONFIG_SUNXI_DRAM_H616_LPDDR4
//     and CONFIG_DRAM_CLK=792: PLL5 at 1584 MHz driving an LPDDR4-2133 part,
//     the timing set u-boot's dram_timings/h616_lpddr4_2133.c. This board names
//     the type knob and every one of the eleven words because h616_dram.h has
//     no LPDDR4 defaults: TPR0/TPR2 = 0 is a legal LPDDR4 value that an
//     "#ifndef" cannot tell apart from a forgotten knob. CONFIG_DRAM_ODT_EN is
//     no Kconfig entry of that configuration; CONFIG_DRAM_SUNXI_ODT_EN is the
//     word that reaches the PHY (SUNXI_DRAM_H616_LPDDR4 selects
//     SUNXI_DRAM_LPDDR4_TRAINING, which is why every word has a value).
//     TPR10 = 0x402f6663: bit 30 (the LPDDR4 alternate field encoding of the
//     PHY delay registers), bit 21 (read calibration), bit 19 and bits
//     18/17/16 (the CA and the two DX bit-delay sets, plus the vendor bit 19
//     next to them); it enables neither write leveling - this IP has no LPDDR4
//     write-leveling mode register - nor the read/write training, which is what
//     the vendor boot0 of this board runs.
// ---------------------------------------------------------------------------
#define AWBM_H616_DRAM_LPDDR4 1
#define AWBM_H616_DRAM_CLK 792  // DRAM clock in MHz (PLL5 = 2x this)
#define AWBM_H616_DRAM_DX_ODT 0x07070707
#define AWBM_H616_DRAM_DX_DRI 0x0e0e0e0e
#define AWBM_H616_DRAM_CA_DRI 0x0e0e
#define AWBM_H616_DRAM_ODT_EN 0xaaaaeeee
#define AWBM_H616_DRAM_TPR0 0x0
#define AWBM_H616_DRAM_TPR2 0x0
// bits 28:24 of TPR6 are the DQ read gate byte of the LPDDR4 path
#define AWBM_H616_DRAM_TPR6 0x48808080
#define AWBM_H616_DRAM_TPR10 0x402f6663
#define AWBM_H616_DRAM_TPR11 0x26262524
#define AWBM_H616_DRAM_TPR12 0x100f100f


#endif  // __BOARD_OPIZ2W_H__
