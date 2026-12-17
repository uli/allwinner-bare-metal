// AArch32 reset entry.
//
// H3: entered in Supervisor mode by the SPL, MMU and caches off.
// H616: every loader enters here at AArch32 EL3 in Supervisor mode (0x13),
// MMU and caches off; _reset hands off to Non-secure EL1
// (el3_handover_to_el1), the state the framework is built for.
//
// The early-console printers use no stack (SP is 0 at entry) and bound every
// wait, so a dead console drops bytes instead of hanging the boot.

#include "board.h"  // AWBM_BOARD_EARLY_DEBUG, AWBM_BOARD_UART_BASE_ADDR

#if AWBM_BOARD_EARLY_DEBUG
	// early_msg <label> - print one console message. Clobbers r0-r4, r12,
	// r14; keep live values in r5.
	.macro	early_msg text
	ldr	r0, =\text
	bl	early_puts
	.endm
#else
	.macro	early_msg text
	.endm
#endif

// Per-platform CP15-done marker; the H616 wording omits "ICC_SRE", which does
// not exist on this SoC (GIC-400 by MMIO, GICCDISABLE HIGH; see _reset).
#ifdef AWBM_PLATFORM_h616
	#define MSG_CP15_DONE .Lmsg_cp15_done_h616
#else
	#define MSG_CP15_DONE .Lmsg_cp15_done
#endif

// el3_handover_to_el1 <target> - leave AArch32 EL3 and enter <target> at
// Non-secure EL1, the state the framework is built for. These EL3/Secure-only
// writes cannot be made by a Non-secure EL1 itself (NSACR, the GIC
// distributor/CPU interface, CPUECTLR.SMPEN). SP is 0: no stack, no literal
// pool. Clobbers r1-r4 and r14; keeps r0 (the secondary core ID).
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
	// Unconditional: every H616 loader enters at EL3. The SCR/SPSR/eret are
	// EL3-only, so entering at EL1 instead would fault.
#if AWBM_BOARD_EARLY_DEBUG
	// ADR: no stack / literal pool here, reach the string PC-relative.
	adr	r0, .Lmsg_el3_handover
	bl	early_puts		// clobbers r0-r4, r12 and r14, all dead
#endif
	el3_handover_to_el1 .Lreset_at_el1	// never returns
.Lreset_at_el1:
#endif
	early_msg .Lmsg_reset_entry

// Switch to System Mode (same as User, but with privileged access)
cps #0x1f

MRC p15,0,r0,c1,c0,2    // CPACR
ORR r0,r0,#0x00f00000   // Enable full access to NEON/VFP (Coprocessors 10 and 11)
MCR p15,0,r0,c1,c0,2    // CPACR
ISB
MOV r0,#0x40000000      // Switch on the VFP and NEON hardware
VMSR FPEXC,r0            // Set EN bit in FPEXC

#ifdef AWBM_PLATFORM_h616
// ACTLR (c1,c0,1) stays at its reset value 0: the A53 IS/CC/AMP bits are
// anti-coherency settings, wrong for a symmetric SMP cluster.

// CNTKCTL (c14,c1,0): open the generic timer counters to EL0 (DDI 0487M G8.7.15).
MOV r0, #3              // PL0PCTEN | PL0VCTEN
MCR p15, 0, r0, c14, c1, 0

// No CP15 GIC access here: the H616 uses a GIC-400 driven by MMIO
// (install_ivt), and the core's CP15 "ICC_*" registers are disabled by
// GICCDISABLE (DDI0500J Table A-4), so a c12/c12 access is Undefined.

// Reset VBAR is 0 = the read-only BROM; point it at _ivt (install_ivt uses the same).
ldr r0, =_ivt
MCR p15, 0, r0, c12, c0, 0

// The AArch64 loader used a different address space, so invalidate the I-cache
// and TLB here; the full D-cache clean is the set/way walk mmu_init() runs
// (cache.S). Both are local to this PE; every core runs this for its own caches.
MCR p15, 0, r0, c7, c5, 0       // invalidate I-cache
MCR p15, 0, r0, c8, c7, 0       // invalidate all TLB entries
DSB
ISB
	early_msg MSG_CP15_DONE
#if AWBM_BOARD_EARLY_DEBUG
	// ID_PFR1[31:28] "GIC CPU support" (DDI0500J): 0 = the core GIC CPU
	// interface is disabled (GICCDISABLE HIGH), as the attached GIC-400 implies.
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
// H616 stack: top of SRAM A1. 0x27f00 is not a valid A32 immediate, so build
// it with movw/movt.
movw sp, #0x7f00
movt sp, #0x2
#else
mov sp, #0xc000
#endif

// ABT / UND / FIQ mode stacks: the GCC "interrupt" handlers push to the stack
// of the mode they enter, which is 0 after reset (the writes would hit the
// read-only BROM). Set them here; the IRQ stack is set by init_sp_irq().
#ifdef AWBM_PLATFORM_h616
	// Areas reserved for this purpose by linker_h616.ld.
	#define EXC_ABT_SP _exc_abt_sp
	#define EXC_UND_SP _exc_und_sp
	#define EXC_FIQ_SP _exc_fiq_sp
#else
	// H3: the mode stacks go in the 0x1000-0x2000 SRAM window (1 KB each);
	// the IVT, SVC stack and page table occupy the rest.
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
// Early console (AWBM_BOARD_EARLY_DEBUG), used by the boot markers on both
// SoCs. NO STACK: _reset is entered with SP = 0, so these routines use only
// the link register and keep state in registers (r0-r4, r12 clobbered;
// callers keep live values in r5). Every wait is bounded, so a dead console
// drops bytes instead of hanging the boot.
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
	mov	r6, lr			// save lr; the bl below clobbers it
1:	ldrb	r0, [r4], #1
	cmp	r0, #0
	bxeq	r6			// return on the saved copy, not on lr
	bl	early_putc
	b	1b

// early_puthex - r0 = value, printed as 8 upper-case hex digits.
early_puthex:
	mov	r4, r0
	mov	r6, #8			// digit countdown
	mov	r7, lr			// save lr; the "bl" inside the loop clobbers it
1:	ldr	r3, =early_hexchars	// reload: early_putc clobbers r3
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
	// H3 wording; guarded so the H616 build does not carry the dead string.
.Lmsg_cp15_done:
	.asciz	"[sunxi-boot] CPACR/FPEXC/CNTKCTL/ICC_SRE/VBAR set, I-cache+TLB invalidated\r\n"
#endif
#ifdef AWBM_PLATFORM_h616
	// H616-only strings, guarded so they do not shift the H3 image layout.
.Lmsg_cp15_done_h616:
	.asciz	"[sunxi-boot] CPACR/FPEXC/ACTLR/CNTKCTL/VBAR set, GIC-400 left to MMIO, I-cache+TLB invalidated\r\n"
.Lmsg_giccpu:
	.asciz	"[sunxi-boot] ID_PFR1[31:28] GIC CPU support = 0x"
.Lmsg_giccpu_tail:
	.asciz	" (0 = core GIC CPU interface disabled, GIC-400 -> MMIO only)\r\n"
	// ADR reaches this label; its ARM-state offset must be word aligned.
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
	// Reached by ADR from the trampoline: must stay in .text within range.
	.align	2
.Lmsg_trampoline_a32:
	.asciz	"\r\n[sunxi-boot] secondary core at Non-secure AArch32 EL1, id "
	.ltorg
#endif	// AWBM_BOARD_EARLY_DEBUG

// VBAR implements bits [31:5], so the vector table must be 32-byte aligned.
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
// Secondary-core stack pointers, one word per core (index = core ID). In the
// uncached region on purpose: a released core reads these before mmu_init(),
// with the MMU and D-cache off, so a cached location could be answered from the
// writing core's dirty line and give the initial value 0.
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

// Entered from _reset with the core ID (MPIDR[1:0]) in r0. The setup below
// clobbers r0, so the ID is parked in r5 (callee-saved) for
// _smp_startup_secondary().
#ifdef AWBM_PLATFORM_h616
// AArch32 entry point a released core reaches: the AArch64 blob of
// smp_a64_trampoline.S ERETs here (cores are released in AArch64).
.globl start_secondary
#endif
start_secondary:
	mov r5, r0		// save core ID (see above)
	early_msg .Lmsg_secondary
	mov r0, r5
#ifdef AWBM_PLATFORM_h616
	// Secondary cores come out of reset with MMU/caches/FPU off and VBAR = 0
	// (the read-only BROM). The CP10/CP11 write works because the AArch64
	// blob's ERET granted this core NS EL1 FPU access via NSACR; with
	// cp10 = 0 the CPACR fields are RAZ/WI and "VMSR FPEXC" would fault.
	MRC p15,0,r0,c1,c0,2
	ORR r0,r0,#0x00f00000
	MCR p15,0,r0,c1,c0,2
	MOV r0,#0x40000000
	VMSR FPEXC,r0
	ISB

	// ACTLR stays at reset value 0 for a coherent cluster (primary-core entry).

	MOV r0, #3
	MCR p15, 0, r0, c14, c1, 0
	ISB

	// No CP15 GIC access: ICC_* disabled by GICCDISABLE (primary-core entry).
	ldr r0, =_ivt
	MCR p15, 0, r0, c12, c0, 0
	mov r0, r5		// restore core ID
#endif
#ifdef AWBM_PLATFORM_h616
	// Per-core stack pointer from the uncached array above (index = core ID;
	// MMU/caches still off, so the load reaches DRAM).
	ldr r1, =_smp_secondary_sp
	ldr sp, [r1, r5, lsl #2]
#else
	ldr sp, _smp_secondary_sp
#endif
#ifdef AWBM_PLATFORM_h616
	// ABT / UND / FIQ mode stacks are banked, so every core sets them. The
	// memory is shared between cores (a debug aid). Return to Supervisor (0x13).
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
	// Markers above clobber r0; restore the core ID from r5.
	mov r0, r5		// cpuid argument
	b _smp_startup_secondary
#if AWBM_BOARD_EARLY_DEBUG
	.ltorg			// literal pool for this fragment of .text
#endif

#ifdef AWBM_PLATFORM_h616
// H616: AArch32 entry point of a secondary core released by smp_h616.c. The
// core is released in AArch64 at the smp_a64_trampoline.S blob, whose ERET
// comes here at Non-secure AArch32 EL1. This entry runs at EL1: SCR, NSACR,
// SPSR and eret are EL3 registers and would fault here, so the AArch64 blob
// does every EL3 part of the hand-off.
	.align 5
	.globl _smp_trampoline_a32
_smp_trampoline_a32:
	// No stack: SP = 0 after reset, so nothing here may push. ADR reaches the
	// string block above without a literal pool.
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