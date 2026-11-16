// ---------------------------------------------------------------------------
// board_opiz3.h - board description of the "OrangePi Zero 3".
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=opiz3 PLATFORM=h616 ./configure.sh       (or BOARD=board_opiz3.h)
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
// The board: "OrangePi Zero3",
//            compatible = "xunlong,orangepi-zero3", "allwinner,sun50i-h616".
// Its SoC is the Allwinner H618 (the package variant of the H616 with WiFi on
// board: same die, same manual, and its devicetree includes the very same
// sun50i-h616.dtsi, so every H616 pin, clock and register fact of the
// reference board applies unchanged).
//
// Of the two "Zero" boards of this family this is the one that is wired like
// the reference board: EMAC0 on RGMII behind a PHY at MDIO address 1, an
// HDMI-A connector, two LEDs on PC12/PC13. What it differs in: LPDDR4 memory
// (section 7c), a Motorcomm PHY instead of the Realtek one (section 4), a card
// slot without a card-detect switch (section 3), a VBUS switch (section 5) and
// no analog codec output at all (section 6).
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h618-orangepi-zero3.dts,
//     with the sun50i-h616.dtsi it includes: the pin groups, the PHY, the
//     LEDs, the connector, the regulators, the PMIC
//   u-boot/configs/orangepi_zero3_defconfig: the LPDDR4 DRAM parameters, and
//     CONFIG_SUN8I_EMAC + CONFIG_PHY_MOTORCOMM, which name the driver pair
//     u-boot runs this board's link with
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-cpu-opp.dtsi, for
//     the operating points the dts's &cpu0 inherits
//
// Not supported by this framework, and therefore not described here: the
// WiFi/BT module on mmc1 and uart1 (SDIO and Bluetooth are not implemented;
// the module is on always-on regulators, its shutdown / wakeup lines PL4..PL6
// are the r_pio pins of the dts's bluetooth node), the SPI NOR on spi0, the
// AXP313a PMIC on r_i2c at 0x36, the GPU (mali-supply = reg_dcdc1), the IR
// receiver (the dts enables &ir with rc-beelink-gs1 and this framework has no
// H616 IR driver), and the USB-C socket (dr_mode = "peripheral"; this
// framework drives host controllers only).
// ---------------------------------------------------------------------------

#ifndef __BOARD_OPIZ3_H__
#define __BOARD_OPIZ3_H__

#define AWBM_BOARD_NAME "OrangePi Zero 3 (Allwinner H618)"

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: aliases { serial0 = &uart0; }, chosen { stdout-path =
//    "serial0:115200n8"; }, and &uart0 with the uart0_ph_pins group:
//    PH0 = TX, PH1 = RX, function select 2.
//    Pad-for-pad every other H616 board of this tree: 115200 8N1, derived
//    from the 24 MHz oscillator (the per-port UART clock mux 0 = osc24M,
//    manual 9.2), RX pulled up because nothing is attached at power-on. The
//    console is on the 40-pin header.
//    &uart1 (uart1_pins + uart1_rts_cts_pins, uart-has-rtscts) is the
//    Bluetooth UART of the WiFi/BT module, not a console.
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
//      led-red   = LED_FUNCTION_DISK_ACTIVITY, <&pio 2 12 GPIO_ACTIVE_HIGH>
//        (PC12), linux,default-trigger = "mmc0"      -> the framework's "mmc"
//                                                       activity LED
//      led-green = LED_FUNCTION_STATUS,        <&pio 2 13 GPIO_ACTIVE_HIGH>
//        (PC13), linux,default-trigger = "heartbeat" -> the framework's
//                                                       "status" LED
//    Both LEDs are on the same two pins and with the same polarity as the
//    reference board, so this section is its shape: the status LED is what
//    startup.c lights early, the mmc LED is left to an application
//    (led_mmc() / led_mmc_toggle()).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#define AWBM_BOARD_LED_STATUS_PIN 13
#define AWBM_BOARD_LED_MMC_PORT PORTC
#define AWBM_BOARD_LED_MMC_PIN 12
#define AWBM_BOARD_LED_ACTIVE_LOW 0  // both LEDs are GPIO_ACTIVE_HIGH
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: &mmc0 { vmmc-supply = <&reg_dldo1>; broken-cd; bus-width = <4>; }
//    and the sdc0 pin group of the kernel's H616 pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2 -
//    the data, command and clock pads of the reference board's slot.
//    What differs is the card detect: the dts says "broken-cd", i.e. the slot
//    has no detect switch wired at all (its PF6 pad is free for the header),
//    so AWBM_BOARD_SDMMC_CD_ENABLED is 0 and fatfs/mmc_sunxi.c's
//    sd_card_present() reports "card in" unconditionally, which is what the
//    kernel does for a broken-cd slot. The CD pin knobs below keep naming
//    PF6, the pad a slot with a switch has its detect on.
//
//    &mmc1 is the WiFi/BT module (SDIO, bus-width 4, non-removable,
//    mmc-ddr-1_8v, vmmc = the always-on reg_vcc33_wifi, vqmmc = the always-on
//    1.8 V reg_vcc_wifi_io) - not driven, SDIO is not implemented (14). Its
//    module power is a fixed always-on regulator, not a GPIO, so the
//    AWBM_BOARD_WIFI_POWER_* knobs of the reference board have no value to
//    state here and stay out of the file.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CONTROLLER 0  // SMHC0 at 0x04020000 (manual 5.1)
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#define AWBM_BOARD_SDMMC_CD_ENABLED 0  // dts: broken-cd, no detect switch
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
// What the slot is wired for (documentation; the driver deliberately runs a
// 1-bit bus at 6 MHz, see board_opiz2.h section 3).
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1  // the WiFi module's SDIO slot

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC0 with an external gigabit PHY on RGMII
//    dts: aliases { ethernet0 = &emac0; }
//         &emac0 { pinctrl-0 = <&ext_rgmii_pins>; phy-mode = "rgmii";
//                  phy-handle = <&ext_rgmii_phy>;
//                  phy-supply = <&reg_dldo1>;
//                  allwinner,rx-delay-ps = <1800>;
//                  allwinner,tx-delay-ps = <700>; }
//         &mdio0 { ext_rgmii_phy: ethernet-phy@1 { reg = <1>;
//                            motorcomm,clk-out-frequency-hz = <125000000>; }; }
//    The ext_rgmii_pins group of the H616 dtsi is PI0..PI5, PI7..PI16 at
//    function select 2 with drive-strength 40 mA: the RGMII signals, the
//    MDIO pair (PI14 MDIO / PI15 MDC) and PI16 = EMAC0_EPHY_CLK, the SoC's
//    reference output to the PHY - exactly the pads the reference board uses,
//    and the same reference-clock wiring (the CCU derives that output from
//    the 24 MHz oscillator, which is why the syscon CLK_SEL bit says
//    "24 MHz"). PI6 carries no signal of this link and is in no dts group,
//    so the pin range below stops at PI15 and the driver muxes PI16
//    separately through AWBM_BOARD_EMAC_REF_CLK_PIN (as on the reference
//    board, whose dts group is this same one).
//
//    The link is the reference board's in topology and in who adds the RGMII
//    clock delay - "phy-mode = rgmii" means the MAC adds both delays with its
//    tap chains, so the taps are the dts's values divided by 100 ps:
//    TX 700 ps -> 7 (3-bit field), RX 1800 ps -> 18 (5-bit field). The RX
//    tap is the one value that differs from the Zero2's 31 here.
//
//    The PHY chip is where the boards part: the reference board has a Realtek
//    RTL8211FS, this board a Motorcomm part - u-boot binds it with
//    CONFIG_PHY_MOTORCOMM (drivers/net/phy/motorcomm.c; the family's
//    PHY_ID_YT8531S is 0x4f51e91a, so PHYID1 reads 0x4f51, not the Realtek
//    0x001c). The consequence for this framework's driver is limited and
//    documented at its site in emac_h616.c: phy_set_rgmii_delays() returns
//    without touching the PHY unless PHYID1 is 0x001c, so the PHY's own delay
//    cells stay at their reset defaults. That is the right state for this
//    link, because the mode asks for the cells OFF: motorcomm.c's comment on
//    YT8531_CHIP_CONFIG_REG (extended register 0xa001) bit 8, the 1.9 ns RX
//    clock delay, reads "1b0 disable ... *default*", and u-boot's
//    ytphy_rgmii_clk_delay_config() for PHY_INTERFACE_MODE_RGMII clears
//    exactly that bit and the RX / GE-TX delay fields of
//    YT8531_RGMII_CONFIG1_REG (0xa003). The MAC's taps carry the link, as the
//    dts says. A board that needs the PHY side programmed has to teach
//    emac_h616.c the Motorcomm extended-register addressing (0xa001 bit 8,
//    0xa003 bits 13:10 RX / 3:0 GE-TX); AWBM_BOARD_EMAC_PHY_DELAY_REGS is the
//    knob that selects the chip family, and it only offers the Realtek
//    variants today.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_EMAC 1
#define AWBM_BOARD_EMAC_INSTANCE 0  // EMAC0 at 0x05020000, the pads on Port I
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1  // reg = <1> in &mdio0
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RGMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 15
#define AWBM_BOARD_EMAC_PIN_MUX 2  // "emac0" on PI0..PI16
// 40 mA of the dts group = level 3 of the Pn_DRV0 fields (the encoding is in
// section 4 of board_opiz2.h; u-boot's H616 pinctrl driver does not program
// drive strength at all, so the value is the board file's to state).
#define AWBM_BOARD_EMAC_PIN_DRIVE 3
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 1  // the PHY takes its reference from the SoC
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_REF_CLK_PIN 16  // EMAC0_EPHY_CLK, in the dts group
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7   // allwinner,tx-delay-ps = <700>
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 18  // allwinner,rx-delay-ps = <1800>
// -1 = program the PHY's delay cells from AWBM_BOARD_EMAC_PHY_MODE, which for
// "rgmii" means "off" - the state the Motorcomm chip resets to, so the two
// ends cannot disagree (the paragraph above for the details).
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
// The RTL8211F/FS extended-register addressing (page 0xd08), which is what
// this driver knows; the PHY of this board is a Motorcomm part, whose
// addressing emac_h616.c does not implement (and does not need for
// "phy-mode = rgmii", see the paragraph above).
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
// Not the SoC's "internal" 100 MBit PHY: this board's PHY is an external
// gigabit chip on EMAC0's pads.
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
// SYS_CFG bit 27 XMII_SEL: 0 = the SoC's internal SMI/MII routing, which is
// what mainline leaves it at.
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
// No MAC address is programmed into this board's SID, so the driver derives a
// locally administered address from the SoC id. Set these six bytes to give
// the board an address of its own (even first byte = unicast, stored
// big-endian, mac[0] first).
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
//    dts: reg_vcc5v = "board wide 5V supply directly from the USB-C socket",
//    and
//      reg_usb1_vbus { vin-supply = <&reg_vcc5v>; enable-active-high;
//                      gpio = <&pio 2 16 GPIO_ACTIVE_HIGH>; /* PC16 */ }
//    with &usbphy { usb1_vbus-supply = <&reg_usb1_vbus>; }.
//    So this board does switch its host-port VBUS with a GPIO, and it is the
//    reference board's pin with the reference board's polarity: PC16, active
//    high (the X96Q, whose dts comments that gpio out, is the counterexample
//    that made AWBM_BOARD_USB_VBUS_ENABLED necessary).
//    &ehci0..3 and &ohci0..3 are all "okay"; controller 0 is the USB-C
//    socket, which the dts sets dr_mode = "peripheral", and this framework
//    drives host controllers only, so the host ports are 1..3 (the board's
//    USB-A socket plus the two on the expansion header).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3  // ports 1..3 (OHCI/EHCI controllers)
#define AWBM_BOARD_USB_VBUS_ENABLED 1
#define AWBM_BOARD_USB_VBUS_PORT 1
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0  // enable-active-high

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: &de = "okay", &hdmi = "okay" (hvcc-supply = <&reg_aldo1>, the
//    1.8 V rail of the AXP313a, always-on) and a top-level
//      connector { compatible = "hdmi-connector"; type = "d"; }
//    on &hdmi_out: a full-size HDMI Type-A socket, no panel, no LVDS, no
//    CVBS, no backlight. The pipeline is the reference board's, DE33 ->
//    TCON TOP -> TCON-TV0 -> HDMI TX, and so is the mode: CEA-861 1080p60.
//    The HDMI PHY words h616_hdmi_phy_setup() writes are the 148.5 MHz set,
//    so these macros stay together (board_opiz2.h section 6).
//
//    Audio: the dts has no &codec node at all, i.e. the H616 dtsi's codec
//    stays disabled and the board wires no analog line output - audio leaves
//    the board over the HDMI connector only. AWBM_BOARD_HAS_ANALOG_CODEC is
//    therefore 0, exactly as on the X96Q, and the codec register block of the
//    audio hub stays untouched (its gate is never opened: touching a gated
//    Allwinner module can stall the bus). The HDMI audio input is what
//    startup.c brings up, so AWBM_BOARD_HAS_HDMI_AUDIO is 1.
//    &ir is "okay" with rc-beelink-gs1; this framework has no H616 IR driver,
//    so AWBM_BOARD_HAS_IR stays 0.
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
//    is that DRAM base (the framework-wide one: the ". =" of linker_h616.ld,
//    AWBM_BASE_ADDR in fixed_addr.h and configure.sh's AWBM_LOAD_ADDR have to
//    agree with AWBM_BOARD_LOAD_ADDR; the shim address likewise, 3.2).
//    AWBM_BOARD_DRAM_SIZE_MIN stays at the 512 MB floor of the other H616
//    boards: this board is sold with 1 GB, 2 GB and 4 GB LPDDR4 populations,
//    and h616_spl.c turns a probe result below this floor into a fatal error
//    - a low floor keeps every population bootable, because the SPL detects
//    the real size itself (7c).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot: the SPL of h616_spl_head.S / h616_spl.c
//     The SD-card layout and the SRAM addresses are the framework-wide
//     values: the H616/H618 BROM is AArch32 at EL3, loads the SPL from SD
//     sector 16 (byte 8 KiB) into SRAM A1 at 0x00020000 and runs it there,
//     and the SPL loads the application from byte 40 KiB and enters it at
//     EL1. Same for the SPL console: the BROM leaves the PH0/PH1 pads in
//     their reset state, so the SPL muxes them itself (h616_spl_sys.c reads
//     the console knobs of section 1).
//     Note for a board with no card detect: the SPL's SD access takes the
//     "card present" answer from sd_card_present() (section 3), which is
//     always yes here - the slot of this board is the "always a card" case.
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
// dram_size of the vendor head, in MiB: 1 GB, the common Zero 3 population.
// Not read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
// The frequency the SPL runs at (u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses; PLL_CPUX is a
// multiple of the 24 MHz oscillator).
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// The frequency the SPL switches to before it enters the application, and
// therefore the frequency the application runs at. It is also the ceiling
// sys_set_cpu_multiplier() clamps to (the board.h fallback of
// AWBM_BOARD_CPU_FREQ_MAX_MHZ), which is what a board whose CPU rail no boot
// loader programs can offer.
//
// The CPU rail of this board is reg_dcdc2 of the AXP313a ("vdd-cpu",
// 0.81-1.16 V, regulator-always-on), and u-boot's orangepi_zero3_defconfig
// enables CONFIG_AXP313_POWER without a single CONFIG_AXP_DCDC*_VOLT: no boot
// loader sets that rail, and this SPL drives no PMIC at all (14), so the
// frequency has to be one the rail's power-up setting supports. The
// &cpu_opp_table the dts inherits from sun50i-h616-cpu-opp.dtsi enables
// 480 MHz and 600 MHz at 820 mV, 792 MHz at 860 mV, and 1008 MHz only at
// 900 mV, so the framework stays at the 600 MHz point - the highest frequency
// the operating-points table documents at the 820 mV a rail that nobody
// programs settles at (the same reasoning as board_x96q.h and
// board_opiz2w.h). A board with a measured vdd-cpu of >= 900 mV can raise
// this to 1008.
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
// 1 = the SPL prints its progress on the console UART of section 1.
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The DRAM parameters of the SPL's DRAM bring-up (h616_dram.h, which
//     includes board.h and therefore this file, documents them as board
//     settings).
//     u-boot's orangepi_zero3_defconfig with CONFIG_SUNXI_DRAM_H616_LPDDR4:
//     the board's memory is LPDDR4, so this board names the type knob and
//     every one of the eleven words - h616_dram.h has no LPDDR4 defaults,
//     because TPR0/TPR2 = 0 is a legal LPDDR4 value that an "#ifndef" cannot
//     tell apart from a forgotten knob.
//     The clock is 792 MHz, i.e. PLL5 at 1584 MHz driving an LPDDR4-2133
//     part, and the timing set h616_dram.c uses for it is u-boot's
//     dram_timings/h616_lpddr4_2133.c. The words are this board's own: the
//     two LPDDR4 boards of this tree agree in clock, ODT, DRI and TPR10 and
//     differ in TPR6 (the DQ read gate), TPR11 and TPR12 (the DQS and DQ bit
//     delay lines), i.e. in the training results of their DRAM wiring -
//     copying the sister board's set is exactly the mistake the "a board file
//     whose DRAM parameters are the reference board's does not boot" warning
//     of board.h is about. CONFIG_DRAM_ODT_EN is not a Kconfig entry of that
//     configuration: CONFIG_DRAM_SUNXI_ODT_EN below is the word that reaches
//     the PHY.
//     TPR10 = 0x402f6663 is bit 30 (the LPDDR4 alternate field encoding of
//     the PHY delay registers, h616_dram.h), bit 21 (read calibration), bit
//     19 and bits 18/17/16 (the CA and the two DX bit-delay sets, plus the
//     vendor bit 19 next to them); it enables neither write leveling - this
//     IP has no LPDDR4 write-leveling mode register - nor the read/write
//     training.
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
#define AWBM_H616_DRAM_TPR6 0x44000000
#define AWBM_H616_DRAM_TPR10 0x402f6663
#define AWBM_H616_DRAM_TPR11 0x24242624
#define AWBM_H616_DRAM_TPR12 0x0f0f100f


#endif  // __BOARD_OPIZ3_H__

