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

// The HDMI controller's register windows; HDMI_BASE is SoC-specific.
#define HDMI_PHY_BASE (HDMI_BASE + 0x10000)

#define HDMI_REG8(off)  *(volatile uint8_t *)(HDMI_BASE + (off))
#define HDMI_REG32(off) *(volatile uint32_t *)(HDMI_BASE + (off))

#include "dw_hdmi.h"

// LCD/TCON. The channel register layout is common to both SoCs; the base
// addresses, the pad/GINT0 bit definitions and the tick source are not, see
// display_h3.h / display_h616.h.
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

// Display Engine: the DE2 of the H3 and the DE33 of the H616 share every
// register layout below; the window bases and the two global offsets that
// differ are defined per SoC. The DE33 spreads its register file over
// several windows: its clock block and "top" (global) registers are
// sub-windows in front of the engine window, and its blender sits in a
// separate "disp" window.
#define DE_BASE 0x01000000

#define DE_SCLK_GATE                  MEM(DE_CLOCK_BASE + 0x000)
#define DE_HCLK_GATE                  MEM(DE_CLOCK_BASE + 0x004)
#define DE_AHB_RESET                  MEM(DE_CLOCK_BASE + 0x008)
#define DE_SCLK_DIV                   MEM(DE_CLOCK_BASE + 0x00C)
#define DE_DE2TCON_MUX                MEM(DE_CLOCK_BASE + 0x010)  // DE2 only
#define DE_CMD_CTL                    MEM(DE_CLOCK_BASE + 0x014)

// Global mixer registers. The DE33 swapped SIZE and DBUFFER, and its clock
// enable (GLB_CLK) has no DE2 counterpart.
#define DE_MIXER0_GLB_CTL             MEM(DE_MIXER0_GLB + 0x000)
#define DE_MIXER0_GLB_STS             MEM(DE_MIXER0_GLB + 0x004)
#define DE_MIXER0_GLB_DBUFFER         MEM(DE_MIXER0_GLB + DE_GLB_DBUFFER_OFF)
#define DE_MIXER0_GLB_SIZE            MEM(DE_MIXER0_GLB + DE_GLB_SIZE_OFF)

// Blender. PIPE_CTL (the DE2 name "fill color ctl") enables pipeline n's fill
// color in bit n and the pipeline itself in bit 8+n; ROUTE selects the channel
// of each pipeline, 4 bits per pipeline. MODE_DEF, black fill and a black
// background are mainline's settings, which it uses for both generations; the
// mixers of both SoCs have 1 VI and 3 UI pipelines.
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
#define DE_BLEND_FC_EN(n)             BIT(n)
#define DE_BLEND_PIPE_EN(n)           BIT(8 + (n))
#define DE_BLEND_PIPE_COUNT           4
#define DE_BLEND_MODE_DEF             0x03010301
#define DE_BLEND_COLOR_BLACK          0xff000000

// Layer window of the VI channel: byte-identical on both generations, the
// DE33 just has a single layer. The coarse-scaling dividers at 0xf0 stay 0,
// which is what mainline writes while the source fits the mixer's scanline;
// the vi_scaler below does all scaling.
// ATTR's pixel format field (12:8) is numbered as on the DE2, whose VI layer
// ignores the alpha of format 0 (ARGB8888); the DE33 needs XRGB8888 (4).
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
#define DE_MIXER0_OVL_V_HDS_Y         MEM(DE_MIXER0_OVL_V + 0xF0)
#define DE_MIXER0_OVL_V_HDS_UV        MEM(DE_MIXER0_OVL_V + 0xF4)
#define DE_MIXER0_OVL_V_VDS_Y         MEM(DE_MIXER0_OVL_V + 0xF8)
#define DE_MIXER0_OVL_V_VDS_UV        MEM(DE_MIXER0_OVL_V + 0xFC)
#define DE_LAYER_ATTR_EN              BIT(0)
#define DE_LAYER_FMT_RGB              BIT(15)

// The vi_scaler of the VI channel; its offsets are identical on both
// generations, only the base differs (0x20000 into the DE2 mixer, 0x4000 into
// the DE33 channel slot). CTRL bit 0 enables it, bit 4 (COEFF_RDY) arms it
// with the coefficient RAM. The DE33 adds a few registers in front of the
// sizes (0x10 SCALE_MODE: 0 = UI, the RGB path, plus thresholds); their
// erased value is the correct one here.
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

#define DE_SIZE(x, y) ((((y)-1) << 16) | ((x)-1))
#define DE_SIZE_PHYS  DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y)

void display_set_mode(int x, int y, int ovx, int ovy);
void display_swap_buffers();
void display_clear_active_buffer(void);
void display_enable_filter(int onoff);

extern int display_single_buffer;

extern struct virt_mode_t dsp;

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

// The display engine backend. display_de.c holds the mixer 0 bring-up that
// the DE2 and the DE33 have in common (display_de_init() and the frame
// buffer entry points below), display_h3.c / display_h616.c the clocks, the
// TCONs, the HDMI controller and the steps in the de_hw_* hooks.
void display_de_init(void);
// Bring up the pipeline; returns 0 on success.
int  display_hw_init(void);
// The board's default video mode.
void display_hw_default_mode(void);
// Clip/adjust the requested frame buffer geometry; the scaler takes anything.
void display_hw_fb_geometry(int *x, int *y, int *ovx, int *ovy);
void display_hw_mixer_init(void);
void display_hw_set_layer_buffer(volatile uint32_t *buf);
void display_hw_filter_update(int onoff);

void de_hw_clocks_pre(void);    // before the mixer gates and reset are enabled
void de_hw_clocks_post(void);   // right after them
void de_hw_extra_reset(void);   // units outside the erased mixer window
void de_hw_mixer_clk(void);     // DE33's mixer clock enable
void de_hw_channel_extra(void); // DE33's global alpha and CSC of the VI channel

// SoC-specific register definitions.
#ifdef AWBM_PLATFORM_h3
  #include "display_h3.h"
#elif defined(AWBM_PLATFORM_h616)
  #include "display_h616.h"
#endif

#ifdef __cplusplus
}
#endif

#endif
