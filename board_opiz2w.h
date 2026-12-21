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
// AWBM_H616_DRAM_* words, since h616_dram.h provides no LPDDR4 defaults. No
// Ethernet at all: AWBM_BOARD_HAS_EMAC is 0.
//
// Sources of every value in this file:
//   u-boot/dts/upstream/src/arm64/allwinner/sun50i-h618-orangepi-zero2w.dts,
//     with the sun50i-h616.dtsi it includes: the pin groups, the LED, the
//     regulators, the PMIC, the codec routing. That file is mainline's; the
//     linux-6.1.55 of this tree predates every sun50i-h618 board, so the
//     u-boot copy is the source here.
//   u-boot/configs/orangepi_zero2w_defconfig: the LPDDR4 DRAM parameters
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616-cpu-opp.dtsi, for
//     the operating points the dts's &cpu0 inherits
//
// Not supported by this framework, so not described: the WiFi/BT module on
// mmc1 (the dts enables no mmc1 node, SDIO is not implemented), the SPI NOR on
// spi0, the AXP313 PMIC on r_i2c at 0x36, the GPU (mali-supply = reg_dcdc1),
// i2c, the camera / MIPI-DSI FPC connectors and the USB-C socket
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
//    dts: led-0 = LED_FUNCTION_STATUS, green,
//    <&pio 2 13 GPIO_ACTIVE_HIGH> (PC13) - the only LED on this board, so both
//    logical LEDs point at that pin and the last writer wins. The dts has no
//    default-state and no default-trigger: the LED starts dark.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTC
#define AWBM_BOARD_LED_STATUS_PIN 13
#define AWBM_BOARD_LED_MMC_PORT PORTC
#define AWBM_BOARD_LED_MMC_PIN 13  // the board has no second LED
#define AWBM_BOARD_LED_ACTIVE_LOW 0  // GPIO_ACTIVE_HIGH: a written 1 lights it
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW AWBM_BOARD_LED_ACTIVE_LOW
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: &mmc0 { cd-gpios = <&pio 5 6 GPIO_ACTIVE_LOW> /* PF6 */;
//                  bus-width = <4>; vmmc-supply = <&reg_vcc3v3>; }
//    and the sdc0 pin group of the kernel's H616 pinctrl driver: PF0 = D1,
//    PF1 = D0, PF2 = CLK, PF3 = CMD, PF4 = D3, PF5 = D2, function select 2.
//    Same pads as the reference board, card detect on PF6 (the boot loader
//    configures no pull there, so mmc_sunxi.c pulls it up). The slot is powered
//    by the always-on 3.3 V rail (reg_vcc3v3, an SY8089 DC/DC): nothing to
//    enable.
//    No AWBM_BOARD_WIFI_* knobs: the dts enables no mmc1 node and no source
//    names a pin of the WiFi/BT module. No eMMC on this board.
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

// ---------------------------------------------------------------------------
// 4. Ethernet: there is none on this board
//    The dts has no &emac0 / &emac1 node, no &mdio0 / &mdio1 child and no
//    ethernet-phy node, and the header exposes no RGMII/RMII signals, so
//    AWBM_BOARD_HAS_EMAC is 0: network.c leaves the EMAC registers, the MDIO
//    bus and lwIP's Ethernet interface alone and network_init() is a no-op.
//    That also avoids the PHY probe scanning 32 MDIO addresses (seconds) and
//    enabling the clock/reset of a module nothing is wired to (reading a
//    gated Allwinner block can stall the AHB).
//    The knobs below have to be named anyway: emac_h616.c is compiled for
//    every H616 board and reads them all. Their values describe the
//    EMAC0/RGMII wiring those pads are built for, not a link that exists.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_EMAC 0
#define AWBM_BOARD_EMAC_INSTANCE 0  // EMAC0 at 0x05020000, the pads on Port I
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1  // the address the H616 boards use
// The dts of this board names no PHY, so this documents the wiring the EMAC0
// pads are built for; the four RGMII modes: board_opiz2.h section 4.
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RGMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 15
#define AWBM_BOARD_EMAC_PIN_MUX 2  // "emac0" on PI0..PI16
#define AWBM_BOARD_EMAC_PIN_DRIVE 0  // keep the reset value
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 1
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTI
#define AWBM_BOARD_EMAC_REF_CLK_PIN 16  // EMAC0_EPHY_CLK, outside the group
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 1
// RGMII delay taps in the MAC, in 100 ps steps, as on the reference board
// (TX 3 bits, RX 5 bits; see board_opiz2.h section 4 for the pairs that
// belong together).
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0  // RTL8211F/FS addressing
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
// No MAC address is programmed into this board's SID. Six bytes give a board an
// address of its own (even first byte = unicast, stored big-endian mac[0] first).
#define AWBM_BOARD_EMAC_FORCE_MAC0 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC1 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC2 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC3 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC4 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC5 (-1)
// Network defaults for an application without DHCP; unused while HAS_EMAC is 0.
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
//    &ehci1 and &ohci1 are "okay" - one host port, controller 1, on the
//    board's USB-A socket; ports 2 and 3 (FPC connector) stay disabled and
//    &usbotg is dr_mode = "peripheral", which this framework does not drive.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 1  // port 1 = &ehci1 / &ohci1
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#define AWBM_BOARD_USB_VBUS_PORT 1
// No VBUS switch on this board; these knobs document the wiring a switch needs.
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: no &de, no &hdmi, no &tcon, no panel, no connector node - the
//    pipeline stays disabled and the board has no HDMI socket, so
//    AWBM_BOARD_HAS_HDMI / _HAS_HDMI_AUDIO are 0 and startup.c leaves the
//    audio hub feeding the HDMI TX down.
//    startup.c still calls display_init() unconditionally: with no HDMI the
//    H616 display_hw_init() refuses, the NTSC TVE fallback comes up instead,
//    and HSTIMER0 - not a display vblank - drives the system tick. The
//    AWBM_BOARD_DISPLAY_* block below is the HDMI boards' reference mode,
//    inert here.
//    Audio: dts &codec { allwinner,audio-routing = "Line Out", "LINEOUT" },
//    the 3.5 mm output on the codec's LINEOUT pins: HAS_ANALOG_CODEC is 1 and
//    the analog path of audio_i2s.c is this board's output.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_HDMI 0
#define AWBM_BOARD_HAS_HDMI_AUDIO 0
#define AWBM_BOARD_HAS_PANEL 0
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
#define AWBM_BOARD_HAS_IR 0  // no &ir node in the dts; no H616 IR driver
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

