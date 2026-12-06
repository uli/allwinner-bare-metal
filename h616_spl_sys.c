// Support code of the H616 SD-card SPL (see h616_spl.h for the constraints):
// the console, the fatal-error exit, the C-library replacements and udelay().
//
// There is no C library in the SPL, so nothing here may use a library
// function, a compiler runtime helper (no 64-bit division by a variable, no
// __aeabi_* call) or the stack beyond a leaf frame - the stack lives in SRAM
// A1 and is small.

#ifdef AWBM_PLATFORM_h616

#include "h616_spl.h"

#include "board.h"
#include "h616_spl_ccu.h"  // ccu.h, in the SPL's plain-address spelling
#include "ports.h"
#include "util.h"

// Only for the DSTATUS / BYTE types of the disk_status() prototype below.
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

#include <stdint.h>

// Console UART register offsets, manual 9.2.6.2 (THR, "Offset: 0x0000") and
// 9.2.6.10 (LSR 0x0014, bit 5 THRE = "THR empty"). The same offsets the shim
// and boot.S use.
#define SPL_UART_THR (AWBM_BOARD_UART_BASE_ADDR + 0x0000)
#define SPL_UART_LSR (AWBM_BOARD_UART_BASE_ADDR + 0x0014)
#define SPL_UART_LSR_THRE BIT(5)
// Divisor latch / line control / FIFO control (uart.h's offsets, manual
// 9.2.6.4/9.2.6.6/9.2.6.7): DLL is at 0x00 while LCR bit7 (DLAB) is set.
#define SPL_UART_DLL (AWBM_BOARD_UART_BASE_ADDR + 0x0000)
#define SPL_UART_FCR (AWBM_BOARD_UART_BASE_ADDR + 0x0008)
#define SPL_UART_LCR (AWBM_BOARD_UART_BASE_ADDR + 0x000c)

// A dead console (no clock, wrong pins, wrong base) must never hang a boot:
// every wait is bounded and drops the byte. The bound is far above the ~87 us
// a 115200 baud byte takes.
#define SPL_UART_WAIT 0x00100000u

// Bring the console UART up from scratch. The BROM does not touch the pins
// (they come up in their reset state, mux 0xf "IO disable" on port H), so
// without the pin mux there is no output at all. The clock source of UART0 is
// the 24 MHz oscillator on both platforms (board_opiz2.h section 1), so this
// works before and after setup_clocks() alike.
void spl_uart_init(void) {
  // BOARD-SPECIFIC (the board file's section 1, board_opiz2.h): console pins
  // and function select.
  set_pin_mode(AWBM_BOARD_UART_TX_PORT, AWBM_BOARD_UART_TX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
  set_pin_mode(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN,
               AWBM_BOARD_UART_PIN_MUX);
#if AWBM_BOARD_UART_RX_PULL_UP
  set_pin_pull(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN, PIO_PULL_UP);
#endif

  // Module clock: UART_BGR_REG (manual 3.3.5.90) bit16 = reset de-assert,
  // bit0 = gating. Both, because reading a gated Allwinner block stalls the
  // bus and spl_putc() reads LSR. Written through the accessors, not with the
  // register macro as an lvalue: h616_spl_ccu.h gives this translation unit
  // the plain-address spelling of the ccu.h registers.
  wr32(UART_BGR_REG, rd32(UART_BGR_REG) | BIT(16) | BIT(0));

  // 115200 8N1 from 24 MHz: divisor 24e6 / (16 * 115200) = 13
  // (AWBM_BOARD_UART_DIVISOR), programmed behind DLAB.
  wr32(SPL_UART_LCR, (1u << 7) | 3u);
  wr32(SPL_UART_DLL, AWBM_BOARD_UART_DIVISOR);
  wr32(SPL_UART_LCR, 3u);
  wr32(SPL_UART_FCR, 1u); // FIFO enable, which also resets both FIFOs
}

#if AWBM_BOARD_SPL_DEBUG
// The four print functions exist only while the console knob of the board
// file's section 7b is on; with the knob 0 h616_spl.h turns every call site
// into an inline no-op, so the code below (and the argument setup it needs) is
// not compiled and not linked at all.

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
  // indistinguishable from a hung console for a probe. If spl_wdt_guard()
  // found an armed watchdog that it could not disarm, feeding stops here and
  // the 16s interval resets the board, which is the sane behaviour for a
  // first stage that cannot make progress.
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
// The loop runs at whatever clock the SPL is on: 24 MHz before
// setup_clocks(), up to 1008 MHz / 2 afterwards, so the delay is at least the
// requested one and can be tens of times longer. Every user here is a reset
// or power-up settling time, where "much longer than specified" is harmless.
void udelay(uint32_t d) {
  for (uint32_t n = 0; n < d * 200; n++)
    __asm__ __volatile__("" ::: "memory");
}

// ---- Watchdog ----
//
// WDOG_MODE_REG bit0 (the enable) is documented as R/W1S, "0: No effect"
// (manual 3.6.6.13), and WDOG_CFG_REG comes out of reset as 1 = "to whole
// system" (manual 3.6.6.12), so an armed watchdog resets the board and
// software is not documented to be able to disarm it again.
//
// The H616 BROM does not arm it: the mainline chain (u-boot SPL -> u-boot
// proper -> Linux) never touches 0x030090b8 - u-boot's
// configs/orangepi_zero2_defconfig has no CONFIG_WDT, and mach-sunxi uses the
// watchdog only in reset_cpu() - and boots and runs stably. A vendor boot0, a
// FEL-loaded 1st stage, a U-Boot built with CONFIG_WDT, or this framework's
// own sys_reset() on the U-Boot path can leave it armed, and DRAM init plus a
// several-hundred-kilobyte SD load is exactly the kind of work that can exceed
// the 0.5 s default interval, so the SPL checks the state before it starts.
static int wdt_armed;

void spl_wdt_guard(void) {
  // Open the clock gate and de-assert the reset of the register file the three
  // watchdog registers live in, BEFORE the first read.
  //
  // WDOG_CTRL/CFG/MODE are offsets 0x00b0/0x00b4/0x00b8 of the module whose
  // base the manual's 3.6.5 register list gives as "Timer 0x03009000" - the
  // same register file as TMR0/TMR1, i.e. the HSTIMER block. HSTIMER_BGR_REG
  // (manual 3.3.5.65, CCU + 0x73c) gates and resets it, and its Default Value
  // is 0x0000_0000 = HSTIMER_GATING bit0 "0: Mask" and HSTIMER_RST bit16
  // "0: Assert". The BROM leaves that register at its reset value, and reading
  // a gated / held-in-reset Allwinner block stalls the AHB - so the read of
  // WDOG_MODE_REG below, the SPL's FIRST access to this block, is enough to
  // stop the boot with no further output at all.
  //
  // No known-good chain proves the read is safe: u-boot compiles
  // mach-sunxi/timer.c only for a non-ARM64 CPU ("ifndef CONFIG_ARM64" in
  // arch/arm/mach-sunxi/Makefile) and its sun50i-h616 SPL is an ARM64 build
  // that uses the architected timer, so it never touches 0x03009000; mainline
  // has no H616 timer node at all and its sunxi_wdt only writes the block,
  // which is driven by the gate/reset pair this SoC's clock driver names
  // (linux-6.1.55/drivers/clk/sunxi-ng/ccu-sun50i-h616.c: bus_hstimer_clk at
  // 0x73c BIT(0), RST_BUS_HSTIMER at 0x73c BIT(16)). Opening both is a no-op
  // when an earlier stage already did it. Accessors, not an lvalue: see the
  // UART_BGR_REG site above (h616_spl_ccu.h, address spelling).
  wr32(HSTIMER_BGR_REG, rd32(HSTIMER_BGR_REG) | BIT(16) | BIT(0));
  udelay(1); // let the block come out of reset before its registers are read

  if ((rd32(WDOG_MODE_REG) & WDOG_MODE_EN) == 0)
    return;

  // The mainline way out: linux-6.1.55/drivers/watchdog/sunxi_wdt.c's
  // sunxi_wdt_stop() is writel(0, mode) (sun6i_wdt_reg, wdt_key_val = 0) and
  // sunxi_wdt_probe() calls it on every H616 board, whose DTS node is
  // status = "okay".
  wr32(WDOG_MODE_REG, 0);
  if ((rd32(WDOG_MODE_REG) & WDOG_MODE_EN) == 0) {
    spl_puts("wdt: was armed, disabled\r\n");
    return;
  }

  // The documented R/W1S case: the interval and the enable bit are the only
  // writable bits of MODE (7:4 and 0), so take the longest interval (16 s)
  // and feed the counter for the rest of the boot. A reset is not an option
  // here: the SPL is the thing that has to bring the board up.
  wr32(WDOG_CFG_REG, WDOG_CFG_TO_WHOLE_SYSTEM);
  wr32(WDOG_MODE_REG, WDOG_MODE_INTV(WDOG_INTV_16S) | WDOG_MODE_EN);
  wr32(WDOG_CTRL_REG, WDOG_CTRL_KEY | WDOG_CTRL_RESTART);
  wdt_armed = 1;
  spl_puts("wdt: armed and not clearable, feeding (16s interval)\r\n");
}

// WDOG_CTRL_REG: bits 12:1 must hold 0xA57, bit0 restarts the counter
// (manual 3.6.6.11, and the same write in manual 3.6.4.3, in u-boot's
// WDT_CTRL_KEY | WDT_CTRL_RESTART and in Linux's WDT_CTRL_RELOAD).
void spl_wdt_feed(void) {
  if (wdt_armed)
    wr32(WDOG_CTRL_REG, WDOG_CTRL_KEY | WDOG_CTRL_RESTART);
}

// The BROM's FEL loop never feeds the watchdog, so a stage that hands the
// board to it has to know when an alive watchdog will reset the board.
int spl_wdt_is_armed(void) { return wdt_armed; }

#endif // AWBM_PLATFORM_h616

