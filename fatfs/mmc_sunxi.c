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
// BOARD-SPECIFIC: AWBM_BOARD_HAS_EMMC and, on H616, which SMHC instance
// carries the SD slot, which pins it uses and where the card-detect switch
// is. Included on both platforms: AWBM_BOARD_HAS_EMMC is read on H3 too.
#include "../board.h"

#ifdef DEBUG_SDMMC
#define debug printf
#else
#define debug(...)
#endif

#ifdef AWBM_PLATFORM_h3
#define SUNXI_SD_BASE_BASE	0x01c0f000
#elif defined(AWBM_PLATFORM_h616)
// SMHC0/1/2 at 0x04020000 + 0x1000 each (manual 3.1, 5.3.6); the register
// layout is the H3's for everything this driver uses, plus the HWRST/THLD/
// SAMP_DL registers of the block below.
#define SUNXI_SD_BASE_BASE	0x04020000
#else
#error "unsupported platform"
#endif
#define SUNXI_SD_BASE(n)	(SUNXI_SD_BASE_BASE + 0x1000 * (n))

// Which SMHC instance the board's SD slot is wired to (board.h). The SD slot
// is SMHC0 on every board this driver runs on; the #error below stops the
// build before a slot on mmc1/mmc2 silently drives the wrong controller.
#ifdef AWBM_PLATFORM_h616
#define SDMMC_CONTROLLER	AWBM_BOARD_SDMMC_CONTROLLER
#if AWBM_BOARD_SDMMC_CONTROLLER != 0
#error "This driver drives SMHC0 only: move the slot to mmc0 on the board, or adapt the pins, SMHC0_CLK_REG and the SMHC_BGR_REG gate bits."
#endif
#else
#define SDMMC_CONTROLLER	0
#endif

// eMMC sits on mmc2 (controller 2) on both H3 and H616. That is a property of
// the SoC, not of the board, so it is not a board knob: the board only states
// AWBM_BOARD_HAS_EMMC.
#define EMMC_CONTROLLER	2

#define SUNXI_SD_CTRL(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x000)
#define SUNXI_SD_CLKDIV(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x004)
#define SUNXI_SD_TMOUT(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x008)
#define SUNXI_SD_CTYPE(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x00c)
#define SUNXI_SD_BLKSIZ(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x010)
#define SUNXI_SD_BYTCNT(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x014)
#define SUNXI_SD_CMD(n)		*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x018)
#define SUNXI_SD_CMDARG(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x01c)
#define SUNXI_SD_RESP0(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x020)
#define SUNXI_SD_RESP1(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x024)
#define SUNXI_SD_RESP2(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x028)
#define SUNXI_SD_RESP3(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x02c)
#define SUNXI_SD_RINTSTS(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x038)
#define SUNXI_SD_STATUS(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x03c)
#define SUNXI_SD_FIFO(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x200)

// Flags for SUNXI_SD_CMD(n) registers
#define SUNXI_MMC_CMD_LOAD		BIT(31)	// "command load": set by the
						// write, cleared by the
						// controller when it has
						// applied the command and the
						// clock divider
#define SUNXI_MMC_CMD_RESP_LONG		BIT(7)	// 136-bit (R2) response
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

// The three registers below are what the H6/H616 generation of this IP adds
// (u-boot's drivers/mmc/sunxi_mmc.c, mainline's drivers/mmc/sunxi-mmc.c use
// them); the H3's SDMMC has no HWRST/THLD/SAMP_DL line, hence the guard.
#ifdef AWBM_PLATFORM_h616
// SMHC_HWRST 0x078: 0 = the controller is HELD in reset, 1 = running (its
// reset value). The self-clearing bits of SMHC_CTRL do not reach the card
// state machines, the AHB interface or SMHC_CLKDIV, so the bring-up pulses this
// line (u-boot sunxi_mmc_reset(): assert 10 us, de-assert 300 us).
#define SUNXI_SD_HWRST(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x078)
// SMHC_THLD 0x100: bits27:16 CARD_RD_THLD, bit0 SDMMC_RD_THLD_ENB, bit2
// SDMMC_WR_THLD_ENB. The reset value is 0 = threshold disabled, and a
// controller reset restores that 0.
#define SUNXI_SD_THLD(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x100)
#define SUNXI_SD_THLD_VALUE	((512 << 16) | BIT(2) | BIT(0))
// SMHC_SAMP_DL 0x144: bit7 SAMP_DL_SW_EN = take the sample point of the
// card-return path from bits5:0 (the software delay) instead of from the
// auto-calibration block, which needs a trained bus (SMHC_NTSR 0x5c, 4-bit
// mode). Delay 0 is the right state for the slow 1-bit bus this driver runs.
#define SUNXI_SD_SAMPDL(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x144)
#define SUNXI_SD_SAMPDL_SW_EN	BIT(7)

// SMHC_CLKDIV bit31 MASK_DATA0, manual 5.3.6.2: "0: Do not mask data0 when
// update clock, 1: Mask data0 when update clock". The "update clock" command
// (SMHC_CMD bit21) is the only moment the manual gives this bit a meaning, and
// mainline's sunxi_mmc_oclk_onoff() uses it exactly there on this IP
// generation. It exists because the DAT0 pad is sampled while its clock is
// being changed, and SMHC_STATUS bit9 is "the INVERTED level of DATA[0]"
// (manual 5.3.6.16): an unmasked clock update leaves that bit latched at the
// level the transition produced, i.e. "card data busy" from then on.
#define SUNXI_SD_CLKDIV_MASK_DATA0	BIT(31)

// SMHC_CTRL bit1 FIFO_RST, manual 5.3.6.2: "Reset FIFO. This bit is
// auto-cleared after completion of the reset operation". bit0 SOFT_RST is the
// whole controller and must not be part of the end-of-command write - see
// SD_SOFT_RESET() below.
#define SUNXI_SD_CTRL_FIFO_RESET	BIT(1)
#endif

/*-------------------------------------------------------------------------*/
/* Controller instance and per-instance state                              */
/*-------------------------------------------------------------------------*/
// This driver brings up one SMHC instance at a time, selected by sd_cur and
// programmed from the pdrv of the mmc_disk_* entry point: pdrv 0 is the SD
// slot (SDMMC_CONTROLLER, 0), pdrv 1 the eMMC (EMMC_CONTROLLER, 2); pdrv >= 2
// is the USB backend and never reaches here. The SPL loads the application
// image from the device the BROM booted from - the SD slot or the eMMC, never
// both. Every register access and every piece of card state below is indexed
// by sd_cur.
static int sd_cur = 0;

#define SD_MAX_CTRL	3	/* controllers 0..2 */

static DSTATUS Stat[SD_MAX_CTRL] = {STA_NOINIT, STA_NOINIT, STA_NOINIT};
static BYTE CardType[SD_MAX_CTRL];	/* b0:MMC, b1:SDv1, b2:SDv2, b3:Block */
static DWORD sd_rca[SD_MAX_CTRL];	/* RCA of the selected card, for CMD55 */

/*-------------------------------------------------------------------------*/
/* Bounded hardware waits                                                  */
/*-------------------------------------------------------------------------*/
// Every "spin until the hardware gets there" loop is bounded and the first
// one that runs out latches a reason code: this file is linked into the H616
// SPL, where the last printed line is the only report a board gives, and the
// manual's SD init flow (5.3.4.1) bounds each of these waits ("... until
// timeout, then exit the process").
//
//   SD_WAIT(stage, bound, cond)  spin while cond is false, udelay(10) per
//                                iteration, at most "bound" iterations
//   SD_WAIT_OK()                 1 = the loop ended on its condition,
//                                0 = it ran out of budget
// The stage of the first loop that ran out, with the RINTSTS error bits set
// at that moment, is what sdmmc_wait_failure() reports.
//
// The H3 build keeps its open-ended loops: there SD_WAIT expands to
// "while (!(cond)) {}" and SD_WAIT_OK() folds to true.

// Wait stages and budgets, shared by both platforms' wait macros (the H3
// loops ignore them, but the constants keep the call sites portable).
enum sd_wait_stage {
	SD_STAGE_CTRL_RESET = 1,	// SMHC_CTRL bits 2..0 self-clear
	SD_STAGE_CLK_UPDATE,		// SMHC_CMD bit31 after a clock change
	SD_STAGE_SEND_INIT,		// the init-sequence command
	SD_STAGE_PRE_BUSY,		// SMHC_STATUS says "busy" before a
					// command; the H616 build only ever
					// OBSERVES that state (SD_WAIT_BUS_IDLE),
					// so this stage is never latched
	SD_STAGE_CMD_DONE,		// RINTSTS CC of a command
	SD_STAGE_FIFO,			// FIFO empty / full in a data phase
	SD_STAGE_DATA_OVER,		// RINTSTS DTC / ACD of a data phase
};

// Budgets in SD_WAIT's udelay(10) steps, i.e. ~10 ms per 1000 steps. All of
// them are far above what the hardware needs at 400 kHz / 3 MHz; they exist
// to turn a stop into a report.
#define SD_BUDGET_CTRL_RESET	1000u	// a reset completes in microseconds
#define SD_BUDGET_CLK_UPDATE	1000u	// the "change clock" command
#define SD_BUDGET_INIT_CMD	10000u	// a command at 400 kHz completes in ms
#define SD_BUDGET_BUS_BUSY	1000u	// the pre-command "card data busy"
					// observation, which is not fatal
					// (SD_OBSERVE). A card releases DAT0
					// within a few card clocks; kept short
					// because the observation runs in front
					// of every command of the
					// identification sequence.
#define SD_BUDGET_FIFO		100000u	// 512 words at 3 MHz need ~0.2 ms
#define SD_BUDGET_DATA		100000u	// the same, for DTC / ACD

#ifdef AWBM_PLATFORM_h616
// The RINTSTS bits that report a broken transfer. Deliberately NOT fatal
// here: this driver asks for a CRC check on every command, including the
// responses that carry no CRC (R3 = CMD1/CMD58, the ACMD41 loop while the
// card is idle), so the "CRC error" bit is routinely set by traffic that
// works. They are only recorded in the failure code.
#define SUNXI_MMC_RINT_ERR_MASK		(BIT(1) | BIT(6) | BIT(7) | BIT(8) | \
					 BIT(9) | BIT(11) | BIT(12) | BIT(13) | \
					 BIT(15))

static uint32_t sd_wait_failed;	// (RINTSTS error bits << 8) | stage
static unsigned sd_wait_left;	// iterations left in the last SD_WAIT
static unsigned sd_obs_left;	// iterations left in the last SD_OBSERVE
static uint32_t sd_bus_stuck;	// SMHC_STATUS of the pre-command busy that
				// did not clear (0 = it always cleared)

#define SD_WAIT(stage, bound, cond)					\
	do {								\
		unsigned n_ = (bound) + 1;				\
		while (!(cond) && --n_)					\
			udelay(10);					\
		sd_wait_left = n_;					\
		if (!n_ && !sd_wait_failed)				\
			sd_wait_failed = (stage) |			\
				((SUNXI_SD_RINTSTS(sd_cur) &		\
				  SUNXI_MMC_RINT_ERR_MASK) << 8);	\
	} while (0)

#define SD_WAIT_OK()			(sd_wait_left != 0)

// SD_OBSERVE(cond, bound) / SD_OBSERVE_OK(): the same bounded spin as SD_WAIT,
// but an expiry is not a failure - it is recorded and the boot continues.
#define SD_OBSERVE(cond, bound)						\
	do {								\
		unsigned n_ = (bound) + 1;				\
		while (!(cond) && --n_)					\
			udelay(10);					\
		sd_obs_left = n_;					\
	} while (0)

#define SD_OBSERVE_OK()			(sd_obs_left != 0)

// "Let the bus look idle before a command is loaded."
//
// The H616 build OBSERVES SMHC_STATUS bit 9 (CARD_DATA_BUSY = "Inverted
// version of DATA[0]", manual 5.3.6.16); it does not gate the command on it,
// and never looks at bit 10 FSM_BUSY (the controller's own data state
// machine). The pre-command ordering the manual's transfer flows ask for is
// SMHC_CMD bit13 WAIT_PRE_OVER, which this driver sets on every data command.
// So a busy indication at command time is recorded, not waited for:
//   - the DAT0 level is trustworthy only while DAT0 is not masked, and
//     sd_set_clock() masks it (SMHC_CLKDIV bit31) exactly because the pad is
//     sampled while its clock changes;
//   - a card that really is mid-busy ignores the command, and the bounded
//     RINTSTS-CC wait reports that (stage 5 + the response-timeout bit);
//   - the state latches once and the observation then stops: paying the bound
//     in front of every command of the identification sequence buys nothing.
#define SD_WAIT_BUS_IDLE()	do {					\
		if (!sd_bus_stuck) {					\
			SD_OBSERVE(!(SUNXI_SD_STATUS(sd_cur) &		\
				SUNXI_MMC_STATUS_CARD_DATA_BUSY),	\
				SD_BUDGET_BUS_BUSY);			\
			if (!SD_OBSERVE_OK())				\
				sd_bus_stuck = SUNXI_SD_STATUS(sd_cur);\
		}							\
	} while (0)
#define SD_BUS_IDLE_OK()	(sd_bus_stuck == 0)
#define SD_BUS_STATUS()		sd_bus_stuck

// The reason code of the first SMHC wait that ran out (0 = none has). The SPL
// prints it in its fatal report, so a stopped boot names the loop that ran out
// and the controller's own error bits.
uint32_t sdmmc_wait_failure (void)
{
	return sd_wait_failed;
}

// One register of a controller, for the SPL's failure report: the stage byte
// of sdmmc_wait_failure() names the loop that ran out, these say what the
// controller and the card lines were doing while it ran. ctrl picks the
// instance: the SPL runs SMHC0 (the SD slot) and SMHC2 (the eMMC).
#define SD_REG_CTRL		0
#define SD_REG_CLKDIV		1
#define SD_REG_CTYPE		2
#define SD_REG_STATUS		3
#define SD_REG_RINTSTS		4
#define SD_REG_CMD		5
#define SD_REG_HWRST		6

uint32_t sdmmc_reg (uint32_t which, uint32_t ctrl)
{
	switch (which) {
	case SD_REG_CTRL:	return SUNXI_SD_CTRL(ctrl);
	case SD_REG_CLKDIV:	return SUNXI_SD_CLKDIV(ctrl);
	case SD_REG_CTYPE:	return SUNXI_SD_CTYPE(ctrl);
	case SD_REG_STATUS:	return SUNXI_SD_STATUS(ctrl);
	case SD_REG_RINTSTS:	return SUNXI_SD_RINTSTS(ctrl);
	case SD_REG_CMD:	return SUNXI_SD_CMD(ctrl);
	case SD_REG_HWRST:	return SUNXI_SD_HWRST(ctrl);
	default:		return 0;
	}
}
#else	// AWBM_PLATFORM_h3: the open-ended loops
#define SD_WAIT(stage, bound, cond)	while (!(cond)) {}
#define SD_WAIT_OK()			(1)
// The same "observe but do not fail" spin as the H616's SD_OBSERVE, open-ended
// like the rest of the H3 loops; "bound" is accepted and ignored.
#define SD_OBSERVE(cond, bound)	while (!(cond)) {}
#define SD_OBSERVE_OK()		(1)
// The pre-command bus-idle loop over both STATUS bits, open-ended as the H3
// has it; SD_BUS_IDLE_OK() folds to 1, so the "if (!SD_BUS_IDLE_OK())" of
// send_cmd_data() is dead code there. Bit9 (the inverted DAT0 pad) and bit10
// (the data FSM) are both 1 = busy (datasheet 5.3.7.16): spin while either
// is set, the way the H616 build's SD_OBSERVE() below does.
#define SD_WAIT_BUS_IDLE()	while (SUNXI_SD_STATUS(sd_cur) & \
				  (SUNXI_MMC_STATUS_CARD_DATA_BUSY | \
				   SUNXI_MMC_STATUS_FSM_BUSY)) {}
#define SD_BUS_IDLE_OK()	(1)
#define SD_BUS_STATUS()		SUNXI_SD_STATUS(sd_cur)
#endif

// The controller reset at the end of every command, and the recovery of a
// command that failed.
#ifdef AWBM_PLATFORM_h616
// End of a command is a FIFO reset and nothing else (the same write u-boot
// ends a command with). It must NOT be the 0x80000007 write: SMHC_CTRL bit0
// SOFT_RST resets the whole controller and SMHC_CLKDIV's reset value is
// 0x0000_0000, i.e. CCLK_ENB (bit16) clear, so the card clock dies behind the
// command - which is why the reference drivers always re-program the clock
// after a controller reset (manual 5.3.4.1, u-boot's "writel(GCTRL_RESET);
// mmc_update_clk()"). The FIFO bit self-clears (manual 5.3.6.2), so it is
// polled, bounded.
#define SD_SOFT_RESET()	do {						\
		SUNXI_SD_CTRL(sd_cur) |= SUNXI_SD_CTRL_FIFO_RESET;	\
		SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,	\
			!(SUNXI_SD_CTRL(sd_cur) &			\
			  SUNXI_SD_CTRL_FIFO_RESET));			\
		SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;			\
	} while (0)
// A command that ran out: the full controller reset, and behind it everything
// the reset erased, the card clock above all (sd_error_reset() below).
#define SD_ERROR_RESET()	sd_error_reset()
#else
#define SD_SOFT_RESET()	SUNXI_SD_CTRL(sd_cur) |= 2
// The H3's card clock is the CCU divider that init_port() programs once, so
// this write has no clock to restore.
#define SD_ERROR_RESET()	SUNXI_SD_CTRL(sd_cur) |= 2
#endif

// The controller bring-up: the full soft reset (DMA, FIFO, controller) with
// the self-clear wait, the HWRST pulse, and the FIFO read threshold, which the
// reset leaves at its disabled 0. A controller a previous boot stage has used
// - the BROM loads this SPL from this very card - is otherwise left in a state
// whose first "change clock" command never completes. The reset erases the
// card clock, so init_port() runs this macro and then sd_set_clock();
// SD_SOFT_RESET() (FIFO bit only) cannot stand in for the bring-up.
// Hazard: no "//" comment inside the body below - line splicing (phase 2)
// happens before comment removal (phase 3), so "//" swallows the macro.
#ifdef AWBM_PLATFORM_h616
#define SD_FULL_RESET()	do {						\
		SUNXI_SD_CTRL(sd_cur) = 0x80000007;			\
		SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,	\
			!(SUNXI_SD_CTRL(sd_cur) & 7));			\
		udelay(1000);	/* u-boot: 1 ms after the soft reset */	\
		SUNXI_SD_HWRST(sd_cur) = 0;	/* 0 = held in reset */	\
		udelay(10);						\
		SUNXI_SD_HWRST(sd_cur) = 1;				\
		udelay(300);						\
		SUNXI_SD_THLD(sd_cur) = SUNXI_SD_THLD_VALUE;		\
		SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;			\
	} while (0)
#else
#define SD_FULL_RESET()
#endif

#define OCR_HCS		0x40000000
#define OCR_BUSY	0x80000000

// Acceptable card voltages
#define MMC_VDD_32_33	0x00100000
#define MMC_VDD_33_34	0x00200000
// eMMC CMD1 (SEND_OP_COND) argument: the 2.7-3.6 V OCR window (bits 15..23,
// Linux host.h MMC_VDD_27_28 .. MMC_VDD_35_36) plus bit 30, the sector-
// addressing / high-capacity indication. JESD84-B51 6.4.2: an eMMC above 2 GB
// goes Inactive when CMD1 arrives without bit 30, so it never leaves pre-idle;
// Linux mmc_init_card() sends "ocr | (1 << 30)" for the same reason. The
// voltage window itself is ignored by eMMC, the bit 30 handshake is not.
#define EMMC_OP_COND	0x40FF8000

// The SD/MMC card-clock source register:
//   bit31  SCLK_GATING  (1 = clock on)
//   25:24  CLK_SRC_SEL  (0 = OSC24M, 1 = PLL_PERI0(2X), 2 = PLL_PERI1(2X))
//   N      divider 1/2/4/8
//   M      divider 1..16 (M = field + 1)
// -> SCLK = 24 MHz / M / N, and SMHC_CLKDIV divides that again by 2 * div.
// The H3 has N at bits 17:16 and M at bits 5:4, the H616 has N at bits 9:8
// and M at bits 3:0 (H616 manual 3.3.5.77, H3 datasheet 4.5.2.10) - so the
// shifts are platform-specific. The clock register is per-instance: sd_cur
// picks SDMMC0/1/2 (H3) or SMHC0/1/2 (H616), which sit 4 bytes apart.
#ifdef AWBM_PLATFORM_h3
#define SDMMC_CLK_REG		MEM(CCU_BASE + 0x088 + 4 * sd_cur)	// SDMMCn_CLK
#define CCU_MMC_CLK_ENABLE		BIT(31)
#define CCU_MMC_CLK_SRC(n)		((n) << 24)
#define CCU_MMC_CLK_DIV_N(n)		((n) << 16)
#define CCU_MMC_CLK_DIV_M(n)		((n) << 0)
// 24 MHz / 15 / 4 = 400 kHz, the SD initialization-mode limit
#define SDMMC_CLK_INIT		0x8002000e
#elif defined(AWBM_PLATFORM_h616)
#define SDMMC_CLK_REG		MEM(CCU_BASE + 0x830 + 4 * sd_cur)	// SMHCn_CLK_REG
#define CCU_MMC_CLK_ENABLE		BIT(31)
#define CCU_MMC_CLK_SRC(n)		((n) << 24)
#define CCU_MMC_CLK_DIV_N(n)		((n) << 8)
#define CCU_MMC_CLK_DIV_M(n)		((n) << 0)
// The newer SoCs put N at bits 9:8 and M at bits 3:0, and the mmc clock has a
// *fixed* post-divider of 2 that software cannot change:
//   rate = parent / 2^P / M / 2	(P = bits 9:8, M = bits 3:0, mux 25:24,
//					 gate 31)
// OSC24M / 2^1 / 15 / 2 = 400 kHz, the SD identification-mode limit
#define SDMMC_CLK_INIT		0x8000010e
#endif

// The "turn the card clock off, reprogram source + dividers, turn it back
// on" helper. H3-ONLY: its single call site is in init_port() below, and the
// H616 branch drives the SMHC card clock through sd_set_clock(), which keeps
// the clock source under software control and applies the divider with the
// "update clock" command.
#ifdef AWBM_PLATFORM_h3
static void sd_change_clock(DWORD div)
{
	debug("%s\n", __FUNCTION__);

	// Turn off clock
	SUNXI_SD_CLKDIV(sd_cur) = 0;

	SUNXI_SD_CMD(sd_cur) = 0x80202000;	// change clock
	while (SUNXI_SD_CMD(sd_cur) & 0x80000000) {
		// wait
		// XXX: timeout!
	}
	SUNXI_SD_RINTSTS(sd_cur) = SUNXI_SD_RINTSTS(sd_cur);	// clear interrupts
	debug("off\n");

	// Set clock source and dividers
	// 24 MHz ought to be enough for everyone.
	SDMMC_CLK_REG = CCU_MMC_CLK_ENABLE |
		     CCU_MMC_CLK_SRC(0) |	// OSC24M
		     CCU_MMC_CLK_DIV_N(0) |
		     CCU_MMC_CLK_DIV_M(0);	// dividers 1/1

	// Turn clock back on
	SUNXI_SD_CLKDIV(sd_cur) = 0x10000 | div;

	SUNXI_SD_CMD(sd_cur) = 0x80202000;	// change clock
	while (SUNXI_SD_CMD(sd_cur) & 0x80000000) {
		// wait
		// XXX: timeout!
	}
	SUNXI_SD_RINTSTS(sd_cur) = SUNXI_SD_RINTSTS(sd_cur);	// clear interrupts
}
#endif	// AWBM_PLATFORM_h3

#ifdef AWBM_PLATFORM_h616
// Program the SMHC card clock:
//   clkreg -> SMHCn_CLK_REG (SCLK = 24 MHz / M / 2^N / 2, bit31 = SCLK_GATING;
//            M = bits3:0 + 1, N = bits9:8; the mmc clock has a FIXED /2
//            post-divider software cannot change)
//   div    -> SMHC_CLKDIV (card clock = SCLK / (2 * div), 0 = no division;
//            bit16 = CCLK_ENB)
// Only the "change clock" command (SMHC_CMD bit21) makes the controller apply
// a new divider; the clock is off while the source is changed.

// The card clock sd_set_clock() programmed, per controller. A controller reset
// erases it (SMHC_CLKDIV's reset value is 0, CCLK_ENB clear), so
// sd_error_reset() has to put it back.
static DWORD sd_clock_reg[SD_MAX_CTRL];	// the SMHCn_CLK_REG value
static DWORD sd_clock_div[SD_MAX_CTRL];	// the SMHC_CLKDIV CCLK_DIV field
static DWORD sd_ctype[SD_MAX_CTRL];	// CTYPE bus width to restore after a
					// controller reset

// One "apply the card clock" step: the clock-update command (SMHC_CMD bit21)
// is run with SMHC_CLKDIV bit31 MASK_DATA0 set and cleared again right
// afterwards (mainline's sunxi_mmc_oclk_onoff() does the same on this IP
// generation). The reason is SMHC_STATUS bit9, "Inverted version of DATA[0]"
// (5.3.6.16): the clock update samples the DAT0 pad while its clock changes,
// and unmasked, the level that transition leaves is latched into bit9 and
// reads as "card data busy" from then on.
static void sd_clock_update (DWORD clkdiv_value)
{
	SUNXI_SD_CLKDIV(sd_cur) = clkdiv_value | SUNXI_SD_CLKDIV_MASK_DATA0;
	SUNXI_SD_CMD(sd_cur) = 0x80202000;	// "update clock", no command sent
	SD_WAIT(SD_STAGE_CLK_UPDATE, SD_BUDGET_CLK_UPDATE,
		!(SUNXI_SD_CMD(sd_cur) & SUNXI_MMC_CMD_LOAD));
	// Unmask DAT0 now that the clock is stable, so bit9 reports the card.
	SUNXI_SD_CLKDIV(sd_cur) = clkdiv_value;
}

static void sd_set_clock(DWORD clkreg, DWORD div)
{
	debug("%s clkreg %08X div %d\n", __FUNCTION__, clkreg, div);

	sd_clock_reg[sd_cur] = clkreg;	// remembered for sd_error_reset()
	sd_clock_div[sd_cur] = div;

	// Card clock off, DAT0 masked for the clock change. The "update clock"
	// command self-clears only once the controller can run a command, so
	// this is the first step that needs SD_FULL_RESET() to have completed.
	sd_clock_update(0);

	SDMMC_CLK_REG = clkreg;

	// Sample point of the card-return path: the software delay (at 0)
	// replaces the auto-calibrated one, which is only valid for a trained
	// (4-bit, fast) bus; the register's reset value selects the hardware
	// block, so it has to be taken out of the path here.
	SUNXI_SD_SAMPDL(sd_cur) = SUNXI_SD_SAMPDL_SW_EN;

	// CCLK_ENB | divider, applied with the same masked "update clock".
	sd_clock_update(0x10000 | div);

	SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;	// clear interrupts
}

// The recovery of a command that ran out (SD_ERROR_RESET's H616 half): the
// FULL controller reset and behind it everything that reset erased, the card
// clock above all - SMHC_CLKDIV resets to 0, i.e. CCLK_ENB clear, so a reset
// that is not followed by the clock leaves a dead card clock (manual 5.3.4.1
// puts Step3's clock behind Step2's reset for the same reason).
// The HWRST line is deliberately NOT pulsed here: a hardware reset deselects
// the card, which would turn a recoverable timeout into a card that has
// forgotten the identification.
static void sd_error_reset (void)
{
	debug("%s\n", __FUNCTION__);

	SUNXI_SD_CTRL(sd_cur) = 0x80000007;	// DMA + FIFO + controller, bits self-clear
	SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,
		!(SUNXI_SD_CTRL(sd_cur) & 7));
	udelay(1000);			// 1 ms after the soft reset
	// What a controller reset erases, in the order init_port() programs it:
	// bus width, the timeout counters, the FIFO read threshold, then the
	// clock (sd_set_clock() restores the sample delay and the divider and
	// clears the status itself).
	SUNXI_SD_CTYPE(sd_cur) = sd_ctype[sd_cur];
	SUNXI_SD_TMOUT(sd_cur) = 0xffffffff;
	SUNXI_SD_THLD(sd_cur) = SUNXI_SD_THLD_VALUE;
	sd_set_clock(sd_clock_reg[sd_cur], sd_clock_div[sd_cur]);
}

// Initialization clock: OSC24M / 15(M) / 2^1(N) / 2(post-divider) = 400 kHz
// with SMHC_CLKDIV divided by 0 = no division, which is the SD spec limit for
// the identification commands (CMD0 ... CMD5).
#define SD_CLK_INIT		SDMMC_CLK_INIT, 0
// Operating clock: PLL_PERI0(2X) 1.2 GHz / 8 / 3 / 2 = 25 MHz (SD default
// speed mode limit), SMHC_CLKDIV bypass.  4-bit bus via ACMD6 above.
#define SD_CLK_FAST		0x81000302, 0
#endif

#ifdef AWBM_PLATFORM_h616
// BOARD-SPECIFIC (board.h): the card-detect switch of the SD slot, active low.
// The Port F muxes come up as 7 ("IO Disable", PF_CFG0 reset 0x07777777), so
// an unconfigured pin is not readable at all, and the board has no external
// pull resistor, so the internal pull-up has to be enabled. The writes below
// are idempotent (fs.c's sd_cd_pin_init() repeats them for its polling).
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
// yes.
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
	BUS_CLK_GATING0 |= BIT(8 + sd_cur);	// pass clock
	BUS_SOFT_RST0 &= ~BIT(8 + sd_cur);
	udelay(200);
	BUS_SOFT_RST0 |= BIT(8 + sd_cur);	// de-assert reset
#endif
#ifdef AWBM_PLATFORM_h616
	// SMHC_BGR_REG (CCU + 0x84c): bit sd_cur = SMHCx_GATING (AHB clock to
	// the register file), bit 16 + sd_cur = SMHCx_RST (1 = de-assert).
	// Touching the SMHC registers with the gate closed stalls the bus; the
	// writes here are idempotent.
	SMHC_BGR_REG |= BIT(sd_cur);
	SMHC_BGR_REG |= BIT(16 + sd_cur);
	udelay(10);
	// A new bring-up starts with a clean report: sd_wait_failed is sticky
	// and is the SPL's fatal reason, and a busy indication observed by
	// SD_WAIT_BUS_IDLE() latches for the whole session.
	sd_wait_failed = 0;
	sd_bus_stuck = 0;
#endif
	// Pin mux of the current controller.
	if (sd_cur == 0) {
		// The SD slot.
#ifdef AWBM_PLATFORM_h616
		// BOARD-SPECIFIC (board.h): the SD slot's pins, muxed to the
		// SDC0 function. The 1-bit bus this driver runs needs only D0;
		// all six are muxed so that a 4-bit bus needs no pin work.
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
	} else {
		// The eMMC on mmc2 (EMMC_CONTROLLER): the SoC's Port C eMMC
		// pads, function 3, 4-bit bus (D0..D3) plus the RST line. DS and
		// D4..D7 are left unmuxed: this driver runs a 4-bit bus, and on
		// some boards the D7 pad (PC16 on H616) is wired to something
		// else (USB VBUS), so an 8-bit mux would collide.
		// RST (SDC2_RST) must be muxed even on a 4-bit bus: the
		// SMHC_HWRST pulse that returns the card to pre-idle reaches the
		// eMMC only through that pad, and an enabled RST_n left floating
		// resets the card at random. H616 PC1, H3 PC16 (datasheet func 3).
#ifdef AWBM_PLATFORM_h616
		// H616 SMHC2: PC5=CLK PC6=CMD PC10=D0 PC13=D1 PC15=D2 PC8=D3, PC1=RST.
		static const int emmc_pins[] = {5, 6, 10, 13, 15, 8, 1};
		for (int i = 0; i < 7; ++i) {
			set_pin_mode(PORTC, emmc_pins[i], 3);
			set_pin_pull(PORTC, emmc_pins[i], PIO_PULL_UP);
			set_pin_drive(PORTC, emmc_pins[i], 2);
		}
#elif defined(AWBM_PLATFORM_h3)
		// H3 MMC2: PC5=CLK PC6=CMD PC8=D0 PC9=D1 PC10=D2 PC11=D3, PC16=RST.
		static const int emmc_pins[] = {5, 6, 8, 9, 10, 11, 16};
		for (int i = 0; i < 7; ++i) {
			set_pin_mode(PORTC, emmc_pins[i], 3);
			set_pin_pull(PORTC, emmc_pins[i], PIO_PULL_UP);
			set_pin_drive(PORTC, emmc_pins[i], 2);
		}
#endif
	}

// The SMHC module clock has to run BEFORE the controller reset: the manual's
// init flow (5.3.4.1) is Step1 "reset clock by writing 1 to
// SMHC_BGR_REG[SMHCx_RST], open clock gating ...; select clock sources and
// set division factor by configuring the SMHCx_CLK_REG", Step2 "Configure
// SMHC_CTRL to reset FIFO and controller". SMHCn_CLK_REG resets to 0, i.e.
// bit31 SCLK_GATING = "Clock is OFF" (manual 3.3.5.77), and that SCLK clocks
// the logic that clears SMHC_CTRL's self-clearing bits 2..0 - writing
// SMHC_CTRL with the module clock gated, or with the controller held in its
// hardware reset, makes the bounded self-clear poll of SD_FULL_RESET() run
// out (SPL reason word SD_STAGE_CTRL_RESET).
#ifdef AWBM_PLATFORM_h616
	// SCLK = OSC24M / M=15 / 2^N=2 / 2 (the mmc clock's fixed
	// post-divider) = 400 kHz, the identification clock, written as a full
	// value: the state the BROM left behind is not part of the contract.
	// SMHC_CLKDIV stays 0 (CCLK_ENB clear), so no clock reaches the card
	// pins during the reset; sd_set_clock() turns it on (5.3.4.1 Step3).
	SDMMC_CLK_REG = SDMMC_CLK_INIT;
	SUNXI_SD_CLKDIV(sd_cur) = 0;
	// SMHC_HWRST 0x078: 1 = "Active mode", 0 = controller and card held in
	// reset (manual 5.3.6.24). Its reset value is 1, but the chain in front
	// of this image (BROM, U-Boot, Linux all drive this controller) may
	// have left it asserted, and no soft reset completes while it is low.
	// SD_FULL_RESET() pulses it again below.
	SUNXI_SD_HWRST(sd_cur) = 1;
	udelay(10);
	SUNXI_SD_HWRST(sd_cur) = 0;
	udelay(10);
	SUNXI_SD_HWRST(sd_cur) = 1;
	udelay(300);
#endif

	// FIFO access via the AHB bus (no IDMAC), SDR, interrupts off,
	// de-bounce off, then a DMA/FIFO/soft reset (bits 2..0 self-clear)
	SUNXI_SD_CTRL(sd_cur) = 0x80000007;
	SUNXI_SD_CTYPE(sd_cur) = 0;		// bus width 1 bit
#ifdef AWBM_PLATFORM_h616
	// Response / data timeout counters (SMHC_TMOUT 0x08: bits31:8 DTO_LMT,
	// bits7:0 RTO_LMT) at their maximum, so a data phase is never cut short
	// while the FIFO is served one word per bus clock.
	SUNXI_SD_TMOUT(sd_cur) = 0xffffffff;
	// The controller bring-up: the CTRL write above only self-clears its
	// bits 2..0; the HWRST line and the FIFO read threshold are separate
	// registers that stay at their reset state.
	SD_FULL_RESET();
#endif

	// Step1's clock, in the position the H3 needs it (sd_change_clock()
	// below); the H616 has had this exact value written above, so for it
	// the write is idempotent.
	SDMMC_CLK_REG = SDMMC_CLK_INIT;
#ifdef AWBM_PLATFORM_h3
	// sd_change_clock() reprograms the source to OSC24M with both
	// dividers 1 and applies div = 0, i.e. the card runs at 24 MHz,
	// initialization included.
	sd_change_clock(0);
#endif
#ifdef AWBM_PLATFORM_h616
	sd_set_clock(SD_CLK_INIT);	// 400 kHz for the identification phase
#endif
}

void sd_send_init(void)
{
	debug("%s\n", __FUNCTION__);
	SUNXI_SD_CTYPE(sd_cur) = 0;	// bus width 1
#ifdef AWBM_PLATFORM_h616
	// RINTSTS CC is a "this command completed" bit, so the stale one the
	// BROM (which loaded this SPL through this controller) leaves behind
	// would make the wait below return before the init sequence has run.
	SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;
#endif
	SUNXI_SD_CMDARG(sd_cur) = 0;
	SUNXI_SD_CMD(sd_cur) = 0x80008000;	// CMD0, don't change clock, send init seq
	SD_WAIT(SD_STAGE_SEND_INIT, SD_BUDGET_INIT_CMD,
		SUNXI_SD_RINTSTS(sd_cur) & SUNXI_MMC_RINT_COMMAND_DONE);
	SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;	// clear interrupts
}

/* MMC/SD commands */
#define CMD0	(0)			/* GO_IDLE_STATE */
#define CMD1	(1)			/* SEND_OP_COND */
#define CMD2	(2)			/* ALL_SEND_CID */
#define CMD3	(3)			/* SEND_RELATIVE_ADDR */
#define	ACMD41	(0x80+41)	/* SEND_OP_COND (SDC) */
#define CMD6	(6)			/* SWITCH (eMMC bus width) */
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
#define ACMD6	(0x80+6)	/* SET_BUS_WIDTH */

// eMMC EXT_CSD / CMD6 SWITCH constants (Linux include/linux/mmc/mmc.h).
#define EXT_CSD_BUS_WIDTH	183
#define EXT_CSD_BUS_WIDTH_4	1
#define MMC_SWITCH_MODE_WRITE_BYTE	3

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

	// "The data line of the previous transfer has finished": the bus-idle
	// state a command is gated on. The H3 keeps its open-ended loop over
	// both STATUS busy bits (SD_BUS_IDLE_OK() folds to 1); the H616 build
	// OBSERVES bit 9 with a short bound and loads the command anyway, see
	// SD_WAIT_BUS_IDLE().
	SD_WAIT_BUS_IDLE();
	if (!SD_BUS_IDLE_OK()) {
		// Recorded, not fatal: a card that really is mid-busy answers
		// the command with a response timeout, which the CC wait
		// reports. The register reading is the SPL's SD_REG_STATUS line.
		debug("%s: bus busy at cmd %d, status %08X\n",
		      __FUNCTION__, cmd, SD_BUS_STATUS());
	}

	int is_write = cmd == CMD24 || cmd == CMD25;
	// These commands return 136-bit R2 responses; without the CMD register's
	// LONG_RESP bit7 the 48-bit window answers them with a CRC/timeout error.
	// Computed before the ACMD bit is stripped below, so ACMD13 (0x8d) matches
	// while the now-identical CMD13 (an R1 response) does not.
	int is_r2 = cmd == CMD2 || cmd == CMD9 || cmd == CMD10 || cmd == ACMD13;

	if (cmd == CMD12)
		return 0;

	if (cmd & 0x80) {	/* ACMD<n> is the command sequense of CMD55-CMD<n> */
		cmd &= 0x7F;
		n = send_cmd(CMD55, sd_rca[sd_cur] ? (sd_rca[sd_cur] << 16) : 0);
		if (n) return n;
	}

	DWORD cmdreg = 0x80000140 | cmd;	// expect response, check CRC
	if (is_r2)
		cmdreg |= SUNXI_MMC_CMD_RESP_LONG;

	if (buf) {
		if (is_write)
			cmdreg |= SUNXI_MMC_CMD_WRITE;

		if (bytes > 512)
			cmdreg |= SUNXI_MMC_CMD_AUTO_STOP;

		cmdreg |= SUNXI_MMC_CMD_DATA_EXPIRE|SUNXI_MMC_CMD_WAIT_PRE_OVER;

		SUNXI_SD_BLKSIZ(sd_cur) = bytes < 512 ? bytes : 512;
		SUNXI_SD_BYTCNT(sd_cur) = bytes;
	}

	SUNXI_SD_CMDARG(sd_cur) = arg;

	debug("cmd reg %08X\n", cmdreg);
	SUNXI_SD_CMD(sd_cur) = cmdreg;

	if (buf) {
		const DWORD wait_bit = is_write ? SUNXI_MMC_STATUS_FIFO_FULL :
						  SUNXI_MMC_STATUS_FIFO_EMPTY;
		DWORD *buf32 = (DWORD *)buf;
		for (int i = 0; i < bytes / 4; ++i) {
			SD_WAIT(SD_STAGE_FIFO, SD_BUDGET_FIFO,
				!(SUNXI_SD_STATUS(sd_cur) & wait_bit));
			if (!SD_WAIT_OK())
				break;	/* the data-over wait reports the failure */
			if (is_write)
				SUNXI_SD_FIFO(sd_cur) = buf32[i];
			else
				buf32[i] = SUNXI_SD_FIFO(sd_cur);
		}
	}

	SD_WAIT(SD_STAGE_CMD_DONE, SD_BUDGET_INIT_CMD,
		SUNXI_SD_RINTSTS(sd_cur) & SUNXI_MMC_RINT_COMMAND_DONE);
	if (!SD_WAIT_OK()) {
		SD_ERROR_RESET();
		return 0x80 | cmd;
	}

	if (buf) {
		DWORD waitflag;
		if (bytes > 512)
			waitflag = SUNXI_MMC_RINT_AUTO_COMMAND_DONE;
		else
			waitflag = SUNXI_MMC_RINT_DATA_OVER;
		SD_WAIT(SD_STAGE_DATA_OVER, SD_BUDGET_DATA,
			SUNXI_SD_RINTSTS(sd_cur) & waitflag);
		if (!SD_WAIT_OK()) {
			SD_ERROR_RESET();
			return 0x80 | cmd;
		}
	}

	// End of command: the FIFO reset only (its self-clear is polled,
	// bounded); the card clock survives it, unlike the full reset of the
	// error path.
	SUNXI_SD_RINTSTS(sd_cur) = 0xffffffff;
	SD_SOFT_RESET();	// reset FIFO
	debug("resp0 %08X\n", SUNXI_SD_RESP0(sd_cur));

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
/* Map pdrv to the controller instance                                   */
/*-----------------------------------------------------------------------*/

// pdrv 0 = the SD slot (SDMMC_CONTROLLER), pdrv 1 = the eMMC
// (EMMC_CONTROLLER). Returns 0 and sets sd_cur on success; non-zero for a
// drive this driver does not drive (no eMMC on this board, or pdrv >= 2 which
// is the USB backend). The caller must not touch the hardware then.
static int select_instance (BYTE pdrv)
{
	if (pdrv == 0) {
		sd_cur = SDMMC_CONTROLLER;
		return 0;
	}
	if (pdrv == 1) {
#if AWBM_BOARD_HAS_EMMC
		sd_cur = EMMC_CONTROLLER;
		return 0;
#else
		return 1;
#endif
	}
	return 1;
}


/*-----------------------------------------------------------------------*/
/* Get Disk Status                                                       */
/*-----------------------------------------------------------------------*/

DSTATUS mmc_disk_status (
	BYTE pdrv			/* Physical drive number */
)
{
	DSTATUS s;

	if (select_instance(pdrv)) return STA_NOINIT;

#ifdef AWBM_PLATFORM_h616
	// BOARD-SPECIFIC (board.h): the card-detect switch belongs to the SD
	// slot (controller 0); the eMMC is soldered down and has no switch. An
	// empty slot is reported without the CMD13 below, which times out on
	// every poll of a board with no card.
	if (sd_cur == 0 && !sd_card_present()) {
		Stat[sd_cur] = STA_NOINIT;
		return Stat[sd_cur];
	}
#endif

	/* Check if the card is kept initialized */
	s = Stat[sd_cur];
	if (!(s & STA_NOINIT)) {
		if (send_cmd(CMD13, sd_rca[sd_cur] << 16))	/* Read card status */
			s = STA_NOINIT;
	}
	Stat[sd_cur] = s;

	return s;
}



/*-----------------------------------------------------------------------*/
/* Initialize Disk Drive                                                 */
/*-----------------------------------------------------------------------*/

// eMMC identification, after sd_send_init() has run CMD0: CMD1 with the full
// OCR window (EMMC_OP_COND) until the card is ready, then CID / RCA / select /
// block length, then a switch to the 4-bit bus. Returns 0 on success. eMMC is
// block-addressed, so the caller sets CT_MMC | CT_BLOCK.
static int emmc_identify (void)
{
	UINT tmr;

	for (tmr = 1000; tmr; tmr--) {		/* Wait for leaving idle state */
		if (send_cmd(CMD1, EMMC_OP_COND) == 0 &&
		    (SUNXI_SD_RESP0(sd_cur) & OCR_BUSY))
			break;
		udelay(1000);
	}
	if (!tmr)
		return 1;

	if (send_cmd(CMD2, 0))			/* ALL_SEND_CID */
		return 1;
	udelay(1000);			// as in the SD path: let the R2 settle
	if (send_cmd(CMD3, 1 << 16))		/* SET_RELATIVE_ADDR, RCA = 1 */
		return 1;
	sd_rca[sd_cur] = 1;
	if (send_cmd(CMD7, sd_rca[sd_cur] << 16))	/* SELECT_CARD */
		return 1;
	if (send_cmd(CMD16, 512))			/* SET_BLOCKLEN */
		return 1;

	// CMD6 SWITCH, byte mode: EXT_CSD_BUS_WIDTH = 4-bit. The cmd-set bits
	// [2:0] are left 0, the encoding u-boot's mmc_switch() uses.
	if (send_cmd(CMD6, (MMC_SWITCH_MODE_WRITE_BYTE << 24) |
			   (EXT_CSD_BUS_WIDTH << 16) |
			   (EXT_CSD_BUS_WIDTH_4 << 8)) == 0) {
		// The card holds DAT0 busy while it switches the bus; the
		// controller's bus width must only follow once it has.
		SD_OBSERVE(!(SUNXI_SD_STATUS(sd_cur) &
			   SUNXI_MMC_STATUS_CARD_DATA_BUSY),
			   SD_BUDGET_BUS_BUSY);
		SUNXI_SD_CTYPE(sd_cur) = 1;
#ifdef AWBM_PLATFORM_h616
		sd_ctype[sd_cur] = 1;
#endif
	}
	return 0;
}

DSTATUS mmc_disk_initialize (
	BYTE pdrv		/* Physical drive number */
)
{
	BYTE ty, cmd;
	UINT tmr, rca;
	DSTATUS s;

	if (select_instance(pdrv))
		return STA_NOINIT;

	if (sd_cur == 0) {
#ifdef AWBM_PLATFORM_h616
		// BOARD-SPECIFIC (board.h): with the card-detect switch saying
		// "no card" the identification sequence below cannot succeed,
		// and it costs seconds of command timeouts - leave immediately.
		if (!sd_card_present())
			return STA_NOINIT;
#endif
	}

	udelay(1000);
	init_port();
	sd_rca[sd_cur] = 0;

	sd_send_init();		/* CMD0 + init sequence, SD and eMMC alike */

	if (sd_cur == EMMC_CONTROLLER) {
		s = emmc_identify() ? STA_NOINIT : 0;
		CardType[sd_cur] = s ? 0 : (CT_MMC | CT_BLOCK);
#ifdef AWBM_PLATFORM_h616
		if (!s)
			sd_set_clock(SD_CLK_FAST);
#endif
		Stat[sd_cur] = s;
		return s;
	}

	ty = 0;

	if (send_cmd(CMD0, 0) == 0) {
		if (send_cmd(CMD8, 0x1AA) == 0) {
			if (SUNXI_SD_RESP0(sd_cur) == 0x01AA) {
				for (tmr = 1000; tmr; tmr--) {			/* Wait for leaving idle state (ACMD41 with HCS bit) */
					if (send_cmd(ACMD41, OCR_HCS | MMC_VDD_32_33 | MMC_VDD_33_34) == 0 &&
					    (SUNXI_SD_RESP0(sd_cur) & OCR_BUSY)) break;
					udelay(1000);
				}
				ty = SUNXI_SD_RESP0(sd_cur) & OCR_HCS ? CT_SD2 | CT_BLOCK : CT_SD2;
			}
		} else {							/* SDv1 or MMCv3 */
			if (send_cmd(ACMD41, 0) == 0) 	{
				ty = CT_SD1; cmd = ACMD41;	/* SDv1 */
			} else {
				ty = CT_MMC; cmd = CMD1;	/* MMCv3 */
			}
			for (tmr = 1000; tmr; tmr--) {			/* Wait for leaving idle state */
				if (send_cmd(cmd, 0) == 0 &&
				    (SUNXI_SD_RESP0(sd_cur) & OCR_BUSY))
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
				rca = SUNXI_SD_RESP0(sd_cur) >> 16;
				sd_rca[sd_cur] = rca;
				if (send_cmd(CMD7, rca << 16) != 0)
					ty = 0;
			}
		} else
			ty = 0;
	}
	// Switch SD cards to 4-bit bus width (ACMD6 arg 2).
#ifdef AWBM_PLATFORM_h616
	sd_ctype[sd_cur] = 0;
#endif
	if (ty && (ty & CT_SDC)) {
		if (send_cmd(ACMD6, 2) == 0) {
			SUNXI_SD_CTYPE(sd_cur) = 1;
#ifdef AWBM_PLATFORM_h616
			sd_ctype[sd_cur] = 1;
#endif
		}
	}
#ifdef AWBM_PLATFORM_h616
	if (ty) {
		sd_set_clock(SD_CLK_FAST);
	}
#endif
	CardType[sd_cur] = ty;
	s = ty ? 0 : STA_NOINIT;
	Stat[sd_cur] = s;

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
	BYTE pdrv,			/* Physical drive number */
	BYTE *buff,			/* Pointer to the data buffer to store read data */
	DWORD sector,		/* Start sector number (LBA) */
	UINT count			/* Sector count (1..128) */
)
{
	if (select_instance(pdrv)) return RES_NOTRDY;
	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;
	if (!count) return RES_PARERR;
	if (!(CardType[sd_cur] & CT_BLOCK)) sector *= 512;	/* Convert LBA to byte address if needed */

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
	BYTE pdrv,			/* Physical drive number */
	const BYTE *buff,		/* Pointer to the data to be written */
	DWORD sector,		/* Start sector number (LBA) */
	UINT count			/* Sector count (1..128) */
)
{
	if (select_instance(pdrv)) return RES_NOTRDY;
	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;
	if (!count) return RES_PARERR;
	if (!(CardType[sd_cur] & CT_BLOCK)) sector *= 512;	/* Convert LBA to byte address if needed */

	if (count == 1) {	/* Single block write */
		if (send_cmd_data(CMD24, sector, (BYTE *)buff, 512) == 0)	/* WRITE_BLOCK */
			count = 0;
	}
	else {				/* Multiple block write */
		if (CardType[sd_cur] & CT_SDC) send_cmd(ACMD23, count);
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
	BYTE pdrv,		/* Physical drive number */
	BYTE cmd,		/* Control code */
	void *buff		/* Buffer to send/receive control data */
)
{
	DRESULT res;
	BYTE n, csd[16];
	DWORD cs;

	if (select_instance(pdrv)) return RES_NOTRDY;
	if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;	/* Check if card is in the socket */

	res = RES_ERROR;
	switch (cmd) {
		case CTRL_SYNC :		/* Make sure that no pending write process */
			// XXX: How?
			res = RES_OK;
			break;

		case GET_SECTOR_COUNT :	/* Get number of sectors on the disk (DWORD) */
			// CMD9 has no data phase: the CSD arrives in the 136-bit R2
			// response, captured in RESP3..RESP0.
			{
			if (send_cmd(CMD9, sd_rca[sd_cur] << 16) == 0) {
				DWORD r3 = SUNXI_SD_RESP3(sd_cur), r2 = SUNXI_SD_RESP2(sd_cur);
				DWORD r1 = SUNXI_SD_RESP1(sd_cur), r0 = SUNXI_SD_RESP0(sd_cur);
				// The SMHC stores the CSD in the R2 capture left-shifted by
				// one bit; shift right by one to recover it before unpacking.
				DWORD q3 = (r3 >> 1) | (r2 << 31);
				DWORD q2 = (r2 >> 1) | (r1 << 31);
				DWORD q1 = (r1 >> 1) | (r0 << 31);
				DWORD q0 = (r0 >> 1);
				csd[0] = q3 >> 24; csd[1] = q3 >> 16; csd[2] = q3 >> 8; csd[3] = q3;
				csd[4] = q2 >> 24; csd[5] = q2 >> 16; csd[6] = q2 >> 8; csd[7] = q2;
				csd[8] = q1 >> 24; csd[9] = q1 >> 16; csd[10] = q1 >> 8; csd[11] = q1;
				csd[12] = q0 >> 24; csd[13] = q0 >> 16; csd[14] = q0 >> 8; csd[15] = q0;
				if ((csd[0] >> 6) >= 2) {
					// eMMC CSD (structure 2 = system spec 4.1+, 3 = version
					// coded in EXT_CSD). Above 2GB the CSD C_SIZE saturates
					// at 0xFFF (JESD84-B51 7.3.12), so the EXT_CSD SEC_COUNT
					// (7.4.52, density = SEC_COUNT x 512B) is the source of
					// truth; a failed EXT_CSD read reports an error instead
					// of the saturated CSD. CMD8 SEND_EXT_CSD (6.6.20): R1
					// response, argument is stuff bits, the 512-byte EXT_CSD
					// arrives as a data block.
					BYTE ext_csd[512];
					if (send_cmd_data(CMD8, 0, ext_csd, 512) == 0) {
						// SEC_COUNT [215:212], LSB at byte 212, in 512B sectors.
						*(DWORD*)buff = ext_csd[212] | ((DWORD)ext_csd[213] << 8) |
							((DWORD)ext_csd[214] << 16) |
							((DWORD)ext_csd[215] << 24);
						res = RES_OK;
					}
				} else if ((csd[0] >> 6) == 1) {	/* SDC ver 2.00 */
					cs = csd[9] + ((WORD)csd[8] << 8) + ((DWORD)(csd[7] & 63) << 16) + 1;
					*(DWORD*)buff = cs << 10;
					res = RES_OK;
				} else {					/* SDC ver 1.XX or MMC */
					n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
					cs = (csd[8] >> 6) + ((WORD)csd[7] << 2) + ((WORD)(csd[6] & 3) << 10) + 1;
					*(DWORD*)buff = cs << (n - 9);
					res = RES_OK;
				}
			}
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
