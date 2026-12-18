// The GIC driver shared by both platforms; the IRQ handler and the vector
// table setup are SoC-specific, see interrupts_h3.c / interrupts_h616.c.

#include <stdint.h>

#include "interrupts.h"
#include "util.h"

int irq_pending(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  if (gicd->ispendr[irq / 32] & (1 << (irq % 32)))
    return 1;
  return 0;
}

void irq_unpend(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  gicd->icpendr[irq / 32] = (1 << (irq % 32));
}

void __attribute__((weak)) hook_display_vblank(void)
{
}

// XXX: Something is really wrong here.
// Enabling _any_ interrupt enables all of them, and disabling them does not
// seem to have any effect. This is not much of a problem in practice
// because the device drivers silence the interrupts at the source, but
// something needs fixing here.

void irq_enable(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
#ifdef AWBM_PLATFORM_h616
  // Rewrite the value install_ivt() programmed: enabling one source must
  // not change the state of the distributor. Bit 1 EnableGrp1NS is the
  // enable of the group used here (see install_ivt()).
  gicd->ctlr = BIT(1) | BIT(0);
#else
#ifdef GDBSTUB
  gicd->ctlr = BIT(1) | BIT(0);
#else
  gicd->ctlr = BIT(1);
#endif
#endif	// AWBM_PLATFORM_h616
  gicd->igroupr[irq / 32] |= 1UL << (irq % 32);  // set to group 1
  gicd->isenabler[irq / 32] = 1UL << (irq % 32);
  gicd->itargetsr[irq]      = 1;  // target core 0
  gicd->ipriorityr[irq]     = 2;  // lower than FIQ
}

void irq_enable_fiq(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;

  irq_enable(irq);

  gicd->igroupr[irq / 32] &= ~(1UL << (irq % 32));  // set to group 0
  gicd->ipriorityr[irq] = 1;                        // higher than IRQ
}

void irq_disable(uint32_t irq)
{
  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  gicd->icenabler[irq / 32]      = 1 << (irq % 32);
}

void __attribute__((weak)) hook_data_abort(void)
{
  for (;;);
}
