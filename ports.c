#include "ccu.h"
#include "ports.h"
#include "util.h"

#ifdef AWBM_PLATFORM_h616
// H616: the pin interrupt registers are in a separate block
// (Pn_INT_CFG0 = PIO_BASE + 0x200 + n * 0x20, n = 2,5,6,7,8), i.e. the
// stride is 0x20 per port index and not derived from the port base
// address as on H3. PORTL has its own interrupt registers in the R_PIO
// block, they are not handled here.
static volatile struct port_irq_registers *h616_eint_regs(uint32_t port_addr)
{
  uint32_t idx = (port_addr - PIO_BASE) / 0x24;

  return (volatile struct port_irq_registers *)(PIO_BASE + 0x200 + idx * 0x20);
}
#endif

void gpio_init()
{
#ifdef AWBM_PLATFORM_h3
  BUS_CLK_GATING2 |= (1 << 5);
  APB0_CLK_GATING |= (1 << 0);
#elif defined(AWBM_PLATFORM_h616)
  // The PIO block is on AHB1. The H616 manual documents the AHB1 clock
  // (PSI_AHB1_AHB2_CFG_REG, 3.3.5.46) but not its gate register; mainline
  // Linux uses CCU + 0x514 with bit 0 = AHB1, bit 5 = PIO. U-Boot has both
  // gates on (it uses the pinctrl/UART), and writing "1 = pass" is a no-op
  // if they are already set, so do it here to be independent of the boot
  // loader - accesses to a gated Allwinner module can stall the bus.
  PSI_AHB1_AHB2_GATING_REG |= BIT(0) | BIT(5);
#else
#error unknown platform
#endif
}

void set_pin_mode(uint32_t port_addr, uint32_t pin, uint32_t mode)
{
  volatile struct port_registers *port = (volatile struct port_registers *)port_addr;
  if (pin < 8) {
    port->cfg0 &= ~(7 << ((pin - 0) * 4));
    port->cfg0 |= (mode << ((pin - 0) * 4));
  } else if (pin < 16) {
    port->cfg1 &= ~(7 << ((pin - 8) * 4));
    port->cfg1 |= (mode << ((pin - 8) * 4));
  } else if (pin < 24) {
    port->cfg2 &= ~(7 << ((pin - 16) * 4));
    port->cfg2 |= (mode << ((pin - 16) * 4));
  } else {
    port->cfg3 &= ~(7 << ((pin - 24) * 4));
    port->cfg3 |= (mode << ((pin - 24) * 4));
  }
}

void set_pin_data(uint32_t port_addr, uint32_t pin, uint32_t data)
{
  volatile struct port_registers *port = (volatile struct port_registers *)port_addr;
  if (data) {
    port->data |= (1 << pin);
  } else {
    port->data &= ~(1 << pin);
  }
}

int get_pin_data(uint32_t port_addr, uint32_t pin)
{
  volatile struct port_registers *port = (volatile struct port_registers *)port_addr;
  return !!(port->data & (1 << pin));
}

void set_pin_drive(uint32_t port_addr, uint32_t pin, uint32_t strength)
{
  volatile struct port_registers *port = (struct port_registers *)port_addr;
  if (pin < 16) {
    port->drv0 &= ~(3 << pin * 2);
    port->drv0 |= strength << pin * 2;
  } else {
    pin -= 16;
    port->drv1 &= ~(3 << pin * 2);
    port->drv1 |= strength << pin * 2;
  }
}

void set_pin_pull(uint32_t port_addr, uint32_t pin, uint32_t pull)
{
  volatile struct port_registers *port = (struct port_registers *)port_addr;
  if (pin < 16) {
    port->pul0 &= ~(3 << pin * 2);
    port->pul0 |= pull << pin * 2;
  } else {
    pin -= 16;
    port->pul1 &= ~(3 << pin * 2);
    port->pul1 |= pull << pin * 2;
  }
}

void gpio_irq_set_trigger(uint32_t port_addr, int pin, uint8_t mode)
{
#ifdef AWBM_PLATFORM_h616
  // H616: one 4 bit trigger-mode field per pin in Pn_INT_CFGn
  // (Pn_INT_CFG0 = PIO_BASE + 0x200 + n*0x20, 8 pins per register;
  // manual 9.6.5.x, e.g. PC_EINT_CFG0 at 0x0240):
  //   0 = positive (rising) edge, 1 = negative (falling) edge,
  //   2 = high level, 3 = low level, 4 = double edge, others reserved.
  // There is no "disabled" encoding: the pin interrupt is gated by
  // Pn_INT_CTL (gpio_irq_enable) and by the GIC (irq_enable). NB this
  // encoding is *not* the H6/H5 one (1 rising / 2 falling / 3 both / 4 high
  // / 5 low) that the cleaned-up manual text of older Allwinner manuals
  // uses. The framework only ever passes GPIO_EINT_NEGEDGE (1), which is a
  // falling-edge trigger here.
  // The pin mux has to be "input" (0), there is no EINT pin function on the
  // H616 (unlike H3, where gpio_irq_set_trigger() writes a pin function).
  volatile struct port_irq_registers *port = h616_eint_regs(port_addr);
  volatile uint32_t *cfg = &port->cfg0 + (pin / 8);
  uint32_t shift = (pin % 8) * 4;

  *cfg = (*cfg & ~(0xf << shift)) | ((uint32_t)mode << shift);
#else
  set_pin_mode(port_addr + 0x200, pin, mode);
#endif
}

void gpio_irq_enable(uint32_t port_addr, int pin, int enable)
{
#ifdef AWBM_PLATFORM_h616
  volatile struct port_irq_registers *port = h616_eint_regs(port_addr);
#else
  volatile struct port_irq_registers *port = (volatile struct port_irq_registers *)(port_addr + 0x200);
#endif
  if (enable)
    port->ctl |= BIT(pin);
  else
    port->ctl &= ~BIT(pin);
}

void gpio_irq_ack(uint32_t port_addr)
{
#ifdef AWBM_PLATFORM_h616
  volatile struct port_irq_registers *port = h616_eint_regs(port_addr);
#else
  volatile struct port_irq_registers *port = (volatile struct port_irq_registers *)(port_addr + 0x200);
#endif
  port->status = port->status;
}
