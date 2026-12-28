#include "audio.h"
#include "ccu.h"
#include "board.h"  // BOARD-SPECIFIC: LED / SD card-detect pins (H616)
#include "display.h"
#include "dma.h"
#include "fixed_addr.h"
#include "fs.h"
#include "interrupts.h"
#include "led.h"  // BOARD-SPECIFIC: the LED helpers of the board.h LED knobs
#include "mmu.h"
#include "network.h"
#include "ports.h"
#include "smp.h"
#include "system.h"
#include "tve.h"
#include "uart.h"
#include "usb.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef AWBM_PLATFORM_h3
#include <h3_i2c.h>
#include <h3_spi.h>
#endif

#ifdef GDBSTUB
#include "gdb/gdbstub.h"
#endif


volatile uint32_t tick_counter;

void libc_set_heap(void *start, void *end);

void __libc_init_array(void);
void _init(void) {}

void _reset(void);
void init_sp_irq(uint32_t addr);
void main(int argc, char **argv);

#ifdef AWBM_PLATFORM_h3
void h3_timer_init(void);
void h3_hs_timer_init(void);
#endif
#ifdef AWBM_PLATFORM_h616
void h616_hs_timer_init(void);
#endif

// Boot progress trace on the console UART, on both SoCs.
//
// A step announces itself *before* it runs, so when a step hangs the last
// console line names the step that did not finish.  The console is live when
// startup() is entered on both SoCs - the boot loader leaves it configured -
// so the trace starts here; boot.S prints its own markers ahead of this, under
// the same knob AWBM_BOARD_EARLY_DEBUG.
static void boot_progress(const char *stage)
{
  uart_print("[init] ");
  uart_print(stage);
  uart_print("\r\n");
}

// Same, with a hardware value in hex (uart_print_uint32 prints 8 hex digits).
static void boot_progress_hex(const char *label, uint32_t value)
{
  uart_print("[init] ");
  uart_print(label);
  uart_print(" = 0x");
  uart_print_uint32(value);
  uart_print("\r\n");
}

// Same, for a step whose result is an int (0 == ok), so a silent fallback is
// visible on the console.
static void boot_progress_rc(const char *label, int rc)
{
  uart_print("[init] ");
  uart_print(label);
  uart_print(rc == 0 ? ": ok\r\n" : ": failed\r\n");
}

void startup()
{
  boot_progress("startup() on " AWBM_BOARD_NAME);
#ifdef AWBM_PLATFORM_h616
  // The two H616 die revisions put the secondary-core release registers in
  // different blocks (smp_h616.c), so this is the first number to read when a
  // secondary core never starts.
  boot_progress_hex("VER_REG die revision (SYS_CFG 0x03000024)",
                    h616_die_revision());
#endif

  // The IRQ stack the data abort handler of install_ivt() runs on.
  init_sp_irq(AWBM_IRQ_STACK_ADDR);

  void *dram_end = mmu_detect_dram_end();
  boot_progress_hex("DRAM top", (uint32_t)dram_end);
  libc_set_heap((void *)AWBM_BASE_ADDR + 0x02000000, dram_end);

  boot_progress("install_ivt()");  // exception vectors + data abort handler
  install_ivt();

  boot_progress("uart_init(0)");
  uart_init(0);

#ifdef AWBM_PLATFORM_h616
  // The framework never arms the watchdog (only sys_reset() writes
  // WDOG_MODE_REG), but a previous stage may have - vendor boot0, a FEL
  // loader, a U-Boot with CONFIG_WDT, an earlier sys_reset() - and a timeout
  // then resets the whole system.  The enable bit is R/W1S, so it may not be
  // clearable: sys_wdt_guard() disarms it, or falls back to the 16 s interval
  // with interrupts_h616.c feeding the counter for the application's lifetime.
  boot_progress("sys_wdt_guard()");
  sys_wdt_guard();
#endif

#ifdef GDBSTUB
  gdbstub_init();
#endif

  // A wrong mapping hangs or aborts inside this call, so mmu_init() is
  // announced before the caches and page tables go live.
  boot_progress("mmu_init() (MMU + page tables on)");
  mmu_init();

  // Enable all GPIO
  boot_progress("gpio_init()");
  gpio_init();

  uart_print("Booting!\r\n");

  // Board LEDs and buttons.  The H3 board signals are hard-wired (OrangePi PC
  // / NanoPi family); the H616 reads the board file's LED knobs (led.h).
#ifdef AWBM_PLATFORM_h3
  set_pin_mode(PORTL, 10, 1);  // power LED on PL10
  set_pin_data(PORTL, 10, 1);

  // reset button on PL3, edge-triggered (R_PL_EINT, GIC 77 -> sys_reset())
  set_pin_mode(PORTL, 3, GPIO_MODE_EINT);
  gpio_irq_set_trigger(PORTL, 3, GPIO_EINT_NEGEDGE);
  gpio_irq_enable(PORTL, 3, 1);
  irq_enable(77);
#endif
#ifdef AWBM_PLATFORM_h616
  // led_status_setup() writes the "off" level before it drives the pin, so an
  // active-low LED sees no lit->dark glitch.  The MMC activity LED (led_mmc())
  // is the app's.
  led_status_setup();
  led_status(1);
  boot_progress("LED on (status LED lit)");
#endif

  boot_progress("dma_init()");
  dma_init();

#ifdef AWBM_PLATFORM_h3
  boot_progress("h3_timer_init(), h3_hs_timer_init()");
  h3_timer_init();
  h3_hs_timer_init();
#endif

  boot_progress("__libc_init_array() (C++ ctors)");
  __libc_init_array();

  // XXX: the display must be up before sys_init_timer() below, which
  // calibrates against the display counter.  The output that comes up decides
  // the tick source (display vblank, HSTIMER on H3), so the result is kept.
  int display_rc = display_init(NULL);
  boot_progress_rc("display_init()", display_rc);
  if (display_rc != 0) {
    boot_progress("falling back to analog: tve_init(NTSC)");
    tve_init(TVE_NORM_NTSC);
  } else {
#if AWBM_BOARD_HAS_HDMI_AUDIO
    // BOARD-SPECIFIC (AWBM_BOARD_HAS_HDMI_AUDIO): this board's HDMI connector
    // carries the transmitter's audio input, so the hub feeding it comes up.
    boot_progress("audio_hdmi_init()");
    audio_hdmi_init();
#endif
  }
#ifdef AWBM_PLATFORM_h3
  irq_enable(127);	// DE (for writeback)
#endif

#ifdef AWBM_PLATFORM_h616
  // The tick comes from the display vblank interrupt (LCD0_IRQ; interrupts_h616.c
  // makes the 60 Hz tick).  HSTIMER0 is the no-display fallback only: running
  // both would double the 60 Hz rate sys_init_timer() assumes.
  //
  // The vblank is produced by the pipeline, and on the DE33 the mixer only
  // starts once its frame buffers exist, which display_set_mode() is what
  // allocates and programs.  So the mixer has to be brought up here, before
  // sys_init_timer() waits for the first tick; the application's own
  // display_set_mode() call in main() then just reprograms the same 1:1
  // geometry (display_set_mode() ignores the requested size on this SoC).
  if (display_is_digital)
    display_set_mode(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y, 0, 0);

  if (!display_is_digital) {
    boot_progress("no digital display: HSTIMER0 drives the tick");
    h616_hs_timer_init();
  } else
    boot_progress("tick source: display vblank (LCD0_IRQ)");
#endif

  boot_progress("sys_init_timer()");
  sys_init_timer();

  boot_progress("usb_init()");
  usb_init();

  // lwIP runs cooperatively (NO_SYS=1): the application brings the link up
  // with network_if_start() and polls network_task() from its main loop.
  boot_progress("network_init()");
  network_init();

#ifdef AWBM_PLATFORM_h3
  h3_i2c_begin();
  h3_spi_begin();
#endif

  uart_print("Ready!\r\n");

  // The SD socket's card-detect pin, readable before the first sd_detect()
  // poll. The H616's PF pins come up with mux 7 "IO Disable", so the line
  // is unreadable until it is made a pull-up input; the H3's come up as
  // inputs and only need the mux.
  sd_cd_pin_init();
  boot_progress("sd card detect pin ready");

  boot_progress("-> main()");
  main(0, NULL);
  _reset();
}

unsigned long __dso_handle;
