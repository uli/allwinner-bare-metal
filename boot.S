// AArch32 reset entry.
//
// H3: entered in Supervisor mode by the SPL, MMU and caches off.
//
// H616: entered in Supervisor mode (EL1) by the loader: either the SD-boot
// SPL of this repository, which leaves AArch32 EL3 with an ERET
// (h616_spl_head.S's spl_enter_el1_svc()), or the AArch64 -> AArch32 shim
// (aarch64_shim.S) after U-Boot. In the U-Boot case the MMU, the caches and
// the generic timer are still running with U-Boot's AArch64 setup, so they
// have to be taken down and rebuilt (see mmu_init()).
//
// EARLY CONSOLE (AWBM_BOARD_EARLY_DEBUG in board.h, 1 by default): _reset and
// start_secondary print progress markers on the console UART, so the boot can
// be followed from the first AArch32 instruction on - before startup() exists
// and before the C console driver has been run. It needs no driver: U-Boot
// leaves the console UART and its pins configured, so polling LSR[5] (THRE)
// at UART_BASE+0x14 and writing THR at +0x0000 (manual 9.2.6.2 / 9.2.6.10,
// the offsets uart.c uses) is enough. The routines at the end of this file
// use NO stack (SP is 0 when _reset is entered, and a secondary core has no
// stack pointer of its own yet) and bound every wait, so a dead console drops
// bytes instead of hanging the boot. Set the knob to 0 for a silent,
// original-timing boot path.
//
// board.h is included for the two console knobs only. It is safe here: its
// board files (board_opiz2.h, board_h3.h, and a board file selected with
// BOARD=) are plain #define data, and board.h's "#include "ports.h"" is inside
// "#if !AWBM_BOARD_ASSEMBLY_TRANSLATION" (that macro covers __ASSEMBLER__,
// which is what gcc defines for a .S file, and __ASSEMBLY__, the Linux
// spelling - __ASSEMBLY__ alone does NOT work with this toolchain). The C
// translation of board.h is unchanged.

#include "board.h"  // AWBM_BOARD_EARLY_DEBUG, AWBM_BOARD_UART_BASE_ADDR

#if AWBM_BOARD_EARLY_DEBUG
	// early_msg <label> - print one message on the console UART. Clobbers
	// r0-r4, r12 and r14 (see the printers below), so a caller that has a
	// live value keeps it in r5, which nothing here touches.
	.macro	early_msg text
	ldr	r0, =\text
	bl	early_puts
	.endm
#else
	// the silent configuration (AWBM_BOARD_EARLY_DEBUG = 0): the marker
	// disappears completely, registers stay untouched.
	.macro	early_msg text
	.endm
#endif

// The CP15-state marker of _reset, as a per-platform macro: the single use
// site stays free of an #ifdef (the rule of AGENT_PROGRESS.txt 16 / the
// "Conventions" block), and the two platforms print their own wording. The
// H3 build uses the untouched shared string, so its image text stays
// byte-identical; the H616 build must not print "ICC_SRE set", because on
// this SoC that register does not exist (GIC-400 attached, GICCDISABLE HIGH -
// see _reset below), see the string block at the end of this file.
#ifdef AWBM_PLATFORM_h616
	#define MSG_CP15_DONE .Lmsg_cp15_done_h616
#else
	#define MSG_CP15_DONE .Lmsg_cp15_done
#endif


.global _reset
_reset:
	early_msg .Lmsg_reset_entry
cpsid if

// Switch to System Mode (same as User, but with privileged access)
cps #0x1f

MRC p15,0,r0,c1,c0,2    // Read CP Access register
ORR r0,r0,#0x00f00000   // Enable full access to NEON/VFP (Coprocessors 10 and 11)
MCR p15,0,r0,c1,c0,2    // Write CP Access register
ISB
MOV r0,#0x40000000      // Switch on the VFP and NEON hardware
VMSR FPEXC,r0            // Set EN bit in FPEXC

#ifdef AWBM_PLATFORM_h616
// Cortex-A53: ACTLR (c1,c0,1) is left at its reset value 0.
//
// The H3 build sets bit 6 ("SMP", mmu.c), which does not exist on
// the A53. The A53 coherency-related bits are IS (4, "Input coherency
// Disable"), CC (7, "Cache broadcast Control") and AMP (8, "Enable
// Multi-core interruption Processing"), and they are all *anti*-coherency
// settings for asymmetric configurations: IS = 1 stops the core from
// responding to snoop requests (its L1 caches then go stale when a peer core
// writes), CC = 1 disables the cache-line fill broadcast / L2 eviction
// messages, AMP = 1 keeps the core out of the SMP interrupt/SEV-SEVL
// machinery. Setting them turns a 4-core cluster
// into 4 uniprocessors, which breaks every shared data structure of this
// framework (tasks[], spinlocks, tick_counter, printf buffers, DMA
// descriptors in the cached region, ...).
// Reset value 0 = input coherency enabled, cache broadcast enabled, SMP
// interrupt processing enabled - exactly what a symmetric configuration
// needs. (ARM Cortex-A53 TRM, "Auxiliary Control Register, ACTLR".)

// Let EL1 use the generic timer (CNTPCT is readable through "mrrc ... c14"
// only with CNTKCTL.EL1PCTEN set).
MOV r0, #3              // EL1PCEN | EL1PCTEN
MCR p15, 0, r0, c14, c1, 0

// No GIC access here: the H616 has a GIC-400, i.e. a GICv2 implementation
// with a memory-mapped Distributor at 0x03021000 and a memory-mapped CPU
// interface at 0x03022000 (H616 manual 2.2.6.4 / 3.8, which refers to "the
// GIC PL400 technical reference manual and ARM GIC Architecture
// Specification V2.0"; linux-6.1.55/arch/arm64/boot/dts/allwinner/
// sun50i-h616.dtsi: compatible = "arm,gic-400", reg = <0x03021000 0x1000>,
// <0x03022000 0x2000>, ...). install_ivt() drives the GIC through those
// registers, exactly like the H3 path of interrupts.c does on the H3's
// GIC-400.
// The core's CP15 "ICC_*" rows are NOT the interface of that controller:
// they are the GICv3/GICv4 CPU interface of the Cortex-A53 (DDI 0500J ch. 9
// "This interfaces with an external GICv3 or GICv4 interrupt distributor
// component", Table 9-3 lists ICC_IAR1 c12/c12/0 ... ICC_SRE c12/c12/5), and
// DDI 0500J Table A-4 defines the configuration signal of that block as
// "GICCDISABLE: ... Drive this signal HIGH when using a legacy interrupt
// controller such as GIC-400 which does not support GICv3 or GICv4", which
// "at reset removes access to the memory-mapped and system GIC CPU Interface
// registers" (ch. 9). On this SoC the CP15 GIC registers therefore do not
// exist and every "mrc/mcr p15, ..., c12, c12, n" is an Undefined
// Instruction - at EL1 as well as at EL3. Nothing here touches them.

// The exception vector base of a core coming out of reset is 0, which is the
// read-only BROM on H616. Use VBAR instead; install_ivt() uses the same
// address.
ldr r0, =_ivt
MCR p15, 0, r0, c12, c0, 0

// U-Boot left its AArch64 page tables and enabled caches behind, so the
// caches can still hold dirty lines of the AArch64 world, including of the
// freshly loaded application. Getting them out takes the full set/way walk
// over all cache levels (CLIDR / CSSELR / CCSIDR loop) that lives in
// cache.S, and mmu_init() runs it from AArch32 EL1 right before it installs
// the new page tables. A single "MCR p15, 0, r0, c7, c14, 0" here is only
// one line of one way of one level, so it is not attempted.
//
// Not a reason, but a common misconception: cache maintenance is *not* a
// no-op while the MMU is off - "Cache maintenance instructions act on the
// target cache whether address translation is enabled or not. ... If a
// stage of translation is disabled, they use the flat address mapping"
// (DDI0487M G5.2.1.2), and set/way ops are not address-based at all.
//
// What this entry sequence does need is the I-cache and TLB invalidation
// below: the AArch64 world fetched its instructions and built its
// translations for a different address space, and on ARMv8 both
// invalidations are local to this PE (G4.4.7.7, D7.5.9.12), which is fine
// because every core runs this code for its own caches.
MCR p15, 0, r0, c7, c5, 0       // invalidate I-cache
MCR p15, 0, r0, c8, c7, 0       // invalidate all TLB entries
DSB
ISB
	early_msg MSG_CP15_DONE
#if AWBM_BOARD_EARLY_DEBUG
	// Does this core implement the CP15 GIC CPU interface at all? MPIDR
	// bits [31:28] are the "GIC CPU support" field of the Cortex-A53:
	// "0x0 GIC CPU interface is disabled, GICCDISABLE is HIGH.
	//  0x1 GIC CPU interface is enabled, GICCDISABLE is LOW."
	// (ARM Cortex-A53 TRM DDI 0500J, "Main ID register" / MPIDR).
	// The framework's H616 code assumes 0: the SoC attaches a GIC-400,
	// which is a "legacy interrupt controller ... which does not support
	// GICv3 or GICv4", so the core's ICC_* system registers are not
	// implemented and the interrupt controller is MMIO only (0x03021000 /
	// 0x03022000, interrupts.c). This line is the on-hardware check of
	// that assumption; a 1 here would mean the CP15 interface exists and
	// the ICC_* route would have to be revisited.
	early_msg .Lmsg_giccpu
	mrc	p15, 0, r0, c0, c0, 5	// MPIDR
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

#ifdef AWBM_PLATFORM_h616
// ABT / UND / FIQ mode stacks.
//
// The exception handlers in exceptions.c carry the GCC "interrupt"
// attribute, whose prologue pushes r0-r3, LR and SPSR to the stack of the
// *exception mode* the CPU entered. Those mode stacks are 0 after reset, so
// the pushes go to 0x0 - the read-only BROM on H616, a device: the writes
// are discarded, no fault is reported, and the handler then prints the
// contents of the BROM instead of the caller's frame. The IRQ stack is set
// by init_sp_irq() from startup.c; do the remaining modes here, before any
// exception can occur, from the areas reserved by linker_h616.ld.
ldr r0, =_exc_abt_sp
cps #0x17
mov sp, r0
ldr r0, =_exc_und_sp
cps #0x1b
mov sp, r0
ldr r0, =_exc_fiq_sp
cps #0x11
mov sp, r0
cps #0x1f
	early_msg .Lmsg_stacks_done
#endif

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
// The console UART (board.h AWBM_BOARD_UART_INDEX / _BASE_ADDR: uart0,
// 0x05000000 on H616, 0x01C28000 on H3) is expected to be set up by the stage
// that loaded this image: its pins muxed (H616 reference board PH0/PH1 mux 2,
// H3 uart.c PA4/PA5 mux 2), 115200 8N1, divisor 13 from the 24 MHz
// oscillator. Emitting a byte is then a poll of LSR[5] (THRE) at
// UART_BASE+0x14 and a write to THR at +0x0000, the same registers uart.c
// uses: the Sunxi UART is the same IP block on both SoCs, THR at offset 0
// ("UART Transmit Holding Register", H3 datasheet 8.3.5.2, H616 manual
// 9.2.6.2: "Data should only be written to the THR when the THR Empty (THRE)
// bit (LSR[5]) is set") and LSR at offset 0x14 (H3 8.3.5.10, H616 9.2.6.10).
// A console whose pins are not muxed simply drops the bytes, see below.
//
// NO STACK: _reset is entered with SP = 0 (SRAM A1 is only loaded later in
// the function) and a released secondary core reaches start_secondary before
// its stack pointer is read from _smp_secondary_sp, so the routines use the
// link register only and keep their loop state in registers. r0-r4 and r12
// are clobbered; every caller keeps its live value in r5 (the core ID), which
// nothing here touches.
//
// Every wait is bounded (1<<20 iterations - milliseconds against the 87 us a
// 115200 baud byte needs), so a console that is not ready drops the byte and
// the boot continues; a boot trace must never be able to stop a boot.
//
// The MMU and the caches are off here (the shim cleared M/C/I), so the
// literal pool and the strings below are plain physical addresses. ".ltorg"
// flushes the pools of the "ldr r0, =<label>" calls of the markers at a point
// that is certainly inside the +-4096 byte PC-relative load range.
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
					// reach of the bl below: "bx lr" at the
					// end of this routine returns to the
					// instruction behind the bl *inside*
					// the loop, exactly like the early_puts
					// bug above. r6 and r7 are used nowhere
					// else in this file, and r5 - which the
					// secondary-core paths park the core ID
					// in across the printers - is preserved.
1:	ldr	r3, =early_hexchars	// reloaded every round: early_putc
					// clobbers r3 (and r1, r2), so a table
					// pointer kept across the bl below would
					// turn digits 2..8 into garbage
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
	.asciz	"\r\n[sunxi-boot] AArch32 _reset, entered by the loader (SPL, U-Boot + shim)\r\n"
#ifndef AWBM_PLATFORM_h616
	// The H3 wording of the CP15 marker, guarded: the H616 build selects
	// .Lmsg_cp15_done_h616 below through the MSG_CP15_DONE macro and would
	// only carry this string as dead weight (an unreferenced .asciz inside
	// .text is not collected). The guard is preprocessor-only, so the H3
	// image text stays byte-identical, as 17 demands, and the H3 build
	// keeps printing its own line.
.Lmsg_cp15_done:
	.asciz	"[sunxi-boot] CPACR/FPEXC/CNTKCTL/ICC_SRE/VBAR set, I-cache+TLB invalidated\r\n"
#endif
#ifdef AWBM_PLATFORM_h616
	// Two H616-only strings, guarded because this string block is not
	// platform-specific and the H3 image text must stay byte-identical
	// (17). Both are selected by a macro / a guarded marker, not by an
	// #ifdef at the use site.
	//
	// 1. The H616 wording of the CP15 marker. "ICC_SRE" is not part of the
	//    H616 boot sequence any more: the H616 GIC is a GIC-400 (GICv2)
	//    driven by MMIO, the core's CP15 ICC_* set is tied off by
	//    GICCDISABLE, so writing it is an Undefined Instruction (see
	//    _reset above and 27.1 of AGENT_PROGRESS.txt). The console must
	//    not claim the opposite - a line naming ICC_SRE is exactly what
	//    invites the next reader to add that write back. The H3 build keeps
	//    printing the .Lmsg_cp15_done above (H3-only since this guard), and
	//    MSG_CP15_DONE picks this one for the H616.
.Lmsg_cp15_done_h616:
	.asciz	"[sunxi-boot] CPACR/FPEXC/ACTLR/CNTKCTL/VBAR set, GIC-400 left to MMIO, I-cache+TLB invalidated\r\n"
	//
	// 2. The report of the core's GIC CPU interface configuration
	//    (MPIDR[31:28], see the marker in _reset): the on-hardware check
	//    of the GIC-400 assumption.
.Lmsg_giccpu:
	.asciz	"[sunxi-boot] MPIDR[31:28] GIC CPU support = 0x"
.Lmsg_giccpu_tail:
	.asciz	" (0 = core GIC CPU interface disabled, GIC-400 -> MMIO only)\r\n"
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
	.asciz	"\r\n[sunxi-boot] secondary core reset in AArch32 EL3, id "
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
// Deliberately placed in the uncached region: linker_h616.ld puts the
// "UNCACHED" section at 0x41000000 and mmu.c maps that range
// Normal-Non-cacheable. A released core reads its stack pointer in
// start_secondary() *before* mmu_init(), i.e. with the MMU and the D-cache
// disabled, so that load goes straight to DRAM. A cached location (.text, as
// on H3) would be served from the writing core's dirty cache line, and the
// secondary core would read the stale initial value 0 - it would then use
// the read-only BROM at 0x0 as its stack.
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
// smp.c refers to this symbol: it is the AArch32 entry point that a released
// core reaches - the ERET target of the AArch32 EL3 entry code below (smp.c
// releases the cores with C0_CTRL_REG0.AA64NAA32 = 0, i.e. in AArch32 EL3).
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
	MRC p15,0,r0,c1,c0,2
	ORR r0,r0,#0x00f00000
	MCR p15,0,r0,c1,c0,2
	MOV r0,#0x40000000
	VMSR FPEXC,r0
	ISB

	// ACTLR (c1,c0,1) stays at its reset value 0 - see the comment in the
	// primary-core entry: the Cortex-A53 bits IS (4) / CC (7) / AMP (8)
	// disable snoop response, cache broadcast and SMP interrupt
	// processing, i.e. they must be 0 for a coherent cluster.

	MOV r0, #3
	MCR p15, 0, r0, c14, c1, 0
	ISB

	// No CP15 GIC access on this core: with the H616's GIC-400 the
	// Cortex-A53 GIC CPU interface is disabled (GICCDISABLE HIGH, DDI
	// 0500J Table A-4), so its "ICC_*" system registers are Undefined
	// Instructions here as well - see the primary-core entry above for
	// the full reasoning. The interrupt controller is MMIO only.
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
	// ABT / UND / FIQ mode stacks (see the primary-core entry). Done here
	// as well: SP_abt/SP_und/SP_fiq are banked registers and every core
	// starts with them at 0. The memory behind them is shared between the
	// cores - acceptable for a debug aid (two cores aborting at the same
	// time would interleave their frames). Return to Supervisor mode
	// (0x13), the mode the EL3 entry code below returns to (SPSR_EL3).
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
	// _smp_startup_secondary(int cpuid) takes its argument in r0, and the
	// markers above (and, on H616, the exception-stack block) overwrite
	// r0, so the core ID is restored from r5 (the register it was parked
	// in) here. Without this every secondary core reports the cpuid of
	// whatever the last console byte was and indexes the task table out of
	// bounds.
	mov r0, r5		// cpuid argument
	b _smp_startup_secondary
#if AWBM_BOARD_EARLY_DEBUG
	.ltorg			// literal pool for this fragment of .text
#endif

#ifdef AWBM_PLATFORM_h616
// H616: entry point of a secondary core that smp.c has just released.
//
// smp.c programs C0_CPUX_CFG RVBARADDRn_L (0x40 + n*8) and releases the
// core from reset with C0_CTRL_REG0.AA64NAA32 = 0, which is both the reset
// default (CTRL_REG0 resets to 0x80000000) and what the framework wants, so
// the core comes out of reset in AArch32 (Monitor mode = EL3) and starts
// executing here. Manual 3.2.5.2: bits[27:24] "AA64Naa32 ... 0: AArch32,
// 1: AArch64, sampled only during reset of the processor"; ARM DDI0487M:
// RMR_EL3.AA64 selects the boot state and "execution starts at the
// IMPLEMENTATION DEFINED reset vector address of the specified Execution
// state", and the AArch32 Reset pseudocode takes that vector for a core with
// EL3 (MVBAR if MVBAR[0] is set, otherwise the SoC-provided vector) - here
// the RVBARADDR register. u-boot's arch/arm/mach-sunxi/rmr_switch.S states
// the same from practice: "All 64-bit capable Allwinner SoCs reset in
// AArch32 (and continue to execute the Boot ROM in this state)".
//
// The die revision only decides *which* register the address is written to:
// on a die revision 2 part smp.c writes it to CPU_SUBSYS_CFG 0x08100000 +
// 0x40 + n*8 and clears bit0 of that block's per-core control register
// (+0x20 + n*4, 0 = AArch32) instead of C0_CPUX_CFG's AA64NAA32 field, so
// the core still comes out of reset in AArch32 EL3 at the address below and
// this entry code needs no die-revision case.
//
// Being in AArch32 already, the EL3 -> EL1 hand-off is the plain AArch32 one
// the SPL uses (h616_spl_head.S, spl_enter_el1_svc), so no AArch64
// instruction is needed anywhere in this file. An AArch64 entry point is
// what an AArch64 EL3 firmware asks for by setting AA64NAA32 = 1 (Trusted
// Firmware-A's PSCI CPU_ON does exactly that) - a software choice, not a
// property of the H616.
//
// The address of this entry is written to RVBARADDRn_L, which implements
// bits [31:5] only (ARM DDI 0464F Cortex-A53 TRM, "Reset Vector Base Address
// Register": the reset vector is 32-byte aligned). ".align 4" (16 bytes) is
// not enough - the value in RVBAR would then be this address with bit 5
// lost, i.e. the core would start in the middle of the entry code.
	.align 5
	.globl _smp_trampoline_a32
_smp_trampoline_a32:
	// No stack: a core that has just come out of reset has SP = 0, so
	// nothing here may push, and the console printers below are stack-
	// free leaf routines with bounded waits.
#if AWBM_BOARD_EARLY_DEBUG
	// Marker, printed at EL3 right after the reset: this is the
	// assumption the release sequence in smp.c makes, and on hardware it
	// separates "core never released" from "released, reached EL3, then
	// took an exception". ADR, not the early_msg macro's
	// "ldr r0, =label": the literal pool of such a load cannot be
	// flushed inside the executable code below, and ADR's +-4096
	// byte range reaches the string block above.
	adr	r0, .Lmsg_trampoline_a32
	bl	early_puts
	mrc	p15, 0, r0, c0, c0, 5	// MPIDR
	and	r0, r0, #3		// core ID
	bl	early_puthex
#endif
	// NSACR (c1, c1, 2) = cp10 (bit 10) | cp11 (bit 11): enable Non-secure
	// access to the FPU
	mrc	p15, 0, r1, c1, c1, 2	// NSACR
	orr	r1, r1, #0x00000c00	// cp10 | cp11
	mcr	p15, 0, r1, c1, c1, 2	// writable at EL3 only

	// No GIC access at this EL3 hand-off either: the H616's interrupt
	// controller is a GIC-400 (GICv2) with a memory-mapped Distributor at
	// 0x03021000 and CPU interface at 0x03022000, and the Cortex-A53 GIC
	// CPU interface - the CP15 "ICC_*" rows of DDI 0500J Table 9-3 - is
	// disabled when such a "legacy interrupt controller such as GIC-400
	// which does not support GICv3 or GICv4" is attached (GICCDISABLE is
	// driven HIGH, which "removes access to the memory-mapped and system
	// GIC CPU Interface registers", DDI 0500J Table A-4 / ch. 9). Every
	// "mrc/mcr p15, ..., c12, c12, n" is therefore an Undefined
	// Instruction here, at EL3 as well as at EL1, and it is the encoding
	// class that made the SPL's hand-off fault at 0x201d8 (the "mcr p15,
	// 6, r0, c12, c12, 5" this trampoline used to carry faults on this
	// core exactly like the op1 = 0 form). The application drives the
	// interrupt controller through MMIO (interrupts.c, install_ivt());
	// leaving EL3 needs no interrupt-controller state, only SCR, SPSR and
	// the return address below.
	// SCR_EL3 (S3_0_C1_C1_0) = NS (bit 0, the framework is the Non-secure
	// world) | RES1 (bit 6); RW (bit 10) = 0 -> AArch32 at EL1, HCE (bit
	// 8) = 0 -> no AArch32 HYP mode, SMD (bit 7) = 0 -> an ERET to
	// AArch32 is allowed.
	mov	r0, #0x41
	mcr	p15, 0, r0, c1, c1, 0
	// SPSR = 0x1d3: return to AArch32 (M[4]) at EL1h Supervisor mode (0x13)
	// with IRQ and FIQ masked - the state _reset starts in.
	mov	r0, #0x1d3
	// Written with the MSR, not with "mcr p15, 6, r0, c4, c2, 0": in AArch32
	// the SPSR is not a CP15 register (DDI 0487 G8.2.128 "Accessing SPSR" -
	// "SPSR can be read using the MRS instruction and written using the MSR
	// (register) or MSR (immediate) instructions", and the G7.3 encoding
	// space index has no SPSR row), so that MCR is unallocated, the same
	// class of Undefined Instruction as the CP15 GIC write this
	// trampoline used to carry. In
	// Monitor mode - AArch32 EL3 - the current-mode SPSR is SPSR_mon
	// (DDI 0487 G8.2.133: "SPSR_mon is only accessible in EL3 modes other
	// than Monitor mode"), which is the register the eret below restores
	// PSTATE from.
	msr	spsr_cxsf, r0
	// The AArch32 secondary entry point. A PC-relative LDR of the word
	// below, so no shift of a symbol is involved: that is the relocation
	// a ".word (label >> 16)" of the AArch64 form could not express,
	// which made it resolve to a section offset.
	ldr	r0, .Lsmp_sec_entry
	// The address the eret below returns to goes into R14 (the link
	// register of Monitor mode = AArch32 EL3): an AArch32 ELR exists
	// only as ELR_hyp, ERET taken in a mode other than Hyp returns to
	// LR (DDI 0487 F5.1.52 / G1.15.1.1), and ELR_EL3 (DDI 0487 C5.2.7)
	// has only 64-bit MRS/MSR encodings. An AArch32 MRRC/MCRR of c13 is
	// not a defined encoding, so it must not be introduced here. R14 is
	// free at this point: the debug marker's bl calls above are done, and
	// the core has no caller.
	mov	r14, r0		// R14_mon = the address the eret returns to
	// start_secondary expects the core ID in r0 (the AArch32 argument
	// register), so MPIDR[1:0] is read again here (the LDR above used
	// r0).
	mrc	p15, 0, r0, c0, c0, 5	// MPIDR
	and	r0, r0, #3
	isb				// let the EL3 register writes take effect
	eret
	.align 2
.Lsmp_sec_entry:
	.word	start_secondary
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