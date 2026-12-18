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

  // The arch timer needs no initialization here, and that is not a guess:
  // sys_get_tick() reads the physical counter with "mrrc p15, 0, ..., c14"
  // (AArch32 MRRCP15, CNTPCT). DDI0487M G8.7.19 gives the access pseudocode
  // for that encoding, and at "PSTATE.EL == EL1" it traps only when EL2 is
  // enabled: AArch64 EL2 with CNTHCTL_EL2.E2H0.EL1PCTEN == 0, or AArch32 EL2
  // with CNTHCTL.PL1PCTEN == 0. This framework runs with SCR_EL3.HCE = 0, so
  // EL2 is not enabled at all (EL2Enabled() is false) and the read falls
  // through to "R(t, t2) = PhysicalCountInt()".
  // CNTKCTL needs no write either: G8.7.15 defines its purpose as "access
  // from EL0 modes to the physical counter, virtual counter, EL1 physical
  // timers, and the virtual timer" (PL0PCTEN bit 0, PL0VCTEN bit 1, PL0PTEN
  // bit 9, PL0VTEN bit 8) and states "Bits [16:10]: Reserved, RES0" -- the
  // ARMv8 AArch32 view has no EL1PCTEN field at all, and the framework never
  // executes at EL0. CNTVOFF is irrelevant for the physical counter.
  // The counter source is the 24 MHz oscillator (sys_per_usec = 24).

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
// manual 3.3.5.46). The reset value selects OSC24M/1/1 = 24 MHz, but a boot
// loader may have moved AHB1 to PLL_PERI0(1X) with dividers, so the rate is
// computed from the register - only the 60Hz tick depends on it
// (sys_init_timer() measures the generic-timer rate).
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
  // *not defined* on the H616.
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

#ifdef AWBM_PLATFORM_h616
// ---- Defensive watchdog handling (called from startup.c) -------------------
//
// sys_reset() above is the only place in the framework that arms the
// watchdog, on purpose. An earlier stage can leave it armed as well: a vendor
// boot0, a FEL-loaded 1st stage, a U-Boot built with CONFIG_WDT, or the
// sys_reset() of the previous boot. A timeout then resets the whole system
// (WDOG_CFG_REG defaults to 1 = "to whole system", manual 3.6.6.12), and the
// interval field of WDOG_MODE_REG defaults to 0 = 0.5s (manual 3.6.6.13), so
// an application that never touches the watchdog would be dead in half a
// second.
//
// Manual 3.6.6.13 documents the enable bit as R/W1S ("0: No effect"), while
// mainline clears it with plain writel(0, mode):
// linux-6.1.55/drivers/watchdog/sunxi_wdt.c's sunxi_wdt_stop() (sun6i layout,
// wdt_key_val = 0) is called from sunxi_wdt_probe(), and every H616 board runs
// with that node (sun50i-h616.dtsi watchdog@30090a0, status = "okay"). Try the
// mainline way and let the read-back decide.
int sys_wdt_armed;

void sys_wdt_guard(void)
{
  if ((WDOG_MODE_REG & WDOG_MODE_EN) == 0)
    return;

  WDOG_MODE_REG = 0;
  if ((WDOG_MODE_REG & WDOG_MODE_EN) == 0) {
    printf("wdt: armed by an earlier stage, disabled\n");
    return;
  }

  // The documented R/W1S case: bit0 stays set, and bits 7:4 (the interval)
  // are writable, so take the longest interval (16s) and feed the counter
  // from the interrupt handler (interrupts.c, which calls sys_wdt_feed()).
  // WDOG_CFG_REG is deliberately left as the earlier stage set it: if it said
  // "only interrupt", a missed feed stays harmless.
  //
  // The order follows manual 3.6.3.4.3 ("write WDOG_CFG_REG, write the initial
  // count value to WDOG_MODE_REG, write the enable to WDOG_MODE_REG"), and the
  // CTRL restart is what loads the counter (manual 3.6.3.3.2).
  WDOG_MODE_REG = WDOG_MODE_INTV(WDOG_INTV_16S) | WDOG_MODE_EN;
  WDOG_CTRL_REG = WDOG_CTRL_KEY | WDOG_CTRL_RESTART;
  sys_wdt_armed = 1;
  printf("wdt: armed and not clearable, feeding from the interrupt handler\n");
}

// "Write 0xA57 to bit[12:1], then write 1 to bit[0]" of WDOG_CTRL_REG
// restarts the counter (manual 3.6.3.3.2 and 3.6.4.3; u-boot's WDT_CTRL_KEY |
// WDT_CTRL_RESTART and Linux's WDT_CTRL_RELOAD are the same two writes in one
// word).
void sys_wdt_feed(void)
{
  WDOG_CTRL_REG = WDOG_CTRL_KEY | WDOG_CTRL_RESTART;
}
#endif // AWBM_PLATFORM_h616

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