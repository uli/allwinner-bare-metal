#ifdef __cplusplus
extern "C" {
#endif

int fs_init(void);
int fs_deinit(void);
int sd_detect(void);

// BOARD-SPECIFIC (board.h): configure the SD socket's card-detect pin
// (AWBM_BOARD_SDMMC_CD_PORT / _PIN) as a pull-up input. It is exported so
// startup() can prepare it before the first read; fatfs/mmc_sunxi.c and
// sd_detect() do the same setup themselves, the writes are idempotent.
// The H3 has its CD pin hard-wired in the H3 code paths, so this is H616
// only.
#ifdef AWBM_PLATFORM_h616
void sd_cd_pin_init(void);
#endif

#ifdef __cplusplus
}
#endif
