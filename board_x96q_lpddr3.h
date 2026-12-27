// ---------------------------------------------------------------------------
// board_x96q_lpddr3.h - board description of the "X96Q LPDDR3" TV box.
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=x96q_lpddr3 PLATFORM=h616 ./configure.sh   (or BOARD=board_x96q_lpddr3.h)
//
// It is the LPDDR3 sibling of board_x96q.h (the DDR3 X96Q): the same Allwinner
// H313 SoC, the same SD-card boot layout and the same EMAC1/RMII ethernet
// wiring, but LPDDR3 memory instead of DDR3, a single activity LED instead of
// two, no card-detect switch, an analog line out, and an AXP313a instead of an
// AXP305 PMIC. board_x96q.h documents every knob in full; this file only names
// the values and comments the differences.
//
// The board:  "hechuang,x96-q LPDDR3",
//             compatible = "hechuang,x96-q", "allwinner,sun50i-h616".
//
// Sources of every value in this file:
//   linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h313-x96-q-lpddr3.dts,
//     with the sun50i-h616.dtsi and sun50i-h313-cpu-opp.dtsi it includes
//   armbian_u-boot_patches/v2026.07-sunxi64/board_x96q/
//     0001-add-x96q-lpddr3-dt-and-defconfig.patch: the x96q_lpddr3_defconfig
//     with the LPDDR3 DRAM parameters (CONFIG_SUNXI_DRAM_H616_LPDDR3)
//   board_x96q.h: the DDR3 sibling, for the knobs that are identical
// ---------------------------------------------------------------------------

#ifndef __BOARD_X96Q_LPDDR3_H__
#define __BOARD_X96Q_LPDDR3_H__

#define AWBM_BOARD_NAME "X96Q LPDDR3 TV box (Allwinner H313)"

// ---------------------------------------------------------------------------
// 1. Console serial port - identical to board_x96q.h (uart0, PH0/PH1, 115200).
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
#define AWBM_BOARD_UART_RX_PULL_UP 1

// ---------------------------------------------------------------------------
// 2. LEDs
//    dts: a single red LED on PH6, GPIO_ACTIVE_HIGH, trigger "mmc0"
//    (LED_FUNCTION_DISK_ACTIVITY). A board with one LED maps both the logical
//    "status" and "mmc" LEDs to that pin (board_opiz2.h section 2).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTH
#define AWBM_BOARD_LED_STATUS_PIN 6
#define AWBM_BOARD_LED_MMC_PORT PORTH
#define AWBM_BOARD_LED_MMC_PIN 6
#define AWBM_BOARD_LED_ACTIVE_LOW 0
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 0
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 0
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0), the eMMC on mmc2 and the WiFi module
//    dts: &mmc0 { broken-cd; bus-width = <4>; } - no card-detect switch, so
//    AWBM_BOARD_SDMMC_CD_ENABLED is 0 and sd_card_present() reports "card in"
//    unconditionally (the same choice as board_opiz3.h). The PF0..PF5 wiring
//    and the function select are board_x96q.h's. &mmc1 is the WiFi module
//    (PG18 = WL_REG_ON), as on the DDR3 board. &mmc2 is the on-board eMMC
//    (8 bit, Port C, cap-mmc-hw-reset), soldered down with no card-detect
//    switch; the driver muxes the Port C pins for SDC2 function 3 and runs a
//    4-bit bus, exactly as on board_x96q.h.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SDMMC_CONTROLLER 0
#define AWBM_BOARD_SDMMC_PIN_PORT PORTF
#define AWBM_BOARD_SDMMC_FIRST_PIN 0
#define AWBM_BOARD_SDMMC_LAST_PIN 5
#define AWBM_BOARD_SDMMC_PIN_MUX 2
#define AWBM_BOARD_SDMMC_CD_ENABLED 0  // dts: broken-cd
#define AWBM_BOARD_SDMMC_CD_PORT PORTF
#define AWBM_BOARD_SDMMC_CD_PIN 6
#define AWBM_BOARD_SDMMC_CD_ACTIVE_LOW 1
#define AWBM_BOARD_SDMMC_BUS_WIDTH 4
// eMMC on mmc2 (SMHC2 at 0x04022000), FatFs volume "emmc". The driver
// hardcodes the controller and the Port C pin mux from the platform; the board
// only states that an eMMC is present.
#define AWBM_BOARD_HAS_EMMC 1
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#define AWBM_BOARD_WIFI_POWER_PIN 18

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC1 with an external 100 MBit RMII PHY
//    dts: &emac1 { phy-mode = "rmii"; phy-handle = <&rmii_phy>; } and
//         &mdio1 { rmii_phy: ethernet-phy@0 { reg = <0>; }; }
//    The EMAC1/RMII wiring (PA0..PA9, the PHY's own 25 MHz crystal) is
//    board_x96q.h's; the one difference is the PHY's MDIO address, reg = <0>
//    here versus reg = <1> on the DDR3 board.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_EMAC_INSTANCE 1
#define AWBM_BOARD_EMAC_PHY_ADDRESS 0  // reg = <0> in &mdio1
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 9
#define AWBM_BOARD_EMAC_PIN_MUX 2
#define AWBM_BOARD_EMAC_PIN_DRIVE 3
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 0
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_REF_CLK_PIN 10
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 0
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 0
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 0
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 0
#define AWBM_BOARD_EMAC_XMII_EXTERNAL 0
#define AWBM_BOARD_EMAC_FORCE_MAC0 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC1 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC2 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC3 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC4 (-1)
#define AWBM_BOARD_EMAC_FORCE_MAC5 (-1)
#define AWBM_BOARD_NETWORK_USE_DHCP 1
#define AWBM_BOARD_IP_ADDRESS0 192
#define AWBM_BOARD_IP_ADDRESS1 168
#define AWBM_BOARD_IP_ADDRESS2 1
#define AWBM_BOARD_IP_ADDRESS3 100

// ---------------------------------------------------------------------------
// 5. USB host ports - board_x96q.h's: three OHCI/EHCI host ports, VBUS not
//    switched by the SoC (the dts's reg_usb1_vbus has its enabling gpio
//    commented out).
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_HOST_PORTS 3
#define AWBM_BOARD_USB_VBUS_ENABLED 0
#define AWBM_BOARD_USB_VBUS_PORT 1
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTC
#define AWBM_BOARD_USB_VBUS_PIN 16
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio
//    dts: &de / &hdmi "okay" with an "hdmi-connector" on &hdmi_out, no panel,
//    the same DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX pipeline and the same
//    CEA-861 1080p60 mode as board_x96q.h.
//    Audio: unlike the DDR3 board, this dts gives &codec an
//    "allwinner,audio-routing" = "Line Out", "LINEOUT" property - the box has
//    a 3.5 mm line out - so AWBM_BOARD_HAS_ANALOG_CODEC is 1 and the audio hub
//    drives the codec.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_HAS_HDMI 1
#define AWBM_BOARD_HAS_HDMI_AUDIO 1
#define AWBM_BOARD_HAS_PANEL 0
#define AWBM_BOARD_HAS_ANALOG_CODEC 1
#define AWBM_BOARD_HAS_IR 0
//
// CEA-861 1080p60 (same as board_x96q.h).
#define AWBM_BOARD_DISPLAY_PIXCLK_HZ 148500000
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
// 7. Where the application is loaded - board_x96q.h's: DRAM at 0x40000000,
//    the 512 MB probe floor, the load and shim addresses.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_DRAM_BASE 0x40000000
#define AWBM_BOARD_DRAM_SIZE_MIN 0x20000000
#define AWBM_BOARD_LOAD_ADDR 0x40000000
#define AWBM_BOARD_SHIM_ADDR 0x4ff00000

// ---------------------------------------------------------------------------
// 7b. Direct SD-card boot - board_x96q.h's: the BROM loads the SPL from SD
//     sector 16 into SRAM A1, the SPL loads the application from byte 40 KiB.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_SPL_LOAD_ADDR 0x00020000
#define AWBM_BOARD_SPL_SRAM_SIZE 0x8000
#define AWBM_BOARD_SPL_STACK_TOP \
  (AWBM_BOARD_SPL_LOAD_ADDR + AWBM_BOARD_SPL_SRAM_SIZE)
#define AWBM_BOARD_SPL_HEAD_SIZE 0x60
#define AWBM_BOARD_SPL_SD_SECTOR 16
#define AWBM_BOARD_APP_SD_BYTE 0xa000
#define AWBM_BOARD_APP_SD_SECTOR (AWBM_BOARD_APP_SD_BYTE / 512)
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// The CPU rail is reg_dcdc2 of the AXP313a (dts: &cpu0 cpu-supply =
// <&reg_dcdc2>, "vdd-cpu" 0.81-1.16 V), and the armbian x96q_lpddr3_defconfig
// enables CONFIG_AXP313_POWER without any CONFIG_AXP_DCDC*_VOLT: no boot loader
// sets that rail, and this SPL drives no PMIC. The dts includes the vendor
// sun50i-h313-cpu-opp.dtsi, whose 480/600/792 MHz points ask 900 mV, but the
// mainline sun50i-h313-x96q.dts lowers 480/600 MHz to 820 mV "so that it still
// runs stable" - the voltage an unprogrammed rail settles at. The framework
// therefore stays at 600 MHz, the highest point the H313 family documents at
// 820 mV. A board with a measured vdd-cpu of >= 900 mV can raise this to 1008.
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The LPDDR3 parameters of the SPL's DRAM bring-up (h616_dram.h documents
//     them as board settings). From the armbian x96q_lpddr3_defconfig with
//     CONFIG_SUNXI_DRAM_H616_LPDDR3 and CONFIG_DRAM_CLK=600: PLL5 at 1200 MHz
//     driving an LPDDR3 part, the timing set u-boot's
//     dram_timings/h616_lpddr3.c. AWBM_H616_DRAM_LPDDR3 names the memory type;
//     every one of the eleven words is named because h616_dram.h provides no
//     LPDDR3 defaults (TPR0/TPR2 = 0 is a legal value an "#ifndef" default
//     cannot tell apart from a forgotten knob). TPR10 = 0x002f3359 enables CA
//     bit delay, DX bit delay 0/1 and read calibration; it sets no
//     write-leveling / read / write training bit and no alt field encoding.
// ---------------------------------------------------------------------------
#define AWBM_H616_DRAM_LPDDR3 1
#define AWBM_H616_DRAM_CLK 600  // DRAM clock in MHz (PLL5 = 2x this)
#define AWBM_H616_DRAM_DX_ODT 0x06060606
#define AWBM_H616_DRAM_DX_DRI 0x0d0d0d0d
#define AWBM_H616_DRAM_CA_DRI 0x00000d0d
#define AWBM_H616_DRAM_ODT_EN 0x00000001
#define AWBM_H616_DRAM_TPR0 0x0
#define AWBM_H616_DRAM_TPR2 0x0
// bits 23:16 of TPR6 are the DQ read gate byte of the LPDDR3 path
#define AWBM_H616_DRAM_TPR6 0x33808080
#define AWBM_H616_DRAM_TPR10 0x002f3359
#define AWBM_H616_DRAM_TPR11 0xaa889967
#define AWBM_H616_DRAM_TPR12 0xeeee8979


#endif  // __BOARD_X96Q_LPDDR3_H__
