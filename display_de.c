// Display engine pipeline shared by the H3's DE2 and the H616's DE33: mixer 0,
// its blender, one video layer and the layer's vi_scaler. Only the register
// windows (display_h3.h / display_h616.h) and the steps in the de_hw_* hooks
// differ; they live in display_h3.c / display_h616.c.

#include <stdint.h>

#include "display.h"
#include "util.h"

// 0 = nearest neighbour, 1 = the scaler's interpolation tables.
static int filter_enabled = 0;

static void de_update_filter(int sub)
{
  if (!filter_enabled)
    display_scaler_nearest_neighbour();
  else
    display_scaler_set_coeff(DE_MIXER0_VS_C_HSTEP, sub);

  // EN and COEFF_RDY (bit 4) in one write: a second write clears COEFF_RDY
  // and leaves the scaler reading coefficient RAM it was never armed with.
  DE_MIXER0_VS_CTRL = 1 | BIT(4);
}

void display_hw_filter_update(int onoff)
{
  filter_enabled = !!onoff;
  de_update_filter(onoff - 1);
}

// The scaler takes any frame buffer size, so the requested geometry is used
// as it is.
void display_hw_fb_geometry(int *x, int *y, int *ovx, int *ovy)
{
  (void)x;
  (void)y;
  (void)ovx;
  (void)ovy;
}

void display_hw_set_layer_buffer(volatile uint32_t *buf)
{
  DE_MIXER0_OVL_V_TOP_LADD0(0) = (uint32_t)buf;
}

void display_de_init(void)
{
  de_hw_clocks_pre();
  DE_AHB_RESET |= BIT(0);
  DE_SCLK_GATE |= BIT(0);
  DE_HCLK_GATE |= BIT(0);
  de_hw_clocks_post();

  // Erase the whole of MIXER0. This contains uninitialized data.
  for (uint32_t addr = DE_MIXER0 + 0x0000; addr < DE_MIXER0 + 0xC000; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  // The scaler's coefficient RAM is inside its block: on the DE2 it sits in
  // the DE2 SRAM, which the mixer reset does not clear, and it is read
  // whenever COEFF_RDY is set, so a filter-off configuration must still see
  // defined coefficients. The DE33's already got erased above.
  for (uint32_t addr = DE_MIXER0_VS_BASE + 0x200; addr < DE_MIXER0_VS_BASE + 0x900; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  de_hw_extra_reset();

  DE_MIXER0_GLB_CTL  = 1;
  de_hw_mixer_clk();
  DE_MIXER0_GLB_SIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // Blender: opaque black background and fill color, the "DEF" mode (global
  // alpha 0xff, per-layer alpha) for every pipeline of this mixer, pipeline 0
  // fed from channel 0 and scaled to the full mixer output.
  DE_MIXER0_BLD_BK_COLOR       = DE_BLEND_COLOR_BLACK;
  DE_MIXER0_BLD_FILL_COLOR_CTL = DE_BLEND_FC_EN(0);
  DE_MIXER0_BLD_FILL_COLOR(0)  = DE_BLEND_COLOR_BLACK;
  for (int pipe = 0; pipe < DE_BLEND_PIPE_COUNT; ++pipe)
    DE_MIXER0_BLD_CTL(pipe)    = DE_BLEND_MODE_DEF;
  DE_MIXER0_BLD_PREMUL_CTL     = 0;  // no premultiplied source
  DE_MIXER0_BLD_OUT_COLOR      = 0;  // progressive
  DE_MIXER0_BLD_CH_RTCTL       = 0;
  DE_MIXER0_BLD_SIZE           = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE_MIXER0_BLD_CH_ISIZE(0)    = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE_MIXER0_BLD_CH_OFFSET(0)   = 0;

  // The output takes a dsp.x*dsp.y area from a total
  // (dsp.x+dsp.ovx)*(dsp.y+dsp.ovy) buffer.
  DE_MIXER0_OVL_V_ATTCTL(0)    = DE_LAYER_FMT_XRGB8888 | DE_LAYER_FMT_RGB;
  DE_MIXER0_OVL_V_MBSIZE(0)    = DE_SIZE(dsp.x, dsp.y);
  DE_MIXER0_OVL_V_COOR(0)      = 0;
  DE_MIXER0_OVL_V_PITCH0(0)    = dsp.fb_width * 4;  // Scan line in bytes including overscan
  display_hw_set_layer_buffer(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
  DE_MIXER0_OVL_V_SIZE         = DE_SIZE(dsp.x, dsp.y);
  // Coarse-scaling dividers: mainline also leaves them 0, the vi_scaler below
  // does all scaling (they only matter above the mixer's scanline width).
  DE_MIXER0_OVL_V_HDS_Y        = 0;
  DE_MIXER0_OVL_V_HDS_UV       = 0;
  DE_MIXER0_OVL_V_VDS_Y        = 0;
  DE_MIXER0_OVL_V_VDS_UV       = 0;
  de_hw_channel_extra();

  DE_MIXER0_VS_CTRL     = 0;

  DE_MIXER0_VS_OUT_SIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE_MIXER0_VS_Y_SIZE   = DE_SIZE(dsp.x, dsp.y);
  double scale_x        = (double)dsp.x * (double)0x100000 / (double)DISPLAY_PHYS_RES_X;
  DE_MIXER0_VS_Y_HSTEP  = (uint32_t)scale_x;
  double scale_y        = (double)dsp.y * (double)0x100000 / (double)DISPLAY_PHYS_RES_Y;
  DE_MIXER0_VS_Y_VSTEP  = (uint32_t)scale_y;
  DE_MIXER0_VS_C_SIZE   = DE_SIZE(dsp.x, dsp.y);
  DE_MIXER0_VS_C_HSTEP  = (uint32_t)scale_x;
  DE_MIXER0_VS_C_VSTEP  = (uint32_t)scale_y;

  // Loads the coefficient tables and enables the scaler.
  de_update_filter(0);

  DE_MIXER0_OVL_V_ATTCTL(0)    |= DE_LAYER_ATTR_EN;
  DE_MIXER0_BLD_FILL_COLOR_CTL |= DE_BLEND_PIPE_EN(0);

  DE_MIXER0_GLB_DBUFFER = 1;
}
