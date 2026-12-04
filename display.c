// Frame buffers, video mode handling and buffer flip: the SoC-specific part
// of the display stack is in display_h3.c (DE2) / display_h616.c (DE33).

#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "interrupts.h"
#include "mmu.h"
#include "tve.h"

int display_is_digital;

static uint32_t *framebuffer1 = 0;
static uint32_t *framebuffer2 = 0;

volatile uint32_t *display_active_buffer;
volatile uint32_t *display_visible_buffer;

struct virt_mode_t dsp;

struct display_timing default_timing;

int display_single_buffer = 0;

void display_enable_filter(int onoff)
{
  display_hw_filter_update(onoff);
  DE_MIXER0_GLB_DBUFFER = 1;
}

int display_init(const struct display_phys_mode_t *mode)
{
  if (mode != NULL && !display_is_digital)
    return 0;

  if (mode) {
    default_timing.hdmi_monitor     = mode->hdmi;
    default_timing.pixelclock.typ   = mode->pixclk;
    default_timing.hactive.typ      = mode->hactive;
    default_timing.hback_porch.typ  = mode->hback_porch;
    default_timing.hfront_porch.typ = mode->hfront_porch;
    default_timing.hsync_len.typ    = mode->hsync_width;
    default_timing.vactive.typ      = mode->vactive;
    default_timing.vback_porch.typ  = mode->vback_porch;
    default_timing.vfront_porch.typ = mode->vfront_porch;
    default_timing.vsync_len.typ    = mode->vsync_width;
    default_timing.flags            = 0;
    if (mode->hsync_pol)
      default_timing.flags |= DISPLAY_FLAGS_HSYNC_HIGH;
    else
      default_timing.flags |= DISPLAY_FLAGS_HSYNC_LOW;
    if (mode->vsync_pol)
      default_timing.flags |= DISPLAY_FLAGS_VSYNC_HIGH;
    else
      default_timing.flags |= DISPLAY_FLAGS_VSYNC_LOW;
  } else {
    memset(&default_timing, 0, sizeof(struct display_timing));

    default_timing.hdmi_monitor     = true;
    default_timing.pixelclock.typ   = 40000000;
    default_timing.hactive.typ      = 800;
    default_timing.hback_porch.typ  = 88;
    default_timing.hfront_porch.typ = 40;
    default_timing.hsync_len.typ    = 128;
    default_timing.vactive.typ      = 600;
    default_timing.vback_porch.typ  = 23;
    default_timing.vfront_porch.typ = 1;
    default_timing.vsync_len.typ    = 4;
    default_timing.flags            = (DISPLAY_FLAGS_HSYNC_LOW | DISPLAY_FLAGS_VSYNC_LOW);

    display_hw_default_mode();
  };

  if (display_hw_init() == 0) {
    display_is_digital = 1;
    LCD0_GINT1         = LCD0_TICK_INT_LINE;
    // Arm this platform's tick interrupt (see display_h3.h / display_h616.h):
    // a line interrupt at the line GINT1 selects, once per frame. Writing 0 to
    // GINT0 clears the latched flags, and the enable goes in only after
    // irq_enable(): the GIC inputs here are edge-triggered, so the source must
    // be seen to rise.
    LCD0_GINT0         = 0;
    irq_enable(LCD0_IRQ);
    LCD0_GINT0         = LCD0_TICK_INT_EN;
    return 0;
  } else {
    display_is_digital = 0;
    return -1;
  }
}

// Allocates the frame buffers and configures the display engine for the
// requested mode. The H3 scales to the HDMI resolution, the H616 does not.
void display_set_mode(int x, int y, int ovx, int ovy)
{
  free(framebuffer1);
  free(framebuffer2);

  display_hw_fb_geometry(&x, &y, &ovx, &ovy);

  dsp.ovx       = ovx;
  dsp.ovy       = ovy;
  dsp.x         = x;
  dsp.y         = y;
  dsp.fb_width  = x + ovx * 2;
  dsp.fb_height = y + ovy;
  dsp.fb_bytes  = (x + ovx * 2) * (y + ovy) * 4;

  framebuffer1 = (uint32_t *)calloc(1, dsp.fb_bytes);
  framebuffer2 = (uint32_t *)calloc(1, dsp.fb_bytes);

  display_active_buffer = framebuffer1;

  if (display_is_digital)
    display_hw_mixer_init();
  else
    tve_de2_init();  // XXX: refactor
}

void display_swap_buffers()
{
  if (display_single_buffer)
    display_active_buffer = framebuffer1;

  display_visible_buffer = display_active_buffer;

  // The display engine reads the frame buffer from memory, so commit it first.
  mmu_flush_dcache_range((void *)display_visible_buffer, dsp.fb_bytes, MMU_DCACHE_CLEAN);

  if (display_is_digital) {
    display_hw_set_layer_buffer(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
  } else {
    // XXX: refactor
    tve_set_visible_buffer(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
  }

  if (!display_single_buffer) {
    if (display_active_buffer == framebuffer1) {
      display_active_buffer = framebuffer2;
    } else if (display_active_buffer == framebuffer2) {
      display_active_buffer = framebuffer1;
    }
  }

  if (display_is_digital) {
    // Commit the mixer: the "double buffer" register is a *trigger*, not a
    // buffer select. Writing BIT(0) latches all shadowed layer/blender
    // registers at the next refresh and clears itself, so no toggle is needed.
    DE_MIXER0_GLB_DBUFFER = BIT(0);
  }
  else
    tve_update_buffer();  // XXX: refactor
}

void display_clear_active_buffer(void)
{
  memset((void *)display_active_buffer, 0, dsp.fb_bytes);
}
