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
//    PLL_PER0),
//  - MMU and caches off.

#ifdef AWBM_PLATFORM_h616

#include <stdint.h>

// Volatile 32-bit MMIO access. The cast accepts both a numeric address (the
// CCU_H616_* / H616_* macros of ccu.h and h616_dram.h) and a pointer into a
// register struct, which is what the u-boot port of h616_dram.c passes.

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
// With the knob 0 the print functions are inline no-ops here, so the argument
// building at their call sites compiles away too.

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

// Print "fatal error in <where> (<reason>)" and stop; never returns.
void spl_fatal(const char* where, uint32_t reason)
  __attribute__((noreturn));

// ---- Watchdog guard ----
//
// WDOG_MODE_REG bit0 is documented as R/W1S (manual 3.6.6.13) and
// WDOG_CFG_REG defaults to "to whole system" (manual 3.6.6.12), so a watchdog
// armed by an earlier stage (vendor boot0, a FEL image, a U-Boot with
// CONFIG_WDT, a previous sys_reset()) resets the board and cannot be
// disarmed. The H616 BROM does not arm it.
//
//  spl_wdt_guard() - disarm the watchdog (mainline's writel(0, MODE)); if the
//    enable bit turns out to be the documented R/W1S, set the interval to 16s
//    and remember that the counter has to be restarted. Call it before
//    anything that can take time.
//  spl_wdt_feed()  - restart the counter (KEY | RESTART) in that case, do
//    nothing otherwise. Call it at every stage boundary of the boot.
void spl_wdt_guard(void);
void spl_wdt_feed(void);
int spl_wdt_is_armed(void);

// _start of h616_spl_head.S records the core state the BROM entered with, in
// the same fields u-boot's 32-bit SPL keeps (arch/arm/mach-sunxi/board.c
// struct fel_stash): sp = 0 says the stash was never filled.
struct spl_fel_state {
  uint32_t sp;
  uint32_t lr; // the BROM's boot-device scan, which ends in the FEL loop
  uint32_t cpsr;
  uint32_t sctlr;
  uint32_t vbar;
};
extern struct spl_fel_state spl_fel_state;

void spl_return_to_fel(void) __attribute__((noreturn));

// ---- Replacement for the C library pieces the SPL uses ----

void* spl_memcpy(void* dest, const void* src, uint32_t size);
void* spl_memset(void* dest, uint8_t value, uint32_t size);

// The SPL links fatfs/mmc_sunxi.c, whose mmc_disk_read() starts with
// disk_status(); the SPL provides it in h616_spl_sys.c, where it is declared,
// because its prototype needs fatfs's BYTE/DSTATUS types.

// ---- Exception level handoff (h616_spl_head.S) ----

// Leave EL3 for good and enter the application: SCR.NS=1/RW=0 (AArch32 EL1)
// and SPSR = SVC|I|F, then ERET with the entry address in R14 (R14_mon).
// No interrupt-controller setup here: the H616's GIC-400 (GICv2) is plain
// MMIO, and the core's CP15 ICC_* registers are tied off by GICCDISABLE, so
// writing one (ICC_SRE_EL3 for example) is an Undefined Instruction at EL3.
// Never returns.
void spl_enter_el1_svc(uint32_t entry)
  __attribute__((noreturn));

#endif // AWBM_PLATFORM_h616

#ifdef __cplusplus
}
#endif

#endif // __H616_SPL_H__

