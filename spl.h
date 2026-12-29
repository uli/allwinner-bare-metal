// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Ulrich Hecht

#ifndef __SPL_H__
#define __SPL_H__

// Support functions and constraints shared by the Allwinner first stage
// loaders (SPL): the H616 one (h616_spl.c / h616_spl_sys.c / h616_spl_head.S)
// and the H3 one (h3_spl.c / h3_spl_sys.c / h3_spl_head.S). The platform code
// that differs - the clock tree, the DRAM controller, the console's clock
// gate, the hand-over to the application - stays in the per-platform files;
// everything below is the same on both SoCs.
//
// The SPL runs straight out of the vendor BROM in AArch32, with
//
//  - no C library: it links -nostdlib and no libgcc, so it must not reference
//    *any* compiler runtime helper (no 64-bit division by a variable, no
//    unaligned 64-bit shift by a variable, no __aeabi_* call),
//  - DRAM not yet initialized (only the SRAM the BROM loaded the image into
//    and the MMIO region are usable; the SPL's .bss lives in that SRAM),
//  - the core at the 24 MHz oscillator (the BROM leaves the clock tree in its
//    reset state; the platform's setup_clocks() raises it),
//  - MMU and caches off.
//
// The H616 SPL runs at AArch32 EL3 (h616_spl.h documents the details); the H3
// SPL runs in Secure Supervisor mode (AArch32 PL1), the state the H3 BROM
// leaves the core in and the state the H3 application is entered at.

#if defined(AWBM_PLATFORM_h3) || defined(AWBM_PLATFORM_h616)

#include <stdint.h>

// Volatile 32-bit MMIO access. The cast accepts both a numeric address (the
// plain-address macros of the *_spl_ccu.h headers) and a pointer into a
// register struct, which is what the u-boot ports of the DRAM drivers pass.

#define rd32(addr) (*(volatile uint32_t*)(addr))
#define wr32(addr, val) ((*(volatile uint32_t*)(addr)) = (uint32_t)(val))

#include "board.h" // AWBM_BOARD_SPL_DEBUG and the AWBM_BOARD_UART_* knobs

// ---- Debug console (knob: AWBM_BOARD_SPL_DEBUG, board file section 7b) ----
//
// UART0. spl_uart_init() (per platform: the console's clock gate differs)
// opens the module clock, muxes the AWBM_BOARD_UART_TX/RX pins and programs
// AWBM_BOARD_UART_DIVISOR. The BROM leaves the console pins in their reset
// state, so a SPL that prints has to set them up itself. The Sunxi UART IP is
// identical on both SoCs (THR at +0x000, LSR bit5 THRE at +0x14), and the
// console runs off the 24 MHz oscillator on both, so one divisor serves the
// SPL and the application.
//
// With the knob 0 the print functions are inline no-ops here, so the argument
// building at their call sites compiles away too.

#define SPL_UART_THR       (AWBM_BOARD_UART_BASE_ADDR + 0x0000)
#define SPL_UART_LSR       (AWBM_BOARD_UART_BASE_ADDR + 0x0014)
#define SPL_UART_LSR_THRE  (1u << 5)
// Divisor latch / line control / FIFO control, behind DLAB (LCR bit7).
#define SPL_UART_DLL       (AWBM_BOARD_UART_BASE_ADDR + 0x0000)
#define SPL_UART_FCR       (AWBM_BOARD_UART_BASE_ADDR + 0x0008)
#define SPL_UART_LCR       (AWBM_BOARD_UART_BASE_ADDR + 0x000c)

// A dead console (no clock, wrong pins, wrong base) must never hang a boot:
// every wait is bounded and drops the byte. The bound is far above the ~87 us
// a 115200 baud byte takes.
#define SPL_UART_WAIT 0x00100000u

void spl_uart_init(void);
#if AWBM_BOARD_SPL_DEBUG
void spl_putc(char c);
void spl_puts(const char* s);
void spl_putdec(uint32_t value);
void spl_puthex(uint32_t value);
#else
static inline void spl_putc(char c) { (void)c; }
static inline void spl_puts(const char* s) { (void)s; }
static inline void spl_putdec(uint32_t value) { (void)value; }
static inline void spl_puthex(uint32_t value) { (void)value; }
#endif

// Print "fatal error in <where> (<reason>)" and stop; never returns.
void spl_fatal(const char* where, uint32_t reason)
  __attribute__((noreturn));

// ---- Replacement for the C library pieces the SPL uses (spl_support.c) ----

void* spl_memcpy(void* dest, const void* src, uint32_t size);
void* spl_memset(void* dest, uint8_t value, uint32_t size);

// udelay() - busy loop at whatever clock the SPL is on; every user is a reset
// or power-up settling time, where "much longer than specified" is harmless.
void udelay(uint32_t d);

// The SPL links fatfs/mmc_sunxi.c, whose mmc_disk_read() starts with
// disk_status(); the SPL provides it in spl_support.c (the application gets
// that symbol from fs.c), because its prototype needs fatfs's BYTE/DSTATUS.

// ---- Hand the board back to the BROM, and the FEL-state stash ----
//
// _start of the platform's head records the core state the BROM entered with,
// in the same fields u-boot's 32-bit SPL keeps (arch/arm/mach-sunxi/board.c
// struct fel_stash): sp = 0 says the stash was never filled. spl_return_to_fel()
// restores it and branches back into the BROM's boot scan, which ends in its
// USB FEL loop: the way out of a SPL that sunxi-fel loaded over USB and of a
// SPL that could not load the application image.

struct spl_fel_state {
  uint32_t sp;
  uint32_t lr; // the BROM's boot-device scan, which ends in the FEL loop
  uint32_t cpsr;
  uint32_t sctlr;
  uint32_t vbar;
};
extern struct spl_fel_state spl_fel_state;

void spl_return_to_fel(void) __attribute__((noreturn));

// The head of the SPL image, the first AWBM_BOARD_SPL_HEAD_SIZE bytes in SRAM
// (the platform's *_spl_head.S). The BROM compares its 8 magic bytes with
// "eGON.BT0" before it executes the image, and the fel tool rewrites them when
// it loads an SPL over USB, so a magic that is not "eGON.BT0" says the BROM
// did not call this (it came in over USB). A BROM boot also leaves its
// boot_media stamp in the head: the device it loaded the image from.
extern const char spl_head[];

#if defined(AWBM_PLATFORM_h616)
// Start the application at the AArch32 EL3 the BROM left the core in (the
// H616 application's boot.S does the EL3 -> Non-secure EL1 hand-off).
void spl_enter_el3(uint32_t entry) __attribute__((noreturn));

// ---- Watchdog guard (H616 only; see h616_spl.h) ----
void spl_wdt_guard(void);
void spl_wdt_feed(void);
int spl_wdt_is_armed(void);
#endif

#if defined(AWBM_PLATFORM_h3)
// Start the application in the Secure Supervisor mode the H3 BROM left the
// core in. The H3 application's boot.S _reset runs there directly (no EL3
// hand-off on the H3).
void spl_enter_app(uint32_t entry) __attribute__((noreturn));
#endif

#endif // AWBM_PLATFORM_h3 || AWBM_PLATFORM_h616

#endif // __SPL_H__
