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

#define SYS_CPU_MULTIPLIER_MIN     1
#define SYS_CPU_MULTIPLIER_DEFAULT 84
#define SYS_CPU_MULTIPLIER_MAX     108

void sys_set_cpu_multiplier(int factor);

#ifdef __cplusplus
}
#endif