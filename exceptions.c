#include "interrupts.h"
#include "uart.h"

void halt(void)
{
	uart_print("System halted.\r\n");
	for (;;);
}

#pragma GCC push_options
#pragma GCC optimize "-fno-stack-protector"

static inline void stack_dump(uint32_t *stack)
{
	uart_print("Dump from "); uart_print_uint32((uint32_t)stack);
	for (int i = 0; i < 16; ++i) {
		uart_print("\r\nSP+");uart_print_uint8(i);
		uart_print(" [");uart_print_uint32((uint32_t)&stack[i]);
		uart_print("]  ");
		uart_print_uint32(stack[i]);
	}
	uart_print("\r\n");
}

void __wrap___stack_chk_fail(void)
{
	register uint32_t *reg_sp asm("sp");
	register uint32_t *reg_lr asm("lr");
	uint32_t *saved_sp = reg_sp;
	uint32_t *saved_lr = reg_lr;
	uart_print("stack check failed\r\n");
	uart_print("LR ");
	uart_print_uint32((uint32_t)saved_lr);
	uart_print("\r\n");
	stack_dump(saved_sp);
	halt();
}

#pragma GCC pop_options

void __attribute__((interrupt("UNDEF"))) except_undef(void)
{
	register uint32_t *reg_sp asm("sp");
	register uint32_t reg_lr asm("lr");
	uint32_t *saved_sp = reg_sp;
	uint32_t lr = reg_lr, spsr;
	asm volatile("mrs %0, spsr" : "=r"(spsr));
	// The UNDEF prologue pushes the exception LR unmodified (the ABORT
	// ones pre-subtract 4); LR_und = faulting + 4, +2 for 16-bit Thumb,
	// and SPSR.T (bit 5) says which state the fault came from.
	uart_print("undefined instruction, INSN "); uart_print_uint32(lr - 4);
	uart_print(" SPSR "); uart_print_uint32(spsr); uart_print("\r\n");
	stack_dump(saved_sp);
	halt();
}

void __attribute__((interrupt("SWI"))) except_swi(void)
{
	register uint32_t *reg_sp asm("sp");
	uint32_t *saved_sp = reg_sp;
	uart_print("SWI");
	stack_dump(saved_sp);
	halt();
}

#ifdef AWBM_PLATFORM_h616
#pragma GCC push_options
#pragma GCC optimize ("no-stack-protector")
// Runs at AArch32 EL1 in Non-secure state: the mode stacks boot.S prepares
// make the "interrupt" prologue and stack_dump() safe, and the DFSR/DFAR/
// IFSR/IFAR "mrc" accesses are valid there.
// FSR is printed raw; with short descriptors (TTBCR.EAE = 0, mmu_init())
// FS[4:0] = bits[10,3:0], WnR = bit[11] (1 = write), CM = bit[13], FnV =
// bit[16], Domain = bits[9:5] (DDI0487M G8.2.47). FAR is only meaningful
// when FnV = 0; IFSR/IFAR use the same format. Codes reachable here:
// 0b00001 alignment, 0b00101 translation (L1), 0b01101 permission (L1),
// 0b01001 domain (L1), 0b01000 synchronous external abort (MMIO with
// nothing behind it); an *asynchronous* external abort reports 0b10110.
// No stack protector: this handler is the code that reports a smashed
// stack, and its "interrupt" frame must stay exactly as the ABI prescribes.
static void dump_abort(const char *what, uint32_t fsr, uint32_t far,
                       uint32_t lr, uint32_t spsr, uint32_t *sp)
{
	uart_print(what); uart_print("\r\n");
	uart_print("FSR  "); uart_print_uint32(fsr); uart_print("\r\n");
	uart_print("FAR  "); uart_print_uint32(far); uart_print("\r\n");
	// The GCC ABORT prologue already subtracted 4 from the exception LR,
	// which is PC + 8 in Abort mode: lr - 4 is the faulting instruction,
	// lr is the address the handler would return to.
	uart_print("PC   "); uart_print_uint32(lr - 4); uart_print("\r\n");
	uart_print("LR   "); uart_print_uint32(lr); uart_print("\r\n");
	uart_print("SPSR "); uart_print_uint32(spsr); uart_print("\r\n");
	stack_dump(sp);
}

void __attribute__((interrupt("ABORT"))) except_prefetch_abort(void)
{
	register uint32_t *reg_sp asm("sp");
	register uint32_t reg_lr asm("lr");
	uint32_t fsr, far, spsr;
	uint32_t *sp = reg_sp;
	uint32_t lr = reg_lr;
	asm volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(fsr));   // IFSR
	asm volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(far));   // IFAR
	asm volatile("mrs %0, spsr" : "=r"(spsr));
	dump_abort("prefetch abort", fsr, far, lr, spsr, sp);
	halt();
}

void __attribute__((interrupt("ABORT"))) except_data_abort(void)
{
	register uint32_t *reg_sp asm("sp");
	register uint32_t reg_lr asm("lr");
	uint32_t fsr, far, spsr;
	uint32_t *sp = reg_sp;
	uint32_t lr = reg_lr;
	asm volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(fsr));   // DFSR
	asm volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(far));   // DFAR
	asm volatile("mrs %0, spsr" : "=r"(spsr));
	dump_abort("data abort", fsr, far, lr, spsr, sp);
	hook_data_abort();
	halt();
}
#pragma GCC pop_options
#else
void __attribute__((interrupt("ABORT"))) except_prefetch_abort(void)
{
	uart_print("prefetch abort\r\n");
	halt();
}

void __attribute__((interrupt("ABORT"))) except_data_abort(void)
{
	asm("cps #0x13; cpsie if");
	hook_data_abort();
}
#endif	// AWBM_PLATFORM_h616

void __attribute__((interrupt("FIQ"))) except_fiq(void)
{
	uart_print("FIQ\r\n");
	halt();
}
