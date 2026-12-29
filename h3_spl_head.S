// SPDX-License-Identifier: GPL-2.0+
/*
 * The head and the entry code of the H3 SD-card SPL.
 *
 * The eGON head layout is struct boot_file_head of u-boot's
 * include/sunxi_image.h; the FEL-state stash of _start and spl_return_to_fel()
 * follow u-boot's arch/arm/cpu/armv7/sunxi/fel_utils.S.
 *
 * (C) Copyright 2015      Google, Inc   (fel_utils.S)
 * (C) Copyright 2007-2011 Allwinner Technology Co., Ltd. (Tom Cubie)
 * (C) Copyright 2026      Ulrich Hecht
 */

// The head and the entry code of the H3 SD-card SPL.
//
// The vendor BROM (AArch32, Secure Supervisor mode) loads the first 32 KiB of
// SD-card sector AWBM_BOARD_SPL_SD_SECTOR into SRAM A1 at
// AWBM_BOARD_SPL_LOAD_ADDR, checks the head it finds there - the 8 magic bytes
// at 0x04 (BOOT0_MAGIC "eGON.BT0", NOT the first 8 bytes: 0x00..0x03 is the
// branch) and the check_sum - and jumps to the image's first instruction,
// which therefore has to be a branch over the head
// (u-boot/include/sunxi_image.h, u-boot/board/sunxi/README.sunxi64). A head
// that fails either check makes the BROM go on to the next boot device (then
// the USB FEL loop), i.e. a board that prints nothing.
//
// This file is assembled by the spl_cc rule (so the C preprocessor runs), is
// linked first by linker_h3_spl.ld at AWBM_BOARD_SPL_LOAD_ADDR, and ends up at
// the very start of the .bin, where the head layout requires it.
// mksunxihead.py fills in the head's branch, length, signature and check_sum
// of the finished image.
//
// The H3 SPL runs in Secure Supervisor mode (AArch32 PL1), the state the H3
// BROM leaves the core in and the state the H3 application is entered at; there
// is no EL3 hand-off on the H3 (boot.S's el3_handover_to_el1 is H616-only).

#include "board.h" // AWBM_BOARD_SPL_* and the console UART knobs

#ifdef AWBM_PLATFORM_h3

  .text
  .arm
  .align 2

// ---------------------------------------------------------------------------
// The vendor head: struct boot_file_head of u-boot/include/sunxi_image.h,
// 96 bytes = AWBM_BOARD_SPL_HEAD_SIZE. Every field of it is emitted, so the
// size is checked below and the head cannot drift.
// ---------------------------------------------------------------------------
  .global spl_head
spl_head:
  // 0x00 b_instruction: the branch the BROM requires at vector offset 0x0,
  // "b ." + 22 words, i.e. over this head and into _start. mksunxihead.py
  // recomputes it (with check_sum, length and the signature) from the final
  // image size; the value here makes a hand-assembled image branch too.
  .word 0xea000000 | (AWBM_BOARD_SPL_HEAD_SIZE / 4 - 2)
  // 0x04 magic[8] = BOOT0_MAGIC "eGON.BT0" (u-boot/tools/mksunxiboot.c copies
  // all 8 bytes; the BROM compares the 8 bytes with memcmp)
  .ascii "eGON"
  .ascii ".BT0"
  // 0x0c check_sum: the sum of the 32-bit words of the whole padded image,
  // with this field replaced by the BROM stamp value 0x5f0a6c39 while summing.
  // Filled by mksunxihead.py.
  .word 0
  // 0x10 length: image size in bytes, rounded up to the block size of the boot
  // device (0x2000). Filled by the tool.
  .word 0
  // 0x14 pub_head_size, overlaid by the "sunxi" SPL signature: "SPL" + the
  // header version SPL_VERSION(0,3) = 3.
  .ascii "SPL"
  .byte 3
  // 0x18 fel_script_address, 0x1c fel_uEnv_length: written by sunxi-fel.
  .word 0
  .word 0
  // 0x20 dt_name_offset: not used by the BROM, and we have no DT.
  .word 0
  // 0x24 dram_size, in MiB; this SPL detects the real size itself.
  .word AWBM_BOARD_SPL_DRAM_SIZE_MIB
  // 0x28 boot_media: written by the BROM with the device it booted from
  // (0 = the SD slot, 2 = the eMMC, bit 4 = the high SPL offset).
  .word 0
  // 0x2c string_pool[13].
  .word 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

  .if (. - spl_head) != AWBM_BOARD_SPL_HEAD_SIZE
  .error "the eGON head is not AWBM_BOARD_SPL_HEAD_SIZE bytes"
  .endif

// ---------------------------------------------------------------------------
// Entry. The core is in Secure Supervisor mode in AArch32, the MMU and caches
// are off, and the BROM has set no stack: use the top of SRAM A1
// (AWBM_BOARD_SPL_STACK_TOP, board file section 7b), above the image.
// ---------------------------------------------------------------------------
  .align 2
  .global _start
_start:
  mov r5, sp
  mov r6, lr
  mrs r7, cpsr
  mrc p15, 0, r8, c1, c0, 0   // SCTLR
  mrc p15, 0, r9, c12, c0, 0  // VBAR

  ldr sp, =AWBM_BOARD_SPL_STACK_TOP

  // Zero .bss. The section is NOLOAD, so the image the BROM loads carries no
  // data for it and SRAM A1 holds the BROM's own leftovers - every static of
  // the SPL starts indeterminate. (The CLEAR_BSS macro of u-boot's SPL,
  // arch/arm/lib/crt0.S.)
  ldr r0, =__bss_start   // linker_h3_spl.ld
  ldr r1, =__bss_end
  mov r2, #0
2: cmp r0, r1
  strlo r2, [r0]
  addlo r0, r0, #4
  blo 2b

  ldr r0, =spl_fel_state
  str r5, [r0, #0]  // sp
  str r6, [r0, #4]  // lr
  str r7, [r0, #8]  // cpsr
  str r8, [r0, #12] // sctlr
  str r9, [r0, #16] // vbar

  // The H3 BROM comes out of reset with the BROM at 0xffff0000, i.e.
  // SCTLR.V = 1 (exceptions hivecs to 0xffff0000). The application sets
  // VBAR = _ivt itself but never clears V (boot.S), so its vectors only take
  // effect with V = 0; point VBAR at 0 and clear V here, for the SPL and the
  // application alike. The H3 SPL carries no exception vectors of its own (an
  // exception taken in a banked mode would need a per-mode stack); spl_fatal()
  // is the diagnostic instead.
  mov r0, #0
  mcr p15, 0, r0, c12, c0, 0  // VBAR = 0
  mov r0, #1
  lsl r0, r0, #13             // SCTLR.V
  bic r8, r8, r0              // r8 still holds the SCTLR read above
  mcr p15, 0, r8, c1, c0, 0
  isb

  bl spl_main
  // spl_main() and spl_enter_app() never return; if the stack, the link or the
  // load went wrong, this is the visible end of the boot.
1: b 1b
  .ltorg

// ---------------------------------------------------------------------------
// void spl_enter_app(uint32_t entry) - start the application where the BROM
// left the core: AArch32 Secure Supervisor mode, MMU and caches off. The H3
// application's boot.S _reset runs there directly (no EL3 hand-off on the H3).
//
// SP stays the SRAM A1 stack of _start and R14 the SPL's; boot.S loads its own
// before it uses them. SCTLR.V is 0 and VBAR 0 from _start, so the boot.S
// VBAR = _ivt takes effect.
// ---------------------------------------------------------------------------
  .align 2
  .global spl_enter_app
  .type spl_enter_app, %function
spl_enter_app:
  bx r0                 // entry, ARM state, in Secure SVC mode
  .size spl_enter_app, . - spl_enter_app

// void spl_return_to_fel(void) - hand the board back to the BROM: the way out
// of a SPL loaded over USB and of a SPL that could not load the application.
  .align 2
  .global spl_return_to_fel
  .type spl_return_to_fel, %function
spl_return_to_fel:
  ldr r0, =spl_fel_state
  ldr r1, [r0, #0] // sp
  cmp r1, #0
  beq 1f             // _start never filled the stash: nothing to return to
  ldr r2, [r0, #4] // lr
  ldr r3, [r0, #8] // cpsr
  ldr r4, [r0, #12] // sctlr
  ldr r5, [r0, #16] // vbar
  mcr p15, 0, r5, c12, c0, 0 // VBAR
  mcr p15, 0, r4, c1, c0, 0  // SCTLR
  isb
  mov sp, r1
  mov lr, r2
  msr cpsr, r3 // the BROM's mode and its IRQ / FIQ mask bits
  bx lr
1: wfi
  b 1b
  .ltorg
  .size spl_return_to_fel, . - spl_return_to_fel

// The stash of _start, in .bss (it has to exist before DRAM does). The field
// order is struct spl_fel_state of spl.h, and SP == 0 = never filled.
  .bss
  .align 2
  .global spl_fel_state
  .type spl_fel_state, %object
spl_fel_state:
  .space 20
  .size spl_fel_state, . - spl_fel_state

#endif // AWBM_PLATFORM_h3
