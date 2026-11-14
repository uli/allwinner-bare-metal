#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>   // printf (warnings during the display bring-up)

#include "ccu.h"
#include "display.h"
#include "interrupts.h"
#include "mmu.h"
#include "system.h"
#include "tve.h"
#include "uart.h"
#include "util.h"
#include "fixed_addr.h"

int display_is_digital;

static uint32_t *framebuffer1 = 0;
static uint32_t *framebuffer2 = 0;

volatile uint32_t *display_active_buffer;
volatile uint32_t *display_visible_buffer;

struct virt_mode_t dsp;

static int filter_enabled = 0;

static void de2_update_filter(int sub)
{
#ifdef AWBM_PLATFORM_h616
  // The H616 (DE33) has no DE2-style video scaler: the vi_scaler block has a
  // completely different register file, and this framework runs the DE33 1:1
  // on that platform (display_set_mode() forces the frame buffer size to the
  // HDMI mode size), so no scaling coefficients are needed and filtering is
  // a no-op.
  (void)sub;
#else
  if (!filter_enabled)
    display_scaler_nearest_neighbour();
  else
    display_scaler_set_coeff(DE_MIXER0_VS_C_HSTEP, sub);

  DE_MIXER0_VS_CTRL = 1 | BIT(4);
#endif
}

void display_enable_filter(int onoff)
{
  filter_enabled = !!onoff;
  de2_update_filter(onoff - 1);
  DE_MIXER0_GLB_DBUFFER = 1;
}

// The DE2 initialization below is used by the H3 only. The H616 has a DE33
// whose register file is laid out completely differently (see the DE33_*
// macros in display.h); it is set up by h616_de33_mixer_init().
#ifndef AWBM_PLATFORM_h616

static void de2_init()
{
#ifdef AWBM_PLATFORM_h616
  DE_MIXER0_GLB_CTL = 0;
  DE_MIXER0_GLB_CLK = 0;
  DE_AHB_RESET &= ~BIT(0);
  DE_SCLK_GATE &= ~BIT(0);
  DE_HCLK_GATE &= ~BIT(0);

  udelay(100);
#endif

  DE_AHB_RESET |= BIT(0);
  DE_SCLK_GATE |= BIT(0);
  DE_HCLK_GATE |= BIT(0);
  DE_DE2TCON_MUX &= ~BIT(0);

  // Erase the whole of MIXER0. This contains uninitialized data.
  for (uint32_t addr = DE_MIXER0 + 0x0000; addr < DE_MIXER0 + 0xC000; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  DE_MIXER0_GLB_CTL  = 1;
#ifdef AWBM_PLATFORM_h616
  DE_MIXER0_GLB_CLK = 1;
#endif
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
  DE_MIXER0_OVL_V_TOP_LADD0(0) = (uint32_t)(framebuffer1 + dsp.fb_width * dsp.ovy + dsp.ovx);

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

  de2_update_filter(0);

  DE_MIXER0_VS_CTRL     = 1;

  DE_MIXER0_GLB_DBUFFER = 1;
}

#endif // !AWBM_PLATFORM_h616

#include <../device/fb/display_timing.h>

int h3_de2_init(struct display_timing *timing, uint32_t fbbase);

struct display_timing default_timing;

#ifdef AWBM_PLATFORM_h616

// ---------------------------------------------------------------------------
// H616 (sun50i) display pipeline
//
//   DE33 mixer 0, channel 0 (the "VI" channel) and its layer (XRGB8888 frame
//   buffer, no scaler)
//     -> TCON-TV0 (pixel clock from PLL_VIDEO0(1X))
//     -> DesignWare HDMI TX and its "HDMI 3D TX PHY", which is configured
//        over the HDMI controller's internal i2c master.
//
// The clock values, the TCON-TV timing encoding and the PHY sequence come
// from the vendor driver (see attic/hdmi_h616.c for the register traces),
// the DE33 register layout and initialization order from the mainline Linux
// DE33 support in patches.drm. Every polling loop is bounded, so a stuck
// PLL or PHY cannot hang the framework.
//
// The DE is run 1:1 (the layer has exactly the size of the HDMI mode), so no
// coefficient tables are needed; display_set_mode() enforces that.

// PLL_VIDEO0: 4X = 1188 MHz, 1X = 4X / 4 = 297 MHz. The TCON-TV and the HDMI
// transmitter divide 1X by (FACTOR_M + 1) (148.5 MHz for 1080p60).
#define H616_PLL_VIDEO0_1X  297000000

// PLL control register layout (H616 manual 5.1.2.6 "PLL_VIDEO0" and
// "PLL_DE"): bit 31 EN, bit 29 LOCK_EN, bit 28 LOCK, bit 27 OUT_EN,
// bits 15:8 N (N+1), bits 4:0 M1 (M1+1); PLL_DE has M0 in 19:16 as well.
// The value below is the vendor setting for 1188 MHz (video) resp.
// 624 MHz (DE); the enable sequence is off -> EN -> EN|LOCK_EN -> +OUT_EN.
#define H616_PLL_VIDEO0_1188MHZ 0x80006202
#define H616_PLL_DE_624MHZ      0x80001800

// PLL_VIDEO0 (24 MHz * (N + 1) / M1, 4X output) and PLL_DE, then the module
// gates of the DE and of the display interface top block.
static void h616_display_clocks_init(void)
{
  // Display interface top block: bit 16 RST, bit 0 GATE.
  DISPLAY_IF_TOP_BGR_REG = BIT(16) | BIT(0);

  PLL_VIDEO0_CTRL_REG = 0;
  PLL_VIDEO0_CTRL_REG = H616_PLL_VIDEO0_1188MHZ;
  PLL_VIDEO0_CTRL_REG = H616_PLL_VIDEO0_1188MHZ | BIT(29); // + LOCK_EN
  for (int i = 0; i < 100 && !(PLL_VIDEO0_CTRL_REG & BIT(28)); ++i)
    udelay(100);
  PLL_VIDEO0_CTRL_REG = H616_PLL_VIDEO0_1188MHZ | BIT(29) | BIT(27); // + OUT_EN

  PLL_DE_CTRL_REG = 0;
  PLL_DE_CTRL_REG = H616_PLL_DE_624MHZ;
  PLL_DE_CTRL_REG = H616_PLL_DE_624MHZ | BIT(29);
  for (int i = 0; i < 100 && !(PLL_DE_CTRL_REG & BIT(28)); ++i)
    udelay(100);
  PLL_DE_CTRL_REG = H616_PLL_DE_624MHZ | BIT(29) | BIT(27);

  // DE_SCLK = PLL_DE / 1 (bit 31 GATE, bit 24 parent 0 = PLL_DE, 3:0 M).
  DE_CLK_REG = 0;
  DE_BGR_REG = 0;
  udelay(10);
  DE_CLK_REG = BIT(31);
  DE_BGR_REG = BIT(16) | BIT(0);
  udelay(10);
}

// Return the FACTOR_M field (bits 3:0) that divides PLL_VIDEO0(1X) by
// pixclk as closely as possible (the divisor is FACTOR_M + 1).
static uint32_t h616_pixclk_div(int pixclk)
{
  if (pixclk <= 0)
    pixclk = 148500000;

  int div = (H616_PLL_VIDEO0_1X + pixclk / 2) / pixclk;

  if (div < 1)
    div = 1;
  if (div > 16)
    div = 16;

  return div - 1;
}

// TCON-TV0 generates the pixel clock and the sync/DE signals that are fed to
// the HDMI transmitter. It is clocked by PLL_VIDEO0(1X) / (M + 1).
static void h616_tcon_tv_init(void)
{
  const int x = default_timing.hactive.typ;
  const int y = default_timing.vactive.typ;
  const int hsync = default_timing.hsync_len.typ;
  const int hbp   = default_timing.hback_porch.typ;
  const int hfp   = default_timing.hfront_porch.typ;
  const int vsync = default_timing.vsync_len.typ;
  const int vbp   = default_timing.vback_porch.typ;
  const int vfp   = default_timing.vfront_porch.typ;

  const int htotal = x + hsync + hbp + hfp;
  const int vtotal = y + vsync + vbp + vfp;

  // Allwinner encodes the sync width *inside* the back porch (the vendor
  // trace for 1080p60 uses HT 2199 / HBP 191 with HSPW 43, i.e. the porch
  // of 148 plus the 43 clocks of the sync pulse).
  TCON_TV0_CLK_REG = 0;
  TCON_TV1_CLK_REG = 0;
  TCON_TV_BGR_REG  = 0;
  udelay(50);

  TCON_TV0_CLK_REG = BIT(31) | h616_pixclk_div(default_timing.pixelclock.typ);
  TCON_TV_BGR_REG  = BIT(16) | BIT(0);
  udelay(50);

  // Keep the TCON TV disabled while it is configured: manual 7.1.6.1 defines
  // bit 31 as "Enable" and bits 30:0 as reserved, so a disabled module is
  // guaranteed to be in the documented idle state.
  LCD0_GCTL          = 0;
  LCD0_GINT0         = 0;
  LCD0_TCON1_SRC_CTL = 0;         // data source: the DE
  // TV_EN (bit 31) + START_DELAY = 30, as the vendor driver uses it.
  LCD0_TCON1_CTL     = BIT(31) | (30 << 4);
  LCD0_TCON1_BASIC0  = DE_SIZE(x, y);
  LCD0_TCON1_BASIC1  = DE_SIZE(x, y);
  LCD0_TCON1_BASIC2  = DE_SIZE(x, y);
  LCD0_TCON1_BASIC3  = ((htotal - 1) << 16) | (hsync + hbp - 1);
  LCD0_TCON1_BASIC4  = ((2 * vtotal) << 16) | (vsync + vbp - 1);
  LCD0_TCON1_BASIC5  = ((hsync - 1) << 16) | (vsync - 1);

  // Bits 27:24 of the IO polarity register invert the IO3..IO0 outputs. The
  // TCON timing generator produces active-low HSYNC/VSYNC pulses, so for a
  // mode with negative syncs (all standard CEA modes) the corresponding bits
  // are set to make the signals active high for the HDMI controller, which is
  // what the vendor driver does (0x03000000 for 1080p60) and what the HDMI
  // frame composer polarity bits are set for (see h616_hdmi_init()).
  LCD0_TCON1_IO_POL = ((default_timing.flags & DISPLAY_FLAGS_HSYNC_HIGH) ? 0 : BIT(25))
                    | ((default_timing.flags & DISPLAY_FLAGS_VSYNC_HIGH) ? 0 : BIT(24));
  LCD0_TCON1_IO_TRI = 0;          // outputs enabled
  udelay(10);

  // Start the TCON TV (documented last step of "start TCON TV"). Bits 1:0 are
  // reserved; the vendor driver writes 0x3 followed by 0x80000003 here.
  LCD0_GCTL = BIT(31);
}

// The HDMI 3D TX PHY has no memory mapped registers; it is written through
// the i2c master in the HDMI PHY block of the controller.
static void h616_hdmi_phy_i2c_send(int addr, int data)
{
  HDMI_IH_I2CMPHY_STAT0 = 0xff;   // clear all status flags
  HDMI_PHY_I2CM_ADDRESS_ADDR  = addr;
  HDMI_PHY_I2CM_DATAO_1_ADDR  = data >> 8;
  HDMI_PHY_I2CM_DATAO_0_ADDR  = data & 0xff;
  HDMI_PHY_I2CM_OPERATION_ADDR = HDMI_PHY_I2CM_OPERATION_ADDR_WRITE;

  for (int i = 0; i < 10000; ++i) {
    int val = HDMI_IH_I2CMPHY_STAT0;
    if (val & (HDMI_IH_MUTE_I2CMPHY_STAT0_I2CMPHYDONE | HDMI_IH_MUTE_I2CMPHY_STAT0_I2CMPHYERROR)) {
      HDMI_IH_I2CMPHY_STAT0 = val;  // write 1 to clear
      if (val & HDMI_IH_MUTE_I2CMPHY_STAT0_I2CMPHYERROR)
        printf("warning: HDMI PHY i2c write of register 0x%x failed\n", addr);
      return;
    }
    udelay(10);
  }

  printf("warning: HDMI PHY i2c write of register 0x%x timed out\n", addr);
}

// Power-cycle the HDMI 3D TX PHY, reset it and write its configuration
// through the HDMI controller's i2c master. Returns non-zero when the PHY
// reported TX_PHY_LOCK.
static int h616_hdmi_phy_setup(void)
{
  // Power the PHY down (assert GEN2_PDDQ, clear GEN2_TXPWRON) and wait until
  // its PLL reports "unlocked". The vendor driver waits here unboundedly.
  HDMI_PHY_CONF0 = 0x26;
  HDMI_PHY_CONF0 = 0x36;
  for (int i = 0; i < 1000 && (HDMI_PHY_STAT0 & HDMI_PHY_TX_PHY_LOCK); ++i)
    udelay(10);

  // Reset the PHY: the vendor driver writes 0x01, then 0x00 to the PHY reset
  // control bit and afterwards sets the HEAC/PHY reset bit (attic/hdmi_h616.c,
  // "reset PHY"). This is the sequence that was verified on real hardware.
  HDMI_MC_PHYRSTZ = HDMI_MC_PHYRSTZ_PHYRSTZ;
  HDMI_MC_PHYRSTZ = 0;
  HDMI_MC_HEACPHY_RST = HDMI_MC_HEACPHY_RST_ASSERT;

  // The PHY is only reachable through the i2c master of the HDMI controller.
  HDMI_PHY_TST0 = BIT(HDMI_PHY_TST0_TSTCLR_OFFSET);
  HDMI_PHY_I2CM_SLAVE_ADDR = HDMI_PHY_I2CM_SLAVE_ADDR_PHY_GEN2;  // 0x69
  HDMI_PHY_TST0 = 0;

  // PHY configuration words (vendor, 148.5 MHz TMDS character rate).
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CPCE_CTRL,     0x0051);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_GMPCTRL,       0x0003);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CURRCTRL,      0x0019);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_PLLPHBYCTRL,   0x0000);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_MSM_CTRL,      0x0006);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_TXTERM,        0x0004);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CKSYMTXCTRL,   0x8019);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_VLEVCTRL,      0x0290);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CKCALCTRL,     0x8000);

  udelay(10000);

  // Power the PHY up again (deassert GEN2_PDDQ, set GEN2_TXPWRON) and wait
  // for the PLL to lock.
  HDMI_PHY_CONF0 = 0x3e;
  HDMI_PHY_CONF0 = 0x2e;
  for (int i = 0; i < 1000 && !(HDMI_PHY_STAT0 & HDMI_PHY_TX_PHY_LOCK); ++i)
    udelay(100);

  return (HDMI_PHY_STAT0 & HDMI_PHY_TX_PHY_LOCK) != 0;
}

static int h616_hdmi_init(void)
{
  const int hsync = default_timing.hsync_len.typ;
  const int hbp   = default_timing.hback_porch.typ;
  const int hfp   = default_timing.hfront_porch.typ;
  const int vsync = default_timing.vsync_len.typ;
  const int vbp   = default_timing.vback_porch.typ;
  const int vfp   = default_timing.vfront_porch.typ;
  const int x     = default_timing.hactive.typ;
  const int y     = default_timing.vactive.typ;

  // Disable the PHY (H6/H616-specific control register at PHY base + 4).
  MEM(HDMI_PHY_BASE + 4) = 0;

  HDMI0_CLK_REG      = 0;
  HDMI0_SLOW_CLK_REG = 0;
  HDMI_CEC_CLK_REG   = 0;
  HDMI_BGR_REG       = 0;
  udelay(50);

  // TMDS character rate (RGB: 1 pixel per character) from PLL_VIDEO0(1X),
  // the "slow" clock is the 24 MHz oscillator (bit 31 GATE only), the CEC
  // clock runs from PLL_PERI0(600M) / 30 (vendor values), and finally
  // release the resets (bit 17 SUB_RST, 16 MAIN_RST) and enable the gate.
  HDMI0_CLK_REG      = BIT(31) | h616_pixclk_div(default_timing.pixelclock.typ);
  HDMI0_SLOW_CLK_REG = BIT(31);
  HDMI_CEC_CLK_REG   = 0xc1000000;
  HDMI_BGR_REG       = 0x30001;
  udelay(50);

  // Take the PHY out of power-down (vendor sequence).
  MEM(HDMI_PHY_BASE + 4) = 0x80000000;
  MEM(HDMI_PHY_BASE + 4) = 0x80c00000;
  udelay(2000);

  // The PHY words written by h616_hdmi_phy_setup() are the settings for a TMDS
  // character rate of 148.5 MHz (720p at 120 Hz, 1080p at 60 Hz), which is
  // what the platform default mode uses. Every other rate has its own mpll /
  // current / symbol / level settings (see the sun50i_hdmi_phy tables in
  // patches.drm); they are not implemented here.
  if (default_timing.pixelclock.typ != 148500000)
    printf("warning: HDMI PHY is configured for 148.5 MHz TMDS, this mode needs %lu Hz\n",
           (unsigned long)default_timing.pixelclock.typ);

  // The vendor driver runs the PHY power-down / reset / configure / power-up
  // sequence in a loop of two iterations, so repeat it once if the first pass
  // did not lock the PHY (this is the known-working sequence).
  if (!h616_hdmi_phy_setup() && !h616_hdmi_phy_setup())
    printf("warning: HDMI PHY did not lock\n");

  // HDMI frame composer: timing it receives from the TCON. Derived from
  // default_timing (see the H3 code in device/fb/display_hw.c for the same
  // calculation), the "vendor" version of this code had 1080p hardcoded.
  //
  // The polarity bits describe the signals as the HDMI controller *receives*
  // them: the TCON inverts its active-low HSYNC/VSYNC for modes with negative
  // syncs (see h616_tcon_tv_init()), so a mode with active-low syncs arrives
  // active high here. For the default 1080p60 mode this yields the vendor
  // value 0x78 (DE/HSYNC/VSYNC active high, HDMI mode, progressive).
  uint8_t invidconf = HDMI_FC_INVIDCONF_DVI_MODEZ_HDMI_MODE
                    | HDMI_FC_INVIDCONF_IN_I_P_PROGRESSIVE
                    | HDMI_FC_INVIDCONF_DE_IN_POLARITY_ACTIVE_HIGH;
  if (!(default_timing.flags & DISPLAY_FLAGS_VSYNC_HIGH))
    invidconf |= HDMI_FC_INVIDCONF_VSYNC_IN_POLARITY_ACTIVE_HIGH;
  if (!(default_timing.flags & DISPLAY_FLAGS_HSYNC_HIGH))
    invidconf |= HDMI_FC_INVIDCONF_HSYNC_IN_POLARITY_ACTIVE_HIGH;

  HDMI_FC_INVIDCONF   = invidconf;
  HDMI_FC_INHACTV0    = x & 0xff;
  HDMI_FC_INHACTV1    = x >> 8;
  HDMI_FC_INHBLANK0   = (hsync + hbp + hfp) & 0xff;
  HDMI_FC_INHBLANK1   = (hsync + hbp + hfp) >> 8;
  HDMI_FC_INVACTV0    = y & 0xff;
  HDMI_FC_INVACTV1    = y >> 8;
  HDMI_FC_INVBLANK    = (vsync + vbp + vfp) & 0xff;
  HDMI_FC_HSYNCINDELAY0 = hfp & 0xff;
  HDMI_FC_HSYNCINDELAY1 = hfp >> 8;
  HDMI_FC_HSYNCINWIDTH0 = hsync & 0xff;
  HDMI_FC_HSYNCINWIDTH1 = hsync >> 8;
  HDMI_FC_VSYNCINDELAY  = vfp & 0xff;
  HDMI_FC_VSYNCINWIDTH  = vsync & 0xff;
  HDMI_FC_CTRLDUR     = 12;
  HDMI_FC_EXCTRLDUR   = 32;
  HDMI_FC_EXCTRLSPAC  = 1;
  HDMI_FC_CH0PREAM    = 0x0b;
  HDMI_FC_CH1PREAM    = 0x16;
  HDMI_FC_CH2PREAM    = 0x21;
  HDMI_MC_FLOWCTRL    = HDMI_MC_FLOWCTRL_FEED_THROUGH_OFF_CSC_BYPASS;
  HDMI_MC_CLKDIS      = 0;  // enable all clock domains (the vendor driver
                            // writes 0x74 = HDCP/CSC/TMDS disabled here; the
                            // mainline driver writes 0, and the TMDS clock
                            // must not be stopped for the link to work)

  udelay(1000);

  return 0;
}

// DE33 mixer 0: top (global) registers, blender, formatter and channel 0
// with its layer. Called from display_set_mode(), when the frame buffers
// exist; the frame buffer address itself is programmed by
// display_swap_buffers().
static void h616_de33_mixer_init(void)
{
  // Clocks/resets of mixer 0 in the DE33 clock controller, and route the
  // TCON-TV0 input to mixer 0.
  DE_AHB_RESET |= BIT(0);
  DE_SCLK_GATE |= BIT(0);
  DE_HCLK_GATE |= BIT(0);
  DE_DE2TCON_MUX &= ~BIT(0);

  // Two undocumented registers the DE33 driver always initializes.
  DE33_CCU_UNKNOWN0 = 0;
  DE33_CCU_UNKNOWN1 = 0xa980;

  // Erase the mixer register file (blender, channels, vi_scaler, formatter);
  // it contains uninitialized data after a warm boot. The DE33 clock
  // controller at DE_BASE + 0x8000 is not covered.
  for (uint32_t addr = DE_MIXER0; addr < DE_MIXER0 + 0x6000; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  // "top": enable the DE pipeline (bit 0 RT_EN) and its clock, size = mode.
  DE_MIXER0_GLB_CTL  = BIT(0);
  DE_MIXER0_GLB_CLK  = 1;
  DE_MIXER0_GLB_SIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // Blender: channel 0 -> pipeline 0, black background and fill color, and
  // the "DEF" mode (global alpha 0xff, per-layer alpha) for all layers.
  DE33_BLD_BKCOLOR   = DE33_BLEND_COLOR_BLACK;
  DE33_BLD_FC_CTL(0) = 0;
  DE33_BLD_FC_COLOR(0) = DE33_BLEND_COLOR_BLACK;
  DE33_BLD_INSIZE(0) = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE33_BLD_COORD(0)  = 0;
  for (int layer = 0; layer < 4; ++layer)
    DE33_BLD_MODE(0, layer) = DE33_BLD_MODE_DEF;
  DE33_BLD_OUTSIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE33_BLD_OUTCTL  = 0;

  // Formatter: pass RGB through, full range (0..4095 on the DE33).
  DE33_FMT_CTRL = 0;
  for (int i = 0; i < 11; ++i)
    DE33_FMT_COEF(i) = DE33_FMT_LIMIT(0, 4095);
  DE33_FMT_SIZE = DE_SIZE(dsp.x, dsp.y);
  DE33_FMT_CTRL = 1;

  // Channel 0 and its layer: 1:1, no scaler, XRGB8888, opaque.
  DE33_CH_SIZE(0)    = DE_SIZE(dsp.x, dsp.y);
  DE33_CH_COOR(0)    = 0;
  DE33_CH_HOSIZE(0)  = DE_SIZE(dsp.x, dsp.x);
  DE33_CH_VOSIZE(0)  = DE_SIZE(dsp.y, dsp.y);

  DE33_LAYER_ATTR(0)    = DE33_LAYER_ATTR_ALPHA(0xff)
                        | DE33_LAYER_ATTR_FMT(DE33_LAYER_FMT_XRGB8888)
                        | DE33_LAYER_ATTR_RGB;
  DE33_LAYER_SIZE(0)    = DE_SIZE(dsp.x, dsp.y);
  DE33_LAYER_COOR(0)    = 0;
  // The two 16-bit fields of HORSIZE/VOSIZE are "size" and "window size"
  // (the layer is not cropped, so both are the same).
  DE33_LAYER_HORSIZE(0) = DE_SIZE(dsp.x, dsp.x);
  DE33_LAYER_VOSIZE(0)  = DE_SIZE(dsp.y, dsp.y);
  DE33_LAYER_PITCH0(0)  = dsp.fb_width * 4;
  DE33_LAYER_L0ADDR(0)  = (uint32_t)(framebuffer1 + dsp.fb_width * dsp.ovy + dsp.ovx);

  // Select the layer as the channel source (bits 2:0 = 0, no scaler) and
  // enable the channel; then start blending and commit the registers.
  DE33_CH_PIPELINE_MODE(0) = DE33_CH_ENABLE;
  DE33_BLD_PIPE_CTL = DE33_BLD_PIPE_CTL_EN(0) | DE33_BLD_PIPE_CTL_FC_EN(0);

  DE_MIXER0_GLB_DBUFFER = BIT(0);
}

#endif // AWBM_PLATFORM_h616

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

#ifdef AWBM_PLATFORM_h616
    // The HDMI 3D TX PHY settings in h616_hdmi_init() are the vendor values
    // for a TMDS character rate of 148.5 MHz, so the default mode of this
    // platform is 1920x1080p60 (CEA-861: htotal 2200, vtotal 1125). The
    // values below reproduce the vendor register trace in attic/hdmi_h616.c
    // bit for bit (TCON-TV: HT 2199 / HBP 191, VT 2250 / VBP 40,
    // HSPW 43 / VSPW 4).
    default_timing.hdmi_monitor     = true;
    default_timing.pixelclock.typ   = 148500000;
    default_timing.hactive.typ      = 1920;
    default_timing.hback_porch.typ  = 148;
    default_timing.hfront_porch.typ = 88;
    default_timing.hsync_len.typ    = 44;
    default_timing.vactive.typ      = 1080;
    default_timing.vback_porch.typ  = 36;
    default_timing.vfront_porch.typ = 4;
    default_timing.vsync_len.typ    = 5;
    default_timing.flags            = (DISPLAY_FLAGS_HSYNC_LOW | DISPLAY_FLAGS_VSYNC_LOW);
#endif
  };

#ifdef AWBM_PLATFORM_h3
  if (h3_de2_init(&default_timing, (uint32_t)AWBM_BASE_ADDR) == 0) {
#elif defined(AWBM_PLATFORM_h616)
  // DE33 -> TCON-TV0 -> HDMI TX. The clocks and the HDMI/TCON blocks are
  // set up from the (known) physical mode here; the DE33 mixer needs the
  // frame buffers, so it is initialized in display_set_mode(), which the
  // application calls right after this.
  h616_display_clocks_init();
  h616_hdmi_init();
  h616_tcon_tv_init();
  if (1) {
#else
#error missing display initialization
#endif
    display_is_digital = 1;
    LCD0_GINT1         = 1;
    LCD0_GINT0         = BIT(30);
    irq_enable(LCD0_IRQ);
    return 0;
  } else {
    display_is_digital = 0;
    return -1;
  }
}

// Allocates frame buffers and configures the display engine
// to scale from the given resolution to the HDMI resolution.
void display_set_mode(int x, int y, int ovx, int ovy)
{
  free(framebuffer1);
  free(framebuffer2);

#ifdef AWBM_PLATFORM_h616
  // The DE33 vi_scaler is not implemented here, and the layer geometry is
  // set up 1:1, so the frame buffer must have the size of the HDMI mode:
  // no scaling, no overscan margins.
  x   = DISPLAY_PHYS_RES_X;
  y   = DISPLAY_PHYS_RES_Y;
  ovx = 0;
  ovy = 0;
#endif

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

  if (display_is_digital) {
#ifdef AWBM_PLATFORM_h616
    h616_de33_mixer_init();
#else
    de2_init();
#endif
  } else
    tve_de2_init();  // XXX: refactor
}

int display_single_buffer = 0;

void display_swap_buffers()
{
  if (display_single_buffer)
    display_active_buffer = framebuffer1;

  display_visible_buffer = display_active_buffer;

  // Make sure whatever is in the active buffer is committed to memory.
  mmu_flush_dcache_range((void *)display_visible_buffer, dsp.fb_bytes, MMU_DCACHE_CLEAN);

  if (display_is_digital) {
    DE_MIXER0_OVL_V_TOP_LADD0(0) =
      (uint32_t)(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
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
#ifdef AWBM_PLATFORM_h616
    // The DE33 latches the (double-buffered) layer address registers when the
    // DBuffer select bit *changes*, so it has to be toggled; writing the same
    // value again is a no-op and the new address would never be taken over.
    static int dbuffer;

    dbuffer ^= 1;
    DE_MIXER0_GLB_DBUFFER = dbuffer;
#else
    DE_MIXER0_GLB_DBUFFER = 1;
#endif
  }
  else
    tve_update_buffer();  // XXX: refactor
}

void display_clear_active_buffer(void)
{
  memset((void *)display_active_buffer, 0, dsp.fb_bytes);
}

// Coefficients for RT-WB fine scaling. It seems FS is always required when
// using semi-planar output formats, even if input and output are the same
// size.
// XXX: different coefficients are used for downscaling.
static const uint32_t wb_fs_coeffs[] = {
  0x00004000, 0x00033FFE, 0x00063EFC, 0x000A3BFB,
  0xFF0F37FB, 0xFE1433FB, 0xFD192FFB, 0xFD1F29FB,
  0xFC2424FC, 0xFB291FFD, 0xFB2F19FD, 0xFB3314FE,
  0xFB370FFF, 0xFB3B0A00, 0xFC3E0600, 0xFE3F0300,
};

void display_capture_set_out_bufs(void *luma_buf, void *chroma_buf)
{
#ifdef AWBM_PLATFORM_h3
  DE_WB_A_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_B_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_A_CH1_ADDR = (uint32_t)chroma_buf;
  DE_WB_B_CH1_ADDR = (uint32_t)chroma_buf;
#endif
}

void display_capture_init(int x, int y)
{
#ifdef AWBM_PLATFORM_h3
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
#endif
}

void display_capture_kick(void)
{
#ifdef AWBM_PLATFORM_h3
  DE_WB_GCTRL |= BIT(0);
#endif
}

int display_capture_frame_ready(void **luma, void **chroma)
{
#ifdef AWBM_PLATFORM_h3
  if (DE_WB_STATUS & BIT(0)) {
    *luma = (void *)DE_WB_A_CH0_ADDR;
    *chroma = (void *)DE_WB_A_CH1_ADDR;
    return 1;
  }
#endif

  return 0;
}

void display_capture_ack_frame(void)
{
#ifdef AWBM_PLATFORM_h3
  DE_WB_STATUS |= BIT(0);
#endif
}

void display_capture_stop(void)
{
#ifdef AWBM_PLATFORM_h3
  // gate clocks, assert reset
  DE_WB_GCTRL = BIT(4);

  // turn off clocks
  DE_SCLK_GATE &= ~BIT(2);
  DE_HCLK_GATE &= ~BIT(2);
  DE_AHB_RESET &= ~BIT(2);
#endif
}
