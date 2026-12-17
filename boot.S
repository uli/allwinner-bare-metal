// AArch32 reset entry.
//
// H3: entered in Supervisor mode by the SPL, MMU and caches off.
//
// H616: every loader enters here at AArch32 EL3, in Supervisor mode (0x13 is
// the mode field the AArch32 EL3 of the Allwinner boot stages runs in): the
// SD-boot SPL of this repository (h616_spl_head.S, spl_enter_el3()), the USB
// FEL load of the README, whose BROM jumps straight here, and the AArch64 ->
// AArch32 shim (aarch64_shim.S) after U-Boot, which does its AArch64 clean-up
// and lands in AArch32 EL3. MMU and caches are off; in the U-Boot case the
// generic timer is still the one U-Boot ran, so it is rebuilt (mmu_init()).
//
// Because every entry is at EL3, _reset does the EL3 -> Non-secure EL1
// hand-off (el3_handover_to_el1) unconditionally. No loader does it any more.
//
// EARLY CONSOLE (AWBM_BOARD_EARLY_DEBUG in board.h, 1 by default): _reset and
// start_secondary print progress markers by polling the console UART that the
// loading stage has already configured: LSR[5] (THRE) at UART_BASE+0x14, THR
// at +0x0000 (the registers uart.c uses). The printers at the end of this file
// use no stack (SP is 0 when _reset is entered) and bound every wait, so a
// dead console drops bytes instead of hanging the boot.
//
// board.h is included for the two console knobs only. Its board files are
// plain #define data, and its "#include "ports.h"" is guarded by
// "#if !AWBM_BOARD_ASSEMBLY_TRANSLATION", the macro that covers __ASSEMBLER__.

#include "board.h"  // AWBM_BOARD_EARLY_DEBUG, AWBM_BOARD_UART_BASE_ADDR

#if AWBM_BOARD_EARLY_DEBUG
	// early_msg <label> - print one message on the console UART. Clobbers
	// r0-r4, r12 and r14; live values have to be kept in r5, which the
	// printers preserve.
	.macro	early_msg text
	ldr	r0, =\text
	bl	early_puts
	.endm
#else
	.macro	early_msg text
	.endm
#endif

// The CP15-state marker of _reset, as a per-platform macro: the single use
// site stays free of an #ifdef. The H616 build prints its own wording,
// without "ICC_SRE": that register does not exist on this SoC (GIC-400
// attached, GICCDISABLE HIGH - see _reset below and the string block at the
// end of this file).
#ifdef AWBM_PLATFORM_h616
	#define MSG_CP15_DONE .Lmsg_cp15_done_h616
#else
	#define MSG_CP15_DONE .Lmsg_cp15_done
#endif

// el3_handover_to_el1 <target> - leave AArch32 EL3 for good and enter
// <target> at Non-secure EL1, the state the framework is built for. Every
// H616 entry is taken at EL3: _reset is entered there by the SD-boot SPL, by
// the USB FEL load of the README (the BROM jumps into _reset with no SPL in
// between) and by the AArch64 shim of the U-Boot path, and a released
// secondary core starts there (_smp_trampoline_a32).
//
// Running on at EL3 is not an option: the VBAR writes there are VBAR_EL3, so
// VBAR_EL1 stays 0 = the read-only BROM, and with SCR at its reset value 0 the
// IRQ that install_ivt() unmasks is taken to IRQ mode, i.e. to EL1 and to the
// BROM (DDI 0406 B1.8, Table B1-15). The register writes below are the ones a
// Non-secure EL1 application cannot do for itself: NSACR is EL3-only and keeps
// the CPACR fields RAZ/WI at EL1; GICD_IGROUPRn is Secure-only (DDI 0471B
// 3.2.1) and resets to group 0, whose state the GIC then refuses to let a
// Non-secure write change (IHI0048B 3.4); GICC_PMR resets to 0, which masks
// every interrupt (IHI0048B 3.3.2), and stays write-protected for Non-secure
// accesses until bit 7 is set (IHI0048B 4.4.2 MaskRegWrite).
//
// CPUECTLR.SMPEN is one of them: the Cortex-A53 L1 data caches are only
// coherent with the other cores of the cluster when that bit is set, and its
// reset value is 0 (DDI0500J 4.5.77, "You must set the SMPEN bit before
// enabling the data cache"), so it has to happen here, at EL3, where
// Non-secure EL1 has no write access to CPUECTLR.
//
// Constraints: SP is 0, so no stack and no literal pool (movw/movt, adr); the
// SCR/SPSR writes and the eret exist only at EL3; eret returns to R14 of the
// mode it runs in, the exception-return link of an AArch32 EL3 mode
// (DDI 0487 G1.15.1.1). Clobbers r1-r4 and r14, keeps r0 (the secondary path
// passes its core ID to the target in r0).
	.macro	el3_handover_to_el1 target
	mrrc	p15, 1, r1, r2, c15	// CPUECTLR, 64-bit (DDI0500J 4.5.77)
	orr	r1, r1, #0x40		// SMPEN: snoop this core's L1 caches
	mcrr	p15, 1, r1, r2, c15
	mrc	p15, 0, r1, c1, c1, 2	// NSACR
	orr	r1, r1, #0x00000c00	// cp10 | cp11: let EL1 enable the FPU
	mcr	p15, 0, r1, c1, c1, 2
	movw	r1, #0x1080		// 0x03021080 = GICD_IGROUPR0
	movt	r1, #0x0302
	mov	r3, #0xffffffff		// every interrupt to group 1 = Non-secure
	mov	r4, #32			// the GIC-400 decodes 0x080-0x0bc
1:	str	r3, [r1], #4
	subs	r4, r4, #1
	bne	1b
	movw	r1, #0x2000		// 0x03022000 = GICC_CTLR, banked per core
	movt	r1, #0x0302
	mov	r2, #3			// GICC_CTLR = EnableGrp0 | EnableGrp1
	str	r2, [r1]
	mov	r2, #0xff
	str	r2, [r1, #4]		// GICC_PMR, bit 7 opens the register to EL1
	mov	r1, #0x41		// SCR = NS | RES1(6), RW = 0 -> AArch32 EL1
	mcr	p15, 0, r1, c1, c1, 0
	mov	r1, #0x1d3		// SPSR = EL1h Supervisor, IRQ and FIQ masked
	msr	spsr_cxsf, r1		// the current-mode SPSR, the state the eret restores
	adr	r14, \target		// R14 of this EL3 mode, the address the eret returns to
	isb				// let the EL3 register writes take effect
	eret
	.endm

.global _reset
_reset:
cpsid if
#ifdef AWBM_PLATFORM_h616
	// Every H616 loader leaves the core at AArch32 EL3, so this hand-off is
	// unconditional. The eret and the SCR/SPSR writes below are EL3-only,
	// so a loader that enters at EL1 instead would take an Undefined
	// Instruction with VBAR_EL1 = 0 = the BROM.
#if AWBM_BOARD_EARLY_DEBUG
	// ADR, like the trampoline below: the handover has no stack and no
	// literal pool, so the marker reaches its string PC-relative.
	adr	r0, .Lmsg_el3_handover
	bl	early_puts		// clobbers r0-r4, r12 and r14, all dead
#endif
	el3_handover_to_el1 .Lreset_at_el1	// never returns
.Lreset_at_el1:
#endif
	early_msg .Lmsg_reset_entry

// Switch to System Mode (same as User, but with privileged access)
cps #0x1f

MRC p15,0,r0,c1,c0,2    // Read CP Access register
ORR r0,r0,#0x00f00000   // Enable full access to NEON/VFP (Coprocessors 10 and 11)
MCR p15,0,r0,c1,c0,2    // Write CP Access register
ISB
MOV r0,#0x40000000      // Switch on the VFP and NEON hardware
VMSR FPEXC,r0            // Set EN bit in FPEXC

#ifdef AWBM_PLATFORM_h616
// Cortex-A53: ACTLR (c1,c0,1) is left at its reset value 0. The H3 build
// sets bit 6 ("SMP", mmu_h3.c), which does not exist on the A53. The A53
// coherency bits IS (4, "Input coherency Disable"), CC (7, "Cache broadcast
// Control") and AMP (8, "Enable Multi-core interruption Processing") are all
// *anti*-coherency settings for asymmetric configurations: they stop the
// snoop response, the cache broadcast and the SMP interrupt/SEV-SEVL
// machinery, i.e. they turn a 4-core cluster into 4 uniprocessors and break
// every shared data structure of this framework. Reset value 0 = everything
// enabled, what a symmetric cluster needs. (ARM Cortex-A53 TRM, "Auxiliary
// Control Register, ACTLR".)

// Generic timer: CNTKCTL (c14, c1, 0) bits [1:0] are PL0PCTEN / PL0VCTEN,
// which open CNTPCT, CNTVCT and CNTFRQ to EL0 (DDI 0487M G8.7.15). EL1
// reads of the counters are not gated by CNTKCTL.
MOV r0, #3              // PL0PCTEN | PL0VCTEN
MCR p15, 0, r0, c14, c1, 0

// No GIC access here: the H616 interrupt controller is a GIC-400 (GICv2)
// with a memory-mapped Distributor at 0x03021000 and a memory-mapped CPU
// interface at 0x03022000 (H616 manual 2.2.6.4 / 3.8;
// linux-6.1.55/arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi:
// compatible = "arm,gic-400"), and install_ivt() drives it through those
// registers, like the H3 path of interrupts_h3.c does. One exception: the
// per-core GICC_PMR has to be primed by a Secure write, see
// _smp_trampoline_a32() below and 13.1.
// The core's CP15 "ICC_*" rows are not the interface of that controller:
// they are the GICv3/GICv4 CPU interface of the Cortex-A53 (DDI 0500J ch. 9),
// and GICCDISABLE is driven HIGH for a "legacy interrupt controller such as
// GIC-400", which "removes access to the memory-mapped and system GIC CPU
// Interface registers" (DDI 0500J Table A-4). The CP15 GIC registers
// therefore do not exist on this SoC: every "mrc/mcr p15, ..., c12, c12, n"
// is an Undefined Instruction, at EL1 as well as at EL3.

// The exception vector base of a core coming out of reset is 0, which is the
// read-only BROM on H616. Use VBAR instead; install_ivt() uses the same
// address.
ldr r0, =_ivt
MCR p15, 0, r0, c12, c0, 0

// The D-cache clean of the AArch64 world's dirty lines is the full set/way
// walk over all cache levels in cache.S, which mmu_init() runs from AArch32
// EL1 right before it installs the new page tables; a single
// "MCR p15, 0, r0, c7, c14, 0" here would clean one line of one way of one
// level. What this entry sequence does need is the I-cache and TLB
// invalidation below: the AArch64 world fetched its instructions and built
// its translations for a different address space. Both invalidations are
// local to this PE (DDI 0487M G4.4.7.7, D7.5.9.12), which is fine because
// every core runs this code for its own caches.
MCR p15, 0, r0, c7, c5, 0       // invalidate I-cache
MCR p15, 0, r0, c8, c7, 0       // invalidate all TLB entries
DSB
ISB
	early_msg MSG_CP15_DONE
#if AWBM_BOARD_EARLY_DEBUG
	// Print ID_PFR1[31:28], the "GIC CPU support" field of the
	// Cortex-A53: 0 = the core's GIC CPU interface is disabled
	// (GICCDISABLE HIGH), 1 = enabled (DDI 0500J, ID_PFR1). The H616 code
	// assumes 0, which is what the attached GIC-400 implies; MPIDR has no
	// such field (MPIDR[31] = M, [30] = UP, [29:25] RES0).
	early_msg .Lmsg_giccpu
	mrc	p15, 0, r0, c0, c1, 1	// ID_PFR1
	mov	r0, r0, lsr #28
	and	r0, r0, #0xf
	bl	early_puthex
	early_msg .Lmsg_giccpu_tail
#endif
#endif

MRC p15, 0, r0, c0, c0, 5
and r0, r0, #3
CMP r0, #0
BNE start_secondary

#ifdef AWBM_PLATFORM_h616
// H616: top of SRAM A1 (0x00020000-0x00027fff), i.e. 0x27f00. The H3 address
// 0xc000 is inside the read-only BROM on H616, and 0x27f00 is not a valid
// A32 immediate - "mov sp, #0x2000; add sp, sp, #0x7f00" yields 0x9f00, which
// is BROM, too, so the address has to be built with movw/movt.
movw sp, #0x7f00
movt sp, #0x2
#else
mov sp, #0xc000
#endif

// ABT / UND / FIQ mode stacks.
//
// The exception handlers in exceptions.c carry the GCC "interrupt"
// attribute, whose prologue pushes r0-r3, LR and SPSR to the stack of the
// *exception mode* the CPU entered. Those mode stacks are 0 after reset, so
// the pushes go to 0x0 - the read-only BROM on H616, a device: the writes
// are discarded, no fault is reported, and the handler then prints the
// contents of the BROM instead of the caller's frame. The IRQ stack is set
// by init_sp_irq() from startup.c; do the remaining modes here, before any
// exception can occur.
#ifdef AWBM_PLATFORM_h616
	// Areas reserved for this purpose by linker_h616.ld.
	#define EXC_ABT_SP _exc_abt_sp
	#define EXC_UND_SP _exc_und_sp
	#define EXC_FIQ_SP _exc_fiq_sp
#else
	// H3: SRAM A1 (64 KB at 0x0), which install_ivt() fills with the IVT
	// (0x0-0x3f). The SVC stack grows down from 0xc000 and the page table
	// occupies 0xc000-0xffff, so the four mode stacks (the IRQ stack top is
	// 0x2000, set by startup.c) go into the 0x1000-0x2000 window: 1 KB each,
	// enough for the "interrupt" prologue plus one handler frame.
	#define EXC_ABT_SP 0x1800
	#define EXC_UND_SP 0x1400
	#define EXC_FIQ_SP 0x1c00
#endif
ldr r0, =EXC_ABT_SP
cps #0x17
mov sp, r0
ldr r0, =EXC_UND_SP
cps #0x1b
mov sp, r0
ldr r0, =EXC_FIQ_SP
cps #0x11
mov sp, r0
cps #0x1f
	early_msg .Lmsg_stacks_done

bl init_bss
movw r0, #0x4541
movt r0, #0xc0de
ldr r1, 1f
str r0, [r1]

early_msg .Lmsg_bss_done
b startup

1: .word __stack_chk_guard

#if AWBM_BOARD_EARLY_DEBUG
// ---------------------------------------------------------------------------
// Early console of the boot path (AWBM_BOARD_EARLY_DEBUG in board.h), used by
// the markers of _reset, start_secondary and the EL3 trampoline below - on
// both SoCs.
//
// The console UART (AWBM_BOARD_UART_BASE_ADDR: 0x05000000 on H616,
// 0x01C28000 on H3) is expected to be configured by the stage that loaded
// this image (pins muxed, 115200 8N1), so emitting a byte is a poll of LSR[5]
// (THRE) at +0x14 and a write to THR at +0x0000, the registers uart.c uses
// (H616 manual 9.2.6.2 / 9.2.6.10, H3 datasheet 8.3.5.2 / 8.3.5.10).
//
// NO STACK: _reset is entered with SP = 0 and a released secondary core has
// no stack pointer of its own yet, so the routines use the link register only
// and keep their loop state in registers. r0-r4 and r12 are clobbered;
// callers keep a live value in r5.
//
// Every wait is bounded (1<<20 iterations, against the 87 us a 115200 baud
// byte needs), so a console that is not ready drops the byte and the boot
// continues.
//
// The MMU and the caches are off here, so the literal pools and the strings
// below are plain physical addresses. ".ltorg" flushes the pools of the
// "ldr r0, =<label>" calls of the markers inside the +-4096 byte PC-relative
// load range.
	.text

// early_putc - r0 = byte to send.
early_putc:
	ldr	r1, =AWBM_BOARD_UART_BASE_ADDR
	ldr	r2, =0x00100000		// bounded TX-ready wait
1:	ldr	r3, [r1, #0x14]		// UART_LSR
	tst	r3, #0x20		// THRE (LSR[5])
	bne	2f
	subs	r2, r2, #1
	bne	1b
	bx	lr			// console not ready: drop the byte
2:	strb	r0, [r1]		// UART_THR, offset 0x0000
	bx	lr

// early_puts - r0 = pointer to a NUL-terminated string.
early_puts:
	mov	r4, r0
	mov	r6, lr			// the caller's return address, out of
					// reach of the bl below
1:	ldrb	r0, [r4], #1
	cmp	r0, #0
	bxeq	r6			// return on the saved copy, not on lr
	bl	early_putc
	b	1b

// early_puthex - r0 = value, printed as 8 upper-case hex digits.
early_puthex:
	mov	r4, r0
	mov	r6, #8			// digit countdown
	mov	r7, lr			// the caller's return address, out of
					// reach of the bl below: "bx lr" inside
					// the loop would return to the
					// instruction after that bl. r5, which
					// the callers park the core ID in, is
					// preserved.
1:	ldr	r3, =early_hexchars	// reloaded every round: early_putc
					// clobbers r3
	mov	r0, r4, lsr #28		// top nibble of what is left of the value
	and	r0, r0, #0xf
	ldrb	r0, [r3, r0]
	bl	early_putc
	mov	r4, r4, lsl #4		// next digit into the top nibble
	subs	r6, r6, #1
	bne	1b
	bx	r7			// return on the saved copy, not on lr

early_hexchars:
	.ascii	"0123456789ABCDEF"

	.align	2
.Lmsg_reset_entry:
	.asciz	"\r\n[sunxi-boot] AArch32 _reset at EL1, entered by the loader (SPL, FEL, U-Boot + shim)\r\n"
#ifndef AWBM_PLATFORM_h616
	// The H3 wording of the CP15 marker. Guarded: the H616 build selects
	// .Lmsg_cp15_done_h616 through the MSG_CP15_DONE macro and would carry
	// this string as dead weight (an unreferenced .asciz in .text is not
	// collected).
.Lmsg_cp15_done:
	.asciz	"[sunxi-boot] CPACR/FPEXC/CNTKCTL/ICC_SRE/VBAR set, I-cache+TLB invalidated\r\n"
#endif
#ifdef AWBM_PLATFORM_h616
	// H616-only strings, guarded because this string block is not
	// platform-specific and an unguarded string shifts the byte layout of
	// the H3 image text.
	//
	// 1. The H616 wording of the CP15 marker. "ICC_SRE" is left out
	//    because that register does not exist on this SoC: the GIC-400 is
	//    driven by MMIO and the core's CP15 ICC_* set is tied off by
	//    GICCDISABLE, so writing it is an Undefined Instruction (see
	//    _reset above).
.Lmsg_cp15_done_h616:
	.asciz	"[sunxi-boot] CPACR/FPEXC/ACTLR/CNTKCTL/VBAR set, GIC-400 left to MMIO, I-cache+TLB invalidated\r\n"
	//
	// 2. The "GIC CPU support" field of ID_PFR1, printed by the marker in
	//    _reset.
.Lmsg_giccpu:
	.asciz	"[sunxi-boot] ID_PFR1[31:28] GIC CPU support = 0x"
.Lmsg_giccpu_tail:
	.asciz	" (0 = core GIC CPU interface disabled, GIC-400 -> MMIO only)\r\n"
	//
	// 3. The marker of _reset's EL3 hand-off. Reached by ADR, whose
	//    ARM-state label offset has to be word aligned, so the string
	//    starts on a word boundary.
	.align 2
.Lmsg_el3_handover:
	.asciz	"[sunxi-boot] at AArch32 EL3, ERET to Non-secure EL1 (SVC)\r\n"
#endif
.Lmsg_stacks_done:
	.asciz	"[sunxi-boot] SVC/ABT/UND/FIQ stacks set\r\n"
.Lmsg_bss_done:
	.asciz	"[sunxi-boot] bss cleared -> startup()\r\n"
.Lmsg_secondary:
	.asciz	"\r\n[sunxi-boot] secondary core "
.Lmsg_secondary_tail:
	.asciz	" -> _smp_startup_secondary\r\n"
	// Marker of the secondary-core EL3 entry point at the end of this
	// file. It is reached by ADR (no literal pool can be flushed inside
	// that code), so it stays in .text, within +-4096 bytes of it.
	.align	2
.Lmsg_trampoline_a32:
	.asciz	"\r\n[sunxi-boot] secondary core at Non-secure AArch32 EL1, id "
	.ltorg
#endif	// AWBM_BOARD_EARLY_DEBUG

// VBAR must be at least 32-byte aligned on H616 (the low 5 bits are ignored),
// and keeping the table out of the BROM mirror at 0 is a good idea on H3, too.
.align 5

.globl _ivt
_ivt:
ldr pc, _reset_h
ldr pc, _undefined_instruction_vector_h
ldr pc, _software_interrupt_vector_h
ldr pc, _prefetch_abort_vector_h
ldr pc, _data_abort_vector_h
ldr pc, _unused_handler_h
ldr pc, _interrupt_vector_h
ldr pc, _fast_interrupt_vector_h
_reset_h:                           .word   _reset
_undefined_instruction_vector_h:    .word   except_undef
_software_interrupt_vector_h:       .word   except_swi
_prefetch_abort_vector_h:           .word   except_prefetch_abort
_data_abort_vector_h:               .word   except_data_abort
_unused_handler_h:                  .word   _reset
_interrupt_vector_h:                .word   interrupt
_fast_interrupt_vector_h:           .word   except_fiq

// initialize IRQ stack pointer
.globl init_sp_irq
init_sp_irq:
	mov	   r2, r0
	mrs        r0, CPSR
	bic        r1, r0, #31
	orr        r1, r1, #18
	msr        CPSR_c, r1
	mov	   sp, r2
	msr        CPSR_c, r0
	bx         lr

#ifdef AWBM_PLATFORM_h616
// Secondary-core stack pointers, one word per core (index = core ID).
//
// Deliberately in the uncached region: linker_h616.ld puts the "UNCACHED"
// section at 0x41000000 and mmu_h616.c maps it Normal-Non-cacheable. A released
// core reads its stack pointer in start_secondary() *before* mmu_init(), i.e.
// with the MMU and the D-cache disabled, so the load goes straight to DRAM. A
// cached location (.text, as on H3) would be answered from the writing core's
// dirty cache line and the secondary core would read the initial value 0.
	.section UNCACHED, "aw", %progbits
	.align 4
	.globl _smp_secondary_sp
_smp_secondary_sp:
	.space 16
	.text
#else
.globl _smp_secondary_sp
_smp_secondary_sp: .word 0
#endif

// Entered from _reset with the core ID (MPIDR[1:0]) in r0.
// The core ID must survive the setup below - _smp_startup_secondary() uses
// it as the index into the secondary task table -, so it is parked in r5
// (callee-saved in the AArch32 AAPCS, therefore also valid at the "b" at
// the end).
#ifdef AWBM_PLATFORM_h616
// smp_h616.c refers to this symbol: it is the AArch32 entry point that a
// released core reaches - the ERET target of the AArch32 EL3 entry code below
// (the cores are released in AArch64, the only state that takes the
// programmed reset vector, and the AArch64 blob of smp_a64_trampoline.S ERETs
// here).
.globl start_secondary
#endif
start_secondary:
	mov r5, r0		// save core ID (see above)
	early_msg .Lmsg_secondary
	mov r0, r5
#ifdef AWBM_PLATFORM_h616
	// Secondary cores come out of reset with the MMU, the caches, the FPU
	// disabled and VBAR = 0 (the read-only BROM). The setup below clobbers
	// r0, hence the core ID is kept in r5.
	//
	// The CP10/CP11 write works only because the AArch64 blob's ERET
	// (smp_a64_trampoline.S) granted this core's Non-secure EL1 access to
	// the FPU through NSACR: with NSACR.cp10 = 0 the CPACR fields are
	// RAZ/WI and the "VMSR FPEXC,r0" below is an Undefined Instruction.
	MRC p15,0,r0,c1,c0,2
	ORR r0,r0,#0x00f00000
	MCR p15,0,r0,c1,c0,2
	MOV r0,#0x40000000
	VMSR FPEXC,r0
	ISB

	// ACTLR (c1,c0,1) stays at its reset value 0: IS (4) / CC (7) / AMP (8)
	// must be 0 for a coherent cluster, see the primary-core entry.

	MOV r0, #3
	MCR p15, 0, r0, c14, c1, 0
	ISB

	// No CP15 GIC access on this core either: its "ICC_*" registers are
	// disabled by GICCDISABLE (a GIC-400 is attached), see the primary-core
	// entry. The controller is driven through MMIO.
	ldr r0, =_ivt
	MCR p15, 0, r0, c12, c0, 0
	mov r0, r5		// restore core ID
#endif
#ifdef AWBM_PLATFORM_h616
	// Per-core stack pointer, taken from the uncached array above (index =
	// core ID). The MMU and the caches are still off here, so this load
	// goes straight to DRAM and sees what the primary core wrote.
	ldr r1, =_smp_secondary_sp
	ldr sp, [r1, r5, lsl #2]
#else
	ldr sp, _smp_secondary_sp
#endif
#ifdef AWBM_PLATFORM_h616
	// ABT / UND / FIQ mode stacks (see the primary-core entry): SP_abt,
	// SP_und and SP_fiq are banked, so every core has to set them. The
	// memory behind them is shared between the cores - acceptable for a
	// debug aid. Return to Supervisor mode (0x13), the mode the EL3 entry
	// code below returns to.
	ldr r0, =_exc_abt_sp
	cps #0x17
	mov sp, r0
	ldr r0, =_exc_und_sp
	cps #0x1b
	mov sp, r0
	ldr r0, =_exc_fiq_sp
	cps #0x11
	mov sp, r0
	cps #0x13
#endif
	early_msg .Lmsg_secondary_tail
	// The markers above and the exception-stack block overwrite r0, so the
	// core ID is restored from r5 for _smp_startup_secondary(int cpuid).
	mov r0, r5		// cpuid argument
	b _smp_startup_secondary
#if AWBM_BOARD_EARLY_DEBUG
	.ltorg			// literal pool for this fragment of .text
#endif

#ifdef AWBM_PLATFORM_h616
// H616: AArch32 entry point of a secondary core released by smp_h616.c.
//
// smp_h616.c cannot name this address to the hardware: the reset vector is
// sampled in AArch64 state only (manual 3.2.5.6 "for executing in 64-bit
// state (AArch64)", the Cortex-A53's RVBARADDRx[39:2] input the same), so
// the core comes out of reset in AArch64 EL3 at the blob of
// smp_a64_trampoline.S, and that blob's ERET with SPSR_EL3.M[4:0] = 0b10011
// and SCR_EL3.RW = 0 lands here, at Non-secure AArch32 EL1 - the state the
// primary core reaches through el3_handover_to_el1. Reaching Monitor mode
// with an ERET from AArch64 EL3 was tried first: the core took no exception
// and left no trace at all, so the hand-off goes to EL1 directly.
//
// This entry runs at EL1: SCR, NSACR, SPSR and eret are EL3 registers and
// fault here, so the AArch64 blob performs every EL3 part of the hand-off.
//
// ".align 5" keeps this address representable in the reset-vector registers,
// whose address bits start at bit 5 (ARM DDI 0464F Cortex-A53 TRM, "Reset
// Vector Base Address Register"); smp_h616.c's copy of the AArch64 blob is
// aligned the same way.
	.align 5
	.globl _smp_trampoline_a32
_smp_trampoline_a32:
	// No stack: a core that has just come out of reset has SP = 0, so
	// nothing here may push, and the console printer below is a stack-free
	// leaf routine with a bounded wait. ADR reaches the string block above
	// without a literal pool, which cannot be flushed inside this code.
#if AWBM_BOARD_EARLY_DEBUG
	adr	r0, .Lmsg_trampoline_a32
	bl	early_puts
#endif
	// start_secondary expects the core ID (the AArch32 argument register).
	mrc	p15, 0, r0, c0, c0, 5	// MPIDR
	and	r0, r0, #3
	b	start_secondary

#endif	// AWBM_PLATFORM_h616

.globl smp_get_core_id
smp_get_core_id:
	MRC p15, 0, r0, c0, c0, 5
	and r0, r0, #3
	bx lr

// Cache maintenance for the H616 boot path lives elsewhere on purpose:
// "MCR p15, 0, r0, c7, c14, 0" is a *set/way* operation, so a single write
// cleans one line of one way only. The full loop over all levels, sets and
// ways is mmu_flush_dcache() (cache.S), which mmu_init() calls before it
// installs the new page tables; the AArch64 shim does the AArch64 equivalent
// (DC CISW) while U-Boot's page tables are still live.