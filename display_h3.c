// H3 (sun8i) display backend: the clocks, the TCONs and the HDMI controller
// come up in lib-h3's h3_de2_init(), the mixer 0 pipeline is the shared one in
// display_de.c, and the DE2 writeback unit feeds the frame grabber below.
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

// The DE2 has nothing beyond the shared setup in display_de_init(): no mixer
// clock enable, no sub-engines, no channel block, and its VI layer needs no
// global alpha.

void de_hw_clocks_pre(void)
{
  // The DE2's TCON mux: channel 0 of TCON0 (the HDMI one) from mixer 0.
  DE_DE2TCON_MUX &= ~BIT(0);
}

void de_hw_clocks_post(void)
{
}

void de_hw_extra_reset(void)
{
}

void de_hw_mixer_clk(void)
{
}

void de_hw_channel_extra(void)
{
}

void display_hw_mixer_init(void)
{
  display_de_init();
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
