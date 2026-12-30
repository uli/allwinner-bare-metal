// H616 EMAC network driver.
//
// The H616 EMAC (Allwinner H616 User Manual V1.0, chapter 6) is driven
// through a descriptor ring; a "SYS_CFG" syscon register selects how the MAC
// is wired to a PHY. Supported:
//
//  - EMAC0 + an external PHY behind the RGMII interface (the pads are on
//    Port I, function select 2, PI0..PI16 - the OrangePi Zero2),
//  - EMAC1 + an external PHY behind the RMII interface (the pads are on
//    Port A, function select 2, PA0..PA9 - the X96Q), and
//  - EMAC1 + the SoC's built-in 100 MBit EPHY (the AC300 of the H616/H618
//    package, manual 6.1: "EMAC1 ... embedded with 100M EPHY"): a clause 22
//    PHY at a strapped MDIO address, powered down until a power-up sequence
//    has run over MDIO to its system registers at 16 + the address (AC300
//    manual 4.2, CFG_ADR = 16 + PHY_ADR; never to the address itself, where
//    register 00h is the PHY's BMCR).
//
// The instance, its pads and the interface are board data (board.h), so the
// MDIO scan only ever runs on the bus the board wires up.
// AWBM_BOARD_EMAC_USE_INTERNAL_PHY makes the driver take the internal-PHY
// path instead of scanning the bus for a stranger: the internal syscon
// config, the EPHY's power-up sequence over MDIO, and a probe of its
// strapped address.
//
// This driver is written for a polling loop: interrupts are not used.
//
// The EMAC block is clocked from the AHB bus clock (manual 6.1); the 25 MHz
// reference for an external PHY is the CCU's EPHY_25M clock (PLL_PERI0(1X)
// / 24, PLL_PERI0 = 24 MHz from the oscillator).

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "system.h"  // sys_get_msec(), udelay()
#include <util.h>

#include "ccu.h"
#include "ports.h"
#include "board.h"  // BOARD-SPECIFIC: PHY address, RGMII delays, MAC address
#include "emac_h616.h"
#include "axp305.h"

// The CCU clock and reset control of the EMAC block (manual 3.3.5.151 and
// 3.3.5.152).
#define EPHY_25M_CLK_REG MEM(CCU_BASE + 0x0970)  // 31 SCLK_GATING, 30 PLL_PERI0_GATING
#define EMAC_BGR_REG MEM(CCU_BASE + 0x097c)
#define EMAC1_RST BIT(17)
#define EMAC0_RST BIT(16)  // 1 = de-asserted
#define EMAC1_AHB_GATING BIT(1)
#define EMAC0_AHB_GATING BIT(0)  // 1 = clock passes
// Settle time after the block reset edge; the vendor gmac driver's probe
// waits msleep(800) after asserting/deasserting RST_BUS_EMACn before it
// touches any MAC register, so match that.
#define EMAC_RESET_SETTLE_US (800 * 1000)

// Security ID (eFuse) block. On the H616/H618 the eFuse words are plain
// direct reads at SID_BASE + 0x200 (Linux's sunxi_sid driver: value_offset
// 0x200, size 0x100, no register readout; u-boot reads 0x03006200 the same
// way). The PRCTL/RDKEY register readout at +0x40/+0x60 is an H3-only
// workaround - on this SoC +0x200 is the first eFuse word, not a control
// register, so it must never be written.
#define SID_BASE 0x03006000
#define SID_WORD(n) MEM(SID_BASE + 0x200 + 4 * (n))

// The 11 bit BUF_SIZE field of a descriptor is limited to 2047 bytes, so a
// network MTU of 1500 bytes always fits into a single descriptor.
#define EMAC_NUM_DESC 32
#define EMAC_BUFSZ 2048
#define EMAC_MAX_FRAME 2048

// BOARD-SPECIFIC (board.h). The delay chains of the MAC, in 100 ps taps; the
// TX field is 3 bits wide and the RX field 5, and the values come from the
// board's tx-delay-ps / rx-delay-ps data. They are written for every
// interface: at 25 MHz (RMII) they are below the resolution that matters, and
// on an MII link a board leaves them at 0.
#define EMAC_RGMII_TX_DELAY_TAPS AWBM_BOARD_EMAC_TX_DELAY_TAPS
#define EMAC_RGMII_RX_DELAY_TAPS AWBM_BOARD_EMAC_RX_DELAY_TAPS
#if EMAC_RGMII_TX_DELAY_TAPS > EMAC_ETXDC_MAX
#error "AWBM_BOARD_EMAC_TX_DELAY_TAPS exceeds the 3 bit TX delay field"
#endif
#if EMAC_RGMII_RX_DELAY_TAPS > EMAC_ERXDC_MAX
#error "AWBM_BOARD_EMAC_RX_DELAY_TAPS exceeds the 5 bit RX delay field"
#endif
// The MDIO address the PHY is expected on; -1 means "scan the whole bus".
#define EMAC_PHY_ADDRESS AWBM_BOARD_EMAC_PHY_ADDRESS
// The dts "phy-mode" of the board, one of AWBM_BOARD_EMAC_PHY_MODE_*. It
// decides how the SYS_CFG register describes the interface to the MAC, and
// for RGMII also whether the PHY has to add the clock/data delay itself.
#define EMAC_PHY_MODE AWBM_BOARD_EMAC_PHY_MODE
#if (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_RGMII) &&     \
    (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID) &&  \
    (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID) &&\
    (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID) &&\
    (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_RMII) &&      \
    (EMAC_PHY_MODE != AWBM_BOARD_EMAC_PHY_MODE_MII)
#error "AWBM_BOARD_EMAC_PHY_MODE must be one of the AWBM_BOARD_EMAC_PHY_MODE_* values"
#endif
// RGMII in any of its four flavours is the only interface with delay cells
// at either end, so the PHY-mode-based decision below applies to it only.
#define EMAC_IS_RGMII                                          \
  ((EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII) ||        \
   (EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID) ||     \
   (EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID) ||   \
   (EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID))

// BOARD-SPECIFIC (board.h): the RGMII clock delay is added *either* by the
// MAC (the taps above) *or* by the PHY's internal delay cells, and the
// board's PHY mode decides which - enabling both puts the link out of
// spec at 1 GBit/s. AWBM_BOARD_EMAC_PHY_RGMII_DELAYS = -1 takes the answer
// from the PHY mode above, 0 and 1 force it.
#if AWBM_BOARD_EMAC_PHY_RGMII_DELAYS == 0
#define EMAC_PHY_DELAY_TX 0
#define EMAC_PHY_DELAY_RX 0
#elif AWBM_BOARD_EMAC_PHY_RGMII_DELAYS == 1
#define EMAC_PHY_DELAY_TX 1
#define EMAC_PHY_DELAY_RX 1
#elif AWBM_BOARD_EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII
#define EMAC_PHY_DELAY_TX 0  // "rgmii": the MAC delays, the PHY does not
#define EMAC_PHY_DELAY_RX 0
#elif AWBM_BOARD_EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_ID
#define EMAC_PHY_DELAY_TX 1
#define EMAC_PHY_DELAY_RX 1
#elif AWBM_BOARD_EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_TXID
#define EMAC_PHY_DELAY_TX 1
#define EMAC_PHY_DELAY_RX 0
#elif AWBM_BOARD_EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RGMII_RXID
#define EMAC_PHY_DELAY_TX 0
#define EMAC_PHY_DELAY_RX 1
#else
// "rmii" and "mii" have no RGMII delay cells at either end (a 100 MBit PHY
// behind an RMII bus has no such registers at all), so both cells stay off.
// A PHY mode that is not one of the listed values is a hard error above.
#define EMAC_PHY_DELAY_TX 0
#define EMAC_PHY_DELAY_RX 0
#endif
// BOARD-SPECIFIC (board.h): the syscon clock inverters (bits 4 / 3), the
// reference clock the PHY is fed with, the XMII_SEL bit and the layout of
// the PHY's delay registers. See the comments in board.h.
#define EMAC_INVERT_TX_CLOCK AWBM_BOARD_EMAC_INVERT_TX_CLOCK
#define EMAC_INVERT_RX_CLOCK AWBM_BOARD_EMAC_INVERT_RX_CLOCK
#define EMAC_SUPPLY_25MHZ AWBM_BOARD_EMAC_SUPPLY_25MHZ
#define EMAC_REF_IS_24MHZ AWBM_BOARD_EMAC_REF_IS_24MHZ
#define EMAC_XMII_EXTERNAL AWBM_BOARD_EMAC_XMII_EXTERNAL
#define EMAC_PHY_DELAY_REGS AWBM_BOARD_EMAC_PHY_DELAY_REGS
// EMAC instance (board.h): 0 = the pads on Port I, 1 = the pads on Port A.
// The instance also picks the SYS_CFG register that carries its interface
// settings: index * 4 past the base offset 0x30.
#define EMAC_INSTANCE AWBM_BOARD_EMAC_INSTANCE
#if EMAC_INSTANCE == 1
#define EMAC_SYSCON_REG EMAC_EPHY_CLK_REG1
#define EMAC_SYSCON_OFFSET 0x34
#else
#define EMAC_SYSCON_REG EMAC_EPHY_CLK_REG0
#define EMAC_SYSCON_OFFSET 0x30
#endif
// BOARD-SPECIFIC (board.h): the pad group of the MAC's data / MDIO signals
// and its drive strength, and the reference clock output pin, which is muxed
// only when the board is supplied from the SoC (EMAC_SUPPLY_25MHZ below).
#define EMAC_PIN_PORT AWBM_BOARD_EMAC_PIN_PORT
#define EMAC_PIN_FIRST AWBM_BOARD_EMAC_PIN_FIRST
#define EMAC_PIN_LAST AWBM_BOARD_EMAC_PIN_LAST
#define EMAC_PIN_MUX AWBM_BOARD_EMAC_PIN_MUX
#define EMAC_PIN_DRIVE AWBM_BOARD_EMAC_PIN_DRIVE
#define EMAC_REF_CLK_PIN_PORT AWBM_BOARD_EMAC_REF_CLK_PIN_PORT
#define EMAC_REF_CLK_PIN AWBM_BOARD_EMAC_REF_CLK_PIN
// 1 = the board's PHY is the SoC's built-in EPHY: skip the MDIO scan and run
// the internal-PHY path (syscon config + the EPHY's power-up sequence). The
// H6's "internal PHY" is the co-packaged AC200 chip instead; the H616/H618
// embed the AC300 EPHY in the die (manual 6.1), so the knob is off by
// default and only the boards whose PHY is the built-in one set it.
#define EMAC_FALL_BACK_TO_INTERNAL_PHY AWBM_BOARD_EMAC_USE_INTERNAL_PHY

// BOARD-SPECIFIC (board.h): the I2C address of the co-processor that hosts
// the EPHY (the X-Powers AC200). 0 = power the EPHY up over MDIO (the H616's
// on-die AC300); nonzero = the AC200's I2C power-up over TWI3. Unlike the
// other EMAC knobs this one defaults to 0 here, so boards without an AC200
// need not define it.
#ifndef AWBM_BOARD_EMAC_EPHY_I2C_ADDR
#define AWBM_BOARD_EMAC_EPHY_I2C_ADDR 0
#endif
#define EMAC_EPHY_I2C_ADDR AWBM_BOARD_EMAC_EPHY_I2C_ADDR

// BOARD-SPECIFIC (board.h): 1 = the EPHY's analog rail is the AXP305 PMIC's
// ALDO1 on the R-domain RSB bus, whose enable bit is OTP-customizable and can
// be off at power-up; the driver then turns it on before the AC300 MDIO
// power-up. Defaults to 0, so boards that do not need it need not define it.
#ifndef AWBM_BOARD_EMAC_EPHY_PMIC_ALDO1
#define AWBM_BOARD_EMAC_EPHY_PMIC_ALDO1 0
#endif
#define EMAC_EPHY_PMIC_ALDO1 AWBM_BOARD_EMAC_EPHY_PMIC_ALDO1

// Diagnostic switch (board.h): 1 = run emac_diag_ac300() before the network
// init, which drives the EMAC1 built-in AC300 EPHY on a board whose Ethernet
// hangs on another instance (the OrangePi Zero2), so the power-up sequence
// can be validated on real silicon. Off by default.
#ifndef AWBM_EMAC_AC300_DIAG
#define AWBM_EMAC_AC300_DIAG 0
#endif

// No MDIO for the internal PHY.
#define PHY_NO_MDIO 0xff

// The DMA engine reads and writes all of this, so it has to live in the
// non-cacheable area (the linker places the "UNCACHED" section at
// 0x41000000, which mmu_h616.c maps non-cacheable).
uint32_t emac_base = EMAC0_BASE;

static volatile struct emac_desc
    tx_desc[EMAC_NUM_DESC] __attribute__((section("UNCACHED"), aligned(64)));
static volatile struct emac_desc
    rx_desc[EMAC_NUM_DESC] __attribute__((section("UNCACHED"), aligned(64)));
static uint8_t
    tx_buf[EMAC_NUM_DESC][EMAC_BUFSZ] __attribute__((section("UNCACHED"), aligned(64)));
static uint8_t
    rx_buf[EMAC_NUM_DESC][EMAC_BUFSZ] __attribute__((section("UNCACHED"), aligned(64)));
// Received frames are copied out of the DMA buffers into this buffer before
// they are handed to the caller, which lets the DMA ring run freely and
// keeps the caller's view of the frame stable until the next call.
static uint8_t rx_frame[EMAC_MAX_FRAME] __attribute__((section("UNCACHED"), aligned(64)));

static int tx_index;
static int rx_index;
static bool phy_is_internal;
static int phy_addr = PHY_NO_MDIO;
static uint32_t phy_id;
static bool link_up;
static int link_speed;
static bool link_duplex;

// -----------------------------------------------------------------------------
// pins
// -----------------------------------------------------------------------------

static void emac_init_pins(void)
{
  // BOARD-SPECIFIC (board.h): the pad group of the MAC's interface, as the
  // dts's pin-control group names it. On the OrangePi Zero2 that is EMAC0's
  // group on Port I: PI0 is "RXD3", which carries the receive data clock on
  // this SoC, so it must not be skipped, as the H3 driver does for its RXD3.
  // On the X96Q it is EMAC1's "rmii_pins" group, PA0..PA9, whose last two
  // pins are EMDC / EMDIO.
  for (int pin = EMAC_PIN_FIRST; pin <= EMAC_PIN_LAST; pin++)
  {
    set_pin_mode(EMAC_PIN_PORT, pin, EMAC_PIN_MUX);
#if EMAC_PIN_DRIVE
    // The dts's drive-strength; 0 leaves the reset value (20 mA).
    set_pin_drive(EMAC_PIN_PORT, pin, EMAC_PIN_DRIVE);
#endif
  }
#if EMAC_SUPPLY_25MHZ
  // BOARD-SPECIFIC (board.h): the 25 MHz reference clock output that feeds
  // the PHY on the OrangePi Zero2, EMAC0_EPHY_CLK on PI16. A board whose PHY
  // has its own crystal (the X96Q) leaves that pin alone, and the internal
  // PHY never needs it either. The dts group carries the same drive-strength
  // as the data pins.
  set_pin_mode(EMAC_REF_CLK_PIN_PORT, EMAC_REF_CLK_PIN, EMAC_PIN_MUX);
#if EMAC_PIN_DRIVE
  set_pin_drive(EMAC_REF_CLK_PIN_PORT, EMAC_REF_CLK_PIN, EMAC_PIN_DRIVE);
#endif
#endif
}

// -----------------------------------------------------------------------------
// syscon / clock / reset
// -----------------------------------------------------------------------------

static void emac_init_syscon(bool internal)
{
  uint32_t clear = EMAC_XMII_SEL | EMAC_EPHY_CLK_24MHZ |
                   EMAC_PHY_SELECT | EMAC_RMII_EN | EMAC_ERXIE | EMAC_ETXIE |
                   EMAC_EPIT_RGMII | EMAC_ETCS_MASK;
  uint32_t set = 0;

  // BOARD-SPECIFIC (board.h): the RX / TX clock invertors (manual 3.5.4.2,
  // bits 4 and 3). The board default is "off", which keeps their reset
  // value 0.
  if (EMAC_INVERT_RX_CLOCK)
    set |= EMAC_ERXIE;
  if (EMAC_INVERT_TX_CLOCK)
    set |= EMAC_ETXIE;

  if (internal)
  {
    // PHY_SELECT (bit 15) stays 0 (external): setting it to 1 stalls the
    // MAC's internal SMI - on the Zero2's EMAC1 every MDIO read then times
    // out (0xffff) instead of completing (0x0000). 0 is what reaches the H96's
    // AC300 config block (cfg@16 = 0xc000). The PHY address field (bits
    // 24:20) stays 0; the EPHY is strapped at 0.
    clear |= (0x1fU << EMAC_ETXDC_SHIFT) | (0x1fU << EMAC_ERXDC_SHIFT) |
             EMAC_LED_POL;
#if EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RMII
    set |= EMAC_RMII_EN | EMAC_ETCS_EXTERNAL_CLK;
#elif EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_MII
    // "mii": all three interface fields at their reset value 0.
#elif EMAC_IS_RGMII
    set |= EMAC_EPIT_RGMII | EMAC_ETCS_INTERNAL_CLK;
#endif
    set |= ((uint32_t)EMAC_RGMII_TX_DELAY_TAPS << EMAC_ETXDC_SHIFT) |
           ((uint32_t)EMAC_RGMII_RX_DELAY_TAPS << EMAC_ERXDC_SHIFT);
    // CLK_SEL=1 (24 MHz reference) and SHUTDOWN=1, as the vendor leaves them.
    set |= EMAC_EPHY_CLK_24MHZ | EMAC_EPHY_SHUTDOWN;
  }
  else
  {
    // An external PHY behind the board's "phy-mode" (the OrangePi Zero2's
    // RGMII on EMAC0, the X96Q's RMII on EMAC1, board.h):
    //  - XMII_SEL (bit 27) selects the internal or the external SMI (MDC /
    //    MDIO on PI14 / PI15) and MII / RGMII pads; board.h decides. The
    //    manual's wording ("1: External SMI and MII") is why the knob exists
    //    at all and why trying 1 is the first thing to do on a board that
    //    shows no MDIO activity.
    //  - ETCS = 10 "internal transmit clock source for GMII and RGMII":
    //    with RGMII the MAC is the source of the 125 MHz TX clock
    //    (GTX_CLK), which the PHY forwards together with the data. Value
    //    01 ("external") is for a PHY that supplies the TX clock, which is
    //    the RMII / GMII case. Setting it to 10 is what makes the Zero2's
    //    TX work.
    //  - the delay chains take the board's taps.
    //  - CLK_SEL (bit 18) tells the EPHY block which crystal feeds it; the
    //    Zero2 is fed from the 24 MHz oscillator (emac_enable_clocks()).
    // The PHY address field (bits 24:20) belongs to the *internal* PHY, so
    // it stays 0 for an external one. With the Zero2's board.h values the
    // result is 0x00051fe6 (0x50000 | 7 << 10 | 31 << 5 | EPIT |
    // ETCS_INT_GMII), which the printf below allows to compare.
    clear |= (0x1fU << EMAC_ETXDC_SHIFT) | (0x1fU << EMAC_ERXDC_SHIFT);
    // The interface encoding of the board's "phy-mode". mainline's
    // sun8i_dwmac_set_syscon() (dwmac-sun8i.c) is the only description of
    // these bits that has ever driven this IP, and it writes
    //   rmii  -> RMII_EN (bit 13) + ETCS = 01, EPIT cleared
    //   rgmii -> EPIT (bit 2)    + ETCS = 10, RMII_EN cleared
    //   mii   -> all three cleared
    // The H616 variant of its compatible has soc_has_internal_phy = false,
    // i.e. all three interfaces are legal there.
#if EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RMII
    set |= EMAC_RMII_EN | EMAC_ETCS_EXTERNAL_CLK;
#elif EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_MII
    // "mii": mainline leaves all three fields at their reset value 0.
#elif EMAC_IS_RGMII
    set |= EMAC_EPIT_RGMII | EMAC_ETCS_INTERNAL_CLK;
#endif
    // The delay taps are written for every interface, as mainline does; at
    // 25 MHz (RMII / MII) they are far below the signal's resolution, and a
    // board without delay chains sets the taps to 0 (see above).
    set |= ((uint32_t)EMAC_RGMII_TX_DELAY_TAPS << EMAC_ETXDC_SHIFT) |
           ((uint32_t)EMAC_RGMII_RX_DELAY_TAPS << EMAC_ERXDC_SHIFT);
#if EMAC_REF_IS_24MHZ
    set |= EMAC_EPHY_CLK_24MHZ;
#endif
#if EMAC_XMII_EXTERNAL
    set |= EMAC_XMII_SEL;
#endif
  }

  // BOARD-SPECIFIC (board.h): EMAC_INSTANCE picks the register - EMAC0 uses
  // SYS_CFG + 0x30, EMAC1 + 0x34 (mainline's "syscon = <&syscon 1>").
  EMAC_SYSCON_REG = (EMAC_SYSCON_REG & ~clear) | set;
  // Debug printout of the syscon register's new value.
  printf("emac: syscon 0x%x = 0x%08lx\n", EMAC_SYSCON_OFFSET,
         (unsigned long)EMAC_SYSCON_REG);
}

static void emac_enable_clocks(void)
{
#if !EMAC_FALL_BACK_TO_INTERNAL_PHY
  // 25 MHz reference output (driven out on the EPHY_25M pin, an external
  // PHY's REF_CLK source) for an external PHY: the register's fixed /24
  // divider on PLL_PERI0(1X), which sits at its reset value of 600 MHz
  // (manual 3.3.5.86: "SCLK = PLL_PERI0(1X)/24 = 25M"). The built-in AC300
  // runs off the 24 MHz crystal the syscon selects, not this output, so the
  // internal-PHY path leaves the gate off exactly as Android and mainline
  // do. RMW so the register's other bits keep their reset value.
  EPHY_25M_CLK_REG |= BIT(31) | BIT(30);
#endif
  // AHB gate for both EMAC instances - the internal PHY can only be reached
  // through EMAC1, and enabling a clock that is not used is harmless.
  EMAC_BGR_REG |= EMAC0_AHB_GATING | EMAC1_AHB_GATING;

#if EMAC_FALL_BACK_TO_INTERNAL_PHY
  // Pulse the block reset (assert, hold, de-assert). The vendor gmac driver
  // applies this edge before it touches any EMAC register; a block whose
  // reset was only ever de-asserted sees no edge, its SMI / soft-reset logic
  // does not come up, and MDIO stays dead (the H96 symptom). Only the built-in
  // EPHY needs it - an external PHY board works with a plain de-assert.
  EMAC_BGR_REG &= ~(EMAC0_RST | EMAC1_RST);
  udelay(1000);
  EMAC_BGR_REG |= EMAC0_RST | EMAC1_RST;
  udelay(EMAC_RESET_SETTLE_US);
#else
  EMAC_BGR_REG |= EMAC0_RST | EMAC1_RST;
  udelay(10);
#endif

  printf("emac: ccu 0x970 = 0x%08lx, 0x97c = 0x%08lx\n",
         (unsigned long)EPHY_25M_CLK_REG, (unsigned long)EMAC_BGR_REG);
}

// The manual requires that the soft reset bit reads 0 before any other
// EMAC register is written.
static void emac_soft_reset(void)
{
  EMAC_REG(0x04) |= EMAC_SOFT_RST;

  uint32_t start = sys_get_msec();
  while (EMAC_REG(0x04) & EMAC_SOFT_RST)
    if (sys_get_msec() - start > 100)
    {
      printf("emac: soft reset did not finish\n");
      return;
    }
}

// -----------------------------------------------------------------------------
// MDIO / PHY
// -----------------------------------------------------------------------------

// Returns the 16 bit PHY register value, or -1 if the bus did not finish.
static int mdio_read(int addr, int reg)
{
  if (addr == PHY_NO_MDIO)
    return -1;

  EMAC_REG(0x48) = EMAC_MDC_DIV | (addr << EMAC_PHY_ADDR_SHIFT) |
                   (reg << EMAC_PHY_REG_SHIFT) | EMAC_MII_BUSY;

  uint32_t start = sys_get_msec();
  while (!(EMAC_REG(0x48) & EMAC_MII_BUSY))
    if (sys_get_msec() - start > 50)
      return -1;
  while (EMAC_REG(0x48) & EMAC_MII_BUSY)
    if (sys_get_msec() - start > 100)
      return -1;

  return EMAC_REG(0x4c) & 0xffff;
}

static int mdio_write(int addr, int reg, uint16_t value)
{
  if (addr == PHY_NO_MDIO)
    return -1;

  EMAC_REG(0x4c) = value;
  EMAC_REG(0x48) = EMAC_MDC_DIV | (addr << EMAC_PHY_ADDR_SHIFT) |
                   (reg << EMAC_PHY_REG_SHIFT) | EMAC_MII_WR | EMAC_MII_BUSY;

  uint32_t start = sys_get_msec();
  while (!(EMAC_REG(0x48) & EMAC_MII_BUSY))
    if (sys_get_msec() - start > 50)
      return -1;
  while (EMAC_REG(0x48) & EMAC_MII_BUSY)
    if (sys_get_msec() - start > 100)
      return -1;

  return 0;
}

// Skip the bus idle value 0xffff, 0x0000, and the EPHY's powered-down id
// 0xc0000000 (AC300_ID) - a power-up handle, not a PHY (vendor gmac scan).
static bool phy_id_ok(int id1)
{
  return id1 > 0 && id1 != 0xffff && id1 != 0xc000;
}

#if (EMAC_FALL_BACK_TO_INTERNAL_PHY && !EMAC_EPHY_I2C_ADDR) || AWBM_EMAC_AC300_DIAG
// The SID eFuse word at byte offset `off` - a direct read at SID_BASE +
// 0x200 + off, the way Linux's sunxi_sid driver reads the H616/H618 (its
// value_offset is 0x200 and it has no register readout; the PRCTL protocol
// belongs to the H3). The ephy calibration cell (ephy-calibration@2c) is
// the low 16 bits here; bit 8 marks an AC300 (Armbian's SUNXI_AC300_KEY).
static int sid_efuse_read(uint32_t off)
{
  return (int)MEM(SID_BASE + 0x200 + off);
}

// The AC300 EPHY starts powered down (its config register 06 carries
// SHUTDOWN); this is the Armbian ac300-phy power-up sequence, written to the
// system registers at 16 + the PHY's MDIO address (AC300 manual 4.2,
// CFG_ADR = 16 + PHY_ADR). The AC300's CLKIN comes from the SoC; the retry
// rungs in emac_init() bring up the EPHY_25M and PWM5 clocks the Zero2W's
// working AC300 is fed.
static void ac300_power_up(int target, uint32_t caldata)
{
  uint16_t val;

  val = 0x1f00 | (2 << 6) | BIT(1) | BIT(0);  // reset release, 24 MHz ref
  mdio_write(target, 0x00, val);
  udelay(10 * 1000);
  val |= BIT(4) | BIT(2) | BIT(5);  // EPHY / CLKIN / eFuse register gating
  mdio_write(target, 0x00, val);
  udelay(10 * 1000);
  val = caldata ? (uint16_t)(caldata & 0x1f3f) : 0x1084;
  val |= BIT(7);  // bandgap enable
  mdio_write(target, 0x01, val);
  udelay(10 * 1000);
  val = 0xa800 | BIT(4) | BIT(0) | BIT(3);  // CLKIN pad, MII and LED IO
  mdio_write(target, 0x05, val);
  udelay(10 * 1000);
  val = BIT(1);  // LED polarity, low active
#if EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RMII
  val |= BIT(11);  // the PHY's own RMII select
#endif
  val |= (uint16_t)((0x0f & (0x03 + caldata)) << 12);
  mdio_write(target, 0x06, val);  // SHUTDOWN (bit 0) stays 0: powered up
  udelay(100 * 1000);
}

// The vendor (Android sunxi-ephy.c) power-up shape, but with EPHY_CLK_SEL =
// 24 MHz (reg00 0x1fb7), not the vendor's 25 MHz (0x1f37). The AC300's CLKIN
// is the SoC's 24 MHz crystal: the H616 manual's EPHY_25M (CCU 0x970) is only
// the 25 MHz OUTPUT on the PI16 pin for an external PHY, and the register's
// reset default (0x1f80) plus the field-proven Armbian ac300-phy driver both
// select 24 MHz. A 25 MHz select against a 24 MHz CLKIN mis-scales the 125 MHz
// 100BASE-TX PLL, so the link only ever resolves to 10 MBit. reg01 keeps the
// 0x1084 bandgap reset default (Android never writes it); the armbian rung's
// caldata-derived reg01 must not survive into a power cycle.
static void ac300_power_up_vendor(int target)
{
  mdio_write(target, 0x00, 0x1f83);
  udelay(10 * 1000);
  mdio_write(target, 0x00, 0x1fb7);  // 24 MHz CLKIN, all clock gating on
  mdio_write(target, 0x01, 0x1084);  // bandgap: the reset default, re-asserted
  mdio_write(target, 0x05, 0xa81f);
  mdio_write(target, 0x06, 0x02);
  udelay(1000 * 1000);  // the vendor's msleep(1000)
}

// The config device's system registers 00h-07h. The reg00 readback is the
// litmus for whether the power-up writes landed at all: 0x1f80 is the reset
// default (nothing landed), 0x1f37 / 0x1fb7 mean the writes are in.
static void ac300_dump_cfg(int addr)
{
  // 00h-07h are the system registers the power-up writes; 10h/11h are the
  // AC300's own SID_EPHY / SID_BG eFuse readout (read-only), the litmus for
  // whether the EPHY's analog block is alive at all.
  printf("emac: cfg@%d regs 00-11:", addr);
  for (int reg = 0; reg <= 0x11; reg++)
    printf(" %04x", mdio_read(addr, reg) & 0xffff);
  printf("\n");
}

// Trigger the AC300's OWN eFuse readout and dump the SID parameters. The
// eFuse feeds the EPHY transceiver and the bandgap calibration. reg08 bit1
// starts a READ and self-clears when done (bit0 would PROGRAM the one-time
// eFuse - it is never set here); bits 15:8 carry the 0xac operation key
// (AC300 manual 4.2.8). regs 09h/0ah have fixed reset defaults (0xbb05 /
// 0x7e03) and 10h/11h hold the per-chip EPHY / BG parameters, so a readout
// that comes back all-zero means the EPHY's analog/eFuse block is not
// powered at all - the decisive test for "config block alive, PHY core
// dead".
static void ac300_efuse_read(int cfg)
{
  // The manual 4.2.1: before reading the eFuse, release CHIP_RESET (bit 0),
  // then release EFUSE_REG_CLK_GATING (bit 5); without the register clock the
  // SID registers read 0 no matter whether the block is powered.
  uint16_t sys = (uint16_t)(mdio_read(cfg, 0x00) & 0xffff);
  mdio_write(cfg, 0x00, (uint16_t)(sys | BIT(0) | BIT(5)));
  udelay(100);
  mdio_write(cfg, 0x08, (uint16_t)(0xac00 | BIT(1)));
  udelay(50 * 1000);  // let the readout finish; the bit self-clears
  printf("emac: cfg@%d efuse: reg08=%04x reg09=%04x reg0a=%04x "
         "sid_ephy=%04x sid_bg=%04x\n",
         cfg, mdio_read(cfg, 0x08) & 0xffff, mdio_read(cfg, 0x09) & 0xffff,
         mdio_read(cfg, 0x0a) & 0xffff, mdio_read(cfg, 0x10) & 0xffff,
         mdio_read(cfg, 0x11) & 0xffff);
}

// The AC300 manual 2.2.1 power-on order: clkin, then de-assert ephy_shutdown
// (wait 10 ms), then release ephy_rst. The vendor and Armbian sequences
// release the resets first and clear SHUTDOWN last; this is the manual's
// literal order, tried only after both of those failed.
static void ac300_power_up_manual_order(int cfg)
{
  mdio_write(cfg, 0x06, 0x02);    // de-assert SHUTDOWN first (manual order)
  udelay(10 * 1000);              // the manual's 10 ms
  mdio_write(cfg, 0x00, 0x1f83);  // release CHIP_RESET + EPHY_RESET_INVALID
  udelay(100);                    // the manual's 12 us, rounded up
  mdio_write(cfg, 0x00, 0x1fb7);  // + CLKIN / EPHY / eFuse register clocks
  udelay(10 * 1000);
  mdio_write(cfg, 0x05, 0xa819);  // SYS_IO: CLKIN pad, MII and LED IO
  udelay(100 * 1000);
}

// Raw MDIO bus state: the PHY ID register (reg 2) of every address, so a
// dead bus (all ffff), an empty bus (all 0000) and devices that answer can
// be told apart at a glance.
static void ac300_dump_bus(void)
{
  for (int half = 0; half < 2; half++)
  {
    printf("emac: MDIO id1 %2d-%2d:", half * 16, half * 16 + 15);
    for (int addr = half * 16; addr < half * 16 + 16; addr++)
      printf(" %04x", mdio_read(addr, MII_PHYID1) & 0xffff);
    printf("\n");
  }
}

#if EMAC_FALL_BACK_TO_INTERNAL_PHY && !EMAC_EPHY_I2C_ADDR
// The Zero2W's working AC300 is fed two SoC clocks before its PHY driver
// enables it (the device tree's "ephy" and "pwm" clocks): the CCU's EPHY_25M
// output and a 2 MHz PWM5 square wave on PA12. The H96's AC300 config block
// answers but its PHY core and eFuse/SID block stay dead - exactly what a
// missing CLKIN looks like - so these bring the clocks up as a retry.
#define PWM5_BASE 0x0300A000
#define PWM5_BGR_REG MEM(CCU_BASE + 0x07AC)  // manual 3.3.5.69: 16 reset, 0 gating

static void ac300_clock_ephy(void)
{
  EPHY_25M_CLK_REG |= BIT(31) | BIT(30);  // SCLK_GATING + PLL_PERI0_GATING
  udelay(1000);
  printf("emac: ac300: EPHY_25M on, 0x970 = 0x%08lx\n",
         (unsigned long)EPHY_25M_CLK_REG);
}

static void ac300_clock_pwm5(void)
{
  // PA12 to PWM5 function 2; the bypass bit (PCCR45 bit 6, odd channel) routes
  // the output internally. OSC24M / 12 = 2 MHz at 50% duty.
  set_pin_mode(PORTA, 12, 2);
  PWM5_BGR_REG = 0x10001;
  MEM(PWM5_BASE + 0x028) = 0x50;        // PCCR45: OSC24M, gating, bypass, /1
  MEM(PWM5_BASE + 0x100) = 0x00;        // PCR5: prescale 0
  MEM(PWM5_BASE + 0x104) = 0x000b0006;  // PPR5: period 12 cycles, active 6
  MEM(PWM5_BASE + 0x040) = 0x20;        // PER: enable channel 5
  udelay(1000);
  printf("emac: ac300: PWM5 on, pccr45 = 0x%04lx ppr5 = 0x%08lx per = 0x%04lx\n",
         (unsigned long)(MEM(PWM5_BASE + 0x028) & 0xffff),
         (unsigned long)MEM(PWM5_BASE + 0x104),
         (unsigned long)(MEM(PWM5_BASE + 0x040) & 0xffff));
}

// A clean power-on with the clocks already present: force the AC300 back into
// shutdown, then run the vendor power-up again so it re-latches CLKIN.
static void ac300_power_cycle_vendor(int cfg)
{
  mdio_write(cfg, 0x06, 0x01);  // SHUTDOWN = 1
  udelay(10 * 1000);
  ac300_power_up_vendor(cfg);
}

// The board's own Android gmac driver's ephy_config_init (vendor sunxi-ephy.c),
// the configuration proven to link this EPHY once it is powered up: the
// PHYAFE trims set the analog TX/RX path that the power-up leaves at its reset
// defaults, and reg01 returns to the 0x1084 bandgap default Android runs with
// (the armbian rung's caldata-derived value is not a marked AC300 calibration).
static void ac300_config_init(int phy, int cfg)
{
  int value;

  mdio_write(phy, 0x1f, 0x0100);  // page 1
  mdio_write(phy, 0x12, 0x4824);  // disable APS
  mdio_write(phy, 0x1f, 0x0200);  // page 2
  mdio_write(phy, 0x18, 0x0000);  // PHYAFE TRX optimization
  mdio_write(phy, 0x1f, 0x0600);  // page 6
  mdio_write(phy, 0x14, 0x708b);  // PHYAFE TX optimization
  mdio_write(phy, 0x13, 0xf000);  // PHYAFE RX optimization
  mdio_write(phy, 0x15, 0x1530);
  mdio_write(phy, 0x1f, 0x0800);  // page 8
  mdio_write(phy, 0x18, 0x00bc);  // PHYAFE TRX optimization

  mdio_write(phy, 0x1f, 0x0100);  // disable Intelligent-EEE: page 1
  value = mdio_read(phy, 0x17);
  if (value >= 0)
    mdio_write(phy, 0x17, value & ~(1 << 3));
  mdio_write(phy, 0x1f, 0x0000);  // page 0

  mdio_write(phy, 0x0d, 0x07);  // disable 802.3az EEE: MMD access through
  mdio_write(phy, 0x0e, 0x3c);  // regs 0x0d (control) / 0x0e (data)
  mdio_write(phy, 0x0d, (1 << 14) | 0x07);
  value = mdio_read(phy, 0x0e);
  if (value < 0)
    value = 0;
  value &= ~(1 << 1);
  mdio_write(phy, 0x0d, 0x07);
  mdio_write(phy, 0x0e, 0x3c);
  mdio_write(phy, 0x0d, (1 << 14) | 0x07);
  mdio_write(phy, 0x0e, value);
  mdio_write(phy, 0x1f, 0x0200);  // page 2
  mdio_write(phy, 0x18, 0x0000);
  mdio_write(phy, 0x1f, 0x0000);  // page 0

  mdio_write(phy, 0x04, 0x0de1);
  mdio_write(phy, 0x06, 0x0860);
  mdio_write(phy, 0x07, 0x2001);
  mdio_write(phy, 25, 0x0800);

  mdio_write(cfg, 0x01, 0x1084);  // bandgap: the reset default Android runs with
  mdio_write(cfg, 0x06, 0x0802);  // RMII
}

static bool ac300_enable(int addr)
{
  // The bandgap calibration word: the SID eFuse word at byte offset 0x2c,
  // low 16 bits. An erased word (0xffffffff) or a failed read leaves
  // caldata 0, which makes the sequence fall back to the AC300's default
  // calibration - the same fallback the Linux driver takes when its nvmem
  // read fails.
  int w = sid_efuse_read(0x2c);
  uint32_t caldata = ((uint32_t)w != 0xffffffff) ? ((uint32_t)w & 0xffff) : 0;

  // Only the system registers at 16 + addr are written (AC300 manual 4.2).
  // They must NOT also go to addr: there register 00h is the PHY's BMCR, and
  // the power-up values would set PWDN + ISOLATE, powering the PHY down and
  // stopping the RMII reference clock the MAC soft reset waits for - the
  // reset would then time out. 16 + addr is a legal MDIO address only for
  // addr < 16.
  if (addr < 16)
    ac300_power_up(16 + addr, caldata);

  // A clause 22 PHY answers its ID registers once it is out of shutdown.
  return phy_id_ok(mdio_read(addr, MII_PHYID1));
}
#endif
#endif

#if EMAC_FALL_BACK_TO_INTERNAL_PHY && EMAC_EPHY_I2C_ADDR
// The x96-mate's EPHY is the AC200 co-processor's; it is powered up over I2C
// at EMAC_EPHY_I2C_ADDR (the Armbian u-boot SPL patch, the kernel's
// ac200-ephy driver). The AC200 runs from a PWM5 reference clock on PA12 and
// has to be clocked before it answers I2C.

// TWI3, the H616's sun6i-a31 I2C controller (manual 9.1); the AC200 hangs
// off it through the internal PA10 / PA11 pads.
#define TWI3_BASE 0x05002C00
#define TWI_REG(n) MEM(TWI3_BASE + (n))
#define TWI_DATA TWI_REG(0x08)
#define TWI_CNTR TWI_REG(0x0C)
#define TWI_STAT TWI_REG(0x10)
#define TWI_CCR TWI_REG(0x14)
#define TWI_EFR TWI_REG(0x1C)
// CNTR / STAT (manual 9.1.5); IFLG is write-1-to-clear on the sun6i / h6.
#define TWI_CNTR_IFLG BIT(3)
#define TWI_CNTR_STOP BIT(4)
#define TWI_CNTR_START BIT(5)
#define TWI_CNTR_BUS_EN BIT(6)
#define TWI_STAT_START 0x08
#define TWI_STAT_ADDR_W_ACK 0x18
#define TWI_STAT_DATA_W_ACK 0x28
#define TWI_STAT_IDLE 0xF8
// CCU TWI_BGR_REG (manual 3.3.5.82) and the PWM5 clock (manual 9.9, 3.3.5.69).
#define TWI_BGR_REG MEM(CCU_BASE + 0x091C)
#define TWI3_RST BIT(19)
#define TWI3_GATING BIT(3)
#define PWM_BASE 0x0300A000
#define PWM_BGR_REG MEM(CCU_BASE + 0x07AC)

// Wait for IFLG and the expected status; the controller raises IFLG before
// it updates STAT, so wait a little after IFLG (u-boot's twsi_wait()).
static bool twsi_wait(uint32_t status_expected)
{
  for (int i = 0; i < 1000; i++)
  {
    if (TWI_CNTR & TWI_CNTR_IFLG)
    {
      udelay(1);
      return TWI_STAT == status_expected;
    }
    udelay(1);
  }
  return false;
}

// One write transaction to the AC200: START, the device address, one
// register-address byte, a 16 bit value (high byte first), STOP. Register
// 0xFE is the AC200's page selector, the address byte is the low byte of the
// 16 bit register offset.
static bool ac200_write(uint8_t reg, uint8_t hi, uint8_t lo)
{
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_START | TWI_CNTR_IFLG;
  if (!twsi_wait(TWI_STAT_START))
    return false;
  TWI_DATA = (EMAC_EPHY_I2C_ADDR << 1) & 0xff;
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_IFLG;
  if (!twsi_wait(TWI_STAT_ADDR_W_ACK))
    return false;
  TWI_DATA = reg;
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_IFLG;
  if (!twsi_wait(TWI_STAT_DATA_W_ACK))
    return false;
  TWI_DATA = hi;
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_IFLG;
  if (!twsi_wait(TWI_STAT_DATA_W_ACK))
    return false;
  TWI_DATA = lo;
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_IFLG;
  if (!twsi_wait(TWI_STAT_DATA_W_ACK))
    return false;
  TWI_CNTR = TWI_CNTR_BUS_EN | TWI_CNTR_STOP | TWI_CNTR_IFLG;
  for (int i = 0; i < 1000; i++)
  {
    if (TWI_STAT == TWI_STAT_IDLE)
      return true;
    udelay(1);
  }
  return false;
}

static void ac200_enable(void)
{
  // The AC200's reference clock on PWM5 / PA12; the u-boot clock_init_safe
  // writes verbatim. It has to run before the AC200 answers I2C.
  set_pin_mode(PORTA, 12, 2);
  PWM_BGR_REG = 0x10001;        // de-assert PWM reset, pass the gating clock
  MEM(PWM_BASE + 0x28) = 0x50;  // PCCR45: OSC24M source, gating pass, /1
  MEM(PWM_BASE + 0x40) = 0x20;  // PER: enable PWM5
  udelay(1000);

  // TWI3: PA10 / PA11 to i2c3 with pull-ups, the manual's reset / gating
  // sequence, then 400 kHz (APB2 is 24 MHz, so CCR = CLK_M 5, CLK_N 0).
  set_pin_mode(PORTA, 10, 2);
  set_pin_mode(PORTA, 11, 2);
  set_pin_pull(PORTA, 10, PIO_PULL_UP);
  set_pin_pull(PORTA, 11, PIO_PULL_UP);
  TWI_BGR_REG &= ~TWI3_GATING;
  udelay(1);
  TWI_BGR_REG &= ~TWI3_RST;
  udelay(1);
  TWI_BGR_REG |= TWI3_RST;
  TWI_BGR_REG |= TWI3_GATING;
  TWI_EFR = 0;
  TWI_CNTR = TWI_CNTR_BUS_EN;
  TWI_CCR = 0x28;

  bool ok = ac200_write(0xFE, 0x00, 0x00);  // page 0
  ok &= ac200_write(0x02, 0x00, 0x00);      // SYS_CONTROL: assert reset
  ok &= ac200_write(0x02, 0x00, 0x01);      // SYS_CONTROL: release reset
  ok &= ac200_write(0x16, 0x00, 0x0F);      // SYS_EPHY_CTL1: MII + LED IO
  ok &= ac200_write(0x14, 0x00, 0x03);      // SYS_EPHY_CTL0: reset release
  ok &= ac200_write(0xFE, 0x00, 0x60);      // page 0x60
  uint32_t ephy = BIT(2) | ((uint32_t)EMAC_PHY_ADDRESS << 4);  // CLK_SEL | ADDR
#if EMAC_PHY_MODE == AWBM_BOARD_EMAC_PHY_MODE_RMII
  ephy |= BIT(11);  // the EPHY's RMII select
#endif
  ok &= ac200_write(0x00, (ephy >> 8) & 0xff, ephy & 0xff);  // EPHY_CTL
  udelay(100 * 1000);  // let the EPHY come up

  printf("emac: AC200 EPHY power-up: %s (EPHY_CTL 0x%lx)\n",
         ok ? "ack" : "no ACK", (unsigned long)ephy);
}
#endif

// Program the PHY's internal RGMII clock delay cells. The addressing is the
// same for every Realtek Gigabit PHY: write RTL821x_PAGE_SELECT (register
// 0x1f) to select a page, access the extended register of that page directly,
// then write the old page back. Only page, register and bits differ between
// the PHY families, and board.h selects them:
//   RTL8211F / RTL8211FS: page 0xd08, extended register 0x11 bit 8 = TX,
//     extended register 0x15 bit 3 = RX,
//   RTL8211E: page 0xd20, extended register 0x1e, bits 11 (RX) and 10 (TX),
//     "11" = 2 ns on both.
// Both cells are always written, so a board switching from "rgmii-id" to
// "rgmii" turns them off instead of leaving them on.
static void phy_set_rgmii_delays(void)
{
  // PHYID1 of every Realtek Gigabit PHY is 0x001c.
  if (phy_addr == PHY_NO_MDIO || (phy_id >> 16) != 0x001c)
    return;

#if EMAC_PHY_DELAY_REGS == 0
  if (mdio_write(phy_addr, MII_RTL821x_PAGE_SELECT, RTL8211F_DELAY_PAGE) < 0)
    return;
  int val = mdio_read(phy_addr, RTL8211F_DELAY_TX_REG);
  if (val >= 0)
    mdio_write(phy_addr, RTL8211F_DELAY_TX_REG,
               (uint16_t)((val & ~RTL8211F_DELAY_TX_BIT) |
                          (EMAC_PHY_DELAY_TX ? RTL8211F_DELAY_TX_BIT : 0)));
  val = mdio_read(phy_addr, RTL8211F_DELAY_RX_REG);
  if (val >= 0)
    mdio_write(phy_addr, RTL8211F_DELAY_RX_REG,
               (uint16_t)((val & ~RTL8211F_DELAY_RX_BIT) |
                          (EMAC_PHY_DELAY_RX ? RTL8211F_DELAY_RX_BIT : 0)));
#else
  if (mdio_write(phy_addr, MII_RTL821x_PAGE_SELECT, RTL8211E_DELAY_PAGE) < 0)
    return;
  int val = mdio_read(phy_addr, RTL8211E_DELAY_REG);
  if (val >= 0)
    mdio_write(phy_addr, RTL8211E_DELAY_REG,
               (uint16_t)((val & ~(RTL8211E_DELAY_TX_BIT | RTL8211E_DELAY_RX_BIT)) |
                          (EMAC_PHY_DELAY_TX ? RTL8211E_DELAY_TX_BIT : 0) |
                          (EMAC_PHY_DELAY_RX ? RTL8211E_DELAY_RX_BIT : 0)));
#endif
  mdio_write(phy_addr, MII_RTL821x_PAGE_SELECT, 0);

  printf("emac: PHY RGMII delay cells: TX %s, RX %s\n",
         EMAC_PHY_DELAY_TX ? "on" : "off", EMAC_PHY_DELAY_RX ? "on" : "off");
}

static void phy_init(void)
{
  if (phy_addr == PHY_NO_MDIO)
    return;

  mdio_write(phy_addr, MII_BMCR, MII_BMCR_RESET);

  uint32_t start = sys_get_msec();
  int bmcr = mdio_read(phy_addr, MII_BMCR);
  while ((bmcr & MII_BMCR_RESET) && sys_get_msec() - start < 1000)
  {
    udelay(10 * 1000);
    bmcr = mdio_read(phy_addr, MII_BMCR);
  }

  phy_set_rgmii_delays();

  mdio_write(phy_addr, MII_BMCR, MII_BMCR_AUTOEN | MII_BMCR_ANRESTART);
}

// Read the ID registers of one MDIO address. Returns true if a PHY answered.
static bool phy_probe_address(int addr)
{
  int id1 = mdio_read(addr, MII_PHYID1);
  if (!phy_id_ok(id1))
    return false;
  int id2 = mdio_read(addr, MII_PHYID2);
  phy_addr = addr;
  phy_id = ((uint32_t)id1 << 16) | (uint32_t)(id2 & 0xffff);
  // uint32_t is "unsigned long" in this newlib, so the printf length
  // modifier has to be "l" (this is a -Wall -Wextra build).
  printf("emac: PHY at MDIO address %d, id %08lx\n", addr,
         (unsigned long)phy_id);
  return true;
}

#if !EMAC_FALL_BACK_TO_INTERNAL_PHY
// Find the PHY. An unpopulated address makes mdio_read() run into its 50 ms
// timeout, so a full scan costs about 3 s: the board's known address
// (BOARD-SPECIFIC, board.h) is probed first, the scan runs only if that fails.
static void phy_probe(void)
{
  if (EMAC_PHY_ADDRESS >= 0 && EMAC_PHY_ADDRESS < 32 &&
      phy_probe_address(EMAC_PHY_ADDRESS))
    return;

  for (int addr = 0; addr < 32; addr++)
  {
    if (addr == EMAC_PHY_ADDRESS)
      continue;  // already tried
    if (phy_probe_address(addr))
      return;
  }
  printf("emac: no PHY on the MDIO bus\n");
}
#endif

// Evaluate the link state and program the MAC's speed and duplex.
static void emac_update_link(void)
{
  if (phy_is_internal && phy_addr == PHY_NO_MDIO)
  {
    // The built-in EPHY did not answer MDIO: fall back to the EMAC's RGMII
    // status register for the link state alone. An EPHY that did answer is
    // a clause 22 PHY and takes the path below like any other.
    link_up = (EMAC_REG(0xd0) & EMAC_RGMII_LINK) != 0;
    link_speed = 100;
    link_duplex = true;
    EMAC_REG(0x00) = EMAC_SPEED_100 | EMAC_FULL_DUPLEX;
    return;
  }

  // BMSR's link bit is LATCHED LOW, so the first read returns the state as
  // of the previous read and only the second one is current - hence the
  // dummy read below.
  mdio_read(phy_addr, MII_BMSR);
  int bmsr = mdio_read(phy_addr, MII_BMSR);
  if (bmsr < 0)
  {
    link_up = false;
    return;
  }

  link_up = (bmsr & MII_BMSR_LINK) != 0;
  if (!link_up)
  {
    link_speed = 0;  // so that the next link up reports its speed again
    return;
  }

  int speed = 10;
  bool duplex = false;

  if (bmsr & MII_BMSR_ANCOMPL)
  {
    // Clause 22 decoding: the 10 and 100 MBit results come from the copper
    // base-page bits of the link partner's ANLPAR, and the 1000BASE-T result
    // comes from the 1000BASE-T *status* register 10. Register 9 is the
    // 1000BASE-T *control* register and the ANLPAR 1000BASE-T bits are the
    // 1000BASE-X (fibre) layout, so neither may be used for a copper PHY such
    // as the Zero2's RTL8211FS.
    int anlp = mdio_read(phy_addr, MII_ANLPAR);
    // Register 10 only exists on a PHY that sets BMSR_ESTATEN, i.e. on a
    // Gigabit PHY. A 100 MBit PHY reads 0 there, and the tests below then
    // fall through to the 100 / 10 MBit abilities.
    int stat1000 = (bmsr & MII_BMSR_EXTSTATUS)
                       ? mdio_read(phy_addr, MII_STAT1000)
                       : 0;
    if (anlp < 0)
      anlp = 0;
    if (stat1000 < 0)
      stat1000 = 0;

    if ((stat1000 & (MII_STAT1000_LOCAL_RX_OK | MII_STAT1000_REMOTE_RX_OK)) ==
            (MII_STAT1000_LOCAL_RX_OK | MII_STAT1000_REMOTE_RX_OK) &&
        !(stat1000 & MII_STAT1000_MSFAIL))
    {
      speed = 1000;
      duplex = (stat1000 & MII_STAT1000_FULL) != 0;
    }
    else if (anlp & MII_ANLPAR_100FULL)
    {
      speed = 100;
      duplex = true;
    }
    else if (anlp & MII_ANLPAR_100HALF)
    {
      speed = 100;
    }
    else if (anlp & MII_ANLPAR_10FULL)
    {
      duplex = true;
    }
  }
  else
  {
    // No auto-negotiation: the PHY is in forced mode, so read the settings
    // back. 100 MBit is BMCR bit 13, on a Realtek Gigabit PHY 1000 MBit is
    // MII_MSCR bit 3 with BMCR bit 13 cleared.
    int bmcr = mdio_read(phy_addr, MII_BMCR);
    if (bmcr < 0)
      bmcr = 0;
    duplex = (bmcr & MII_BMCR_FULLDUPLEX) != 0;
    if (bmcr & MII_BMCR_SPEED100)
      speed = 100;
    else if (bmsr & MII_BMSR_EXTSTATUS)
    {
      int mscr = mdio_read(phy_addr, MII_MSCR);
      if (mscr > 0 && (mscr & MII_MSCR_1000MBPS))
        speed = 1000;
    }
  }

  if (speed != link_speed || duplex != link_duplex)
  {
    printf("emac: link up at %d MBit %s duplex\n", speed,
        duplex ? "full" : "half");
    link_speed = speed;
    link_duplex = duplex;

    // Only update the MAC's speed/duplex when it actually changes
    uint32_t ctl0;
    switch (speed)
    {
    case 1000:
      ctl0 = EMAC_SPEED_1000;
      break;
    case 100:
      ctl0 = EMAC_SPEED_100;
      break;
    default:
      ctl0 = EMAC_SPEED_10;
      break;
    }
    if (duplex)
      ctl0 |= EMAC_FULL_DUPLEX;
    EMAC_REG(0x00) = ctl0;
  }
}

// -----------------------------------------------------------------------------
// MAC address
// -----------------------------------------------------------------------------

static int sid_read_word(int index)
{
  // Direct read at SID_BASE + 0x200 + 4 * index (Linux's H616/H618 sunxi_sid
  // protocol). The old +0x200 "control" write hit the first eFuse word -
  // never write to a one-time-programmed block.
  return (int)SID_WORD(index);
}

// The MAC address is taken from the EMAC's address registers first, which a
// boot loader usually programs; if those are empty, the address programmed
// into the Security ID block is used, and as a last resort a locally
// administered address is derived from the SID contents.
int32_t hardware_get_mac_address(uint8_t *mac_address)
{
#if AWBM_BOARD_EMAC_FORCE_MAC0 >= 0
  // BOARD-SPECIFIC (board.h): a fixed address for a board whose SID holds
  // nothing usable (the OrangePi Zero2 has no MAC programmed) or for
  // testing. All six octets have to be given.
  mac_address[0] = AWBM_BOARD_EMAC_FORCE_MAC0;
  mac_address[1] = AWBM_BOARD_EMAC_FORCE_MAC1;
  mac_address[2] = AWBM_BOARD_EMAC_FORCE_MAC2;
  mac_address[3] = AWBM_BOARD_EMAC_FORCE_MAC3;
  mac_address[4] = AWBM_BOARD_EMAC_FORCE_MAC4;
  mac_address[5] = AWBM_BOARD_EMAC_FORCE_MAC5;
  return 0;
#else
  uint32_t hi = EMAC_REG(0x50);
  uint32_t lo = EMAC_REG(0x54);

  // Mirror of emac_set_mac_address(): the registers hold the address as a
  // little-endian 48-bit value (bytes 0-3 in LOW, 4-5 in HIGH).
  if (hi && lo != 0xffffffff)
  {
    mac_address[0] = lo;
    mac_address[1] = lo >> 8;
    mac_address[2] = lo >> 16;
    mac_address[3] = lo >> 24;
    mac_address[4] = hi;
    mac_address[5] = hi >> 8;
    return 0;
  }

  int w0 = sid_read_word(0);
  int w1 = sid_read_word(1);
  // An erased eFuse word reads 0xffffffff, i.e. -1 as an int, so the
  // "> 0" guards reject it (and 0) and the MAC fallback below runs.
  if (w0 > 0 && w1 > 0 && (uint32_t)w0 != 0xffffffffu && (uint32_t)w1 != 0xffffffffu)
  {
    mac_address[0] = w0 >> 24;
    mac_address[1] = w0 >> 16;
    mac_address[2] = w0 >> 8;
    mac_address[3] = w0;
    mac_address[4] = w1 >> 24;
    mac_address[5] = w1 >> 16;
    if (mac_address[0] | mac_address[1] | mac_address[2] | mac_address[3] |
        mac_address[4] | mac_address[5])
      return 0;
  }

  // Nothing programmed: use a locally administered address that survives
  // reboots.
  printf("emac: no MAC address in the EMAC registers or the SID, using a "
         "locally administered address\n");
  int w6 = sid_read_word(6);
  int w7 = sid_read_word(7);
  uint32_t seed = (uint32_t)(w6 ^ w7 ^ 0x5c35cafe);
  mac_address[0] = 0x12;  // locally administered, unicast
  mac_address[1] = seed >> 24;
  mac_address[2] = seed >> 16;
  mac_address[3] = seed >> 8;
  mac_address[4] = seed;
  mac_address[5] = 0x23;
  return 0;
#endif
}

static void emac_set_mac_address(const uint8_t *mac)
{
  // The DA filter compares these as a little-endian 48-bit value (u-boot
  // sun8i_emac): bytes 0-3 in ADDR0_LOW, bytes 4-5 in ADDR0_HIGH.
  EMAC_REG(0x50) = mac[4] | ((uint32_t)mac[5] << 8);
  EMAC_REG(0x54) = mac[0] | ((uint32_t)mac[1] << 8) |
                   ((uint32_t)mac[2] << 16) | ((uint32_t)mac[3] << 24);
}

// -----------------------------------------------------------------------------
// descriptor rings
// -----------------------------------------------------------------------------

static void emac_init_rings(void)
{
  for (int i = 0; i < EMAC_NUM_DESC; i++)
  {
    tx_desc[i].buffer_address = (uint32_t)&tx_buf[i][0];
    // Address of the *next descriptor struct*. 4 words = 16 byte per
    // descriptor, so the linked-list walk is on 16 byte strides, which is
    // what the DMA engine expects.
    tx_desc[i].next_descriptor =
        (uint32_t)&tx_desc[(i + 1) % EMAC_NUM_DESC];
    tx_desc[i].control = 0;
    tx_desc[i].status = 0;  // owned by the CPU

    rx_desc[i].buffer_address = (uint32_t)&rx_buf[i][0];
    rx_desc[i].next_descriptor =
        (uint32_t)&rx_desc[(i + 1) % EMAC_NUM_DESC];
    rx_desc[i].control = EMAC_RX_BUF_SIZE_MASK;
    rx_desc[i].status = EMAC_RX_OWN;  // owned by the DMA engine
  }

  EMAC_REG(0x20) = (uint32_t)&tx_desc[0];
  EMAC_REG(0x34) = (uint32_t)&rx_desc[0];

  tx_index = 0;
  rx_index = 0;
}

static void emac_rx_rearm(int index)
{
  rx_desc[index].control = EMAC_RX_BUF_SIZE_MASK;
  rx_desc[index].status = EMAC_RX_OWN;
}

// -----------------------------------------------------------------------------
// driver interface - the entry points the network stack uses
// -----------------------------------------------------------------------------

void emac_init(void)
{
  emac_enable_clocks();

  // BOARD-SPECIFIC (board.h): which EMAC instance the board's PHY hangs on.
  // EMAC0 = the pads on Port I (the OrangePi Zero2's external RGMII PHY),
  // EMAC1 = the pads on Port A (the X96Q's external RMII PHY), and on the
  // H616/H618 also the pad-less link to the built-in AC300 EPHY.
  if (EMAC_INSTANCE == 1)
    emac_base = EMAC1_BASE;
  else
    emac_base = EMAC0_BASE;
  phy_is_internal = false;

  // The pad group of the instance the board data names: both instances have
  // pads of their own (Port I / Port A), so this runs for either of them.
  emac_init_pins();

#if EMAC_FALL_BACK_TO_INTERNAL_PHY
  // The board's PHY is the SoC's built-in EPHY: there is no stranger on the
  // MDIO bus to scan for. Configure the internal interface, then power the
  // EPHY up and reset the MAC.
  phy_is_internal = true;
  emac_init_syscon(true);
#if EMAC_EPHY_I2C_ADDR
  // The AC200 is powered over I2C, not MDIO; reset the MAC first.
  emac_soft_reset();
  EMAC_REG(0x04) = (8 << EMAC_BURST_LEN_SHIFT);
  ac200_enable();
  phy_probe_address(EMAC_PHY_ADDRESS);
#else
#if EMAC_EPHY_PMIC_ALDO1
  // The EPHY's analog rail is the AXP305's ALDO1, which can be off at
  // power-up (its enable bit is OTP-customizable). Turn it on before the MDIO
  // power-up; the AC300 needs VCC stable before its power-on reset.
  if (!axp305_init())
    printf("emac: no AXP305 on RSB - ALDO1 left at its power-on state\n");
  else
  {
    if (!axp305_aldo1_enable())
      printf("emac: AXP305 ALDO1 enable failed\n");
    else
      udelay(10 * 1000);  // the AC300's POR wait after VCC
    // Which rails the PMIC actually carries: reg 0x03 the chip id, 0x10 the
    // DCDC/ALDO1 enable bitmap, 0x17 the ALDO1 voltage. If the EPHY's analog
    // block stays dead below, an unpowered rail here is the reason.
    printf("emac: axp305 id 0x%02x out_on_1 0x%02x aldo1_v 0x%02x\n",
           axp305_read(0x03), axp305_read(0x10), axp305_read(0x17));
  }
#endif
  // Scan the whole bus in address order FIRST, exactly as the vendor gmac
  // driver's geth_phy_init() does: a PHY that answers in its power-on state
  // is found here before anything is written to its config device. The vendor
  // only reaches the config device at 16 after 0..15 came up empty, so an
  // alive-by-default PHY is bound at its strapped address and its config
  // power-up never runs - a power-up written first could only disturb a PHY
  // that was already up.
  int w = sid_efuse_read(0x2c);
  uint32_t caldata = ((uint32_t)w != 0xffffffff) ? ((uint32_t)w & 0xffff) : 0;
  printf("emac: internal PHY: sid caldata 0x%04lx, scanning MDIO 0..31\n",
         (unsigned long)caldata);
  for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
    phy_probe_address(addr);

  // The config device (16 + PHY_ADR, the one answering 0xc000 in reg 2,
  // AC300 manual 4.2) carries the power-up and the RMII switch; locate it
  // whether or not the scan above already found a PHY.
  int cfg = PHY_NO_MDIO;
  for (int a = 16; a < 32; a++)
    if (mdio_read(a, MII_PHYID1) == 0xc000)
    {
      cfg = a;
      break;
    }

  if (phy_addr != PHY_NO_MDIO)
  {
    // Alive in its power-on state: the vendor binds it here and its
    // config_init only adds the RMII switch (cfg reg 06h = 0x0802), no
    // power-up runs.
    if (16 + phy_addr < 32)
      mdio_write(16 + phy_addr, 0x06, 0x0802);
  }
  else if (cfg != PHY_NO_MDIO)
  {
    printf("emac: internal PHY: config device at MDIO %d (PHY address %d)\n",
           cfg, cfg - 16);
    // The Zero2W's working AC300 is fed two SoC clocks before its PHY driver
    // runs (the device tree's "ephy" = EPHY_25M and "pwm" = a 2 MHz PWM5);
    // on the H96 the EPHY's analog/eFuse block stays dead until they are
    // present, so bring them up first and power-cycle below with them on.
    ac300_clock_ephy();
    ac300_clock_pwm5();
    // The reset default before any power-up write (reg00 = 0x1f80).
    ac300_dump_cfg(cfg);
    // The decisive analog-power litmus: trigger the AC300's own eFuse
    // readout. All-zero SID registers mean its analog/eFuse block is
    // unpowered (a rail or the DLDO is off).
    ac300_efuse_read(cfg);
    // Power-cycle the EPHY so it re-latches CLKIN with the clocks present
    // (the proven bring-up); the power-up selects the 24 MHz CLKIN.
    ac300_power_cycle_vendor(cfg);
    for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
      phy_probe_address(addr);
    if (phy_addr == PHY_NO_MDIO)
    {
      // Diagnostics, then the Armbian sequence with the eFuse caldata: the
      // reg00 readback shows whether the power-up writes landed at all.
      printf("emac: internal PHY: no PHY after the vendor power-up; "
             "armbian retry\n");
      ac300_dump_cfg(cfg);
      ac300_power_up(cfg, caldata);
      udelay(500 * 1000);
      ac300_dump_cfg(cfg);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr == PHY_NO_MDIO)
    {
      // Last resort: the AC300 manual's literal power-on order (shutdown
      // released before the reset), then the eFuse readout again.
      printf("emac: internal PHY: no PHY after the armbian power-up; "
             "manual-order retry\n");
      ac300_power_up_manual_order(cfg);
      ac300_efuse_read(cfg);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr == PHY_NO_MDIO)
    {
      printf("emac: internal PHY: no PHY; retry with the mainline sequence\n");
      ac300_power_up(cfg, caldata);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr == PHY_NO_MDIO)
    {
      // The syscon's SHUTDOWN bit powers the EPHY domain up when clear
      // (manual 3.5.4.2); the vendor keeps it set. Try it clear with the
      // clocks running.
      printf("emac: internal PHY: no PHY; retry with syscon SHUTDOWN=0\n");
      EMAC_SYSCON_REG &= ~EMAC_EPHY_SHUTDOWN;
      udelay(10 * 1000);
      printf("emac: syscon 0x%x = 0x%08lx\n", EMAC_SYSCON_OFFSET,
             (unsigned long)EMAC_SYSCON_REG);
      ac300_power_up(cfg, caldata);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr != PHY_NO_MDIO)
      mdio_write(cfg, 0x06, 0x0802);  // the vendor's RMII switch
  }
  else
  {
    // No config device answered: the blind per-candidate power-up sweep.
    int cand[34];
    int n = 0;
    cand[n++] = EMAC_PHY_ADDRESS;
    if (EMAC_PHY_ADDRESS != 0)
      cand[n++] = 0;
    for (int addr = 1; addr < 32; addr++)
      if (addr != EMAC_PHY_ADDRESS)
        cand[n++] = addr;
    for (int i = 0; i < n && phy_addr == PHY_NO_MDIO; i++)
      if (ac300_enable(cand[i]))
        phy_probe_address(cand[i]);
  }
  if (phy_addr == PHY_NO_MDIO)
  {
    // What the MDIO bus returns: ffffffff = no transaction (the MAC's SMI is
    // not up), 0000 = nothing at the address, 00000044 = a live EPHY.
    // cfg@16 is the litmus test for the SMI reaching the on-die EPHY at all:
    // the config device at 16 + PHY_ADR answers 0000c000 there (SYS_BIAS1)
    // even powered down, so a nonzero cfg@16 with id[] empty means the SMI is
    // fine but the power-up did not bring the PHY up.
    printf("emac: no internal PHY; MDIO id[0..3] = %08lx %08lx %08lx %08lx, cfg@16 = %08lx\n",
           (unsigned long)mdio_read(0, MII_PHYID1),
           (unsigned long)mdio_read(1, MII_PHYID1),
           (unsigned long)mdio_read(2, MII_PHYID1),
           (unsigned long)mdio_read(3, MII_PHYID1),
           (unsigned long)mdio_read(16, MII_PHYID1));
    ac300_dump_bus();
    if (cfg != PHY_NO_MDIO)
      ac300_dump_cfg(cfg);
  }
  emac_soft_reset();
  EMAC_REG(0x04) = (8 << EMAC_BURST_LEN_SHIFT);
#endif
#else
  emac_init_syscon(false);
  emac_soft_reset();

  // Set burst length to 8 (matching Linux driver)
  EMAC_REG(0x04) = (8 << EMAC_BURST_LEN_SHIFT);

  phy_probe();
  if (phy_addr == PHY_NO_MDIO)
    printf("emac: no PHY on MDIO - check AWBM_BOARD_EMAC_PHY_ADDRESS and the "
           "board wiring (AWBM_BOARD_EMAC_USE_INTERNAL_PHY enables the "
           "SoC-internal PHY)\n");
#endif

  phy_init();

#if EMAC_FALL_BACK_TO_INTERNAL_PHY && !EMAC_EPHY_I2C_ADDR
  if (phy_is_internal && phy_addr != PHY_NO_MDIO)
  {
    // The power-up only brought the EPHY's digital side up; complete the
    // analog path, then restart autonegotiation on the configured trims.
    ac300_config_init(phy_addr, 16 + phy_addr);
    mdio_write(phy_addr, MII_BMCR, MII_BMCR_AUTOEN | MII_BMCR_ANRESTART);
  }
#endif

  uint8_t mac[6];
  hardware_get_mac_address(mac);
  emac_set_mac_address(mac);
  printf("emac: MAC %02x:%02x:%02x:%02x:%02x:%02x, %s PHY\n", mac[0], mac[1],
      mac[2], mac[3], mac[4], mac[5],
      phy_is_internal ? "internal" : "external");

  emac_init_rings();

  // Receive: strip the pad / FCS, check the CRC, and use the normal address
  // filter (the frames for MAC address 0, broadcast and the multicast
  // addresses selected by the hash table pass).
  EMAC_REG(0x24) = EMAC_RX_EN | EMAC_RX_STRIP_FCS | EMAC_RX_CHECK_CRC;
  EMAC_REG(0x38) = 0;
  EMAC_REG(0x28) = EMAC_RX_DMA_EN;
  // Transmit: the frame must be complete in the FIFO before it goes out
  // (TX_MD), which avoids underruns with a polling submit path.
  EMAC_REG(0x10) = EMAC_TX_EN;
  EMAC_REG(0x14) = EMAC_TX_DMA_EN | EMAC_TX_MD;
  // No interrupts are used; RX_P, TX_P and the rest stay masked.
  EMAC_REG(0x0c) = 0;
  EMAC_REG(0x08) = 0xffffffff;  // clear everything that is pending

  emac_update_link();
}

void emac_start(bool start)
{
  if (start)
  {
    for (int i = 0; i < EMAC_NUM_DESC; i++)
      emac_rx_rearm(i);
    EMAC_REG(0x28) = EMAC_RX_DMA_EN | EMAC_RX_DMA_START;
    EMAC_REG(0x24) |= EMAC_RX_EN;
    EMAC_REG(0x14) = EMAC_TX_DMA_EN | EMAC_TX_MD | EMAC_TX_DMA_START;
    EMAC_REG(0x10) |= EMAC_TX_EN;

    // Wait for auto-negotiation to complete before the first transfer.
    // The LINK bit can be set before auto-negotiation finishes, so we need
    // to wait for both link up and auto-negotiation complete.
    uint32_t start_ms = sys_get_msec();
    do
    {
      emac_update_link();
      if (link_up)
      {
        // Check if auto-negotiation is complete
        int bmsr = mdio_read(phy_addr, MII_BMSR);
        if (bmsr > 0 && (bmsr & MII_BMSR_ANCOMPL))
          break;
      }
      udelay(10 * 1000);
    } while (sys_get_msec() - start_ms < 5000);

    if (!link_up)
      printf("emac: no link after 5 s (cable connected? PHY powered?)\n");
    else
      printf("emac: auto-negotiation complete, link stable\n");
  }
  else
  {
    EMAC_REG(0x10) &= ~EMAC_TX_EN;
    EMAC_REG(0x24) &= ~EMAC_RX_EN;
    EMAC_REG(0x14) &= ~EMAC_TX_DMA_EN;
    EMAC_REG(0x28) &= ~EMAC_RX_DMA_EN;
  }
}

void emac_shutdown(void)
{
  emac_start(false);

  if (!phy_is_internal && phy_addr != PHY_NO_MDIO)
    mdio_write(phy_addr, MII_BMCR, MII_BMCR_PWDN);
}

void emac_eth_send(void *packet, int len)
{
  if (len > EMAC_TX_BUF_SIZE_MASK)
  {
    printf("emac: dropping frame of %d bytes\n", len);
    return;
  }
  if (len < 60)
    len = 60;  // the EMAC pads and appends the CRC itself

  int idx = tx_index;
  // The DMA engine clears the OWN bit when the frame is on the wire.
  uint32_t start = sys_get_msec();
  while (tx_desc[idx].status & EMAC_TX_OWN)
    if (sys_get_msec() - start > 100)
    {
      printf("emac: transmit engine stalled\n");
      return;
    }

  memcpy((void *)&tx_buf[idx][0], packet, len);

  tx_desc[idx].control = (len & EMAC_TX_BUF_SIZE_MASK) | EMAC_TX_FIRST_DESC |
                         EMAC_TX_LAST_DESC | EMAC_TX_INT_CTL;
  tx_desc[idx].status = EMAC_TX_OWN;

  tx_index = (idx + 1) % EMAC_NUM_DESC;
  EMAC_REG(0x14) |= EMAC_TX_DMA_START;
}

int emac_eth_recv(uint8_t **packetp)
{
  *packetp = NULL;

  // The RX DMA suspends when it cannot acquire the next descriptor; it
  // resumes when RX_DMA_START is written.
  if (EMAC_REG(0x08) & EMAC_RX_BUF_UNAVAIL_INT)
  {
    EMAC_REG(0x08) = EMAC_RX_BUF_UNAVAIL_INT;
    EMAC_REG(0x28) |= EMAC_RX_DMA_START;
  }

  int len = 0;
  bool frame = false;

  while (!(rx_desc[rx_index].status & EMAC_RX_OWN))
  {
    uint32_t status = rx_desc[rx_index].status;
    uint32_t flen = (status >> EMAC_RX_FRM_LEN_SHIFT) & EMAC_RX_FRM_LEN_MASK;
    bool first = (status & EMAC_RX_FIRST_DESC) != 0;
    bool last = (status & EMAC_RX_LAST_DESC) != 0;
    bool error = (status & EMAC_RX_ERR_MASK) != 0;
    int idx = rx_index;

    rx_index = (idx + 1) % EMAC_NUM_DESC;

    if (flen > EMAC_RX_BUF_SIZE_MASK)
      flen = EMAC_RX_BUF_SIZE_MASK;

    if (first && !frame)
    {
      frame = true;
      len = 0;
    }

    if (frame)
    {
      if (len + flen <= (int)sizeof rx_frame)
      {
        memcpy(&rx_frame[len], (const void *)&rx_buf[idx][0], flen);
        len += flen;
      }
      else
      {
        printf("emac: oversize frame (%u bytes), dropping\n",
               (unsigned)(len + flen));
        frame = false;
        len = 0;
      }
    }

    // The data of this descriptor has been copied out, so the DMA engine
    // can have it again.
    emac_rx_rearm(idx);

    if (last && frame)
    {
      if (error)
      {
        frame = false;
        len = 0;
        continue;
      }
      *packetp = rx_frame;
      return len;
    }
  }

  return 0;
}

void emac_free_pkt(void)
{
  // emac_eth_recv() copied the frame into its own buffer, so there is
  // nothing to release.
}

// Link state for a polling network stack.
bool emac_get_link_state(void)
{
  emac_update_link();
  return link_up;
}


#if AWBM_EMAC_AC300_DIAG
// Standalone diagnostic for the EMAC1 built-in AC300 EPHY, run before the
// network init on a board whose Ethernet hangs on another instance (the
// OrangePi Zero2). It powers the EPHY up exactly the way emac_init()'s
// internal-PHY path does and prints every step, so the sequence and the
// eFuse / analog-domain state can be read off real silicon. It leaves
// emac_base as it found it and does not touch EMAC0.
void emac_diag_ac300(void)
{
  printf("emac: AC300 diag: start, EMAC1 0x%08lx\n", (unsigned long)EMAC1_BASE);
  uint32_t saved_base = emac_base;
  emac_base = EMAC1_BASE;

  // EMAC1's AHB gate and block reset only.
  EMAC_BGR_REG |= EMAC1_AHB_GATING;
  EMAC_BGR_REG &= ~EMAC1_RST;
  udelay(1000);
  EMAC_BGR_REG |= EMAC1_RST;
  udelay(EMAC_RESET_SETTLE_US);
  printf("emac: AC300 diag: ccu 0x97c = 0x%08lx\n", (unsigned long)EMAC_BGR_REG);

  // Internal SMI, PHY_SELECT=0, RMII, 24 MHz reference, PHY address 0,
  // SHUTDOWN = 1: the value that reaches the AC300 config block.
  EMAC_EPHY_CLK_REG1 = 0x00053fe1;
  printf("emac: AC300 diag: syscon 0x34 = 0x%08lx\n",
         (unsigned long)EMAC_EPHY_CLK_REG1);

  int w = sid_efuse_read(0x2c);
  uint32_t caldata = ((uint32_t)w != 0xffffffff) ? ((uint32_t)w & 0xffff) : 0;
  printf("emac: AC300 diag: sid caldata 0x%04lx\n", (unsigned long)caldata);

  // A PHY alive in its power-on state is found before anything is written.
  for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
    phy_probe_address(addr);

  int cfg = PHY_NO_MDIO;
  for (int a = 16; a < 32; a++)
    if (mdio_read(a, MII_PHYID1) == 0xc000)
    {
      cfg = a;
      break;
    }
  printf("emac: AC300 diag: cfg@%d, PHY at %d after the initial scan\n", cfg,
         phy_addr);

  if (phy_addr != PHY_NO_MDIO)
  {
    printf("emac: AC300 diag: PHY alive before any power-up\n");
  }
  else if (cfg != PHY_NO_MDIO)
  {
    // The decisive analog-power litmus before any power-up.
    ac300_efuse_read(cfg);
    ac300_power_up_vendor(cfg);
    for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
      phy_probe_address(addr);
    if (phy_addr == PHY_NO_MDIO)
    {
      printf("emac: AC300 diag: no PHY after vendor; armbian retry\n");
      ac300_dump_cfg(cfg);
      ac300_power_up(cfg, caldata);
      udelay(500 * 1000);
      ac300_dump_cfg(cfg);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr == PHY_NO_MDIO)
    {
      printf("emac: AC300 diag: no PHY after armbian; manual order\n");
      ac300_power_up_manual_order(cfg);
      ac300_efuse_read(cfg);
      for (int addr = 0; addr < 32 && phy_addr == PHY_NO_MDIO; addr++)
        phy_probe_address(addr);
    }
    if (phy_addr != PHY_NO_MDIO)
      mdio_write(cfg, 0x06, 0x0802);  // the vendor's RMII switch
  }

  if (phy_addr != PHY_NO_MDIO)
  {
    printf("emac: AC300 diag: PHY up, id %08lx, bmcr %04x, bmsr %04x\n",
           (unsigned long)phy_id, mdio_read(phy_addr, MII_BMCR) & 0xffff,
           mdio_read(phy_addr, MII_BMSR) & 0xffff);
    emac_soft_reset();  // completes only when the RMII reference clock runs
  }
  else
  {
    printf("emac: AC300 diag: NO PHY\n");
    ac300_dump_bus();
    if (cfg != PHY_NO_MDIO)
      ac300_dump_cfg(cfg);
  }

  emac_base = saved_base;
}
#endif
