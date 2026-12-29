// SPDX-License-Identifier: GPL-2.0+
/*
 * The H3 first stage loader (SPL).
 *
 * The clock bring-up below (clock_set_pll1 / setup_clocks) is adapted from
 * u-boot's arch/arm/mach-sunxi/clock_sun6i.c and the register encoders of
 * clock_sun6i.h for CONFIG_MACH_SUN8I_H3; the uImage header layout mirrors
 * u-boot's include/image.h.
 *
 * (C) Copyright 2007-2012 Allwinner Technology Co., Ltd. (Tom Cubie)
 * (C) Copyright 2013      Luke Kenneth Casson Leighton
 * (C) Copyright 2026      Ulrich Hecht
 */

// The H3 first stage loader (SPL): what the vendor BROM loads from the
// SD-card slot or the eMMC and executes.
//
// Boot chain, off storage, with no U-Boot:
//
//   BROM (AArch32 Secure SVC)  reads 32 KiB from sector
//                       AWBM_BOARD_SPL_SD_SECTOR (byte 8 KiB) of the SD card
//                       (SDMMC0) or the eMMC (MMC2) into SRAM A1 at
//                       AWBM_BOARD_SPL_LOAD_ADDR, stamps the device it used
//                       into the head's boot_media field and jumps to the
//                       image's first instruction, the branch of the
//                       "eGON.BT0" head over into h3_spl_head.S.
//   h3_spl_head.S     stack, console UART, bl spl_main
//   spl_main()          clocks -> DRAM -> the boot device -> load the
//                       application -> spl_enter_app(), i.e. jump to it in
//                       the AArch32 Secure Supervisor mode the BROM left the
//                       core in, MMU and caches off. The H3 application's
//                       boot.S _reset runs there directly (no EL3 hand-off on
//                       the H3).
//
// The application image is loaded from the BROM's boot device only - an SD
// boot never falls back to the eMMC and an eMMC boot never falls back to the
// SD card - and every way out that is not "start the application" is
// spl_return_to_fel(): a SPL that came in over USB (the fel tool rewrites the
// eGON magic, so spl_booted_from_fel() says so) does not touch the storage
// controllers at all - the H3 SD driver's card waits are open-ended - and
// every load failure, device unreachable, no valid image or read error, hands
// the board back to the BROM, which continues its boot scan and ends in its
// USB FEL loop. That is how the README's "sunxi-fel spl ... write ... exe"
// flow works.
//
// The BROM performs no DRAM bring-up, so DRAM init is this file's job
// (h3_dram.c). The clock bring-up follows u-boot's clock_sun6i.c
// (clock_init_safe / clock_init_uart / clock_init_sec / clock_set_pll1) for
// CONFIG_MACH_SUN8I_H3. Constraints of the whole stage: see spl.h.

#ifdef AWBM_PLATFORM_h3

#include "spl.h"

#include "board.h"
#include "h3_spl_ccu.h" // ccu.h, in the SPL's plain-address spelling
#include "h3_dram.h"
#include "ports.h" // gpio_init(): the PIO clock gates
#include "util.h"

// Only for the BYTE / DWORD / DSTATUS types of the SD driver's prototypes.
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

#include <stdint.h>

// fatfs/mmc_sunxi.c, linked into the SPL: the SDMMC0/MMC2 controller driver.
// The SPL calls it directly, no fatfs file system (the application image lives
// in the raw sector rule sdimg writes it to, on the device the BROM booted
// from).
DSTATUS mmc_disk_initialize(BYTE pdrv);
DSTATUS mmc_disk_read(BYTE pdrv, BYTE* buff, DWORD sector, UINT count);

#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))
#define clrbits_le32(addr, mask) wr32(addr, rd32(addr) & ~(uint32_t)(mask))

// ---------------------------------------------------------------------------
// The head of this image, the first 96 bytes of the SPL in SRAM A1
// (h3_spl_head.S). The BROM compares its 8 magic bytes with "eGON.BT0" before
// it executes the image, and the fel tool rewrites them when it loads an SPL
// over USB, so a magic that is not "eGON.BT0" says the BROM did not call this
// (it came in over USB).
// ---------------------------------------------------------------------------

static uint32_t spl_booted_from_fel(void) {
  static const char egon_magic[] = "eGON.BT0"; // struct boot_file_head, 0x04

  for (uint32_t i = 0; i < sizeof(egon_magic) - 1; i++)
    if (spl_head[4 + i] != egon_magic[i])
      return 1;
  return 0;
}

// The way out that is not "start the application": let the console drain and
// branch back into the BROM's boot scan, which ends in its USB FEL loop.
// Never returns.
static void spl_hand_back(void) __attribute__((noreturn));

static void spl_hand_back(void) {
  // Let the last line leave the UART before the BROM takes the hardware back.
  udelay(1000);
  spl_return_to_fel();
}

// The end of a load that produced no application: report where the load
// failed and hand the board back to the BROM. Never returns.
static void spl_load_failed(const char* where, uint32_t reason)
  __attribute__((noreturn));

static void spl_load_failed(const char* where, uint32_t reason) {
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
// Clock bring-up (the sequence of u-boot's clock_init_safe() /
// clock_init_sec() for CONFIG_MACH_SUN8I_H3, arch/arm/mach-sunxi/
// clock_sun6i.c). The BROM leaves the clock tree at its reset state, i.e.
// everything runs off the 24 MHz oscillator, far too slow for the DRAM
// training and the SD polling loops.
//
// CPU PLL to AWBM_BOARD_SPL_CPU_FREQ_MHZ, PLL_PERIPH0 (u-boot's "PLL6") to the
// SoC's register value, then the bus clocks and the security switches. The CPU
// clock is raised a second time to AWBM_BOARD_APP_CPU_FREQ_MHZ right before
// the hand-off. The console UART's APB2 clock is opened by spl_uart_init(); it
// deliberately stays on the 24 MHz oscillator, so one UART divisor serves the
// SPL and the framework.
// ---------------------------------------------------------------------------

// clock_sun6i.h field encoders.
#define AXI_DIV_3 2
#define AXI_DIV_SHIFT 0
#define ATB_DIV_2 1
#define ATB_DIV_SHIFT 8
#define CPU_CLK_SRC_SHIFT 16
#define CPU_CLK_SRC_OSC24M 1
#define CPU_CLK_SRC_PLL1 2
#define CCM_PLL1_CTRL_M(n) ((((n)-1) & 0x3) << 0)
#define CCM_PLL1_CTRL_K(n) ((((n)-1) & 0x3) << 4)
#define CCM_PLL1_CTRL_N(n) ((((n)-1) & 0x1f) << 8)
#define CCM_PLL1_CTRL_EN (0x1 << 31)
#define PLL6_CFG_DEFAULT 0x90041811 // 600 MHz
#define CCM_PLL6_CTRL_LOCK (1 << 28)
#define AHB1_ABP1_DIV_DEFAULT 0x00003180 // AHB1=PLL6/3, APB1=AHB1/2
#define MBUS_CLK_DEFAULT 0x81000003      // PLL6 / 4
#define CCM_SEC_SWITCH_MBUS_NONSEC (1 << 2)
#define CCM_SEC_SWITCH_BUS_NONSEC (1 << 1)
#define CCM_SEC_SWITCH_PLL_NONSEC (1 << 0)
#define PRCM_SEC_SWITCH_APB0_CLK_NONSEC (0x1 << 0)
#define PRCM_SEC_SWITCH_PLL_CFG_NONSEC (0x1 << 1)
#define PRCM_SEC_SWITCH_PWR_GATE_NONSEC (0x1 << 2)

// The SPL frequency has to be a multiple of the 24 MHz oscillator for the
// PLL1 factor N (MHz / 24) to be exact; a board file cannot select an
// unsupported clock silently.
#if AWBM_BOARD_SPL_CPU_FREQ_MHZ % 24 != 0
#error "AWBM_BOARD_SPL_CPU_FREQ_MHZ must be a multiple of 24 MHz"
#endif
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 && AWBM_BOARD_APP_CPU_FREQ_MHZ % 24 != 0
#error "AWBM_BOARD_APP_CPU_FREQ_MHZ must be 0 or a multiple of 24 MHz"
#endif
// 1 = the application frequency differs from the SPL's, so PLL_CPUX has to be
// re-programmed before the hand-off to the application.
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 &&                                     \
    AWBM_BOARD_APP_CPU_FREQ_MHZ != AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_SPL_RAISES_APP_CPU_FREQ 1
#else
#define AWBM_SPL_RAISES_APP_CPU_FREQ 0
#endif

// PLL1 = 24 MHz * n * k / m (u-boot clock_set_pll1(): k/m from the target,
// n = clk / (24 MHz * k / m)). The frequency is a board constant at every call
// site, so k, m and n are compile-time constants and the division folds - the
// SPL links no libgcc, whose division helper a variable divisor would pull in.
// inline + a constant argument makes that folding reliable.
static inline void clock_set_pll1(uint32_t mhz) {
  // u-boot clock_set_pll1(): k/m from the target (k=2 above 1152 MHz with
  // m=1; k=4/m=2 between 768 and 1152; k=1/m=1 at or below 768), so the
  // effective multiplication is n*2 above 768 MHz and n at or below it.
  const uint32_t k = (mhz > 1152) ? 2 : ((mhz > 768) ? 4 : 1);
  const uint32_t m = (mhz > 768 && mhz <= 1152) ? 2 : 1;
  const uint32_t n = mhz * m / (24 * k);
  const uint32_t val =
      CCM_PLL1_CTRL_EN | CCM_PLL1_CTRL_N(n) | CCM_PLL1_CTRL_K(k) |
      CCM_PLL1_CTRL_M(m);

  // Switch the CPU clock to the oscillator first, so the core never runs on an
  // unlocked PLL (u-boot clock_set_pll1()).
  wr32(CPUX_AXI_CFG,
       (AXI_DIV_3 << AXI_DIV_SHIFT) | (ATB_DIV_2 << ATB_DIV_SHIFT) |
           (CPU_CLK_SRC_OSC24M << CPU_CLK_SRC_SHIFT));

  wr32(PLL_CPUX_CTRL, val);
  udelay(200);

  wr32(CPUX_AXI_CFG,
       (AXI_DIV_3 << AXI_DIV_SHIFT) | (ATB_DIV_2 << ATB_DIV_SHIFT) |
           (CPU_CLK_SRC_PLL1 << CPU_CLK_SRC_SHIFT));
}

static void setup_clocks(void) {
  clock_set_pll1(AWBM_BOARD_SPL_CPU_FREQ_MHZ);

  // PLL_PERIPH0 (u-boot's PLL6, the parent of the bus clocks): the register
  // value of the SoC, then wait for LOCK (bounded; the SPL has no timer).
  wr32(PLL_PERIPH0_CTRL, PLL6_CFG_DEFAULT);
  for (uint32_t i = 0; i < 40000000u; i++)
    if (rd32(PLL_PERIPH0_CTRL) & CCM_PLL6_CTRL_LOCK)
      break;
  if (!(rd32(PLL_PERIPH0_CTRL) & CCM_PLL6_CTRL_LOCK))
    spl_fatal("PLL_PERIPH0 never locked", rd32(PLL_PERIPH0_CTRL));

  // CPU/AXI, AHB1/APB1 factors and the MBUS clock source: u-boot's
  // clock_sun6i.h defaults (AHB1_ABP1_DIV_DEFAULT, MBUS_CLK_DEFAULT for
  // SUN8I). h3_dram.c's mctl_sys_init() opens the MCTL clock and reset.
  wr32(AHB1_APB1_CFG, AHB1_ABP1_DIV_DEFAULT);
  wr32(MBUS_CLK, MBUS_CLK_DEFAULT);

  // The security switches (u-boot clock_init_sec() for MACH_SUNXI_H3_H5):
  // make the CCU and PRCM blocks reachable from the non-secure state. The SPL
  // runs secure, so this is for the application and for any later stage.
  setbits_le32(CCU_SEC_SWITCH, CCM_SEC_SWITCH_MBUS_NONSEC |
                                   CCM_SEC_SWITCH_BUS_NONSEC |
                                   CCM_SEC_SWITCH_PLL_NONSEC);
  setbits_le32(PRCM_SEC_SWITCH, PRCM_SEC_SWITCH_APB0_CLK_NONSEC |
                                    PRCM_SEC_SWITCH_PLL_CFG_NONSEC |
                                    PRCM_SEC_SWITCH_PWR_GATE_NONSEC);
}

// ---------------------------------------------------------------------------
// Application load (the storage-boot path).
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

  if (mmc_disk_initialize(pdrv) != 0) {
    spl_load_fail_where =
        pdrv ? "eMMC init failed" : "SD card init failed (no card?)";
    spl_load_fail_reason = 0;
    spl_puts("[ SPL ] ");
    spl_puts(spl_load_fail_where);
    spl_puts("\r\n");
    return 0;
  }

  if (mmc_disk_read(pdrv, sHeader, AWBM_BOARD_APP_SD_SECTOR, 1) != 0) {
    spl_load_fail_where =
        pdrv ? "eMMC header read failed" : "SD card header read failed";
    spl_load_fail_reason = 0;
    spl_puts("[ SPL ] ");
    spl_puts(spl_load_fail_where);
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

  // The entry point: mkimage without -e writes entry = the -a load address, so
  // entry == load for every image of this build. A hand-made image can say
  // otherwise, and jumping outside the payload the SPL copied is a hang with no
  // diagnostic - hence the check.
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

  // The image starts at byte 64 of the sector the header was read from, so the
  // first 448 payload bytes are already in sHeader; the sectors behind it go
  // straight into DRAM.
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
      if (mmc_disk_read(pdrv, (BYTE*)(dest + head_bytes),
                        AWBM_BOARD_APP_SD_SECTOR + 1, sectors) != 0)
        spl_load_failed(pdrv ? "eMMC payload read failed"
                             : "SD card payload read failed",
                        0);
    }
  }

  spl_puts("[ SPL ] entry 0x");
  spl_puthex(entry);
  spl_puts(", starting it in Secure SVC mode\r\n");

#if AWBM_SPL_RAISES_APP_CPU_FREQ
  // The clock the application starts on: raised here, at the very end, so the
  // boot (DRAM training, the SD reads) stays on the conservative SPL frequency.
  // clock_set_pll1() moves the core to the oscillator while PLL_CPUX is
  // re-programmed; PLL_CPUX feeds CPUX_AXI_CFG only, so the DRAM, MBUS, AHB,
  // APB and the console UART are unaffected.
  spl_puts("[ SPL ] CPU -> ");
  spl_putdec(AWBM_BOARD_APP_CPU_FREQ_MHZ);
  spl_puts(" MHz\r\n");
  clock_set_pll1(AWBM_BOARD_APP_CPU_FREQ_MHZ);
#endif

  spl_enter_app(entry);
}

// The load of the BROM's boot device (pdrv 0 = the SD slot, 1 = the eMMC):
// no image is read from the other one.
static void load_and_start(uint32_t pdrv, uint32_t dram_size) {
  spl_puts("[ SPL ] ");
  spl_puts(pdrv ? "eMMC: MMC2, sector " : "SD card: SDMMC0, sector ");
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
  const struct h3_dram_config* config = h3_dram_get_config();

  // Open the PIO clock gates (ports.c: BUS_CLK_GATING2 bit5, the R_PIO APB0
  // gate) before any pin is touched - accessing a gated Allwinner module can
  // stall the bus.
  gpio_init();

  spl_uart_init();
  // AWBM_BOARD_NAME already names the SoC, so the banner must not append a
  // chip name. The boot source is stated where it is known (the USB-FEL
  // hand-back below, the boot_media stamp below that).
  spl_puts("\r\n[ SPL ] " AWBM_BOARD_NAME ", AArch32 Secure SVC\r\n");

  // Announce BEFORE running it: setup_clocks() writes two PLLs and the bus
  // clocks, and a stop inside it must name itself.
  spl_puts("[ SPL ] clocks: PLL_CPUX, PLL_PERIPH0, AHB/APB, MBUS\r\n");
  setup_clocks();
  spl_puts("[ SPL ] clocks: CPU ");
  spl_putdec(AWBM_BOARD_SPL_CPU_FREQ_MHZ);
  spl_puts(" MHz, DRAM clock ");
  spl_putdec(AWBM_H3_DRAM_CLK);
  spl_puts(" MHz\r\n");

  dram_size = h3_dram_init();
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
  spl_putdec(config->dual_rank ? 2 : 1);
  spl_puts(" rank(s), rows ");
  spl_putdec(config->row_bits);
  spl_puts(", banks ");
  spl_putdec(config->bank_bits);
  spl_puts(", page ");
  spl_putdec(config->page_size);
  spl_puts("\r\n");

  // Loaded over USB: the BROM's FEL loop is waiting, the H3 SD driver's card
  // waits are open-ended (a board with no card would hang), so hand the board
  // back with the DRAM live instead of touching the SD controller.
  if (spl_booted_from_fel()) {
    spl_puts("[ SPL ] booted over USB: DRAM live, back to the BROM\r\n");
    spl_hand_back();
  }

  // The BROM stamped the device it loaded this image from into the head's
  // boot_media byte (0x28, struct boot_file_head): 0 = the SD slot, 2 = the
  // eMMC, bit 4 set = the image sat at the BROM's high SPL offset; 1 = NAND,
  // 3 = SPI. u-boot's arch/arm/mach-sunxi/board.c sunxi_get_boot_source()
  // reads the same byte. The application image is loaded from that device
  // only.
  uint32_t boot_media = (uint32_t)((const uint8_t*)spl_head)[0x28];
  uint32_t pdrv;

  switch (boot_media) {
  case 0x00: // MMC0, the SD slot, low SPL offset
  case 0x10: // MMC0, high SPL offset
    pdrv = 0;
    spl_puts("[ SPL ] boot source: SD card, SDMMC0 (boot_media 0x");
    spl_puthex(boot_media);
    spl_puts(")\r\n");
    break;
  case 0x02: // MMC2, the eMMC, low SPL offset
  case 0x12: // MMC2, high SPL offset
    pdrv = 1;
    spl_puts("[ SPL ] boot source: eMMC, MMC2 (boot_media 0x");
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

  load_and_start(pdrv, dram_size);

  spl_fatal("load_and_start returned", 0);
}

#endif // AWBM_PLATFORM_h3
