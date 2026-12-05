// H3 (sun8i) display backend: the DE2 mixer 0 pipeline (blender, video layer,
// vi_scaler) and the DE2 writeback unit. The clocks, the TCONs and the HDMI
// controller come up in lib-h3's h3_de2_init().
// Compiled for the H3 only; the shared frame buffer and mode handling is in
// display.c.

#include <stdint.h>

#include "display.h"
#include "fixed_addr.h"
#include "util.h"

// lib-h3/lib-h3/device/fb/h3_de2.c: 0 on success, -1 when no HDMI sink is
// found.
int h3_de2_init(struct display_timing *timing, uint32_t fbbase);

int display_hw_init(void)
{
  return h3_de2_init(&default_timing, (uint32_t)AWBM_BASE_ADDR);
}

// The H3 has no fixed panel mode: the vi_scaler scales any frame buffer to the
// mode, so display_init()'s default is used as it is.
void display_hw_default_mode(void)
{
}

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

// 0 = nearest neighbour, 1 = the scaler's interpolation tables.
static int filter_enabled = 0;

static void de2_update_filter(int sub)
{
  if (!filter_enabled)
    display_scaler_nearest_neighbour();
  else
    display_scaler_set_coeff(DE_MIXER0_VS_C_HSTEP, sub);

  DE_MIXER0_VS_CTRL = 1 | BIT(4);
}

void display_hw_filter_update(int onoff)
{
  filter_enabled = !!onoff;
  de2_update_filter(onoff - 1);
}

static void de2_init(void)
{
  DE_AHB_RESET |= BIT(0);
  DE_SCLK_GATE |= BIT(0);
  DE_HCLK_GATE |= BIT(0);
  DE_DE2TCON_MUX &= ~BIT(0);

  // Erase the whole of MIXER0. This contains uninitialized data.
  for (uint32_t addr = DE_MIXER0 + 0x0000; addr < DE_MIXER0 + 0xC000; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  // The vi_scaler's coefficient RAM is in the DE2 SRAM: not reset with the
  // mixer, and read whenever COEFF_RDY is set, so a filter-off configuration
  // must still see defined coefficients. The mixer reset (H616) clears it.
  for (uint32_t addr = DE_MIXER0 + 0x20200; addr < DE_MIXER0 + 0x20900; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  DE_MIXER0_GLB_CTL  = 1;
  DE_MIXER0_GLB_SIZE = ((DISPLAY_PHYS_RES_Y - 1) << 16) | (DISPLAY_PHYS_RES_X - 1);

  DE_MIXER0_BLD_FILL_COLOR_CTL = 0x100;
  DE_MIXER0_BLD_CH_RTCTL       = 0;
  DE_MIXER0_BLD_SIZE           = ((DISPLAY_PHYS_RES_Y - 1) << 16) | (DISPLAY_PHYS_RES_X - 1);
  DE_MIXER0_BLD_CH_ISIZE(0)    = ((DISPLAY_PHYS_RES_Y - 1) << 16) | (DISPLAY_PHYS_RES_X - 1);

  DE_MIXER0_OVL_V_ATTCTL(0)    = BIT(15);

  // The output takes a dsp.x*dsp.y area from a total (dsp.x+dsp.ovx)*(dsp.y+dsp.ovy) buffer
  DE_MIXER0_OVL_V_MBSIZE(0)    = ((dsp.y - 1) << 16) | (dsp.x - 1);
  DE_MIXER0_OVL_V_COOR(0)      = 0;
  DE_MIXER0_OVL_V_PITCH0(0)    = dsp.fb_width * 4;  // Scan line in bytes including overscan
  display_hw_set_layer_buffer(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);

  DE_MIXER0_OVL_V_SIZE = ((dsp.y - 1) << 16) | (dsp.x - 1);

  DE_MIXER0_OVL_V_ATTCTL(0) |= BIT(0);

  DE_MIXER0_VS_CTRL     = 0;

  DE_MIXER0_VS_OUT_SIZE = ((DISPLAY_PHYS_RES_Y - 1) << 16) | (DISPLAY_PHYS_RES_X - 1);
  DE_MIXER0_VS_Y_SIZE   = ((dsp.y - 1) << 16) | (dsp.x - 1);
  double scale_x        = (double)dsp.x * (double)0x100000 / (double)DISPLAY_PHYS_RES_X;
  DE_MIXER0_VS_Y_HSTEP  = (uint32_t)scale_x;
  double scale_y        = (double)dsp.y * (double)0x100000 / (double)DISPLAY_PHYS_RES_Y;
  DE_MIXER0_VS_Y_VSTEP  = (uint32_t)scale_y;
  DE_MIXER0_VS_C_SIZE   = ((dsp.y - 1) << 16) | (dsp.x - 1);
  DE_MIXER0_VS_C_HSTEP  = (uint32_t)scale_x;
  DE_MIXER0_VS_C_VSTEP  = (uint32_t)scale_y;

  // Loads the coefficient tables and enables the scaler with COEFF_RDY
  // (bit4) in one write. A following VS_CTRL = 1 would clear COEFF_RDY and
  // leave the scaler reading coefficient RAM it was never armed with.
  de2_update_filter(0);

  DE_MIXER0_GLB_DBUFFER = 1;
}

void display_hw_mixer_init(void)
{
  de2_init();
}

// Coefficients for RT-WB fine scaling (1:1).
// XXX: downscaling needs different coefficients.
static const uint32_t wb_fs_coeffs[] = {
  0x00004000, 0x00033FFE, 0x00063EFC, 0x000A3BFB,
  0xFF0F37FB, 0xFE1433FB, 0xFD192FFB, 0xFD1F29FB,
  0xFC2424FC, 0xFB291FFD, 0xFB2F19FD, 0xFB3314FE,
  0xFB370FFF, 0xFB3B0A00, 0xFC3E0600, 0xFE3F0300,
};

void display_capture_set_out_bufs(void *luma_buf, void *chroma_buf)
{
  DE_WB_A_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_B_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_A_CH1_ADDR = (uint32_t)chroma_buf;
  DE_WB_B_CH1_ADDR = (uint32_t)chroma_buf;
}

void display_capture_init(int x, int y)
{
  // XXX: should we do that?
  //75 POKED sclk_gate,1:POKED hclk_gate,1:POKED ahb_reset,1:VSYNC

  // Turn on clocks.
  DE_SCLK_GATE |= BIT(2);
  DE_HCLK_GATE |= BIT(2);
  DE_AHB_RESET |= BIT(2);

  // ungate clocks, assert reset
  DE_WB_GCTRL = BIT(29) | BIT(28) | BIT(4);

  // input size
  DE_WB_SIZE = DE_SIZE(x, y);
  DE_WB_CROP_SIZE = DE_SIZE(x, y);

  // For NV12 it seems that FS, CS and CSC all need to be turned on, even if
  // input and output dimensions are the same.
  DE_WB_FS_INSIZE = DE_SIZE(x, y);
  DE_WB_FS_OUTSIZE = DE_SIZE(x, y);
  // These values apparently mean "scale 1:1" (from Linux vendor driver):
  DE_WB_FS_HSTEP = BIT(20);
  DE_WB_FS_VSTEP = BIT(20);
  DE_WB_CS_HORZ = 0;
  DE_WB_CS_VERT = 0;
  // enable FS, CS, CSC
  DE_WB_BYPASS = BIT(2) | BIT(1) | BIT(0);

  // Output addresses
  DE_WB_CH0_PITCH = x;
  DE_WB_CH12_PITCH = x;

  DE_WB_FORMAT = 0xc;	// NV12

  // Load coefficients for fine scaling.
  for (int i = 0; i < 15; ++i) {
    DE_WB_CH0_HCOEF(i) = wb_fs_coeffs[i];
    DE_WB_CH1_HCOEF(i) = wb_fs_coeffs[i];
  };

  // deassert reset, clear IRQ flag
  DE_WB_GCTRL = BIT(29) | BIT(28);
  DE_WB_STATUS = BIT(0);
}

void display_capture_kick(void)
{
  DE_WB_GCTRL |= BIT(0);
}

int display_capture_frame_ready(void **luma, void **chroma)
{
  if (DE_WB_STATUS & BIT(0)) {
    *luma = (void *)DE_WB_A_CH0_ADDR;
    *chroma = (void *)DE_WB_A_CH1_ADDR;
    return 1;
  }

  return 0;
}

void display_capture_ack_frame(void)
{
  DE_WB_STATUS |= BIT(0);
}

void display_capture_stop(void)
{
  // gate clocks, assert reset (GCTRL bit 4)
  DE_WB_GCTRL = BIT(4);

  // turn off clocks
  DE_SCLK_GATE &= ~BIT(2);
  DE_HCLK_GATE &= ~BIT(2);
  DE_AHB_RESET &= ~BIT(2);
}
