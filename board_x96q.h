// ---------------------------------------------------------------------------
// board_x96q.h - board description of the "X96Q" TV box.
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=x96q PLATFORM=h616 ./configure.sh        (or BOARD=board_x96q.h)
//
// and board.h then skips the built-in board of the platform, the OrangePi
// Zero2 of board_opiz2.h, completely. A board file therefore has to describe
// the whole board: every knob whose value a driver reads is defined here,
// section by section, in the order in which board_opiz2.h documents them. The
// rules for a board file, the meaning of each knob and the checklist for a new
// board are in board.h.
//
// A board file contains data only - no code and no #include. The PORTx
// addresses and the AWBM_BOARD_EMAC_PHY_MODE_* constants arrive from board.h,
// which includes this file (and, for C, its ports.h), so this file is also
// usable from the assembly of boot.S and aarch64_shim.S. Every value below is
// a plain "#define": for the knobs it describes, a board file IS the value;
// the "#ifndef" defaults of the mechanism are board.h's fallback section and
// the DRAM words of h616_dram.h, which section 7c below overrides by naming.
//
// The board:  "Shenzhen Amediatech Technology Co., Ltd X96Q TV Box",
//             compatible = "amediatech,x96q", "allwinner,sun50i-h616".
// Its SoC is the Allwinner H313, the BGA package variant of the H616 with a
// reduced pin-out: same die and same manual
// (H616_User_Manual_V1.0_cleaned.txt), and the H616's EMAC1 pads on Port A
// are bonded out while the EMAC0 pads on Port I are not.
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h313-x96q.dts, with the
//     sun50i-h616.dtsi it includes: the pin groups, the PHY, the LEDs, the
//     regulators, the PMIC, the display pipeline
//   u-boot/configs/x96q_defconfig: the DRAM parameters (they differ from the
//     reference board's, which is the main reason this board needs a file of
//     its own)
//   the &cpu_opp_table override of the dts, which carries the comment
//     "adjust opp table for the h313 a bit so that it still runs stable"
//
// Not supported by this framework, so not described: the WiFi module on mmc1
// (XR819/BCM4329, PG18 = WL_REG_ON, PG15 = WL_HOSTWAKE), the AXP305 PMIC on
// r_rsb (address 0x745), the GPU (mali-supply = reg_dcdcc), i2c3 and the IR
// receiver (the dts enables &ir with rc-beelink-gs1, no H616 IR driver
// here). The eMMC on mmc2 is supported (section 3). The LPDDR3 sibling of
// this box (sun50i-h313-x96-q-lpddr3.dts) is a board file of its own.
// ---------------------------------------------------------------------------

#ifndef __BOARD_X96Q_H__
#define __BOARD_X96Q_H__

#define AWBM_BOARD_NAME "X96Q TV box (Allwinner H313)"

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
//    dts:
//      power  = LED_FUNCTION_POWER,  blue, <&pio 7 6 GPIO_ACTIVE_LOW>  (PH6),
//               default-state = "on"
//      status = LED_FUNCTION_STATUS, red,  <&pio 7 7 GPIO_ACTIVE_HIGH> (PH7)
//    The two LEDs of this board are not wired the same way - the power LED
//    is active low, the status LED active high - which is what the two
//    per-LED polarity knobs of board_opiz2.h section 2 are for, and the
//    reason one board-wide polarity knob is not enough. The framework's
//    "status" LED is
//    the red one, its "mmc" activity LED the blue one, which is already lit
//    at power-on (the dts's default-state).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTH
#define AWBM_BOARD_LED_STATUS_PIN 7
#define AWBM_BOARD_LED_MMC_PORT PORTH
#define AWBM_BOARD_LED_MMC_PIN 6
// The power LED is active low, the status LED is not.
#define AWBM_BOARD_LED_ACTIVE_LOW 1
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 0
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 1
#define AWBM_BOARD_HAS_LEDS 1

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
//    PG18 = WL_REG_ON, PG15 = WL_HOSTWAKE).
//
//    &mmc2 is the on-board eMMC (8 bit, Port C, cap-mmc-hw-reset,
//    vmmc-supply = reg_dcdce). The eMMC is soldered down and has no
//    card-detect switch; the driver muxes the Port C pins for SDC2 function 3
//    and runs a 4-bit bus (PC5=CLK, PC6=CMD, PC10=D0, PC13=D1, PC15=D2,
//    PC8=D3), which an 8-bit-wired eMMC also accepts.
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
// What the slot is wired for (documentation; the driver deliberately runs a
// 1-bit bus at 6 MHz, see board_opiz2.h section 3).
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
// eMMC on mmc2 (SMHC2 at 0x04022000), FatFs volume "emmc". The driver
// hardcodes the controller (mmc2) and the Port C pin mux from the platform;
// the board only states that an eMMC is present.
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
//         &i2c3 { status = "okay"; }
//    The rmii_pins group is PA0..PA9 at function select 2 (drive 40 mA). On
//    the H616 these pads are not bonded out but are the internal RMII / MDIO
//    link to the co-packaged AC200 (pinctrl-sun50i-h616.c: PA0..PA12 are the
//    "internal connection to the AC200 part"; H616 manual 6.1: "EMAC1 ...
//    embedded with 100M EPHY", "EMAC1 has no external pins"). mainline's
//    u-boot dts for this board carries the comment "TODO: EMAC1 connected to
//    AC200 PHY", and the Armbian u-boot for it runs the same AC200 I2C
//    power-up as the x96-mate. The EPHY is the AC200's, not an external chip:
//    it presents as a clause-22 PHY (id 0x00441400) at MDIO address 1 - the
//    kernel's ac200 driver programs AC200_EPHY_ADDR(1) - which is why the dts
//    binds it with the generic ethernet-phy-ieee802.3-c22 binding.
//    phy-supply = reg_aldo1 only powers the AC200, and &i2c3 (PA10 / PA11) is
//    the AC200's bus.
//
//    The EPHY starts powered down: the boot loader has to start the AC200's
//    PWM5 reference clock (PA12) and then power the EPHY up over I2C at 0x10.
//    emac_h616.c does this when AWBM_BOARD_EMAC_EPHY_I2C_ADDR is set. The
//    delay taps follow the dts (mainline's dwmac-sun8i.c writes them for
//    every phy-mode, RMII included); the EPHY is reached through the driver's
//    internal-PHY path, no MDIO scan.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_EMAC_INSTANCE 1
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1  // reg = <1> in &mdio1
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 9
#define AWBM_BOARD_EMAC_PIN_MUX 2
// 40 mA of the dts group = level 3 of the Pn_DRV0 fields (section 4 of
// board_opiz2.h for the encoding; u-boot's H616 pinctrl driver does not
// program drive strength at all, so this is left to the board file).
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
//    dts: reg_usb1_vbus is a fixed 5 V regulator whose enabling gpio (PC16)
//    is commented out, and it feeds &usbphy's usb1_vbus-supply: VBUS is not
//    switched by the SoC at all, so AWBM_BOARD_USB_VBUS_ENABLED is 0 and the
//    pin knobs below document what a board with a switch would need.
//    &ehci0..3 and &ohci0..3 are "okay", so the host ports are 1..3; the
//    USB-C socket (dr_mode = "peripheral") is not driven here.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#define AWBM_BOARD_USB_VBUS_PORT 1
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: &de = "okay", &hdmi = "okay" (hvcc-supply = <&reg_bldo1>, the
//    AXP305 rail a boot loader leaves on) and a top-level
//      connector { compatible = "hdmi-connector"; type = "d"; }
//    on &hdmi_out: a full-size HDMI Type-A socket, no panel, no LVDS, no
//    CVBS, no backlight. The pipeline is the same as on the reference board,
//    DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX, and so is the mode: CEA-861
//    1080p60. h616_hdmi_phy_setup() writes the PHY table row for these macros
//    (board_opiz2.h section 6).
//
//    Audio: the dts's &codec has no "allwinner,audio-routing" property, the
//    box has no analog line output - its audio goes out over the HDMI
//    connector - so AWBM_BOARD_HAS_ANALOG_CODEC is 0 and the codec register
//    block of the audio hub stays untouched. That matters on this SoC: no
//    clock gate for the codec block is documented, and touching a gated
//    Allwinner module can stall the bus.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_HDMI 1
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#define AWBM_BOARD_HAS_PANEL 0
#define AWBM_BOARD_HAS_ANALOG_CODEC 0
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
//    DRAM is at 0x40000000 on this SoC family as well, and the load address
//    is that DRAM base; it has to agree with the ". =" of linker_h616.ld,
//    AWBM_BASE_ADDR in fixed_addr.h and configure.sh's AWBM_LOAD_ADDR, as
//    does the shim address.
//    AWBM_BOARD_DRAM_SIZE_MIN deliberately stays at the 512 MB floor: an
//    X96Q is built with 1 GB DDR3, the H313 is sold with up to 4 GB, the
//    sibling dts of the family has LPDDR3, and h616_spl.c turns a probe
//    result below this floor into a fatal error - a low floor keeps every
//    variant bootable (the SPL detects the real size itself, section 7c).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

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
// dram_size of the vendor head, in MiB: 1 GB, what an X96Q is built with.
// Not read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
// Frequency the SPL runs at: u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses.
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// The frequency the SPL switches to before it enters the application, and
// therefore the frequency the application runs at. It is also the ceiling
// sys_set_cpu_multiplier() clamps to (the board.h fallback of
// AWBM_BOARD_CPU_FREQ_MAX_MHZ), which is what a board whose CPU rail no boot
// loader programs can offer.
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
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
// 1 = the SPL prints its progress on the console UART of section 1.
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The DDR3 parameters of the SPL's DRAM bring-up (h616_dram.h, which
//     includes board.h and therefore this file, documents them as board
//     settings). u-boot's x96q_defconfig, with CONFIG_SUNXI_DRAM_H616_DDR3_1333:
//     the same DDR3-1333 timing class as the reference board, at a lower clock
//     (600 MHz) and with the bit-delay, ODT and training words of this board's
//     DRAM wiring. AWBM_H616_DRAM_ODT_EN and AWBM_H616_DRAM_MAX_SIZE stay at
//     the defaults of h616_dram.h - the defconfig sets no CONFIG_DRAM_ODT_EN
//     either.
// ---------------------------------------------------------------------------
#define AWBM_H616_DRAM_CLK 600  // DRAM clock in MHz (PLL5 = 2x this)
#define AWBM_H616_DRAM_DX_ODT 0x03030303
#define AWBM_H616_DRAM_DX_DRI 0x0e0e0e0e
#define AWBM_H616_DRAM_CA_DRI 0x1f12
#define AWBM_H616_DRAM_TPR0 0xc0001002
#define AWBM_H616_DRAM_TPR2 0x00000100
#define AWBM_H616_DRAM_TPR6 0x33808080
#define AWBM_H616_DRAM_TPR10 0x002f0107
#define AWBM_H616_DRAM_TPR11 0xddddcccc
#define AWBM_H616_DRAM_TPR12 0xeddc7665


#endif  // __BOARD_X96Q_H__

