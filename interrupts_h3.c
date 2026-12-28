// H3 (Cortex-A7 + GIC-400): the IRQ handler and the vector table.
// The handler predates the H616 one and polls GICD_ISPENDR instead of doing
// the GICC_IAR / GICC_EOIR handshake.

#include <stdint.h>

#include "audio.h"
#include "board.h"   // BOARD-SPECIFIC: AWBM_BOARD_USB_HOST_PORTS
#include "display.h"
#include "interrupts.h"
#include "ports.h"
#include "system.h"
#include "usb.h"     // usb_ohci_irq[]
#include "util.h"

// tinyusb OHCI handler; the controller index selects the host port (0 = USB1,
// or the USB0 OTG companion on a board that names AWBM_BOARD_USB_OTG_HOST).
void hal_hcd_isr(uint8_t controller);

extern uint32_t _ivt;

// analog audio codec interrupt handler
extern void codec_fiq_handler(void);

// Called when an interrupt is triggered
void __attribute__((interrupt("IRQ"))) interrupt(void)
{
  // PL EINT (reset button)
  if (irq_pending(77)) {
    gpio_irq_ack(PORTL);
    sys_reset();
  }

  // digital audio
  if (irq_pending(HDMI_AUDIO_IRQ))
    audio_queue_samples();

  // analog audio
  if (irq_pending(82))
    codec_fiq_handler();

  // USB controllers: the OHCI interrupt of every host port the board wires
  // (usb_ohci_irq[]: 107/109/111 = OHCI1..3, 105 = the OTG companion OHCI0).
  for (int c = 0; c < AWBM_BOARD_USB_HOST_PORTS; c++)
    if (irq_pending(usb_ohci_irq[c]))
      hal_hcd_isr(c);

  // LCD controllers 0 and 1
  // NB: Only one of these will be enabled at any time.
  // Clear every flag: the TCON's GIC input is level-sensitive and there is no
  // IAR/EOIR handshake here, so a flag left set keeps the interrupt pending and
  // the handler re-enters forever.
  if (irq_pending(LCD0_IRQ)) {
    tick_counter++;
    LCD0_GINT0 &= ~(LCD0_GINT0_VB_FLAG | LCD0_GINT0_LINE_FLAG);
    hook_display_vblank();
  }
  if (irq_pending(LCD1_IRQ)) {
    tick_counter++;
    LCD1_GINT0 &= ~(LCD0_GINT0_VB_FLAG | LCD0_GINT0_LINE_FLAG);
    hook_display_vblank();
  }

  // RT-WB
  if (irq_pending(127)) {
    // XXX: notify somebody???
    DE_WB_STATUS |= 1;
  }
}

// Copy the interrupt table from _ivt to 0x0
void __attribute__((no_sanitize("all"))) install_ivt()
{
  uint32_t *source      = &_ivt;
  uint32_t *destination = (uint32_t *)(0);
  for (int n = 0; n < 2 * 8; n++)
    destination[n] = source[n];

  volatile struct gicc_reg *gicc = (volatile struct gicc_reg *)GICC_BASE;
#ifdef GDBSTUB
  // enable interrupt groups 0 and 1, signal group 0 as FIQ
  gicc->ctlr = BIT(3) | BIT(1) | BIT(0);
#else
  // enable interrupt group 1 only
  gicc->ctlr = BIT(1);
#endif
  gicc->pmr = 10;

  volatile struct gicd_reg *gicd = (volatile struct gicd_reg *)GICD_BASE;
  // set all interrupts to group 1
  for (int i = 0; i < 32; ++i)
    gicd->igroupr[i] = 0xffffffff;

  asm("cpsie if;");  // Enable interrupts
}
