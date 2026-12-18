/*
 * Not built. The fatfs disk_status / disk_initialize / disk_read / disk_write
 * / disk_ioctl entry points that fatfs/ff.c calls are provided by fs.c on
 * both platforms (see AWBM_HAS_USB_STORAGE there):
 *
 *   pdrv 0, 1        -> mmc_disk_*   (fatfs/mmc_sunxi.c)
 *   pdrv 2, 3, 4     -> usb_disk_*   (usb.c, one drive per host port)
 *
 * Defining them here as well would add five duplicate symbols to the link.
 *
 * disk_timerproc() is provided by fatfs/mmc_sunxi.c on both platforms.
 */

/* Keeps the file a strictly conforming translation unit if it is ever
 * compiled: a TU must contain at least one declaration. */
typedef int awbm_diskio_h616_is_empty_on_purpose_t;

