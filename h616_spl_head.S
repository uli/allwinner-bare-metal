// The head and the entry code of the H616 SD-card SPL.
//
// The vendor BROM (AArch32 at EL3) loads the first
// 32 KiB of SD-card sector AWBM_BOARD_SPL_SD_SECTOR into SRAM A1 at
// AWBM_BOARD_SPL_LOAD_ADDR, checks the head it finds there - the 8 magic bytes
// at 0x04 (BOOT0_MAGIC "eGON.BT0", NOT the first 8 bytes: 0x00..0x03 is the
// branch) and the check_sum - and jumps to the image's first instruction,
// which therefore has to be a branch over the head
// (u-boot/include/sunxi_image.h, u-boot/board/sunxi/README.sunxi64).
// A head that fails either check makes the BROM leave the SD slot and try the
// next boot device (MMC2, SPI NOR, then the USB FEL loop, README.sunxi64
// lines 111-123), i.e. a board that prints nothing at all - the build has to
// guarantee the head, and mksunxihead.py's verify() is where it does.
//
// This file is assembled by the spl_cc rule (so the C preprocessor runs), is
// linked first by linker_h616_spl.ld at AWBM_BOARD_SPL_LOAD_ADDR, and ends up
// at the very start of the .bin, where the head layout requires it.
// mksunxihead.py fills in the head's branch, length, signature and check_sum
// of the finished image (the "spl_head" rule of configure.sh).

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
  // SPL_SIGNATURE, SPL_DRAM_HEADER_VERSION; mksunxihead.py writes the same 4
  // bytes). The vendor head has the public head size here, which is < 2^16,
  // so the signature cannot collide with it.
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
  // 0x28 boot_media: written by the BROM (which device it booted from).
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
  ldr sp, =AWBM_BOARD_SPL_STACK_TOP

  // Zero .bss. The section is NOLOAD, so the image the BROM loads carries no
  // data for it and SRAM A1 contains the BROM's own leftovers - every static
  // of the SPL starts indeterminate. This is the CLEAR_BSS macro of u-boot's
  // SPL (arch/arm/lib/crt0.S), repeated here because the SPL links neither
  // crt0 nor the framework's init_bss(). It has to be the first thing after
  // the stack: the watchdog "armed" flag of h616_spl_sys.c is a static the SPL
  // reads before it writes.
  ldr r0, =__bss_start   // linker_h616_spl.ld
  ldr r1, =__bss_end
  mov r2, #0
2: cmp r0, r1
  strlo r2, [r0]
  addlo r0, r0, #4
  blo 2b

  // Install the SPL's exception vectors (see the table below): the vector base
  // of a core out of reset is 0, and on H616 0x0 is the read-only BROM, so an
  // exception in the SPL would otherwise execute BROM code with no diagnostic.
  ldr r0, =spl_vectors
  mcr p15, 0, r0, c12, c0, 0 // VBAR_EL3, the AArch32 encoding boot.S uses
  isb

  bl spl_main
  // spl_main() and spl_enter_el1_svc() never return; if the stack, the link
  // or the load went wrong, this is the visible end of the boot.
1: b 1b
  .ltorg

// ---------------------------------------------------------------------------
// Exception vectors for the whole SPL, and VBAR.
//
// Without a VBAR of its own, an exception taken in the SPL would vector to 0x0,
// the read-only BROM: a data abort, an undefined instruction or a prefetch abort
// in the first stage is then indistinguishable from a hung board, which is
// exactly what a bring-up must not have to guess about (the SPL touches
// register files whose gates the BROM leaves closed - the Timer block's
// HSTIMER_BGR_REG resets to 0 = masked + held in reset, manual 3.3.5.65 - and
// a clock source that has to lock). With a table of its own the SPL names the
// exception and prints the ELR it came from, and then parks.
//
// Exceptions taken at AArch32 EL3 are taken at EL3 (the same mode, so SP
// stays the SRAM A1 stack of _start and no mode stack is needed), and the
// faulting PC is in ELR_EL3, which is what the report prints. ELR_EL3 is a
// 64-bit special-purpose register (DDI 0487 C5.2.7), so from AArch32 it is
// reached with MRRC/MCRR at op1 = 6, CRm = c13 (Rt = bits[31:0], Rt2 = the
// RES0 high half): the 32-bit encoding "MRC/MCR p15, 6, Rt, c13, c0, 1" is
// undefined and, taken inside the report, turns one fault into an endless
// "undefined instruction" flood. SPSR_EL3 by contrast is a 32-bit banked
// register (the Monitor mode SPSR) and does have a 32-bit accessor,
// MRC/MCR p15, 6, Rt, c4, c2, 0.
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

// Prints "<message>, ELR 0x<...> SPSR 0x<...>" and parks the core. With the
// console knob of the board file off, spl_puts()/spl_puthex() are not linked
// at all, so the report is compiled away and only the park stays.
spl_exc_report:
#if AWBM_BOARD_SPL_DEBUG
  bl spl_puts
  ldr r0, =5f
  bl spl_puts
  mrrc p15, 6, r0, r1, c13 // ELR_EL3 (64-bit): r0 = bits[31:0] = the faulting PC
  bl spl_puthex
  ldr r0, =6f
  bl spl_puts
  mrc p15, 6, r0, c4, c2, 0 // SPSR_EL3: the SPSR the exception left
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
5:  .asciz ", ELR 0x"
6:  .asciz " SPSR 0x"
7:  .asciz "\r\n"
  // The pool of the ldr = above. It sits behind the endless park loop, so no
  // control flow can run into the words.
  .ltorg

// ---------------------------------------------------------------------------
// void spl_enter_el1_svc(uint32_t entry) - the hand-off of the whole SPL:
// leave EL3 for good and enter the application at AArch32 EL1 in Supervisor
// mode, MMU and caches off, which is the state the application's boot.S
// _reset is written for. aarch64_shim.S performs the same hand-off from
// AArch64 on the U-Boot path: the same three system registers, the same
// values, read through the AArch32 encodings here.
// ---------------------------------------------------------------------------
  .align 2
  .global spl_enter_el1_svc
  .type spl_enter_el1_svc, %function
spl_enter_el1_svc:
  // ICC_SRE_EL3 = SRE(0) | DFB(1) | DIB(2) | Enable(3) | RES1(5:4) = 0x3f.
  // Enable is bit 3, not bit 4 (boot.S documents the three in-tree sources
  // for this layout); with Enable clear every AArch32 ICC_* system register
  // access at EL1 is an Undefined Instruction.
  mov r1, #0x3f
  mcr p15, 6, r1, c12, c12, 5 // ICC_SRE_EL3
  isb

  // SCR_EL3 = NS (bit0, the framework is the Non-secure world) | RES1 (bit6);
  // RW (bit10) stays 0, so the lower exception level runs AArch32, and HCE
  // (bit8) / SMD (bit7) stay 0: no Hyp mode, the configuration the framework
  // is built for (the H3 has no EL3 at all).
  mov r1, #0x41
  mcr p15, 0, r1, c1, c1, 0 // SCR_EL3
  isb

  mov r1, #0x1d3 // SPSR: EL1h (mode SVC, M[4] set), IRQ and FIQ masked
  mcr p15, 6, r1, c4, c2, 0 // SPSR_EL3
  // ELR_EL3 is 64-bit, so MCRR writes it: Rt = bits[31:0] = entry, Rt2 = the
  // RES0 high half. The 32-bit "MCR p15, 6, Rt, c13, c0, 1" encoding is
  // undefined and would take an exception on the instruction right before the
  // hand-off, which is the last thing the SPL does.
  mov r2, #0
  mcrr p15, 6, r0, r2, c13 // ELR_EL3 = entry
  isb
  eret
  .size spl_enter_el1_svc, . - spl_enter_el1_svc

#endif // AWBM_PLATFORM_h616

