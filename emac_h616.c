// H616 EMAC network driver.
//
// The H616 has an EMAC block (Allwinner H616 User Manual V1.0, chapter 6)
// that is driven through a descriptor ring, plus a "SYS_CFG" syscon register
// that selects how the MAC is wired to a PHY. This driver supports
//
//  - EMAC0 + external PHY behind the RGMII interface (the pins are on Port I,
//    function select 2, PI0..PI16), and
//  - EMAC1 + the SoC's built-in 100 MBit PHY, which is completely
//    non-programmable (there is no MDIO access to it).
//
// Which of the two is used is decided at run time: the syscon register is
// programmed for an external PHY, the MDIO bus is scanned, and if no PHY
// answers, EMAC1 and the internal PHY are used.
//
// Like the H3's EMAC driver, this one is written for a polling loop, i.e.
// interrupts are not used.
//
// The H616 EMAC is clocked from the AHB bus clock (manual 6.1); the 25 MHz
// reference for an external PHY is produced by the CCU's EPHY_25M clock
// (PLL_PERI0(1X) / 24, with PLL_PERI0 = 24 MHz from the oscillator).

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "system.h"  // sys_get_msec(), udelay()
#include <util.h>

#include "ccu.h"
#include "ports.h"
#include "emac_h616.h"

// The CCU clock and reset control of the EMAC block (manual 3.3.5.151 and
// 3.3.5.152).
#define EPHY_25M_CLK_REG MEM(CCU_BASE + 0x0970)  // 31 SCLK_GATING, 30 PLL_PERI0_GATING
#define EMAC_BGR_REG MEM(CCU_BASE + 0x097c)
#define EMAC1_RST BIT(17)
#define EMAC0_RST BIT(16)  // 1 = de-asserted
#define EMAC1_AHB_GATING BIT(1)
#define EMAC0_AHB_GATING BIT(0)  // 1 = clock passes

// Security ID (eFuse) block; the MAC address is usually programmed into its
// first six bytes by the board vendor.
#define SID_BASE 0x03006000
#define SID_SDAT(n) MEM(SID_BASE + 0x100 + 4 * (n))
#define SID_CTRL_REG MEM(SID_BASE + 0x200)
#define SID_CTRL_START BIT(0)
#define SID_CTRL_READ BIT(8)
#define SID_CTRL_ADDR_SHIFT 9

// The 11 bit BUF_SIZE field of a descriptor is limited to 2047 bytes, so a
// network MTU of 1500 bytes always fits into a single descriptor.
#define EMAC_NUM_DESC 32
#define EMAC_BUFSZ 2048
#define EMAC_MAX_FRAME 2048

// RGMII clock delay taps on the Allwinner side, in 100 ps steps. The H616
// boards in the wild use PHYs with internal delays ("rgmii-id"), so the
// default is to not add a delay here; a board whose PHY has no delays needs
// values like EMAC_RGMII_TX_DELAY_TAPS 1 and EMAC_RGMII_RX_DELAY_TAPS 31.
#ifndef EMAC_RGMII_TX_DELAY_TAPS
#define EMAC_RGMII_TX_DELAY_TAPS 0
#endif
#ifndef EMAC_RGMII_RX_DELAY_TAPS
#define EMAC_RGMII_RX_DELAY_TAPS 0
#endif
// Some PHYs (Realtek RTL8211E / RTL8211F) need a write to a paged register
// to switch their internal RGMII clock delays on.
#ifndef EMAC_ENABLE_PHY_RGMII_DELAYS
#define EMAC_ENABLE_PHY_RGMII_DELAYS 1
#endif

// No MDIO for the internal PHY.
#define PHY_NO_MDIO 0xff

// The DMA engine reads and writes all of this, so it has to live in the
// non-cacheable area (the linker places the "UNCACHED" section at
// 0x4a000000, which mmu.c maps non-cacheable).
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
  // All EMAC0 signals use Port I function select 2 (manual 9.6.2.9). PI0 is
  // "RXD3", which carries the receive data clock on this SoC, so it must not
  // be skipped, as the H3 driver does for its RXD3.
  for (int i = 0; i <= 15; i++)
    set_pin_mode(PORTI, i, 2);
  // PI16 is the 25 MHz reference clock output for an external PHY. The
  // internal PHY does not need it, and the pin is unconnected on boards that
  // use the internal PHY, so it is safe to configure it in any case.
  set_pin_mode(PORTI, 16, 2);
}

// -----------------------------------------------------------------------------
// syscon / clock / reset
// -----------------------------------------------------------------------------

static void emac_init_syscon(bool internal, int phy_address)
{
  uint32_t clear = EMAC_XMII_SEL | EMAC_EPHY_CLK_24MHZ | EMAC_EPHY_SHUTDOWN |
                   EMAC_PHY_SELECT | EMAC_RMII_EN | EMAC_ERXIE | EMAC_ETXIE |
                   EMAC_EPIT_RGMII | 3U;  // "3U" is the ETCS field
  uint32_t set = 0;

  if (internal)
  {
    // The built-in PHY needs no RGMII delay taps, no SMI connection and no
    // 25 MHz output, and its "phy address" field is unused (there is no
    // MDIO), so it is left at the reset value.
    set = EMAC_PHY_SELECT;
  }
  else
  {
    // RGMII to an external PHY: the SMI (MDC/MDIO) connection is external,
    // the 25 MHz reference is fed to the PHY, and the TX clock is supplied
    // by the PHY (ETCS = 01), which is what RGMII and GMII need.
    clear |= (0x1fU << EMAC_PHY_ADDR_CFG_SHIFT) | (0x1fU << EMAC_ETXDC_SHIFT) |
             (0x1fU << EMAC_ERXDC_SHIFT);
    set = EMAC_XMII_SEL | EMAC_EPIT_RGMII | EMAC_ETCS_EXTERNAL_CLK |
          ((uint32_t)phy_address << EMAC_PHY_ADDR_CFG_SHIFT) |
          ((uint32_t)EMAC_RGMII_TX_DELAY_TAPS << EMAC_ETXDC_SHIFT) |
          ((uint32_t)EMAC_RGMII_RX_DELAY_TAPS << EMAC_ERXDC_SHIFT);
  }

  EMAC_EPHY_CLK_REG0 = (EMAC_EPHY_CLK_REG0 & ~clear) | set;
}

static void emac_enable_clocks(void)
{
  // 25 MHz reference: PLL_PERI0(1X) (= 24 MHz) divided by (M+1)*(P+1) = 1
  // (manual 3.3.5.151). Both the external PHY and the internal PHY use it.
  EPHY_25M_CLK_REG = BIT(31) | BIT(30);
  // AHB gate and reset release for both EMAC instances - the internal PHY
  // can only be reached through EMAC1, and enabling a clock that is not
  // used is harmless.
  EMAC_BGR_REG |= EMAC0_AHB_GATING | EMAC0_RST | EMAC1_AHB_GATING | EMAC1_RST;
  udelay(10);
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

// Realtek's "extended page 2" is reached by writing 0x0d20 to the page
// register 0x1f; register 0x1e on that page is the RGMII configuration
// register, whose bits 11 (RGIGA1) and 10 (RGIGA2) switch the internal
// RX and TX clock delays on. This is the sequence the vendor boot code uses
// on the boards with a Realtek RTL8211E / RTL8211F.
static void phy_enable_rgmii_delays(void)
{
#if EMAC_ENABLE_PHY_RGMII_DELAYS
  // PHYID1 of every Realtek Gigabit PHY is 0x001c.
  if (phy_addr == PHY_NO_MDIO || (phy_id >> 16) != 0x001c)
    return;

  if (mdio_write(phy_addr, 0x1f, 0x0d20) < 0)
    return;
  int val = mdio_read(phy_addr, 0x1e);
  if (val >= 0)
    mdio_write(phy_addr, 0x1e, val | BIT(11) | BIT(10));
  mdio_write(phy_addr, 0x1f, 0);
#endif
}

// Reset the PHY and enable auto-negotiation.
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

  phy_enable_rgmii_delays();

  mdio_write(phy_addr, MII_BMCR, MII_BMCR_AUTOEN | MII_BMCR_ANRESTART);
}

// Scan the MDIO bus for a PHY that answers with a usable PHYID1.
static void phy_probe(void)
{
  for (int addr = 0; addr < 32; addr++)
  {
    int id1 = mdio_read(addr, MII_PHYID1);
    if (id1 <= 0 || id1 == 0xffff)
      continue;
    int id2 = mdio_read(addr, MII_PHYID2);
    phy_addr = addr;
    phy_id = ((uint32_t)id1 << 16) | (uint32_t)(id2 & 0xffff);
    // uint32_t is "unsigned long" in this newlib, so the printf length
    // modifier has to be "l" (this is a -Wall -Wextra build).
    printf("emac: PHY at MDIO address %d, id %08lx\n", addr,
           (unsigned long)phy_id);
    return;
  }
  printf("emac: no PHY on the MDIO bus\n");
}

// Evaluate the link state and program the MAC's speed and duplex.
static void emac_update_link(void)
{
  if (phy_is_internal)
  {
    // The internal PHY is fixed at 100 MBit full duplex and only reports
    // the link state through the EMAC's RGMII status register.
    link_up = (EMAC_REG(0xd0) & EMAC_RGMII_LINK) != 0;
    link_speed = 100;
    link_duplex = true;
    EMAC_REG(0x00) = EMAC_SPEED_100 | EMAC_FULL_DUPLEX;
    return;
  }

  int bmsr = mdio_read(phy_addr, MII_BMSR);
  if (bmsr < 0)
  {
    link_up = false;
    return;
  }

  link_up = (bmsr & MII_BMSR_LINK) != 0;
  if (!link_up)
    return;

  int speed = 10;
  bool duplex = false;

  if (bmsr & MII_BMSR_ANCOMPL)
  {
    int anlp = mdio_read(phy_addr, MII_ANLPAR);
    int gpcs = (bmsr & MII_BMSR_EXTSTATUS) ? mdio_read(phy_addr, MII_GPCS) : 0;
    int gig = mdio_read(phy_addr, MII_ANSTATUS);
    if (anlp < 0)
      anlp = 0;
    if (gpcs < 0)
      gpcs = 0;
    if (gig < 0)
      gig = 0;

    if ((anlp & MII_ANLPAR_EXT_STATUS) && (gpcs & MII_GPCS_1000BASE_T_FD) &&
        (gig & MII_ANSTATUS_1000_FD))
    {
      speed = 1000;
      duplex = true;
    }
    else if ((anlp & MII_ANLPAR_EXT_STATUS) &&
             (gpcs & MII_GPCS_1000BASE_T_HD) && (gig & MII_ANSTATUS_1000_HD))
    {
      speed = 1000;
    }
    else if (anlp & MII_ANLPAR_100BASE_X_FD)
    {
      speed = 100;
      duplex = true;
    }
    else if (anlp & MII_ANLPAR_100BASE_X_HD)
    {
      speed = 100;
    }
    else if (anlp & MII_ANLPAR_10BASE_T_FD)
    {
      duplex = true;
    }
  }
  else
  {
    // No auto-negotiation: fall back to the PHY's forced settings.
    int bmcr = mdio_read(phy_addr, MII_BMCR);
    if (bmcr < 0)
      bmcr = 0;
    if (bmcr & MII_BMCR_SPEED100)
      speed = 100;
    duplex = (bmcr & MII_BMCR_FULLDUPLEX) != 0;
  }

  if (speed != link_speed || duplex != link_duplex)
  {
    printf("emac: link up at %d MBit %s duplex\n", speed,
        duplex ? "full" : "half");
    link_speed = speed;
    link_duplex = duplex;
  }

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

// -----------------------------------------------------------------------------
// MAC address
// -----------------------------------------------------------------------------

static int sid_read_word(int index)
{
  SID_CTRL_REG = SID_CTRL_START | SID_CTRL_READ |
                 ((index & 0x1f) << SID_CTRL_ADDR_SHIFT);

  for (int retry = 0; retry < 10000; retry++)
  {
    udelay(10);
    if (!(SID_CTRL_REG & SID_CTRL_START))
      return (int)SID_SDAT(index);
  }
  return -1;
}

// The H3 implementation of this function reads the address out of the
// EMAC's address registers, which u-boot programs; that is the first source
// here as well. If the registers are empty, the address programmed into the
// Security ID block is used, and as a last resort a locally administered
// address is derived from the SID contents.
int32_t hardware_get_mac_address(uint8_t *mac_address)
{
  uint32_t hi = EMAC_REG(0x50);
  uint32_t lo = EMAC_REG(0x54);

  if (hi && lo != 0xffffffff)
  {
    mac_address[0] = hi >> 8;
    mac_address[1] = hi;
    mac_address[2] = lo >> 24;
    mac_address[3] = lo >> 16;
    mac_address[4] = lo >> 8;
    mac_address[5] = lo;
    return 0;
  }

  int w0 = sid_read_word(0);
  int w1 = sid_read_word(1);
  // sid_read_word() returns -1 on timeout, so the "> 0" guards keep the
  // comparisons in the signed domain and the erased-word test compares as
  // unsigned (0xffffffff fits in neither domain silently).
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
}

static void emac_set_mac_address(const uint8_t *mac)
{
  EMAC_REG(0x50) = (mac[0] << 8) | mac[1];
  EMAC_REG(0x54) = ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
                   ((uint32_t)mac[4] << 8) | mac[5];
}

// -----------------------------------------------------------------------------
// descriptor rings
// -----------------------------------------------------------------------------

static void emac_init_rings(void)
{
  for (int i = 0; i < EMAC_NUM_DESC; i++)
  {
    tx_desc[i].buffer_address = (uint32_t)&tx_buf[i][0];
    // Address of the *next descriptor struct*; "struct emac_desc" is not an
    // array, so the "[0]" some vendor code writes after "&tx_desc[n]" is a
    // compile error here ("subscripted value is neither array nor pointer
    // nor vector"). 4 words = 16 byte per descriptor, so the linked-list
    // walk is on 16 byte strides, which is what the DMA engine expects.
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
// driver interface - the entry points the network stack uses (see the H3
// driver in lib-h3 for the same set)
// -----------------------------------------------------------------------------

void emac_init(void)
{
  emac_enable_clocks();
  emac_init_pins();

  // Start with the external RGMII PHY on EMAC0 and see whether one answers.
  emac_base = EMAC0_BASE;
  phy_is_internal = false;
  emac_init_syscon(false, 5);
  emac_soft_reset();

  phy_probe();
  if (phy_addr == PHY_NO_MDIO)
  {
    // No external PHY: the built-in 100 MBit PHY hangs off EMAC1.
    phy_is_internal = true;
    emac_base = EMAC1_BASE;
    emac_init_syscon(true, 0);
    emac_soft_reset();
  }

  phy_init();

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

    // Give auto-negotiation a chance to finish before the first transfer.
    uint32_t start_ms = sys_get_msec();
    do
    {
      emac_update_link();
      if (link_up)
        break;
      udelay(10 * 1000);
    } while (sys_get_msec() - start_ms < 4000);

    if (!link_up)
      printf("emac: no link after 4 s (cable connected? PHY powered?)\n");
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

