// SPDX-License-Identifier: MIT
/* Shared layout of the AArch64 secondary-core trampoline.
 *
 * The H616 only hands a released core a reset address when that core is
 * released in AArch64 state, so smp_h616.c copies the blob of
 * smp_a64_trampoline.S to memory, patches the AArch32 entry address into it
 * and points RVBARADDRn at it. smp_h616.c and the assembly file agree on the
 * offsets below.
 *
 * The blob doubles as its own AArch64 exception vector table: VBAR_EL3 has to
 * be 2KB-aligned, which fixes both the alignment smp_h616.c gives the copy
 * and the blob size. A core comes out of reset with PSTATE.SP = 1
 * (AArch64_TakeReset, DDI0487M), so exceptions taken to EL3 use the
 * "Current EL with SPx" group at VBAR_EL3 + 0x200..0x380, not the 0x000..0x180
 * group; the blob fills both. Data and code therefore live at 0x400 and above,
 * out of the vector space.
 */
#ifndef __SMP_A64_TRAMPOLINE_H
#define __SMP_A64_TRAMPOLINE_H

#define SMP_A64_VECTOR_OFF	0x00	// VBAR_EL3: Current EL, SP0: sync, +0x80 IRQ, +0x100 FIQ, +0x180 SError
#define SMP_A64_VECTOR_SPX_OFF	0x200	// VBAR_EL3: Current EL, SPx (reset state): same four groups
#define SMP_A64_A32_ENTRY_OFF	0x400	// .quad: AArch32 EL1 entry, written by smp_h616.c
#define SMP_A64_CODE_OFF	0x420	// AArch64 entry, the value written to RVBARADDRn
#define SMP_A64_SIZE		0x800	// 2KB: the VBAR_EL3 alignment requirement

#endif
