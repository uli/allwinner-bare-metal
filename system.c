#include <stdio.h>
#include "ccu.h"
#include "interrupts.h"
#include "system.h"
#include "uart.h"
#include "util.h"

#ifdef AWBM_PLATFORM_h616
#include "board.h"    // AWBM_BOARD_CPU_FREQ_MAX_MHZ, the core-rail ceiling
#include "spinlock.h" // sys_set_cpu_multiplier(): one PLL feeds four cores
#endif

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
  uint64_t t1 = 0, t2 = 0;
  int periods = 0;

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

  // The tick is the display vblank (60 Hz, see display.c), so one period is
  // 1/60 s and the counter difference of two ticks times 60 is the counter
  // rate. The wait for a tick is bounded by a second of counter ticks: the
  // display can be absent, and a pipeline that produces no frames must not
  // stop the boot here (AGENT_PROGRESS.txt 12 is the boot that hung in this
  // loop).
  const uint64_t tick_bound = 24000000ULL;

  for (int n = 0; n < 2; ++n) {
    t = tick_counter;
    const uint64_t start = sys_get_tick();
    while (t == tick_counter && sys_get_tick() - start < tick_bound)
      t = tick_counter;
    if (t == tick_counter)
      break;
    if (n == 0)
      t1 = sys_get_tick();
    t2 = sys_get_tick();
    ++periods;
  }

  if (periods == 2 && t2 > t1)
    sys_freq = (uint32_t)(t2 - t1) * 60;
  else {
    printf("no 60 Hz display tick, using the 24 MHz counter\n");
    sys_freq = 24000000;
#ifdef AWBM_PLATFORM_h616
    // The tick source is the TCON vblank SPI (LCD0_IRQ, 98), so a missing
    // tick is an interrupt that never arrived. GICD_IGROUPR reads 0 for a
    // Non-secure access (DDI 0471B 3.2.1) whatever the real group is; the
    // enable / pending / HPPIR reads are the Non-secure view of the group
    // this framework owns, and a pending bit with HPPIR 0x3ff means the CPU
    // interface never signals (grouping, PMR or GICC_CTLR).
    volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
    volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
    printf("gic: TYPER 0x%lx ISENABLER[3] 0x%lx ISPENDR[3] 0x%lx "
           "ICFGR[3] 0x%lx, GICC CTLR 0x%lx PMR 0x%lx BPR 0x%lx RPR 0x%lx "
           "HPPIR 0x%lx\n",
           (unsigned long)gicd->typer, (unsigned long)gicd->isenabler[3],
           (unsigned long)gicd->ispendr[3], (unsigned long)gicd->icfgr[3],
           (unsigned long)gicc->ctlr, (unsigned long)gicc->pmr,
           (unsigned long)gicc->bpr, (unsigned long)gicc->rpr,
           (unsigned long)gicc->hppir);
#endif
  }

  sys_per_usec = sys_freq / 1000000;
  if (sys_per_usec == 0)
    sys_per_usec = 1;  // sys_get_usec() divides by it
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
  // Gate and reset first: reading a gated Allwinner block stalls the bus.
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
#ifdef AWBM_PLATFORM_h3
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
// sys_reset() above is the only place in the framework that arms the watchdog,
// on purpose. An earlier stage can leave it armed (a vendor boot0, a FEL-loaded
// 1st stage, a U-Boot with CONFIG_WDT, the sys_reset() of the previous boot); a
// timeout then resets the whole system (WDOG_CFG_REG defaults to 1 = "to whole
// system", manual 3.6.6.12) and WDOG_MODE_REG's interval defaults to 0.5s
// (manual 3.6.6.13), so an application that never touches the watchdog would
// be dead in half a second.
//
// Manual 3.6.6.13 documents the enable bit as R/W1S ("0: No effect") while
// mainline clears it with writel(0, mode), so try that and let the read-back
// decide.
int sys_wdt_armed;

void sys_wdt_guard(void)
{
  // Open the gate + reset of the "Timer 0x03009000" module (HSTIMER_BGR_REG,
  // reset value 0 = clock masked, reset asserted) before the first read: a
  // read of a gated Allwinner block stalls the bus. On the SD path the SPL
  // already opened it; on the U-Boot + shim path this is the first access.
  HSTIMER_BGR_REG |= BIT(16) | BIT(0);

  if ((WDOG_MODE_REG & WDOG_MODE_EN) == 0)
    return;

  WDOG_MODE_REG = 0;
  if ((WDOG_MODE_REG & WDOG_MODE_EN) == 0) {
    printf("wdt: armed by an earlier stage, disabled\n");
    return;
  }

  // The documented R/W1S case: bit0 stays set, bits 7:4 (the interval) are
  // writable, so take the longest interval (16s) and feed the counter from the
  // interrupt handler (interrupts.c calls sys_wdt_feed()). WDOG_CFG_REG is left
  // as the earlier stage set it: if it says "only interrupt", a missed feed
  // stays harmless. The write order is manual 3.6.3.4.3, and the CTRL write is
  // what loads the counter (manual 3.6.3.3.2).
  WDOG_MODE_REG = WDOG_MODE_INTV(WDOG_INTV_16S) | WDOG_MODE_EN;
  WDOG_CTRL_REG = WDOG_CTRL_KEY | WDOG_CTRL_RESTART;
  sys_wdt_armed = 1;
  printf("wdt: armed and not clearable, feeding from the interrupt handler\n");
}

// WDOG_CTRL_REG: the key 0xA57 in bits 12:1 plus bit0 restarts the counter
// (manual 3.6.3.3.2).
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
#elif defined(AWBM_PLATFORM_h616)
  // ---- the CPU clock at run time ------------------------------------------
  //
  // "factor" is the multiplier of the 24 MHz oscillator on both SoCs, so the
  // clock this selects is factor * 24 MHz, which here is exactly PLL_CPUX's
  // factor N at P = /1 (manual 3.3.5.1: "PLL_CPUX = 24 MHz*N/P").
  //
  // PLL_CPUX is this SoC's only run-time-adjustable PLL: manual 3.3.3.1
  // ("The CPU PLL supports dynamic frequency configuration (modify the value
  // of N). The CPU should first switch to a lower intermediate frequency and
  // then adjust to the target frequency when switching the frequency"), and
  // 3.3.3.4 keeps every other PLL to a stop / configure / restart cycle -
  // which is why the audio, video and DRAM clocks of this framework stay
  // fixed. The five steps of 3.3.3.1 are what this function runs, and they
  // are the sequence this repository's own SPL runs before it enters the
  // application (h616_spl.c set_cpu_pll(), whose u-boot citations are
  // recorded there):
  //   (1) switch the CPU clock source away from PLL_CPUX,
  //   (2) write the new N,
  //   (3) write Lock Enable 0 and then 1,
  //   (4) wait for Lock (bit28),
  //   (5) switch the CPU clock source back to PLL_CPUX.
  //
  // The bounds are those of the N-only path at P = /1:
  //   N >= 12  - manual 3.3.5.1 ("PLL_FACTOR_N shall be more than or equal
  //              to 11") and table 3-2, whose stable range for 24*N/1 starts
  //              at 288 MHz = 24*12,
  //   N <= 75  - 1.8 GHz, the top of table 3-2's operating range,
  //   and the board's ceiling AWBM_BOARD_CPU_FREQ_MAX_MHZ, because this
  //   framework drives no PMIC and so cannot raise the core rail that a
  //   higher clock needs (the OPP voltages, see board.h).
  // A request outside the range is clamped and the achieved clock is
  // printed, which is how the H3 branch above handles its MIN/MAX too.
  //
  // What moving the clock does not disturb: PLL_CPUX feeds CPUX_AXI_CFG_REG
  // only, so the DRAM, MBUS, AHB1/2/3, APB1/APB2 clocks and the arch timer
  // (whose source is the 24 MHz oscillator, sys_init_timer()) keep their
  // rate, and sys_get_usec() / sys_get_msec() stay correct. The CPU's own
  // AXI and APB clocks are dividers of the same source (ccu.h 3.3.5.45) and
  // follow it; the framework leaves those factors at the loader's 0x301,
  // which is what u-boot's clock_set_pll1() writes at 1 GHz and above as
  // well. udelay() is a NOP loop, so it over-delays after a clock *decrease*
  // and never under-delays.
  static spinlock_t cpux_lock;
  // One PLL for all four A53 cores: the clock of every core moves with this
  // call, and a second core entering the sequence while the first is between
  // steps (1) and (5) would write PLL_CPUX in the middle of a relock. The
  // lock serialises the callers; it is an ordinary int lock (spinlock.c),
  // and the sequence is microseconds long.
  spin_lock(&cpux_lock);

  const uint32_t n_min = 12;
  uint32_t n_max = AWBM_BOARD_CPU_FREQ_MAX_MHZ / 24;
  if (n_max > 1800 / 24)
    n_max = 1800 / 24; // manual table 3-2
  if (n_max < n_min)
    n_max = n_min; // a board ceiling below 288 MHz is a board bug: keep the
                   // single clock the PLL is guaranteed to make

  int32_t n = factor;
  int clamped = 0;
  if (n < (int32_t)n_min) {
    n = n_min;
    clamped = 1;
  }
  if (n > (int32_t)n_max) {
    n = n_max;
    clamped = 1;
  }

  const uint32_t ctrl_old = CCU_H616_PLL_CPUX_CTRL_REG;
  const uint32_t axi = CCU_H616_CPU_AXI_CFG_REG;

  // Step (1). Manual 3.3.3.1 names PLL_PERI0(1X) as the intermediate source,
  // and the SPL always has that PLL up (CCU_H616_PLL_PERIPH0_VALUE, with EN
  // and OUTPUT_ENABLE, 600 MHz). Falling back to the 24 MHz oscillator is
  // u-boot's clock_h6_set_cpu_pll() ("Switch the CPU clock to the oscillator
  // first, so the core never runs on an unlocked PLL") and is what a board
  // whose SPL left PLL_PERI0 down needs. The mux is 3 bits wide (ccu.h).
  const uint32_t periph0 = CCU_H616_PLL_PERIPH0_CTRL_REG;
  const uint32_t intermediate =
    (periph0 & (CCU_H616_PLL_ENABLE | CCU_H616_PLL_OUTPUT_ENABLE)) ==
        (CCU_H616_PLL_ENABLE | CCU_H616_PLL_OUTPUT_ENABLE)
      ? CCU_H616_CPU_AXI_MUX_PLL_PERI0_1X
      : CCU_H616_CPU_AXI_MUX_OSC24M;
  CCU_H616_CPU_AXI_CFG_REG =
    (axi & ~CCU_H616_CPU_AXI_MUX_MASK) | intermediate;

  // Steps (2) and (3). Clearing LOCK_ENABLE together with writing N is what
  // makes the following 0 -> 1 write the "write 0 and then 1" of step (3);
  // closing PLL_OUTPUT_ENABLE for the duration is manual 3.3.3.4's step (2)
  // and what u-boot's clock_set_pll() and the SPL do. EN keeps the state it
  // has (3.3.3.4 (1): "At present, the PLL should be enabled"), the M field
  // is the documented "only for testing" one and stays, and P stays /1.
  uint32_t ctrl = ctrl_old;
  ctrl &= ~(CCU_H616_PLL_LOCK_ENABLE | CCU_H616_PLL_OUTPUT_ENABLE |
            CCU_H616_PLL_FACTOR_N_MASK);
  ctrl |= CCU_H616_PLL_FACTOR_N(n);
  CCU_H616_PLL_CPUX_CTRL_REG = ctrl;
  CCU_H616_PLL_CPUX_CTRL_REG = ctrl | CCU_H616_PLL_LOCK_ENABLE;

  // Step (4). Table 3-2 gives 1.5 ms as the Lock Time, and the loop below is
  // a bounded spin of a few cycles per read, so it is orders of magnitude
  // above that. It is bounded on purpose: the SPL's version of this loop
  // calls spl_fatal() if the PLL never locks, and an application has no
  // loader to fall back to. sys_get_usec() is not an option for a deadline
  // here, its divisor is only valid after sys_init_timer() (before it the
  // division is a division by zero).
  int locked = 0;
  for (uint32_t i = 0; i < 4000000u; i++)
    if (CCU_H616_PLL_CPUX_CTRL_REG & CCU_H616_PLL_LOCK) {
      locked = 1;
      break;
    }

  if (locked) {
    // 3.3.3.5 (5): "Delay 20us, the PLL can be used", then step (5).
    CCU_H616_PLL_CPUX_CTRL_REG = ctrl | CCU_H616_PLL_LOCK_ENABLE |
                                 CCU_H616_PLL_OUTPUT_ENABLE;
    udelay(20);
    CCU_H616_CPU_AXI_CFG_REG = (axi & ~CCU_H616_CPU_AXI_MUX_MASK) |
                               CCU_H616_CPU_AXI_MUX_PLL_CPUX;
  } else {
    // The PLL did not lock. Put the old factors back - through the same
    // LOCK_ENABLE edge - and hand the core back the clock and the source it
    // had, so a failed request changes nothing the caller can see except the
    // message below. The mux stays on the intermediate source until the old
    // settings report LOCK again.
    CCU_H616_PLL_CPUX_CTRL_REG = ctrl_old;
    for (uint32_t i = 0; i < 4000000u; i++)
      if (CCU_H616_PLL_CPUX_CTRL_REG & CCU_H616_PLL_LOCK)
        break;
    CCU_H616_CPU_AXI_CFG_REG = axi;
  }

  spin_unlock(&cpux_lock);

  printf("cpu clock: %lu MHz%s, PLL_CPUX 0x%lx -> 0x%lx, %s\n",
         (unsigned long)n * 24UL, clamped ? " (clamped)" : "",
         (unsigned long)ctrl_old, (unsigned long)CCU_H616_PLL_CPUX_CTRL_REG,
         locked ? "locked" : "NOT LOCKED, clock unchanged");
#else
#warning unimplemented
#endif
}