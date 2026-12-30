// ---------------------------------------------------------------------------
// board_h96.h - board description of the "H96 Max" TV box.
//
// This file is a BOARD file of the framework: board.h includes it when it is
// selected with
//
//   BOARD=h96 PLATFORM=h616 ./configure.sh        (or BOARD=board_h96.h)
//
// and board.h then skips the built-in board of the platform, the OrangePi
// Zero2 of board_opiz2.h, completely. A board file describes the whole board;
// the rules for a board file and the meaning of each knob are in board.h and
// board_opiz2.h / board_x96q.h.
//
// The board:  "H96 Max" TV box, compatible = "allwinner,h616", "arm,sun50iw9p1"
//             (model "sun50iw9"). Its SoC is the Allwinner H616, 4x Cortex-A53,
//             with DDR3 memory and an AXP305 PMIC on the RSB bus.
//
// The H96 Max is very close to the X96Q (board_x96q.h): the same console pads,
// the same SD-card wiring, the same EMAC1/RMII ethernet, the same two LEDs on
// PH6/PH7 and the same 1080p60 HDMI output. It boots with an X96Q image. The
// differences this file records are the GPIO-switched VBUS of USB host port 1
// (the X96Q leaves VBUS unswitched), the analog codec the dts enables, and the
// DRAM / CPU-frequency knobs, which are the X96Q's because this board was
// verified to boot with an X96Q image.
//
// Sources of every value in this file:
//   docs/h96.dts and docs/h96_fs.dts - the decoded device tree of the Android
//     image the board ships with. They are in the Allwinner Android (vendor)
//     binding, not the mainline binding the other board files quote, so the
//     pin groups, the PHY, the PMIC and the display pipeline had to be read out
//     of the vendor node names and the phandle-encoded gpio/clock cells.
//   board_x96q.h - the X96Q, for the knobs that are identical and for the DDR3
//     DRAM parameters (see section 7c).
//   H616_User_Manual_V1.0_cleaned.txt - the SoC side of every knob.
//
// Not supported by this framework, so not described: the WiFi/BT module on
// mmc1 (wlan_regon PG18, wlan_hostwake PG15, bt_rst PG19), the GPU, i2c3,
// the IR receiver and the GPIO keys. The AXP305 PMIC is used only for the
// EPHY rail (section 4). The eMMC on mmc2 is supported (section 3).
// ---------------------------------------------------------------------------

#ifndef __BOARD_H96_H__
#define __BOARD_H96_H__

#define AWBM_BOARD_NAME "H96 Max TV box (Allwinner H616)"

// ---------------------------------------------------------------------------
// 1. Console serial port
//    dts: aliases serial0 = uart@05000000 (uart0); the uart0@0 pin group is
//    PH0 = TX, PH1 = RX, function select 2, RX pulled up. Identical to the
//    X96Q / reference board: derived from the 24 MHz oscillator, 115200 8N1.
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
//    dts: gpio_para: normal_led = PH7, standby_led = PH6 - the same two pads as
//    the X96Q (status PH7, power PH6). The vendor gpio_para encoding does not
//    state the polarity reliably, so the X96Q's wiring is used: the status LED
//    (PH7) is active high, the power / "mmc" LED (PH6) active low and lit at
//    power-on. Cosmetic only if the polarity is wrong.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_LED_STATUS_PORT PORTH
#define AWBM_BOARD_LED_STATUS_PIN 7
#define AWBM_BOARD_LED_MMC_PORT PORTH
#define AWBM_BOARD_LED_MMC_PIN 6
#define AWBM_BOARD_LED_ACTIVE_LOW 1
#define AWBM_BOARD_LED_STATUS_ACTIVE_LOW 0
#define AWBM_BOARD_LED_MMC_ACTIVE_LOW 1
#define AWBM_BOARD_HAS_LEDS 1

// ---------------------------------------------------------------------------
// 3. SD card slot (mmc0 = SMHC0) and the module slots
//    dts: sdmmc@04020000 (sdc0) is "okay" with cd-gpios on PF6 and a 4-bit
//    bus; the sdc0 pin group is PF0..PF5. That is the X96Q / reference wiring,
//    pad for pad, including the card-detect switch on PF6 (active low, the
//    driver pulls it up).
//
//    sdmmc@04021000 (sdc1) is the WiFi module (PG0..PG5, PG18 = WL_REG_ON).
//
//    sdmmc@04022000 (sdc2) the on-board eMMC (8 bit, Port C,
//    cap-mmc-highspeed, max-frequency 50MHz, no-sd/no-sdio,
//    sunxi-dis-signal-vol-sw). The driver muxes the Port C pins for SDC2
//    function 3 and runs a 4-bit bus (PC5=CLK, PC6=CMD, PC10=D0, PC13=D1,
//    PC15=D2, PC8=D3), which an 8-bit-wired eMMC also accepts.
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
#define AWBM_BOARD_WIFI_SDMMC_CONTROLLER 1
#define AWBM_BOARD_WIFI_POWER_PORT PORTG
#define AWBM_BOARD_WIFI_POWER_PIN 18  // WL_REG_ON, active high
// eMMC on mmc2 (SMHC2 at 0x04022000), FatFs volume "emmc". The driver
// hardcodes the controller (mmc2) and the Port C pin mux from the platform;
// the board only states that an eMMC is present.
#define AWBM_BOARD_HAS_EMMC 1

// ---------------------------------------------------------------------------
// 4. Ethernet: EMAC1 and the SoC's built-in 100 MBit EPHY (the AC300)
//    dts: eth@05030000 (gmac1) is "okay" with phy-mode "rmii", tx-delay 7 and
//    rx-delay 31; its gmac1@0 pin group is PA0..PA9 at function select 2,
//    drive 40 mA. The vendor dts names a co-packaged AC200 at I2C 0x10 on
//    twi3, but the board has neither that chip nor an external PHY: the H616
//    manual (6.1) hangs an EPHY inside EMAC1 ("embedded with 100M EPHY, no
//    external pins"), and that on-die EPHY is the AC300. It presents as a
//    clause-22 PHY on EMAC1's internal SMI bus and is powered up over MDIO by
//    the driver's internal-PHY path (board_opiz2w.h section 4 documents the
//    sequence). The PHY address is ambiguous - the vendor and the mainline
//    H616 TV-box dts say 1, but the board's own Android log shows the EPHY
//    answering 0x00441400 at MDIO address 0 - so the driver tries the board
//    address and 0 first, then scans the whole MDIO bus like the Android
//    gmac driver. gmac0
//    (eth@05020000, RGMII on Port I) is disabled on this board.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_EMAC_INSTANCE 1
#define AWBM_BOARD_EMAC_PHY_ADDRESS 1
#define AWBM_BOARD_EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE_RMII
#define AWBM_BOARD_EMAC_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_PIN_FIRST 0
#define AWBM_BOARD_EMAC_PIN_LAST 9
#define AWBM_BOARD_EMAC_PIN_MUX 2
// 40 mA of the gmac1@0 group = level 3 of the Pn_DRV0 fields (board_opiz2.h
// section 4 for the encoding).
#define AWBM_BOARD_EMAC_PIN_DRIVE 3
// The on-die EPHY needs no 25 MHz reference output pin: it hangs off EMAC1's
// internal SMI, not off a pad, and the CCU's EPHY_25M clock the driver enables
// in emac_enable_clocks() feeds it. (PA10 / PA11 are the dts's i2c3 pads.)
#define AWBM_BOARD_EMAC_SUPPLY_25MHZ 0
#define AWBM_BOARD_EMAC_REF_CLK_PIN_PORT PORTA
#define AWBM_BOARD_EMAC_REF_CLK_PIN 10
#define AWBM_BOARD_EMAC_REF_IS_24MHZ 0
#define AWBM_BOARD_EMAC_TX_DELAY_TAPS 7  // tx-delay = <0x07>
#define AWBM_BOARD_EMAC_RX_DELAY_TAPS 31 // rx-delay = <0x1f>
// -1 = the PHY's RGMII delay cells follow AWBM_BOARD_EMAC_PHY_MODE: for RMII
// that means "off", which is all this link can mean.
#define AWBM_BOARD_EMAC_PHY_RGMII_DELAYS (-1)
// The PHY chip is not identified by the dts; an RMII link has no delay cells
// to program, so the addressing choice is harmless.
#define AWBM_BOARD_EMAC_PHY_DELAY_REGS 0
// Manual 3.5.4.2, EMAC_EPHY_CLK_REG0 bits 4/3; reset value 0.
#define AWBM_BOARD_EMAC_INVERT_TX_CLOCK 0
#define AWBM_BOARD_EMAC_INVERT_RX_CLOCK 0
// The PHY is the SoC's built-in AC300 EPHY: take the driver's internal-PHY
// path (no MDIO scan) and power it up over MDIO. AWBM_BOARD_EMAC_EPHY_I2C_ADDR
// stays undefined (0), which selects that MDIO path rather than an AC200's I2C
// power-up - this board has no AC200.
#define AWBM_BOARD_EMAC_USE_INTERNAL_PHY 1
// The EPHY's analog rail is the AXP305's ALDO1 (mainline sun50i-h616-box.dts
// gives emac1 phy-supply = <&reg_aldo1>, 3.3 V). The PMIC sits on the R-domain
// RSB bus (pmic@745) and ALDO1's enable bit is OTP-customizable, so it can be
// off at power-up - the driver enables it over RSB before the MDIO sequence.
#define AWBM_BOARD_EMAC_EPHY_PMIC_ALDO1 1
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
//    dts: usbc0 / usbc1 / usbc2 / usbc3 are all "okay" with
//    usb_host_init_state 1, so all four run as hosts under the Android image.
//    usbc0 is the USB0 OTG companion (allwinner,sunxi-otg-manager,
//    usb_port_type 1): it is the port the BROM uses for FEL (FEL runs only on
//    the OTG controller) and the one the board labels its first USB port, so
//    the framework brings it up as host port 1 (AWBM_BOARD_USB_OTG_HOST) and
//    usb_h616.c routes PHY0 away from the MUSB. usbc1..3 are HOST1..3, host
//    ports 2..4. Only usbc1 carries a usb_drv_vbus_gpio (<0x53 0x07 0x08 ...>
//    = PH8); usbc0 / usbc2 / usbc3 have the property empty, i.e. their VBUS is
//    not switched - usbc0's is the board 5 V rail, present whenever the board
//    is powered (a device there is powered but did not enumerate before this
//    port was driven). This is the one place the H96 Max differs from the
//    X96Q, whose VBUS is not switched at all: here HOST1's VBUS has to be
//    driven. The vendor gpio cell does not state the polarity plainly, so the
//    active-high convention of the switched-VBUS boards (board_opiz2.h,
//    enable-active-high on PC16) is used; PH8 is otherwise unused by this
//    framework, so a wrong guess only leaves HOST1 unpowered. The mainline
//    sun50i-h313-x96q / sun50i-h616-x96-mate dts enable ohci0..3 alike.
// ---------------------------------------------------------------------------
#define AWBM_BOARD_USB_OTG_HOST 1  // host port 1 = the USB0 OTG companion
#define AWBM_BOARD_USB_HOST_PORTS 4  // ports 1..4 (OTG + HOST1..3)
#define AWBM_BOARD_USB_VBUS_ENABLED 1
#define AWBM_BOARD_USB_VBUS_PORT 2  // HOST1 (usbc1), the port PH8 feeds
#define AWBM_BOARD_USB_VBUS_PIN_PORT PORTH
#define AWBM_BOARD_USB_VBUS_PIN 8
#define AWBM_BOARD_USB_VBUS_ACTIVE_LOW 0

// ---------------------------------------------------------------------------
// 6. Display and audio: what this board has, and the mode it comes up in
//    dts: disp@01000000 selects screen0 on the HDMI output
//    (screen0_output_dvi_hdmi 2) with dev0_output_mode 10 (1080p60), and
//    hdmi@06000000 is "okay". No panel, no LVDS, no CVBS, no backlight: the
//    pipeline is DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX and the mode is CEA-861
//    1080p60, as on the X96Q. h616_hdmi_phy_setup() writes the PHY table row
//    for these macros.
//
//    Audio: the codec@0x05096000 node is "okay" with a line-out volume and the
//    sndcodec machine is enabled, so this board drives the SoC's analog codec
//    as well as the HDMI audio stream (unlike the X96Q, which is HDMI-only).
//    audio_codec_init() opens the codec's clock gate before it touches the
//    register file, so the knob is safe here.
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
//    AWBM_BOARD_DRAM_SIZE_MIN deliberately stays at the 512 MB floor: an H96 Max
//    is built with 1 GB to 4 GB of DDR3, and h616_spl.c turns a probe result
//    below this floor into a fatal error - a low floor keeps every variant
//    bootable (the SPL detects the real size itself, section 7c).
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
// dram_size of the vendor head, in MiB: 1 GB, a common H96 Max population. Not
// read by this SoC's BROM; the SPL detects the real size itself.
#define AWBM_BOARD_SPL_DRAM_SIZE_MIB 1024
// Frequency the SPL runs at: u-boot's clock_init_safe() ->
// clock_set_pll1(408000000), the value every H616 board uses.
#define AWBM_BOARD_SPL_CPU_FREQ_MHZ 408
// The frequency the SPL switches to before it enters the application, and
// therefore the frequency the application runs at. It is also the ceiling
// sys_set_cpu_multiplier() clamps to (the board.h fallback of
// AWBM_BOARD_CPU_FREQ_MAX_MHZ).
//
// The CPU rail of this board is a DCDC of the AXP806, and no boot loader of
// this framework and no part of this SPL drives that PMIC, so the rail stays
// where it powers up. The board was verified to boot an X96Q image, which runs
// at 600 MHz, so this board states the same conservative 600 MHz point that
// board_x96q.h / board_x96-mate.h / board_opiz2w.h / board_opiz3.h use for an
// unprogrammed rail. A board with a measured vdd-cpu of >= 900 mV can raise
// this to 1008.
#define AWBM_BOARD_APP_CPU_FREQ_MHZ 600
// 1 = the SPL prints its progress on the console UART of section 1.
#define AWBM_BOARD_SPL_DEBUG 1

// ---------------------------------------------------------------------------
// 7c. The DDR3 parameters of the SPL's DRAM bring-up (h616_dram.h documents
//     them as board settings). The H96 Max carries DDR3 (the vendor dts's dram
//     node says dram_type 3 = SUNXI_DRAM_TYPE_DDR3), and its dx_odt / dx_dri /
//     ca_dri words are the X96Q's. That node's tpr0 / tpr2 / tpr6 / tpr10 /
//     tpr11 / tpr12 words are NOT the u-boot defconfig words the framework's
//     knobs mean - it records tpr2 / tpr6 / tpr10 as zero, and a zero TPR10
//     runs no training at all - so they cannot be used here. What is known for
//     certain is that this board boots an X96Q image, i.e. the X96Q's DDR3-1333
//     parameter set (u-boot x96q_defconfig) brings this board's memory up; that
//     set is used unchanged.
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

#endif  // __BOARD_H96_H__
