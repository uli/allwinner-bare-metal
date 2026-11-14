#ifndef _DISPLAY_H
#define _DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

#include "util.h"

struct virt_mode_t {
  int fb_width, fb_height, fb_bytes;
  int x, y, ovx, ovy;
};

#include <../device/fb/display_timing.h>
extern struct display_timing default_timing;

extern int display_is_digital;
extern int display_is_pal;

// HDMI controller output resolution
// NB: Any change in resolution requires additional changes in the HDMI
// controller register settings below.
#define DISPLAY_PHYS_RES_X	(display_is_digital ? default_timing.hactive.typ : 720)
#define DISPLAY_PHYS_RES_Y	(display_is_digital ? default_timing.vactive.typ : (display_is_pal ? 576 : 480))

#define VIDEO_RAM_BYTES 0x180000

// The HDMI registers base address.
#ifdef AWBM_PLATFORM_h3
  #define HDMI_BASE     0x01EE0000
#elif defined(AWBM_PLATFORM_h616)
  #define HDMI_BASE     0x06000000
#endif

#define HDMI_PHY_BASE (HDMI_BASE + 0x10000)

#define HDMI_REG8(off)  *(volatile uint8_t *)(HDMI_BASE + (off))
#define HDMI_REG32(off) *(volatile uint32_t *)(HDMI_BASE + (off))

#ifdef AWBM_PLATFORM_h3

// HDMI register helpers.
#define HDMI_PHY_POL          MEM(HDMI_BASE + 0x10000)
#define HDMI_PHY_READ_EN      MEM(HDMI_BASE + 0x10010)
#define HDMI_PHY_UNSCRAMBLE   MEM(HDMI_BASE + 0x10014)
#define HDMI_PHY_CFG1         MEM(HDMI_BASE + 0x10020)
#define HDMI_PHY_CFG2         MEM(HDMI_BASE + 0x10024)
#define HDMI_PHY_CFG3         MEM(HDMI_BASE + 0x10028)
#define HDMI_PHY_PLL1         MEM(HDMI_BASE + 0x1002C)
#define HDMI_PHY_PLL2         MEM(HDMI_BASE + 0x10030)
#define HDMI_PHY_PLL3         MEM(HDMI_BASE + 0x10034)
#define HDMI_PHY_STS          MEM(HDMI_BASE + 0x10038)
#define HDMI_PHY_CEC          MEM(HDMI_BASE + 0x1003C)

#endif

#include "dw_hdmi.h"

// LCD/TCON
#ifdef AWBM_PLATFORM_h3
  #define LCD0_BASE 0x01C0C000
  #define LCD1_BASE 0x01C0D000
#elif defined(AWBM_PLATFORM_h616)
  #define LCD0_BASE 0x06515000
  #define LCD1_BASE 0x06516000
#endif

#define LCD0_GCTL             MEM(LCD0_BASE + 0x000)
#define LCD0_GINT0            MEM(LCD0_BASE + 0x004)
#define LCD0_GINT1            MEM(LCD0_BASE + 0x008)
#define LCD0_TCON1_CTL        MEM(LCD0_BASE + 0x090)
#define LCD0_TCON1_BASIC0     MEM(LCD0_BASE + 0x094)
#define LCD0_TCON1_BASIC1     MEM(LCD0_BASE + 0x098)
#define LCD0_TCON1_BASIC2     MEM(LCD0_BASE + 0x09C)
#define LCD0_TCON1_BASIC3     MEM(LCD0_BASE + 0x0A0)
#define LCD0_TCON1_BASIC4     MEM(LCD0_BASE + 0x0A4)
#define LCD0_TCON1_BASIC5     MEM(LCD0_BASE + 0x0A8)

#define LCD1_GCTL             MEM(LCD1_BASE + 0x000)
#define LCD1_GINT0            MEM(LCD1_BASE + 0x004)
#define LCD1_GINT1            MEM(LCD1_BASE + 0x008)
#define LCD1_TCON1_CTL        MEM(LCD1_BASE + 0x090)
#define LCD1_TCON1_BASIC0     MEM(LCD1_BASE + 0x094)
#define LCD1_TCON1_BASIC1     MEM(LCD1_BASE + 0x098)
#define LCD1_TCON1_BASIC2     MEM(LCD1_BASE + 0x09C)
#define LCD1_TCON1_BASIC3     MEM(LCD1_BASE + 0x0A0)
#define LCD1_TCON1_BASIC4     MEM(LCD1_BASE + 0x0A4)
#define LCD1_TCON1_BASIC5     MEM(LCD1_BASE + 0x0A8)

// XXX: H3 only?
#define LCD1_TCON1_PS_SYNC    MEM(LCD1_BASE + 0x0B0)

#define LCD1_TCON1_IO_POL     MEM(LCD1_BASE + 0x0F0)
#define LCD1_TCON1_IO_TRI     MEM(LCD1_BASE + 0x0F4)
// end H3 only?

#ifdef AWBM_PLATFORM_h616
// TCON_TV (H616, manual 7.1.6): data source select and pad control.
  // SRC_CTL bits 2:0 = data source (0 = DE, 1 = color bar generator, ...).
  #define LCD0_TCON1_SRC_CTL    MEM(LCD0_BASE + 0x040)
  #define LCD0_TCON1_IO_POL     MEM(LCD0_BASE + 0x088)
  #define LCD0_TCON1_IO_TRI     MEM(LCD0_BASE + 0x08C)
  // GINT0: bit 30 = VB (vertical blank) interrupt enable, bit 28 = line
  // interrupt enable, bit 14 = VB flag (W1C), bit 12 = line flag (W1C);
  // GINT1 bits 11:0 = line interrupt number.
  #define LCD0_GINT0_VB_INT_EN  BIT(30)
  #define LCD0_GINT0_VB_FLAG    BIT(14)
#endif

#define LCD1_TCON_CEU_CTL          MEM(LCD1_BASE + 0x100)
#define LCD1_TCON_CEU_COEF_MUL(n)  MEM(LCD1_BASE + 0x110 + (n) * 4)
#define LCD1_TCON_CEU_COEF_RANG(n) MEM(LCD1_BASE + 0x140 + (n) * 4)

// XXX: H3 only?
#define LCD1_TCON1_GAMMA_TABLE(n)  MEM(LCD1_BASE + 0x400 + (n) * 4)
// end H3 only?

#ifdef AWBM_PLATFORM_h3
  #define LCD0_IRQ 118
  #define LCD1_IRQ 119
#elif defined(AWBM_PLATFORM_h616)
  #define LCD0_IRQ 98
  #define LCD1_IRQ 99
#endif

// DE2

// same for H616 (DE3.3)
#define DE_BASE 0x01000000

#ifdef AWBM_PLATFORM_h3
  #define DE_CLOCK_BASE		      DE_BASE
#elif defined(AWBM_PLATFORM_h616)
  #define DE_CLOCK_BASE		      (DE_BASE + 0x8000)
#endif

#define DE_SCLK_GATE                  MEM(DE_CLOCK_BASE + 0x000)
#define DE_HCLK_GATE                  MEM(DE_CLOCK_BASE + 0x004)
#define DE_AHB_RESET                  MEM(DE_CLOCK_BASE + 0x008)
#define DE_SCLK_DIV                   MEM(DE_CLOCK_BASE + 0x00C)
#define DE_DE2TCON_MUX                MEM(DE_CLOCK_BASE + 0x010)
#define DE_CMD_CTL                    MEM(DE_CLOCK_BASE + 0x014)

// Mixer 0
#ifdef AWBM_PLATFORM_h3
  // DE2: mixer 0 register block.
  #define DE_MIXER0		      (DE_BASE + 0x100000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the top (global) registers sit at the beginning of the DE block,
  // the mixer ("disp") registers follow at +0x1000. The DE33 clock
  // controller occupies 0x8000..0x8fff (see DE_CLOCK_BASE above).
  //
  // The mainline DE33 driver splits this into three "sub-modules":
  //   top      = DE_BASE            (global control / size / dbuffer)
  //   ccu      = DE_BASE + 0x8000
  //   top/disp = DE_BASE + 0x1000  (blender, channels, formatter, ...)
  #define DE_MIXER0		      (DE_BASE + 0x1000)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB		      (DE_MIXER0 + 0x0)
#elif defined(AWBM_PLATFORM_h616)
  // DE33 "top" module = the global registers at the start of the DE block.
  #define DE_MIXER0_GLB		      DE_BASE
#endif

#define DE_MIXER0_GLB_CTL             MEM(DE_MIXER0_GLB + 0x000)
#define DE_MIXER0_GLB_STS             MEM(DE_MIXER0_GLB + 0x004)

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x00C)
#elif defined(AWBM_PLATFORM_h616)
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x010)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_CLK           MEM(DE_MIXER0_GLB + 0x00C)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_BLD		      (DE_MIXER0 + 0x1000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the blender is part of the "disp" block at the same offset as on
  // the DE2 (mainline Linux: DE2_BLD_BASE). The DE33 blender register layout
  // differs from the DE2 one in the tail registers (BKCOLOR 0xf8, OUTSIZE
  // 0xf0, OUTCTL 0xf4), so the DE2-style DE_MIXER0_BLD_* macros above are
  // only used by the H3 code path; the H616 code uses the DE33_* macros.
  #define DE_MIXER0_BLD		      (DE_MIXER0 + 0x1000)
#endif

#define DE_MIXER0_BLD_FILL_COLOR_CTL  MEM(DE_MIXER0_BLD + 0x000)
#define DE_MIXER0_BLD_FILL_COLOR(x)   MEM(DE_MIXER0_BLD + 0x004 + x * 0x10)
#define DE_MIXER0_BLD_CH_ISIZE(x)     MEM(DE_MIXER0_BLD + 0x008 + x * 0x10)
#define DE_MIXER0_BLD_CH_OFFSET(x)    MEM(DE_MIXER0_BLD + 0x00C + x * 0x10)
#define DE_MIXER0_BLD_CH_RTCTL        MEM(DE_MIXER0_BLD + 0x080)
#define DE_MIXER0_BLD_PREMUL_CTL      MEM(DE_MIXER0_BLD + 0x084)
#define DE_MIXER0_BLD_BK_COLOR        MEM(DE_MIXER0_BLD + 0x088)
#define DE_MIXER0_BLD_SIZE            MEM(DE_MIXER0_BLD + 0x08C)
#define DE_MIXER0_BLD_CTL(x)          MEM(DE_MIXER0_BLD + 0x090 + x * 0x4)
#define DE_MIXER0_BLD_KEY_CTL         MEM(DE_MIXER0_BLD + 0x0B0)
#define DE_MIXER0_BLD_KEY_CON         MEM(DE_MIXER0_BLD + 0x0B4)
#define DE_MIXER0_BLD_KEY_MAX(x)      MEM(DE_MIXER0_BLD + 0x0C0 + x * 0x4)
#define DE_MIXER0_BLD_KEY_MIN(x)      MEM(DE_MIXER0_BLD + 0x0E0 + x * 0x4)
#define DE_MIXER0_BLD_OUT_COLOR       MEM(DE_MIXER0_BLD + 0x0FC)

// Overlay (layer) registers. The H616 (DE33) has a per-channel layout that
// is completely different from the DE2 one - the DE_MIXER0_OVL_V_* macros
// are mapped to the DE33 channel 0 layer below so that the shared code
// (display_swap_buffers()) keeps working.
#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_OVL_V	      (DE_MIXER0 + 0x2000)
#elif defined(AWBM_PLATFORM_h616)
  #define DE_MIXER0_OVL_V	      (DE_MIXER0 + 0x200)
#endif

#ifdef AWBM_PLATFORM_h3

  #define DE_MIXER0_OVL_V_ATTCTL(x)     MEM(DE_MIXER0_OVL_V + 0x00 + x * 0x30)
  #define DE_MIXER0_OVL_V_MBSIZE(x)     MEM(DE_MIXER0_OVL_V + 0x04 + x * 0x30)
  #define DE_MIXER0_OVL_V_COOR(x)       MEM(DE_MIXER0_OVL_V + 0x08 + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH0(x)     MEM(DE_MIXER0_OVL_V + 0x0C + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH1(x)     MEM(DE_MIXER0_OVL_V + 0x10 + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH2(x)     MEM(DE_MIXER0_OVL_V + 0x14 + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD0(x)  MEM(DE_MIXER0_OVL_V + 0x18 + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD1(x)  MEM(DE_MIXER0_OVL_V + 0x1C + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD2(x)  MEM(DE_MIXER0_OVL_V + 0x20 + x * 0x30)
  #define DE_MIXER0_OVL_V_BOT_LADD0(x)  MEM(DE_MIXER0_OVL_V + 0x24 + x * 0x30)
  #define DE_MIXER0_OVL_V_BOT_LADD1(x)  MEM(DE_MIXER0_OVL_V + 0x28 + x * 0x30)
  #define DE_MIXER0_OVL_V_BOT_LADD2(x)  MEM(DE_MIXER0_OVL_V + 0x2C + x * 0x30)
  #define DE_MIXER0_OVL_V_FILL_COLOR(x) MEM(DE_MIXER0_OVL_V + 0xC0 + x * 0x4)
  #define DE_MIXER0_OVL_V_TOP_HADD0     MEM(DE_MIXER0_OVL_V + 0xD0)
  #define DE_MIXER0_OVL_V_TOP_HADD1     MEM(DE_MIXER0_OVL_V + 0xD4)
  #define DE_MIXER0_OVL_V_TOP_HADD2     MEM(DE_MIXER0_OVL_V + 0xD8)
  #define DE_MIXER0_OVL_V_BOT_HADD0     MEM(DE_MIXER0_OVL_V + 0xDC)
  #define DE_MIXER0_OVL_V_BOT_HADD1     MEM(DE_MIXER0_OVL_V + 0xE0)
  #define DE_MIXER0_OVL_V_BOT_HADD2     MEM(DE_MIXER0_OVL_V + 0xE4)
  #define DE_MIXER0_OVL_V_SIZE          MEM(DE_MIXER0_OVL_V + 0xE8)

#elif defined(AWBM_PLATFORM_h616)

  // DE33: the layer of channel 0 (DE_MIXER0_OVL_V is the layer base). The
  // "x" (layer) argument is ignored, a DE33 channel has a single layer.
  #define DE_MIXER0_OVL_V_ATTCTL(x)     MEM(DE_MIXER0_OVL_V + 0x100)  // ATTR
  #define DE_MIXER0_OVL_V_MBSIZE(x)     MEM(DE_MIXER0_OVL_V + 0x104)  // SIZE
  #define DE_MIXER0_OVL_V_COOR(x)       MEM(DE_MIXER0_OVL_V + 0x108)  // COOR
  #define DE_MIXER0_OVL_V_PITCH0(x)     MEM(DE_MIXER0_OVL_V + 0x120)  // PITCH0
  #define DE_MIXER0_OVL_V_PITCH1(x)     MEM(DE_MIXER0_OVL_V + 0x124)  // PITCH1
  #define DE_MIXER0_OVL_V_PITCH2(x)     MEM(DE_MIXER0_OVL_V + 0x128)  // PITCH2
  #define DE_MIXER0_OVL_V_TOP_LADD0(x)  MEM(DE_MIXER0_OVL_V + 0x180)  // L0ADDR
  #define DE_MIXER0_OVL_V_TOP_LADD1(x)  MEM(DE_MIXER0_OVL_V + 0x184)  // L1ADDR
  #define DE_MIXER0_OVL_V_TOP_LADD2(x)  MEM(DE_MIXER0_OVL_V + 0x188)  // L2ADDR
  #define DE_MIXER0_OVL_V_SIZE          MEM(DE_MIXER0_OVL_V + 0x10c)  // HORSIZE

#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_VS_BASE	      (DE_MIXER0 + 0x20000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the vi_scaler of channel 0. NOTE: the DE33 vi_scaler register
  // layout is *not* the DE2 layout encoded in the DE_MIXER0_VS_* macros
  // below, so the H616 display code does not use them (scaling is set up
  // 1:1 via the channel/layer registers); they are only kept so that the
  // shared DE2 code paths compile.
  #define DE_MIXER0_VS_BASE	      (DE_MIXER0 + 0x3100)
#endif

#define DE_MIXER0_VS_CTRL             MEM(DE_MIXER0_VS_BASE + 0x00)
#define DE_MIXER0_VS_STATUS           MEM(DE_MIXER0_VS_BASE + 0x08)
#define DE_MIXER0_VS_FIELD_CTRL       MEM(DE_MIXER0_VS_BASE + 0x0C)
#define DE_MIXER0_VS_OUT_SIZE         MEM(DE_MIXER0_VS_BASE + 0x40)
#define DE_MIXER0_VS_Y_SIZE           MEM(DE_MIXER0_VS_BASE + 0x80)
#define DE_MIXER0_VS_Y_HSTEP          MEM(DE_MIXER0_VS_BASE + 0x88)
#define DE_MIXER0_VS_Y_VSTEP          MEM(DE_MIXER0_VS_BASE + 0x8C)
#define DE_MIXER0_VS_Y_HPHASE         MEM(DE_MIXER0_VS_BASE + 0x90)
#define DE_MIXER0_VS_Y_VPHASE0        MEM(DE_MIXER0_VS_BASE + 0x98)
#define DE_MIXER0_VS_Y_VPHASE1        MEM(DE_MIXER0_VS_BASE + 0x9C)
#define DE_MIXER0_VS_C_SIZE           MEM(DE_MIXER0_VS_BASE + 0xC0)
#define DE_MIXER0_VS_C_HSTEP          MEM(DE_MIXER0_VS_BASE + 0xC8)
#define DE_MIXER0_VS_C_VSTEP          MEM(DE_MIXER0_VS_BASE + 0xCC)
#define DE_MIXER0_VS_C_HPHASE         MEM(DE_MIXER0_VS_BASE + 0xD0)
#define DE_MIXER0_VS_C_VPHASE0        MEM(DE_MIXER0_VS_BASE + 0xD8)
#define DE_MIXER0_VS_C_VPHASE1        MEM(DE_MIXER0_VS_BASE + 0xDC)
#define DE_MIXER0_VS_Y_HCOEF0(x)      MEM(DE_MIXER0_VS_BASE + 0x200 + x * 4)
#define DE_MIXER0_VS_Y_HCOEF1(x)      MEM(DE_MIXER0_VS_BASE + 0x300 + x * 4)
#define DE_MIXER0_VS_Y_VCOEF(x)       MEM(DE_MIXER0_VS_BASE + 0x400 + x * 4)
#define DE_MIXER0_VS_C_HCOEF0(x)      MEM(DE_MIXER0_VS_BASE + 0x600 + x * 4)
#define DE_MIXER0_VS_C_HCOEF1(x)      MEM(DE_MIXER0_VS_BASE + 0x700 + x * 4)
#define DE_MIXER0_VS_C_VCOEF(x)       MEM(DE_MIXER0_VS_BASE + 0x800 + x * 4)

#ifdef AWBM_PLATFORM_h616

// ---------------------------------------------------------------------------
// DE33 (H616 / H618 / H700) specifics
//
// Register file (mainline Linux splits it into three sub-modules):
//   top  : DE_BASE + 0x0000 - global control (DE_MIXER0_GLB_* above)
//   ccu  : DE_BASE + 0x8000 - clocks/resets (DE_SCLK_GATE & friends)
//   disp : DE_BASE + 0x1000 - blender, channels, formatter (= DE_MIXER0)
//
// A channel (its layer, scaler and CSC) lives at map[n] * 0x20000 + 0x100 of
// the disp block. H616 mixer 0 has 4 channels with map = {0, 6, 7, 8};
// channel 0 is the "VI" channel (RGB/YUV input with the vi_scaler), 6..8 are
// the UI channels. Channel 0 is used here.

// DE33 CCU block - in addition to the gates/resets above, the DE33 driver
// writes two undocumented registers before use.
#define DE33_CCU_UNKNOWN0             MEM(DE_CLOCK_BASE + 0x024)
#define DE33_CCU_UNKNOWN1             MEM(DE_CLOCK_BASE + 0x028)

// Channel registers.
#define DE33_CH_BASE(n)               (DE_MIXER0 + (n) * 0x20000 + 0x100)
#define DE33_CH_PIPELINE_MODE(n)      MEM(DE33_CH_BASE(n) + 0x000)
#define DE33_CH_SIZE(n)               MEM(DE33_CH_BASE(n) + 0x004)
#define DE33_CH_COOR(n)               MEM(DE33_CH_BASE(n) + 0x008)
#define DE33_CH_HOSIZE(n)             MEM(DE33_CH_BASE(n) + 0x00C)
#define DE33_CH_VOSIZE(n)             MEM(DE33_CH_BASE(n) + 0x010)
#define DE33_CH_HSDA(n)               MEM(DE33_CH_BASE(n) + 0x014)
#define DE33_CH_VSDA(n)               MEM(DE33_CH_BASE(n) + 0x018)
#define DE33_CH_LBCF(n)               MEM(DE33_CH_BASE(n) + 0x01C)
#define DE33_CH_KEY_CTL(n)            MEM(DE33_CH_BASE(n) + 0x020)
  // PIPELINE_MODE: bits 2:0 select the data path (0 = layer direct, no
  // scaling; 6/7 = scalers), bit 5 = color (CSC) mode, bit 6 = color (CSC)
  // enable, bit 7 = channel enable.
#define DE33_CH_SEL_MASK              0x7
#define DE33_CH_COLOR_MODE            BIT(5)
#define DE33_CH_COLOR_EN              BIT(6)
#define DE33_CH_ENABLE                BIT(7)

// The layer of a channel (a DE33 channel has exactly one layer).
#define DE33_LAYER_BASE(n)            (DE33_CH_BASE(n) + 0x100)
#define DE33_LAYER_ATTR(n)            MEM(DE33_LAYER_BASE(n) + 0x100)
#define DE33_LAYER_SIZE(n)            MEM(DE33_LAYER_BASE(n) + 0x104)
#define DE33_LAYER_COOR(n)            MEM(DE33_LAYER_BASE(n) + 0x108)
#define DE33_LAYER_HORSIZE(n)         MEM(DE33_LAYER_BASE(n) + 0x10C)
#define DE33_LAYER_VOSIZE(n)          MEM(DE33_LAYER_BASE(n) + 0x110)
#define DE33_LAYER_PITCH0(n)          MEM(DE33_LAYER_BASE(n) + 0x120)
#define DE33_LAYER_PITCH1(n)          MEM(DE33_LAYER_BASE(n) + 0x124)
#define DE33_LAYER_PITCH2(n)          MEM(DE33_LAYER_BASE(n) + 0x128)
#define DE33_LAYER_L0ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x180)
#define DE33_LAYER_L1ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x184)
#define DE33_LAYER_L2ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x188)
  // ATTR (DE3/DE33): bits 31:24 burst?, 17:16 premultiply control,
  // 15:8 layer alpha, 7:4 input format, 0: 1 = RGB, 0 = YUV.
  // The format numbering is the DE3 one (not the DE2 one!):
  // 0 ARGB8888, 1 XRGB8888, 2 ABGR8888, 3 XBGR8888, 4 RGBA8888, 5 RGBX8888,
  // 6 BGRA8888, 7 BGRX8888, 8 RGB888, 9 BGR888, 10 RGB565, ...
  // Note: the mainline DE33 driver uses bit 0 as the *layer enable*
  // (SUN50I_DE33_LAYER_CTL_EN), so setting it satisfies both readings
  // (it is the layer enable on the DE2 as well).
#define DE33_LAYER_ATTR_ALPHA(v)      ((v) << 8)
#define DE33_LAYER_ATTR_FMT(v)        ((v) << 4)
#define DE33_LAYER_ATTR_RGB           BIT(0)
#define DE33_LAYER_FMT_XRGB8888       1

// Formatter (FMT); the DE33 formatter is in the disp block (on the DE3 it
// sits at 0xa8000). CTRL: bit 16 alpha_free, 17 csc, 20 yuv2rgb, 21 rgb2yuv.
#define DE33_FMT_BASE                 (DE_MIXER0 + 0x5000)
#define DE33_FMT_CTRL                 MEM(DE33_FMT_BASE + 0x000)
#define DE33_FMT_SIZE                 MEM(DE33_FMT_BASE + 0x004)
#define DE33_FMT_COEF(n)              MEM(DE33_FMT_BASE + 0x010 + (n) * 4)
#define DE33_FMT_LIMIT(lo, hi)        (((lo) & 0xfff) << 16 | ((hi) & 0xfff))

// Blender (mainline DE2_BLD_BASE is also used for the DE33).
#define DE33_BLD_BASE                 (DE_MIXER0 + 0x1000)
#define DE33_BLD_FC_COLOR(n)          MEM(DE33_BLD_BASE + 0x004 + (n) * 0x10)
#define DE33_BLD_FC_CTL(n)            MEM(DE33_BLD_BASE + 0x000)
#define DE33_BLD_INSIZE(n)            MEM(DE33_BLD_BASE + 0x008 + (n) * 0x10)
#define DE33_BLD_COORD(n)             MEM(DE33_BLD_BASE + 0x00C + (n) * 0x10)
#define DE33_BLD_PIPE_CTL             MEM(DE33_BLD_BASE + 0x080)
#define DE33_BLD_ROUTE                MEM(DE33_BLD_BASE + 0x084)
#define DE33_BLD_OUTSIZE              MEM(DE33_BLD_BASE + 0x0F0)
#define DE33_BLD_OUTCTL               MEM(DE33_BLD_BASE + 0x0F4)
#define DE33_BLD_BKCOLOR              MEM(DE33_BLD_BASE + 0x0F8)
#define DE33_BLD_MODE(p, l)           MEM(DE33_BLD_BASE + 0x090 + (p) * 0x10 + (l) * 4)
  // PIPE_CTL: bit n = pipeline n enable, bit 16+n = fill color for pipeline
  // n, bit 27 = fill color clear, bit 31 = fill color polarity.
#define DE33_BLD_PIPE_CTL_EN(n)       BIT(n)
#define DE33_BLD_PIPE_CTL_FC_EN(n)    BIT(16 + n)
  // "mode" of mainline: global alpha 0xff, layer alpha is used.
#define DE33_BLD_MODE_DEF             0xff100000
#define DE33_BLEND_COLOR_BLACK        0xff100000

#endif // AWBM_PLATFORM_h616


#ifdef AWBM_PLATFORM_h3

// Mixer 1
#define DE_MIXER1                     (DE_BASE + 0x200000)
#define DE_MIXER1_GLB                 (DE_MIXER1 + 0x0)
#define DE_MIXER1_GLB_CTL             MEM(DE_MIXER1_GLB + 0x000)
#define DE_MIXER1_GLB_STS             MEM(DE_MIXER1_GLB + 0x004)
#define DE_MIXER1_GLB_DBUFFER         MEM(DE_MIXER1_GLB + 0x008)
#define DE_MIXER1_GLB_SIZE            MEM(DE_MIXER1_GLB + 0x00C)

#define DE_MIXER1_BLD                 (DE_MIXER1 + 0x1000)
#define DE_MIXER1_BLD_FILL_COLOR_CTL  MEM(DE_MIXER1_BLD + 0x000)
#define DE_MIXER1_BLD_FILL_COLOR(x)   MEM(DE_MIXER1_BLD + 0x004 + x * 0x10)
#define DE_MIXER1_BLD_CH_ISIZE(x)     MEM(DE_MIXER1_BLD + 0x008 + x * 0x10)
#define DE_MIXER1_BLD_CH_OFFSET(x)    MEM(DE_MIXER1_BLD + 0x00C + x * 0x10)
#define DE_MIXER1_BLD_CH_RTCTL        MEM(DE_MIXER1_BLD + 0x080)
#define DE_MIXER1_BLD_PREMUL_CTL      MEM(DE_MIXER1_BLD + 0x084)
#define DE_MIXER1_BLD_BK_COLOR        MEM(DE_MIXER1_BLD + 0x088)
#define DE_MIXER1_BLD_SIZE            MEM(DE_MIXER1_BLD + 0x08C)
#define DE_MIXER1_BLD_CTL(x)          MEM(DE_MIXER1_BLD + 0x090 + x * 0x4)
#define DE_MIXER1_BLD_KEY_CTL         MEM(DE_MIXER1_BLD + 0x0B0)
#define DE_MIXER1_BLD_KEY_CON         MEM(DE_MIXER1_BLD + 0x0B4)
#define DE_MIXER1_BLD_KEY_MAX(x)      MEM(DE_MIXER1_BLD + 0x0C0 + x * 0x4)
#define DE_MIXER1_BLD_KEY_MIN(x)      MEM(DE_MIXER1_BLD + 0x0E0 + x * 0x4)
#define DE_MIXER1_BLD_OUT_COLOR       MEM(DE_MIXER1_BLD + 0x0FC)

#define DE_MIXER1_OVL_V               (DE_MIXER1 + 0x2000)
#define DE_MIXER1_OVL_V_ATTCTL(x)     MEM(DE_MIXER1_OVL_V + 0x00 + x * 0x30)
#define DE_MIXER1_OVL_V_MBSIZE(x)     MEM(DE_MIXER1_OVL_V + 0x04 + x * 0x30)
#define DE_MIXER1_OVL_V_COOR(x)       MEM(DE_MIXER1_OVL_V + 0x08 + x * 0x30)
#define DE_MIXER1_OVL_V_PITCH0(x)     MEM(DE_MIXER1_OVL_V + 0x0C + x * 0x30)
#define DE_MIXER1_OVL_V_PITCH1(x)     MEM(DE_MIXER1_OVL_V + 0x10 + x * 0x30)
#define DE_MIXER1_OVL_V_PITCH2(x)     MEM(DE_MIXER1_OVL_V + 0x14 + x * 0x30)
#define DE_MIXER1_OVL_V_TOP_LADD0(x)  MEM(DE_MIXER1_OVL_V + 0x18 + x * 0x30)
#define DE_MIXER1_OVL_V_TOP_LADD1(x)  MEM(DE_MIXER1_OVL_V + 0x1C + x * 0x30)
#define DE_MIXER1_OVL_V_TOP_LADD2(x)  MEM(DE_MIXER1_OVL_V + 0x20 + x * 0x30)
#define DE_MIXER1_OVL_V_BOT_LADD0(x)  MEM(DE_MIXER1_OVL_V + 0x24 + x * 0x30)
#define DE_MIXER1_OVL_V_BOT_LADD1(x)  MEM(DE_MIXER1_OVL_V + 0x28 + x * 0x30)
#define DE_MIXER1_OVL_V_BOT_LADD2(x)  MEM(DE_MIXER1_OVL_V + 0x2C + x * 0x30)
#define DE_MIXER1_OVL_V_FILL_COLOR(x) MEM(DE_MIXER1_OVL_V + 0xC0 + x * 0x4)
#define DE_MIXER1_OVL_V_TOP_HADD0     MEM(DE_MIXER1_OVL_V + 0xD0)
#define DE_MIXER1_OVL_V_TOP_HADD1     MEM(DE_MIXER1_OVL_V + 0xD4)
#define DE_MIXER1_OVL_V_TOP_HADD2     MEM(DE_MIXER1_OVL_V + 0xD8)
#define DE_MIXER1_OVL_V_BOT_HADD0     MEM(DE_MIXER1_OVL_V + 0xDC)
#define DE_MIXER1_OVL_V_BOT_HADD1     MEM(DE_MIXER1_OVL_V + 0xE0)
#define DE_MIXER1_OVL_V_BOT_HADD2     MEM(DE_MIXER1_OVL_V + 0xE4)
#define DE_MIXER1_OVL_V_SIZE          MEM(DE_MIXER1_OVL_V + 0xE8)

#define DE_MIXER1_OVL_UI               (DE_MIXER1 + 0x3000)
#define DE_MIXER1_OVL_UI_ATTR_CTL(x)   *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x00 + x * 0x20)
#define DE_MIXER1_OVL_UI_MBSIZE(x)     *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x04 + x * 0x20)
#define DE_MIXER1_OVL_UI_COOR(x)       *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x08 + x * 0x20)
#define DE_MIXER1_OVL_UI_PITCH(x)      *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x0C + x * 0x20)
#define DE_MIXER1_OVL_UI_TOP_LADD(x)   *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x10 + x * 0x20)
#define DE_MIXER1_OVL_UI_BOT_LADD(x)   *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x14 + x * 0x20)
#define DE_MIXER1_OVL_UI_FILL_COLOR(x) *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x18 + x * 0x4)
#define DE_MIXER1_OVL_UI_TOP_HADD      *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x80)
#define DE_MIXER1_OVL_UI_BOT_HADD      *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x84)
#define DE_MIXER1_OVL_UI_SIZE          *(volatile uint32_t *)(DE_MIXER1_OVL_UI + 0x88)

#define DE_MIXER1_VS_BASE             (DE_MIXER1 + 0x20000)
#define DE_MIXER1_VS_CTRL             MEM(DE_MIXER1_VS_BASE + 0x00)
#define DE_MIXER1_VS_STATUS           MEM(DE_MIXER1_VS_BASE + 0x08)
#define DE_MIXER1_VS_FIELD_CTRL       MEM(DE_MIXER1_VS_BASE + 0x0C)
#define DE_MIXER1_VS_OUT_SIZE         MEM(DE_MIXER1_VS_BASE + 0x40)
#define DE_MIXER1_VS_Y_SIZE           MEM(DE_MIXER1_VS_BASE + 0x80)
#define DE_MIXER1_VS_Y_HSTEP          MEM(DE_MIXER1_VS_BASE + 0x88)
#define DE_MIXER1_VS_Y_VSTEP          MEM(DE_MIXER1_VS_BASE + 0x8C)
#define DE_MIXER1_VS_Y_HPHASE         MEM(DE_MIXER1_VS_BASE + 0x90)
#define DE_MIXER1_VS_Y_VPHASE0        MEM(DE_MIXER1_VS_BASE + 0x98)
#define DE_MIXER1_VS_Y_VPHASE1        MEM(DE_MIXER1_VS_BASE + 0x9C)
#define DE_MIXER1_VS_C_SIZE           MEM(DE_MIXER1_VS_BASE + 0xC0)
#define DE_MIXER1_VS_C_HSTEP          MEM(DE_MIXER1_VS_BASE + 0xC8)
#define DE_MIXER1_VS_C_VSTEP          MEM(DE_MIXER1_VS_BASE + 0xCC)
#define DE_MIXER1_VS_C_HPHASE         MEM(DE_MIXER1_VS_BASE + 0xD0)
#define DE_MIXER1_VS_C_VPHASE0        MEM(DE_MIXER1_VS_BASE + 0xD8)
#define DE_MIXER1_VS_C_VPHASE1        MEM(DE_MIXER1_VS_BASE + 0xDC)
#define DE_MIXER1_VS_Y_HCOEF0(x)      MEM(DE_MIXER1_VS_BASE + 0x200 + x * 4)
#define DE_MIXER1_VS_Y_HCOEF1(x)      MEM(DE_MIXER1_VS_BASE + 0x300 + x * 4)
#define DE_MIXER1_VS_Y_VCOEF(x)       MEM(DE_MIXER1_VS_BASE + 0x400 + x * 4)
#define DE_MIXER1_VS_C_HCOEF0(x)      MEM(DE_MIXER1_VS_BASE + 0x600 + x * 4)
#define DE_MIXER1_VS_C_HCOEF1(x)      MEM(DE_MIXER1_VS_BASE + 0x700 + x * 4)
#define DE_MIXER1_VS_C_VCOEF(x)       MEM(DE_MIXER1_VS_BASE + 0x800 + x * 4)

#define DE_MIXER1_UIS_BASE(n)         (DE_MIXER1 + 0x40000 + 0x10000 * (n))
#define DE_MIXER1_UIS_CTRL(n)         MEM(DE_MIXER1_UIS_BASE(n) + 0x00)
#define DE_MIXER1_UIS_STATUS(n)       MEM(DE_MIXER1_UIS_BASE(n) + 0x08)
#define DE_MIXER1_UIS_FIELD_CTRL(n)   MEM(DE_MIXER1_UIS_BASE(n) + 0x0C)
#define DE_MIXER1_UIS_OUT_SIZE(n)     MEM(DE_MIXER1_UIS_BASE(n) + 0x40)
#define DE_MIXER1_UIS_IN_SIZE(n)      MEM(DE_MIXER1_UIS_BASE(n) + 0x80)
#define DE_MIXER1_UIS_HSTEP(n)        MEM(DE_MIXER1_UIS_BASE(n) + 0x88)
#define DE_MIXER1_UIS_VSTEP(n)        MEM(DE_MIXER1_UIS_BASE(n) + 0x8C)
#define DE_MIXER1_UIS_HPHASE(n)       MEM(DE_MIXER1_UIS_BASE(n) + 0x90)
#define DE_MIXER1_UIS_VPHASE0(n)      MEM(DE_MIXER1_UIS_BASE(n) + 0x98)
#define DE_MIXER1_UIS_VPHASE1(n)      MEM(DE_MIXER1_UIS_BASE(n) + 0x9C)
#define DE_MIXER1_UIS_HCOEF(n, x)     MEM(DE_MIXER1_UIS_BASE(n) + 0x200 + x * 4)

#endif // AWBM_PLATFORM_h3

#define DE_SIZE(x, y) ((((y)-1) << 16) | ((x)-1))
#define DE_SIZE_PHYS  DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y)

#ifdef AWBM_PLATFORM_h3

#define DE_WB                         (DE_BASE + 0x10000)

#define DE_WB_GCTRL        MEM(DE_WB + 0x00)
#define DE_WB_SIZE         MEM(DE_WB + 0x04)
#define DE_WB_A_CH0_ADDR   MEM(DE_WB + 0x10)
#define DE_WB_A_CH1_ADDR   MEM(DE_WB + 0x14)
#define DE_WB_B_CH0_ADDR   MEM(DE_WB + 0x20)
#define DE_WB_B_CH1_ADDR   MEM(DE_WB + 0x24)
#define DE_WB_CH0_PITCH    MEM(DE_WB + 0x30)
#define DE_WB_CH12_PITCH   MEM(DE_WB + 0x34)
#define DE_WB_ADDR_SWITCH  MEM(DE_WB + 0x40)
#define DE_WB_FORMAT       MEM(DE_WB + 0x44)
#define DE_WB_CH0_HCOEF(n) MEM(DE_WB + 0x200 + (n) * 4)
#define DE_WB_CH1_HCOEF(n) MEM(DE_WB + 0x280 + (n) * 4)
#define DE_WB_STATUS       MEM(DE_WB + 0x4C)
#define DE_WB_CROP_SIZE    MEM(DE_WB + 0x0C)
#define DE_WB_BYPASS       MEM(DE_WB + 0x54)
#define DE_WB_CS_HORZ      MEM(DE_WB + 0x70)
#define DE_WB_CS_VERT      MEM(DE_WB + 0x74)
#define DE_WB_FS_INSIZE    MEM(DE_WB + 0x80)
#define DE_WB_FS_OUTSIZE   MEM(DE_WB + 0x84)
#define DE_WB_FS_HSTEP     MEM(DE_WB + 0x88)
#define DE_WB_FS_VSTEP     MEM(DE_WB + 0x8C)
#define DE_WB_INT          MEM(DE_WB + 0x48)

#endif	// AWBM_PLATFORM_h3

void display_set_mode(int x, int y, int ovx, int ovy);
void display_swap_buffers();
void display_clear_active_buffer(void);
void display_enable_filter(int onoff);

extern int display_single_buffer;

extern volatile uint32_t *display_active_buffer;
extern volatile uint32_t *display_visible_buffer;

void display_scaler_set_coeff(uint32_t hstep, int sub);
void display_scaler_nearest_neighbour(void);

struct display_phys_mode_t {
  int pixclk;

  int hactive;
  int hfront_porch;
  int hsync_width;
  int hback_porch;
  int hsync_pol;

  int vactive;
  int vfront_porch;
  int vsync_width;
  int vback_porch;
  int vsync_pol;

  int hdmi;
};

void hook_display_vblank(void);

int display_init(const struct display_phys_mode_t *mode);

void display_capture_init(int x, int y);
void display_capture_set_out_bufs(void *luma_buf, void *chroma_buf);
void display_capture_kick(void);
void display_capture_stop(void);
int display_capture_frame_ready(void **luma_buf, void **chroma_buf);
void display_capture_ack_frame(void);

void display_g2d_blit(void *src, int src_total_w, int src_total_h, int src_x, int src_y, int src_w, int src_h, void *dst, int dst_total_w, int dst_total_h, int dst_x, int dst_y, int dst_w, int dst_h);

#ifdef __cplusplus
}
#endif

#endif
