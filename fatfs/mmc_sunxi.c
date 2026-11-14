/*------------------------------------------------------------------------/
/  sunxi MMCv3/SDv1/SDv2 (in native mode) control module
/-------------------------------------------------------------------------/
/
/  Copyright (C) 2012, ChaN, all right reserved.
/  Copyright (C) 2019 Ulrich Hecht
/
/ * This software is a free software and there is NO WARRANTY.
/ * No restriction on use. You can use, modify and redistribute it for
/   personal, non-profit or commercial products UNDER YOUR RESPONSIBILITY.
/ * Redistributions of source code must retain the above copyright notice.
/-------------------------------------------------------------------------*/

//#define DEBUG_SDMMC
//#define DEBUG_READ_FIRST_BLOCK

#include "ff.h"
#include "diskio.h"		/* Common include file for FatFs and disk I/O layer */

/* MMC card type flags (MMC_GET_TYPE) */
#define CT_MMC         0x01            /* MMC ver 3 */
#define CT_SD1         0x02            /* SD ver 1 */
#define CT_SD2         0x04            /* SD ver 2 */
#define CT_SDC         (CT_SD1|CT_SD2) /* SD */
#define CT_BLOCK       0x08            /* Block addressing */

/*-------------------------------------------------------------------------*/
/* Platform dependent macros and functions needed to be modified           */
/*-------------------------------------------------------------------------*/

#include "../ports.h"
#include "../system.h"
#include "../ccu.h"
#include "../util.h"
#include <stdio.h>
#ifdef AWBM_PLATFORM_h616
// BOARD-SPECIFIC: which SMHC instance carries the SD slot, which pins it
// uses, and where the card-detect switch is.
#include "../board.h"
#endif

#ifdef DEBUG_SDMMC
#define debug printf
#else
#define debug(...)
#endif

// Base address of SDMMC controllers
#ifdef AWBM_PLATFORM_h3
#define SUNXI_SD_BASE_BASE	0x01c0f000
#elif defined(AWBM_PLATFORM_h616)
// H616: SMHC0/1/2 at 0x04020000 / +0x1000 (manual 3.1, 5.3.6). The
// register layout is the same as on the H3 for everything this driver
// uses: CTRL 0x00 (bit31 FIFO_AC_MOD, bit1 FIFO_RST, bit0 SOFT_RST),
// CLKDIV 0x04 (bit16 CCLK_ENB, bits7:0: card clock = SCLK/(2*n)),
// TMOUT 0x08, CTYPE 0x0c, BLKSIZ 0x10, BYTCNT 0x14, CMD 0x18 (bit31 LOAD,
// bit21 change-clock, bit15 init-sequence, bit13 wait-pre-over, bit12
// auto-stop, bit11 stream, bit10 write, bit9 data, bit8 CRC check, bit7
// long response, bit6 response, bits5:0 index), CMDARG 0x1c, RESP0 0x20,
// INTMASK 0x30, RINTSTS 0x38 (bit2 CMD_DONE, bit3 DATA_OVER, bit14
// AUTO_CMD_DONE), STATUS 0x3c (bit2 FIFO_EMPTY, bit3 FIFO_FULL, bit9
// CARD_BUSY, bit10 FSM_BUSY), FIFO 0x200.
#define SUNXI_SD_BASE_BASE	0x04020000
#else
#error "unsupported platform"
#endif
// Base address of SDMMC controller n
#define SUNXI_SD_BASE(n)	(SUNXI_SD_BASE_BASE + 0x1000 * (n))

// Which SMHC instance the board's SD slot is wired to. BOARD-SPECIFIC
// (board.h): the OrangePi Zero2 has it on mmc0 = SMHC0 (dts "&mmc0", pins
// PF0..PF5, clock SMHC0_CLK_REG at CCU+0x830, gate SMHC_BGR_REG bit0/bit16).
// Everything below - the register macros (called with the controller
// number), SDMMC_CLK_REG = SMHC0_CLK_REG and the gate writes in init_port()
// - is SMHC0, so a board whose slot is mmc1/mmc2 has to adapt the pins
// (PG/PC groups), the clock register and the gate bits as well; the #error
// below stops the build before that silently goes wrong.
#ifdef AWBM_PLATFORM_h616
#define SDMMC_CONTROLLER	AWBM_BOARD_SDMMC_CONTROLLER
#if AWBM_BOARD_SDMMC_CONTROLLER != 0
#error "This driver drives SMHC0 only: move the slot to mmc0 on the board, or adapt the pins, SMHC0_CLK_REG and the SMHC_BGR_REG gate bits."
#endif
#else
#define SDMMC_CONTROLLER	0
#endif

#define SUNXI_SD_CTRL(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x000)
#define SUNXI_SD_CLKDIV(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x004)
#define SUNXI_SD_TMOUT(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x008)
#define SUNXI_SD_CTYPE(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x00c)
#define SUNXI_SD_BLKSIZ(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x010)
#define SUNXI_SD_BYTCNT(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x014)
#define SUNXI_SD_CMD(n)		*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x018)
#define SUNXI_SD_CMDARG(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x01c)
#define SUNXI_SD_RESP0(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x020)
#define SUNXI_SD_RINTSTS(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x038)
#define SUNXI_SD_STATUS(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x03c)
#define SUNXI_SD_FIFO(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x200)

// Flags for SUNXI_SD_CMD(n) registers
#define SUNXI_MMC_CMD_DATA_EXPIRE	BIT(9)
#define SUNXI_MMC_CMD_WRITE		BIT(10)
#define SUNXI_MMC_CMD_AUTO_STOP		BIT(12)
#define SUNXI_MMC_CMD_WAIT_PRE_OVER	BIT(13)

// Flags for SUNXI_SD_STATUS(n) registers
#define SUNXI_MMC_STATUS_FIFO_EMPTY	BIT(2)
#define SUNXI_MMC_STATUS_FIFO_FULL	BIT(3)
#define SUNXI_MMC_STATUS_CARD_DATA_BUSY	BIT(9)
#define SUNXI_MMC_STATUS_FSM_BUSY	BIT(10)

// Flags for SUNXI_SD_RINTSTS(n) registers
#define SUNXI_MMC_RINT_COMMAND_DONE		BIT(2)
#define SUNXI_MMC_RINT_DATA_OVER		BIT(3)
#define SUNXI_MMC_RINT_AUTO_COMMAND_DONE	BIT(14)

#define OCR_HCS		0x40000000
#define OCR_BUSY	0x80000000

// Acceptable card voltages
#define MMC_VDD_32_33	0x00100000
#define MMC_VDD_33_34	0x00200000

// The SD/MMC card-clock source register:
//   bit31  SCLK_GATING  (1 = clock on)
//   25:24  CLK_SRC_SEL  (0 = OSC24M, 1 = PLL_PERI0(2X), 2 = PLL_PERI1(2X))
//   N      divider 1/2/4/8
//   M      divider 1..16 (M = field + 1)
// -> SCLK = 24 MHz / M / N, and SMHC_CLKDIV divides that again by 2 * div.
// The H3 has N at bits 17:16 and M at bits 5:4, the H616 has N at bits 9:8
// and M at bits 3:0 (H616 manual 3.3.5.77, H3 datasheet 4.5.2.10) - so the
// shifts are platform-specific.
#ifdef AWBM_PLATFORM_h3
#define SDMMC_CLK_REG		SDMMC0_CLK		// CCU + 0x088
#define CCU_MMC_CLK_ENABLE		BIT(31)
#define CCU_MMC_CLK_SRC(n)		((n) << 24)
#define CCU_MMC_CLK_DIV_N(n)		((n) << 16)
#define CCU_MMC_CLK_DIV_M(n)		((n) << 0)
// 24 MHz / 15 / 4 = 400 kHz, the SD initialization-mode limit
#define SDMMC_CLK_INIT		0x8002000e
#elif defined(AWBM_PLATFORM_h616)
#define SDMMC_CLK_REG		SMHC0_CLK_REG		// CCU + 0x830
#define CCU_MMC_CLK_ENABLE		BIT(31)
#define CCU_MMC_CLK_SRC(n)		((n) << 24)
#define CCU_MMC_CLK_DIV_N(n)		((n) << 8)
#define CCU_MMC_CLK_DIV_M(n)		((n) << 0)
// The newer SoCs put N at bits 9:8 and M at bits 3:0, and the mmc clock has a
// *fixed* post-divider of 2 that software cannot change: the kernel describes
// this clock as SUNXI_CCU_MP_WITH_MUX_GATE_POSTDIV(mmc0_clk, ..., 0x830,
// M 0:4, P 8:2, mux 24:2, gate 31, fixed_post_div = 2) (ccu-sun50i-h616.c),
// and ccu_mp.c computes  rate = parent / 2^P / M / fixed_post_div.
// OSC24M / 2^1 / 15 / 2 = 400 kHz, the SD identification-mode limit
#define SDMMC_CLK_INIT		0x8000010e
#endif

// The "turn the card clock off, reprogram source + dividers, turn it back
// on" helper. H3-ONLY on purpose: its single call site is the
// "#ifdef AWBM_PLATFORM_h3" block of init_port() below (the H3 has always
// run the card at 24 MHz, initialization included), while the H616 branch
// drives the SMHC card clock through sd_set_clock() underneath, which keeps
// the clock source under software control and applies the divider with the
// "update clock" command. Compiling this helper for the H616 therefore
// leaves it unreferenced (-Wunused-function) and puts dead code in the
// image; the H3 build sees exactly what it always saw.
#ifdef AWBM_PLATFORM_h3
static void sd_change_clock(DWORD div)
{
	debug("%s\n", __FUNCTION__);

	// Turn off clock
	SUNXI_SD_CLKDIV(0) = 0;

	SUNXI_SD_CMD(0) = 0x80202000;	// change clock
	while (SUNXI_SD_CMD(0) & 0x80000000) {
		// wait
		// XXX: timeout!
	}
	SUNXI_SD_RINTSTS(0) = SUNXI_SD_RINTSTS(0);	// clear interrupts
	debug("off\n");

	// Set clock source and dividers
	// 24 MHz ought to be enough for everyone.
	// (The H3 uses this 400 kHz state as the initialization clock; see
	//  init_port() - the H616 branch switches to a higher clock once the
	//  card has been identified.)
	SDMMC_CLK_REG = CCU_MMC_CLK_ENABLE |
		     CCU_MMC_CLK_SRC(0) |	// OSC24M
		     CCU_MMC_CLK_DIV_N(0) |
		     CCU_MMC_CLK_DIV_M(0);	// dividers 1/1

	// Turn clock back on
	SUNXI_SD_CLKDIV(0) = 0x10000 | div;

	SUNXI_SD_CMD(0) = 0x80202000;	// change clock
	while (SUNXI_SD_CMD(0) & 0x80000000) {
		// wait
		// XXX: timeout!
	}
	SUNXI_SD_RINTSTS(0) = SUNXI_SD_RINTSTS(0);	// clear interrupts
}
#endif	// AWBM_PLATFORM_h3

#ifdef AWBM_PLATFORM_h616
// Program the SMHC card clock:
//   clkreg -> SMHC0_CLK_REG (SCLK = 24 MHz / M / N, bit31 = SCLK_GATING)
//   div    -> SMHC_CLKDIV (card clock = SCLK / (2 * div), 0 = no division;
//            bit16 = CCLK_ENB turns the card clock on)
// Writing the "change clock" command (bit 21 of SMHC_CMD) is what makes the
// controller apply the new divider; the clock is off while the source is
// changed (this mirrors what sd_change_clock() above - compiled for the H3
// only, see the guard there - does, with the clock source left under
// software control).
static void sd_set_clock(DWORD clkreg, DWORD div)
{
	debug("%s clkreg %08X div %d\n", __FUNCTION__, clkreg, div);

	SUNXI_SD_CLKDIV(0) = 0;		// card clock off
	SUNXI_SD_CMD(0) = 0x80202000;	// apply, no command sent
	while (SUNXI_SD_CMD(0) & 0x80000000)	// XXX: timeout!
		;

	SDMMC_CLK_REG = clkreg;

	SUNXI_SD_CLKDIV(0) = 0x10000 | div;	// CCLK_ENB | divider
	SUNXI_SD_CMD(0) = 0x80202000;
	while (SUNXI_SD_CMD(0) & 0x80000000)
		;
	SUNXI_SD_RINTSTS(0) = 0xffffffff;	// clear interrupts
}

// Initialization clock: OSC24M / 15 / 4 = 400 kHz, which is the SD spec
// limit for the identification commands (CMD0 ... CMD5).
#define SD_CLK_INIT		SDMMC_CLK_INIT, 0
// Operating clock once the card is known to respond: OSC24M / 1 / 1 = 24 MHz,
// divided by 4 -> 6 MHz. (No sample-delay tuning is done, so stay slow.)
#define SD_CLK_FAST		0x80000000, 2
#endif

#ifdef AWBM_PLATFORM_h616
// BOARD-SPECIFIC (board.h): the card-detect switch of the SD slot. On the
// OrangePi Zero2 it is PF6, active low ("cd-gpios = <&pio 5 6
// GPIO_ACTIVE_LOW>" in the dts), i.e. a low level means "card inserted".
// Two things make this pin special on the H616: the Port F muxes come up as
// 7 ("IO Disable", PF_CFG0 reset 0x07777777), so an unconfigured pin is not
// readable at all, and the board has no external pull resistor, so the
// internal pull-up has to be enabled. fs.c's sd_cd_pin_init() does the same
// for its hot-plug polling; it is repeated here to keep this driver
// self-contained (the writes are idempotent).
static void sd_cd_pin_setup (void)
{
#if AWBM_BOARD_SDMMC_CD_ENABLED
	set_pin_mode (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN,
				  0);			// 0 = input
	set_pin_pull (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN,
				  PIO_PULL_UP);
#endif
}

// 1 = a card is in the slot. A slot without a detect switch
// (AWBM_BOARD_SDMMC_CD_ENABLED = 0, e.g. a soldered-down eMMC) always says
// yes, which is the old behaviour of this driver.
static int sd_card_present (void)
{
#if AWBM_BOARD_SDMMC_CD_ENABLED
	static int cd_ready;
	int level;

	if (!cd_ready) {
		sd_cd_pin_setup();
		cd_ready = 1;
	}
	level = get_pin_data (AWBM_BOARD_SDMMC_CD_PORT, AWBM_BOARD_SDMMC_CD_PIN);
	return AWBM_BOARD_SDMMC_CD_ACTIVE_LOW ? (level == 0) : (level != 0);
#else
	return 1;
#endif
}
#endif

void init_port(void) {
	debug("%s\n", __FUNCTION__);
#ifdef AWBM_PLATFORM_h3
	BUS_CLK_GATING0 |= BIT(8);	// pass clock
	BUS_SOFT_RST0 &= ~BIT(8);
	udelay(200);
	BUS_SOFT_RST0 |= BIT(8);	// de-assert reset
#endif
#ifdef AWBM_PLATFORM_h616
	// SMHC_BGR_REG (CCU + 0x84c): bit0 = SMHC0_GATING (the AHB clock
	// passes to the register file), bit16 = SMHC0_RST (1 = de-assert).
	// U-Boot has already used the SD card, so both are set - do it again,
	// the writes are idempotent, and touching the SMHC registers with the
	// gate closed would stall the bus.
	SMHC_BGR_REG |= BIT(0);
	SMHC_BGR_REG |= BIT(16);
	udelay(10);
#endif
#ifdef AWBM_PLATFORM_h616
	// BOARD-SPECIFIC (board.h): the SD slot's pins. PF0..PF5 function 2 =
	// SDC0_D1, D0, CLK, CMD, D3, D2 (the kernel's pinctrl-sun50i-h616.c,
	// and the Zero2's "&mmc0" pinctrl-0); the 1-bit bus this driver runs
	// only needs PF1 = D0, all six are muxed so that a 4-bit bus only
	// needs the ACMD6 / sample-delay work (see SD_CLK_FAST).
	for (int i = AWBM_BOARD_SDMMC_FIRST_PIN; i <= AWBM_BOARD_SDMMC_LAST_PIN; ++i) {
		set_pin_mode(AWBM_BOARD_SDMMC_PIN_PORT, i, AWBM_BOARD_SDMMC_PIN_MUX);
		set_pin_pull(AWBM_BOARD_SDMMC_PIN_PORT, i, PIO_PULL_UP);
		set_pin_drive(AWBM_BOARD_SDMMC_PIN_PORT, i, 2);
	}
	sd_cd_pin_setup();
#else
	for (int i = 0; i <= 5; ++i) {
		set_pin_mode(PORTF, i, 2);
		set_pin_pull(PORTF, i, PIO_PULL_UP);
		set_pin_drive(PORTF, i, 2);
	}
#endif

	// FIFO access via the AHB bus (no IDMAC), SDR, interrupts off,
	// de-bounce off, then a DMA/FIFO/soft reset (bits 2..0 self-clear)
	SUNXI_SD_CTRL(0) = 0x80000007;
	SUNXI_SD_CTYPE(0) = 0;		// bus width 1 bit
#ifdef AWBM_PLATFORM_h616
	// response / data timeout counters to the maximum (SMHC_TMOUT 0x08:
	// bits31:8 DTO_LMT, bits7:0 RTO_LMT, reset value 0xffffff40)
	SUNXI_SD_TMOUT(0) = 0xffffff40;
#endif

	SDMMC_CLK_REG = SDMMC_CLK_INIT;
#ifdef AWBM_PLATFORM_h3
	// sd_change_clock() reprograms the source to OSC24M with both
	// dividers 1 and applies div = 0, i.e. the H3 has always run the card
	// at 24 MHz, initialization included. That is how this driver has
	// always behaved, so it is kept.
	sd_change_clock(0);
#endif
#ifdef AWBM_PLATFORM_h616
	sd_set_clock(SD_CLK_INIT);	// 400 kHz for the identification phase
#endif
}

void sd_send_init(void)
{
	debug("%s\n", __FUNCTION__);
	SUNXI_SD_CTYPE(0) = 0;	// bus width 1
	SUNXI_SD_CMDARG(0) = 0;
	SUNXI_SD_CMD(0) = 0x80008000;	// CMD0, don't change clock, send init seq
	while (!(SUNXI_SD_RINTSTS(0) & SUNXI_MMC_RINT_COMMAND_DONE)) {
		// wait for completion
		// XXX: timeout!
	}
	SUNXI_SD_RINTSTS(0) = 0xffffffff;	// clear interrupts
}

/* MMC/SD commands */
#define CMD0	(0)			/* GO_IDLE_STATE */
#define CMD1	(1)			/* SEND_OP_COND */
#define CMD2	(2)			/* ALL_SEND_CID */
#define CMD3	(3)			/* SEND_RELATIVE_ADDR */
#define	ACMD41	(0x80+41)	/* SEND_OP_COND (SDC) */
#define CMD7	(7)			/* SELECT_CARD */
#define CMD8	(8)			/* SEND_IF_COND */
#define CMD9	(9)			/* SEND_CSD */
#define CMD10	(10)		/* SEND_CID */
#define CMD12	(12)		/* STOP_TRANSMISSION */
#define CMD13	(13)		/* SEND_STATUS */
#define ACMD13	(0x80+13)	/* SD_STATUS (SDC) */
#define CMD16	(16)		/* SET_BLOCKLEN */
#define CMD17	(17)		/* READ_SINGLE_BLOCK */
#define CMD18	(18)		/* READ_MULTIPLE_BLOCK */
#define CMD23	(23)		/* SET_BLOCK_COUNT */
#define	ACMD23	(0x80+23)	/* SET_WR_BLK_ERASE_COUNT (SDC) */
#define CMD24	(24)		/* WRITE_BLOCK */
#define CMD25	(25)		/* WRITE_MULTIPLE_BLOCK */
#define CMD41	(41)		/* SEND_OP_COND (ACMD) */
#define CMD55	(55)		/* APP_CMD */
#define CMD58	(58)		/* READ_OCR */

static
DSTATUS Stat = STA_NOINIT;	/* Disk status */

static
BYTE CardType;			/* b0:MMC, b1:SDv1, b2:SDv2, b3:Block addressing */


/*-----------------------------------------------------------------------*/
/* Send a command packet to the card                                     */
/*-----------------------------------------------------------------------*/

static BYTE send_cmd (BYTE cmd,	DWORD arg);

static
BYTE send_cmd_data (		/* Returns command response (bit7==1:Send failed)*/
	BYTE cmd,		/* Command byte */
	DWORD arg,		/* Argument */
	BYTE *buf,
	int bytes
)
{
	BYTE n;
	debug("%s cmd %d arg %08X buf 0x%08x bytes %d\n", __FUNCTION__, cmd, arg, buf, bytes);

	while (SUNXI_SD_STATUS(0) &
	       (SUNXI_MMC_STATUS_CARD_DATA_BUSY | SUNXI_MMC_STATUS_FSM_BUSY)) {
	}

	int is_write = cmd == CMD24 || cmd == CMD25;

	if (cmd == CMD12)
		return 0;

	if (cmd & 0x80) {	/* ACMD<n> is the command sequense of CMD55-CMD<n> */
		cmd &= 0x7F;
		n = send_cmd(CMD55, 0);
		if (n) return n;
	}

	DWORD cmdreg = 0x80000140 | cmd;	// expect response, check CRC

	if (buf) {
		if (is_write)
			cmdreg |= SUNXI_MMC_CMD_WRITE;

		if (bytes > 512)
			cmdreg |= SUNXI_MMC_CMD_AUTO_STOP;

		cmdreg |= SUNXI_MMC_CMD_DATA_EXPIRE|SUNXI_MMC_CMD_WAIT_PRE_OVER;

		SUNXI_SD_BLKSIZ(0) = bytes < 512 ? bytes : 512;
		SUNXI_SD_BYTCNT(0) = bytes;
	}

	SUNXI_SD_CMDARG(0) = arg;

	debug("cmd reg %08X\n", cmdreg);
	SUNXI_SD_CMD(0) = cmdreg;

	if (buf) {
		const DWORD wait_bit = is_write ? SUNXI_MMC_STATUS_FIFO_FULL :
						  SUNXI_MMC_STATUS_FIFO_EMPTY;
		DWORD *buf32 = (DWORD *)buf;
		for (int i = 0; i < bytes / 4; ++i) {
			while (SUNXI_SD_STATUS(0) & wait_bit) {
				udelay(10);
				debug("wbit %d R %08X S %08X\n", wait_bit,
					SUNXI_SD_RINTSTS(0), SUNXI_SD_STATUS(0));
				// XXX: timeout!
			}
			if (is_write)
				SUNXI_SD_FIFO(0) = buf32[i];
			else
				buf32[i] = SUNXI_SD_FIFO(0);
		}
	}

	while (!(SUNXI_SD_RINTSTS(0) & SUNXI_MMC_RINT_COMMAND_DONE)) {
		// wait
		// XXX: timeout!
	}

	if (buf) {
		DWORD waitflag;
		if (bytes > 512)
			waitflag = SUNXI_MMC_RINT_AUTO_COMMAND_DONE;
		else
			waitflag = SUNXI_MMC_RINT_DATA_OVER;
		while (!(SUNXI_SD_RINTSTS(0) & waitflag)) {
			// wait
			// XXX: timeout
		}
	}

	// XXX: global reset on error

	SUNXI_SD_RINTSTS(0) = 0xffffffff;
	SUNXI_SD_CTRL(0) |= 2;	// reset FIFO
	debug("resp0 %08X\n", SUNXI_SD_RESP0(0));

	return 0;			/* Return with the response value */
}


static BYTE send_cmd (
	BYTE cmd,
	DWORD arg
)
{
	return send_cmd_data(cmd, arg, 0, 0);
}


/*--------------------------------------------------------------------------

   Public Functions

---------------------------------------------------------------------------*/


/*-----------------------------------------------------------------------*/
/* Get Disk Status                                                       */
/*-----------------------------------------------------------------------*/

DSTATUS mmc_disk_status (
	BYTE pdrv			/* Drive number (always 0) */
)
{
	DSTATUS s;

	if (pdrv) return STA_NOINIT;

#ifdef AWBM_PLATFORM_h616
	// BOARD-SPECIFIC (board.h): the slot's card-detect switch answers in
	// one pin read, so an empty slot is reported without running CMD13
	// below - that command times out (and re-runs the controller's
	// timeout counters) on every poll of a board with no card.
	if (!sd_card_present()) {
		Stat = STA_NOINIT;
		return Stat;
	}
#endif

	/* Check if the card is kept initialized */
	s = Stat;
	if (!(s & STA_NOINIT)) {
		if (send_cmd(CMD13, 0))	/* Read card status */
			s = STA_NOINIT;
	}
	Stat = s;

	return s;
}



/*-----------------------------------------------------------------------*/
/* Initialize Disk Drive                                                 */
/*-----------------------------------------------------------------------*/

DSTATUS mmc_disk_initialize (
	BYTE pdrv		/* Physical drive nmuber (0) */
)
{
	BYTE ty, cmd;
	UINT tmr, rca;
	DSTATUS s;

	if (pdrv) return RES_NOTRDY;

#ifdef AWBM_PLATFORM_h616
	// BOARD-SPECIFIC (board.h): with the card-detect switch saying "no
	// card" the identification sequence below cannot succeed, and it costs
	// seconds of command timeouts - leave immediately.
	if (!sd_card_present())
		return STA_NOINIT;
#endif

	udelay(1000);
	init_port();

	sd_send_init();

	ty = 0;

	if (send_cmd(CMD0, 0) == 0) {
		if (send_cmd(CMD8, 0x1AA) == 0) {
			if (SUNXI_SD_RESP0(0) == 0x01AA) {
				for (tmr = 1000; tmr; tmr--) {			/* Wait for leaving idle state (ACMD41 with HCS bit) */
					if (send_cmd(ACMD41, OCR_HCS | MMC_VDD_32_33 | MMC_VDD_33_34) == 0 &&
					    (SUNXI_SD_RESP0(0) & OCR_BUSY)) break;
					udelay(1000);
				}
				ty = SUNXI_SD_RESP0(0) & OCR_HCS ? CT_SD2 | CT_BLOCK : CT_SD2;
			}
		} else {							/* SDv1 or MMCv3 */
			if (send_cmd(ACMD41, 0) == 0) 	{
				ty = CT_SD1; cmd = ACMD41;	/* SDv1 */
			} else {
				ty = CT_MMC; cmd = CMD1;	/* MMCv3 */
			}
			for (tmr = 1000; tmr; tmr--) {			/* Wait for leaving idle state */
				if (send_cmd(cmd, 0) == 0 &&
				    (SUNXI_SD_RESP0(0) & OCR_BUSY))
					break;
				udelay(1000);
			}
			if (!tmr || send_cmd(CMD16, 512) != 0)	/* Set R/W block length to 512 */
				ty = 0;
		}
		if (send_cmd(CMD2, 0) == 0) {
			// If we don't wait here, the initialization fails when
			// debug output is switched off.
			// XXX: Find out what the proper procedure is at this point.
			udelay(1000);
			if (send_cmd(CMD3, 0) == 0) {
				rca = SUNXI_SD_RESP0(0) >> 16;
				if (send_cmd(CMD7, rca << 16) != 0)
					ty = 0;
			}
		} else
			ty = 0;
	}
#ifdef AWBM_PLATFORM_h616
	if (ty) {
		// The identification commands ran at 400 kHz; the card is
		// alive, so switch to the operating clock (6 MHz).
		// The 1-bit bus (SMHC_CTYPE = 0) is kept on purpose: ACMD6
		// (4-bit mode), the SD high-speed mode and the SDR/DDR modes
		// of the H616 SMHC need sample-delay tuning (SMHC_SAMP_DL
		// 0x144, SMHC_NTSR 0x5c), which this driver does not
		// implement.
		sd_set_clock(SD_CLK_FAST);
	}
#endif
	CardType = ty;
	s = ty ? 0 : STA_NOINIT;
	Stat = s;

#ifdef DEBUG_READ_FIRST_BLOCK
	printf("type %d\n", ty);
	if (!s) {
		BYTE buf[512];
		disk_read(0, buf, 0, 1);
		for (int i = 0; i < 512; ++i) {
			if (!(i&0xf)) {
				printf("\n%08X  ", i);
			}
			printf("%02X ", buf[i]);
		}
	}
#endif

	return s;
}



/*-----------------------------------------------------------------------*/
/* Read Sector(s)                                                        */
/*-----------------------------------------------------------------------*/

DRESULT mmc_disk_read (
	BYTE pdrv,			/* Physical drive nmuber (0) */
	BYTE *buff,			/* Pointer to the data buffer to store read data */
	DWORD sector,		/* Start sector number (LBA) */
	UINT count			/* Sector count (1..128) */
)
{
	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;
	if (!count) return RES_PARERR;
	if (!(CardType & CT_BLOCK)) sector *= 512;	/* Convert LBA to byte address if needed */

	if (count == 1) {
		if (send_cmd_data(CMD17, sector, buff, 512) == 0)	/* READ_SINGLE_BLOCK */
			count = 0;
	}
	else {
		if (send_cmd_data(CMD18, sector, buff, count * 512) == 0) {	/* READ_MULTIPLE_BLOCK */
			count = 0;
		}
	}

	return count ? RES_ERROR : RES_OK;
}



/*-----------------------------------------------------------------------*/
/* Write Sector(s)                                                       */
/*-----------------------------------------------------------------------*/

DRESULT mmc_disk_write (
	BYTE pdrv,			/* Physical drive nmuber (0) */
	const BYTE *buff,	/* Pointer to the data to be written */
	DWORD sector,		/* Start sector number (LBA) */
	UINT count			/* Sector count (1..128) */
)
{
	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;
	if (!count) return RES_PARERR;
	if (!(CardType & CT_BLOCK)) sector *= 512;	/* Convert LBA to byte address if needed */

	if (count == 1) {	/* Single block write */
		if (send_cmd_data(CMD24, sector, (BYTE *)buff, 512) == 0)	/* WRITE_BLOCK */
			count = 0;
	}
	else {				/* Multiple block write */
		if (CardType & CT_SDC) send_cmd(ACMD23, count);
		if (send_cmd_data(CMD25, sector, (BYTE *)buff, count * 512) == 0) {	/* WRITE_MULTIPLE_BLOCK */
			count = 0;
		}
	}

	return count ? RES_ERROR : RES_OK;
}



/*-----------------------------------------------------------------------*/
/* Miscellaneous Functions                                               */
/*-----------------------------------------------------------------------*/

DRESULT mmc_disk_ioctl (
	BYTE pdrv,		/* Physical drive nmuber (0) */
	BYTE cmd,		/* Control code */
	void *buff		/* Buffer to send/receive control data */
)
{
	DRESULT res;
	BYTE n, csd[16];
	DWORD cs;


	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;	/* Check if card is in the socket */

	res = RES_ERROR;
	switch (cmd) {
		case CTRL_SYNC :		/* Make sure that no pending write process */
			// XXX: How?
			res = RES_OK;
			break;

		case GET_SECTOR_COUNT :	/* Get number of sectors on the disk (DWORD) */
			if (send_cmd_data(CMD9, 0, csd, 16) == 0) {
				if ((csd[0] >> 6) == 1) {	/* SDC ver 2.00 */
					cs = csd[9] + ((WORD)csd[8] << 8) + ((DWORD)(csd[7] & 63) << 8) + 1;
					*(DWORD*)buff = cs << 10;
				} else {					/* SDC ver 1.XX or MMC */
					n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
					cs = (csd[8] >> 6) + ((WORD)csd[7] << 2) + ((WORD)(csd[6] & 3) << 10) + 1;
					*(DWORD*)buff = cs << (n - 9);
				}
				res = RES_OK;
			}
			break;

		case GET_BLOCK_SIZE :	/* Get erase block size in unit of sector (DWORD) */
			*(DWORD*)buff = 128;
			res = RES_OK;
			break;

		default:
			res = RES_PARERR;
	}

	return res;
}



/*-----------------------------------------------------------------------*/
/* This function is defined for only project compatibility               */

void disk_timerproc (void)
{
	/* Nothing to do */
}

