#include <stdio.h>
#include <stdlib.h>

#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "ports.h"
#include "rtc.h"

/* The fatfs disk dispatch splits the drives between the SD/MMC backend
 * (fatfs/mmc_sunxi.c -> mmc_disk_*, drives 0 and 1) and the USB mass
 * storage backend (usb.c -> usb_disk_*, one drive per host port). Both
 * platforms build a USB host stack now, so the split applies to both. */
#if defined(AWBM_PLATFORM_h3) || defined(AWBM_PLATFORM_h616)
#define AWBM_HAS_USB_STORAGE
#endif

FATFS Fatfs;

#ifdef AWBM_PLATFORM_h616
// The card-detect line of the H616 SD socket is PF6 (input, active low -
// same convention as on the H3, see the get_pin_data(PORTF, 6) below).
// All PF pins come up with mux 7 ("IO Disable", PF_CFG0 reset value
// 0x07777777), so the pin must be turned into a pull-up input before it can
// be read at all. The SD function pins themselves (PF0..PF5 = SDC0_D1, D0,
// CLK, CMD, D3, D2, function 2) are configured by the SMHC driver
// (fatfs/mmc_sunxi.c, init_port()), which runs from disk_initialize().
static void sd_cd_pin_init (void)
{
  set_pin_mode (PORTF, 6, 0);           // 0 = input
  set_pin_pull (PORTF, 6, PIO_PULL_UP);
}
#else
static void sd_cd_pin_init (void)
{
}
#endif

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

  DSTATUS st = disk_initialize(0);
  if (st != 0)
    return st;
  printf("SD initialized\n");
  f_mount(&Fatfs, "/sd", 0);
  return 0;
}

int fs_deinit(void)
{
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

  if (!detected && !get_pin_data(PORTF, 6)) {
    printf("card in\n");
    if (!fs_init())
      detected = 1;
  } else if (detected && get_pin_data(PORTF, 6)) {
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