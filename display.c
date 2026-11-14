#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>   // printf (warnings during the display bring-up)

#include "board.h"  // BOARD-SPECIFIC: H616 display pads, HDMI presence, default video mode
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
// The reference kernel models PLL_VIDEO0 as 24 MHz * (N+1) / (M1+1) with a
// fixed post divider of 4 (ccu-sun50i-h616.c:134-148, M1 = bit 1) and
// PLL_DE as 24 MHz * (N+1) / (M1+1) / (P+1) (ccu-sun50i-h616.c:203-214).
// The values below are the vendor settings:
//   0x80006202: N = 98, M1 = 1 -> 24 MHz * 99 / 2 = 1188 MHz (VCO, the "4X"
//               output) and 1188/4 = 297 MHz for the "1X" output.
//   0x80001800: N = 24, M1 = 0, P = 0 -> 600 MHz. This is the rate the DE33
//               mixer driver enforces for the mixer module clock
//               (sun8i_mixer.c: sun50i_h616_mixer0_cfg .mod_rate =
//               600000000), so de_clk (CCU 0x600) must keep its /1 setting.
// The enable sequence is off -> EN -> EN|LOCK_EN -> +OUT_EN.
#define H616_PLL_VIDEO0_1188MHZ 0x80006202
#define H616_PLL_DE_600MHZ      0x80001800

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
  PLL_DE_CTRL_REG = H616_PLL_DE_600MHZ;
  PLL_DE_CTRL_REG = H616_PLL_DE_600MHZ | BIT(29);
  for (int i = 0; i < 100 && !(PLL_DE_CTRL_REG & BIT(28)); ++i)
    udelay(100);
  PLL_DE_CTRL_REG = H616_PLL_DE_600MHZ | BIT(29) | BIT(27);

  // de_clk (CCU 0x600): bits 3:0 M (M+1), bit 24 parent select (0 = PLL_DE),
  // bit 31 GATE. Parent PLL_DE = 600 MHz, divider 1 -> 600 MHz, the rate the
  // DE33 mixer driver requires. bus_de (CCU 0x60c) bit 0 GATE, bit 16 RST.
  DE_CLK_REG = 0;
  DE_BGR_REG = 0;
  udelay(10);
  DE_CLK_REG = BIT(31);
  DE_BGR_REG = BIT(16) | BIT(0);
  udelay(10);
}

// TCON TOP (0x06510000) sits between the DE33 mixer and the TCONs; see the
// comment at the TCON_TOP_* macros in display.h and
// linux-6.1.55/drivers/gpu/drm/sun4i/sun8i_tcon_top.c. It has to be
// configured before the TCON is started:
//   - PORT_SEL selects the TCON that mixer 0 drives; on the H6 family the
//     TCON indices are 0/1 = TCON_LCD0/1 and 2/3 = TCON_TV0/1, so the
//     H616's TCON_TV0 (0x06515000) is index 2.
//   - GATE_SRC bit 20 is the clock gate of the TCON_TV0 path; the reference
//     kernel registers it as the "tcon-ch1" clock of the tcon_tv node, i.e.
//     the TCON's channel 1 has no clock until it is set.
//   - GATE_SRC bits 29:28 select the TCON driving the HDMI input. The
//     reference kernel computes "TCON index - 1" here (its DT lookup
//     succeeds on the H616: tcon_tv is TCON index 2, see the TCON_TOP_*
//     comment in display.h), i.e. mainline writes 1, while the working
//     vendor trace leaves the field at its reset value 0 - the vendor
//     value is kept here. TCON_TOP_HDMI_SRC(1) is the mainline setting,
//     try it if the HDMI input stays black.
static void h616_tcon_top_init(void)
{
  TCON_TOP_PORT_SEL = TCON_TOP_PORT_DE0_TV0;
  TCON_TOP_GATE_SRC = TCON_TOP_TCON_TV0_GATE | TCON_TOP_HDMI_SRC(0);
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

  // Bits 25/24 of the polarity register are HSYNC/VSYNC "positive"
  // (SUN4I_TCON0_IO_POL_HSYNC_POSITIVE / _VSYNC_POSITIVE in
  // drivers/gpu/drm/sun4i/sun4i_tcon.h). The reference kernel programs
  // these channel-0 registers for the H616 TCON_TV as well, because its
  // R40 TV TCON driver data has .polarity_in_ch0 = true
  // (sun4i_tcon.c:1517-1521). Both bits are inversion bits, and
  // sun4i_tcon0_mode_set() sets one of them when the mode asks for an
  // *active low* sync: "if (!(mode->flags & DRM_MODE_FLAG_PHSYNC))
  // val |= SUN4I_TCON0_IO_POL_HSYNC_POSITIVE;" (sun4i_tcon.c:488-492);
  // DISPLAY_FLAGS_HSYNC_LOW is the bare-metal counterpart of
  // DRM_MODE_FLAG_NHSYNC, see drm_modes.c:607-611.
  // The vendor trace agrees: 1080p60 is a CEA mode with negative syncs, and
  // the trace writes 0x03000000, i.e. both bits set. The HDMI frame
  // composer is then told that the syncs it receives are active high
  // (h616_hdmi_init() writes 0x78 for this mode), so the TCON polarity and
  // the composer polarity form one consistent pair - change them together.
  LCD0_TCON1_IO_POL = ((default_timing.flags & DISPLAY_FLAGS_HSYNC_LOW) ? LCD0_IO_POL_HSYNC_POS : 0)
                    | ((default_timing.flags & DISPLAY_FLAGS_VSYNC_LOW) ? LCD0_IO_POL_VSYNC_POS : 0);
  // Output enable for the pads (0 = not tri-stated). mainline leaves the
  // pad blocks tri-stated (it writes ~0 to 0x8c and 0xf4 in
  // sun4i_tcon_init_regmap()) because the DE -> TCON -> HDMI data path of
  // the H616 is internal and there is no LCD panel; the working vendor
  // trace uses 0 here, which is harmless as well.
  LCD0_TCON1_IO_TRI = 0;
  udelay(10);

  // Start the TCON. GCTL (SUN4I_TCON_GCTL_REG) bit 31 = TCON enable,
  // bit 1 = PAD_SEL and bit 0 = IOMAP; mainline sets PAD_SEL for every
  // TCON in sun4i_tcon_bind() and IOMAP = TCON1 in
  // sun4i_tcon1_mode_set() (SUN4I_TCON_GCTL_IOMAP_TCON1), and the vendor
  // trace writes 0x3 followed by 0x80000003 - i.e. bits 1:0 are set, not
  // just bit 31.
  // BOARD-SPECIFIC (board.h): bit 0 says where TCON1's output goes, to the
  // HDMI pads (1) or to the LCD panel pads (0). The OrangePi Zero2 has an
  // HDMI-A connector and no panel at all, so AWBM_BOARD_HAS_PANEL is 0 and
  // the HDMI pads are selected, which is also what mainline does for the
  // TCON1 -> HDMI path in sun4i_tcon1_mode_set().
  LCD0_GCTL = LCD0_GCTL_ENABLE | LCD0_GCTL_PAD_SEL |
              (AWBM_BOARD_HAS_PANEL ? 0 : LCD0_GCTL_IOMAP_TCON1);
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
  // character rate of AWBM_BOARD_DISPLAY_PIXCLK_HZ (the OrangePi Zero2 value
  // is 148.5 MHz, which covers 720p at 120 Hz and 1080p at 60 Hz), the rate
  // of the board's default mode. Every other rate has its own mpll /
  // current / symbol / level settings (see the sun50i_hdmi_phy tables in
  // patches.drm); they are not implemented here.
  // BOARD-SPECIFIC (board.h): a board whose fixed mode runs at another TMDS
  // clock needs new PHY words, adjusting the macro alone is not enough.
  if (default_timing.pixelclock.typ != AWBM_BOARD_DISPLAY_PIXCLK_HZ)
    printf("warning: HDMI PHY is configured for %lu Hz TMDS, this mode needs %lu Hz\n",
           (unsigned long)AWBM_BOARD_DISPLAY_PIXCLK_HZ,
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

// DE33 mixer 0: the "top" (global) registers, the sub-engines, the blender
// and channel 0 (the "VI" channel) with its single layer. Called from
// display_set_mode(), when the frame buffers exist; the frame buffer address
// itself is programmed by display_swap_buffers().
//
// The sequence mirrors the reference kernel:
//   clocks/reset ... drivers/clk/sunxi-ng/ccu-sun8i-de33.c
//   mixer, blender .. sun8i_mixer_de33_init() (sun8i_mixer.c:434-468)
//   layer, geometry . sun8i_vi_layer_enable() / _update_coord() /
//                     _update_format() (sun8i_vi_layer.c)
// plus the DE33 channel registers of the Allwinner DE3.0/3.3 spec, which
// mainline does not touch (no PIPELINE_MODE register exists there).
static void h616_de33_mixer_init(void)
{
  // 1) Clocks and reset of mixer 0 in the DE33 clock controller
  // (DE_BASE + 0x8000, "allwinner,sun50i-h616-de33-clk"):
  //   0x00 bit 0   mixer0 gate        (ccu-sun8i-de33.c:1000 .. mixer0_clk)
  //   0x04 bit 0   bus gate mixer0    (bus_mixer0_clk, parent "bus-de")
  //   0x08 bit 0   RST_MIXER0         (1 = de-asserted)
  //   0x0c bits 3:0 mixer0-div, parent "de"
  // probe() enables the bus clock, then the module clock, deasserts the
  // reset and only then writes the two undocumented registers below.
  // The parent "de" clock (PLL_DE / de_clk, CCU 0x600/0x60c) is set up in
  // h616_display_clocks_init(); PLL_DE runs at 600 MHz and de_clk divides
  // by 1, which is exactly the mod_rate the H616 mixer driver enforces
  // (sun8i_mixer.c, sun50i_h616_mixer0_cfg .mod_rate = 600000000), so
  // mixer0-div must be /1, i.e. field value 0.
  DE_SCLK_DIV    = 0;
  DE_HCLK_GATE  |= BIT(0);
  DE_AHB_RESET  |= BIT(0);
  DE_SCLK_GATE  |= BIT(0);
  DE33_CCU_UNKNOWN0 = 0;      // writel(0, reg + 0x24) in the driver probe
  DE33_CCU_UNKNOWN1 = 0xa980; // writel(0x0000a980, reg + 0x28)

  // NOTE: DE_DE2TCON_MUX (DE clock offset 0x10) is a DE2/DE3 register; the
  // DE33 clock controller has no TCON mux (the mixer -> TCON routing lives
  // in TCON TOP, see h616_tcon_top_init()), so it is not touched here.

  // 2) Bring the mixer into a defined state. The DE2/DE3 path of the
  // reference kernel erases the whole mixer register file and disables the
  // enhancement sub-engines (sun8i_mixer.c:605-619); the DE33 path skips
  // the erase, so this framework clears the block it programs itself (the
  // registers are undefined after a warm boot) and disables the sub-engines
  // like the DE2/DE3 path does.
  static const uint32_t de33_sub_engine_en[] = {
    DE33_EN_FCE,  DE33_EN_PEAK, DE33_EN_LCTI, DE33_EN_BLS,  DE33_EN_FCC,
    DE33_EN_DNS,  DE33_EN_DRC,  DE33_EN_FMT,  DE33_EN_CDC0, DE33_EN_CDC1
  };
  for (unsigned i = 0; i < sizeof(de33_sub_engine_en) / sizeof(de33_sub_engine_en[0]); ++i)
    *(volatile uint32_t *)(de33_sub_engine_en[i]) = 0;
  for (uint32_t addr = DE33_BLD_BASE; addr < DE33_BLD_BASE + 0x100; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  // 3) The "top" window at DE_BASE + 0x8100 (mixer0 ioresource 1): enable
  // the mixer (SUN50I_MIXER_GLOBAL_CTL / SUN8I_MIXER_GLOBAL_CTL_RT_EN),
  // its clock (SUN50I_MIXER_GLOBAL_CLK = 1) and tell it the output size
  // (SUN50I_MIXER_GLOBAL_SIZE, written by sun8i_mixer_mode_set()).
  DE_MIXER0_GLB_CTL  = BIT(0);
  DE_MIXER0_GLB_CLK  = 1;
  DE_MIXER0_GLB_SIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // 4) Blender, "disp" window at DE_BASE + 0x280000 + 0x1000
  // (sun8i_mixer_de33_init()): black background, black fill color for the
  // bottom pipeline, the "DEF" blend mode (global alpha 0xff, per-layer
  // alpha) for every pipeline, and all pipeline enables cleared. The H616
  // mixer has vi_num = 1 and ui_num = 3, i.e. 4 pipelines.
  DE33_BLD_BKCOLOR     = DE33_BLEND_COLOR_BLACK;
  DE33_BLD_PIPE_CTL    = DE33_BLD_PIPE_CTL_FC_EN(0);
  DE33_BLD_FC_COLOR(0) = DE33_BLEND_COLOR_BLACK;
  for (int pipe = 0; pipe < 4; ++pipe)
    DE33_BLD_MODE(pipe) = DE33_BLD_MODE_DEF;
  DE33_BLD_PIPE_CTL &= ~DE33_BLD_PIPE_CTL_EN_MSK;
  DE33_BLD_PREMUL = 0;   // no premultiplied source
  DE33_BLD_OUTCTL = 0;   // progressive (SUN8I_MIXER_BLEND_OUTCTL_INTERLACED is bit 1)

  // 5) Layer of channel 0, geometry 1:1 (the framework does not implement
  // the DE33 vi_scaler, display_set_mode() enforces fb size == mode size).
  // ATTR: enable, XRGB8888 (SUN8I_MIXER_FBFMT_XRGB8888 = 4) and RGB mode
  // (SUN8I_MIXER_CHAN_VI_LAYER_ATTR_RGB_MODE, set for RGB formats); the
  // alpha fields stay at "per pixel", which is opaque for XRGB8888 - the
  // DE33 takes its global alpha from the FCC unit (see display.h), which is
  // set to fully opaque as well.
  DE33_FCC_GLOBAL_ALPHA = DE33_FCC_SET_GLOBAL_ALPHA(0xff);
  DE33_CSC_CTRL(0)      = 0;   // no color space conversion, the fb is RGB

  DE33_LAYER_ATTR(0)    = DE33_LAYER_ATTR_FMT(DE33_LAYER_FMT_XRGB8888)
                        | DE33_LAYER_ATTR_RGB;
  DE33_LAYER_SIZE(0)    = DE_SIZE(dsp.x, dsp.y);   // source size
  DE33_LAYER_OVL_SIZE(0) = DE_SIZE(dsp.x, dsp.y);  // "overlay" size, same
  DE33_LAYER_COOR(0)    = 0;                       // no source offset
  DE33_LAYER_PITCH0(0)  = dsp.fb_width * 4;        // bytes per line
  DE33_LAYER_L0ADDR(0)  = (uint32_t)(framebuffer1 + dsp.fb_width * dsp.ovy + dsp.ovx);

  // 6) Channel 0 registers (Allwinner DE3.0/3.3 spec; mainline leaves them
  // at their reset values). PIPELINE_MODE bits 2:0 = 0 selects the plain
  // "layer -> blender" path (no scaler), HOSIZE/VOSIZE are "output size /
  // size" pairs and the channel is not scaled, so both fields are equal.
  DE33_CH_SIZE(0)     = DE_SIZE(dsp.x, dsp.y);
  DE33_CH_COOR(0)     = 0;
  DE33_CH_HOSIZE(0)   = DE_SIZE(dsp.x, dsp.x);
  DE33_CH_VOSIZE(0)   = DE_SIZE(dsp.y, dsp.y);

  // 7) Blender geometry: COORD is the destination position, INSIZE the size
  // the pipeline delivers (sun8i_vi_layer_update_coord() writes the *dst*
  // size there) and OUTSIZE the mixer output size.
  DE33_BLD_COORD(0)  = 0;
  DE33_BLD_INSIZE(0) = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE33_BLD_OUTSIZE   = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // 8) Enable, in the order of sun8i_vi_layer_enable(): route channel 0 to
  // pipeline 0, enable the layer, the pipeline and the channel.
  DE33_BLD_ROUTE = (DE33_BLD_ROUTE & ~DE33_BLD_ROUTE_MSK(0))
                 | (0 << DE33_BLD_ROUTE_SHIFT(0));
  DE33_LAYER_ATTR(0) |= DE33_LAYER_ATTR_EN;
  DE33_CH_PIPELINE_MODE(0) = DE33_CH_ENABLE;
  DE33_BLD_PIPE_CTL |= DE33_BLD_PIPE_CTL_EN(0);

  // 9) Latch all double-buffered registers of the mixer
  // (SUN50I_MIXER_GLOBAL_DBUFF at top + 0x10, SUN8I_MIXER_GLOBAL_DBUFF_ENABLE
  // = BIT(0); sun8i_mixer_commit() always writes BIT(0), see
  // display_swap_buffers()).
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
    // BOARD-SPECIFIC (board.h section 6): the mode the board comes up in
    // comes from the board file entirely. The OrangePi Zero2 has an HDMI-A
    // connector and no panel, and its default mode is CEA-861 1080p60 at a
    // 148.5 MHz TMDS clock - the rate the HDMI PHY words in
    // h616_hdmi_init() are the vendor's set for, so a board that changes
    // the mode has to provide matching PHY words.
    // The Zero2 numbers reproduce the vendor register trace in
    // attic/hdmi_h616.c bit for bit (TCON-TV: HT 2199 / HBP 191,
    // VT 2250 / VBP 40, HSPW 43 / VSPW 4).
    default_timing.hdmi_monitor     = true;
    default_timing.pixelclock.typ   = AWBM_BOARD_DISPLAY_PIXCLK_HZ;
    default_timing.hactive.typ      = AWBM_BOARD_DISPLAY_HACTIVE;
    default_timing.hback_porch.typ  = AWBM_BOARD_DISPLAY_HBACK_PORCH;
    default_timing.hfront_porch.typ = AWBM_BOARD_DISPLAY_HFRONT_PORCH;
    default_timing.hsync_len.typ    = AWBM_BOARD_DISPLAY_HSYNC;
    default_timing.vactive.typ      = AWBM_BOARD_DISPLAY_VACTIVE;
    default_timing.vback_porch.typ  = AWBM_BOARD_DISPLAY_VBACK_PORCH;
    default_timing.vfront_porch.typ = AWBM_BOARD_DISPLAY_VFRONT_PORCH;
    default_timing.vsync_len.typ    = AWBM_BOARD_DISPLAY_VSYNC;
    default_timing.flags            = AWBM_BOARD_DISPLAY_SYNCS_ACTIVE_LOW
                                        ? (DISPLAY_FLAGS_HSYNC_LOW | DISPLAY_FLAGS_VSYNC_LOW)
                                        : (DISPLAY_FLAGS_HSYNC_HIGH | DISPLAY_FLAGS_VSYNC_HIGH);
#endif
  };

#ifdef AWBM_PLATFORM_h3
  if (h3_de2_init(&default_timing, (uint32_t)AWBM_BASE_ADDR) == 0) {
#elif defined(AWBM_PLATFORM_h616)
  // DE33 -> TCON TOP -> TCON-TV0 -> HDMI TX. The clocks and the HDMI/TCON
  // blocks are set up from the (known) physical mode here; the DE33 mixer
  // needs the frame buffers, so it is initialized in display_set_mode(),
  // which the application calls right after this.
  h616_display_clocks_init();
  h616_hdmi_init();
  // TCON TOP must route mixer 0 to the TCON_TV0 and open its clock gate
  // before the TCON is started (sun8i_tcon_top.c: the TCON_TV0 gate is the
  // "tcon-ch1" clock of the tcon_tv node in sun50i-h616.dtsi:1053).
  h616_tcon_top_init();
  h616_tcon_tv_init();
  if (1) {
#else
#error missing display initialization
#endif
    display_is_digital = 1;
    LCD0_GINT1         = 1;
    // VBLANK interrupt of channel 1 (the channel the H616 TCON_TV uses):
    // SUN4I_TCON_GINT0_VBLANK_ENABLE(1) = BIT(31-1) = BIT(30), the flag is
    // bit 14 (VBLANK_INT(1)); see display.h.
    LCD0_GINT0         = LCD0_GINT0_VB_INT_EN;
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
    // Commit the mixer: the "double buffer" register is a *trigger*, not a
    // buffer select. The reference kernel writes
    // SUN{8,5}0I_MIXER_GLOBAL_DBUFF_ENABLE = BIT(0) on every commit
    // (sun8i_mixer.c:250-262, SUN8I_MIXER_GLOBAL_DBUFF_ENABLE); the
    // hardware latches all shadowed layer/blender registers during the next
    // refresh and clears the bit itself, so writing BIT(0) again is a real
    // 0 -> 1 transition and no toggle is needed. The DE33 keeps this
    // register at top + 0x10, the DE2 at mixer + 0x8 (display.h).
    DE_MIXER0_GLB_DBUFFER = BIT(0);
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
//
// H3-only: the table is referenced exclusively by the H3 writeback code in
// display_capture_init() below (the DE_WB_CH*_HCOEF loop). The DE33 of the
// H616 has no writeback block wired up in this framework and
// display_capture_init() has no H616 body, so compiling the table for the
// H616 adds an unused object and a -Wunused-const-variable warning. The H3
// build sees exactly the table it always saw.
#ifdef AWBM_PLATFORM_h3
static const uint32_t wb_fs_coeffs[] = {
  0x00004000, 0x00033FFE, 0x00063EFC, 0x000A3BFB,
  0xFF0F37FB, 0xFE1433FB, 0xFD192FFB, 0xFD1F29FB,
  0xFC2424FC, 0xFB291FFD, 0xFB2F19FD, 0xFB3314FE,
  0xFB370FFF, 0xFB3B0A00, 0xFC3E0600, 0xFE3F0300,
};
#endif	// AWBM_PLATFORM_h3

void display_capture_set_out_bufs(void *luma_buf, void *chroma_buf)
{
#ifdef AWBM_PLATFORM_h3
  DE_WB_A_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_B_CH0_ADDR = (uint32_t)luma_buf;
  DE_WB_A_CH1_ADDR = (uint32_t)chroma_buf;
  DE_WB_B_CH1_ADDR = (uint32_t)chroma_buf;
#else
  // The DE33 of the H616 has no writeback block wired up here, so this stub
  // has no H616 body at all and the two buffers are simply not used (the
  // casts silence -Wunused-parameter without changing codegen).
  (void)luma_buf;
  (void)chroma_buf;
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
#else
  // No writeback on the H616 DE33 in this framework (the DE33 has no
  // writeback block wired up, see AGENT_PROGRESS.txt 13), so this stub is
  // empty there and the requested capture size is not used. The casts
  // silence -Wunused-parameter; they generate no code.
  (void)x;
  (void)y;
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
#else
  // H616: nothing is ever captured, so the two out-pointers stay untouched
  // and the function always reports "no frame" (see display_capture_init()).
  (void)luma;
  (void)chroma;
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
