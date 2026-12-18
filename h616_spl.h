#ifndef __H616_SPL_H__
#define __H616_SPL_H__

#ifdef __cplusplus
extern "C" {
#endif

// Support functions for the H616 first stage loader (SPL), h616_spl.c /
// h616_spl_sys.c / h616_spl_head.S.
//
// The SPL runs in AArch32 at EL3, straight out of the vendor BROM, with
//
//  - no C library (the toolchain's multilib has no AArch32 libgcc for
//    -mcpu=cortex-a53, so the SPL must not reference *any* compiler runtime
//    helper: no 64-bit divisions, no unaligned 64-bit shifts by a variable),
//  - DRAM not yet initialized (only the 32 KiB of SRAM A1 at 0x00020000 and
//    the MMIO region are usable),
//  - the core at the 24 MHz oscillator (the BROM leaves the clock tree in the
//    reset state; setup_clocks() in h616_spl.c raises CPUSYS_CFG0/APB2 and
//    PLL_PER0, exactly like the Allwinner boot0 and u-boot's
//    clock_set_pll_clk() do),
//  - MMU and caches off.
//
// Everything the SPL needs is therefore declared here and implemented in
// h616_spl_sys.c. udelay() comes from system.h.

#ifdef AWBM_PLATFORM_h616

#include <stdint.h>

// ---- Volatile 32-bit MMIO access. util.h's MEM(), spelled out for each
// access; the cast accepts both a numeric address (the CCU_H616_* / H616_*
// macros of ccu.h and h616_dram.h) and a pointer into a register struct,
// which is what the u-boot port of h616_dram.c passes.

#define rd32(addr) (*(volatile uint32_t*)(addr))
#define wr32(addr, val) ((*(volatile uint32_t*)(addr)) = (uint32_t)(val))

#include "board.h" // AWBM_BOARD_SPL_DEBUG and the AWBM_BOARD_UART_* knobs

// ---- Debug console (knob: AWBM_BOARD_SPL_DEBUG, board file section 7b) ----
//
// UART0; spl_uart_init() (h616_spl_sys.c) opens the module clock, muxes the
// AWBM_BOARD_UART_TX/RX pins and programs AWBM_BOARD_UART_DIVISOR. The BROM
// leaves the console pins in their reset state, so a SPL that prints has to
// set them up itself.
//
// With the knob 0 the four print functions become inline no-ops here, so
// every message of the SPL - the banner, the DRAM training steps of
// h616_spl_sys.c/h616_dram.c, the watchdog report - compiles away, including
// the arguments' spl_putdec()/spl_puthex() helper code. spl_uart_init() is
// kept: it costs nothing to be silent, and the console it configures is the
// one the application's uart_init() takes over.

void spl_uart_init(void);
#if AWBM_BOARD_SPL_DEBUG
void spl_putc(char c);
void spl_puts(const char* s);
void spl_putdec(uint32_t value);
void spl_puthex(uint32_t value);
#else
static inline void spl_putc(char c) { (void)c; }
static inline void spl_puts(const char* s) { (void)s; }
static inline void spl_putdec(uint32_t value) { (void)value; }
static inline void spl_puthex(uint32_t value) { (void)value; }
#endif

// Print "fatal error in <where> (<reason>)" and stop. Never returns (the BROM
// is not re-entered, so the message is the last thing on the console; if a
// boot loader left the watchdog armed and un-clearable, spl_wdt_guard() has
// given it the 16s interval and stopped feeding it here, so the board resets).
void spl_fatal(const char* where, uint32_t reason)
  __attribute__((noreturn));

// ---- Watchdog guard ----
//
// WDOG_MODE_REG bit0 is documented as R/W1S (manual 3.6.6.13) and
// WDOG_CFG_REG defaults to "to whole system" (manual 3.6.6.12), so a watchdog
// armed by an earlier stage resets the board and may be impossible to disarm.
// The H616 BROM does not arm it (u-boot's orangepi_zero2_defconfig has no
// CONFIG_WDT/CONFIG_WATCHDOG either), but a vendor boot0,
// a FEL image, a U-Boot built with CONFIG_WDT, or a previous run of
// sys_reset() can.
//
//  spl_wdt_guard() - disarm the watchdog (mainline's writel(0, MODE)); if the
//    enable bit turns out to be the documented R/W1S, set the interval to 16s
//    and remember that the counter has to be restarted. Reports on the
//    console. Call it before anything that can take time.
//  spl_wdt_feed()  - restart the counter (KEY | RESTART) if that is the case,
//    do nothing otherwise. Call it at every stage boundary of the boot.
void spl_wdt_guard(void);
void spl_wdt_feed(void);

// ---- Replacement for the C library pieces the SPL uses ----

void* spl_memcpy(void* dest, const void* src, uint32_t size);
void* spl_memset(void* dest, uint8_t value, uint32_t size);

// fatfs/diskio glue: the SPL links fatfs/mmc_sunxi.c, whose mmc_disk_read()
// starts with disk_status() (fatfs/diskio.h). The application gets that
// function from fs.c; the SPL provides it in h616_spl_sys.c. It is declared
// there and not here, because its prototype needs fatfs's BYTE/DSTATUS types.

// ---- Exception level handoff (h616_spl_head.S) ----

// Leave EL3 for good and enter the application: SCR.NS=1/RW=0 (AArch32 EL1)
// and SPSR = SVC|I|F, then ERET with the entry address in R14 (R14_mon).
// No interrupt-controller setup happens here: the H616 has a GIC-400
// (GICv2), whose Distributor and CPU interface are plain MMIO, and the core's
// CP15 ICC_* registers - the GICv3/GICv4 CPU interface, which this SoC ties
// off with GICCDISABLE - do not exist, so writing ICC_SRE_EL3 here would be
// an Undefined Instruction at EL3 (that is the fault a board reported).
// The H3 has no EL3 at all, so it has no hand-off.
// Never returns.
void spl_enter_el1_svc(uint32_t entry)
  __attribute__((noreturn));

#endif // AWBM_PLATFORM_h616

#ifdef __cplusplus
}
#endif

#endif // __H616_SPL_H__

