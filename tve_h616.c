// H616 (sun50i) TV out backend: the TVE_TOP DAC and the TVE0 encoder, fed by
// the DE33 mixer 0 pipeline through TCON_TV1. Compiled for the H616 only; the
// shared PAL flag and the stubs for other platforms are in tve.c.

#include <stdint.h>

#define TVE_TOP_BASE 0x06520000
#define TVE0_BASE    0x06524000

#include "ccu.h"
#include "display.h"
#include "system.h"
#include "tve.h"
#include "util.h"
#include <stdio.h>

extern struct virt_mode_t dsp;

// TVE_TOP keeps the 10-bit DAC and its analog config, not the encoder's
// TVE_008/TVE_024 as on the A10/sun4i TVE.
#define TVE_DAC_MAP   MEM(TVE_TOP_BASE + 0x020)
#define TVE_DAC_CFG0  MEM(TVE_TOP_BASE + 0x028)

// TVE0 (encoder). The NTSC values are the reset defaults (manual 7.2.6); the
// offsets match the sun4i TVE, the values come from linux sun4i_tv.c.
#define TVE_000  MEM(TVE0_BASE + 0x000)  // clock gating, TVE_EN
#define TVE_004  MEM(TVE0_BASE + 0x004)  // clock domain, CVBS, mode
#define TVE_008  MEM(TVE0_BASE + 0x008)  // DAC0 source (000 = composite)
#define TVE_010  MEM(TVE0_BASE + 0x010)  // chroma frequency
#define TVE_014  MEM(TVE0_BASE + 0x014)  // front/back porch
#define TVE_01C  MEM(TVE0_BASE + 0x01C)  // first line / line number
#define TVE_020  MEM(TVE0_BASE + 0x020)  // blank / black level
#define TVE_100  MEM(TVE0_BASE + 0x100)  // color burst phase reset
#define TVE_104  MEM(TVE0_BASE + 0x104)  // vsync number
#define TVE_108  MEM(TVE0_BASE + 0x108)  // notch filter frequency
#define TVE_10C  MEM(TVE0_BASE + 0x10C)  // Cb/Cr burst level
#define TVE_114  MEM(TVE0_BASE + 0x114)  // burst width
#define TVE_118  MEM(TVE0_BASE + 0x118)  // Cb/Cr gain
#define TVE_11C  MEM(TVE0_BASE + 0x11C)  // sync / VBI level
#define TVE_120  MEM(TVE0_BASE + 0x120)  // white level
#define TVE_124  MEM(TVE0_BASE + 0x124)  // active line
#define TVE_128  MEM(TVE0_BASE + 0x128)  // chroma BW / composite chroma gain
#define TVE_12C  MEM(TVE0_BASE + 0x12C)  // notch width / YUV enable

// PLL_VIDEO1(4X) = 24 MHz * N / M1 = 432 MHz (N 18, M1 1); TVE runs at
// 216 MHz (manual Table 7-4), TCON_TV1 at the 27 MHz pixel clock.
#define H616_PLL_DE_600MHZ      0x80001800
#define H616_PLL_VIDEO1_432MHZ  0x80001100

#define H616_PLL_LOCK_TIMEOUT 20000000u

// Same bring-up as display_h616.c's h616_pll_enable(): EN, LOCK_EN, wait for
// LOCK, then OUT_EN - OUT_EN before lock feeds an unsettled clock downstream.
#define h616_tve_pll_enable(reg, setting, name)                          \
  do {                                                                   \
    (reg) = 0;                                                           \
    udelay(10);                                                          \
    (reg) = (setting);                                                   \
    (reg) = (setting) | BIT(29);                                         \
    for (uint32_t i = 0; i < H616_PLL_LOCK_TIMEOUT && !((reg) & BIT(28)); ++i) {} \
    if ((reg) & BIT(28)) {                                               \
      (reg) = (setting) | BIT(29) | BIT(27);                             \
      udelay(20);                                                        \
    } else                                                               \
      printf("warning: %s did not lock, reg 0x%lx\n", (name),            \
             (unsigned long)(reg));                                      \
  } while (0)

void tve_update_buffer(void)
{
  DE_MIXER0_GLB_DBUFFER = 1;
}

void tve_init(int pal)
{
  display_is_pal = pal;

  // The digital path did not run, so bring up the DE33 clocks the mixer will
  // need later (tve_de2_init): SRAM C (the DE33 line buffers) to the DE, the
  // display-interface-top block, PLL_DE at 600 MHz and the DE module clock.
  SYS_CFG_SRAM_C_CTRL &= ~SYS_CFG_SRAM_C_OWNER_CPU;
  DISPLAY_IF_TOP_BGR_REG = BIT(16) | BIT(0);
  h616_tve_pll_enable(PLL_DE_CTRL_REG, H616_PLL_DE_600MHZ, "PLL_DE");
  DE_CLK_REG = 0;
  DE_BGR_REG  = 0;
  udelay(10);
  DE_CLK_REG = BIT(31);
  DE_BGR_REG = BIT(16) | BIT(0);
  udelay(10);

  // TCON_TV1 gets a PLL_VIDEO1(1X)/4 = 27 MHz pixel clock; the TVE runs at
  // 216 MHz (PLL_VIDEO1 4X / 2).
  h616_tve_pll_enable(PLL_VIDEO1_CTRL_REG, H616_PLL_VIDEO1_432MHZ, "PLL_VIDEO1");
  TCON_TV1_CLK_REG = BIT(31) | (2 << 24) | 3;
  TVE0_CLK_REG     = BIT(31) | (3 << 24) | (1 << 8);

  // Release the TCON_TV1 reset and open its gate; release the TVE/TVE_TOP
  // resets and open their gates.
  TCON_TV_BGR_REG = BIT(17) | BIT(1);
  TVE_BGR_REG     = BIT(17) | BIT(16) | BIT(1) | BIT(0);
  udelay(10);

  // TCON TOP: route mixer 0 to TCON_TV1 (index 3) and open its clock gate.
  // The channel-clock parent mux (TV_SETUP 0x00) is undocumented on the H616.
  TCON_TOP_PORT_SEL = 0;
  TCON_TOP_GATE_SRC = 0;
  TCON_TOP_PORT_SEL = 3;
  TCON_TOP_GATE_SRC = TCON_TOP_TCON_TV1_GATE;

  // Bring the encoder up first: TCON_TV1's pixel clock is derived from the TVE
  // (TVE_CLK/8 deflick), so the TVE must be running before TCON_TV1 is enabled.
  TVE_DAC_MAP  = 0x01;
  TVE_DAC_CFG0 = 0x80004201;
  TVE_008 = 0;  // DAC0 source: composite
  TVE_004 = (7 << 24) | BIT(16) | (pal ? 1 : 0);  // 54 MHz domains, CVBS, mode
  TVE_010 = pal ? 0x2A098ACB : 0x21F07C1F;
  TVE_014 = pal ? 0x008A0018 : 0x00760020;
  TVE_01C = pal ? 0x00160271 : 0x0016020D;
  TVE_020 = pal ? 0x00FC00FC : 0x00F0011A;
  TVE_100 = pal ? 0x00000000 : 0x00000001;
  TVE_104 = pal ? 0x00000001 : 0x00000000;
  TVE_108 = pal ? 0x00000005 : 0x00000002;
  TVE_10C = pal ? 0x00002828 : 0x0000004F;
  TVE_114 = 0x0016447E;
  TVE_118 = pal ? 0x0000E0E0 : 0x0000A0A0;
  TVE_11C = pal ? 0x001000FC : 0x001000F0;
  TVE_120 = 0x01E80320;
  TVE_124 = 0x000005A0;
  TVE_128 = 0x00000002;  // composite chroma gain 50 %
  TVE_12C = 0x00000101;  // wide notch, YUV components
  TVE_000 = BIT(0) | (3 << 20);  // TVE_EN, 216 MHz CVBS upsample

  // TCON_TV1 timing: NTSC 720x480 / PAL 720x576, video from the DE (the TCON
  // feeds the TVE). The H3's TV_BASIC3/4/5 porch values apply unchanged: the
  // H616 TCON_TV packs HT/HBP and VT/VBP the same way TCON1 does.
  const int res_y = pal ? 576 : 480;

  LCD1_GCTL          = 0;
  LCD1_TCON1_SRC_CTL = 0;
  LCD1_TCON1_CTL     = BIT(31) | (30 << 4);
  LCD1_TCON1_BASIC0  = TCON_SIZE(720, res_y);
  LCD1_TCON1_BASIC1  = TCON_SIZE(720, res_y);
  LCD1_TCON1_BASIC2  = TCON_SIZE(720, res_y);
  LCD1_TCON1_BASIC3  = pal ? 0x035F0083 : 0x03590079;
  LCD1_TCON1_BASIC4  = pal ? 0x04E2002B : 0x041A0023;
  LCD1_TCON1_BASIC5  = pal ? 0x003F0004 : 0x003D0005;
  LCD1_TCON1_IO_POL  = LCD0_IO_POL_HSYNC_POS | LCD0_IO_POL_VSYNC_POS;
  LCD1_TCON1_IO_TRI  = 0;
  LCD1_GCTL          = BIT(31);
}

void tve_de2_init(void)
{
  display_de_init();
}

void tve_set_visible_buffer(volatile uint32_t *buf)
{
  DE_MIXER0_OVL_V_TOP_LADD0(0) = (uint32_t)buf;
}
