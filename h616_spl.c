// SPDX-License-Identifier: GPL-2.0+
/*
 * The H616 first stage loader (SPL).
 *
 * The clock bring-up below (set_cpu_pll / setup_clocks) is adapted from
 * u-boot's arch/arm/mach-sunxi/clock_sun50i_h6.c and the register encoders of
 * clock_sun50i_h6.h for CONFIG_MACH_SUN50I_H616; the uImage header layout
 * mirrors u-boot's include/image.h.
 *
 * (C) Copyright 2017 Icenowy Zheng
 * (C) Copyright 2026 Ulrich Hecht
 */

// The H616 first stage loader (SPL): what the vendor BROM loads from the
// SD-card slot or the eMMC and executes.
//
// Boot chain, off storage, with no U-Boot and no AArch64 anywhere:
//
//   BROM (AArch32 EL3)  reads 32 KiB from sector AWBM_BOARD_SPL_SD_SECTOR
//                       (byte 8 KiB) of the SD card (SMHC0) or the eMMC
//                       (SMHC2) into SRAM A1 at AWBM_BOARD_SPL_LOAD_ADDR,
//                       stamps the device it used into the head's boot_media
//                       field and jumps to the image's first instruction,
//                       the branch of the "eGON.BT0" head over into
//                       h616_spl_head.S.
//   h616_spl_head.S     stack, console UART, bl spl_main
//   spl_main()          clocks -> DRAM -> the boot device -> load the
//                       application -> spl_enter_el3(), i.e. jump to it at
//                       the AArch32 EL3 the BROM left the core in, MMU and
//                       caches off. The application's boot.S _reset then
//                       does the EL3 -> Non-secure EL1 hand-off, the same
//                       one the USB FEL load and the aarch64_shim.S
//                       hand-off of the U-Boot path end in.
//
// The application image is loaded from the BROM's boot device only - an SD
// boot never falls back to the eMMC and an eMMC boot never falls back to the
// SD card - and every way out that is not "start the application" is
// spl_return_to_fel(): a SPL that came in over USB (the fel tool rewrites the
// eGON magic, so spl_booted_from_fel() says so) does not touch the storage
// controllers at all, and every load failure - device unreachable, no valid
// image, read error - hands the board back to the BROM, which continues its
// boot scan and ends in its USB FEL loop. That is how the README's
// "sunxi-fel spl ... write ... exe" flow works.
//
// The BROM performs no DRAM bring-up, so DRAM init is this file's job
// (h616_dram.c). Constraints of the whole stage: see h616_spl.h.

#ifdef AWBM_PLATFORM_h616

#include "h616_spl.h"

#include "board.h"
#include "h616_spl_ccu.h"  // ccu.h, in the SPL's plain-address spelling
#include "h616_dram.h"
#include "ports.h" // gpio_init(): the AHB1/PIO clock gates
#include "system.h" // udelay()
#include "util.h"

// Only for the BYTE / DWORD / DSTATUS types of the SD driver's prototypes.
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

#include <stdint.h>

// fatfs/mmc_sunxi.c, linked into the SPL: the SMHC controller driver. The
// SPL calls it directly, no fatfs file system: the application image lives in
// the raw sector rule sdimg writes it to, on the SD slot (pdrv 0) or the eMMC
// (pdrv 1), whichever the BROM booted from.
DSTATUS mmc_disk_initialize(BYTE pdrv);
DSTATUS mmc_disk_read(BYTE pdrv, BYTE* buff, DWORD sector, UINT count);
// The SMHC driver's report of why its last command failed: the stage of the
// first controller wait that ran out plus the SMHC_RINTSTS error bits set at
// that moment (0 = no wait ran out, i.e. the card did not answer). The load-
// failure paths below print it: the last printed line and that number are the
// only report a board gives. The report is per bring-up (init_port() clears
// it), so after a failed attempt it names that attempt's wait.
uint32_t sdmmc_wait_failure(void);
// One register of one SMHC instance, for the report below; ctrl picks the
// instance (0 = the SD slot on SMHC0, 2 = the eMMC on SMHC2). The indices
// below must match fatfs/mmc_sunxi.c's SD_REG_* list; the read lives there.
uint32_t sdmmc_reg(uint32_t which, uint32_t ctrl);
#define SD_REG_CTRL 0
#define SD_REG_CLKDIV 1
#define SD_REG_CTYPE 2
#define SD_REG_STATUS 3
#define SD_REG_RINTSTS 4
#define SD_REG_CMD 5
#define SD_REG_HWRST 6

#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))
#define clrbits_le32(addr, mask) wr32(addr, rd32(addr) & ~(uint32_t)(mask))
#define clrsetbits_le32(addr, clear, set)                                      \
  wr32(addr, (rd32(addr) & ~(uint32_t)(clear)) | (uint32_t)(set))

// The hardware side of a load failure: sdmmc_wait_failure() names the driver's
// wait that ran out, this line dumps one controller's registers (order = the
// SD_REG_* indices above) so the state that produced it is visible:
//   ctrl   bits 2..0 = DMA / FIFO / controller reset, all self-clearing: a bit
//          still set = the controller never left reset (with bit0 the card
//          clock is gone too, SMHC_CLKDIV is part of that reset)
//   clkdiv bit16 CCLK_ENB, bits4:0 divider (0 = no division), bit31
//          MASK_DATA0: 0 = the card clock is OFF, bit31 set = DAT0 is still
//          masked by a clock update
//   ctype  0 = 1-bit bus, 2 = 4-bit
//   status bit9 CARD_DATA_BUSY = the INVERTED level of the DAT0 pad, bit10
//          FSM_BUSY, bits25:17 FIFO level (manual 5.3.6.16)
//   rint   bit1 RE response error, bit2 CC command complete, bit3 DTC data
//          transfer complete, bit6 RCE response CRC, bit7 DCE data CRC, bit8
//          RTO response timeout, bit9 DTO data timeout, bit14 ACD auto-CMD12
//          done; all W1C, bit0 is reserved (manual 5.3.6.15)
//   cmd    the command word last loaded (bit31 CMD_LOAD still set = it never
//          ran, bit21 = a "change clock" command)
//   hwrst  0 = controller and card held in hardware reset
static void spl_report_smhc(uint32_t ctrl) {
  spl_puts("[ SPL ] SMHC");
  spl_putdec(ctrl);
  spl_puts(" ctrl clkdiv ctype status rint cmd hwrst: ");
  spl_puthex(sdmmc_reg(SD_REG_CTRL, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CLKDIV, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CTYPE, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_STATUS, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_RINTSTS, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CMD, ctrl));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_HWRST, ctrl));
  spl_puts("\r\n");
}

// The head of this image, the first 96 bytes of the SPL in SRAM A1
// (h616_spl_head.S). The BROM compares its 8 magic bytes with "eGON.BT0"
// before it executes the image, and the fel tool rewrites them when it loads
// an SPL over USB, so a magic that is not "eGON.BT0" says the BROM called this
extern const char spl_head[];

static uint32_t spl_booted_from_fel(void) {
  static const char egon_magic[] = "eGON.BT0"; // struct boot_file_head, 0x04

  for (uint32_t i = 0; i < sizeof(egon_magic) - 1; i++)
    if (spl_head[4 + i] != egon_magic[i])
      return 1;
  return 0;
}

// The SMHC instance the load last ran: 0 = the SD slot, 2 = the eMMC.
// spl_uimage_present() sets it, spl_load_failed()'s dump reads it.
static uint32_t spl_load_ctrl;

// The way out that is not "start the application": warn about a watchdog the
// BROM will not feed, let the console drain, and branch back into the BROM's
// boot scan, which ends in its USB FEL loop. Never returns.
static void spl_hand_back(void) __attribute__((noreturn));

static void spl_hand_back(void) {
  if (spl_wdt_is_armed())
    spl_puts("[ SPL ] watchdog alive and the BROM will not feed it: the board "
             "resets in 16 s\r\n");
  // Let the last line leave the UART before the BROM takes the hardware back
  // (one byte is ~87 us at 115200).
  udelay(1000);
  spl_wdt_feed();
  spl_return_to_fel();
}

// The end of a load that produced no application: dump the controller that
// last ran, report where the load failed, and hand the board back to the BROM.
// Never returns.
static void spl_load_failed(const char* where, uint32_t reason)
  __attribute__((noreturn));

static void spl_load_failed(const char* where, uint32_t reason) {
  spl_report_smhc(spl_load_ctrl);
  spl_puts("[ SPL ] ");
  spl_puts(where);
  spl_puts(" (0x");
  spl_puthex(reason);
  spl_puts("): back to the BROM\r\n");
  spl_hand_back();
}

// ---------------------------------------------------------------------------
// Legacy U-Boot image header ("uImage", the format rule uimg produces).
// u-boot/include/image.h image_header_t; every field big-endian, 64 bytes,
// the payload starts at offset 64 of the file.
// ---------------------------------------------------------------------------

#define UIMAGE_MAGIC 0x27051956u
#define UIMAGE_COMP_NONE 0 // mkimage -C none, what rule uimg passes
#define UIMAGE_HDR_SIZE 64
#define UIMAGE_SECTOR_SIZE 512

struct uimage_header {
  uint32_t magic;
  uint32_t header_crc;
  uint32_t timestamp;
  uint32_t size; // payload length in bytes
  uint32_t load; // load address
  uint32_t entry; // entry address
  uint32_t data_crc;
  uint8_t os;
  uint8_t arch;
  uint8_t type;
  uint8_t comp;
  uint8_t name[32];
};

// Big-endian 32-bit load: the header is byte order explicit, the core runs
// little-endian.
static uint32_t be32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t header_u32(const struct uimage_header* h, uint32_t off) {
  return be32((const uint8_t*)h + off);
}

// ---------------------------------------------------------------------------
// Clock bring-up (the sequence of u-boot's clock_init_safe() for
// CONFIG_MACH_SUN50I_H616, arch/arm/mach-sunxi/clock_sun50i_h6.c). The BROM
// leaves the clock tree at its reset state, i.e. everything runs off the
// 24 MHz oscillator, far too slow for the DRAM training and SD polling loops.
//
// CPU PLL to AWBM_BOARD_SPL_CPU_FREQ_MHZ, PLL_PERIPH0 (u-boot's "PLL6") to the
// SoC's register value, then the bus clocks. The CPU clock is raised a second
// time to AWBM_BOARD_APP_CPU_FREQ_MHZ right before the hand-off: a first stage
// runs at the lower frequency, and the application may move it further at run
// time with sys_set_cpu_multiplier() (system.c, manual 3.3.3.1).
// APB2 (the console UART) deliberately stays on the 24 MHz oscillator, so one
// UART divisor serves the SPL and the framework.
// ---------------------------------------------------------------------------

// PRCM (the "display CCU" block at 0x07010000, manual 3.4; u-boot
// arch/arm/include/asm/arch-sunxi/prcm_sun50i.h).
// Plain *addresses*: rd32()/wr32()/setbits_le32() already dereference, so
// util.h's MEM() here would use the register value as an address - a data
// abort on the first access. Same convention as h616_dram.c's PRCM_* macros.
#define PRCM_SYS_PWROFF_GATING_REG (H616_PRCM_BASE + 0x250)
#define PRCM_RES_CAL_CTRL_REG      (H616_PRCM_BASE + 0x310)

// PLL_CPUX constraints: factor N is taken from the 24 MHz oscillator (manual
// 3.3.5.1), and below 288 MHz the PLL needs factor P, which u-boot's
// clock_set_pll1() also refuses to program ("Do not support clocks < 288MHz as
// they need factor P", arch/arm/mach-sunxi/clock_sun50i_h6.c). set_cpu_pll()
// implements the N-only path, so the two board.h frequencies are checked at
// compile time - a board file cannot select an unsupported clock silently.
#if AWBM_BOARD_SPL_CPU_FREQ_MHZ < 288 || AWBM_BOARD_SPL_CPU_FREQ_MHZ % 24 != 0
#error \
    "AWBM_BOARD_SPL_CPU_FREQ_MHZ must be a multiple of 24 MHz and >= 288 MHz"
#endif
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 &&                                     \
    (AWBM_BOARD_APP_CPU_FREQ_MHZ < 288 || AWBM_BOARD_APP_CPU_FREQ_MHZ % 24 != 0)
#error \
    "AWBM_BOARD_APP_CPU_FREQ_MHZ must be 0 or a multiple of 24 MHz >= 288 MHz"
#endif
// 1 = the application frequency differs from the SPL's, so PLL_CPUX has to be
// re-programmed before the hand-off to the application.
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 &&                                     \
    AWBM_BOARD_APP_CPU_FREQ_MHZ != AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_SPL_RAISES_APP_CPU_FREQ 1
#else
#define AWBM_SPL_RAISES_APP_CPU_FREQ 0
#endif

static void set_cpu_pll(uint32_t megahertz) {
  const uint32_t n = megahertz / 24; // 24 MHz oscillator, factor N (min 12)
  uint32_t val;

  // Manual 3.3.5.1 (PLL_CPUX_CTRL_REG): 31 EN, 28 LOCK, 15:8 N = value+1,
  // 17:16 the output divider P (left at /1), "M is only used for backdoor
  // testing" (so M stays 0).
  // Switch the CPU clock to the oscillator first, so the core never runs on
  // an unlocked PLL (u-boot clock_h6_set_cpu_pll()).
  clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_MUX_MASK,
                  CCU_H616_CPU_AXI_MUX_OSC24M);

  val = rd32(CCU_H616_PLL_CPUX_CTRL_REG);
  val &= ~(CCU_H616_PLL_ENABLE | CCU_H616_PLL_LOCK_ENABLE |
           CCU_H616_PLL_OUTPUT_ENABLE | CCU_H616_PLL_FACTOR_N_MASK);
  val |= CCU_H616_PLL_FACTOR_N(n);
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);

  // The sequence of u-boot clock_set_pll(): program, enable, start locking,
  // wait for LOCK, then un-gate the output.
  val |= CCU_H616_PLL_ENABLE;
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);
  val |= CCU_H616_PLL_LOCK_ENABLE;
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);
  for (uint32_t i = 0; i < 40000000u; i++)
    if (rd32(CCU_H616_PLL_CPUX_CTRL_REG) & CCU_H616_PLL_LOCK) {
      wr32(CCU_H616_PLL_CPUX_CTRL_REG, val | CCU_H616_PLL_OUTPUT_ENABLE);
      udelay(20);
      // Now the core may run on the PLL again.
      clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_MUX_MASK,
                      CCU_H616_CPU_AXI_MUX_PLL_CPUX);
      return;
    }
  spl_fatal("PLL_CPUX never locked", rd32(CCU_H616_PLL_CPUX_CTRL_REG));
}

static void setup_clocks(void) {
  // The power-switch gating and the resistor-calibration cell: both are
  // documented in u-boot's clock_init_safe() as required on the H616, and
  // the resistor calibration is the same cell h616_dram.c' OHMS240 pad
  // calibration uses.
  setbits_le32(PRCM_SYS_PWROFF_GATING_REG, BIT(4));
  udelay(1);
  setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(1));
  udelay(1);
  clrbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(0));
  udelay(1);
  setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(0));

  set_cpu_pll(AWBM_BOARD_SPL_CPU_FREQ_MHZ);

  // PLL_PERIPH0 (u-boot's PLL6, the parent of the bus clocks): the register
  // value of the SoC, then wait for LOCK.
  wr32(CCU_H616_PLL_PERIPH0_CTRL_REG, CCU_H616_PLL_PERIPH0_VALUE);
  for (uint32_t i = 0; i < 40000000u; i++)
    if (rd32(CCU_H616_PLL_PERIPH0_CTRL_REG) & CCU_H616_PLL_LOCK)
      break;
  if (!(rd32(CCU_H616_PLL_PERIPH0_CTRL_REG) & CCU_H616_PLL_LOCK))
    spl_fatal("PLL_PERIPH0 never locked",
              rd32(CCU_H616_PLL_PERIPH0_CTRL_REG));

  // CPU/AXI, AHB1/AHB2, AHB3, APB1 factors and the MBUS clock source: u-boot's
  // clock_sun50i_h6.h defaults (CCM_CPU_AXI_DEFAULT_FACTORS,
  // CCM_PSI_AHB1_AHB2_DEFAULT, CCM_AHB3_DEFAULT, CCM_APB1_DEFAULT, MBUS_*);
  // h616_dram.c's mctl_sys_init() opens the MBUS gate and reset.
  clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_APB_MASK |
                                                CCU_H616_CPU_AXI_AXI_MASK,
                  CCU_H616_CPU_AXI_FACTORS);
  wr32(PSI_AHB1_AHB2_CFG_REG, CCU_H616_PSI_AHB1_AHB2_VALUE);
  wr32(CCU_H616_AHB3_CFG_REG, CCU_H616_AHB3_VALUE);
  wr32(CCU_H616_APB1_CFG_REG, CCU_H616_APB1_VALUE);
  wr32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_CLK_SRC_PLL6X2 |
                                  CCU_H616_MBUS_CLK_M(3));

  // APB2 (the console UART): oscillator, /1, /1 = 24 MHz, so the divisor of
  // AWBM_BOARD_UART_DIVISOR is right for the whole SPL (and for the
  // framework, which keeps the same clock).
  wr32(CCU_H616_APB2_CFG_REG, 0);
}

// ---------------------------------------------------------------------------
// Application load
// ---------------------------------------------------------------------------

// The uImage header is read into SRAM: the SPL's own .bss is in SRAM A1, so
// this buffer exists before DRAM does. 4-byte aligned because the SD driver
// fills the destination with 32-bit FIFO reads.
static uint8_t sHeader[UIMAGE_SECTOR_SIZE] __attribute__((aligned(4)));

// The last load failure, for the spl_load_failed() at the end of
// load_and_start(): where it happened and the reason word.
static const char* spl_load_fail_where;
static uint32_t spl_load_fail_reason;

// Probe pdrv (0 = the SD slot, 1 = the eMMC) for the application image: bring
// the controller up, read the header sector and check the magic. 1 = a valid
// uImage is there and spl_load_and_start() picks it up out of sHeader.
// 0 = this device has no image: the reason is printed and kept for the final
// spl_load_failed().
static uint32_t spl_uimage_present(uint32_t pdrv) {
  struct uimage_header* header = (struct uimage_header*)sHeader;
  uint32_t magic;

  spl_load_ctrl = pdrv ? 2 : 0; // fatfs/mmc_sunxi.c's EMMC_CONTROLLER

  if (mmc_disk_initialize(pdrv) != 0) {
    spl_load_fail_where =
        pdrv ? "eMMC init failed" : "SD card init failed (no card?)";
    spl_load_fail_reason = sdmmc_wait_failure();
    spl_puts("[ SPL ] ");
    spl_puts(spl_load_fail_where);
    spl_puts(", wait 0x");
    spl_puthex(spl_load_fail_reason);
    spl_puts("\r\n");
    return 0;
  }
  spl_wdt_feed();

  if (mmc_disk_read(pdrv, sHeader, AWBM_BOARD_APP_SD_SECTOR, 1) != 0) {
    spl_load_fail_where =
        pdrv ? "eMMC header read failed" : "SD card header read failed";
    spl_load_fail_reason = sdmmc_wait_failure();
    spl_puts("[ SPL ] ");
    spl_puts(spl_load_fail_where);
    spl_puts(", wait 0x");
    spl_puthex(spl_load_fail_reason);
    spl_puts("\r\n");
    return 0;
  }

  magic = header_u32(header, 0);
  if (magic != UIMAGE_MAGIC) {
    spl_puts("[ SPL ] sector ");
    spl_putdec(AWBM_BOARD_APP_SD_SECTOR);
    spl_puts(" has no uImage (magic 0x");
    spl_puthex(magic);
    spl_puts(")\r\n");
    spl_load_fail_where = "bad image magic";
    spl_load_fail_reason = magic;
    return 0;
  }

  return 1;
}

// The header spl_uimage_present() found carries a valid magic: check its
// fields, read the payload from pdrv and start the application. Never
// returns.
static void spl_load_and_start(uint32_t pdrv, uint32_t dram_size)
  __attribute__((noreturn));

static void spl_load_and_start(uint32_t pdrv, uint32_t dram_size) {
  struct uimage_header* header = (struct uimage_header*)sHeader;
  const uint32_t dram_top = AWBM_BOARD_DRAM_BASE + dram_size;
  uint32_t size;
  uint32_t load;
  uint32_t entry;
  uint32_t sectors;

  size = header_u32(header, 12);
  load = header_u32(header, 16);
  entry = header_u32(header, 20);

  if (header->comp != UIMAGE_COMP_NONE)
    spl_load_failed("image is compressed (rule uimg uses -C none)",
                    header->comp);
  if (size == 0 || (size & 0xf0000000u) != 0)
    spl_load_failed("image size makes no sense", size);
  // The whole payload has to land inside the DRAM the probe found, and the
  // load address has to be word aligned for the SD driver's FIFO reads.
  if ((load & 3) != 0 || load < AWBM_BOARD_DRAM_BASE || load >= dram_top ||
      load + size > dram_top) {
    spl_puts("[ SPL ] image loads at 0x");
    spl_puthex(load);
    spl_puts(" + 0x");
    spl_puthex(size);
    spl_puts(", DRAM ends at 0x");
    spl_puthex(dram_top);
    spl_puts("\r\n");
    spl_load_failed("image does not fit into DRAM", load);
  }

  // The entry point: mkimage without -e writes entry = the -a load address
  // (tools/mkimage.c), so entry == load for every image of this build. A
  // hand-made image can say otherwise, and jumping outside the payload the SPL
  // copied is a hang with no diagnostic - hence the check.
  if (entry == 0)
    entry = load;
  if ((entry & 3) != 0 || entry < load || entry >= load + size) {
    spl_puts("[ SPL ] image entry 0x");
    spl_puthex(entry);
    spl_puts(" is outside the payload 0x");
    spl_puthex(load);
    spl_puts(" .. 0x");
    spl_puthex(load + size);
    spl_puts("\r\n");
    spl_load_failed("image entry point makes no sense", entry);
  }

  spl_puts("[ SPL ] loading \"");
  for (uint32_t i = 0; i < sizeof(header->name) && header->name[i] != 0; i++)
    spl_putc((char)header->name[i]);
  spl_puts("\" 0x");
  spl_puthex(size);
  spl_puts(" bytes to 0x");
  spl_puthex(load);
  spl_puts("\r\n");

  // The image starts at byte 64 of the sector the header was read from, so
  // the first 448 payload bytes are already in sHeader; the sectors behind it
  // go straight into DRAM. The last read is rounded up to a sector, and the
  // slop past "size" lands in the application's .bss, which boot.S zeroes
  // before anything reads it.
  {
    uint8_t* dest = (uint8_t*)load;
    const uint32_t head_bytes = UIMAGE_SECTOR_SIZE - UIMAGE_HDR_SIZE;
    uint32_t rest;

    spl_memcpy(dest, (const uint8_t*)sHeader + UIMAGE_HDR_SIZE,
               size < head_bytes ? size : head_bytes);

    if (size > head_bytes) {
      rest = size - head_bytes;
      sectors = (rest + UIMAGE_SECTOR_SIZE - 1) / UIMAGE_SECTOR_SIZE;
      if (load + head_bytes + sectors * UIMAGE_SECTOR_SIZE > dram_top)
        spl_load_failed("image (rounded to a sector) exceeds DRAM",
                        load + head_bytes + sectors * UIMAGE_SECTOR_SIZE);
      // One MMC read of the whole payload. The card runs at 25 MHz on a 4-bit
      // bus (see fatfs/mmc_sunxi.c's SD_CLK_FAST), i.e. ~12.5 MB/s, so a
      // ~400 KB payload costs about 32 ms. Feeding the watchdog (if armed)
      // on the way in and on the way out bounds a single read at ~5 MiB
      // against spl_wdt_guard()'s 16 s interval; a larger payload needs a read
      // loop with a feed per chunk.
      spl_wdt_feed();
      if (mmc_disk_read(pdrv, (BYTE*)(dest + head_bytes),
                        AWBM_BOARD_APP_SD_SECTOR + 1, sectors) != 0)
        spl_load_failed(pdrv ? "eMMC payload read failed"
                             : "SD card payload read failed",
                        sdmmc_wait_failure());

      spl_wdt_feed();
    }
  }

  spl_puts("[ SPL ] entry 0x");
  spl_puthex(entry);
  spl_puts(", starting it at AArch32 EL3\r\n");

#if AWBM_SPL_RAISES_APP_CPU_FREQ
  // The clock the application starts on: raised here, at the very end, so the
  // boot (DRAM training, the SD reads) stays on the conservative SPL frequency
  // and only the application runs at the frequency that depends on the core
  // rail. set_cpu_pll() moves the core to the oscillator while PLL_CPUX is
  // re-programmed; PLL_CPUX feeds CPU_AXI_CFG only, so the DRAM, MBUS, AHB,
  // APB and the console UART are unaffected and no driver state depends on it.
  spl_puts("[ SPL ] CPU -> ");
  spl_putdec(AWBM_BOARD_APP_CPU_FREQ_MHZ);
  spl_puts(" MHz\r\n");
  set_cpu_pll(AWBM_BOARD_APP_CPU_FREQ_MHZ);
  spl_wdt_feed();
#endif

  spl_enter_el3(entry);
}

// The load of the BROM's boot device (pdrv 0 = the SD slot, 1 = the eMMC):
// no image is read from the other one.
static void load_and_start(uint32_t pdrv, uint32_t dram_size) {
  spl_puts("[ SPL ] ");
  spl_puts(pdrv ? "eMMC: SMHC2, sector " : "SD card: SMHC0, sector ");
  spl_putdec(AWBM_BOARD_APP_SD_SECTOR);
  spl_puts(" (byte 0x");
  spl_puthex(AWBM_BOARD_APP_SD_BYTE);
  spl_puts(")\r\n");

  if (spl_uimage_present(pdrv))
    spl_load_and_start(pdrv, dram_size); // never returns

  spl_load_failed(spl_load_fail_where, spl_load_fail_reason);
}

// ---------------------------------------------------------------------------

void spl_main(void) {
  uint32_t dram_size;
  const struct h616_dram_config* config = h616_dram_get_config();

  // Open the AHB1 and PIO clock gates (ports.c: PSI_AHB1_AHB2_GATING_REG
  // bits 0 and 5) before any pin is touched - accessing a gated Allwinner
  // module can stall the bus. The BROM has booted the card, so the gates
  // are open in practice; this makes the SPL independent of that.
  gpio_init();

  spl_uart_init();
  // AWBM_BOARD_NAME already names the SoC (it is the board's identity, e.g.
  // "OrangePi Zero 3 (Allwinner H618)"), so the banner must not append a chip
  // name: not every board of this family is an H616. The boot source is
  // stated where it is known (the USB-FEL hand-back and the boot_media stamp,
  // below).
  spl_puts("\r\n[ SPL ] " AWBM_BOARD_NAME ", AArch32 EL3\r\n");

  // A watchdog that an earlier stage armed resets the whole system (CFG
  // defaults to "to whole system", manual 3.6.6.12) and its enable bit is
  // documented as R/W1S (manual 3.6.6.13), while the DRAM init and the SD
  // load below together can run for seconds - longer than the 0.5s default
  // interval. Disarm it first; if it cannot be disarmed, spl_wdt_feed() keeps
  // it happy at every stage boundary from here on. Announced first: this is
  // the SPL's first access to the Timer block, whose gate/reset the BROM
  // leaves closed, so a stop here has to name itself (3.5).
  spl_puts("[ SPL ] watchdog: opening the Timer block, reading its state\r\n");
  spl_wdt_guard();

  // Announce BEFORE running it: setup_clocks() writes PRCM, two PLLs and the
  // bus clocks, and a stop inside it must name itself instead of leaving the
  // banner as the last line. The achieved values follow after it.
  spl_puts("[ SPL ] clocks: PLL_CPUX, PLL_PERIPH0, AHB/APB, MBUS\r\n");
  setup_clocks();
  spl_puts("[ SPL ] clocks: CPU ");
  spl_putdec(AWBM_BOARD_SPL_CPU_FREQ_MHZ);
  spl_puts(" MHz, DRAM clock ");
  spl_putdec(AWBM_H616_DRAM_CLK);
  spl_puts(" MHz\r\n");
  spl_wdt_feed();

  dram_size = h616_dram_init();
  if (dram_size < AWBM_BOARD_DRAM_SIZE_MIN) {
    spl_puts("[ SPL ] DRAM probe found ");
    spl_putdec(dram_size >> 20);
    spl_puts(" MiB, this build needs ");
    spl_putdec(AWBM_BOARD_DRAM_SIZE_MIN >> 20);
    spl_puts(" MiB\r\n");
    spl_fatal("usable DRAM too small", dram_size);
  }

  spl_puts("[ SPL ] DRAM: ");
  spl_putdec(dram_size >> 20);
  spl_puts(" MiB, ");
  spl_putdec(config->bus_full_width ? 32 : 16);
  spl_puts(" bit, ");
  spl_putdec(config->ranks);
  spl_puts(" rank(s), columns ");
  spl_putdec(config->cols);
  spl_puts(", rows ");
  spl_putdec(config->rows);
  spl_puts("\r\n");

  // Loaded over USB: the BROM's FEL loop is waiting; hand the board back with
  // the DRAM live instead of touching the storage controllers.
  if (spl_booted_from_fel()) {
    spl_puts("[ SPL ] booted over USB: DRAM live, back to the BROM\r\n");
    spl_hand_back();
  }

  // The BROM stamped the device it loaded this image from into the head's
  // boot_media byte (0x28, struct boot_file_head): 0 = the SD slot, 2 = the
  // eMMC, bit 4 set = the image sat at the BROM's high SPL offset (sector
  // 512); 1 = NAND, 3 = SPI. u-boot's arch/arm/mach-sunxi/board.c
  // sunxi_get_boot_source() reads the same byte. The application image is
  // loaded from that device only.
  uint32_t boot_media = (uint32_t)((const uint8_t*)spl_head)[0x28];
  uint32_t pdrv;

  switch (boot_media) {
  case 0x00: // MMC0, the SD slot, low SPL offset
  case 0x10: // MMC0, high SPL offset
    pdrv = 0;
    spl_puts("[ SPL ] boot source: SD card, SMHC0 (boot_media 0x");
    spl_puthex(boot_media);
    spl_puts(")\r\n");
    break;
  case 0x02: // MMC2, the eMMC, low SPL offset
  case 0x12: // MMC2, high SPL offset
    pdrv = 1;
    spl_puts("[ SPL ] boot source: eMMC, SMHC2 (boot_media 0x");
    spl_puthex(boot_media);
    spl_puts(")\r\n");
    break;
  default:
    // NAND, SPI or a value this SPL does not know: the framework has no
    // image slot for it.
    spl_puts("[ SPL ] boot source 0x");
    spl_puthex(boot_media);
    spl_puts(": not an SD or eMMC boot, back to the BROM\r\n");
    spl_hand_back();
  }

  spl_wdt_feed();
  load_and_start(pdrv, dram_size);

  spl_fatal("load_and_start returned", 0);
}

#endif // AWBM_PLATFORM_h616

