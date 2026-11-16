#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#ifdef AWBM_PLATFORM_h3
  #define TIMER_BASE        0x01C20C00
#elif defined(AWBM_PLATFORM_h616)
  #define TIMER_BASE        0x03009000
#else
#error unknown platform
#endif
#define WDOG0_MODE    *(volatile uint32_t *)(TIMER_BASE + 0xB8)
void udelay(uint32_t d);

#ifdef AWBM_PLATFORM_h616
// Defensive watchdog handling (the registers are documented in ccu.h, the
// implementation and the citations in system.c): startup() calls
// sys_wdt_guard(), which disarms a watchdog an earlier stage armed. If the
// enable bit turns out to be the documented R/W1S, sys_wdt_guard() sets the
// 16s interval and sys_wdt_armed, and the interrupt handler (interrupts.c)
// feeds the counter as long as the application lives. The framework arms the
// watchdog only in sys_reset(), which is a deliberate "reset the board".
void sys_wdt_guard(void);
void sys_wdt_feed(void);
extern int sys_wdt_armed;
#endif

void init_bss();
extern char _bstart1;
extern char _bend1;
extern char _bstart2;
extern char _bend2;
extern char _hend;

extern volatile uint32_t tick_counter;

void sys_init_timer(void);
uint64_t sys_get_tick(void);
uint64_t sys_get_usec(void);
uint64_t sys_get_msec(void);

uint32_t sys_mem_free(void);

void sys_reset(void);

// The CPU clock of both SoCs is a multiple of the 24 MHz oscillator, so the
// factor is the CPU clock in units of 24 MHz: factor 42 = 1008 MHz. The three
// values below are those of the H3 board this framework targets - its PLL is
// 24 MHz * N * K / (M * P) (H3 datasheet 4.3.5.1) and feeds the core
// directly (4.3.5.10 "CPUX Clock = Clock Source"), so the factor is the
// factorisation of N * K there.
// The H616's PLL_CPUX is 24 MHz * N / P with N >= 12 and a stable range that
// starts at 288 MHz (H616 manual 3.3.5.1, table 3-2), so on that SoC the
// request is clamped to
//   12 .. AWBM_BOARD_CPU_FREQ_MAX_MHZ / 24   (board.h)
// - the ceiling is the CPU core rail, which the framework has no PMIC driver
// to raise - the clock it achieved is printed, and the call moves every core
// of the cluster: the four A53s are fed by that one PLL, so the sequence is
// serialised. Re-programming the PLL runs the CPU on an intermediate clock
// for the ~1.5 ms of the relock (manual 3.3.3.1).
#define SYS_CPU_MULTIPLIER_MIN     1
#define SYS_CPU_MULTIPLIER_DEFAULT 84
#define SYS_CPU_MULTIPLIER_MAX     108

void sys_set_cpu_multiplier(int factor);

#ifdef __cplusplus
}
#endif