// AArch32 reset entry.
//
// H3: entered in Supervisor mode by the SPL, MMU and caches off.
//
// H616: entered in Supervisor mode (EL1) by the AArch64 -> AArch32 shim
// (aarch64_shim.S) after U-Boot; the MMU, the caches, and the generic timer
// are still running with U-Boot's AArch64 setup, so they have to be taken
// down and rebuilt (see mmu_init()).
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
// board.h is included for the two console knobs only. It is safe here: the
// H3 branch of board.h is a single #define, and in the H616 branch the
// "#include "ports.h"" and the static inline LED helpers are inside
// "#if !AWBM_BOARD_ASSEMBLY_TRANSLATION" (that macro covers __ASSEMBLER__,
// which is what gcc defines for a .S file, and __ASSEMBLY__, the Linux
// spelling - __ASSEMBLY__ alone does NOT work with this toolchain). The C
// translation of board.h is unchanged.

#include "board.h"  // AWBM_BOARD_EARLY_DEBUG, AWBM_BOARD_UART_BASE_ADDR

#if defined(AWBM_PLATFORM_h616) && AWBM_BOARD_EARLY_DEBUG
	// h616_msg <label> - print one message; clobbers r0 and r14.
	.macro	h616_msg text
	ldr	r0, =\text
	bl	h616_early_puts
	.endm
#else
	// H3 (behaviour must stay identical) and the silent configuration:
	// the marker disappears completely.
	.macro	h616_msg text
	.endm
#endif


.global _reset
_reset:
	h616_msg .Lmsg_reset_entry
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

// GICv2.1 (the H616 has a GIC-400): the CPU interface system registers
// (ICC_IAR1, ICC_EOIR1, ICC_PMR, ...) cannot be accessed at all - such an
// access generates an Undefined Instruction exception - until the System
// Register Enable bit is set. EL3 has to enable them for the lower exception
// levels as well (ICC_SRE_EL3.{SRE,Enable}); that is done by aarch64_shim.S
// and by the secondary-core trampoline below.
// DFB (bit 1) = 1 keeps the GIC from driving the FIQ input signal directly
// (FIQ bypass) for group 0 interrupts, which the framework does not use.
MRC p15, 0, r0, c12, c12, 5    // ICC_SRE
ORR r0, r0, #3                 // SRE (bit 0) | DFB (bit 1)
MCR p15, 0, r0, c12, c12, 5
ISB

// The exception vector base of a core coming out of reset is 0, which is the
// read-only BROM on H616. Use VBAR instead; install_ivt() uses the same
// address.
ldr r0, =_ivt
MCR p15, 0, r0, c12, c0, 0

// U-Boot left its AArch64 page tables and enabled caches behind. The dirty
// cache lines (including the freshly loaded application) have already been
// written back by the AArch64 shim: set/way cache maintenance is only
// guaranteed to work at the exception level that owns the caches, and
// "MCR p15,0,r0,c7,c14,0" cleans one single set/way, so there is nothing
// useful to do here (the MMU is off). mmu_init() runs the full set/way loop
// from cache.S before it installs the new page tables.
MCR p15, 0, r0, c7, c5, 0       // invalidate I-cache
MCR p15, 0, r0, c8, c7, 0       // invalidate all TLB entries
DSB
ISB
	h616_msg .Lmsg_cp15_done
#endif

MRC p15, 0, r0, c0, c0, 5
and r0, r0, #3
#ifdef JAILHOUSE
CMP r0, #1
#else
CMP r0, #0
#endif
BNE start_secondary

#ifdef JAILHOUSE
mov sp, #0xf000
#elif defined(AWBM_PLATFORM_h616)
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
	h616_msg .Lmsg_stacks_done
#endif

bl init_bss
movw r0, #0x4541
movt r0, #0xc0de
ldr r1, 1f
str r0, [r1]

h616_msg .Lmsg_bss_done
b startup

1: .word __stack_chk_guard

#ifdef AWBM_PLATFORM_h616
#if AWBM_BOARD_EARLY_DEBUG
// ---------------------------------------------------------------------------
// Early console of the H616 boot path (AWBM_BOARD_EARLY_DEBUG in board.h).
//
// U-Boot configured the console UART and its pins (board.h AWBM_BOARD_UART_*:
// uart0 = PH0/PH1 mux 2, 115200 8N1, divisor 13 from the 24 MHz oscillator),
// so emitting a byte is a poll of LSR[5] (THRE) at UART_BASE+0x14 and a write
// to THR at +0x0000 - the same registers uart.c uses (manual 9.2.6.2 says
// "Data should only be written to the THR when the THR Empty (THRE) bit
// (LSR[5]) is set"; 9.2.6.10 is LSR).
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

// h616_early_putc - r0 = byte to send.
h616_early_putc:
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

// h616_early_puts - r0 = pointer to a NUL-terminated string.
h616_early_puts:
	mov	r4, r0
1:	ldrb	r0, [r4], #1
	cmp	r0, #0
	bxeq	lr
	bl	h616_early_putc
	b	1b

// h616_early_puthex - r0 = value, printed as 8 upper-case hex digits.
h616_early_puthex:
	mov	r4, r0
	mov	r12, #28
1:	ldr	r3, =h616_hexchars	// reloaded every round: h616_early_putc
					// clobbers r3 (and r1, r2), so a table
					// pointer kept across the bl below would
					// turn digits 2..8 into garbage
	mov	r0, r4, lsr r12
	and	r0, r0, #0xf
	ldrb	r0, [r3, r0]
	bl	h616_early_putc
	sub	r12, r12, #4
	cmp	r12, #0
	bge	1b
	bx	lr

h616_hexchars:
	.ascii	"0123456789ABCDEF"

	.align	2
.Lmsg_reset_entry:
	.asciz	"\r\n[sunxi-boot] AArch32 _reset, entered by the loader (SD-boot SPL / AArch64 shim)\r\n"
.Lmsg_cp15_done:
	.asciz	"[sunxi-boot] CPACR/FPEXC/CNTKCTL/ICC_SRE/VBAR set, I-cache+TLB invalidated\r\n"
.Lmsg_stacks_done:
	.asciz	"[sunxi-boot] SVC/ABT/UND/FIQ stacks set\r\n"
.Lmsg_bss_done:
	.asciz	"[sunxi-boot] bss cleared -> startup()\r\n"
.Lmsg_secondary:
	.asciz	"\r\n[sunxi-boot] secondary core "
.Lmsg_secondary_tail:
	.asciz	" (AArch32 EL1) -> _smp_startup_secondary\r\n"
	.ltorg
#endif	// AWBM_BOARD_EARLY_DEBUG
#endif	// AWBM_PLATFORM_h616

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
// "UNCACHED" section at 0x4a000000 and mmu.c maps that range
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
// core reaches - the ERET target of the AArch64 trampoline below (smp.c
// releases the cores with C0_CTRL_REG0.AA64NAA32 = 1, i.e. in AArch64 EL3).
.globl start_secondary
#endif
start_secondary:
#ifdef AWBM_PLATFORM_h616
	mov r5, r0		// save core ID (see above)
	h616_msg .Lmsg_secondary
	mov r0, r5
	bl h616_early_puthex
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

	// GICv2.1 CPU interface system registers (see the primary-core entry
	// above); ICC_SRE_EL3.{SRE,Enable} is set by the trampoline below.
	MRC p15, 0, r0, c12, c12, 5    // ICC_SRE
	ORR r0, r0, #3                 // SRE | DFB
	MCR p15, 0, r0, c12, c12, 5
	ISB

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
	// (0x13), the mode the AArch64 trampoline entered this core in.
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
	h616_msg .Lmsg_secondary_tail
#ifdef AWBM_PLATFORM_h616
	// _smp_startup_secondary(int cpuid) takes its argument in r0, and both
	// the exception-stack block above and the marker just above overwrite
	// r0, so the core ID is restored from r5 (the register it was parked
	// in) here. Without this every secondary core reports the cpuid of
	// whatever _exc_fiq_sp happens to be and indexes the task table out of
	// bounds.
	mov r0, r5		// cpuid argument
#endif
	b _smp_startup_secondary
#if defined(AWBM_PLATFORM_h616) && AWBM_BOARD_EARLY_DEBUG
	.ltorg			// literal pool for this fragment of .text
#endif

// H616: AArch64 trampoline for released secondary cores.
//
// The H616 boots in AArch64 (u-boot is 64-bit), so a core released via
// C0_RST_CTRL (RVBAR) comes out of reset in AArch64 EL3. This trampoline
// switches the core to AArch32 SVC mode (EL1) and jumps to the AArch32
// secondary entry point (start_secondary above).
//
// The AArch32 assembler cannot emit AArch64 instructions, so they are
// hand-encoded from the ARMv8 encodings:
// The address of this trampoline is written to the Cortex-A53
// RVBARADDRn_L registers, which implement bits [31:5] only (ARM DDI 0464F
// Cortex-A53 TRM, "Reset Vector Base Address Register": the reset vector is
// 32-byte aligned). ".align 4" (16 bytes) is not enough - the value stored
// in RVBAR would then be the trampoline address with bit 5 lost, i.e. the
// core would start in the middle of the trampoline.
	.align 5
	.globl _smp_trampoline_a64
_smp_trampoline_a64:
	// ICC_SRE_EL3 (S3_6_C12_C12_5): SRE (bit 0) = 1 -> the GICv2 CPU
	// interface system registers are enabled, DFB (bit 1) = 1 -> no FIQ
	// bypass, Enable (bit 4) = 1 -> the SRE fields of the lower exception
	// levels (ICC_SRE_EL2 / ICC_SRE_EL1) are accessible and effective.
	// Without this every "mrc/mcr p15, 0, ..., c12, c12, n" (ICC_IAR1,
	// ICC_EOIR1, ICC_PMR, ICC_IGRPEN1) of the AArch32 side would be an
	// Undefined Instruction exception.
	.word 0xd2800260	// movz x0, #0x13	(SRE | DFB | Enable)
	.word 0xd51ecca0	// msr icc_sre_el3, x0
	.word 0xd5033fdf	// isb
	// SCR_EL3 (DDI0487 D24.2.168): NS (bit 0) = 1, RES1 (bit 6) = 1,
	// RW (bit 10) = 0 -> AArch32 at EL1, HCE (bit 8) = 0 -> no AArch32
	// HYP mode, SMD (bit 7) = 0 -> AArch32 exception return allowed.
	.word 0xd2800820	// movz x0, #0x41
	// MSR (register) encoding (C6.2.289): 1101010100 L(0) 1 o0(1) op1 CRn CRm op2 Rt
	// SCR_EL3  = S3_6_C1_C1_0, SPSR_EL3 = S3_6_C4_C0_0, ELR_EL3 = S3_6_C4_C0_1
	.word 0xd51e1100	// msr scr_el3, x0
	.word 0xd2803a61	// movz x1, #0x1d3	// SPSR: AArch32 SVC, A/I/F masked
	.word 0xd51e4001	// msr spsr_el3, x1
	// ERET target: ADR (PC-relative), *not* MOVZ/MOVK with
	// (start_secondary >> 16).
	//
	// The MOVZ/MOVK encoding was broken: an expression that shifts a
	// symbol cannot be expressed as a link-time relocation (which can
	// only compute "S + A"), so the assembler resolves it by substituting
	// the offset of the symbol *within its section* - the only
	// symbol-dependent quantity a shift can be applied to at assembly
	// time. MOVZ/MOVK therefore loaded the section-relative offset of
	// start_secondary (a few KB), not its link address 0x49000000 +
	// offset, and every released secondary core took an exception at the
	// AArch64 EL3 vector table right after the ERET.
	//
	// ADR's immediate is the pure same-section difference
	// "target - address_of_the_ADR", which the assembler evaluates
	// exactly. Encoding (DDI0487 C6.2.7 ADR, sf = 0, op = 0):
	//   0 1 0 1 0 0 0 immlo(2) 1 0 0 0 0 0 immhi(19) Rd(5)
	//   = 0x10000000 | ((imm & 3) << 29) | (((imm >> 2) & 0x7ffff) << 5) | Rd
	// range +-1 MB. start_secondary lies a few hundred bytes *before*
	// this trampoline, so the offset is negative; taking the two's
	// complement fields as shown handles that. Both the label and this
	// instruction are 4-byte aligned, so immlo is always 0.
	.set sc_off, start_secondary - .
	.word 0x10000000 | ((sc_off & 3) << 29) | (((sc_off >> 2) & 0x7ffff) << 5) | 0
	.word 0xd51e4020	// msr elr_el3, x0
	.word 0xd5033fdf	// isb
	.word 0xd69f03e0	// eret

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