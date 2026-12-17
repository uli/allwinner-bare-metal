// SPDX-License-Identifier: MIT
//
// AArch64 reset entry of a released H616 core (Cortex-A53).
//
// The H616 only hands a released core a reset address while it is released in
// AArch64: RVBARADDRn_L/H (manual 3.2.5.6) and the Cortex-A53's RVBARADDRx
// input are documented "for executing in 64-bit state (AArch64)", so a core
// released in AArch32 starts at 0, the read-only BROM. smp_h616.c therefore
// sets AA64Naa32, points RVBARADDRn at this blob (copied to Non-cacheable
// DRAM) and releases the reset; the core comes out of reset here, at
// AArch64 EL3, with the MMU, the caches and the interrupts off.
//
// The blob performs every EL3 part of boot.S's el3_handover_to_el1 and ends
// in the same state: an ERET with SPSR_EL3.M[4:0] = 0b10011 and SCR_EL3.RW = 0
// enters Non-secure AArch32 EL1, whose entry is boot.S's _smp_trampoline_a32.
//
// The blob is assembled by the aarch64 toolchain (configure.sh's a64_* rules),
// objcopy'd to a raw image and linked into the AArch32 application as data;
// smp_h616.c copies it to memory, so it is position independent (adr only)
// and contains no relocation.
//
// The blob is its own exception vector table (VBAR_EL3 = blob base, so the
// copy is 2KB-aligned). A core comes out of reset with PSTATE.SP = 1
// (AArch64_TakeReset, DDI0487M), so exceptions taken to EL3 use the "Current
// EL with SPx" group at VBAR_EL3 + 0x200..0x380, not the 0x000..0x180 group;
// both are filled. Data and code live at 0x400 and above, out of the vector
// space.

// board.h is assembly-safe; smp_a64_trampoline.h is the layout that
// smp_h616.c patches.
#include "smp_a64_trampoline.h"

	.text
	.p2align 11
.Lblob:
	.org	SMP_A64_VECTOR_OFF
	b	.Lhalt			// Current EL, SP0: sync
	.org	SMP_A64_VECTOR_OFF + 0x80
	b	.Lhalt			// IRQ
	.org	SMP_A64_VECTOR_OFF + 0x100
	b	.Lhalt			// FIQ
	.org	SMP_A64_VECTOR_OFF + 0x180
	b	.Lhalt			// SError
	.org	SMP_A64_VECTOR_SPX_OFF
	b	.Lhalt			// Current EL, SPx: the group a reset core uses
	.org	SMP_A64_VECTOR_SPX_OFF + 0x80
	b	.Lhalt
	.org	SMP_A64_VECTOR_SPX_OFF + 0x100
	b	.Lhalt
	.org	SMP_A64_VECTOR_SPX_OFF + 0x180
	b	.Lhalt

	.org	SMP_A64_A32_ENTRY_OFF
	.quad	0			// AArch32 EL1 entry, written by smp_h616.c

	.org	SMP_A64_CODE_OFF	// the value smp_h616.c writes to RVBARADDRn_L
	adr	x5, .Lblob
	ldr	x4, [x5, #SMP_A64_A32_ENTRY_OFF]
	// A stray exception before the ERET must not run off into the data;
	// give the blob a writable stack and park the vector handlers in WFI.
	add	x10, x5, #SMP_A64_SIZE
	mov	sp, x10
	adr	x1, .Lblob
	msr	vbar_el3, x1
	isb
	// CPUECTLR.SMPEN: the L1 data caches are not coherent with the other
	// cores until this bit is set (Cortex-A53 TRM DDI0500J 4.5.77).
	mrs	x1, S3_1_C15_C2_1
	orr	x1, x1, #0x40
	msr	S3_1_C15_C2_1, x1
	isb
	// NSACR is AArch32-only; at AArch64 EL3 its cp10/cp11 read 1 already.
	// CPTR_EL3.TFP must be 0 or Non-secure EL1 FP/SIMD traps to EL3.
	mrs	x1, S3_6_C1_C1_2
	bic	x1, x1, #0x400
	msr	S3_6_C1_C1_2, x1
	isb
	// ACTLR_EL3 lets Non-secure EL1 reach CPUECTLR (bit 1) and CPUACTLR (bit 0).
	mov	x1, #3
	msr	S3_6_C1_C0_1, x1
	// Prime this core's GIC-400 CPU interface from EL3: its Non-secure view
	// resets masked (IHI0048B 4.4.2, 4.4.6).
	mov	w1, #0x2000
	movk	w1, #0x0302, lsl #16	// 0x03022000 = GICC_CTLR
	mov	w2, #3			// EnableGrp0 | EnableGrp1
	str	w2, [x1]
	mov	w2, #0xff
	str	w2, [x1, #4]		// GICC_PMR
	mov	x1, #0x1d3		// SPSR: AArch32 EL1h Supervisor, A|I|F masked
	mov	x2, #0x41		// SCR: NS | RES1(6), RW = 0 -> AArch32 EL1
	msr	spsr_el3, x1
	msr	elr_el3, x4
	msr	scr_el3, x2
	isb
	eret

.Lhalt:
	wfi
	b	.Lhalt

	// Fixes the blob size; the assembler rejects this line if the code
	// above has grown past SMP_A64_SIZE.
	.org	SMP_A64_SIZE
