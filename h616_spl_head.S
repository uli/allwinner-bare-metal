// SPDX-License-Identifier: GPL-2.0+
/*
 * The head and the entry code of the H616 SD-card SPL.
 *
 * The eGON head layout is struct boot_file_head of u-boot's
 * include/sunxi_image.h; the FEL-state stash of _start and spl_return_to_fel()
 * follow u-boot's arch/arm/cpu/armv7/sunxi/fel_utils.S. The exception vectors
 * and their report are original.
 *
 * (C) Copyright 2015      Google, Inc   (fel_utils.S)
 * (C) Copyright 2007-2011 Allwinner Technology Co., Ltd. (Tom Cubie)
 * (C) Copyright 2026      Ulrich Hecht
 */

// The head and the entry code of the H616 SD-card SPL.
//
// The vendor BROM (AArch32 at EL3) loads the first
// 32 KiB of SD-card sector AWBM_BOARD_SPL_SD_SECTOR into SRAM A1 at
// AWBM_BOARD_SPL_LOAD_ADDR, checks the head it finds there - the 8 magic bytes
// at 0x04 (BOOT0_MAGIC "eGON.BT0", NOT the first 8 bytes: 0x00..0x03 is the
// branch) and the check_sum - and jumps to the image's first instruction,
// which therefore has to be a branch over the head
// (u-boot/include/sunxi_image.h, u-boot/board/sunxi/README.sunxi64).
// A head that fails either check makes the BROM go on to the next boot device
// (MMC2, SPI NOR, then the USB FEL loop), i.e. a board that prints nothing.
//
// This file is assembled by the spl_cc rule (so the C preprocessor runs), is
// linked first by linker_h616_spl.ld at AWBM_BOARD_SPL_LOAD_ADDR, and ends up
// at the very start of the .bin, where the head layout requires it.
// mksunxihead.py fills in the head's branch, length, signature and check_sum
// of the finished image.

#include "board.h" // AWBM_BOARD_SPL_* and the console UART knobs

#ifdef AWBM_PLATFORM_h616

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
  // with this field replaced by the BROM stamp value 0x5f0a6c39 while summing
  // (u-boot/tools/mksunxiboot.c: gen_check_sum()). Filled by mksunxihead.py.
  .word 0
  // 0x10 length: image size in bytes, rounded up to the block size of the boot
  // device (0x2000 in u-boot/tools/mksunxiboot.c). Filled by the tool.
  .word 0
  // 0x14 pub_head_size, overlaid by the "sunxi" SPL signature: "SPL" + the
  // header version SPL_VERSION(0,3) = 3 (u-boot/include/sunxi_image.h:
  // SPL_SIGNATURE, SPL_DRAM_HEADER_VERSION).
  .ascii "SPL"
  .byte 3
  // 0x18 fel_script_address: uEnv/script address, written by sunxi-fel (the
  // vendor head has "dtbaddr" here). Not used by the BROM.
  .word 0
  // 0x1c fel_uEnv_length, written by sunxi-fel. Not used by the BROM.
  .word 0
  // 0x20 dt_name_offset: offset of the default DT name in the string pool,
  // set by mksunxiboot. Not used by the BROM, and we have no DT.
  .word 0
  // 0x24 dram_size, in MiB, the value the vendor tools and the SPL publish;
  // this SPL detects the real size itself (board file section 7b).
  .word AWBM_BOARD_SPL_DRAM_SIZE_MIB
  // 0x28 boot_media: written by the BROM with the device it booted from
  // (0 = the SD slot, 2 = the eMMC, bit 4 = the high SPL offset).
  .word 0
  // 0x2c string_pool[13]: the "may be used for storing text strings" area.
  .word 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

  .if (. - spl_head) != AWBM_BOARD_SPL_HEAD_SIZE
  .error "the eGON head is not AWBM_BOARD_SPL_HEAD_SIZE bytes"
  .endif

// ---------------------------------------------------------------------------
// Entry. The core is at EL3 in AArch32 (EL3's mode field is encoded as SVC),
// the MMU and caches are off, and the BROM has set no stack: use the top of
// SRAM A1 (AWBM_BOARD_SPL_STACK_TOP, board file section 7b), above the image.
// ---------------------------------------------------------------------------
  .align 2
  .global _start
_start:
  mov r5, sp
  mov r6, lr
  mrs r7, cpsr
  mrc p15, 0, r8, c1, c0, 0 // SCTLR_EL3
  mrc p15, 0, r9, c12, c0, 0 // VBAR_EL3

  ldr sp, =AWBM_BOARD_SPL_STACK_TOP

  // Zero .bss. The section is NOLOAD, so the image the BROM loads carries no
  // data for it and SRAM A1 holds the BROM's own leftovers - every static of
  // the SPL starts indeterminate. This is the CLEAR_BSS macro of u-boot's SPL
  // (arch/arm/lib/crt0.S): the SPL links neither crt0 nor init_bss(), and the
  // flags of h616_spl_sys.c are read before they are written.
  ldr r0, =__bss_start   // linker_h616_spl.ld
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

  // Install the SPL's exception vectors (see the table below): the vector base
  // of a core out of reset is 0, and on H616 0x0 is the read-only BROM, so an
  // exception in the SPL would otherwise execute BROM code with no diagnostic.
  ldr r0, =spl_vectors
  mcr p15, 0, r0, c12, c0, 0 // VBAR_EL3, the AArch32 encoding boot.S uses
  isb

  bl spl_main
  // spl_main() and spl_enter_el3() never return; if the stack, the link
  // or the load went wrong, this is the visible end of the boot.
1: b 1b
  .ltorg

// ---------------------------------------------------------------------------
// Exception vectors for the whole SPL, and VBAR.
//
// Without a VBAR of its own, an exception taken in the SPL vectors to 0x0,
// the read-only BROM, so a data abort, an undefined instruction or a prefetch
// abort in the first stage is indistinguishable from a hung board. With a
// table of its own the SPL names the exception, prints the PC it came from,
// and parks.
//
// Exceptions taken at AArch32 EL3 are taken in Monitor mode, the mode _start
// runs in, so SP stays the SRAM A1 stack and no mode stack is needed. AArch32
// has no accessor for ELR_EL3 - ELR_hyp (S3_2_C13_C0_1) is the only ELR of
// the AArch32 index, ELR_EL3 has only the 64-bit MRS/MSR encodings
// (DDI 0487 C5.2.7) - so the faulting address comes from R14 of the mode:
// "the register holding the preferred exception return address is ELR_hyp in
// Hyp mode; LR when executing in a mode other than Hyp/User/System"
// (DDI 0487 F5.1.52 / G1.15.1.1). For an undefined instruction R14 is the
// faulting instruction + 4. The SPSR is read with "MRS Rt, SPSR": in AArch32
// the SPSR is a core register, not a CP15 one (DDI 0487 G8.2.128).
// ---------------------------------------------------------------------------
  .align 5 // VBAR implements bits [31:5] (boot.S: the same requirement)
  .global spl_vectors
spl_vectors:
  b .                     // 0x00 reset: never taken, the BROM enters at _start
  b spl_exc_undef         // 0x04 undefined instruction
  b spl_exc_pabort        // 0x08 prefetch abort
  b spl_exc_other         // 0x0c SVC: the SPL contains no SWI instruction
  b spl_exc_dabort        // 0x10 data abort
  b spl_exc_other         // 0x14 not used
  b spl_exc_other         // 0x18 IRQ: masked at EL3 (CPSR.I), so a stray is a bug
  b spl_exc_other         // 0x1c FIQ: masked in the same way

  .align 2
spl_exc_undef:
  ldr r0, =1f
  b spl_exc_report
spl_exc_pabort:
  ldr r0, =2f
  b spl_exc_report
spl_exc_dabort:
  ldr r0, =3f
  b spl_exc_report
spl_exc_other:
  ldr r0, =4f
  // Fall through.

// Prints "<message>, PC 0x<...> SPSR 0x<...>" and parks the core. With the
// console knob of the board file off, spl_puts()/spl_puthex() are not linked
// at all, so the report is compiled away and only the park stays.
spl_exc_report:
#if AWBM_BOARD_SPL_DEBUG
  // The faulting PC is captured first, into r5: it is R14 of the taken mode
  // (Monitor = EL3, see the block comment above), and the C printers
  // spl_puts()/spl_puthex() (h616_spl_sys.c) preserve r5, so the value
  // survives every bl below. The spl_exc_* stubs arrive by branch, not by bl.
  mov r5, r14
  bl spl_puts
  ldr r0, =5f
  bl spl_puts
  mov r0, r5
  bl spl_puthex
  ldr r0, =6f
  bl spl_puts
  mrs r0, spsr // the SPSR of this mode (Monitor = EL3): what the fault left
  bl spl_puthex
  ldr r0, =7f
  bl spl_puts
#endif
  // Park, like spl_fatal() does. If an earlier stage armed the watchdog and
  // spl_wdt_guard() gave it the 16s interval, feeding stops here and the board
  // resets - the sane end for a first stage that cannot make progress.
  .global spl_exc_park
spl_exc_park:
  wfi
  b spl_exc_park

1:  .asciz "\r\nSPL: exception: undefined instruction"
2:  .asciz "\r\nSPL: exception: prefetch abort"
3:  .asciz "\r\nSPL: exception: data abort"
4:  .asciz "\r\nSPL: exception: unexpected SVC/IRQ/FIQ"
5:  .asciz ", PC 0x"
6:  .asciz " SPSR 0x"
7:  .asciz "\r\n"
  // The pool of the ldr = above. It sits behind the endless park loop, so no
  // control flow can run into the words.
  .ltorg

// ---------------------------------------------------------------------------
// void spl_enter_el3(uint32_t entry) - start the application where the BROM
// left the core: AArch32 EL3, Supervisor mode (0x13, the mode field the
// AArch32 EL3 of the Allwinner boot stages runs in), MMU and caches off.
//
// The EL3 -> Non-secure EL1 hand-off is the application's own, boot.S's
// el3_handover_to_el1 macro, and that has to be unconditional: the USB FEL
// load of the README jumps from the BROM into _reset with no SPL running, and
// 0x13 is also the mode of the EL1 hand-off target, so a mode test cannot tell
// the two entries apart. The NSACR cp10/cp11, GICD_IGROUPR and GICC_PMR
// writes that a Non-secure application cannot do for itself are inside that
// macro, so the SPL has nothing to program for the hand-off.
//
// SP stays the SRAM A1 stack of _start and R14 the SPL's; boot.S loads its own
// before it uses them.
// ---------------------------------------------------------------------------
  .align 2
  .global spl_enter_el3
  .type spl_enter_el3, %function
spl_enter_el3:
  bx r0                 // entry, ARM state, at AArch32 EL3
  .size spl_enter_el3, . - spl_enter_el3

// void spl_return_to_fel(void) - hand the board back to the BROM: the way out
// of a SPL loaded over USB and of a SPL that could not load the application.
  .align 2
  .global spl_return_to_fel
  .type spl_return_to_fel, %function
spl_return_to_fel:
  ldr r0, =spl_fel_state
  ldr r1, [r0, #0] // sp
  cmp r1, #0
  beq spl_exc_park // _start never filled the stash: nothing to return to
  ldr r2, [r0, #4] // lr
  ldr r3, [r0, #8] // cpsr
  ldr r4, [r0, #12] // sctlr
  ldr r5, [r0, #16] // vbar
  mcr p15, 0, r5, c12, c0, 0 // VBAR_EL3
  mcr p15, 0, r4, c1, c0, 0 // SCTLR_EL3
  isb
  mov sp, r1
  mov lr, r2
  msr cpsr, r3 // the BROM's mode and its IRQ / FIQ mask bits
  bx lr
  .ltorg
  .size spl_return_to_fel, . - spl_return_to_fel

// The stash of _start, in .bss (it has to exist before DRAM does). The field
// order is struct spl_fel_state of h616_spl.h, and SP == 0 = never filled.
  .bss
  .align 2
  .global spl_fel_state
  .type spl_fel_state, %object
spl_fel_state:
  .space 20
  .size spl_fel_state, . - spl_fel_state

#endif // AWBM_PLATFORM_h616


