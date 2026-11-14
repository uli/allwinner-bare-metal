/*
 * fatfs disk dispatch for the H616 - EMPTY ON PURPOSE.
 *
 * This file used to provide the disk_status / disk_initialize / disk_read /
 * disk_write / disk_ioctl entry points that fatfs/ff.c calls, mapped
 * straight onto the SMHC backend fatfs/mmc_sunxi.c, because the H616 build
 * linked neither lib-h3 (which supplies that glue on the H3, with a block
 * cache and a dispatch to the USB mass-storage backend) nor the USB host
 * stack.
 *
 * That is no longer true: the H616 build has a USB host stack now (OHCI on
 * the three host ports, see usb.c and configure.sh), so the fatfs disk
 * dispatch lives in fs.c on *both* platforms:
 *
 *   fs.c, guarded by AWBM_HAS_USB_STORAGE
 *     pdrv 0, 1        -> mmc_disk_*   (fatfs/mmc_sunxi.c)
 *     pdrv 2, 3, 4     -> usb_disk_*   (usb.c, one drive per host port)
 *
 * Keeping the definitions here as well would give five duplicate symbols in
 * every H616 link, so they are gone and the file is out of the H616 SOURCES
 * list. It is left in the tree as a comment-only translation unit (it
 * defines no symbol, so it cannot collide with fs.c) to record why the
 * platform-specific glue file is not needed any more.
 *
 * disk_timerproc() is provided by fatfs/mmc_sunxi.c on both platforms.
 */

/* Keeps the file a strictly conforming translation unit if it is ever
 * compiled: a TU must contain at least one declaration. */
typedef int awbm_diskio_h616_is_empty_on_purpose_t;

