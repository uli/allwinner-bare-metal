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

void h3_timer_init(void);
void h3_hs_timer_init(void);
void h616_hs_timer_init(void);

#ifdef AWBM_PLATFORM_h616
// Boot progress trace on the console UART (H616 only; the H3 console output
// is untouched).
//
// Each step announces itself *before* it runs, so on a board where a step
// hangs (a clock gate that never answers, a DRAM probe that walks off the end
// of memory, a display controller that needs a PHY) the last line on the
// console is the step that did not finish. The trace before these lines comes
// from boot.S and from the loader: aarch64_shim.S on the U-Boot path, and
// h616_spl.c on the SD-card path (knob: AWBM_BOARD_EARLY_DEBUG in board.h).
//
// uart_print() needs no uart_init(): the stage that loaded this image has
// already set up the console UART (pins, 24 MHz clock, 115200 baud, FIFO) -
// U-Boot, or the SD-card SPL, which muxes the same pins and programs the same
// divisor at the same 24 MHz source - and uart_init() only repeats that. The
// earlier stages cannot use uart.c: they run in AArch64, in the SPL's 32 KiB
// of SRAM, or with SP = 0 - hence their own poll-THR writers there.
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
#endif

void startup()
{
#ifdef AWBM_PLATFORM_h616
  // SP is the SVC stack in SRAM A1 that boot.S loaded, so a C call is safe.
  boot_progress("startup() on " AWBM_BOARD_NAME);
  // The H616 die exists in two revisions, and they put the secondary-core
  // release registers in two different blocks (C0_CPUX_CFG 0x09010000 on
  // 0x00, CPU_SUBSYS_CFG 0x08100000 on 0x02, see smp.c), so a secondary core
  // that never starts is most likely a release through the wrong block: this
  // is the number to read first.
  boot_progress_hex("VER_REG die revision (SYS_CFG 0x03000024)",
                    h616_die_revision());
#endif
#ifdef JAILHOUSE
  // SP_irq set up by loader
#elif defined(AWBM_PLATFORM_h616)
  // IRQ stack: SRAM A1 (0x00020000-0x00027fff), below the SVC stack (0x27f00)
  init_sp_irq(0x25000);
#else
  init_sp_irq(0x2000);
#endif

  // detect memory size

#ifdef JAILHOUSE
  // MMU is already on, so memory detection needs to do cache management to
  // work, so it needs to know the cache line size, so we need to call
  // mmu_init() beforehand.
  mmu_init();
#endif

#ifdef AWBM_PLATFORM_h616
  // The heap end is the probe result, so a DRAM size that is too small shows
  // up here, before the heap is used at all.
  uint32_t dram_end = (uint32_t)mmu_detect_dram_end();
  boot_progress_hex("DRAM top", dram_end);
  libc_set_heap((void *)AWBM_BASE_ADDR + 0x02000000, (void *)dram_end);
#else
  libc_set_heap((void *)AWBM_BASE_ADDR + 0x02000000, mmu_detect_dram_end());
#endif

#ifdef AWBM_PLATFORM_h616
  boot_progress("install_ivt()");  // exception vectors + data abort handler
#endif
  install_ivt();

#ifndef JAILHOUSE
#ifdef AWBM_PLATFORM_h616
  // Up to this line the console has relied on the set-up of the stage that
  // loaded this image - U-Boot (plus aarch64_shim.S) or the SD-card SPL, which
  // muxes the same pins and programs the same divisor at the same 24 MHz
  // source; from here on the divisor, FIFO and pin mux are the framework's.
  boot_progress("uart_init(0)");
#endif
  uart_init(0);
#endif

#ifdef AWBM_PLATFORM_h616
  // Watchdog: the framework never arms it (sys_reset() is the only writer of
  // WDOG_MODE_REG, and that is a deliberate "reset the board"), but an earlier
  // stage can - a vendor boot0, a FEL-loaded 1st stage, a U-Boot built with
  // CONFIG_WDT, or a previous sys_reset(). A timeout resets the whole system
  // (WDOG_CFG_REG defaults to "to whole system") and WDOG_MODE_REG bit0 is
  // documented R/W1S, so check the state now: sys_wdt_guard() disarms it, and
  // if the enable bit turns out to be un-clearable it takes the 16s interval
  // and interrupts.c feeds the counter for as long as the application lives.
  boot_progress("sys_wdt_guard()");
  sys_wdt_guard();
#endif

#ifdef GDBSTUB
  gdbstub_init();
#endif

#ifndef JAILHOUSE
  // Set up MMU and paging configuration
#ifdef AWBM_PLATFORM_h616
  // From here on the caches and the page tables are live: a wrong mapping
  // hangs or aborts inside this call, so it must be announced first.
  boot_progress("mmu_init() (MMU + page tables on)");
#endif
  mmu_init();
#endif

#ifndef JAILHOUSE
  // Enble all GPIO
#ifdef AWBM_PLATFORM_h616
  boot_progress("gpio_init()");
#endif
  gpio_init();
#endif

  // Configure the UART for debugging
  uart_print("Booting!\r\n");

#ifdef AWBM_PLATFORM_h3
  // BOARD-SPECIFIC (H3): the H3 board signals are hard-wired here (OrangePi
  // PC / NanoPi family); they are not centralised in board.h.
  // Illuminate the power LED
  set_pin_mode(PORTL, 10, 1);  // PORT L10 output
  set_pin_data(PORTL, 10, 1);  // PORT L10 high

  // BOARD-SPECIFIC (H3): reset button on PL3, edge-triggered interrupt
  // (R_PL_EINT, GIC 77)
  set_pin_mode(PORTL, 3, GPIO_MODE_EINT);
  gpio_irq_set_trigger(PORTL, 3, GPIO_EINT_NEGEDGE);
  gpio_irq_enable(PORTL, 3, 1);
  irq_enable(77);  // PORT L interrupt (R_PL_EINT)

#ifndef JAILHOUSE	// XXX??
  dma_init();
#endif
  h3_timer_init();
  h3_hs_timer_init();

#endif	// AWBM_PLATFORM_h3

#ifdef AWBM_PLATFORM_h616
  // BOARD-SPECIFIC (board.h): light the board's status LED, whatever pin and
  // polarity it has (AWBM_BOARD_LED_STATUS_PORT / _PIN /
  // AWBM_BOARD_LED_STATUS_ACTIVE_LOW); led_status_setup() configures the pin
  // as an output and writes the "off" level first, so a board whose LED is
  // active-low never sees a lit->dark glitch. The activity LED
  // (AWBM_BOARD_LED_MMC_*) is left to an application, which drives it with
  // led_mmc() / led_mmc_toggle(). A board with AWBM_BOARD_HAS_LEDS = 0 gets
  // no-ops here (led.h).
  led_status_setup();
  led_status(1);
  boot_progress("LED on (status LED lit)");

  // DMA controller: dma_init() opens the clock/reset gate (DMA_BGR_REG,
  // CCU + 0x70c) and programs the channel security bits.
  boot_progress("dma_init()");
  dma_init();
#endif

#ifdef AWBM_PLATFORM_h616
  boot_progress("__libc_init_array() (C++ ctors)");
#endif
  __libc_init_array();

  // Configure display; try HDMI/DVI first, fall back to analog if it fails to initialize
  // XXX: We have to init the display because the system timer
  // initialization uses it for calibration.
#ifdef AWBM_PLATFORM_h616
  // The output that comes up decides the tick source below (display vblank vs
  // HSTIMER), so the result is reported; a hanging display controller then
  // shows up as a missing "display_init()" line.
  int display_rc = display_init(NULL);
  boot_progress_rc("display_init()", display_rc);
  if (display_rc != 0) {
    boot_progress("falling back to analog: tve_init(NTSC)");
    tve_init(TVE_NORM_NTSC);
  } else {
#if AWBM_BOARD_HAS_HDMI_AUDIO
    // BOARD-SPECIFIC (board.h): the HDMI transmitter's audio input is wired
    // to the connector on this board, so the audio hub stream that feeds it
    // is brought up here (it sets audio_hdmi_enabled, which selects the HDMI
    // half of audio_start()'s two outputs). A board whose connector has no
    // audio leaves this out and plays from the analog codec only.
    boot_progress("audio_hdmi_init()");
    audio_hdmi_init();
#endif
  }
#else
  if (display_init(NULL) != 0)
    tve_init(TVE_NORM_NTSC);
  else
    audio_hdmi_init();
#endif
#ifdef AWBM_PLATFORM_h3
  irq_enable(127);	// DE (for writeback)
#endif

#ifdef AWBM_PLATFORM_h616
  // The tick counter is driven by the display vblank interrupt (LCD0_IRQ,
  // enabled by display_init(); interrupts.c turns it into the 60 Hz tick).
  // HSTIMER0 is the fallback for the "no display" case only: running both
  // would double the tick rate sys_init_timer() (which assumes 60 Hz) sees.
  if (!display_is_digital) {
    boot_progress("no digital display: HSTIMER0 drives the tick");
    h616_hs_timer_init();
  } else
    boot_progress("tick source: display vblank (LCD0_IRQ)");
#endif

#ifdef AWBM_PLATFORM_h616
  // Calibration reads the display counter, so a display that never starts
  // makes this the hang to look for.
  boot_progress("sys_init_timer()");
#endif
  sys_init_timer();

#if !defined(JAILHOUSE) && defined(AWBM_PLATFORM_h3)
  // USB
  usb_init();

  network_init();
#endif

// The USB host stack (OHCI on ports 1-3) and the network stack are brought
// up here too; lwIP runs in its cooperative NO_SYS=1 mode and is driven by
// emac_h616.c, which does its own clock / reset / pin setup. An application
// starts the link with network_if_start() and calls network_task() from its
// main loop, as on the H3.
#if defined(AWBM_PLATFORM_h616) && !defined(JAILHOUSE)
  boot_progress("usb_init()");
  usb_init();

  boot_progress("network_init()");
  network_init();
#endif

#ifdef AWBM_PLATFORM_h3
  h3_i2c_begin();
  h3_spi_begin();
#endif

  uart_print("Ready!\r\n");

#ifndef JAILHOUSE
#ifdef AWBM_PLATFORM_h616
  // BOARD-SPECIFIC (board.h): the SD socket's card-detect pin
  // (AWBM_BOARD_SDMMC_CD_PORT / _PIN, PF6). PF pins come up with mux 7 "IO
  // Disable", so the line is unreadable until it is made a pull-up input.
  boot_progress("sd_cd_pin_init()");
  sd_cd_pin_init();
#else
  set_pin_mode(PORTF, 6, 0);  // SD CD pin
#endif
#endif

//  __libc_init_array();

#ifdef AWBM_PLATFORM_h616
  boot_progress("-> main()");
#endif
  main(0, NULL);
  _reset();
}

unsigned long __dso_handle;