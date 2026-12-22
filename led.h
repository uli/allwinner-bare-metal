// Include guard (this header is used by the framework and by applications).
#ifndef __LED_H__
#define __LED_H__

#ifdef __cplusplus
extern "C" {
#endif

// The board's LEDs: the code of the AWBM_BOARD_LED_* knobs of board.h.
//
// A board file only names its pins and polarities (AWBM_BOARD_LED_STATUS_*
// / _MMC_*, AWBM_BOARD_LED_*_ACTIVE_LOW) and gets the helpers below for
// free, so board headers contain no code. The helpers are static inline and
// expand to plain set_pin_mode()/set_pin_data() writes (ports.h): an LED is
// a GPIO output, there is no LED hardware block and no LED interrupt on this
// SoC, and blinking is the application's timer.
//
//   led_<name>_setup()    configure the pin as an output and write the level
//                         that means "off". A LED that is never set up never
//                         lights, which is what the reset state of a PIO pin
//                         (input, high-Z) gives a board with an ACTIVE_LOW
//                         LED, and a board with no LED at all.
//   led_<name>(on)        1 = lit, 0 = dark. The argument is logical, the
//                         board's polarity is applied from
//                         AWBM_BOARD_LED_<NAME>_ACTIVE_LOW.
//   led_<name>_toggle()   invert the current state; the value last written
//                         is kept in a static, so no pin input read is
//                         needed (the pin is an output).
//
// AWBM_BOARD_HAS_LEDS = 0 - a board without a controllable LED - turns every
// helper into an inline no-op, so an application can blink unconditionally.
//
// The H3 build has no board.h knob set (its board signals are hard-wired in
// the H3 code paths), so this header is empty there.
#ifdef AWBM_PLATFORM_h616

#include "board.h"
#include "ports.h"

#if AWBM_BOARD_HAS_LEDS

static inline void led_status_setup(void)
{
  set_pin_mode(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN, 1);
  set_pin_data(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN,
               AWBM_BOARD_LED_STATUS_ACTIVE_LOW);
}
static inline void led_status(int on)
{
  set_pin_data(AWBM_BOARD_LED_STATUS_PORT, AWBM_BOARD_LED_STATUS_PIN,
               on ^ !!AWBM_BOARD_LED_STATUS_ACTIVE_LOW);
}
static inline void led_status_toggle(void)
{
  static int state;
  state = !state;
  led_status(state);
}

static inline void led_mmc_setup(void)
{
  set_pin_mode(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN, 1);
  set_pin_data(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN,
               AWBM_BOARD_LED_MMC_ACTIVE_LOW);
}
static inline void led_mmc(int on)
{
  set_pin_data(AWBM_BOARD_LED_MMC_PORT, AWBM_BOARD_LED_MMC_PIN,
               on ^ !!AWBM_BOARD_LED_MMC_ACTIVE_LOW);
}
static inline void led_mmc_toggle(void)
{
  static int state;
  state = !state;
  led_mmc(state);
}

#else  // !AWBM_BOARD_HAS_LEDS

static inline void led_status_setup(void) {}
static inline void led_status(int on)
{
  (void)on;
}
static inline void led_status_toggle(void) {}
static inline void led_mmc_setup(void) {}
static inline void led_mmc(int on)
{
  (void)on;
}
static inline void led_mmc_toggle(void) {}

#endif  // AWBM_BOARD_HAS_LEDS

#endif  // AWBM_PLATFORM_h616

#ifdef __cplusplus
}
#endif

#endif  // __LED_H__

