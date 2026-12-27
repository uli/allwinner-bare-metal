// ---------------------------------------------------------------------------
// board_x96-mate.h - board description of the "X96 Mate" TV box.
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=x96-mate PLATFORM=h616 ./configure.sh   (or BOARD=board_x96-mate.h)
//
// and board.h then skips the built-in board of the platform, the OrangePi
// Zero2 of board_opiz2.h, completely. A board file has to describe the whole
// board: every knob whose value a driver reads is defined here. board_opiz2.h
// and board_x96q.h document every knob in full; this file names the values and
// comments the board's specifics.
//
// The board:  "hechuang,x96-mate", "allwinner,sun50i-h616".
// Its SoC is the Allwinner H616, 4x Cortex-A53, with DDR3 memory and an AXP305
// PMIC on the RSB bus.
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-x96-mate.dts, with
//     the sun50i-h616.dtsi it includes: the pin groups, the PHY, the LED, the
//     regulators, the PMIC, the display pipeline
//   u-boot/configs/x96_mate_defconfig: the DRAM parameters (they differ from
//     the reference board's, which is the main reason this board needs a file
//     of its own)
//   H616_User_Manual_V1.0_cleaned.txt: the SoC side of every knob
//
// Not supported by this framework, so not described: the WiFi module on mmc1
// (XR819/BCM4329, PG18 = WL_REG_ON, PG15 = WL_HOSTWAKE), the AXP305 PMIC on
// r_rsb (address 0x745), the GPU (mali-supply = reg_dcdcc), i2c3, the
// Bluetooth on uart1, the IR receiver
// (the dts enables &ir with rc-beelink-gs1, no H616 IR driver here) and the
// openvfd front-panel display on PH11/PH12. The eMMC on mmc2 is supported
// (section 3).
// ---------------------------------------------------------------------------

#ifndef __BOARD_X96_MATE_H__
#define __BOARD_X96_MATE_H__

#define AWBM_BOARD_NAME "X96 Mate TV box (Allwinner H616)"

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: aliases { serial0 = &uart0; }, chosen { stdout-path =
//    "serial0:115200n8"; }, and the H616 dtsi's &uart0 uses the uart0_ph_pins
//    group: PH0 = TX, PH1 = RX, function select 2. Identical to the reference
//    board's; derived from the 24 MHz oscillator, RX pulled up because nothing
//    is attached at power-on.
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
//    dts: led-0 = LED_FUNCTION_POWER, red, <&pio 2 12 GPIO_ACTIVE_HIGH> (PC12),
//    default-state = "on". A single LED: both the logical "status" and "mmc"
//    LEDs map to that pin (board_opiz2.h section 2), active high.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#define AWBM_BOARD_LED_STATUS_PIN 12
#define AWBM_BOARD_LED_MMC_PORT PORTC
#define AWBM_BOARD_LED_MMC_PIN 12
#define AWBM_BOARD_LED_ACTIVE_LOW 0
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 0
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 0
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: &mmc0 { broken-cd; bus-width = <4>; vmmc-supply = <&reg_dcdce>; } -
//    the cd-gpios (PF6) are commented out and broken-cd is set, so there is no
//    card-detect switch and sd_card_present() reports "card in" unconditionally
//    (the same choice as board_x96q_lpddr3.h / board_opiz3.h). The PF0..PF5
//    wiring and function select 2 are the reference board's (PF0 = D1, PF1 =
//    D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2).
//
//    &mmc1 is the WiFi module (XR819, PG18 = WL_REG_ON).
//
//    &mmc2 is the on-board eMMC (8 bit, Port C). The driver muxes the Port C
//    pins for SDC2 function 3 and runs a 4-bit bus (PC5=CLK, PC6=CMD,
//    PC10=D0, PC13=D1, PC15=D2, PC8=D3), which an 8-bit-wired eMMC also
//    accepts.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0 at 0x04020000 (manual 5.1)
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#define AWBM_BOARD_SDMMC_CD_ENABLED 0  // dts: broken-cd, no CD switch
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
// What the slot is wired for (documentation; the driver deliberately runs a
// 1-bit bus at 6 MHz, see board_opiz2.h section 3).
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
// eMMC on mmc2 (SMHC2 at 0x04022000), FatFs volume "emmc". The driver
// hardcodes the controller (mmc2) and the Port C pin mux from the platform;
// the board only states that an eMMC is present. An 8-bit bus would put D7 on
// PC16, which is this board's USB VBUS pad, so the driver runs the 4-bit bus
// (D0..D3 on PC10/PC13/PC15/PC8), which avoids it.
#define AWBM_BOARD_HAS_EMMC 1
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#define AWBM_BOARD_WIFI_POWER_PIN 18  // WL_REG_ON, active high

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC1 with the X-Powers AC200's internal 100 MBit EPHY
//    dts: aliases { ethernet0 = &emac1; }
//         &emac1 { pinctrl-0 = <&rmii_pins>; phy-mode = "rmii";
//                  phy-handle = <&rmii_phy>; phy-supply = <&reg_aldo1>;
//                  allwinner,rx-delay-ps = <3100>;
//                  allwinner,tx-delay-ps = <700>; }
//         &mdio1 { rmii_phy: ethernet-phy@1 { reg = <1>; }; }
//    The rmii_pins group is PA0..PA9 at function select 2 (drive 40 mA); on
//    the H616 these pads are not bonded out but are the internal RMII / MDIO
//    link to the co-packaged AC200 (pinctrl-sun50i-h616.c: PA0..PA12 are the
//    "internal connection to the AC200 part"). The EPHY is the AC200's, not an
//    external chip: it presents as a clause-22 PHY (id 0x00441400) at MDIO
//    address 1, which is why the dts binds it with the generic
//    ethernet-phy-ieee802.3-c22 binding. phy-supply = reg_aldo1 only powers
//    the AC200.
//
//    The EPHY starts powered down: the boot loader has to start the AC200's
//    PWM5 reference clock (PA12) and then power the EPHY up over I2C at 0x10
//    (PA10 / PA11 = i2c3). emac_h616.c does this when
//    AWBM_BOARD_EMAC_EPHY_I2C_ADDR is set. The delay taps follow the dts
//    (mainline's dwmac-sun8i.c writes them for every phy-mode); the EPHY is
//    reached through the driver's internal-PHY path, no MDIO scan.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_EMAC_INSTANCE 1
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1  // reg = <1> in &mdio1
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 9
#define AWBM_BOARD_EMAC_PIN_MUX 2
// 40 mA of the dts group = level 3 of the Pn_DRV0 fields (board_opiz2.h
// section 4 for the encoding).
#define AWBM_BOARD_EMAC_PIN_DRIVE 3
// The AC200's EPHY generates its own reference clock; the SoC supplies none,
// so no reference-clock output pin is muxed. (PA10 is the AC200's I2C3 SCK,
// not a MAC reference-clock output.) The two REF_CLK pins are unused because
// SUPPLY_25MHZ is 0.
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 0
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_REF_CLK_PIN 10
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 0
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7  // allwinner,tx-delay-ps = <700>
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31 // allwinner,rx-delay-ps = <3100>
// -1 = the PHY's RGMII delay cells follow AWBM_BOARD_EMAC_PHY_MODE: for RMII
// that means "off", which is all this link can mean.
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
// The dts binds the PHY with the generic "ethernet-phy-ieee802.3-c22"
// binding, so the PHY chip is not identified; an RMII link has no delay cells
// to program, so the addressing choice is harmless.
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
// The PHY is the co-packaged AC200's EPHY: take the driver's internal-PHY
// path (no MDIO scan) and power the EPHY up over I2C (EMAC_EPHY_I2C_ADDR).
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 1
// The AC200 that hosts the EPHY sits at this I2C address on TWI3 (the kernel's
// ac200 MFD is mfd@10). A nonzero address selects the AC200's I2C power-up in
// emac_h616.c; 0 would select the MDIO power-up of the H616's on-die AC300.
#define AWBM_BOARD_EMAC_EPHY_I2C_ADDR 0x10
// SYS_CFG bit 27 XMII_SEL: 0 = the SoC's internal SMI/MII routing, which is
// what mainline leaves it at for both instances.
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
// No MAC address in this board family's SID, so -1 keeps the address the
// driver derives from the SoC id; six bytes would give the board one.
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
//    dts: reg_usb1_vbus is a fixed 5 V regulator whose enabling gpio (PC16) is
//    commented out, and it feeds &usbphy's usb1_vbus-supply: VBUS is not
//    switched by the SoC at all, so AWBM_BOARD_USB_VBUS_ENABLED is 0 and the
//    pin knobs below document what a board with a switch would need.
//    &ehci0..3 and &ohci0..3 are "okay", so the host ports are 1..3; the USB-C
//    socket (dr_mode = "peripheral") is not driven here.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#define AWBM_BOARD_USB_VBUS_PORT 1
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: &de = "okay", &hdmi = "okay" (hvcc-supply = <&reg_bldo1>, the AXP305
//    rail a boot loader leaves on) and a top-level
//      connector { compatible = "hdmi-connector"; type = "d"; }
//    on &hdmi_out: a full-size HDMI Type-A socket, no panel, no LVDS, no CVBS,
//    no backlight. The pipeline is the same as on the reference board, DE33 ->
//    TCON TOP -> TCON-TV0 -> HDMI TX, and so is the mode: CEA-861 1080p60.
//    h616_hdmi_phy_setup() writes the PHY table row for these macros.
//
//    Audio: the dts's &codec has allwinner,audio-routing = "Line Out",
//    "LINEOUT" - the box has an analog line out - so AWBM_BOARD_HAS_ANALOG_CODEC
//    is 1 and the audio hub drives the codec (as on board_x96q_lpddr3.h).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_HDMI 1
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#define AWBM_BOARD_HAS_PANEL 0
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
#define AWBM_BOARD_HAS_IR 0
//
// CEA-861 1080p60: 1920x1080 at a 148.5 MHz TMDS clock, htotal =
// 1920+88+44+148 = 2200, vtotal = 1080+4+5+36 = 1125, 148.5e6/(2200*1125) =
// 60 Hz, HSYNC and VSYNC active low.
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
//    DRAM is at 0x40000000 on this SoC family, and the load address is that
//    DRAM base; it has to agree with the ". =" of linker_h616.ld, AWBM_BASE_ADDR
//    in fixed_addr.h and configure.sh's AWBM_LOAD_ADDR, as does the shim
//    address.
//    AWBM_BOARD_DRAM_SIZE_MIN deliberately stays at the 512 MB floor: an X96
//    Mate is sold with 1 GB to 4 GB, and h616_spl.c turns a probe result below
//    this floor into a fatal error - a low floor keeps every variant bootable
//    (the SPL detects the real size itself, section 7c).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot: the SPL of h616_spl_head.S / h616_spl.c
//     The SD-card layout and the SRAM addresses are the framework-wide values
//     (board_opiz2.h section 7b): the H616 BROM is AArch32 at EL3, loads the
//     SPL from SD sector 16 (byte 8 KiB) into SRAM A1 at 0x00020000 and runs it
//     there, and the SPL loads the application from byte 40 KiB and enters it
//     at EL1.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00020000
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000  // 32 KiB SRAM A1
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
// sizeof(struct boot_file_head) of u-boot/include/sunxi_image.h.
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
// Sector the BROM reads the head from (8 KiB), and slot of the application
// image (40 KiB).
#define AWBM_BOARD_SPL_SD_SECTOR 16
#define AWBM_BOARD_APP_SD_BYTE 0xa000
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
// dram_size of the vendor head, in MiB: 1 GB, a common X96 Mate population.
// Not read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
// Frequency the SPL runs at: u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses.
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// The frequency the SPL switches to before it enters the application, and
// therefore the frequency the application runs at. It is also the ceiling
// sys_set_cpu_multiplier() clamps to (the board.h fallback of
// AWBM_BOARD_CPU_FREQ_MAX_MHZ).
//
// The CPU rail of this board is reg_dcdca of the AXP305 (dts: &cpu0
// cpu-supply = <&reg_dcdca>, "vdd-cpu" 0.81-1.16 V, regulator-always-on), and
// u-boot's x96_mate_defconfig enables CONFIG_AXP305_POWER without any
// CONFIG_AXP_DCDC*_VOLT: no boot loader sets that rail, and this SPL drives no
// PMIC. The sun50i-h616-cpu-opp.dtsi table this board inherits gives 480/600
// MHz at 820 mV, 792 MHz at 860 mV and 1008 MHz only at 900 mV, so the
// framework stays at 600 MHz - the highest point documented for the 820 mV an
// unprogrammed rail settles at (the convention of board_x96q.h,
// board_opiz2w.h and board_opiz3.h). u-boot's own SPL raises the clock to
// CONFIG_SYS_CLK_FREQ = 1008 MHz on this same rail; a board with a measured
// vdd-cpu of >= 900 mV can raise this knob to 1008 to match.
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
// 1 = the SPL prints its progress on the console UART of section 1.
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The DDR3 parameters of the SPL's DRAM bring-up (h616_dram.h, which
//     includes board.h and therefore this file, documents them as board
//     settings). u-boot's x96_mate_defconfig, with CONFIG_SUNXI_DRAM_H616_DDR3_1333:
//     the same DDR3-1333 timing class as the reference board, at the H616's
//     default DRAM clock (CONFIG_DRAM_CLK = 720, which h616_dram.h already
//     defaults to), with the bit-delay, ODT and training words of this board's
//     DRAM wiring. TPR10 = 0x2f0007 enables CA bit delay, DX bit delay 0/1 and
//     read calibration, and sets no write-leveling / read / write training bit
//     and no alt field encoding. AWBM_H616_DRAM_ODT_EN and
//     AWBM_H616_DRAM_MAX_SIZE stay at the defaults of h616_dram.h - the
//     defconfig sets no CONFIG_DRAM_SUNXI_ODT_EN / TPR2 either.
// ---------------------------------------------------------------------------
#define AWBM_H616_DRAM_CLK 720  // DRAM clock in MHz (PLL5 = 2x this)
#define AWBM_H616_DRAM_DX_ODT 0x03030303
#define AWBM_H616_DRAM_DX_DRI 0x0e0e0e0e
#define AWBM_H616_DRAM_CA_DRI 0x1c12
#define AWBM_H616_DRAM_TPR0 0xc0000c05
#define AWBM_H616_DRAM_TPR2 0x0
#define AWBM_H616_DRAM_TPR6 0x33808080
#define AWBM_H616_DRAM_TPR10 0x2f0007
#define AWBM_H616_DRAM_TPR11 0xffffdddd
#define AWBM_H616_DRAM_TPR12 0xfedf7557


#endif  // __BOARD_X96_MATE_H__
