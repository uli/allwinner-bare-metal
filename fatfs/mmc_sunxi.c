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
// (board.h): the OrangePi Zero2 has it on mmc0 = SMHC0 (pins PF0..PF5, clock
// SMHC0_CLK_REG at CCU+0x830, gate SMHC_BGR_REG bit0/bit16).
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

// The SMHC register file continues far behind this driver's original window,
// and the three registers below are what the reference drivers of this IP
// (u-boot's drivers/mmc/sunxi_mmc.c, mainline's drivers/mmc/sunxi-mmc.c) add
// on the H6/H616 generation. They exist only there: the H3's SDMMC has no
// HWRST/THLD/SAMP_DL line, which is why the whole block is guarded.
#ifdef AWBM_PLATFORM_h616
// SMHC_HWRST 0x078: 0 = the controller is HELD in reset, 1 = running (its
// reset value). The self-clearing bits of SMHC_CTRL do not reach the card
// state machines, the AHB interface or SMHC_CLKDIV, so the reference bring-up
// pulses this line (u-boot sunxi_mmc_reset(): assert, 10 us, de-assert,
// 300 us).
#define SUNXI_SD_HWRST(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x078)
// SMHC_THLD 0x100: bits27:16 CARD_RD_THLD (u-boot programs 512), bit0
// SDMMC_RD_THLD_ENB and bit2 SDMMC_WR_THLD_ENB. u-boot's comment on the same
// write: "Setup FIFO R/W threshold. Needed on H616." The reset value of the
// register is 0 = threshold disabled, and a controller reset restores that 0.
#define SUNXI_SD_THLD(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x100)
#define SUNXI_SD_THLD_VALUE	((512 << 16) | BIT(2) | BIT(0))
// SMHC_SAMP_DL 0x144: bit7 SAMP_DL_SW_EN = take the sample point of the
// card-return path from bits5:0 (the software delay) instead of from the
// auto-calibration block, which needs a trained bus (SMHC_NTSR 0x5c, 4-bit
// mode). The H616 reference driver writes BIT(7) with the delay at 0 at every
// clock change; that is the right state for the slow 1-bit bus this driver
// runs, whose timing needs no tuning.
#define SUNXI_SD_SAMPDL(n)	*(volatile uint32_t *)(SUNXI_SD_BASE(n) + 0x144)
#define SUNXI_SD_SAMPDL_SW_EN	BIT(7)

// SMHC_CLKDIV bit31 MASK_DATA0, manual 5.3.6.2: "0: Do not mask data0 when
// update clock, 1: Mask data0 when update clock". The "update clock" command
// (SMHC_CMD bit21) is the only moment the manual gives this bit a meaning, and
// the reference driver of this IP generation uses it exactly there: mainline's
// sunxi_mmc_oclk_onoff() sets it for the SDXC_UPCLK_ONLY command on every
// variant with mask_data0 = true - sun50i-a64, sun50i-h6, sun50i-h5-new, the
// generation the H616's SMHC belongs to - and clears it again right after the
// command. It exists because the DAT0 pad is sampled while its clock is being
// changed, and SMHC_STATUS bit9 is "the INVERTED level of DATA[0]"
// (manual 5.3.6.16): an unmasked clock update leaves that bit latched at the
// level the transition produced, i.e. it reports "card data busy" forever
// afterwards.
#define SUNXI_SD_CLKDIV_MASK_DATA0	BIT(31)

// SMHC_CTRL bit1 FIFO_RST, manual 5.3.6.2: "Reset FIFO. This bit is
// auto-cleared after completion of the reset operation". This is the bit the
// H3 driver's per-command "SMHC_CTRL |= 2" write sets, and the bit u-boot's
// end-of-command write sets (readl(gctrl) | SUNXI_MMC_GCTRL_FIFO_RESET);
// bit0 SOFT_RST is the whole controller and must not be part of it - see
// SD_SOFT_RESET() below.
#define SUNXI_SD_CTRL_FIFO_RESET	BIT(1)
#endif

/*-------------------------------------------------------------------------*/
/* Bounded hardware waits                                                  */
/*-------------------------------------------------------------------------*/
// Every "spin until the hardware gets there" loop of this driver is bounded,
// and the first one that runs out latches a reason code. That is not
// cosmetics: this file is linked into the H616 SPL (configure.sh's
// SPL_SOURCES), where the last printed line is the ONLY report a board gives,
// so an open-ended loop is a board that stops in total silence. The manual's
// SD init flow (5.3.4.1) bounds every one of these waits ("... until timeout,
// then exit the process"), and the proven drivers of this IP do the same:
// lib-h3's device/mmc/mmc_bsp.c uses 0xfffff..0xffffff iteration budgets and
// reports which one expired, mainline's sunxi-mmc.c uses 250 ms / 1 s
// timeouts, u-boot's sunxi_mmc.c 1 s / 2 s.
//
//   SD_WAIT(stage, bound, cond)  spin while cond is false, udelay(10) per
//                                iteration, at most "bound" iterations
//   SD_WAIT_OK()                 1 = the loop ended on its condition,
//                                0 = it ran out of budget
// The stage of the first loop that ran out, with the RINTSTS error bits that
// were set at that moment, becomes the code sdmmc_wait_failure() reports.
//
// The H3 build keeps the open-ended loops this driver has always had (port
// work never changes H3 behaviour): there the macro expands to exactly the
// original "while (!(cond)) {}" and SD_WAIT_OK() folds to true.
#ifdef AWBM_PLATFORM_h616
// The RINTSTS bits that report a broken transfer. They are deliberately NOT
// treated as fatal here: this driver asks for a CRC check on every command,
// including the ones whose response format carries no CRC (R3 = CMD1/CMD58,
// and the ACMD41 loop runs while the card is idle), so the "CRC error" bit is
// routinely set by traffic that works - lib-h3's driver only reads these bits
// inside a bounded wait, and the two Linux drivers only after a timeout. They
// are recorded in the failure code, which is what makes them diagnosable.
#define SUNXI_MMC_RINT_ERR_MASK		(BIT(1) | BIT(6) | BIT(7) | BIT(8) | \
					 BIT(9) | BIT(11) | BIT(12) | BIT(13) | \
					 BIT(15))

enum sd_wait_stage {
	SD_STAGE_CTRL_RESET = 1,	// SMHC_CTRL bits 2..0 self-clear
	SD_STAGE_CLK_UPDATE,		// SMHC_CMD bit31 after a clock change
	SD_STAGE_SEND_INIT,		// the init-sequence command
	SD_STAGE_PRE_BUSY,		// SMHC_STATUS says "busy" before a
					// command; since fix 7 the H616 build
					// only ever OBSERVES that state (see
					// SD_WAIT_BUS_IDLE), so this stage is
					// no longer latched - it stays in the
					// table so a report of an older image
					// still decodes
	SD_STAGE_CMD_DONE,		// RINTSTS CC of a command
	SD_STAGE_FIFO,			// FIFO empty / full in a data phase
	SD_STAGE_DATA_OVER,		// RINTSTS DTC / ACD of a data phase
};

// Budgets in SD_WAIT's udelay(10) steps, i.e. ~10 ms per 1000 steps. All of
// them are far above what the hardware needs at 400 kHz / 3 MHz, so a running
// card never notices them; they exist to turn a stop into a report.
#define SD_BUDGET_CTRL_RESET	1000u	// a reset completes in microseconds;
					// mainline's bound is 250 ms and it
					// calls a reset that never finishes
					// "fatal err reset timeout"
#define SD_BUDGET_CLK_UPDATE	1000u	// u-boot and mainline bound the
					// "change clock" command at 1 s / 2 s
#define SD_BUDGET_INIT_CMD	10000u	// a command at 400 kHz completes in ms
#define SD_BUDGET_BUS_BUSY	1000u	// the pre-command "card data busy"
					// OBSERVATION (SD_WAIT_BUS_IDLE, not
					// SD_WAIT: it is not fatal). A card
					// releases DAT0 within a few card
					// clocks at the end of a transfer;
					// u-boot's bound for the only busy
					// wait the reference drivers have -
					// the one after an R1B command - is
					// 2 s. Deliberately short: the
					// observation is self-limiting, and a
					// meaningless indication must not add
					// up over the 1000-iteration ACMD41
					// loop of the identification sequence.
#define SD_BUDGET_FIFO		100000u	// 512 words at 3 MHz need ~0.2 ms
#define SD_BUDGET_DATA		100000u	// the same, for DTC / ACD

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
				((SUNXI_SD_RINTSTS(0) &			\
				  SUNXI_MMC_RINT_ERR_MASK) << 8);	\
	} while (0)

#define SD_WAIT_OK()			(sd_wait_left != 0)

// SD_OBSERVE(cond, bound) / SD_OBSERVE_OK(): the same bounded spin as SD_WAIT,
// but an expiry is NOT a failure - it is recorded and the boot continues. For
// the one controller state that no reference driver of this IP treats as
// authoritative at command time.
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
// version of DATA[0]", manual 5.3.6.16) and nothing else. Bit 10 FSM_BUSY is
// the controller's internal data state machine, and no reference driver reads
// it - mainline #defines SDXC_DATA_FSM_BUSY and never uses it; u-boot's
// sunxi_mmc_send_cmd_common() reads bit 9 exactly once, AFTER the command, and
// only for an R1B (busy) response, bounded at 2 s; mainline's .card_busy is
// bit 9, which the mmc core calls after a write, bounded, and whose timeout is
// a warning, not a failed request; lib-h3's driver has no pre-command STATUS
// check at all. The only pre-command ordering the manual's transfer flows ask
// for is SMHC_CMD bit13 WAIT_PRE_OVER, which this driver sets on every data
// command. A busy indication at command time is therefore a fact to record,
// not a reason to stop booting:
//   - the DAT0 level is trustworthy only while DAT0 is not masked, and the
//     clock updates of sd_set_clock() mask it (SMHC_CLKDIV bit31, fix 7)
//     exactly because the pad is sampled while its clock changes;
//   - a card that really is mid-busy ignores a command, and the driver's
//     bounded RINTSTS-CC wait then reports that as the truth (stage 5 with the
//     response-timeout bit) instead of blaming a register reading;
//   - the state is latched once and the observation then stops for the rest of
//     the session: the register has proven that it does not report the card
//     here, so paying its bound in front of every command - the identification
//     sequence issues thousands - buys nothing.
#define SD_WAIT_BUS_IDLE()	do {					\
		if (!sd_bus_stuck) {					\
			SD_OBSERVE(!(SUNXI_SD_STATUS(0) &		\
				SUNXI_MMC_STATUS_CARD_DATA_BUSY),	\
				SD_BUDGET_BUS_BUSY);			\
			if (!SD_OBSERVE_OK())				\
				sd_bus_stuck = SUNXI_SD_STATUS(0);	\
		}							\
	} while (0)
#define SD_BUS_IDLE_OK()	(sd_bus_stuck == 0)
#define SD_BUS_STATUS()		sd_bus_stuck

// The reason code of the first SMHC wait that ran out (0 = none has). The SPL
// prints it as the reason of its fatal message - the only report a board
// gives - so a stopped boot names the loop and the controller's own error
// bits, instead of being a board that went silent.
uint32_t sdmmc_wait_failure (void)
{
	return sd_wait_failed;
}

// One register of the controller, for the SPL's failure report: the stage byte
// of sdmmc_wait_failure() names the loop that ran out, these say what the
// controller and the card lines were doing while it ran. The read lives here,
// where this driver's register macros live.
#define SD_REG_CTRL		0
#define SD_REG_CLKDIV		1
#define SD_REG_CTYPE		2
#define SD_REG_STATUS		3
#define SD_REG_RINTSTS		4
#define SD_REG_CMD		5
#define SD_REG_HWRST		6

uint32_t sdmmc_reg (uint32_t which)
{
	switch (which) {
	case SD_REG_CTRL:	return SUNXI_SD_CTRL(0);
	case SD_REG_CLKDIV:	return SUNXI_SD_CLKDIV(0);
	case SD_REG_CTYPE:	return SUNXI_SD_CTYPE(0);
	case SD_REG_STATUS:	return SUNXI_SD_STATUS(0);
	case SD_REG_RINTSTS:	return SUNXI_SD_RINTSTS(0);
	case SD_REG_CMD:	return SUNXI_SD_CMD(0);
	case SD_REG_HWRST:	return SUNXI_SD_HWRST(0);
	default:		return 0;
	}
}
#else	// AWBM_PLATFORM_h3: the driver's original open-ended loops
#define SD_WAIT(stage, bound, cond)	while (!(cond)) {}
#define SD_WAIT_OK()			(1)
// The driver's original pre-command bus-idle loop over both STATUS bits,
// open-ended as it has always been on the H3, and a bus-idle result that is
// always "fine": the follow-up "if (!SD_BUS_IDLE_OK())" of send_cmd_data()
// folds to nothing, so the H3 build keeps exactly the code text it had.
#define SD_WAIT_BUS_IDLE()	while (!(SUNXI_SD_STATUS(0) & \
				  (SUNXI_MMC_STATUS_CARD_DATA_BUSY | \
				   SUNXI_MMC_STATUS_FSM_BUSY))) {}
#define SD_BUS_IDLE_OK()	(1)
#define SD_BUS_STATUS()		SUNXI_SD_STATUS(0)
#endif

// The controller reset at the end of every command, and the recovery of a
// command that failed.
#ifdef AWBM_PLATFORM_h616
// End of a command is a FIFO reset and nothing else - the faithful translation
// of the H3 line below ("SMHC_CTRL |= 2"), and the same write u-boot ends a
// command with: "writel(readl(&priv->reg->gctrl) | SUNXI_MMC_GCTRL_FIFO_RESET,
// &priv->reg->gctrl)". It must NOT be the 0x80000007 write: SMHC_CTRL bit0
// SOFT_RST resets the WHOLE controller, and SMHC_CLKDIV's reset value is
// 0x0000_0000, i.e. CCLK_ENB (bit16) clear - the card clock dies behind the
// command. That is why the reference drivers always program the clock AFTER a
// controller reset (the manual's init flow 5.3.4.1 puts Step3's clock behind
// Step2's reset, u-boot's error path is "writel(GCTRL_RESET);
// mmc_update_clk()", mainline's sunxi_mmc_reset_host() is followed by
// sunxi_mmc_clk_set_rate()): a full controller reset at the end of a command
// makes the NEXT command's first wait run out. The FIFO bit self-clears
// ("auto-cleared after completion of the reset operation", manual 5.3.6.2), so
// it is polled - bounded, which with clearing the status are the two things
// the H3 driver never needed.
#define SD_SOFT_RESET()	do {						\
		SUNXI_SD_CTRL(0) |= SUNXI_SD_CTRL_FIFO_RESET;		\
		SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,	\
			!(SUNXI_SD_CTRL(0) &				\
			  SUNXI_SD_CTRL_FIFO_RESET));			\
		SUNXI_SD_RINTSTS(0) = 0xffffffff;			\
	} while (0)
// A command that ran out is recovered the way both reference drivers recover
// one: the full controller reset, and behind it everything that reset erased,
// the card clock above all (u-boot's "writel(GCTRL_RESET); mmc_update_clk()",
// mainline's reset host + set rate). sd_error_reset() is the function further
// down, which also restores CTYPE, TMOUT, THLD and the sample delay.
#define SD_ERROR_RESET()	sd_error_reset()
#else
#define SD_SOFT_RESET()	SUNXI_SD_CTRL(0) |= 2
// The H3 has no clock to lose behind that write: its card clock is the CCU
// divider that init_port() programs once, and this is the recovery line the
// H3 error path has always had.
#define SD_ERROR_RESET()	SUNXI_SD_CTRL(0) |= 2
#endif

// The whole controller bring-up of the reference driver, which the H616 SPL of
// u-boot runs as the mmc "init" entry point BEFORE the identification
// commands: the soft reset with the self-clear wait, the HWRST pulse, and the
// FIFO read threshold, which the reset leaves at its disabled 0. A controller
// a previous boot stage has used - the BROM loads THIS SPL from this card, and
// U-Boot or Linux may have run the card before this image - is otherwise left
// in a state whose very first "change clock" command never completes.
// The write below is the full reset - DMA, FIFO and the controller itself. The
// card clock is re-programmed behind it, as the manual's init flow and both
// reference drivers do: init_port() runs this macro and then sd_set_clock().
// SD_SOFT_RESET() is the FIFO bit only and cannot stand in for the bring-up.
// No "//" comment may sit INSIDE a multi-line macro body: backslash-newline
// splicing is translation phase 2, comment removal phase 3, so a "//" there
// silently swallows the rest of the macro - the body becomes "do {" and every
// caller turns into a syntax error.
#ifdef AWBM_PLATFORM_h616
#define SD_FULL_RESET()	do {						\
		SUNXI_SD_CTRL(0) = 0x80000007;				\
		SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,	\
			!(SUNXI_SD_CTRL(0) & 7));			\
		udelay(1000);	/* u-boot: 1 ms after the soft reset */	\
		SUNXI_SD_HWRST(0) = 0;	/* 0 = held in reset */		\
		udelay(10);						\
		SUNXI_SD_HWRST(0) = 1;					\
		udelay(300);						\
		SUNXI_SD_THLD(0) = SUNXI_SD_THLD_VALUE;			\
		SUNXI_SD_RINTSTS(0) = 0xffffffff;			\
	} while (0)
#else
#define SD_FULL_RESET()
#endif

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
//   clkreg -> SMHC0_CLK_REG (SCLK = 24 MHz / M / 2^N / 2, bit31 = SCLK_GATING;
//            M = bits3:0 + 1, N = bits9:8, and the mmc clock has a FIXED /2
//            post-divider software cannot change - the same M/N/mux/gate and
//            post-divider mainline's ccu-sun50i-h616.c describes)
//   div    -> SMHC_CLKDIV (card clock = SCLK / (2 * div), 0 = no division;
//            bit16 = CCLK_ENB turns the card clock on)
// Writing the "change clock" command (bit 21 of SMHC_CMD) is what makes the
// controller apply the new divider; the clock is off while the source is
// changed.
// The whole block is H616-only (the enclosing #ifdef covers it): the H3 keeps
// sd_change_clock() above, whose card clock needs no work after init_port().

// The card clock this driver currently runs: sd_set_clock() is the only writer
// of it, and a controller reset erases it (SMHC_CLKDIV's reset value is 0,
// CCLK_ENB clear), so sd_error_reset() needs the values to put it back - the
// step u-boot's error path takes ("writel(GCTRL_RESET); mmc_update_clk()").
static DWORD sd_clock_reg;	// the SMHC0_CLK_REG value (source + dividers)
static DWORD sd_clock_div;	// the SMHC_CLKDIV CCLK_DIV field value

// One "apply the card clock" step, transcribed from mainline's
// sunxi_mmc_oclk_onoff(): the clock-update command (SMHC_CMD bit21) is run
// with SMHC_CLKDIV bit31 MASK_DATA0 set, and the bit is cleared again right
// afterwards. Mainline sets it on exactly the variants with mask_data0 = true
// - sun50i-a64, sun50i-h6, sun50i-h5-new, the generation the H616's SMHC
// belongs to - and the manual documents the bit as "Mask data0 when update
// clock" (5.3.6.2). Its purpose is SMHC_STATUS bit9, "Inverted version of
// DATA[0]" (5.3.6.16): the clock update samples the DAT0 pad while its clock
// is changing, and unmasked, the level that transition leaves is latched into
// bit9, where it reads as "card data busy" for as long as the pad is not
// driven again. That is the state the pre-command bus-idle check of
// send_cmd_data() used to run into.
static void sd_clock_update (DWORD clkdiv_value)
{
	SUNXI_SD_CLKDIV(0) = clkdiv_value | SUNXI_SD_CLKDIV_MASK_DATA0;
	SUNXI_SD_CMD(0) = 0x80202000;	// "update clock", no command sent
	SD_WAIT(SD_STAGE_CLK_UPDATE, SD_BUDGET_CLK_UPDATE,
		!(SUNXI_SD_CMD(0) & SUNXI_MMC_CMD_LOAD));
	// The clock is stable again, so DAT0 belongs to the card once more:
	// without this write the driver would run with a status register that
	// reports the last clock edge instead of the card.
	SUNXI_SD_CLKDIV(0) = clkdiv_value;
}

static void sd_set_clock(DWORD clkreg, DWORD div)
{
	debug("%s clkreg %08X div %d\n", __FUNCTION__, clkreg, div);

	sd_clock_reg = clkreg;		// remembered for sd_error_reset()
	sd_clock_div = div;

	// The "change clock" command (bit21) is a command like any other: the
	// controller applies the divider and then clears SMHC_CMD bit31
	// "command load". That write self-clears only once the controller is
	// able to run a command, so this is the first thing in the boot that
	// depends on the reset sequence of SD_FULL_RESET() - and it used to be
	// an open-ended poll, which is where the SD boot stopped.
	// Card clock off, DAT0 masked for the clock change.
	sd_clock_update(0);

	SDMMC_CLK_REG = clkreg;

	// The sample point of the card-return path: the H616 reference driver
	// (u-boot sunxi_mmc_config_clock(), mainline sunxi_mmc_config_clock())
	// enables the software sample delay - with the delay at 0 - at every
	// clock change, because the auto-calibrated delay is only valid for a
	// trained (4-bit, fast) bus. The reset value of this register selects
	// the hardware block, so a driver that never tunes anything has to
	// take it out of the path here.
	SUNXI_SD_SAMPDL(0) = SUNXI_SD_SAMPDL_SW_EN;

	// CCLK_ENB | divider, applied with the same masked "update clock".
	sd_clock_update(0x10000 | div);

	SUNXI_SD_RINTSTS(0) = 0xffffffff;	// clear interrupts
}

// The recovery of a command that ran out (SD_ERROR_RESET's H616 half), the way
// both reference drivers recover one: the FULL controller reset and behind it
// everything that reset erased, the card clock above all - u-boot's error path
// is "writel(GCTRL_RESET); mmc_update_clk()", mainline's is
// sunxi_mmc_reset_host() + sunxi_mmc_clk_set_rate(), and the manual's init
// flow (5.3.4.1) likewise puts the clock programming of Step3 behind the
// controller reset of Step2. SMHC_CLKDIV resets to 0, i.e. CCLK_ENB clear, so
// a reset that is not followed by the clock is a dead card clock.
// The HWRST line is deliberately NOT pulsed here: u-boot's error path does not
// touch it, and a hardware reset deselects the card, which would turn a
// recoverable timeout into a card that silently forgot the identification.
static void sd_error_reset (void)
{
	debug("%s\n", __FUNCTION__);

	SUNXI_SD_CTRL(0) = 0x80000007;	// DMA + FIFO + controller, bits self-clear
	SD_WAIT(SD_STAGE_CTRL_RESET, SD_BUDGET_CTRL_RESET,
		!(SUNXI_SD_CTRL(0) & 7));
	udelay(1000);			// u-boot: 1 ms after the soft reset
	// The registers init_port() programs and a controller reset erases, in
	// that order: bus width, the full timeout counters, the FIFO read
	// threshold, and the clock on top (sd_set_clock() sets the sample
	// delay, the divider and CCLK_ENB, and clears the status itself).
	SUNXI_SD_CTYPE(0) = 0;
	SUNXI_SD_TMOUT(0) = 0xffffffff;
	SUNXI_SD_THLD(0) = SUNXI_SD_THLD_VALUE;
	sd_set_clock(sd_clock_reg, sd_clock_div);
}

// Initialization clock: OSC24M / 15(M) / 2^1(N) / 2(post-divider) = 400 kHz
// with SMHC_CLKDIV divided by 0 = no division, which is the SD spec limit for
// the identification commands (CMD0 ... CMD5).
#define SD_CLK_INIT		SDMMC_CLK_INIT, 0
// Operating clock once the card is known to respond: OSC24M / 1 / 1 / 2 =
// 12 MHz, divided by SMHC_CLKDIV 2 (a factor of 4) -> 3 MHz, on a 1-bit bus.
// (The H3 driver reaches 24 MHz here; this driver deliberately stays slow, as
// no sample-delay tuning for the faster modes is implemented.)
#define SD_CLK_FAST		0x80000000, 2
#endif

#ifdef AWBM_PLATFORM_h616
// BOARD-SPECIFIC (board.h): the card-detect switch of the SD slot. On the
// OrangePi Zero2 it is PF6, active low, i.e. a low level means "card
// inserted". Two things make this pin special on the H616: the Port F muxes
// come up as 7 ("IO Disable", PF_CFG0 reset 0x07777777), so an unconfigured
// pin is not readable at all, and the board has no external pull resistor, so
// the internal pull-up has to be enabled. The writes below are idempotent
// (fs.c's sd_cd_pin_init() does the same for its hot-plug polling).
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
	BUS_CLK_GATING0 |= BIT(8);	// pass clock
	BUS_SOFT_RST0 &= ~BIT(8);
	udelay(200);
	BUS_SOFT_RST0 |= BIT(8);	// de-assert reset
#endif
#ifdef AWBM_PLATFORM_h616
	// SMHC_BGR_REG (CCU + 0x84c): bit0 = SMHC0_GATING (the AHB clock
	// passes to the register file), bit16 = SMHC0_RST (1 = de-assert).
	// The boot loader has already used the SD card, so both are set - do
	// it again, the writes are idempotent, and touching the SMHC registers
	// with the gate closed would stall the bus.
	SMHC_BGR_REG |= BIT(0);
	SMHC_BGR_REG |= BIT(16);
	udelay(10);
	// A new disk bring-up starts with a clean failure report: the code of
	// SD_WAIT() is sticky and is the reason the SPL prints for a fatal.
	sd_wait_failed = 0;
	// ... and with a clean bus-idle record: a busy indication observed here
	// is latched for the whole session (SD_WAIT_BUS_IDLE), so a previous
	// disk bring-up must not have left one behind.
	sd_bus_stuck = 0;
#endif
#ifdef AWBM_PLATFORM_h616
	// BOARD-SPECIFIC (board.h): the SD slot's pins. PF0..PF5 function 2 =
	// SDC0_D1, D0, CLK, CMD, D3, D2; the 1-bit bus this driver runs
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

// The SMHC module clock has to run BEFORE the controller reset, and that is
// the one ordering constraint of the manual's init flow (5.3.4.1) this driver
// used to violate: Step1 is "reset clock by writing 1 to
// SMHC_BGR_REG[SMHCx_RST], open clock gating by writing 1 to
// SMHC_BGR_REG[SMHCx_GATING]; select clock sources and set division factor by
// configuring the SMHCx_CLK_REG (x=0,1,2) register", Step2 is "Configure
// SMHC_CTRL to reset FIFO and controller". SMHC0_CLK_REG's own reset value is
// 0, i.e. bit31 SCLK_GATING = "Clock is OFF" (manual 3.3.5.77), and that
// SCLK is what the controller's logic - including the state that clears
// SMHC_CTRL's self-clearing bits 2..0 - is clocked by. Writing SMHC_CTRL with
// the module clock gated, or with the controller held in its hardware reset,
// makes the bounded poll of that self-clear - in SD_FULL_RESET(), the
// bring-up reset this file calls below - run out, which the
// SPL reports as the reason word SD_STAGE_CTRL_RESET (0x...01) and stops.
// Mainline's driver is in that order too: sunxi_mmc_enable() enables clk_ahb
// and clk_mmc before its sunxi_mmc_reset_host() polls the very same bit, and
// calls a reset that never completes "fatal err reset timeout".
#ifdef AWBM_PLATFORM_h616
	// SCLK = OSC24M / M=15 / 2^N=2 / 2 (the mmc clock's fixed
	// post-divider) = 400 kHz, the identification clock: the slowest state
	// the card is ever driven in, so applying it here and re-applying it
	// through sd_set_clock() below costs nothing. A full value, not a
	// read-modify-write - the state the BROM left behind is not part of the
	// contract, and this SPL's clock bring-up never touches SMHC0_CLK_REG.
	// SMHC_CLKDIV is left at 0 (CCLK_ENB clear), so no clock reaches the
	// card pins during the reset; sd_set_clock() is what turns it on, as
	// manual 5.3.4.1 Step3 puts it.
	SDMMC_CLK_REG = SDMMC_CLK_INIT;
	SUNXI_SD_CLKDIV(0) = 0;
	// SMHC_HWRST 0x078: 1 = "Active mode", 0 = controller and card held in
	// reset (manual 5.3.6.24). Its reset value is 1, but the chain in front
	// of this image may have left it asserted - the BROM loaded this SPL
	// through this very controller, and U-Boot's reset sequence and
	// mainline's sunxi_mmc_hw_reset() both drive that line - and no soft
	// reset completes while it is low. SD_FULL_RESET() pulses it
	// afterwards, as the reference driver does; this is the half of that
	// sequence which has to precede the poll.
	SUNXI_SD_HWRST(0) = 1;
	udelay(10);
	SUNXI_SD_HWRST(0) = 0;
	udelay(10);
	SUNXI_SD_HWRST(0) = 1;
	udelay(300);
#endif

	// FIFO access via the AHB bus (no IDMAC), SDR, interrupts off,
	// de-bounce off, then a DMA/FIFO/soft reset (bits 2..0 self-clear)
	SUNXI_SD_CTRL(0) = 0x80000007;
	SUNXI_SD_CTYPE(0) = 0;		// bus width 1 bit
#ifdef AWBM_PLATFORM_h616
	// Response / data timeout counters (SMHC_TMOUT 0x08: bits31:8 DTO_LMT,
	// bits7:0 RTO_LMT). The value this file used to write, 0xffffff40, IS
	// the register's reset value (manual 5.3.6.3), i.e. it wrote nothing;
	// both reference drivers use the full 0xffffffff, so that a data phase
	// is never cut short while the FIFO is served one word per bus clock.
	SUNXI_SD_TMOUT(0) = 0xffffffff;
	// The controller bring-up the reference SPL driver runs before it
	// talks to the card. The CTRL write above is not it: its bits 2..0
	// self-clear, and the HWRST line and the FIFO read threshold are
	// separate registers that stay at their reset state.
	SD_FULL_RESET();
#endif

	// Step1's clock, in the position this file has always had it: that is
	// where the H3 needs it (sd_change_clock() below reprograms the source
	// to OSC24M with both dividers 1, so the H3 order is untouched). The
	// H616 branch has already written this exact value above, where the
	// controller reset needs it, so for it this write is idempotent.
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
	SUNXI_SD_CTYPE(0) = 0;	// bus width 1
#ifdef AWBM_PLATFORM_h616
	// Clear the status a previous boot stage left behind: the BROM loaded
	// this SPL through this very controller, and RINTSTS CC is a "this
	// command completed" bit, so a stale one would make the wait below
	// return before the init sequence has run.
	SUNXI_SD_RINTSTS(0) = 0xffffffff;
#endif
	SUNXI_SD_CMDARG(0) = 0;
	SUNXI_SD_CMD(0) = 0x80008000;	// CMD0, don't change clock, send init seq
	SD_WAIT(SD_STAGE_SEND_INIT, SD_BUDGET_INIT_CMD,
		SUNXI_SD_RINTSTS(0) & SUNXI_MMC_RINT_COMMAND_DONE);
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

	// The one controller state this driver's original code gated a command
	// on: "the data line of the previous transfer has finished". The H3
	// build keeps its open-ended loop over both STATUS busy bits and a
	// result that is always "fine" (SD_BUS_IDLE_OK() folds to 1), so the
	// H3 code text is unchanged. The H616 build OBSERVES SMHC_STATUS bit 9
	// with a short bound, records what it saw and loads the command
	// anyway - SD_WAIT_BUS_IDLE() above says why no reference driver of
	// this IP treats that bit as authoritative at command time, and why
	// sd_set_clock() masks DAT0 while it changes the clock.
	SD_WAIT_BUS_IDLE();
	if (!SD_BUS_IDLE_OK()) {
		// The indication never cleared, and that is a fact to report,
		// not a reason to stop: the command goes out, and a card that
		// really is mid-busy answers that with a response timeout
		// (stage 5 plus the RINTSTS response-timeout bit), which is the
		// truth. The register's own reading is the SPL's SD_REG_STATUS
		// line of the fatal report.
		debug("%s: bus busy at cmd %d, status %08X\n",
		      __FUNCTION__, cmd, SD_BUS_STATUS());
	}

	int is_write = cmd == CMD24 || cmd == CMD25;
#ifdef AWBM_PLATFORM_h616
	// The commands whose response is the 136-bit R2 format (CID, CSD,
	// SD_STATUS) need SMHC_CMD bit7. Without it the controller answers a
	// 136-bit reply through its 48-bit response window with a CRC/timeout
	// error, and CMD2 is on the boot path: the identification sequence ends
	// CMD2 - CMD3 - CMD7, so a broken response there is the driver giving
	// up. All three reference drivers of this IP set the bit for a 2-type
	// response (u-boot SUNXI_MMC_CMD_RESP_LENGTH, mainline
	// SDXC_CMD_RESPONSE_LONG, lib-h3's 0x180 form). Computed from the
	// command as passed in: ACMD13 is 0x80+13, and after the ACMD bit is
	// stripped below it would be indistinguishable from CMD13 (SEND_STATUS,
	// an R1 response, which must NOT get the long-response bit).
	int is_r2 = cmd == CMD2 || cmd == CMD9 || cmd == CMD10 || cmd == ACMD13;
#endif

	if (cmd == CMD12)
		return 0;

	if (cmd & 0x80) {	/* ACMD<n> is the command sequense of CMD55-CMD<n> */
		cmd &= 0x7F;
		n = send_cmd(CMD55, 0);
		if (n) return n;
	}

	DWORD cmdreg = 0x80000140 | cmd;	// expect response, check CRC
#ifdef AWBM_PLATFORM_h616
	if (is_r2)
		cmdreg |= SUNXI_MMC_CMD_RESP_LONG;
#endif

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
			SD_WAIT(SD_STAGE_FIFO, SD_BUDGET_FIFO,
				!(SUNXI_SD_STATUS(0) & wait_bit));
			if (!SD_WAIT_OK())
				break;	/* the data-over wait reports the failure */
			if (is_write)
				SUNXI_SD_FIFO(0) = buf32[i];
			else
				buf32[i] = SUNXI_SD_FIFO(0);
		}
	}

	SD_WAIT(SD_STAGE_CMD_DONE, SD_BUDGET_INIT_CMD,
		SUNXI_SD_RINTSTS(0) & SUNXI_MMC_RINT_COMMAND_DONE);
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
			SUNXI_SD_RINTSTS(0) & waitflag);
		if (!SD_WAIT_OK()) {
			SD_ERROR_RESET();
			return 0x80 | cmd;
		}
	}

	// The FIFO reset at the end of every command is not free: on H616 it is
	// SMHC_CTRL bit1, whose self-clear is polled (bounded), and the card
	// clock survives it - unlike the full controller reset, which belongs
	// to the error path alone and is followed by sd_error_reset()'s clock.
	SUNXI_SD_RINTSTS(0) = 0xffffffff;
	SD_SOFT_RESET();	// reset FIFO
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
		// alive, so switch to the operating clock (3 MHz - see
		// SD_CLK_FAST: the mmc clock's fixed /2 post-divider is part of
		// that number).
		// The 1-bit bus (SMHC_CTYPE = 0) is kept on purpose: ACMD6
		// (4-bit mode), the SD high-speed mode and the SDR/DDR modes of
		// the H616 SMHC need sample-delay tuning (SMHC_SAMP_DL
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

