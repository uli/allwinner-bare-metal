#include <stdio.h>
#include <stdlib.h>

#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "ports.h"
#include "board.h"  // BOARD-SPECIFIC: SD card-detect pin and polarity
#include "rtc.h"

/* The fatfs disk dispatch splits the drives between the SD/MMC backend
 * (fatfs/mmc_sunxi.c -> mmc_disk_*, drives 0 and 1) and the USB mass
 * storage backend (usb.c -> usb_disk_*, one drive per host port). */
#if defined(AWBM_PLATFORM_h3) || defined(AWBM_PLATFORM_h616)
#define AWBM_HAS_USB_STORAGE
#endif

#if defined(LIBH3_MMC) && AWBM_BOARD_HAS_EMMC
#warning "This board has eMMC but LIBH3_MMC=1 selects the lib-h3 MMC driver, which drives the SD slot only; reconfigure with LIBH3_MMC=off so fatfs/mmc_sunxi.c (which also drives the eMMC) is built."
#endif

FATFS Fatfs;
FATFS EmmcFs;

// FF_MULTI_PARTITION needs this table to map a logical drive to a physical
// drive. The framework binds logical drive N to physical drive N (the same
// split the disk_* dispatch below uses: 0,1 = SD/eMMC, 2..5 = USB host ports),
// and pt=0 keeps FatFs' automatic partition detection, i.e. the behaviour it
// had before FF_MULTI_PARTITION was enabled.
#if FF_MULTI_PARTITION
PARTITION VolToPart[] = {
	{0, 0},		// /sd
	{1, 0},		// /emmc
	{2, 0},		// /usb0
	{3, 0},		// /usb1
	{4, 0},		// /usb2
	{5, 0},		// /usb3
};
#endif

// BOARD-SPECIFIC (board.h): the SD socket's card-detect pin and its
// polarity (AWBM_BOARD_SDMMC_CD_ACTIVE_LOW); a slot without a detect switch
// sets AWBM_BOARD_SDMMC_CD_ENABLED to 0 and then always reports a card.
// The H616's PF pins come up with mux 7 ("IO Disable") and float, so there
// the pin has to be turned into a pull-up input before it can be read at
// all; the H3's PF pins come up as inputs and keep their reset pull, so
// the H3 path only muxes.
void sd_cd_pin_init (void)
{
#if AWBM_BOARD_SDMMC_CD_ENABLED
  set_pin_mode (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN,
		0);                     // 0 = input
#ifdef AWBM_PLATFORM_h616
  set_pin_pull (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN,
		PIO_PULL_UP);
#endif
#endif
}

// 1 = a card is in the slot (board polarity taken into account).
static int sd_cd_card_in (void)
{
#if AWBM_BOARD_SDMMC_CD_ENABLED
  int level = get_pin_data (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN);
  return AWBM_BOARD_SDMMC_CD_ACTIVE_LOW ? (level == 0) : (level != 0);
#else
  return 1;
#endif
}

int fs_init(void)
{
  sd_cd_pin_init();

#ifdef LIBH3_MMC
  // lib-h3 driver does not seem to do that
  for (int i = 0; i <= 5; ++i) {
    set_pin_mode(PORTF, i, 2);
    set_pin_pull(PORTF, i, PIO_PULL_UP);
    set_pin_drive(PORTF, i, 2);
  }
#endif

  // The eMMC is soldered down and independent of the SD slot: probe and
  // mount it first, so a board with eMMC but no card still gets /emmc.
  // fs_init() returns the SD slot's status (test.c's "NO CARD" verdict).
#if AWBM_BOARD_HAS_EMMC
  {
    static int emmc_ready;
    if (!emmc_ready) {
      DSTATUS est = disk_initialize(1);
      if (est == 0) {
        emmc_ready = 1;
        // opt=1: mount now and report the real FRESULT, so a non-FAT or
        // raw eMMC is named instead of failing later at first access.
        FRESULT fr = f_mount(&EmmcFs, "/emmc", 1);
        if (fr == FR_OK)
          printf("eMMC: mounted at /emmc\n");
        else if (fr == FR_NO_FILESYSTEM)
          printf("eMMC: no FAT filesystem (raw or non-FAT data)\n");
        else
          printf("eMMC: mount failed (%d)\n", fr);
      } else {
        printf("eMMC: not present or init failed (0x%02x)\n", est);
      }
    }
  }
#endif

  DSTATUS st = disk_initialize(0);
  if (st != 0)
    return st;
  printf("SD initialized\n");
  f_mount(&Fatfs, "/sd", 0);

  return 0;
}

int fs_deinit(void)
{
  // Card-out path: the SD slot's volume. The eMMC is soldered down and stays
  // mounted across card insert/remove cycles.
  f_unmount(0);
  return 0;
}

DWORD get_fattime(void)
{
  return
    ((DWORD)(rtc_get_year() - 1980) << 25) |
    ((DWORD)rtc_get_month() << 21) |
    ((DWORD)rtc_get_day() << 16) |
    ((DWORD)rtc_get_hour() << 11) |
    ((DWORD)rtc_get_minute() << 5) |
    ((DWORD)rtc_get_second() >> 1);
}

void *ff_memalloc(UINT msize)
{
  return malloc(msize);
}

void ff_memfree(void *mblock)
{
  return free(mblock);
}

int sd_detect(void)
{
  static int detected = 0;
  static int cd_pin_ready = 0;

  // sd_cd_pin_init() must have run before the first get_pin_data(): on the
  // H616 the pin is "IO Disabled" out of reset, so it reads as 0 (= "card
  // in") and fs_init() is called with no card present.
  if (!cd_pin_ready) {
    sd_cd_pin_init();
    cd_pin_ready = 1;
  }

  // "cd_high" is the sense line normalized to the board's polarity
  // (board.h): 1 = no card in the slot.
  int cd_high = !sd_cd_card_in();

  if (!detected && !cd_high) {
    printf("card in\n");
    if (!fs_init())
      detected = 1;
  } else if (detected && cd_high) {
    printf("card out\n");
    fs_deinit();
    detected = 0;
  }

  return detected;
}

#ifdef AWBM_HAS_USB_STORAGE

#define FFAPI1(n)             \
  DSTATUS mmc_##n(BYTE pdrv); \
  DSTATUS usb_##n(BYTE pdrv); \
  DSTATUS n(BYTE pdrv)        \
  {                           \
    switch (pdrv) {           \
      case 0:                 \
      case 1:                 \
        return mmc_##n(pdrv); \
      default:                \
        return usb_##n(pdrv); \
    }                         \
  }

FFAPI1(disk_status)
FFAPI1(disk_initialize)

#define FFAPI2(n, t)                                                  \
  DRESULT mmc_##n(BYTE pdrv, t BYTE *buff, DWORD sector, UINT count); \
  DRESULT usb_##n(BYTE pdrv, t BYTE *buff, DWORD sector, UINT count); \
  DRESULT n(BYTE pdrv, t BYTE *buff, DWORD sector, UINT count)        \
  {                                                                   \
    switch (pdrv) {                                                   \
      case 0:                                                         \
      case 1:                                                         \
        return mmc_##n(pdrv, buff, sector, count);                    \
      default:                                                        \
        return usb_##n(pdrv, buff, sector, count);                    \
    }                                                                 \
  }

FFAPI2(disk_read, )
FFAPI2(disk_write, const)

DRESULT mmc_disk_ioctl(BYTE pdrv, BYTE cmd, void *buff);
DRESULT usb_disk_ioctl(BYTE pdrv, BYTE cmd, void *buff);
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
  switch (pdrv) {
    case 0:
    case 1:
      return mmc_disk_ioctl(pdrv, cmd, buff);
    default:
      return usb_disk_ioctl(pdrv, cmd, buff);
  }
}

#else	// no USB storage: only the MMC backend exists

#define FFAPI1(n)             \
  DSTATUS mmc_##n(BYTE pdrv); \
  DSTATUS n(BYTE pdrv)        \
  {                           \
    return mmc_##n(pdrv);     \
  }

FFAPI1(disk_status)
FFAPI1(disk_initialize)

#define FFAPI2(n, t)                                                  \
  DRESULT mmc_##n(BYTE pdrv, t BYTE *buff, DWORD sector, UINT count); \
  DRESULT n(BYTE pdrv, t BYTE *buff, DWORD sector, UINT count)        \
  {                                                                   \
    return mmc_##n(pdrv, buff, sector, count);                        \
  }

FFAPI2(disk_read, )
FFAPI2(disk_write, const)

DRESULT mmc_disk_ioctl(BYTE pdrv, BYTE cmd, void *buff);
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
  return mmc_disk_ioctl(pdrv, cmd, buff);
}

#endif	// AWBM_HAS_USB_STORAGE

// ---------------------------------------------------------------------------
// fs_sys(): install a bootable system image on a device.
//
// dst gets the framework's SD-card layout - an MBR with a single FAT32
// partition starting at 4 MiB, formatted - and the SPL and the uImage are
// copied from src to the sectors they occupy there. src and dst are physical
// drive numbers (the VolToPart mapping above: 0=SD, 1=eMMC, 2..5=USB).
// ---------------------------------------------------------------------------

static DWORD fs_sys_be32(const BYTE* p)
{
  return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | p[3];
}

// Copy count sectors from (src, src_sector) to (dst, dst_sector). The MMC
// backend moves 1..128 sectors per request, so go in 64-sector chunks.
static int fs_sys_copy(int src, int dst, DWORD src_sector, DWORD dst_sector, DWORD count)
{
  BYTE* buf = malloc(64 * 512);
  int res = 0;

  if (!buf)
    return -1;
  while (count) {
    UINT chunk = count > 64 ? 64 : count;
    if (disk_read(src, buf, src_sector, chunk) != RES_OK ||
        disk_write(dst, buf, dst_sector, chunk) != RES_OK) {
      res = -1;
      break;
    }
    src_sector += chunk;
    dst_sector += chunk;
    count -= chunk;
  }
  free(buf);
  return res;
}

int fs_sys(int src, int dst)
{
  // f_mkfs() takes a path and resolves it to a logical drive; these mirror
  // FF_VOLUME_STRS in fatfs/ffconf.h.
  static const char* const paths[FF_VOLUMES] = {
    "/sd", "/emmc", "/usb0", "/usb1", "/usb2", "/usb3"
  };
  const DWORD szt[4] = {100, 0, 0, 0};	// one partition, maximum size
  BYTE hdr[512];
  BYTE saved_pd, saved_pt;
  FRESULT fr;
  DWORD size, sectors;

  if (src < 0 || src >= FF_VOLUMES || dst < 0 || dst >= FF_VOLUMES) {
    printf("fs_sys: drive out of range (%d -> %d)\n", src, dst);
    return -1;
  }
  if (disk_initialize(src) & STA_NOINIT) {
    printf("fs_sys: source drive %d not ready\n", src);
    return -1;
  }
  if (disk_initialize(dst) & STA_NOINIT) {
    printf("fs_sys: target drive %d not ready\n", dst);
    return -1;
  }

  fr = f_fdisk(dst, szt, 0);
  if (fr != FR_OK) {
    printf("fs_sys: f_fdisk(%d) failed (%d)\n", dst, fr);
    return -1;
  }

  // f_mkfs() reads the partition table only when the logical drive is bound to
  // a partition, so bind logical drive dst to its partition 1 for the call and
  // restore the binding afterwards.
  saved_pd = VolToPart[dst].pd;
  saved_pt = VolToPart[dst].pt;
  VolToPart[dst].pd = (BYTE)dst;
  VolToPart[dst].pt = 1;
  fr = f_mkfs(paths[dst], FM_FAT32, 0, 0, 0);
  VolToPart[dst].pd = saved_pd;
  VolToPart[dst].pt = saved_pt;
  if (fr != FR_OK) {
    printf("fs_sys: f_mkfs failed (%d)\n", fr);
    return -1;
  }

  // The SPL is the 32 KiB the BROM loads from AWBM_BOARD_SPL_SD_SECTOR.
  if (fs_sys_copy(src, dst, AWBM_BOARD_SPL_SD_SECTOR, AWBM_BOARD_SPL_SD_SECTOR, 64)) {
    printf("fs_sys: SPL copy failed\n");
    return -1;
  }
  if (disk_read(src, hdr, AWBM_BOARD_APP_SD_SECTOR, 1) != RES_OK) {
    printf("fs_sys: uImage header read failed\n");
    return -1;
  }
  if (fs_sys_be32(hdr) != 0x27051956u) {
    printf("fs_sys: source has no uImage\n");
    return -1;
  }
  size = fs_sys_be32(hdr + 12);
  if (size == 0 || (size & 0xf0000000u)) {
    printf("fs_sys: uImage size makes no sense\n");
    return -1;
  }
  // The image is a 64-byte header plus the payload, rounded up to a sector.
  sectors = (64 + size + 511) / 512;
  if (fs_sys_copy(src, dst, AWBM_BOARD_APP_SD_SECTOR, AWBM_BOARD_APP_SD_SECTOR, sectors)) {
    printf("fs_sys: uImage copy failed\n");
    return -1;
  }

  return 0;
}
