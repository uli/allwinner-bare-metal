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
volatile uint32_t vblank_counter;	// display vblank frames (H616)

void libc_set_heap(void *start, void *end);

void __libc_init_array(void);
void _init(void) {}

void _reset(void);
void init_sp_irq(uint32_t addr);
void main(int argc, char **argv);

void h3_timer_init(void);
void h3_hs_timer_init(void);
void h616_hs_timer_init(void);

// Boot progress trace on the console UART, on both SoCs.
//
// A step announces itself *before* it runs, so when a step hangs the last
// console line names the step that did not finish.  boot.S prints its own
// markers ahead of this, under the same knob AWBM_BOARD_EARLY_DEBUG.
//
// H616: no uart_init() is needed - the loader (U-Boot, or the SD-card SPL,
// which muxes the same pins at the same 24 MHz source) set the console UART
// up.  H3: uart_print() blocks in uart.c's uart_tx_ready() on UART_USR
// (+0x7C), which only answers once uart_init(0) has opened the uart0 clock
// gate and muxed PA4/PA5 (the H3 boot stages use uart1), so the H3 trace
// starts there.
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
#ifdef AWBM_PLATFORM_h616
  // SP is the SVC stack in SRAM A1 that boot.S loaded, so a C call is safe.
  boot_progress("startup() on " AWBM_BOARD_NAME);
  // The two H616 die revisions put the secondary-core release registers in
  // different blocks (smp.c), so this is the first number to read when a
  // secondary core never starts.
  boot_progress_hex("VER_REG die revision (SYS_CFG 0x03000024)",
                    h616_die_revision());
#endif
  // The IRQ stack the data abort handler of install_ivt() runs on: H616 SRAM
  // A1 (0x00020000-0x00027fff), just below the SVC stack (0x27f00); H3 the low
  // SRAM at 0x2000.
#ifdef AWBM_PLATFORM_h616
  init_sp_irq(0x25000);
#else
  init_sp_irq(0x2000);
#endif

  // detect memory size
  //
  // The result is the heap end; printing it on H3 has to wait for
  // uart_init(0), hence the variable.
  void *dram_end = mmu_detect_dram_end();
#ifdef AWBM_PLATFORM_h616
  boot_progress_hex("DRAM top", (uint32_t)dram_end);
#endif
  libc_set_heap((void *)AWBM_BASE_ADDR + 0x02000000, dram_end);

#ifdef AWBM_PLATFORM_h616
  boot_progress("install_ivt()");  // exception vectors + data abort handler
#endif
  install_ivt();

#ifdef AWBM_PLATFORM_h616
  // Up to here the console relied on the loader's UART set-up; from here the
  // divisor, FIFO and pin mux are the framework's (they match the loader's).
  boot_progress("uart_init(0)");
#endif
  uart_init(0);
#ifdef AWBM_PLATFORM_h3
  // The first H3 trace lines are possible only now (see boot_progress()), so
  // the banner and the DRAM result above are printed here.
  boot_progress("startup() on " AWBM_BOARD_NAME);
  boot_progress("uart_init(0)");
  boot_progress_hex("DRAM top", (uint32_t)dram_end);
#endif

#ifdef AWBM_PLATFORM_h616
  // The framework never arms the watchdog (only sys_reset() writes
  // WDOG_MODE_REG), but a previous stage may have - vendor boot0, a FEL
  // loader, a U-Boot with CONFIG_WDT, an earlier sys_reset() - and a timeout
  // then resets the whole system.  The enable bit is R/W1S, so it may not be
  // clearable: sys_wdt_guard() disarms it, or falls back to the 16 s interval
  // with interrupts.c feeding the counter for the application's lifetime.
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

#ifdef AWBM_PLATFORM_h3
  // BOARD-SPECIFIC (H3): these board signals are hard-wired (OrangePi PC /
  // NanoPi family); board_h3.h carries only the knobs shared code reads.
  // Illuminate the power LED
  set_pin_mode(PORTL, 10, 1);  // PORT L10 output
  set_pin_data(PORTL, 10, 1);  // PORT L10 high

  // BOARD-SPECIFIC (H3): reset button on PL3, edge-triggered interrupt
  // (R_PL_EINT, GIC 77)
  set_pin_mode(PORTL, 3, GPIO_MODE_EINT);
  gpio_irq_set_trigger(PORTL, 3, GPIO_EINT_NEGEDGE);
  gpio_irq_enable(PORTL, 3, 1);
  irq_enable(77);  // PORT L interrupt (R_PL_EINT)

  boot_progress("dma_init()");
  dma_init();
  boot_progress("h3_timer_init(), h3_hs_timer_init()");
  h3_timer_init();
  h3_hs_timer_init();

#endif	// AWBM_PLATFORM_h3

#ifdef AWBM_PLATFORM_h616
  // BOARD-SPECIFIC (board.h AWBM_BOARD_LED_STATUS_*): led_status_setup()
  // writes the "off" level before it drives the pin, so an active-low LED sees
  // no lit->dark glitch.  The MMC activity LED (led_mmc()) is the app's.
  led_status_setup();
  led_status(1);
  boot_progress("LED on (status LED lit)");

  boot_progress("dma_init()");
  dma_init();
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
  // The tick comes from the display vblank interrupt (LCD0_IRQ; interrupts.c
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

  // BOARD-SPECIFIC: the SD socket's card-detect pin.
#ifdef AWBM_PLATFORM_h616
  // (board.h AWBM_BOARD_SDMMC_CD_PORT / _PIN, PF6): PF pins come up with mux 7
  // "IO Disable", so the line is unreadable until it is made a pull-up input.
  sd_cd_pin_init();
#else
  // H3: PORTF pin 6, input.
  set_pin_mode(PORTF, 6, 0);  // SD CD pin
#endif
  boot_progress("sd card detect pin ready");

//  __libc_init_array();

  boot_progress("-> main()");
  main(0, NULL);
  _reset();
}

unsigned long __dso_handle;