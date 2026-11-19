#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>   // printf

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
  // The DE33 runs 1:1 here (display_set_mode() fixes the frame buffer size to
  // the mode size), so there is nothing to filter.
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

// The DE2 code below is H3-only: the H616's DE33 has a different register file
// (the DE33_* macros in display.h) and is set up by h616_de33_mixer_init().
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
// H616 (sun50i) display pipeline: DE33 mixer 0, channel 0 (the "VI" channel)
// and its single XRGB8888 layer (no scaler)
//   -> TCON TOP -> TCON-TV0 (pixel clock from PLL_VIDEO0(1X))
//   -> DesignWare HDMI TX; its "HDMI 3D TX PHY" has no memory mapped
//      registers and is written over the controller's internal i2c master.

// PLL_VIDEO0: 4X = 1188 MHz, 1X = 4X / 4 = 297 MHz. The TCON-TV and the HDMI
// transmitter divide 1X by (FACTOR_M + 1) (148.5 MHz for 1080p60).
#define H616_PLL_VIDEO0_1X  297000000

// PLL control register layout (H616 manual 5.1.2.6 "PLL_VIDEO0" and
// "PLL_DE"): bit 31 EN, bit 29 LOCK_EN, bit 28 LOCK, bit 27 OUT_EN,
// bits 15:8 N (N+1), bit 1 M1 (M1+1), bit 0 M0 (M0+1).
// PLL_VIDEO0 (manual 3.3.5.7) is 24 MHz * (N+1) / (M1+1) with a fixed post
// divider of 4 for the "1X" output, PLL_DE (3.3.5.11) is
// 24 MHz * (N+1) / (M1+1) / (M0+1).
// Bit 0 is the *output* divider: the default of both PLLs (0x08006203 /
// 0x08002301) has it set, which halves the rate, so a setting must not be
// derived from the reset value by only changing N.
// The enable sequence is off -> EN -> EN|LOCK_EN -> +OUT_EN.
// N = 98, M1 = 1: 1188 MHz VCO ("4X"), 297 MHz on the "1X" output.
#define H616_PLL_VIDEO0_1188MHZ 0x80006202
// N = 24, M1 = 0, P = 0: 600 MHz, the rate the DE33 mixer requires, so de_clk
// (CCU 0x600) has to keep its /1.
#define H616_PLL_DE_600MHZ      0x80001800

#define H616_PLL_LOCK_TIMEOUT 20000000u

// Bring a PLL up with the documented sequence (3.3.5.1 / 3.3.5.7: EN,
// LOCK_EN, wait for LOCK, then OUT_EN; h616_spl.c does the same for
// PLL_CPUX). OUT_EN while the PLL is still unlocked feeds an unsettled clock
// to the display blocks, and the HDMI 3D TX PHY locks its PLL onto the TMDS
// character rate derived from it, so the wait is not optional; it is bounded
// and names the PLL, because a black screen has to say why.
#define h616_pll_enable(reg, setting, name)                              \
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
      printf("warning: %s did not lock, reg 0x%lx\n", (name),          \
             (unsigned long)(reg));                                    \
  } while (0)

// PLL_VIDEO0 (24 MHz * (N + 1) / M1, 4X output) and PLL_DE, then the module
// gates of the DE and of the display interface top block.
static void h616_display_clocks_init(void)
{
  // Hand SRAM C, whose 64 KB the DE33 borrows for its line buffers, to the DE
  // before its clocks run: mainline claims it in the DE bus probe, which
  // populates the mixer only after the claim, and u-boot clears the bit before
  // it touches the DE clock registers. SYS_CFG carries other bits, so this
  // stays a read-modify-write.
  SYS_CFG_SRAM_C_CTRL &= ~SYS_CFG_SRAM_C_OWNER_CPU;

  // Display interface top block: bit 16 RST, bit 0 GATE.
  DISPLAY_IF_TOP_BGR_REG = BIT(16) | BIT(0);

  h616_pll_enable(PLL_VIDEO0_CTRL_REG, H616_PLL_VIDEO0_1188MHZ, "PLL_VIDEO0");
  h616_pll_enable(PLL_DE_CTRL_REG, H616_PLL_DE_600MHZ, "PLL_DE");

  // de_clk (CCU 0x600) = PLL_DE / 1 (bits 3:0 M, bit 24 parent, bit 31 GATE):
  // 600 MHz, the rate the DE33 mixer requires. bus_de (0x60c): bit 0 GATE, bit 16 RST.
  DE_CLK_REG = 0;
  DE_BGR_REG = 0;
  udelay(10);
  DE_CLK_REG = BIT(31);
  DE_BGR_REG = BIT(16) | BIT(0);
  udelay(10);
}

// TCON TOP (0x06510000) sits between the DE33 mixer and the TCONs; see the
// comment at the TCON_TOP_* macros in display.h. The reference kernel clears
// both registers first, then sets only the fields it needs; the reset values
// are reportedly non-zero on H6, which is why the raw write is done here too.
// PORT_SEL routes mixer 0 to TCON_TV0 (index 2), GATE_SRC opens that path's
// clock gate and feeds the HDMI transmitter from TCON_TV0.
static void h616_tcon_top_init(void)
{
  TCON_TOP_PORT_SEL = 0;
  TCON_TOP_GATE_SRC = 0;
  TCON_TOP_PORT_SEL = TCON_TOP_PORT_DE0_TV0 & TCON_TOP_PORT_DE0_MSK;
  TCON_TOP_GATE_SRC = TCON_TOP_TCON_TV0_GATE
                    | TCON_TOP_HDMI_SRC(TCON_TOP_HDMI_SRC_TV0);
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

  // Allwinner encodes the sync width *inside* the back porch: 1080p60's
  // HBP = 191 is a porch of 148 plus the 43 clocks of the sync pulse.
  TCON_TV0_CLK_REG = 0;
  TCON_TV1_CLK_REG = 0;
  TCON_TV_BGR_REG  = 0;
  udelay(50);

  TCON_TV0_CLK_REG = BIT(31) | h616_pixclk_div(default_timing.pixelclock.typ);
  TCON_TV_BGR_REG  = BIT(16) | BIT(0);
  udelay(50);

  // Configure the TCON while it is disabled: manual 7.1.6.1 defines bit 31 as
  // "Enable" and bits 30:0 as reserved, so a disabled module is in the
  // documented idle state.
  LCD0_GCTL          = 0;
  LCD0_GINT0         = 0;
  LCD0_TCON1_SRC_CTL = 0;         // data source: the DE
  // TV_EN (bit 31) + START_DELAY = 30.
  LCD0_TCON1_CTL     = BIT(31) | (30 << 4);
  // BASIC0/1/2: source / upscale / output size, X in bits 27:16 (TCON_SIZE,
  // not the DE's DE_SIZE). A swapped pair desynchronises the DE33 and the
  // TCON, whose TX FIFO then runs dry.
  LCD0_TCON1_BASIC0  = TCON_SIZE(x, y);
  LCD0_TCON1_BASIC1  = TCON_SIZE(x, y);
  LCD0_TCON1_BASIC2  = TCON_SIZE(x, y);
  // HT/HBP, VT (doubled)/VBP, HSPW/VSPW, all "field + 1" (manual 7.1.6.11..13).
  LCD0_TCON1_BASIC3  = ((htotal - 1) << 16) | (hsync + hbp - 1);
  LCD0_TCON1_BASIC4  = ((2 * vtotal) << 16) | (vsync + vbp - 1);
  LCD0_TCON1_BASIC5  = ((hsync - 1) << 16) | (vsync - 1);

  // IO_POL (manual 7.1.6.5; linux's names for bits 25/24 are HSYNC_POSITIVE /
  // VSYNC_POSITIVE) inverts the TCON's active-low syncs. The TCON -> HDMI-TX
  // link runs active-high syncs, and the frame composer is told the same in
  // h616_hdmi_init(); that pair is the 0x06515000 trace's 0x03000000 together
  // with FC INVIDCONF 0x78. The mode's HSYNC_LOW/VSYNC_LOW flags describe the
  // TMDS link the sink sees, which the transmitter regenerates from its own
  // fc_in* timings, so they must not reach this register: with a half-inverted
  // pair the transmitter samples the pixel stream in the blanking interval
  // (TV_FIFO_UNDERFLOW) and puts the control codes in the wrong intervals.
  LCD0_TCON1_IO_POL = LCD0_IO_POL_HSYNC_POS | LCD0_IO_POL_VSYNC_POS;
  // Output enable for the pads (0 = not tri-stated).
  LCD0_TCON1_IO_TRI = 0;
  udelay(10);

  // Start the TCON. BOARD-SPECIFIC (board.h): GCTL bit 0 routes TCON1's output
  // to the HDMI pads (1) or to the LCD panel pads (0), and AWBM_BOARD_HAS_PANEL
  // selects it.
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
  // its PLL reports "unlocked".
  HDMI_PHY_CONF0 = 0x26;
  HDMI_PHY_CONF0 = 0x36;
  for (int i = 0; i < 1000 && (HDMI_PHY_STAT0 & HDMI_PHY_TX_PHY_LOCK); ++i)
    udelay(10);

  // Reset the PHY: write 0x01, then 0x00 to the PHY reset control bit and
  // afterwards assert the HEAC/PHY reset bit.
  HDMI_MC_PHYRSTZ = HDMI_MC_PHYRSTZ_PHYRSTZ;
  HDMI_MC_PHYRSTZ = 0;
  HDMI_MC_HEACPHY_RST = HDMI_MC_HEACPHY_RST_ASSERT;

  // Take the PHY out of test mode (clear the test clock): its i2c interface
  // only works then.
  HDMI_PHY_TST0 = BIT(HDMI_PHY_TST0_TSTCLR_OFFSET);
  HDMI_PHY_I2CM_SLAVE_ADDR = HDMI_PHY_I2CM_SLAVE_ADDR_PHY_GEN2;  // 0x69
  HDMI_PHY_TST0 = 0;

  // PHY configuration words for a 148.5 MHz TMDS character rate.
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
  // for the PLL to lock. dw_hdmi.c dw_hdmi_phy_power_on() gives the PLL
  // ~250 ms, the same budget is used here.
  HDMI_PHY_CONF0 = 0x3e;
  HDMI_PHY_CONF0 = 0x2e;
  for (int i = 0; i < 250 && !(HDMI_PHY_STAT0 & HDMI_PHY_TX_PHY_LOCK); ++i)
    udelay(1000);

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

  // TMDS character rate (RGB: 1 pixel per character) from PLL_VIDEO0(1X), the
  // 24 MHz "slow" clock, the CEC clock from PLL_PERI0(600M) / 30, then release
  // the resets (bits 17, 16) and enable the gate.
  HDMI0_CLK_REG      = BIT(31) | h616_pixclk_div(default_timing.pixelclock.typ);
  HDMI0_SLOW_CLK_REG = BIT(31);
  HDMI_CEC_CLK_REG   = 0xc1000000;
  HDMI_BGR_REG       = 0x30001;
  udelay(50);

  // The HDCP block sits inside the video path of the transmitter and has its
  // own gates and reset (CCU 0xc40 / 0xc4c, manual 3.3.5.116 / 3.3.5.117):
  // clock it from PLL_PERI0(1X) / 1 and de-assert its reset, as the hdmi node
  // of sun50i-h616.dtsi does for CLK_HDCP / CLK_BUS_HDCP / RST_BUS_HDCP.
  HDMI_HDCP_CLK_REG  = BIT(31);
  HDMI_HDCP_BGR_REG  = BIT(16) | BIT(0);
  udelay(10);

  // Take the PHY out of power-down (the "REXT" calibration resistors): linux
  // sun50i_hdmi_phy_init_h6() writes REXT_EN (bit 31) and 3 << 22.
  MEM(HDMI_PHY_BASE + 4) = 0x80000000;
  MEM(HDMI_PHY_BASE + 4) = 0x80c00000;
  udelay(2000);

  // HDMI frame composer timing, derived from default_timing (dw_hdmi.c
  // hdmi_av_composer(), "step B.1", which runs before the PHY).
  // The VS/HS/DE polarity bits describe the signals as the controller receives
  // them from the TCON, which drives them active high (h616_tcon_tv_init()).
  // The two registers are one pair: the composer's internal h/v counters track
  // the edges it is told about, so an inverted bit makes it request pixels
  // during blanking (TV_FIFO_UNDERFLOW) and sends the sink control codes in the
  // wrong intervals. 0x78 is what the H616 trace of the working stack ends at.
  uint8_t invidconf = HDMI_FC_INVIDCONF_DVI_MODEZ_HDMI_MODE
                    | HDMI_FC_INVIDCONF_IN_I_P_PROGRESSIVE
                    | HDMI_FC_INVIDCONF_DE_IN_POLARITY_ACTIVE_HIGH
                    | HDMI_FC_INVIDCONF_VSYNC_IN_POLARITY_ACTIVE_HIGH
                    | HDMI_FC_INVIDCONF_HSYNC_IN_POLARITY_ACTIVE_HIGH;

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

  // dw_hdmi.c dw_hdmi_enable_video_path() ("step B.3"), and the clock domains
  // of MC_CLKDIS come first here: its reset value gates every domain (the
  // dw_hdmi.c shadow starts at 0x7f), so without releasing them the PHY's
  // lock poll has no TMDS clock and audio_hdmi_init(), which runs right after
  // display_init(), finds no AUD clock either.
  HDMI_FC_CTRLDUR     = 12;
  HDMI_FC_EXCTRLDUR   = 32;
  HDMI_FC_EXCTRLSPAC  = 1;
  HDMI_FC_CH0PREAM    = 0x0b;
  HDMI_FC_CH1PREAM    = 0x16;
  HDMI_FC_CH2PREAM    = 0x21;
  HDMI_MC_FLOWCTRL    = HDMI_MC_FLOWCTRL_FEED_THROUGH_OFF_CSC_BYPASS;
  // dw_hdmi.c keeps a shadow of this register at 0x7f (all domains gated)
  // and dw_hdmi_enable_video_path() releases only the pixel, TMDS and - for
  // the audio that audio_hdmi_init() sets up right after display_init() -
  // AUD domains. Bit 6 is the documented HDCP bypass (databook 6.12.1: "When
  // active (1b), simultaneously bypasses HDCP"), the CSC is bypassed by
  // mc_flowctrl above, CEC is unused and the pixel repetition block is not in
  // the path, so those four clocks stay gated.
  HDMI_MC_CLKDIS      = HDMI_MC_CLKDIS_HDCPCLK_DISABLE
                      | HDMI_MC_CLKDIS_CECCLK_DISABLE
                      | HDMI_MC_CLKDIS_CSCCLK_DISABLE
                      | HDMI_MC_CLKDIS_PREPCLK_DISABLE;

  // The PHY words h616_hdmi_phy_setup() writes are only valid for the TMDS
  // character rate of the board's default mode (148.5 MHz covers 720p120 and
  // 1080p60). Every other rate needs its own mpll / current / symbol / level
  // settings (the sun50i_hdmi_phy tables in patches.drm), which are not
  // implemented here, so a board at another TMDS clock needs new PHY words.
  if (default_timing.pixelclock.typ != AWBM_BOARD_DISPLAY_PIXCLK_HZ)
    printf("warning: HDMI PHY is configured for %lu Hz TMDS, this mode needs %lu Hz\n",
           (unsigned long)AWBM_BOARD_DISPLAY_PIXCLK_HZ,
           (unsigned long)default_timing.pixelclock.typ);

  // dw_hdmi.c dw_hdmi_phy_init() runs the PHY power-down / reset / configure /
  // power-up sequence twice, so this does too; the second pass is what makes
  // the first pass' failures visible. PHY_STAT0 (databook 6.6.5) names the
  // state: bit0 TX_PHY_LOCK, bit1 HPD, bits 7:4 RX_SENSE, so "did not lock"
  // with bit1 clear means the link, not the PLL, is dead.
  if (!h616_hdmi_phy_setup() && !h616_hdmi_phy_setup())
    printf("warning: HDMI PHY did not lock, PHY_STAT0 0x%x\n",
           (unsigned)HDMI_PHY_STAT0);

  // Reset values that kill the picture with a locked link, fixed as
  // dw_hdmi.c hdmi_tx_hdcp_config() does: A_HDCPCFG1 bit1 = 0 encrypts the
  // stream with no HDCP handshake, A_VIDPOLCFG bit4 = 0 inverts the TCON's
  // active-high DE. A_HDCPCFG1 bit0 is an active-low, self-clearing HDCP
  // reset and stays set; ph2upshftenc (bit2) stays 0, the value dw_hdmi.c
  // leaves on this SoC.
  HDMI_A_HDCPCFG0  = HDMI_A_HDCPCFG0_BYPENCRYPTION_ENABLE
                   | HDMI_A_HDCPCFG0_RXDETECT_DISABLE;
  HDMI_A_HDCPCFG1  = HDMI_A_HDCPCFG1_ENCRYPTIONDISABLE_DISABLE
                   | HDMI_A_HDCPCFG1_SWRESET_MASK;
  HDMI_A_VIDPOLCFG = HDMI_A_VIDPOLCFG_DATAENPOL_ACTIVE_HIGH;

  // dw_hdmi_clear_overflow(): a one-cycle TMDS software reset and a fresh
  // write of an FC timing register, the workaround whose comment names
  // "Allwinner SoCs (v1.32a)"; mc_swrstzreq bit1 requires that FC write.
  HDMI_MC_SWRSTZ    = (uint8_t)~HDMI_MC_SWRSTZ_TMDSSWRST_REQ;
  HDMI_FC_INVIDCONF = invidconf;

  udelay(1000);

  return 0;
}

// DE33 mixer 0: the "top" (global) registers, the sub-engines, the blender
// and channel 0 (the "VI" channel) with its single layer. The frame buffer
// address itself is programmed by display_swap_buffers(), not here.
static void h616_de33_mixer_init(void)
{
  // 1) Clocks and reset of mixer 0 in the DE33 clock controller (DE_BASE +
  // 0x8000): 0x00 module gate, 0x04 bus gate, 0x08 RST_MIXER0 (1 =
  // de-asserted), 0x0c bits 3:0 mixer0-div. Enable the bus clock, then the
  // module clock, deassert the reset, and only then write the two undocumented
  // registers below. The parent "de" clock is PLL_DE / de_clk at 600 MHz / 1
  // (see h616_display_clocks_init()), so mixer0-div must be /1, i.e. 0.
  DE_SCLK_DIV    = 0;
  DE_HCLK_GATE  |= BIT(0);
  DE_AHB_RESET  |= BIT(0);
  DE_SCLK_GATE  |= BIT(0);
  DE33_CCU_UNKNOWN0 = 0;      // undocumented register (offset 0x24)
  DE33_CCU_UNKNOWN1 = 0xa980; // undocumented register (offset 0x28)

  // NOTE: DE_DE2TCON_MUX (DE clock offset 0x10) is a DE2/DE3 register; the DE33
  // has no TCON mux (the mixer -> TCON routing lives in TCON TOP), so it is
  // not touched here.

  // 2) Clear the blocks that are programmed below (they are undefined after a
  // warm boot) and disable the enhancement sub-engines.
  static const uint32_t de33_sub_engine_en[] = {
    DE33_EN_FCE,  DE33_EN_PEAK, DE33_EN_LCTI, DE33_EN_BLS,  DE33_EN_FCC,
    DE33_EN_DNS,  DE33_EN_DRC,  DE33_EN_FMT,  DE33_EN_CDC0, DE33_EN_CDC1
  };
  for (unsigned i = 0; i < sizeof(de33_sub_engine_en) / sizeof(de33_sub_engine_en[0]); ++i)
    *(volatile uint32_t *)(de33_sub_engine_en[i]) = 0;
  for (uint32_t addr = DE33_BLD_BASE; addr < DE33_BLD_BASE + 0x100; addr += 4)
    *(volatile uint32_t *)(addr) = 0;

  // 3) The "top" window at DE_BASE + 0x8100: enable the mixer, set its clock
  // (1) and program the mixer output size.
  DE_MIXER0_GLB_CTL  = BIT(0);
  DE_MIXER0_GLB_CLK  = 1;
  DE_MIXER0_GLB_SIZE = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // 4) Blender, "disp" window at DE_BASE + 0x280000 + 0x1000: black background
  // and fill color, the "DEF" blend mode (global alpha 0xff, per-layer alpha)
  // for all 4 pipelines, and all pipeline enables cleared.
  DE33_BLD_BKCOLOR     = DE33_BLEND_COLOR_BLACK;
  DE33_BLD_PIPE_CTL    = DE33_BLD_PIPE_CTL_FC_EN(0);
  DE33_BLD_FC_COLOR(0) = DE33_BLEND_COLOR_BLACK;
  for (int pipe = 0; pipe < 4; ++pipe)
    DE33_BLD_MODE(pipe) = DE33_BLD_MODE_DEF;
  // PIPE_CTL already holds only FC_EN(0), so no pipeline is enabled here.
  DE33_BLD_PREMUL = 0;   // no premultiplied source
  DE33_BLD_OUTCTL = 0;   // progressive (bit 1 = interlaced)

  // 5) Layer of channel 0 (the VI channel), geometry 1:1: the DE33 vi_scaler
  // is not implemented here and display_set_mode() enforces fb size == mode
  // size. A 1:1 RGB layer bypasses the scaler, and the VI channel's global
  // alpha lives in the FCC unit, not in the ATTR alpha field.
  DE33_FCC_GLOBAL_ALPHA = DE33_FCC_SET_GLOBAL_ALPHA(0xff);
  DE33_CSC_CTRL(0)      = 0;   // no color space conversion, the fb is RGB

  DE33_LAYER_ATTR(0)     = DE33_LAYER_ATTR_FMT(DE33_LAYER_FMT_XRGB8888)
                         | DE33_LAYER_ATTR_RGB;
  DE33_LAYER_SIZE(0)     = DE_SIZE(dsp.x, dsp.y);   // source size
  DE33_LAYER_OVL_SIZE(0) = DE_SIZE(dsp.x, dsp.y);   // "overlay" size, same
  DE33_LAYER_COOR(0)     = 0;                        // no source offset
  DE33_LAYER_PITCH0(0)   = dsp.fb_width * 4;         // bytes per line
  DE33_LAYER_L0ADDR(0)   = (uint32_t)(framebuffer1 + dsp.fb_width * dsp.ovy + dsp.ovx);
  DE33_LAYER_HDS_Y(0)    = 0;   // no coarse scaling
  DE33_LAYER_HDS_UV(0)   = 0;
  DE33_LAYER_VDS_Y(0)    = 0;
  DE33_LAYER_VDS_UV(0)   = 0;
  DE33_VS_CTRL(0)        = 0;   // vi_scaler disabled

  // 6) Blender geometry: COORD is the destination position, INSIZE the size
  // the pipeline delivers, OUTSIZE the mixer output size.
  DE33_BLD_COORD(0)  = 0;
  DE33_BLD_INSIZE(0) = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);
  DE33_BLD_OUTSIZE   = DE_SIZE(DISPLAY_PHYS_RES_X, DISPLAY_PHYS_RES_Y);

  // 7) Route channel 0 to pipeline 0 and enable layer and pipeline. Nothing
  // else switches a DE33 channel on, and no channel register is written:
  // linux's DE33 driver leaves PIPELINE_MODE at its reset value.
  DE33_BLD_ROUTE = 0;   // pipeline 0 <- channel 0, the other pipelines unrouted
  DE33_LAYER_ATTR(0) |= DE33_LAYER_ATTR_EN;
  DE33_BLD_PIPE_CTL |= DE33_BLD_PIPE_CTL_EN(0);

  // 9) Latch all double-buffered registers of the mixer (the global double
  // buffer register is at top + 0x10; see display_swap_buffers()).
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
    // BOARD-SPECIFIC (board.h): the board file supplies the whole default
    // mode. It has to match the TMDS rate that the HDMI PHY words in
    // h616_hdmi_init() are written for, so changing it needs new PHY words.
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
  // The clocks and the HDMI/TCON blocks are set up from the physical mode
  // here; the DE33 mixer needs the frame buffers, so it is initialized in
  // display_set_mode(), which startup() calls before it uses the vblank tick.
  h616_display_clocks_init();
  // TCON TOP routes mixer 0 to TCON_TV0, opens that path's clock gate and
  // selects the TCON feeding the HDMI input; h616_tcon_tv_init() then starts
  // the pixel clock and the syncs the HDMI controller receives. Both precede
  // h616_hdmi_init(), because that powers up the 3D TX PHY, configures it and
  // polls for TX_PHY_LOCK, and its PLL locks onto the TMDS character clock of
  // that pixel stream: linux enables the CRTC/TCON before the bridge chain
  // reaches dw_hdmi_phy_init().
  h616_tcon_top_init();
  h616_tcon_tv_init();
  h616_hdmi_init();
  if (1) {
#else
#error missing display initialization
#endif
    display_is_digital = 1;
    LCD0_GINT1         = LCD0_TICK_INT_LINE;
    // Arm this platform's tick interrupt (see display.h): a line interrupt at
    // the line GINT1 selects, once per frame. Writing 0 to GINT0 clears the
    // latched flags, and the enable goes in only after irq_enable(): the GIC
    // inputs here are edge-triggered, so the source must be seen to rise.
    LCD0_GINT0         = 0;
    irq_enable(LCD0_IRQ);
    LCD0_GINT0         = LCD0_TICK_INT_EN;
    return 0;
  } else {
    display_is_digital = 0;
    return -1;
  }
}

// Allocates the frame buffers and configures the display engine for the
// requested mode. The H3 scales to the HDMI resolution, the H616 does not.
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
    // The console is the only remote view of the pipeline, and a black
    // connector gives no feedback at all: the scan line has to advance (TCON
    // pixel clock alive), a set FIFO bit means the DE does not feed the TCON.
    {
      unsigned line1 = (unsigned)(LCD0_DEBUG_REG & LCD0_DEBUG_CURRENT_LINE);
      udelay(20000);
      unsigned line2 = (unsigned)(LCD0_DEBUG_REG & LCD0_DEBUG_CURRENT_LINE);
      printf("Display status: TCON line %u -> %u, GINT0 0x%x, FIFO underflow %d\n",
             line1, line2, (unsigned)LCD0_GINT0,
             (int)((LCD0_DEBUG_REG & LCD0_DEBUG_FIFO_UNDERFLOW) != 0));
      printf("Display status: mixer0 STS 0x%lx, PHY STAT0 0x%x, MC LOCKONCLOCK 0x%x\n",
             (unsigned long)DE_MIXER0_GLB_STS, (unsigned)HDMI_PHY_STAT0,
             (unsigned)HDMI_MC_LOCKONCLOCK);
      // The polarity pair (TCON IO_POL / FC INVIDCONF) and the clock dividers
      // are what produced "FIFO underflow 1" with a black connector.
      printf("Display pair: TCON IO_POL 0x%x CTL 0x%x GCTL 0x%x SRC_CTL 0x%x, "
             "FC INVIDCONF 0x%x A_VIDPOLCFG 0x%x, TCON0_CLK 0x%x HDMI0_CLK 0x%x\n",
             (unsigned)LCD0_TCON1_IO_POL, (unsigned)LCD0_TCON1_CTL,
             (unsigned)LCD0_GCTL, (unsigned)LCD0_TCON1_SRC_CTL,
             (unsigned)HDMI_FC_INVIDCONF, (unsigned)HDMI_A_VIDPOLCFG,
             (unsigned)TCON_TV0_CLK_REG, (unsigned)HDMI0_CLK_REG);
      printf("Display path: TCON_TOP sel 0x%x gate 0x%x, bld CTL 0x%x route 0x%x, "
             "layer ATTR 0x%x addr 0x%x pitch %u, mixer SIZE 0x%x\n",
             (unsigned)TCON_TOP_PORT_SEL, (unsigned)TCON_TOP_GATE_SRC,
             (unsigned)DE33_BLD_PIPE_CTL, (unsigned)DE33_BLD_ROUTE,
             (unsigned)DE33_LAYER_ATTR(0), (unsigned)DE33_LAYER_L0ADDR(0),
             (unsigned)DE33_LAYER_PITCH0(0), (unsigned)DE_MIXER0_GLB_SIZE);
      // The DE33 SCLK (module) gate decides whether the engine/disp windows
      // run at all: the top register file is reachable over the AHB (HCLK)
      // even when SCLK is off, so a working GLB_SIZE with a dead layer is the
      // signature of a missing module clock, not a bad address.
      printf("Display de33 ccu: SCLK 0x%x HCLK 0x%x RST 0x%x DIV 0x%x, "
             "GLB_CTL 0x%x GLB_SIZE 0x%x, fb 0x%x\n",
             (unsigned)DE_SCLK_GATE, (unsigned)DE_HCLK_GATE,
             (unsigned)DE_AHB_RESET, (unsigned)DE_SCLK_DIV,
             (unsigned)DE_MIXER0_GLB_CTL, (unsigned)DE_MIXER0_GLB_SIZE,
             (unsigned)framebuffer1);
      // A dead engine/disp window has one more cause than a missing mixer
      // clock: the SRAM C owner bit (the DE's line buffers) and the AHB
      // gate/reset of the whole DE block in front of every window.
      printf("Display sram: SRAM_C 0x%x (bit 24 = CPU), DE_CLK 0x%x DE_BGR 0x%x, "
             "TOP_BGR 0x%x\n",
             (unsigned)SYS_CFG_SRAM_C_CTRL, (unsigned)DE_CLK_REG,
             (unsigned)DE_BGR_REG, (unsigned)DISPLAY_IF_TOP_BGR_REG);
    }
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

  // The display engine reads the frame buffer from memory, so commit it first.
  mmu_flush_dcache_range((void *)display_visible_buffer, dsp.fb_bytes, MMU_DCACHE_CLEAN);

  if (display_is_digital) {
#ifdef AWBM_PLATFORM_h616
    // The DE33 VI layer's frame buffer address is a channel register, the
    // DE2 OVL_V window above does not exist in the DE33 engine window.
    DE33_LAYER_L0ADDR(0) =
      (uint32_t)(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
#else
    DE_MIXER0_OVL_V_TOP_LADD0(0) =
      (uint32_t)(display_active_buffer + dsp.fb_width * dsp.ovy + dsp.ovx);
#endif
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
    // buffer select. Writing BIT(0) latches all shadowed layer/blender
    // registers at the next refresh and clears itself, so no toggle is needed.
    DE_MIXER0_GLB_DBUFFER = BIT(0);
  }
  else
    tve_update_buffer();  // XXX: refactor
}

void display_clear_active_buffer(void)
{
  memset((void *)display_active_buffer, 0, dsp.fb_bytes);
}

// Coefficients for RT-WB fine scaling (1:1).
// XXX: downscaling needs different coefficients.
// H3-only: the H616's DE33 has no writeback block, so the table is not built
// there.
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
  // The DE33 of the H616 has no writeback block, so there is nothing here.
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
  // The H616 DE33 has no writeback block, so this stays a stub.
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
  // The H616 DE33 has no writeback block, so no frame ever arrives here.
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
  // gate clocks, assert reset (GCTRL bit 4)
  DE_WB_GCTRL = BIT(4);

  // turn off clocks
  DE_SCLK_GATE &= ~BIT(2);
  DE_HCLK_GATE &= ~BIT(2);
  DE_AHB_RESET &= ~BIT(2);
#endif
}
