// Include guard: this header is reached from several places (the drivers,
// the board header, the applications), and without it the struct definitions
// below are a hard error on the second inclusion.
#ifndef __PORTS_H__
#define __PORTS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

// Port access struct
struct port_registers {
  uint32_t cfg0;
  uint32_t cfg1;
  uint32_t cfg2;
  uint32_t cfg3;
  uint32_t data;
  uint32_t drv0;
  uint32_t drv1;
  uint32_t pul0;
  uint32_t pul1;
};

struct port_irq_registers {
  uint32_t cfg0;
  uint32_t cfg1;
  uint32_t cfg2;
  uint32_t cfg3;
  uint32_t ctl;
  uint32_t status;
  uint32_t deb;
};

// The PORT registers base address.
#ifdef AWBM_PLATFORM_h3
  #define PIO_BASE	  0x01C20800
#elif defined(AWBM_PLATFORM_h616)
  #define PIO_BASE	  0x0300b000
#else
#error unknown platform
#endif

// Port indices (Pn_xxx = index * 0x24):
//   H3:   PA=0 PB=1 PC=2 PD=3 PE=4 PF=5 PG=6 PH=7 PI=8 PJ=9 PK=10 PL=11
//         (PL is in the R_PIO block at 0x01F02C00)
//   H616: PC=2 PF=5 PG=6 PH=7 PI=8 (no PA/PB/PD/PE/PJ/PK), PL is in the
//         R_PIO block at 0x07022000.  Verified in H616_User_Manual_V1.0:
//         PC_CFG0 = 0x0048 = 2*0x24, PF_CFG0 = 0x00B4 = 5*0x24,
//         PG_CFG0 = 0x00D8 = 6*0x24, PH_CFG0 = 0x00FC = 7*0x24,
//         PI_CFG0 = 0x0120 = 8*0x24 and PI_EINT_CFG0 = 0x0300 =
//         0x200 + 8*0x20.  The prose in the manual's PIO register list
//         says "n = 2,5,6,7,9", which contradicts the offsets listed in
//         that same table; the offsets are authoritative (they match
//         mainline Linux's sun50i-616 pinctrl driver).
#ifdef AWBM_PLATFORM_h3
#define PORTA             PIO_BASE + 0 * 0x24
#define PORTD             PIO_BASE + 3 * 0x24
#define PORTE             PIO_BASE + 4 * 0x24
#define PORTI             PIO_BASE + 8 * 0x24
#endif
#define PORTC             PIO_BASE + 2 * 0x24
#define PORTF             PIO_BASE + 5 * 0x24
#define PORTG             PIO_BASE + 6 * 0x24
#define PORTH             PIO_BASE + 7 * 0x24
#ifdef AWBM_PLATFORM_h616
#define PORTI             PIO_BASE + 8 * 0x24
#endif

#ifdef AWBM_PLATFORM_h3
  #define PORTL		  0x01F02C00
#elif defined(AWBM_PLATFORM_h616)
  #define PORTL		  0x07022000
#endif

// Index -> port base address.
// H3: the historical convention "index 7 == the PORTL block" (the R_PIO
// registers at 0x01F02C00) is kept, index 7 also being PH in the PIO block;
// the framework's H3 code uses PIO_PORT(7) for PORTL and PORTH by name.
// H616: every index is the PIO port with that index (index 2 = PC, index 5
// = PF, index 8 = PI); the R_PIO block (PL) has its own base and its own
// registers, so it is reachable through RPIO_PORT() only.
#ifdef AWBM_PLATFORM_h3
#define PIO_PORT(n)	  ((n) == 7 ? PORTL : PIO_BASE + (n) * 0x24)
#elif defined(AWBM_PLATFORM_h616)
#define PIO_PORT(n)	  (PIO_BASE + (n) * 0x24)
#define RPIO_PORT(n)	  (PORTL + (n) * 0x24)
#endif

#define PIO_PULL_OFF	0
#define PIO_PULL_UP	1
#define PIO_PULL_DOWN	2

void set_pin_mode(uint32_t port_addr, uint32_t pin, uint32_t mode);
void set_pin_data(uint32_t port_addr, uint32_t pin, uint32_t data);
int get_pin_data(uint32_t port_addr, uint32_t pin);
void set_pin_drive(uint32_t port_addr, uint32_t pin, uint32_t strength);
void set_pin_pull(uint32_t port_addr, uint32_t pin, uint32_t pull);

void gpio_irq_set_trigger(uint32_t port_addr, int pin, uint8_t mode);
void gpio_irq_enable(uint32_t port_addr, int pin, int enable);
void gpio_irq_ack(uint32_t port_addr);

void gpio_init();

#define GPIO_MODE_EINT 6

#define GPIO_EINT_NEGEDGE 1

#ifdef __cplusplus
}
#endif

#endif // __PORTS_H__
