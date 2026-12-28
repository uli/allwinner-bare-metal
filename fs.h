#ifdef __cplusplus
extern "C" {
#endif

int fs_init(void);
int fs_deinit(void);
int sd_detect(void);

// BOARD-SPECIFIC (board.h): configure the SD socket's card-detect pin
// (AWBM_BOARD_SDMMC_CD_PORT / _PIN) as an input, so startup() can prepare
// it before the first read. The writes are idempotent, and
// fatfs/mmc_sunxi.c repeats them on the H616.
void sd_cd_pin_init(void);

#ifdef __cplusplus
}
#endif
