// Hardware definitions for the H616 EMAC (Gigabit Ethernet MAC) controller.
// Offsets and bit positions are from Allwinner H616 User Manual V1.0,
// chapter 6 ("EMAC"); the clock and syscon bits are from chapter 3.
//
// The H616 has two EMAC instances:
//   EMAC0 at 0x05020000 - RGMII/GMII/MII/RMII pins on Port I, for an
//                         external PHY (e.g. Realtek RTL8211F).
//   EMAC1 at 0x05030000 - connected to the built-in 100 MBit PHY.
// The driver picks the instance at run time, so all register access goes
// through emac_base.

#ifndef __EMAC_H616_H__
#define __EMAC_H616_H__

#include <stdint.h>
#include <stdbool.h>
#include "util.h"  // MEM(), BIT()

#define EMAC0_BASE 0x05020000
#define EMAC1_BASE 0x05030000

// Instance that is currently in use (emac_h616.c).
extern uint32_t emac_base;

#define EMAC_REG(n) MEM(emac_base + (n))

// EMAC_REG_BASCTL0 (0x00)
#define EMAC_SPEED_SHIFT 2
#define EMAC_SPEED_1000 (0U << EMAC_SPEED_SHIFT)
#define EMAC_SPEED_10 (2U << EMAC_SPEED_SHIFT)
#define EMAC_SPEED_100 (3U << EMAC_SPEED_SHIFT)
#define EMAC_LOOPBACK BIT(1)
#define EMAC_FULL_DUPLEX BIT(0)

// EMAC_REG_BASCTL1 (0x04)
#define EMAC_BURST_LEN_SHIFT 24
#define EMAC_RX_TX_PRI BIT(1)
#define EMAC_SOFT_RST BIT(0)  // self-clearing

// EMAC_REG_INTSTA (0x08, write 1 to clear) / EMAC_REG_INTEN (0x0c)
#define EMAC_RGMII_LINK_INT BIT(16)
#define EMAC_RX_EARLY_INT BIT(13)
#define EMAC_RX_OVERFLOW_INT BIT(12)
#define EMAC_RX_TIMEOUT_INT BIT(11)
#define EMAC_RX_DMA_STOPPED_INT BIT(10)
#define EMAC_RX_BUF_UNAVAIL_INT BIT(9)
#define EMAC_RX_INT BIT(8)
#define EMAC_TX_EARLY_INT BIT(5)
#define EMAC_TX_UNDERFLOW_INT BIT(4)
#define EMAC_TX_TIMEOUT_INT BIT(3)
#define EMAC_TX_BUF_UNAVAIL_INT BIT(2)
#define EMAC_TX_DMA_STOPPED_INT BIT(1)
#define EMAC_TX_INT BIT(0)

// EMAC_REG_TXCTL0 (0x10)
#define EMAC_TX_EN BIT(31)
#define EMAC_TX_FRM_LEN_CTL BIT(30)  // 1: frames up to 16384 bytes

// EMAC_REG_TXCTL1 (0x14)
#define EMAC_TX_DMA_START BIT(31)  // self-clearing
#define EMAC_TX_DMA_EN BIT(30)
#define EMAC_TX_TH_SHIFT 8
#define EMAC_TX_MD BIT(1)
#define EMAC_FLUSH_TX_FIFO BIT(0)

// EMAC_REG_TXDESCLIST (0x20): base of the TX descriptor list, 4 byte aligned.

// EMAC_REG_RXCTL0 (0x24)
#define EMAC_RX_EN BIT(31)
#define EMAC_RX_FRM_LEN_CTL BIT(30)
#define EMAC_JUMBO_FRM_EN BIT(29)
#define EMAC_RX_STRIP_FCS BIT(28)
#define EMAC_RX_CHECK_CRC BIT(27)
#define EMAC_RX_PAUSE_FRM_MD BIT(17)
#define EMAC_RX_FLOW_CTL_EN BIT(16)

// EMAC_REG_RXCTL1 (0x28)
#define EMAC_RX_DMA_START BIT(31)  // self-clearing
#define EMAC_RX_DMA_EN BIT(30)

// EMAC_REG_RXDESCLIST (0x34)

// EMAC_REG_RXFRMFLT (0x38)
#define EMAC_DIS_ADDR_FILTER BIT(31)
#define EMAC_DIS_BROADCAST BIT(17)
#define EMAC_RX_ALL_MULTICAST BIT(16)
#define EMAC_HASH_MULTICAST BIT(9)
#define EMAC_HASH_UNICAST BIT(8)
#define EMAC_RX_ALL BIT(0)

// EMAC_REG_MIICMD (0x48) / EMAC_REG_MIIDATA (0x4c)
#define EMAC_MDC_DIV_SHIFT 20
#define EMAC_MDC_DIV_16 (0U << EMAC_MDC_DIV_SHIFT)
#define EMAC_MDC_DIV_32 (1U << EMAC_MDC_DIV_SHIFT)
#define EMAC_MDC_DIV_64 (2U << EMAC_MDC_DIV_SHIFT)
#define EMAC_MDC_DIV_128 (3U << EMAC_MDC_DIV_SHIFT)
// The MDC clock is derived from the AHB clock, which is between 24 MHz and
// 200 MHz depending on the configuration; MDC has to stay below 2.5 MHz,
// so divide by 128.
#define EMAC_MDC_DIV EMAC_MDC_DIV_128
#define EMAC_PHY_ADDR_SHIFT 12
#define EMAC_PHY_REG_SHIFT 4
#define EMAC_MII_WR BIT(1)
#define EMAC_MII_BUSY BIT(0)

// EMAC_REG_MACADDRHI0 (0x50) / EMAC_REG_MACADDRLO0 (0x54)

// EMAC_REG_TXDMASTA (0xb0) / EMAC_REG_RXDMASTA (0xc0): state in bits 22:20.
#define EMAC_DMA_STA_SHIFT 20

// EMAC_REG_RGMII_STA (0xd0)
#define EMAC_RGMII_LINK BIT(3)
#define EMAC_RGMII_SPEED_SHIFT 1
#define EMAC_RGMII_DUPLEX BIT(0)

// Descriptor words. Each descriptor is 4 words: status, control, buffer
// address, next descriptor address (manual 6.3.4 ff).
struct emac_desc {
  volatile uint32_t status;
  volatile uint32_t control;
  volatile uint32_t buffer_address;
  volatile uint32_t next_descriptor;
};

// TX descriptor word 0.
#define EMAC_TX_OWN BIT(31)  // set to hand the descriptor over to the DMA
// TX descriptor word 1 (manual 6.3.5.2). Note that the frame length is
// *not* in the status word on this IP as it is on the H3's EMAC, it goes
// into the 11 bit BUF_SIZE field of the control word.
#define EMAC_TX_INT_CTL BIT(31)
#define EMAC_TX_LAST_DESC BIT(30)
#define EMAC_TX_FIRST_DESC BIT(29)
#define EMAC_TX_CHECKSUM_SHIFT 27
#define EMAC_TX_NO_CRC BIT(26)
#define EMAC_TX_BUF_SIZE_MASK 0x7ff

// RX descriptor word 0 (manual 6.3.6.1).
#define EMAC_RX_OWN BIT(31)
#define EMAC_RX_DAF_FAIL BIT(30)
#define EMAC_RX_FRM_LEN_SHIFT 16
#define EMAC_RX_FRM_LEN_MASK 0x3fff
#define EMAC_RX_NO_BUF_ERR BIT(14)
#define EMAC_RX_SAF_FAIL BIT(13)
#define EMAC_RX_OVERFLOW_ERR BIT(11)
#define EMAC_RX_FIRST_DESC BIT(9)
#define EMAC_RX_LAST_DESC BIT(8)
#define EMAC_RX_HEADER_ERR BIT(7)
#define EMAC_RX_COLLATION_ERR BIT(6)
#define EMAC_RX_LENGTH_ERR BIT(4)
#define EMAC_RX_PHY_ERR BIT(3)
#define EMAC_RX_CRC_ERR BIT(1)
#define EMAC_RX_PAYLOAD_ERR BIT(0)
#define EMAC_RX_ERR_MASK                                             \
  (EMAC_RX_DAF_FAIL | EMAC_RX_NO_BUF_ERR | EMAC_RX_SAF_FAIL |        \
      EMAC_RX_OVERFLOW_ERR | EMAC_RX_HEADER_ERR | EMAC_RX_COLLATION_ERR | \
      EMAC_RX_LENGTH_ERR | EMAC_RX_PHY_ERR | EMAC_RX_CRC_ERR |       \
      EMAC_RX_PAYLOAD_ERR)
// RX descriptor word 1.
#define EMAC_RX_INT_CTL BIT(31)
#define EMAC_RX_BUF_SIZE_MASK 0x7ff

// EMAC_EPHY_CLK_REG0 in the SYS_CFG block (base 0x03000000, offset 0x0030,
// reset value 0x00058000, i.e. PHY address 5 and the 24 MHz reference
// selected).
#define SYS_CFG_BASE 0x03000000
#define EMAC_EPHY_CLK_REG0 MEM(SYS_CFG_BASE + 0x0030)
#define EMAC_XMII_SEL BIT(27)     // 1: use the external SMI/MII interface
#define EMAC_EPHY_MODE_SHIFT 25
#define EMAC_PHY_ADDR_CFG_SHIFT 20
#define EMAC_EPHY_CLK_24MHZ BIT(18)  // 0: 25 MHz reference
#define EMAC_LED_POL BIT(17)
#define EMAC_EPHY_SHUTDOWN BIT(16)  // 1: shut the internal PHY down
#define EMAC_PHY_SELECT BIT(15)     // 1: use the *internal* 100 MBit PHY
#define EMAC_RMII_EN BIT(13)
#define EMAC_ETXDC_SHIFT 10      // TX RGMII delay in 100 ps steps
#define EMAC_ERXDC_SHIFT 5       // RX RGMII delay in 100 ps steps
#define EMAC_ERXIE BIT(4)
#define EMAC_ETXIE BIT(3)
#define EMAC_EPIT_RGMII BIT(2)  // 1: RGMII (0: MII)
#define EMAC_ETCS_EXTERNAL_CLK (1U << 0)  // external TX clock for GMII/RGMII

// Standard MII register addresses (IEEE 802.3 clause 22).
#define MII_BMCR 0
#define MII_BMSR 1
#define MII_PHYID1 2
#define MII_PHYID2 3
#define MII_ANAR 4
#define MII_ANLPAR 5
#define MII_ANER 6
#define MII_ANSTATUS 9  // 1000BASE-T status
#define MII_GPCS 10     // general purpose register ("extended status")
#define MII_SR 17       // extended status register (Realtek and others)

#define MII_BMCR_RESET BIT(15)
#define MII_BMCR_LOOPBACK BIT(14)
#define MII_BMCR_SPEED100 BIT(13)
#define MII_BMCR_AUTOEN BIT(12)
#define MII_BMCR_PWDN BIT(11)
#define MII_BMCR_ISOLATE BIT(10)
#define MII_BMCR_ANRESTART BIT(9)
#define MII_BMCR_FULLDUPLEX BIT(8)

#define MII_BMSR_EXTSTATUS BIT(8)
#define MII_BMSR_ANCOMPL BIT(5)
#define MII_BMSR_LINK BIT(2)

// Bits advertised in MII_ANAR / MII_ANLPAR.
#define MII_ANLPAR_EXT_STATUS BIT(8)
#define MII_ANLPAR_100BASE_X_FD BIT(6)
#define MII_ANLPAR_100BASE_X_HD BIT(5)
#define MII_ANLPAR_10BASE_T_FD BIT(4)
#define MII_ANLPAR_10BASE_T_HD BIT(3)
// MII_ANSTATUS (1000BASE-T status).
#define MII_ANSTATUS_1000_FD BIT(9)
#define MII_ANSTATUS_1000_HD BIT(8)
// MII_GPCS (extended status).
#define MII_GPCS_1000BASE_T_FD BIT(7)
#define MII_GPCS_1000BASE_T_HD BIT(6)
#define MII_GPCS_100BASE_T2_FD BIT(5)
#define MII_GPCS_100BASE_X_FD BIT(4)
#define MII_GPCS_100BASE_T2_HD BIT(3)
#define MII_GPCS_100BASE_T_HD BIT(2)
#define MII_GPCS_10BASE_T_FD BIT(1)
#define MII_GPCS_10BASE_T_HD BIT(0)

// -----------------------------------------------------------------------------
// Driver interface (emac_h616.c). These are the entry points a network stack
// uses; they match the H3 driver's (lib-h3's <device/emac.h> declares only
// the first three, network.c declares the rest itself), so a stack only has
// to switch the header. The driver does its own CCU gating (EPHY_25M_CLK_REG,
// EMAC_BGR_REG) and PI pin multiplexing in emac_init(), i.e. the H3 sequence
// "BUS_CLK_GATING0/BUS_SOFT_RST0 |= BIT(17)" must not be repeated here -
// those H3 CCU registers do not exist on the H616.
// -----------------------------------------------------------------------------

// Clock, pins, syscon, PHY probe/reset, MAC address, descriptor rings.
extern void emac_init(void);
// Start (true) / stop the DMA engines. emac_start(true) waits up to 4 s for
// the link to come up (auto-negotiation).
extern void emac_start(bool start);
extern void emac_shutdown(void);
// Submit a frame; len < 60 is padded, the CRC is appended by the hardware.
extern void emac_eth_send(void *packet, int len);
// Return the length of the next received frame and point *packetp at it, or
// 0 with *packetp == NULL if there is none. The buffer belongs to the driver
// and stays valid until the next call.
extern int emac_eth_recv(uint8_t **packetp);
extern void emac_free_pkt(void);
// Evaluate the link state (reads the PHY, programs speed and duplex) and
// return it.
extern bool emac_get_link_state(void);

#endif

