// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

// The platform-independent half of the SPL support code (see spl.h for the
// constraints): the console printers, the fatal-error exit, the C-library
// replacements, udelay() and the disk_status() the SD driver calls. Linked
// into both the H616 and the H3 SPL. The per-platform halves - spl_uart_init()
// (the console's clock gate differs) and the H616 watchdog guard - stay in
// h616_spl_sys.c / h3_spl_sys.c.
//
// There is no C library in the SPL, so nothing here may use a library
// function, a compiler runtime helper (no 64-bit division by a variable, no
// __aeabi_* call) or the stack beyond a leaf frame - the stack lives in SRAM
// and is small.

#if defined(AWBM_PLATFORM_h3) || defined(AWBM_PLATFORM_h616)

#include "spl.h"

#include "board.h"

// Only for the DSTATUS / BYTE types of the disk_status() prototype below.
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

#if AWBM_BOARD_SPL_DEBUG
// The four print functions exist only while the console knob of the board
// file's section 7b is on; with the knob 0 spl.h turns every call site into an
// inline no-op, so the code below (and the argument setup it needs) is not
// compiled and not linked at all.

void spl_putc(char c) {
  for (uint32_t i = 0; i < SPL_UART_WAIT; i++)
    if (rd32(SPL_UART_LSR) & SPL_UART_LSR_THRE) {
      wr32(SPL_UART_THR, (uint32_t)(uint8_t)c);
      return;
    }
}

void spl_puts(const char* s) {
  while (*s != '\0')
    spl_putc(*s++);
}

// Unsigned decimal, most significant digit first. 4294967295 has ten digits,
// and the division by the constant 10 folds into a multiply/shift pair (no
// libgcc call).
void spl_putdec(uint32_t value) {
  char buf[10];
  int i = 0;

  do {
    buf[i++] = (char)('0' + value % 10);
    value /= 10;
  } while (value != 0);

  while (i > 0)
    spl_putc(buf[--i]);
}

void spl_puthex(uint32_t value) {
  static const char digits[] = "0123456789abcdef";

  for (int shift = 28; shift >= 0; shift -= 4)
    spl_putc(digits[(value >> shift) & 0xf]);
}
#endif // AWBM_BOARD_SPL_DEBUG

void spl_fatal(const char* where, uint32_t reason) {
  spl_puts("\r\nSPL: fatal error in ");
  spl_puts(where);
  spl_puts(" (0x");
  spl_puthex(reason);
  spl_puts(")\r\n");

  // Park the core: the BROM is not re-entered, so this is the end of the
  // boot. wfi keeps the core parked, an ISB-free spin would be
  // indistinguishable from a hung console for a probe.
  for (;;)
    __asm__ __volatile__("wfi");
}

void* spl_memcpy(void* dest, const void* src, uint32_t size) {
  uint8_t* d = dest;
  const uint8_t* s = src;

  while (size-- != 0)
    *d++ = *s++;

  return dest;
}

void* spl_memset(void* dest, uint8_t value, uint32_t size) {
  uint8_t* d = dest;

  while (size-- != 0)
    *d++ = value;

  return dest;
}

// fatfs entry point. fatfs/mmc_sunxi.c's mmc_disk_read() reaches for
// disk_status() through the fatfs dispatch; the application gets that symbol
// from fs.c, the SPL links no fatfs glue of its own, so it answers here:
// the card is present as soon as the driver has initialised it.
DSTATUS disk_status(BYTE pdrv) {
  (void)pdrv;
  return 0; // 0 = OK, no STA_NOINIT: the media is ready
}

// udelay() - the busy loop of system.c, which the SPL cannot link (system.c
// drags in the interrupt handler, the malloc glue and the display tick).
//
// The loop runs at whatever clock the SPL is on: 24 MHz before setup_clocks(),
// up to the application frequency afterwards, so the delay is at least the
// requested one and can be tens of times longer. Every user here is a reset
// or power-up settling time, where "much longer than specified" is harmless.
void udelay(uint32_t d) {
  for (uint32_t n = 0; n < d * 200; n++)
    __asm__ __volatile__("" ::: "memory");
}

#endif // AWBM_PLATFORM_h3 || AWBM_PLATFORM_h616
