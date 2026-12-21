// H616 (sun50i) display backend: the TCON TOP, TCON-TV0 and the DesignWare
// HDMI transmitter, plus the DE33-specific steps of the mixer 0 pipeline,
// which is set up by the shared code in display_de.c.
// Compiled for the H616 only; the shared frame buffer and mode handling is in
// display.c.

#include <stdint.h>
#include <stdio.h>   // printf

#include "audio.h"
#include "board.h"  // BOARD-SPECIFIC: H616 display pads, HDMI presence, default video mode
#include "ccu.h"
#include "display.h"
#include "system.h"
#include "util.h"

// The H616 display pipeline: DE33 mixer 0, channel 0 (the "VI" channel)
// with its single XRGB8888 layer and that layer's vi_scaler
//   -> TCON TOP -> TCON-TV0 (pixel clock from PLL_VIDEO0(1X))
//   -> DesignWare HDMI TX; its "HDMI 3D TX PHY" has no memory mapped
//      registers and is written over the controller's internal i2c master.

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

// The pixel clock is PLL_VIDEO0(1X) / (FACTOR_M + 1), and PLL_VIDEO0(1X) is
// 6 MHz * N / M (4X = 24 MHz * N / M, 1X = 4X / 4). Pick N (12..255, the
// manual requires PLL_FACTOR_N >= 11), M (1..2) and the TCON/HDMI divider D
// (1..16) so that lands as close as possible to the mode's pixel clock,
// keeping the VCO 24 MHz * N / M inside the manual's range (Table 3-2: 4X
// stable from 252 MHz, operating up to 2.4 GHz). Returns D; *setting gets the
// PLL_VIDEO0_CTRL_REG value with bit 0 (the "test only" output divider) clear,
// as in the 1188 MHz VCO the board's 1080p60 default computes to
// (0x80006202: N = 99, M = 2, D = 2 -> 148.5 MHz).
static unsigned int h616_pixclk_config(uint32_t pixclk, uint32_t *setting)
{
  if (pixclk == 0)
    pixclk = 148500000;
  if (pixclk > 600000000)
    pixclk = 600000000;

  uint64_t best_err = ~0ULL;
  unsigned int best_d = 2, best_n = 99, best_m = 2;

  for (unsigned int d = 1; d <= 16; ++d) {
    for (unsigned int m = 1; m <= 2; ++m) {
      uint64_t n = ((uint64_t)pixclk * d * m + 3000000) / 6000000;
      if (n < 12)
        n = 12;
      if (n > 255)
        n = 255;
      uint64_t vco = 24000000ULL * n / m;
      if (vco < 252000000ULL || vco > 2400000000ULL)
        continue;
      uint64_t actual = 6000000ULL * n / m / d;
      uint64_t err = actual > pixclk ? actual - pixclk : pixclk - actual;
      if (err < best_err) {
        best_err = err;
        best_d = d;
        best_n = n;
        best_m = m;
      }
    }
  }

  *setting = BIT(31) | ((best_n - 1) << 8) | ((best_m - 1) << 1);
  return best_d;
}

// h616_pixclk_compute() derives both from the current default_timing; the PLL
// enable (h616_display_clocks_init) and the TCON-TV0 / HDMI0 dividers read
// them, so it runs before any of those.
static uint32_t h616_pll_video0_reg;
static unsigned int h616_pixclk_m_field;

static void h616_pixclk_compute(void)
{
  h616_pixclk_m_field =
      h616_pixclk_config(default_timing.pixelclock.typ, &h616_pll_video0_reg) - 1;
}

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

  h616_pixclk_compute();
  h616_pll_enable(PLL_VIDEO0_CTRL_REG, h616_pll_video0_reg, "PLL_VIDEO0");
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
// comment at the TCON_TOP_* macros. The reference kernel clears both
// registers first, then sets only the fields it needs; the reset values are
// reportedly non-zero on H6, which is why the raw write is done here too.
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

  TCON_TV0_CLK_REG = BIT(31) | h616_pixclk_m_field;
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

// The DWC 3D TX PHY's analog words are tabulated per TMDS character rate
// (Linux sun8i_hdmi_phy.c, the sun50i_h616_mpll_cfg / _cur_ctr / _phy_config
// tables, which share these rate keys and are merged here). The lookup takes
// the first row whose rate is >= the clock, like Linux's
// hdmi_phy_configure_dwc_hdmi_3d_tx() loop; above the table the 594 MHz row
// is the closest fit.
struct h616_phy_row {
  unsigned int tmds;
  unsigned int cpce;   // HDMI_3D_TX_PHY_CPCE_CTRL
  unsigned int gmp;    // HDMI_3D_TX_PHY_GMPCTRL
  unsigned int curr;   // HDMI_3D_TX_PHY_CURRCTRL
  unsigned int term;   // HDMI_3D_TX_PHY_TXTERM
  unsigned int sym;    // HDMI_3D_TX_PHY_CKSYMTXCTRL
  unsigned int vlev;   // HDMI_3D_TX_PHY_VLEVCTRL
};

static const struct h616_phy_row h616_phy_rows[] = {
  {  27000000, 0x00b3, 0x0003, 0x0012, 0x0007, 0x8009, 0x02b0 },
  {  74250000, 0x0072, 0x0003, 0x0013, 0x0004, 0x8019, 0x0290 },
  { 148500000, 0x0051, 0x0003, 0x0019, 0x0004, 0x8019, 0x0290 },
  { 297000000, 0x0040, 0x0003, 0x0019, 0x0004, 0x8039, 0x022b },
  { 594000000, 0x1a40, 0x0003, 0x0010, 0x0000, 0x8029, 0x008a },
};

static const struct h616_phy_row *h616_phy_row_for(uint32_t clock)
{
  const unsigned n = sizeof(h616_phy_rows) / sizeof(h616_phy_rows[0]);

  for (unsigned int i = 0; i < n; ++i)
    if (clock <= h616_phy_rows[i].tmds)
      return &h616_phy_rows[i];

  return &h616_phy_rows[n - 1];
}

// Power-cycle the HDMI 3D TX PHY, reset it and write its configuration
// through the HDMI controller's i2c master. Returns non-zero when the PHY
// reported TX_PHY_LOCK.
static int h616_hdmi_phy_setup(void)
{
  const struct h616_phy_row *row =
      h616_phy_row_for(default_timing.pixelclock.typ);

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

  // PHY configuration words for the mode's TMDS character rate.
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CPCE_CTRL,     row->cpce);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_GMPCTRL,       row->gmp);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CURRCTRL,      row->curr);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_PLLPHBYCTRL,   0x0000);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_MSM_CTRL,      HDMI_3D_TX_PHY_MSM_CTRL_CKO_SEL_FB_CLK);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_TXTERM,        row->term);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CKSYMTXCTRL,   row->sym);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_VLEVCTRL,      row->vlev);
  h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_CKCALCTRL,     0x8000);
  // The 594 MHz row also switches the MSM clock source (Linux dw-hdmi.c).
  if (row->tmds == 594000000)
    h616_hdmi_phy_i2c_send(HDMI_3D_TX_PHY_MSM_CTRL,    0x8006);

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
  HDMI0_CLK_REG      = BIT(31) | h616_pixclk_m_field;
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

  // The PHY words follow the mode's TMDS character rate (the sun50i_h616
  // tables, via h616_phy_row_for()); the 594 MHz row is the table's top rate.
  if (default_timing.pixelclock.typ > 594000000)
    printf("warning: %lu Hz TMDS exceeds the HDMI PHY table, using its 594 MHz setting\n",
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

// The DE33-specific steps of the shared mixer 0 setup in display_de.c. The
// frame buffer address itself is programmed by display_swap_buffers(), not
// there.

void de_hw_clocks_pre(void)
{
  // Quiesce mixer 0 first, so that a warm boot leaves no half-configured
  // windows behind the erase below.
  DE_MIXER0_GLB_CTL = 0;
  DE_MIXER0_GLB_CLK = 0;
  DE_AHB_RESET     &= ~BIT(0);
  DE_SCLK_GATE     &= ~BIT(0);
  DE_HCLK_GATE     &= ~BIT(0);
  udelay(100);
  // The parent "de" clock is PLL_DE with de_clk /1 at 600 MHz
  // (h616_display_clocks_init()), so mixer0-div has to be /1 = 0 before the
  // module clock is enabled.
  DE_SCLK_DIV = 0;

  // The shared code's DE_DE2TCON_MUX (clock offset 0x10) is a DE2/DE3
  // register: the DE33 has no TCON mux, its mixer -> TCON routing lives in
  // TCON TOP, so nothing is done here.
}

void de_hw_clocks_post(void)
{
  // Undocumented DE33 CCU registers (offsets 0x24, 0x28); written once the
  // clocks run.
  DE33_CCU_UNKNOWN0 = 0;
  DE33_CCU_UNKNOWN1 = 0xa980;
}

void de_hw_extra_reset(void)
{
  // What the shared erase of the mixer window does not reach: the enhancement
  // sub-engines, and the blender, which sits in the separate "disp" window at
  // DE_BASE + 0x280000 + 0x1000.
  static const uint32_t de33_sub_engine_en[] = {
    DE33_EN_FCE,  DE33_EN_PEAK, DE33_EN_LCTI, DE33_EN_BLS,  DE33_EN_FCC,
    DE33_EN_DNS,  DE33_EN_DRC,  DE33_EN_FMT,  DE33_EN_CDC0, DE33_EN_CDC1
  };
  for (unsigned i = 0; i < sizeof(de33_sub_engine_en) / sizeof(de33_sub_engine_en[0]); ++i)
    *(volatile uint32_t *)(de33_sub_engine_en[i]) = 0;
  for (uint32_t addr = DE_MIXER0_BLD; addr < DE_MIXER0_BLD + 0x100; addr += 4)
    *(volatile uint32_t *)(addr) = 0;
}

void de_hw_mixer_clk(void)
{
  // The "top" window's mixer clock enable, which the DE2 does not have.
  DE_MIXER0_GLB_CLK = 1;
}

void de_hw_channel_extra(void)
{
  // A DE33's VI channel global alpha lives in the FCC unit, not in the layer
  // ATTR alpha field; the CSC stays off, the frame buffer is RGB.
  DE33_FCC_GLOBAL_ALPHA = DE33_FCC_SET_GLOBAL_ALPHA(0xff);
  DE33_CSC_CTRL(0)      = 0;
}

int display_hw_init(void)
{
  // A board with no HDMI socket has no digital sink: report failure so
  // startup() falls back to the TV encoder (CVBS) rather than bringing up an
  // HDMI pipeline that nothing is connected to.
  if (!AWBM_BOARD_HAS_HDMI)
    return -1;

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
  // h616_hdmi_init() resets the controller, wiping the audio config an
  // earlier audio_hdmi_init() programmed (N goes to 0, the sink mutes);
  // restore it so an application's display_init() keeps the sound alive.
  audio_hdmi_reinit();

  return 0;
}

void display_hw_default_mode(void)
{
  // BOARD-SPECIFIC (board.h): the board file supplies the whole default
  // mode; display_hw_init() derives the PLL_VIDEO0 word, the TCON/HDMI
  // dividers and the HDMI PHY words from its pixel clock.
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
}

void display_hw_mixer_init(void)
{
  display_de_init();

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
           (unsigned)DE_MIXER0_BLD_FILL_COLOR_CTL, (unsigned)DE_MIXER0_BLD_CH_RTCTL,
           (unsigned)DE_MIXER0_OVL_V_ATTCTL(0), (unsigned)DE_MIXER0_OVL_V_TOP_LADD0(0),
           (unsigned)DE_MIXER0_OVL_V_PITCH0(0), (unsigned)DE_MIXER0_GLB_SIZE);
    // The scaler is what turns a small frame buffer into a full screen: CTRL
    // bit 0 must be set and the out/in pair must match mode/layer size.
    printf("Display scaler: CTRL 0x%x out 0x%x in 0x%x, layer size 0x%x\n",
           (unsigned)DE_MIXER0_VS_CTRL, (unsigned)DE_MIXER0_VS_OUT_SIZE,
           (unsigned)DE_MIXER0_VS_Y_SIZE, (unsigned)DE_MIXER0_OVL_V_MBSIZE(0));
    // The DE33 SCLK (module) gate decides whether the engine/disp windows
    // run at all: the top register file is reachable over the AHB (HCLK)
    // even when SCLK is off, so a working GLB_SIZE with a dead layer is the
    // signature of a missing module clock, not a bad address.
    printf("Display de33 ccu: SCLK 0x%x HCLK 0x%x RST 0x%x DIV 0x%x, "
           "GLB_CTL 0x%x GLB_SIZE 0x%x, fb 0x%x\n",
           (unsigned)DE_SCLK_GATE, (unsigned)DE_HCLK_GATE,
           (unsigned)DE_AHB_RESET, (unsigned)DE_SCLK_DIV,
           (unsigned)DE_MIXER0_GLB_CTL, (unsigned)DE_MIXER0_GLB_SIZE,
           (unsigned)display_active_buffer);
    // A dead engine/disp window has one more cause than a missing mixer
    // clock: the SRAM C owner bit (the DE's line buffers) and the AHB
    // gate/reset of the whole DE block in front of every window.
    printf("Display sram: SRAM_C 0x%x (bit 24 = CPU), DE_CLK 0x%x DE_BGR 0x%x, "
           "TOP_BGR 0x%x\n",
           (unsigned)SYS_CFG_SRAM_C_CTRL, (unsigned)DE_CLK_REG,
           (unsigned)DE_BGR_REG, (unsigned)DISPLAY_IF_TOP_BGR_REG);
  }
}

// The DE33 has no writeback block, so the frame grabber stays a stub.

void display_capture_init(int x, int y)
{
  (void)x;
  (void)y;
}

void display_capture_set_out_bufs(void *luma_buf, void *chroma_buf)
{
  (void)luma_buf;
  (void)chroma_buf;
}

void display_capture_kick(void)
{
}

int display_capture_frame_ready(void **luma, void **chroma)
{
  (void)luma;
  (void)chroma;
  return 0;
}

void display_capture_ack_frame(void)
{
}

void display_capture_stop(void)
{
}
