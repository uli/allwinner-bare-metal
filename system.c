#include <stdio.h>
#include "ccu.h"
#include "interrupts.h"
#include "system.h"
#include "uart.h"
#include "util.h"

#ifdef AWBM_PLATFORM_h3
#include <h3_watchdog.h>

// used by the lib-h3 EMAC driver
uint8_t libh3_coherent_region[1048576]  __attribute__ ((section ("UNCACHED")));
#endif

static uint32_t sys_freq;
static uint32_t sys_per_usec;

// used before the stack guard is set up
void __attribute__((optimize("-fno-stack-protector"))) init_bss()
{
  for (char *dst = &_bstart1; dst < &_bend1; dst++)
    *dst = 0;
  for (char *dst = &_bstart2; dst < &_bend2; dst++)
    *dst = 0;
}

void udelay(uint32_t d)
{
  for (uint32_t n = 0; n < d * 200; n++)
    asm("NOP");
}

uint64_t sys_get_tick(void)
{
  uint32_t low, high;
  uint64_t tick;
  asm volatile("mrrc p15, 0, %0, %1, c14" : "=r"(low), "=r"(high));
  tick = ((uint64_t)high << 32) | low;
  return tick;
}

uint64_t sys_get_usec(void)
{
  return sys_get_tick() / sys_per_usec;
}

uint64_t sys_get_msec(void)
{
  return sys_get_tick() / sys_per_usec / 1000;
}

void sys_init_timer(void)
{
  uint32_t t;
  uint64_t t1, t2;

  // arch timer doesn't seem to need initialization

  t = tick_counter;
  while (t == tick_counter) {}

  t1 = sys_get_tick();

  t = tick_counter;
  while (t == tick_counter) {}

  t2 = sys_get_tick();

  sys_freq     = (t2 - t1) * 60;
  sys_per_usec = sys_freq / 1000000;
  printf("freq %lu per usec %lu\n", sys_freq, sys_per_usec);
}

#ifdef AWBM_PLATFORM_h616

// Fallback tick source: once the DE33 -> TCON-TV pipeline is up, the display
// vblank interrupt (LCD0_IRQ, see display.c / interrupts.c) drives
// tick_counter at the frame rate. If there is no display, HSTIMER0 (24MHz
// AHB1 clock, SPI 77) ticks at 60Hz, like the display controller interrupt on
// H3. startup.c calls this only in the "no display" case, so that the tick
// rate is always 60Hz (sys_init_timer() assumes that).

#define HSTIMER_BASE          0x03005000
#define HS_TMR_IRQ_EN_REG     MEM(HSTIMER_BASE + 0x00)
#define HS_TMR_IRQ_STAS_REG   MEM(HSTIMER_BASE + 0x04)
#define HS_TMR0_CTRL_REG      MEM(HSTIMER_BASE + 0x20)
#define HS_TMR0_INTV_LO_REG   MEM(HSTIMER_BASE + 0x24)
#define HS_TMR0_INTV_HI_REG   MEM(HSTIMER_BASE + 0x28)

// HSTIMER0_IRQ (77) comes from interrupts.h

// The working clock of the HSTIMER block is AHB1 (manual 3.3.5.65 note),
// whose source and dividers are in PSI_AHB1_AHB2_CFG_REG (CCU + 0x510,
// manual 3.3.5.46). The reset value selects OSC24M/1/1 = 24 MHz, but a
// boot loader may have moved AHB1 to PLL_PERI0(1X) with dividers, so the
// rate is computed from the register; a wrong assumption would only change
// the tick frequency (sys_init_timer() measures the generic-timer rate, so
// sys_get_usec() stays correct), but the 60Hz the framework assumes would
// not be 60Hz any more.
static uint32_t h616_ahb1_rate(void)
{
  uint32_t cfg = PSI_AHB1_AHB2_CFG_REG;
  uint32_t src = (cfg >> 24) & 3;
  uint32_t n = 1 << ((cfg >> 8) & 3);
  uint32_t m = (cfg & 3) + 1;
  uint32_t rate;

  switch (src) {
  case 0:  rate = 24000000;  break;   // OSC24M
  case 1:  rate = 32768;     break;   // RTC_32K
  case 2:  rate = 16000000;  break;   // RC16M
  default: rate = 1200000000; break;  // PLL_PERI0(1X), manual 3.3.2
  }
  return rate / n / m;
}

void h616_hs_timer_init(void)
{
  // enable AHB1 clock gate and de-assert reset for the HSTIMER block
  HSTIMER_BGR_REG |= BIT(16) | BIT(0);

  HS_TMR0_CTRL_REG &= ~1; // stop
  udelay(1);              // manual: "at least wait for 2 cycles" before
                          // setting the start bit again

  // HS_TMR0_CLK (bits 6:4 of HS_TMR0_CTRL_REG) is the counter prescaler
  // (manual 3.7.6.3): 000=/1, 001=/2, 010=/4, 011=/8, 100=/16; 101..111 are
  // *not defined* on the H616. (An earlier version used 111 = "/128", which
  // is the H3 encoding: the HSTIMER prescaler table is different there.)
  // Pick the largest documented divider that leaves enough counter range:
  // 24 MHz / 16 = 1.5 MHz -> interval 25000 for exactly 60 Hz.
  static const uint32_t prescale[] = {1, 2, 4, 8, 16};
  uint32_t rate = h616_ahb1_rate();
  uint32_t field = 0;
  for (int i = 4; i >= 1; --i) {
    if (rate / prescale[i] >= 60 && (rate / prescale[i]) / 60 < 0x10000000) {
      field = i;
      break;
    }
  }
  uint32_t cnt_clk = rate / prescale[field];

  HS_TMR0_INTV_LO_REG = cnt_clk / 60;
  HS_TMR0_INTV_HI_REG = 0;
  // continuous mode (bit7 = 0), prescaler = field
  HS_TMR0_CTRL_REG = field << 4;
  HS_TMR0_CTRL_REG |= BIT(1); // R/W1S: load the interval value
  HS_TMR0_CTRL_REG |= BIT(0); // start counting

  HS_TMR_IRQ_STAS_REG = BIT(0);  // clear any pending interrupt (W1C)
  HS_TMR_IRQ_EN_REG   = BIT(0);  // enable (R/W1S)
  irq_enable(HSTIMER0_IRQ);
}

#endif	// AWBM_PLATFORM_h616

#include <malloc.h>

extern void *current_brk;
extern void *max_brk;

uint32_t sys_mem_free(void)
{
  struct mallinfo mi = mallinfo();
  return mi.fordblks + (max_brk - current_brk);
}

void sys_reset(void)
{
#ifdef AWBM_PLATFORM_h3	// XXX: "&& !JAILHOUSE"?
  h3_watchdog_enable();
#elif defined(AWBM_PLATFORM_h616)
  // watchdog (module base 0x03009000): reset the whole system, 0.5s timeout
  WDOG_CFG_REG  = 1;           // "to whole system"
  WDOG_MODE_REG = BIT(0);      // enable, interval 0 (0.5s)
#else
#warning unimplemented
#endif
  uart_print("reset!\r\n");
  for (;;);
}

void sys_set_cpu_multiplier(int factor)
{
#ifdef AWBM_PLATFORM_h3
  if (factor > SYS_CPU_MULTIPLIER_MAX)
    factor = SYS_CPU_MULTIPLIER_MAX;
  else if (factor < SYS_CPU_MULTIPLIER_MIN)
    factor = SYS_CPU_MULTIPLIER_MIN;

  uint32_t factor_n = factor;
  uint32_t factor_k = 1;
  while (factor_n > 32) {
    factor_k++;
    factor_n = factor / factor_k;
  }

  factor_n--;
  factor_k--;

  PLL_CPUX_CTRL = (PLL_CPUX_CTRL & ~(PLL_CPUX_FACTOR_K_MASK | PLL_CPUX_FACTOR_N_MASK)) |
    (factor_n << PLL_CPUX_FACTOR_N_SHIFT) | (factor_k << PLL_CPUX_FACTOR_K_SHIFT);
#else
  // H616: CPU clock control by the PSCI firmware / DVFS, not touched here.
  (void)factor;
#endif
}