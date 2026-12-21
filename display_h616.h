// H616 (sun50i) display hardware: TCON TOP + TCON_TV0, the HDMI controller,
// and the DE33 display engine (top / engine / disp windows).
// Included by display.h for the H616 build only.

#ifndef __DISPLAY_H616_H__
#define __DISPLAY_H616_H__

#include <stdint.h>
#include "util.h"  // MEM(), BIT()

#define HDMI_BASE     0x06000000

// LCD/TCON: the HDMI path runs on TCON_TV0 at 0x06515000.
#define LCD0_BASE 0x06515000
#define LCD1_BASE 0x06516000

// TCON_TV0. Its display output comes from channel 1, i.e. the TCON1_*
// register block, so the LCD0_TCON1_* macros in display.h are the ones the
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

// TCON_TV1 (LCD1_BASE), the TCON that feeds the TV encoder instead of the
// HDMI transmitter. Same register layout as TCON_TV0; display.h already has
// the LCD1_GCTL / GINT0 / GINT1 / TCON1_CTL / TCON1_BASIC0..5 macros, the
// ones below are the H616 additions (data source, pad polarity/enable and the
// debug register). The TCON output goes to the TVE internally, so the pad
// select / IOMAP bits of LCD0_GCTL do not apply here.
#define LCD1_TCON1_SRC_CTL        MEM(LCD1_BASE + 0x040)
#define LCD1_TCON1_IO_POL         MEM(LCD1_BASE + 0x088)
#define LCD1_TCON1_IO_TRI         MEM(LCD1_BASE + 0x08C)
#define LCD1_DEBUG_REG            MEM(LCD1_BASE + 0x0FC)
#define LCD1_DEBUG_FIFO_UNDERFLOW BIT(30)
#define LCD1_DEBUG_CURRENT_LINE   0xfff
// TV_BASIC0/1/2 (manual 7.1.6.8..10): bits 27:16 XI/LS_XO/TV_XO "source width
// is X+1", bits 11:0 YI/LS_YO/TV_YO "source height is Y+1". This is the mirror
// image of the DE's size registers (DE_SIZE = linux's SUN8I_MIXER_SIZE, H in
// the high half); linux's SUN4I_TCON1_BASIC0_X/_Y and this repository's
// working H3 h3_lcd.c LCDC_X/LCDC_Y use the same X-high layout as here.
// Feeding the DE order to the TCON makes it expect 1080 pixels per line while
// the DE33 sends 1920 -> TV_FIFO_UNDERFLOW.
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
// observed to be cleared by the acknowledge in interrupts_h616.c. The line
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
// 3 = TCON_TV1; an HDMI-capable TCON has to be index 2 or 3. The H616 manual
// has no TCON TOP section at all, this layout is the one the reference
// kernel's H616 machine uses (tcon_top compatible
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

// The H616's HDMI stream runs through TCON_TV0 (0x06515000), whose interrupt
// is GIC_SPI 66 (linux sun50i-h616.dtsi: lcd-controller@6515000). irq_enable()
// numbers an interrupt by its GIC index (SPI + 32; the H3's 118 = SPI 86),
// so this is 98 - the H616 manual's interrupt-table row for TCON_TV0.
#define LCD0_IRQ 98
#define LCD1_IRQ 99

// DE33 clock controller: the DE2's clock block at DE_BASE is the H616's "ccu"
// window at DE_BASE + 0x8000.
#define DE_CLOCK_BASE		      (DE_BASE + 0x8000)

// DE33: the mixer register file is spread over the windows below. DE_MIXER0
// is the "engine" window, at the same numeric address as the DE2's mixer 0.
#define DE_MIXER0		      (DE_BASE + 0x100000)
// "top" (global) and "disp" (blender) windows of the DE33.
#define DE33_TOP_BASE		      (DE_BASE + 0x008100)
#define DE33_DISP_BASE	      (DE_BASE + 0x280000)

// DE33 "top" module = the global registers, not the start of the DE block.
// The size and the DBuffer register swapped places versus the DE2, and the DE33
// has a mixer clock enable that the DE2 does not have.
#define DE_MIXER0_GLB		      DE33_TOP_BASE
#define DE_GLB_DBUFFER_OFF	      0x010
#define DE_GLB_SIZE_OFF               0x008
#define DE_MIXER0_GLB_CLK             MEM(DE_MIXER0_GLB + 0x00C)

// ---------------------------------------------------------------------------
// DE33 specifics. The register file is spread over several windows:
//   ccu   : DE_BASE + 0x8000     clock gates, resets, dividers
//   top   : DE_BASE + 0x8100     global control/size/clock/DBuffer
//   engine: DE_BASE + 0x100000   channels, layers, CSCs, scalers
//   disp  : DE_BASE + 0x280000   the blender block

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
// the engine window; its slot map is {0, 6, 7, 8}, so the slot of channel n is
// at map[n] * 0x20000. Inside a slot: +0x1000 layer, +0x1100 channel, +0x4000
// vi_scaler, and the CSC 0x200 below the layer. This framework uses channel 0
// (the VI channel), whose layer, scaler and blender registers carry the shared
// names in display.h.
#define DE33_CH_MAP(n)                ((n) == 0 ? 0 : (n) + 5) // {0,6,7,8}
#define DE33_CH_BLOCK(n)              (DE_MIXER0 + DE33_CH_MAP(n) * 0x20000)
#define DE33_LAYER_BASE(n)            (DE33_CH_BLOCK(n) + 0x1000)
#define DE33_CSC_BASE(n)              (DE33_LAYER_BASE(n) - 0x200)
#define DE_MIXER0_OVL_V	              DE33_LAYER_BASE(0)
#define DE_MIXER0_VS_BASE	      (DE33_LAYER_BASE(0) + 0x3000)
#define DE_MIXER0_BLD	              (DE33_DISP_BASE + 0x1000)
// The DE33's VI layer wants XRGB8888 (4 in the DE2's format numbering), where
// the DE2 gets along with format 0 (ARGB8888) because its VI layer ignores
// the alpha byte.
#define DE_LAYER_FMT_XRGB8888	      (4 << 8)

// The CSC of the VI channel; it converts YCbCr input, and the frame buffer
// here is RGB, so it stays disabled.
#define DE33_CSC_CTRL(n)              MEM(DE33_CSC_BASE(n) + 0x000)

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

#endif // __DISPLAY_H616_H__
