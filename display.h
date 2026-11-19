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

// HDMI controller output resolution. NB: changing the resolution requires
// changes in the HDMI controller register settings as well.
#define DISPLAY_PHYS_RES_X	(display_is_digital ? default_timing.hactive.typ : 720)
#define DISPLAY_PHYS_RES_Y	(display_is_digital ? default_timing.vactive.typ : (display_is_pal ? 576 : 480))

#define VIDEO_RAM_BYTES 0x180000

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

// GINT0 / GINT1 interrupt bits. The bit layout is the same on both SoCs, the
// channel that carries the display output and the tick source are not, so the
// bit that the shared display_init() writes is picked per platform here.
#ifdef AWBM_PLATFORM_h3
  // H3 TCON0: the datasheet's "TCON1_*" names are channel 1, the channel the
  // H3's HDMI output runs on. Writing 0 to a flag bit clears it; the H3 path
  // arms the channel-1 line interrupt at line 1 (GINT1 = 1).
  #define LCD0_GINT0_LINE_INT_EN  BIT(28)
  #define LCD0_GINT0_VB_INT_EN    BIT(30)
  #define LCD0_GINT0_VB_FLAG      BIT(14)
  #define LCD0_GINT0_LINE_FLAG    BIT(12)
  #define LCD0_TICK_INT_EN        LCD0_GINT0_LINE_INT_EN
  #define LCD0_TICK_INT_LINE      1
#elif defined(AWBM_PLATFORM_h616)
  // TCON_TV0 (0x06515000). Its display output comes from channel 1, i.e. the
  // TCON1_* register block, so the LCD0_TCON1_* macros above are the ones the
  // H616 path uses.
  // SRC_CTL bits 2:0: data source of the channel (0 = DE).
  #define LCD0_TCON1_SRC_CTL    MEM(LCD0_BASE + 0x040)
  // Pad control: on the H6/H616 TCON_TV the pads that matter are the *channel
  // 0* pad registers (0x88, 0x8c) although the active channel is 1; the channel
  // 1 pad registers (0xf0, 0xf4) are only used by the R40's channel 1 output.
  #define LCD0_TCON1_IO_POL     MEM(LCD0_BASE + 0x088)
  #define LCD0_TCON1_IO_TRI     MEM(LCD0_BASE + 0x08C)
  #define LCD0_TCON0_IO_POL     LCD0_TCON1_IO_POL      // 0x88 alias
  #define LCD0_TCON0_IO_TRI     LCD0_TCON1_IO_TRI      // 0x8c alias
  #define LCD0_TCON1_IO_POL_CH1 MEM(LCD0_BASE + 0x0F0) // TCON1_IO_POL_REG
  #define LCD0_TCON1_IO_TRI_CH1 MEM(LCD0_BASE + 0x0F4) // TCON1_IO_TRI_REG
  #define LCD0_IO_POL_DCLK_PHASE(p) ((((p) & 3)) << 28)
  #define LCD0_IO_POL_DE_NEG        BIT(27)
  #define LCD0_IO_POL_DCLK_NEG      BIT(26)
  #define LCD0_IO_POL_HSYNC_POS     BIT(25)
  #define LCD0_IO_POL_VSYNC_POS     BIT(24)
  // IO_TRI: bits 25/24 tri-state HSYNC/VSYNC, bits n:0 tri-state data pin n. On
  // the H616 the DE -> TCON -> HDMI path is internal, there are no LCD pins.
  #define LCD0_IO_TRI_HSYNC_DIS     BIT(25)
  #define LCD0_IO_TRI_VSYNC_DIS     BIT(24)
  #define LCD0_IO_TRI_ALL           0xffffffff
  #define LCD0_GCTL_ENABLE          BIT(31)
  #define LCD0_GCTL_PAD_SEL         BIT(1)
  #define LCD0_GCTL_IOMAP_TCON1     BIT(0)
  // TV_BASIC0/1/2 (manual 7.1.6.8..10): bits 27:16 XI/LS_XO/TV_XO "source
  // width is X+1", bits 11:0 YI/LS_YO/TV_YO "source height is Y+1". This is
  // the mirror image of the DE's size registers (DE_SIZE = linux's
  // SUN8I_MIXER_SIZE, H in the high half); linux's SUN4I_TCON1_BASIC0_X/_Y
  // and this repository's working H3 h3_lcd.c LCDC_X/LCDC_Y use the same
  // X-high layout as here. Feeding the DE order to the TCON makes it expect
  // 1080 pixels per line while the DE33 sends 1920 -> TV_FIFO_UNDERFLOW.
  #define TCON_SIZE(x, y)           (((((x) - 1) & 0xfff) << 16) | (((y) - 1) & 0xfff))
  // TV_DEBUG_REG (manual 7.1.6.15): bit 30 latches a TX FIFO underflow, bits
  // 11:0 count the scan line, so the pair shows whether the TCON generates
  // timing at all and whether it underruns the DE's data.
  #define LCD0_DEBUG_REG            MEM(LCD0_BASE + 0x0FC)
  #define LCD0_DEBUG_FIFO_UNDERFLOW BIT(30)
  #define LCD0_DEBUG_CURRENT_LINE   0xfff
  // GINT0 (manual 7.1.6.2): bit30 TV_VB_INT_EN, bit14 TV_VB_INT_FLAG (write 0
  // to clear), bit28/bit12 the line interrupt and its flag, GINT1 bits 11:0 the
  // line number. Bit31 is documented as "/" here, and it is the one the working
  // stack enables: linux names GINT0 BIT(31 - pipe) VBLANK_ENABLE(pipe) and the
  // 0x06515000 trace of Allwinner's driver writes 0xc8005000, i.e. bit31 and
  // bit30. With bit30 alone the flag bit14 latches (console "GINT0 0x40005000")
  // and no vblank interrupt is ever signaled.
  #define LCD0_GINT0_VB_INT_EN  (BIT(31) | BIT(30))
  #define LCD0_GINT0_VB_FLAG    BIT(14)
  #define LCD0_GINT0_LINE_INT_EN BIT(28)
  #define LCD0_GINT0_LINE_FLAG   BIT(12)
  // Tick source: the vblank interrupt, once per frame - what linux and
  // Allwinner's driver enable, and the only source whose flag (bit14) is
  // observed to be cleared by the acknowledge in interrupts.c. The line
  // interrupt is not usable: its flag (bit12) latched with GINT1 = 0 in the
  // pre-fix log (GINT0 0xc0001000) and stayed clear with the same GINT1 and
  // bit28 enabled (GINT0 0x10004000), i.e. SY1 never reaches the programmed
  // line on this TCON_TV.
  #define LCD0_TICK_INT_EN      LCD0_GINT0_VB_INT_EN
  #define LCD0_TICK_INT_LINE    0

// TCON TOP (0x06510000), the block between the DE33 mixer and the TCONs. It
// has to route mixer 0 to a TCON and open that path's clock gate. Its bus
// clock/reset is DISPLAY_IF_TOP_BGR_REG (CCU 0xb5c, bit 0 gate / bit 16 reset).
  #define TCON_TOP_BASE             0x06510000
  #define TCON_TOP_PORT_SEL         MEM(TCON_TOP_BASE + 0x01c)
  #define TCON_TOP_GATE_SRC         MEM(TCON_TOP_BASE + 0x020)
  // PORT_SEL bits 1:0 = the TCON that mixer 0 drives (bits 5:4: mixer 1). The
  // H6 family's indices: 0 = TCON_LCD0, 1 = TCON_LCD1, 2 = TCON_TV0,
  // 3 = TCON_TV1; an HDMI-capable TCON has to be index 2 or 3. The H616
  // manual has no TCON TOP section at all, this layout is the one the
  // reference kernel's H616 machine uses (tcon_top compatible
  // "allwinner,sun50i-h6-tcon-top" + drivers/gpu/drm/sun4i/sun8i_tcon_top.c).
  #define TCON_TOP_PORT_DE0_MSK     (0x3 << 0)
  #define TCON_TOP_PORT_DE0_TV0     2
  #define TCON_TOP_PORT_DE1_MSK     (0x3 << 4)
  // GATE_SRC bits 29:28 = the TCON that drives the HDMI input. The field is
  // "TCON index - 1" (linux sun8i_tcon_top.c set_hdmi_src() rejects every
  // tcon < 2 and writes tcon - 1), so the HDMI TX is fed from TCON_TV0 only
  // with 1: at the reset value 0 it is fed from TCON_TV1, which is not
  // clocked, and the HDMI 3D TX PHY has no TMDS clock to lock onto.
  // Bits 24/20/16 gate the TCON_TV1/TCON_TV0/DSI paths.
  #define TCON_TOP_HDMI_SRC_MSK     (0x3 << 28)
  #define TCON_TOP_HDMI_SRC(v)      (((v) & 3) << 28)
  #define TCON_TOP_HDMI_SRC_TV0     1
  #define TCON_TOP_TCON_TV0_GATE    BIT(20)
  #define TCON_TOP_TCON_TV1_GATE    BIT(24)
  #define TCON_TOP_TCON_DSI_GATE    BIT(16)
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
  // The H616's HDMI stream runs through TCON_TV0 (0x06515000), whose interrupt
  // is GIC_SPI 66 (linux sun50i-h616.dtsi: lcd-controller@6515000). irq_enable()
  // numbers an interrupt by its GIC index (SPI + 32; the H3's 118 = SPI 86),
  // so this is 98 - the H616 manual's interrupt-table row for TCON_TV0.
  #define LCD0_IRQ 98
  #define LCD1_IRQ 99
#endif

// Display Engine: DE2 on the H3, DE33 on the H616.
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
  // DE33 (H616): the mixer register file is spread over the windows listed in
  // the DE33 section below. DE_MIXER0 is the "engine" window, at the same
  // numeric address as the DE2's mixer 0.
  #define DE_MIXER0		      (DE_BASE + 0x100000)
  // "top" (global) and "disp" (blender) windows of the DE33.
  #define DE33_TOP_BASE		      (DE_BASE + 0x008100)
  #define DE33_DISP_BASE	      (DE_BASE + 0x280000)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB		      (DE_MIXER0 + 0x0)
#elif defined(AWBM_PLATFORM_h616)
  // DE33 "top" module = the global registers, not the start of the DE block.
  #define DE_MIXER0_GLB		      DE33_TOP_BASE
#endif

#define DE_MIXER0_GLB_CTL             MEM(DE_MIXER0_GLB + 0x000)
#define DE_MIXER0_GLB_STS             MEM(DE_MIXER0_GLB + 0x004)

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x00C)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the size and the DBuffer registers swapped places versus the DE2.
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x010)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_CLK           MEM(DE_MIXER0_GLB + 0x00C)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_BLD		      (DE_MIXER0 + 0x1000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the blender is at offset 0x1000 in the "disp" window and has the DE2
  // layout.
  #define DE_MIXER0_BLD		      (DE33_DISP_BASE + 0x1000)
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

// Overlay (layer) registers. The DE33's per-channel layout is completely
// different from the DE2 one, so the DE_MIXER0_OVL_V_* macros are mapped to the
// DE33 channel 0 layer below to keep the shared code working.
#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_OVL_V	      (DE_MIXER0 + 0x2000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: channel 0's layer register block. A DE33 channel sits at
  // map[n] * 0x20000 + 0x1000 of the engine window (mixer 0's map is
  // {0, 6, 7, 8}), so channel 0's layer 0 is at DE_MIXER0 + 0x1000.
  #define DE_MIXER0_OVL_V	      (DE_MIXER0 + 0x1000)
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

  // DE33: DE_MIXER0_OVL_V is channel 0's layer block. A DE33 VI channel has a
  // single layer and uses the DE2 layer register offsets, so the DE2 macro set
  // applies unchanged ("x" is the layer index, always 0 here). The overlay size
  // register is at channel base + 0xe8.
  #define DE_MIXER0_OVL_V_ATTCTL(x)     MEM(DE_MIXER0_OVL_V + 0x00 + x * 0x30)
  #define DE_MIXER0_OVL_V_MBSIZE(x)     MEM(DE_MIXER0_OVL_V + 0x04 + x * 0x30)
  #define DE_MIXER0_OVL_V_COOR(x)       MEM(DE_MIXER0_OVL_V + 0x08 + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH0(x)     MEM(DE_MIXER0_OVL_V + 0x0C + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH1(x)     MEM(DE_MIXER0_OVL_V + 0x10 + x * 0x30)
  #define DE_MIXER0_OVL_V_PITCH2(x)     MEM(DE_MIXER0_OVL_V + 0x14 + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD0(x)  MEM(DE_MIXER0_OVL_V + 0x18 + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD1(x)  MEM(DE_MIXER0_OVL_V + 0x1C + x * 0x30)
  #define DE_MIXER0_OVL_V_TOP_LADD2(x)  MEM(DE_MIXER0_OVL_V + 0x20 + x * 0x30)
  #define DE_MIXER0_OVL_V_SIZE          MEM(DE_MIXER0_OVL_V + 0xE8)

#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_VS_BASE	      (DE_MIXER0 + 0x20000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the vi_scaler of channel 0. Its register layout is *not* the DE2 one
  // that the DE_MIXER0_VS_* macros below encode, so the H616 code does not use
  // them (it runs 1:1 through the channel/layer registers); they exist only so
  // that the shared DE2 code paths compile.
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
// DE33 (H616) specifics. The register file is spread over several windows:
//   ccu   : DE_BASE + 0x8000     clock gates, resets, dividers
//   top   : DE_BASE + 0x8100     global control/size/clock/DBuffer
//   engine: DE_BASE + 0x100000   channels, layers, CSCs, scalers
//   disp  : DE_BASE + 0x280000   the blender block
// Mixer 0 has 4 channels with map = {0, 6, 7, 8}: channel 0 is the "VI"
// channel (RGB/YUV input, it has the vi_scaler), channels 1..3 are the "UI"
// channels. This framework uses channel 0.

// SRAM C owner switch, SYS_CFG 0x03000004 bit 24 (1 = CPU). The DE keeps its
// line buffers in the 64 KB it lends to SRAM C (manual 3.5.2.1), the reset
// state hands that SRAM to the CPU, and with it there the mixer core does not
// run: its engine/disp windows stop answering and the TCON FIFO underflows.
// Neither the register nor the bit is documented; the encoding is mainline's
// sram row for "allwinner,sun50i-a64-sram-c" (reg 0x04, 24:24, 0 = de2) and
// u-boot's sunxi_de2_composer_init().
#define SYS_CFG_SRAM_C_CTRL           MEM(0x03000004)
#define SYS_CFG_SRAM_C_OWNER_CPU      BIT(24)

// DE33 CCU block: besides the gates/resets, two undocumented registers have to
// be written before use: 0 at base + 0x24 and 0xa980 at base + 0x28.
#define DE33_CCU_UNKNOWN0             MEM(DE_CLOCK_BASE + 0x024)
#define DE33_CCU_UNKNOWN1             MEM(DE_CLOCK_BASE + 0x028)

// Channels. Mixer 0 has 4 of them (1 "VI" + 3 "UI") in 0x20000-byte slots of
// the engine window; its slot map is {0, 6, 7, 8}, so channel_base =
// map[channel] * 0x20000 + 0x1000. Inside a slot: +0x1000 layer registers,
// +0x1100 channel/pipeline registers, +0x4000 vi_scaler; the CSC of a channel
// sits 0x200 below the channel base.
#define DE33_CH_MAP(n)                ((n) == 0 ? 0 : (n) + 5) // {0,6,7,8}
#define DE33_CH_BLOCK(n)              (DE_MIXER0 + DE33_CH_MAP(n) * 0x20000)
#define DE33_LAYER_BASE(n)            (DE33_CH_BLOCK(n) + 0x1000)
#define DE33_CH_BASE(n)               (DE33_CH_BLOCK(n) + 0x1100)
#define DE33_CSC_BASE(n)              (DE33_LAYER_BASE(n) - 0x200)
#define DE33_VS_BASE(n)               (DE33_LAYER_BASE(n) + 0x3000)
#define DE33_VS_CTRL(n)               MEM(DE33_VS_BASE(n) + 0x000)  // bit 0 EN

// Channel (pipeline) registers.
#define DE33_CH_PIPELINE_MODE(n)      MEM(DE33_CH_BASE(n) + 0x000)
#define DE33_CH_SIZE(n)               MEM(DE33_CH_BASE(n) + 0x004)
#define DE33_CH_COOR(n)               MEM(DE33_CH_BASE(n) + 0x008)
#define DE33_CH_HOSIZE(n)             MEM(DE33_CH_BASE(n) + 0x00C)
#define DE33_CH_VOSIZE(n)             MEM(DE33_CH_BASE(n) + 0x010)
#define DE33_CH_HSDA(n)               MEM(DE33_CH_BASE(n) + 0x014)
#define DE33_CH_VSDA(n)               MEM(DE33_CH_BASE(n) + 0x018)
#define DE33_CH_LBCF(n)               MEM(DE33_CH_BASE(n) + 0x01C)
#define DE33_CH_KEY_CTL(n)            MEM(DE33_CH_BASE(n) + 0x020)
  // PIPELINE_MODE bits 2:0 select the data path (0 = layer direct, no scaling;
  // 6/7 = the scalers).
#define DE33_CH_SEL_MASK              0x7
#define DE33_CH_COLOR_MODE            BIT(5)
#define DE33_CH_COLOR_EN              BIT(6)
#define DE33_CH_ENABLE                BIT(7)

// The layer of a channel: a DE33 channel has exactly one layer, so "n" is the
// channel number. The DE33 kept the DE2 layer register offsets.
#define DE33_LAYER_ATTR(n)            MEM(DE33_LAYER_BASE(n) + 0x000)
#define DE33_LAYER_SIZE(n)            MEM(DE33_LAYER_BASE(n) + 0x004)
#define DE33_LAYER_COOR(n)            MEM(DE33_LAYER_BASE(n) + 0x008)
#define DE33_LAYER_PITCH0(n)          MEM(DE33_LAYER_BASE(n) + 0x00C)
#define DE33_LAYER_PITCH1(n)          MEM(DE33_LAYER_BASE(n) + 0x010)
#define DE33_LAYER_PITCH2(n)          MEM(DE33_LAYER_BASE(n) + 0x014)
#define DE33_LAYER_L0ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x018)
#define DE33_LAYER_L1ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x01C)
#define DE33_LAYER_L2ADDR(n)          MEM(DE33_LAYER_BASE(n) + 0x020)
#define DE33_LAYER_OVL_SIZE(n)        MEM(DE33_LAYER_BASE(n) + 0x0E8)
  // Coarse-scaling dividers (bits 31:16 N, 15:0 M), 0 = no coarse scaling.
#define DE33_LAYER_HDS_Y(n)           MEM(DE33_LAYER_BASE(n) + 0x0F0)
#define DE33_LAYER_HDS_UV(n)          MEM(DE33_LAYER_BASE(n) + 0x0F4)
#define DE33_LAYER_VDS_Y(n)           MEM(DE33_LAYER_BASE(n) + 0x0F8)
#define DE33_LAYER_VDS_UV(n)          MEM(DE33_LAYER_BASE(n) + 0x0FC)

  // ATTR alpha mode: "pixel" while the layer is fully opaque; UI channels use
  // "layer", the VI channel "combined" (its global alpha is the FCC register
  // below).
#define DE33_LAYER_ATTR_EN            BIT(0)
#define DE33_LAYER_ATTR_ALPHA_MODE(m) ((m) << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_PIXEL    (0 << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_LAYER    (1 << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_COMBINED (2 << 1)
#define DE33_LAYER_ATTR_FMT(v)        ((v) << 8)
#define DE33_LAYER_ATTR_RGB           BIT(15)
#define DE33_LAYER_ATTR_ALPHA(v)      ((v) << 24)
#define DE33_LAYER_FMT_XRGB8888       4 // DE2 format numbering

// CSC (color space conversion unit) of a channel; used for YCbCr input only.
// Its coefficients are 17 bit signed Q13 values.
#define DE33_CSC_CTRL(n)              MEM(DE33_CSC_BASE(n) + 0x000)
#define DE33_CSC_COEFF(n, i)          MEM(DE33_CSC_BASE(n) + 0x010 + (i) * 4)
#define DE33_CSC_EN                   BIT(0)

// Sub-engine EN registers of the DE33 engine window: none of these
// enhancement units is needed for a plain RGB framebuffer, so all are kept
// disabled (write 0) - except FCC, which provides the VI global alpha.
#define DE33_EN_FCE                   (DE_MIXER0 + 0x70000)
#define DE33_EN_PEAK                  (DE_MIXER0 + 0x70800)
#define DE33_EN_LCTI                  (DE_MIXER0 + 0x71000)
#define DE33_EN_BLS                   (DE_MIXER0 + 0x71800)
#define DE33_EN_FCC                   (DE_MIXER0 + 0x72000)
#define DE33_EN_DNS                   (DE_MIXER0 + 0x80000)
#define DE33_EN_DRC                   (DE_MIXER0 + 0xa0000)
#define DE33_EN_FMT                   (DE_MIXER0 + 0xa8000)
#define DE33_EN_CDC0                  (DE_MIXER0 + 0xd0000)
#define DE33_EN_CDC1                  (DE_MIXER0 + 0xd8000)
  // Global alpha of the VI channel: on a DE33 (a single VI channel) the
  // layer alpha goes to the FCC unit at 0xaa000 + 0x90, not to the ALPHA
  // field of the layer attribute register.
#define DE33_FCC_GLOBAL_ALPHA         MEM(DE_MIXER0 + 0xaa090)
#define DE33_FCC_SET_GLOBAL_ALPHA(v)  ((v) << 24)
#define DE33_FMT_CTRL                 MEM(DE_MIXER0 + 0xa8004)

// Blender: at offset 0x1000 in the DE33 "disp" window, with the DE2 layout.
#define DE33_BLD_BASE                 (DE33_DISP_BASE + 0x1000)
#define DE33_BLD_PIPE_CTL             MEM(DE33_BLD_BASE + 0x000)
#define DE33_BLD_FC_COLOR(n)          MEM(DE33_BLD_BASE + 0x004 + (n) * 0x10)
#define DE33_BLD_INSIZE(n)            MEM(DE33_BLD_BASE + 0x008 + (n) * 0x10)
#define DE33_BLD_COORD(n)             MEM(DE33_BLD_BASE + 0x00C + (n) * 0x10)
#define DE33_BLD_ROUTE                MEM(DE33_BLD_BASE + 0x080)
#define DE33_BLD_PREMUL               MEM(DE33_BLD_BASE + 0x084)
#define DE33_BLD_BKCOLOR              MEM(DE33_BLD_BASE + 0x088)
#define DE33_BLD_OUTSIZE              MEM(DE33_BLD_BASE + 0x08C)
#define DE33_BLD_MODE(n)              MEM(DE33_BLD_BASE + 0x090 + (n) * 4)
#define DE33_BLD_OUTCTL               MEM(DE33_BLD_BASE + 0x0FC)
  // PIPE_CTL: the pipeline enable bits are the field 12:8, the fill-color
  // enable of pipeline n is bit n. ROUTE selects the channel feeding each
  // pipeline, 4 bits per pipeline.
#define DE33_BLD_PIPE_CTL_EN(n)       BIT(8 + (n))
#define DE33_BLD_PIPE_CTL_EN_MSK      0x1f00
#define DE33_BLD_PIPE_CTL_FC_EN(n)    BIT(n)
#define DE33_BLD_ROUTE_SHIFT(n)       ((n) * 4)
#define DE33_BLD_ROUTE_MSK(n)         (0xf << ((n) * 4))
  // MODE(n) is indexed by pipeline (the H616 mixer has 4), not by channel;
  // DE33_BLEND_COLOR_BLACK is the background/fill color of the bottom one.
#define DE33_BLD_MODE_DEF             0x03010301
#define DE33_BLEND_COLOR_BLACK        0xff000000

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
