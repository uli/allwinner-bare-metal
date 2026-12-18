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
// exception and prints the PC it came from, and then parks.
//
// Exceptions taken at AArch32 EL3 are taken in Monitor mode (the same mode,
// so SP stays the SRAM A1 stack of _start and no mode stack is needed). The
// faulting PC is NOT in a system register that AArch32 can read: AArch32 has
// no accessor for ELR_EL3 at all. DDI 0487 C5.2.7 gives ELR_EL3 only the
// 64-bit "MRS/MSR <Xt>, ELR_EL3" encodings, and in the AArch32 system
// register index of the same manual ELR_hyp (S3_2_C13_C0_1) is the only
// ELR; the op1 = 6 row of the c13 space is not allocated (neither is it in
// the ARMv7 allocation, DDI 0406 C13: op1 = 0 is FCSEIDR/CONTEXTIDR/TPIDR*,
// op1 = 4 is HTPIDR). MRRC/MCRR p15, 6, ..., c13 is therefore an Undefined
// Instruction, so nothing in the SPL may use one. The AArch32 EL3 return
// address is the link register of the mode, R14 (DDI 0487 F5.1.52 /
// G1.15.1.1: "the register holding the preferred exception return address
// is ELR_hyp in Hyp mode; LR when executing in a mode other than
// Hyp/User/System"), so the report prints R14, which for an undefined
// instruction is the address of the faulting instruction + 4 - read the
// printed value as "the instruction that faulted is 4 bytes earlier". The
// SPSR is read with the plain "MRS Rt, SPSR": in AArch32 the SPSR is not a
// CP15 register (DDI 0487 G8.2.128 "Accessing SPSR" lists only MRS/MSR, and
// the G7.3 encoding-space index has no SPSR row at all), so a coprocessor
// access to c4, c2 is an Undefined Instruction here as well - the same class
// of bug as the opc1 = 6 accesses in spl_enter_el1_svc below.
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
  // The faulting PC is captured first, into r5: AArch32 keeps an exception's
  // return address in R14 of the taken mode (here Monitor mode; AArch32 has
  // no accessor for ELR_EL3, see the block comment above), and r5 is a
  // callee-saved register in the AAPCS sense that the C printers
  // spl_puts()/spl_puthex() (h616_spl_sys.c) preserve, so the value survives
  // every bl below. The spl_exc_* stubs arrive by branch, never by bl.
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
// void spl_enter_el1_svc(uint32_t entry) - the hand-off of the whole SPL:
// leave EL3 for good and enter the application at AArch32 EL1 in Supervisor
// mode, MMU and caches off, which is the state the application's boot.S
// _reset is written for. aarch64_shim.S performs the equivalent hand-off
// from AArch64 on the U-Boot path (SCR_EL3, SPSR_EL3 and ELR_EL3 written
// with "msr"); the AArch32 hand-off here writes SCR and SPSR through their
// AArch32 encodings, and puts the entry address into R14 (R14_mon) instead
// of ELR_EL3, because ERET taken in a mode other than Hyp returns to LR
// (see the comment at the eret).
//
// No GIC programming happens on the way out of EL3, and none is needed: the
// H616 interrupt controller is a GIC-400, i.e. a GICv2 implementation whose
// Distributor (0x03021000) and CPU interface (0x03022000) are plain MMIO,
// which is what the application drives (interrupts.c, install_ivt()). See
// the comment at the top of the function for why the core's CP15 "ICC_*"
// system registers must not be touched at all on this SoC.
// ---------------------------------------------------------------------------
  .align 2
  .global spl_enter_el1_svc
  .type spl_enter_el1_svc, %function
spl_enter_el1_svc:
  // NO GIC ACCESS HERE - the H616 has a GIC-400 (GICv2), whose registers are
  // memory-mapped only, and the core's CP15 GIC interface is not implemented
  // on this SoC.
  // * H616 manual 2.2.6.4 / 3.8 give the controller block as
  //   0x03020000-0x0302FFFF and refer to "the GIC PL400 technical reference
  //   manual and ARM GIC Architecture Specification V2.0" - PL400 = GIC-400,
  //   a GICv2 implementation; its Distributor sits at 0x03021000 (the
  //   manual's own example writes 0x03021104, GICD_ISENABLER1) and its CPU
  //   interface at 0x03022000 (linux-6.1.55/arch/arm64/boot/dts/allwinner/
  //   sun50i-h616.dtsi: compatible = "arm,gic-400", reg = <0x03021000
  //   0x1000>, <0x03022000 0x2000>, ...). interrupts.c drives both.
  // * The Cortex-A53's CP15 GIC rows are the *GICv3/GICv4* CPU interface,
  //   not a GICv2 one: DDI 0500J ch. 9 "The Cortex-A53 processor implements
  //   the GIC CPU interface as described in the Generic Interrupt Controller
  //   (GICv4) architecture. This interfaces with an external GICv3 or GICv4
  //   interrupt distributor component", Table 9-3 "AArch32 GIC CPU interface
  //   system accesses" = ICC_PMR c4/c6/0, ICC_IAR1 c12/c12/0, ICC_EOIR1 .../1,
  //   ICC_BPR1 .../3, ICC_CTLR .../4, ICC_SRE .../5, ICC_IGRPEN0 .../6,
  //   ICC_IGRPEN1 .../7.
  // * DDI 0500J Table A-4, GICCDISABLE: "Globally disables the GIC CPU
  //   interface logic and routes the 'External' signals directly to the
  //   processor: ... Drive this signal HIGH when using a legacy interrupt
  //   controller such as GIC-400 which does not support GICv3 or GICv4", and
  //   ch. 9: "Asserting the GICCDISABLE signal HIGH at reset removes access
  //   to the memory-mapped and system GIC CPU Interface registers." With
  //   Allwinner's GIC-400 wired to the cores that signal is HIGH, so every
  //   "mrc/mcr p15, ..., c12, c12, n" - at EL3 as well as at EL1, with any
  //   op1 - is an Undefined Instruction.
  // The EL3 -> EL1 hand-off below needs no interrupt-controller state at
  // all; SCR, SPSR and the return address are all it writes.

  // SCR_EL3 = NS (bit0, the framework is the Non-secure world) | RES1 (bit6);
  // RW (bit10) stays 0, so the lower exception level runs AArch32, and HCE
  // (bit8) / SMD (bit7) stay 0: no Hyp mode, the configuration the framework
  // is built for (the H3 has no EL3 at all).
  mov r1, #0x41
  mcr p15, 0, r1, c1, c1, 0 // SCR_EL3
  isb

  mov r1, #0x1d3 // SPSR: EL1h (mode SVC, M[4] set), IRQ and FIQ masked
  // The SPSR the eret restores PSTATE from. In AArch32 the SPSR is not a
  // CP15 register: DDI 0487 G8.2.128 "Accessing SPSR" - "SPSR can be read
  // using the MRS instruction and written using the MSR (register) or MSR
  // (immediate) instructions" - and the G7.3 encoding-space index has no
  // SPSR row for the coproc == 0b1111 space (the c4 group lists the HMAIR /
  // HAMAIR rows at opc1 = 4 and Reserved around them), so the
  // "mcr p15, 6, r1, c4, c2, 0" this function used to carry is unallocated,
  // the same class of Undefined Instruction as the CP15 GIC write this
  // function used to carry (that one, at 0x201d8, faulted first, so this
  // instruction was never reached on the hardware the report came from). In Monitor
  // mode - AArch32 EL3 - the current-mode SPSR is SPSR_mon (DDI 0487
  // G8.2.133: "SPSR_mon is only accessible in EL3 modes other than Monitor
  // mode"), which is what the plain MSR writes; this is also the idiom
  // lib-h3/firmware-template/vectors.s and exceptions.c use.
  msr spsr_cxsf, r1
  // The address the eret returns to: AArch32 EL3 (Monitor mode) has NO ELR
  // register. DDI 0487 G1.15.1.1 (Exception return from AArch32 mode) and
  // F5.1.52 (ERET): "the register holding the preferred exception return
  // address is: ELR_hyp in Hyp mode; LR, when executing in a mode other
  // than Hyp, User, or System". An AArch32 ELR exists only as ELR_hyp
  // (S3_2_C13_C0_1), and ELR_EL3 (DDI 0487 C5.2.7) has only the 64-bit
  // MRS/MSR encodings - a "mcrr p15, 6, ..., c13" hand-off is not a defined
  // AArch32 encoding and must not be introduced here. So the entry address
  // goes to R14 (R14_mon), which is what the Monitor-mode eret returns to.
  // This function never returns, so the link address of the bl from spl_main
  // may be overwritten.
  mov r14, r0 // entry -> R14_mon, the register the eret returns to
  isb
  eret
  .size spl_enter_el1_svc, . - spl_enter_el1_svc

#endif // AWBM_PLATFORM_h616

