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
// TCON_TV0 (0x06515000, manual 7.1.6 "TCON_TV0", mainline
// lcd-controller@6515000 = "allwinner,sun50i-h6-tcon-tv",
// "allwinner,sun8i-r40-tcon-tv").
//
// Mainline binds this node with the R40 TV TCON driver data
// (sun4i_tcon.c, sun8i_r40_tv_quirks = { .has_channel_1 = true,
// .polarity_in_ch0 = true, .set_mux = sun8i_r40_tcon_tv_set_mux }) and the
// node's second clock is the TCON TOP "tcon-ch1" gate - i.e. the display
// engine output of the H616 TCON_TV is taken from **channel 1**, the
// TCON1_* register block (TCON1_CTL at 0x90, TCON1_BASIC0..5 at 0x94...0xa8
// in mainline's sun4i_tcon.h and in the manual). The LCD0_TCON1_* macros
// above are therefore the right ones for the H616.
  // SRC_CTL (vendor "src_ctl"): bits 2:0 = data source of the channel
  // (0 = DE, 1 = color bar generator, ...), manual 7.1.6.
  #define LCD0_TCON1_SRC_CTL    MEM(LCD0_BASE + 0x040)
  // Pad control. Because of polarity_in_ch0, mainline programs the
  // *channel 0* pad registers (SUN4I_TCON0_IO_POL_REG = 0x88,
  // SUN4I_TCON0_IO_TRI_REG = 0x8c) even though the active channel is 1:
  // on the H6/H616 TCON_TV these are the pads that matter. The channel 1
  // pad registers (SUN4I_TCON1_IO_POL_REG = 0xf0, _IO_TRI = 0xf4) exist
  // too, they are only used by the R40's channel 1 RGB output.
  #define LCD0_TCON1_IO_POL     MEM(LCD0_BASE + 0x088)
  #define LCD0_TCON1_IO_TRI     MEM(LCD0_BASE + 0x08C)
  #define LCD0_TCON0_IO_POL     LCD0_TCON1_IO_POL      // 0x88 alias
  #define LCD0_TCON0_IO_TRI     LCD0_TCON1_IO_TRI      // 0x8c alias
  #define LCD0_TCON1_IO_POL_CH1 MEM(LCD0_BASE + 0x0F0) // TCON1_IO_POL_REG
  #define LCD0_TCON1_IO_TRI_CH1 MEM(LCD0_BASE + 0x0F4) // TCON1_IO_TRI_REG
  // IO_POL (0x88): bits 29:28 = DCLK phase, bit 27 = DE active low,
  // bit 26 = DCLK active on the falling edge, bit 25 = HSYNC positive,
  // bit 24 = VSYNC positive (SUN4I_TCON0_IO_POL_* in sun4i_tcon.h).
  #define LCD0_IO_POL_DCLK_PHASE(p) ((((p) & 3)) << 28)
  #define LCD0_IO_POL_DE_NEG        BIT(27)
  #define LCD0_IO_POL_DCLK_NEG      BIT(26)
  #define LCD0_IO_POL_HSYNC_POS     BIT(25)
  #define LCD0_IO_POL_VSYNC_POS     BIT(24)
  // IO_TRI (0x8c): bit 25 = HSYNC tri-stated, bit 24 = VSYNC tri-stated,
  // bits n:0 = data pin n tri-stated (SUN4I_TCON0_IO_TRI_*). mainline
  // tri-states both pad blocks (writes ~0) in sun4i_tcon_init_regmap() -
  // on the H616 the DE->TCON->HDMI data path is internal, no LCD pins.
  #define LCD0_IO_TRI_HSYNC_DIS     BIT(25)
  #define LCD0_IO_TRI_VSYNC_DIS     BIT(24)
  #define LCD0_IO_TRI_ALL           0xffffffff
  // GCTL (0x00): bit 31 = TCON enable, bit 1 = PAD_SEL, bit 0 = IOMAP
  // (1 = the pads are driven by channel 1). mainline sets PAD_SEL for
  // every TCON in sun4i_tcon_bind() and IOMAP in
  // sun4i_tcon1_mode_set() (SUN4I_TCON_GCTL_IOMAP_TCON1).
  #define LCD0_GCTL_ENABLE          BIT(31)
  #define LCD0_GCTL_PAD_SEL         BIT(1)
  #define LCD0_GCTL_IOMAP_TCON1     BIT(0)
  // GINT0: bit 30 = vertical blank interrupt enable for channel 1
  // (SUN4I_TCON_GINT0_VBLANK_ENABLE(pipe) = BIT(31-pipe)), bit 28 = line
  // interrupt enable, bit 14 = VB flag W1C (VBLANK_INT(1) = BIT(15-pipe)),
  // bit 12 = line flag W1C; GINT1 bits 11:0 = line interrupt number.
  #define LCD0_GINT0_VB_INT_EN  BIT(30)
  #define LCD0_GINT0_VB_FLAG    BIT(14)

// TCON TOP (0x06510000). The H616 user manual V1.0 does not document this
// block (it only lists TCON_TV0 at 0x06515000 and TCON_TV1 at 0x06516000),
// so this is taken from the reference kernel: the DT node
// tcon_top: tcon-top@6510000, "allwinner,sun50i-h6-tcon-top", in
// arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi and the driver
// drivers/gpu/drm/sun4i/sun8i_tcon_top.{c,h}.
// The DT graph of the H616 is mixer0 -> tcon_top -> tcon_tv (TCON_TV0)
// -> dw-hdmi, i.e. TCON TOP has to route mixer0 to a TCON and open the
// clock gate of that TCON's channel 1 ("tcon-ch1" of the tcon_tv node =
// TCON_TOP_TCON_TV0_GATE below). Bus clock/reset: DISPLAY_IF_TOP_BGR_REG
// (CCU 0xb5c, bit 0 gate / bit 16 reset).
  #define TCON_TOP_BASE             0x06510000
  #define TCON_TOP_PORT_SEL         MEM(TCON_TOP_BASE + 0x01c)
  #define TCON_TOP_GATE_SRC         MEM(TCON_TOP_BASE + 0x020)
  // PORT_SEL: bits 1:0 = TCON that mixer0 drives, bits 5:4 = TCON that
  // mixer1 drives (TCON_TOP_PORT_DE0_MSK/_DE1_MSK, sun8i_tcon_top_de_config()
  // writes the TCON index). Index space of the H6 family: 0 = TCON_LCD0,
  // 1 = TCON_LCD1, 2 = TCON_TV0, 3 = TCON_TV1 - mainline's
  // TCON_TOP_HDMI_SRC_MSK handling documents "TCON index must be 2 or 3"
  // for an HDMI-capable TCON, and the H616's TCON_TV0 is index 2.
  // NOTE: the working vendor trace (attic/hdmi_h616.c) leaves PORT_SEL at
  // its reset value 0; if the HDMI input stays black, try 0 here.
  #define TCON_TOP_PORT_DE0_MSK     (0x3 << 0)
  #define TCON_TOP_PORT_DE0_TV0     2
  #define TCON_TOP_PORT_DE1_MSK     (0x3 << 4)
  // GATE_SRC: bits 29:28 = TCON that drives the HDMI input
  // (TCON_TOP_HDMI_SRC_MSK; sun8i_tcon_top_set_hdmi_src() writes
  // "TCON index - 1"), bits 24/20/16 = clock gate of the
  // TCON_TV1/TCON_TV0/DSI path (TCON_TOP_TCON_*_GATE). mainline enables
  // the TCON_TV0 gate as the tcon_tv "tcon-ch1" clock.
  // The reference kernel does NOT leave the HDMI source field at its reset
  // value: tcon_tv's input port (port@0, endpoint tcon_tv_in_tcon_top_mixer0)
  // is reached from tcon_top_mixer0_out_tcon_tv = endpoint@2 with reg = <2>
  // in sun50i-h616.dtsi, so sun4i_tcon_of_get_id_from_port() returns 2 and
  // sun8i_r40_tcon_tv_set_mux() calls sun8i_tcon_top_set_hdmi_src(2), which
  // writes HDMI_SRC = 2-1 = 1. The hardware-verified vendor trace
  // (attic/hdmi_h616.c) leaves the field at 0, which is what the framework
  // writes. If the picture stays black, try TCON_TOP_HDMI_SRC(1), the
  // mainline setting.
  #define TCON_TOP_HDMI_SRC_MSK     (0x3 << 28)
  #define TCON_TOP_HDMI_SRC(v)      (((v) & 3) << 28)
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
  // DE33 (H616): the mixer register file is described by three windows, all
  // relative to the DE base at 0x01000000 (linux-6.1.55
  // arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi, mixer@100000:
  //   reg = <0x100000 0x100000>, <0x8100 0x40>, <0x280000 0x20000>)
  // which drivers/gpu/drm/sun4i/sun8i_mixer.c maps to
  //   mixer->engine.regs = 0x01100000  channels, layers, CSC, scalers
  //   mixer->top_regs    = 0x01008100  global control / size / clock / DBuffer
  //   mixer->disp_regs   = 0x01028000  the blender block
  // DE_MIXER0 is the "engine" window (same numeric address as on the DE2,
  // and the per-channel offsets below are relative to it).
  #define DE_MIXER0		      (DE_BASE + 0x100000)
  // "top" (global) and "disp" (blender) windows of the DE33.
  #define DE33_TOP_BASE		      (DE_BASE + 0x008100)
  #define DE33_DISP_BASE	      (DE_BASE + 0x280000)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB		      (DE_MIXER0 + 0x0)
#elif defined(AWBM_PLATFORM_h616)
  // DE33 "top" module = the global registers (SUN50I_MIXER_GLOBAL_* in
  // mainline), ioresource 1 of the mixer, NOT the start of the DE block.
  #define DE_MIXER0_GLB		      DE33_TOP_BASE
#endif

#define DE_MIXER0_GLB_CTL             MEM(DE_MIXER0_GLB + 0x000)
#define DE_MIXER0_GLB_STS             MEM(DE_MIXER0_GLB + 0x004)

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x00C)
#elif defined(AWBM_PLATFORM_h616)
  // DE33 global registers (SUN50I_MIXER_GLOBAL_SIZE/CLK/DBUFF): the size and
  // the dbuffer registers swapped places compared to the DE2.
  #define DE_MIXER0_GLB_DBUFFER       MEM(DE_MIXER0_GLB + 0x010)
  #define DE_MIXER0_GLB_SIZE          MEM(DE_MIXER0_GLB + 0x008)
  #define DE_MIXER0_GLB_CLK           MEM(DE_MIXER0_GLB + 0x00C)
#endif

#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_BLD		      (DE_MIXER0 + 0x1000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: the blender is at DE2_BLD_BASE (0x1000) inside the "disp" window,
  // i.e. at 0x010281000 (mainline sun8i_blender_base() returns DE2_BLD_BASE
  // for DE33 and uses the disp_regs regmap, see sun8i_mixer_de33_init()).
  // Its register layout is the DE2 layout below.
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

// Overlay (layer) registers. The H616 (DE33) has a per-channel layout that
// is completely different from the DE2 one - the DE_MIXER0_OVL_V_* macros
// are mapped to the DE33 channel 0 layer below so that the shared code
// (display_swap_buffers()) keeps working.
#ifdef AWBM_PLATFORM_h3
  #define DE_MIXER0_OVL_V	      (DE_MIXER0 + 0x2000)
#elif defined(AWBM_PLATFORM_h616)
  // DE33: channel 0's layer register block. A DE33 channel sits at
  // map[n] * 0x20000 + 0x1000 of the engine window (mainline
  // sun8i_channel_base(); the H616 mixer0 map is {0,6,7,8}), and its layer
  // registers are at +0x30 * layer with the DE2 offsets, so channel 0's
  // layer 0 is at DE_MIXER0 + 0x1000 (= 0x01101000).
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

  // DE33: DE_MIXER0_OVL_V is channel 0's layer block (channel base + 0x1000).
  // A DE33 VI channel has a single layer and uses the DE2 register offsets
  // (mainline SUN8I_MIXER_CHAN_VI_LAYER_ATTR = base + 0x30*layer + 0x0,
  // _SIZE +0x4, _COORD +0x8, _PITCH +0xc+4*plane, _TOP_LADDR +0x18+4*plane),
  // so the DE2 macro set applies unchanged; "x" is the layer index, always 0
  // for channel 0. DE_MIXER0_OVL_V_SIZE is SUN8I_MIXER_CHAN_VI_OVL_SIZE
  // (channel base + 0xe8).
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
// The DE33 register file is described by three windows (see the mixer node
// in linux-6.1.55 arch/arm64/boot/dts/allwinner/sun50i-h616.dtsi):
//   top  : DE_BASE + 0x8100  global control/size/clock/DBuffer
//                        (= DE_MIXER0_GLB, DE_MIXER0_GLB_*)
//   ccu  : DE_BASE + 0x8000  clock gates, resets, dividers (DE_SCLK_GATE...)
//   engine: DE_BASE + 0x100000  channels, layers, CSCs, scalers (= DE_MIXER0)
//   disp : DE_BASE + 0x280000  the blender block (= DE33_DISP_BASE)
//
// Mixer 0 of the H616 has 4 channels with map = {0, 6, 7, 8}: channel 0 is
// the "VI" channel (RGB/YUV input, has the vi_scaler), channels 1..3 are the
// "UI" channels. This framework uses channel 0.

// DE33 CCU block - in addition to the gates/resets above, the DE33 driver
// always writes two undocumented registers before use (ccu-sun8i-de33.c:
// writel(0, base + 0x24) and writel(0x0000a980, base + 0x28)).
#define DE33_CCU_UNKNOWN0             MEM(DE_CLOCK_BASE + 0x024)
#define DE33_CCU_UNKNOWN1             MEM(DE_CLOCK_BASE + 0x028)

// Channels. Mixer 0 of the H616 has 4 channels (1 "VI" + 3 "UI"), and their
// register blocks live in 0x20000-byte slots of the engine window; the slot
// map of mixer 0 is {0, 6, 7, 8} (the .map field of sun50i_h616_mixer0_cfg
// in linux-6.1.55 drivers/gpu/drm/sun4i/sun8i_mixer.c, used by
// sun8i_channel_base(): channel_base = map[channel] * 0x20000 + 0x1000).
// Inside the slot "map[n] * 0x20000" of the engine window (DE_MIXER0):
//   +0x1000  layer registers        (mainline sun8i_channel_base())
//   +0x1100  channel/pipeline regs  (Allwinner_DE3.0_Spec_V1.0.txt)
//   +0x3000  vi_scaler              (mainline sun8i_vi_scaler_base())
// and the CSC of a channel sits 0x200 below its layer registers (mainline
// sun8i_csc_get_ccsc_base() returns sun8i_channel_base() - 0x200).
#define DE33_CH_MAP(n)                ((n) == 0 ? 0 : (n) + 5) // {0,6,7,8}
#define DE33_CH_BLOCK(n)              (DE_MIXER0 + DE33_CH_MAP(n) * 0x20000)
#define DE33_LAYER_BASE(n)            (DE33_CH_BLOCK(n) + 0x1000)
#define DE33_CH_BASE(n)               (DE33_CH_BLOCK(n) + 0x1100)
#define DE33_CSC_BASE(n)              (DE33_LAYER_BASE(n) - 0x200)
#define DE33_VS_BASE(n)               (DE33_CH_BLOCK(n) + 0x3000)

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
  // PIPELINE_MODE: bits 2:0 select the data path (0 = layer direct, no
  // scaling; 6/7 = scalers), bit 5 = color (CSC) mode, bit 6 = color (CSC)
  // enable, bit 7 = channel enable.
#define DE33_CH_SEL_MASK              0x7
#define DE33_CH_COLOR_MODE            BIT(5)
#define DE33_CH_COLOR_EN              BIT(6)
#define DE33_CH_ENABLE                BIT(7)

// The layer of a channel (a DE33 channel has exactly one layer; "n" is the
// channel number). The DE33 uses the DE2 layer register offsets, see
// mainline sun8i_vi_layer.h: SUN8I_MIXER_CHAN_VI_LAYER_ATTR = base +
// 0x30*layer + 0x0, _SIZE +0x4, _COORD +0x8, _PITCH +0xc + 4*plane,
// _TOP_LADDR +0x18 + 4*plane, and SUN8I_MIXER_CHAN_VI_OVL_SIZE = base + 0xe8.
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
  // ATTR, see mainline SUN8I_MIXER_CHAN_VI_LAYER_ATTR_*: bit 0 = layer
  // enable, bits 2:1 = alpha mode (0 = per-pixel, 1 = layer alpha,
  // 2 = combined), bits 12:8 = pixel format (the DE2 numbering,
  // SUN8I_MIXER_FBFMT_*: XRGB8888 = 4), bit 15 = RGB mode (set for RGB
  // formats, cleared for YCbCr), bits 31:24 = layer alpha. Mainline uses
  // the "pixel" alpha mode when the layer is fully opaque, and "layer"
  // (UI channels) resp. "combined" (VI channels) when a global alpha is
  // to be applied.
#define DE33_LAYER_ATTR_EN            BIT(0)
#define DE33_LAYER_ATTR_ALPHA_MODE(m) ((m) << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_PIXEL    (0 << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_LAYER    (1 << 1)
#define DE33_LAYER_ATTR_ALPHA_MODE_COMBINED (2 << 1)
#define DE33_LAYER_ATTR_FMT(v)        ((v) << 8)
#define DE33_LAYER_ATTR_RGB           BIT(15)
#define DE33_LAYER_ATTR_ALPHA(v)      ((v) << 24)
#define DE33_LAYER_FMT_XRGB8888       4 // SUN8I_MIXER_FBFMT_XRGB8888

// CSC (color space conversion unit) of a channel; used for YCbCr input
// only. Mainline sun8i_csc.c: SUN8I_MIXER_CHAN_PIPELINE_CSC_CFG =
// sun8i_channel_base() - 0x200, _CSC_CTRL at +0x0 (bit 0 = enable) and
// _CSC_COEFF(i) at +0x10 + 4*i (17 bit signed Q13 coefficients).
#define DE33_CSC_CTRL(n)              MEM(DE33_CSC_BASE(n) + 0x000)
#define DE33_CSC_COEFF(n, i)          MEM(DE33_CSC_BASE(n) + 0x010 + (i) * 4)
#define DE33_CSC_EN                   BIT(0)

// Sub-engine enable registers of the DE33 engine window. mainline disables
// all of these "enhancement" sub-engines on DE2/DE3 by writing 0 to their
// EN register (sun8i_mixer.c:610-619 for DE3); the offsets are
// SUN50I_MIXER_{FCE,PEAK,LCTI,BLS,FCC,DNS,DRC,FMT,CDC0,CDC1}_EN from
// sun8i_mixer.h:139-148. The DE33 needs none of them for a plain RGB
// framebuffer (its "FCC" unit provides the VI global alpha, see below), so
// this framework keeps them disabled as well.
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
  // Global alpha of the VI channel: on a DE33 (vi_num == 1) mainline does
  // not use the ALPHA field of the layer attribute register, it writes the
  // layer alpha to the FCC unit instead
  // (SUN8I_MIXER_FCC_GLOBAL_ALPHA_REG = 0xaa000 + 0x90,
  // sun8i_vi_layer.h:32, used by sun8i_vi_layer_update_alpha()).
#define DE33_FCC_GLOBAL_ALPHA         MEM(DE_MIXER0 + 0xaa090)
  //  Bits 31:24  GLOBAL_ALPHA  global alpha value, 0..255 (255 = opaque).
#define DE33_FCC_SET_GLOBAL_ALPHA(v)  ((v) << 24)
#define DE33_FMT_CTRL                 MEM(DE_MIXER0 + 0xa8004)

// Blender: for the DE33, mainline uses DE2_BLD_BASE (0x1000) inside the
// "disp" window (sun8i_blender_base() + sun8i_blender_regmap()), so this
// block is at 0x010281000 and has the DE2 layout.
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
  // PIPE_CTL: bit 8+n enables pipeline n (SUN8I_MIXER_BLEND_PIPE_CTL_EN),
  // bit n enables the fill (background) color of pipeline n
  // (SUN8I_MIXER_BLEND_PIPE_CTL_FC_EN); the pipeline enable bits are in
  // bits 12:8 (SUN8I_MIXER_BLEND_PIPE_CTL_EN_MSK = GENMASK(12,8)).
  // ROUTE selects the channel feeding each pipeline, 4 bits per pipeline
  // (SUN8I_MIXER_BLEND_ROUTE_PIPE_SHIFT(n) = 4*n).
#define DE33_BLD_PIPE_CTL_EN(n)       BIT(8 + (n))
#define DE33_BLD_PIPE_CTL_EN_MSK      0x1f00
#define DE33_BLD_PIPE_CTL_FC_EN(n)    BIT(n)
#define DE33_BLD_ROUTE_SHIFT(n)       ((n) * 4)
#define DE33_BLD_ROUTE_MSK(n)         (0xf << ((n) * 4))
  // MODE(n) is indexed by *pipeline* only, one register per pipeline
  // (SUN8I_MIXER_BLEND_MODE(base, x) = base + 0x90 + 4*x,
  // sun8i_mixer.h:52) - the mixer has vi_num + ui_num = 4 of them on the
  // H616. mainline programs every pipeline with
  // SUN8I_MIXER_BLEND_MODE_DEF and uses SUN8I_MIXER_BLEND_COLOR_BLACK for
  // the background and the fill color of the bottom pipeline
  // (sun8i_mixer_de33_init()).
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
