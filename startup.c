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

void startup()
{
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

  libc_set_heap((void *)AWBM_BASE_ADDR + 0x02000000, mmu_detect_dram_end());

  install_ivt();

#ifndef JAILHOUSE
  uart_init(0);
#endif

#ifdef GDBSTUB
  gdbstub_init();
#endif

#ifndef JAILHOUSE
  // Set up MMU and paging configuration
  mmu_init();
#endif

#ifndef JAILHOUSE
  // Enble all GPIO
  gpio_init();
#endif

  // Configure the UART for debugging
  uart_print("Booting!\r\n");

#ifdef AWBM_PLATFORM_h3
  // BOARD-SPECIFIC (H3): the H3 board signals are hard-wired here (OrangePi
  // PC / NanoPi family); they are not centralised in board.h, whose H3
  // branch is documentation only, so that the H3 build stays as it always
  // behaved. Grep for "BOARD-SPECIFIC" to find every such site.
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
  // BOARD-SPECIFIC (board.h): light the board's status LED as the
  // "firmware is running" indicator, the same role the power LED plays in the
  // H3 branch above. On the OrangePi Zero2 this is the green LED on PC13,
  // active high (AWBM_BOARD_LED_STATUS_PORT / _PIN / AWBM_BOARD_LED_ACTIVE_
  // LOW); the pins are configured by led_status_setup(). The red "mmc0" LED
  // (AWBM_BOARD_LED_MMC_*, PC12) is left to an application, which can drive
  // it with led_mmc() e.g. from the SD card activity.
  led_status_setup();
  led_status(1);

  // DMA controller: the clock/reset gate has to be opened before any driver
  // touches the register file (a gated Allwinner block can stall the AHB), so
  // this is done here once for the whole life of the program. dma.c's
  // dma_init() enables DMA_BGR_REG (CCU + 0x70c) RST/GATING and programs the
  // channel security bits.
  dma_init();
#endif

  __libc_init_array();

  // Configure display; try HDMI/DVI first, fall back to analog if it fails to initialize
  // XXX: We have to init the display because the system timer
  // initialization uses it for calibration.
  if (display_init(NULL) != 0)
    tve_init(TVE_NORM_NTSC);
  else
    audio_hdmi_init();
#ifdef AWBM_PLATFORM_h3
  irq_enable(127);	// DE (for writeback)
#endif

#ifdef AWBM_PLATFORM_h616
  // The tick counter is driven by the display vblank interrupt (LCD0_IRQ,
  // enabled by display_init(); interrupts.c turns it into the 60 Hz tick)
  // when the display pipeline came up. HSTIMER0 is the fallback for the
  // "no display" case only: running both would double the tick rate, and
  // sys_init_timer() (which assumes 60 Hz) would then compute a generic
  // timer frequency that is twice the real one.
  if (!display_is_digital)
    h616_hs_timer_init();
#endif

  sys_init_timer();

#if !defined(JAILHOUSE) && defined(AWBM_PLATFORM_h3)
  // USB
  usb_init();

  network_init();
#endif

// The USB host stack and the network stack are brought up on the H616 too:
// usb.c has an H616 clock / reset / PHY / VBUS sequence (OHCI on ports 1-3)
// and configure.sh builds usb.c + tinyusb + fatfs + network.c + lwIP for
// that platform, so HID devices, USB mass storage and TCP/IP are available
// there as well. lwIP is in its cooperative NO_SYS=1 mode, i.e. it needs no
// OS layer; on the H616 it is driven by emac_h616.c (the driver does its own
// clock / reset / pin setup). The EMAC's link comes up in
// network_if_start(), which an application calls, and network_task() has to
// be called from the main loop - exactly as on the H3.
// JAILHOUSE has no H616 variant, the guard is for symmetry only.
#if defined(AWBM_PLATFORM_h616) && !defined(JAILHOUSE)
  usb_init();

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
  // (AWBM_BOARD_SDMMC_CD_PORT / _PIN, PF6 on the OrangePi Zero2). Every PF
  // pin comes up with mux 7 "IO Disable" on the H616, so the line is
  // unreadable until it is made a pull-up input; sd_detect() and the fatfs
  // driver repeat this, the writes are idempotent.
  sd_cd_pin_init();
#else
  set_pin_mode(PORTF, 6, 0);  // SD CD pin
#endif
#endif

//  __libc_init_array();

  main(0, NULL);
  _reset();
}

unsigned long __dso_handle;