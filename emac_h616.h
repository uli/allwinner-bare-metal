// Hardware definitions for the H616 EMAC (Gigabit Ethernet MAC) controller.
// Offsets and bit positions are from Allwinner H616 User Manual V1.0,
// chapter 6 ("EMAC"); the clock and syscon bits are from chapter 3.
//
// The H616 has two EMAC instances, each with its own SYS_CFG register that
// programs the interface (EMAC_EPHY_CLK_REG0 / _REG1 below):
//   EMAC0 at 0x05020000 - the RGMII/GMII/MII/RMII pads on Port I
//                         (PI0..PI16, function select 2), for an external
//                         PHY, e.g. the OrangePi Zero2's Realtek RTL8211FS.
//   EMAC1 at 0x05030000 - the pads on Port A (PA0..PA9, function select 2,
//                         the dts group "rmii_pins"): the RMII bus of the
//                         H313 packages, e.g. the X96Q's 100 MBit PHY. On
//                         the H616/H618 it is also the pad-less link to the
//                         built-in AC300 EPHY (manual 6.1); on the H6 the
//                         "internal PHY" is the co-packaged AC200 chip.
// Which instance a board uses is a board decision (AWBM_BOARD_EMAC_INSTANCE),
// so every MAC register access goes through emac_base and every SYS_CFG
// access through the instance's syscon register (both emac_h616.c).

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
// MDC must stay below 2.5 MHz; with the AHB clock at 24 - 200 MHz that means
// divide by 128.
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
// TX descriptor word 1. The frame length is *not* in the status word as it is
// on the H3's EMAC; it goes into the 11 bit BUF_SIZE field of this word.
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
// Frames are dropped on these. HEADER_ERR (bit 7) and PAYLOAD_ERR (bit 0)
// are deliberately NOT in the mask: they are the result of the CHECK_CRC
// checksum offload (RX_CTL0 bit 27), which raises them on frames whose
// IPv4/payload checksum it cannot make sense of - including plain ARP - even
// though the frame's own CRC is intact. mainline's stmmac (ndesc_get_rx_status)
// likewise only drops on the error summary / length / MII errors and hands the
// checksum verdict to the stack; lwIP verifies checksums in software.
#define EMAC_RX_ERR_MASK                                             \
  (EMAC_RX_DAF_FAIL | EMAC_RX_NO_BUF_ERR | EMAC_RX_SAF_FAIL |        \
      EMAC_RX_OVERFLOW_ERR | EMAC_RX_COLLATION_ERR |                 \
      EMAC_RX_LENGTH_ERR | EMAC_RX_PHY_ERR | EMAC_RX_CRC_ERR)
// RX descriptor word 1.
#define EMAC_RX_INT_CTL BIT(31)
#define EMAC_RX_BUF_SIZE_MASK 0x7ff

// EMAC_EPHY_CLK_REG0 / _REG1 in the SYS_CFG block (base 0x03000000): EMAC0's
// is at offset 0x30 (reset value 0x00058000 = PHY address 5, 24 MHz
// reference), EMAC1's at 0x34, same layout. The manual documents 0x30 only;
// 0x34 is mainline's - sun50i-h616.dtsi passes syscon index 1 for emac1, and
// dwmac-sun8i.c adds syscon_idx * 4 to a 0x30 field offset.
#define SYS_CFG_BASE 0x03000000
#define EMAC_EPHY_CLK_REG0 MEM(SYS_CFG_BASE + 0x0030)
#define EMAC_EPHY_CLK_REG1 MEM(SYS_CFG_BASE + 0x0034)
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
// The MAC's pad interface is the combination of RMII_EN, EPIT and ETCS:
//   RGMII: EPIT = 1, ETCS = 10, RMII_EN = 0
//   RMII:  EPIT = 0, ETCS = 01, RMII_EN = 1   ("RMII enable overrides EPIT",
//          so the clock-source bit says "external")
//   MII:   EPIT = 0, ETCS = 00, RMII_EN = 0   (all at their reset value)
#define EMAC_EPIT_RGMII BIT(2)  // 1: RGMII/GMII (0: MII/RMII)
#define EMAC_ETCS_MASK 3U
// EMAC Transmit Clock Source (bits 1:0): 00 MII, 01 the PHY drives the TX
// clock, 10 the MAC generates the TX clock, 11 reserved. RGMII needs 10: the
// MAC supplies the 125 MHz GTX_CLK the PHY forwards with the data. 01 is for
// a PHY that drives the TX clock itself, as with RMII, whose 25 MHz REF_CLK
// comes from the PHY.
#define EMAC_ETCS_EXTERNAL_CLK (1U << 0)
#define EMAC_ETCS_INTERNAL_CLK (2U << 0)
// The TX/RX delay fields are bits 12:10 and 9:5, which is why the TX delay
// tops out at 700 ps and the RX at 3100 ps.
#define EMAC_ETXDC_MAX 7
#define EMAC_ERXDC_MAX 31

// Standard MII register addresses (IEEE 802.3 clause 22). A Gigabit link's
// speed and duplex come from register 10 (1000BASE-T *status*), NOT from the
// auto-negotiation registers; 4..6 are the base-page (10/100 MBit) abilities
// and 17 is vendor-specific.
#define MII_BMCR 0
#define MII_BMSR 1
#define MII_PHYID1 2
#define MII_PHYID2 3
#define MII_ANAR 4
#define MII_ANLPAR 5
#define MII_ANER 6
#define MII_CTRL1000 9   // 1000BASE-T control (ADVERTISE_1000FULL / _HALF)
#define MII_STAT1000 10  // 1000BASE-T status (the Gigabit speed / duplex)
#define MII_MSCR 17      // mode control (Realtek: forced-mode speed bits)
#define MII_SR 17        // status of extended registers (Realtek)

// Basic control (MII_BMCR).
#define MII_BMCR_RESET BIT(15)
#define MII_BMCR_LOOPBACK BIT(14)
#define MII_BMCR_SPEED100 BIT(13)
#define MII_BMCR_AUTOEN BIT(12)
#define MII_BMCR_PWDN BIT(11)
#define MII_BMCR_ISOLATE BIT(10)
#define MII_BMCR_ANRESTART BIT(9)
#define MII_BMCR_FULLDUPLEX BIT(8)

// Basic status (MII_BMSR).
#define MII_BMSR_EXTSTATUS BIT(8)  // extended status in r15/r10
#define MII_BMSR_ANCOMPL BIT(5)    // auto-negotiation complete
#define MII_BMSR_LINK BIT(2)       // the bit is LATCHED LOW, so
                                   // a link-down is only visible after the
                                   // first read has cleared it

// Base-page abilities advertised in MII_ANAR and read back from the link
// partner in MII_ANLPAR; the values here are the copper ones.
#define MII_ANLPAR_10HALF BIT(5)
#define MII_ANLPAR_10FULL BIT(6)
#define MII_ANLPAR_100HALF BIT(7)
#define MII_ANLPAR_100FULL BIT(8)
#define MII_ANLPAR_100BASE4 BIT(9)
#define MII_ANLPAR_PAUSE_CAP BIT(10)
#define MII_ANLPAR_PAUSE_ASYM BIT(11)
#define MII_ANLPAR_NPAGE BIT(15)
// 1000BASE-T is advertised in the *next page*, whose technology bits land on
// the same positions as the 10 MBit ones - which is why the Gigabit decision
// is taken from MII_STAT1000 and not from these bits.
#define MII_ANLPAR_1000_NP_HALF BIT(2)
#define MII_ANLPAR_1000_NP_FULL BIT(3)
#define MII_ANLPAR_1000_NP_REMSLAVE BIT(4)
#define MII_ANLPAR_1000_NP_RESCLAVE BIT(5)

// 1000BASE-T status (MII_STAT1000).
#define MII_STAT1000_MSFAIL BIT(15)      // master/slave resolution failure
#define MII_STAT1000_MSRES BIT(14)
#define MII_STAT1000_LOCAL_RX_OK BIT(13) // local receiver status
#define MII_STAT1000_REMOTE_RX_OK BIT(12)
#define MII_STAT1000_FULL BIT(11)        // 1000BASE-T full duplex
#define MII_STAT1000_HALF BIT(10)

// Realtek RTL8211E/F MII_MSCR (17) in forced mode: bit 3 selects 1000 Mb/s
// (with BMCR bit 13 cleared), bits 2:1 the duplex; not a clause-22 register.
#define MII_MSCR_1000MBPS BIT(3)

// Realtek's extended-register access (RTL821x_PAGE_SELECT): write the page
// number to this base-page register, then read / write the extended
// register of that page directly, and write 0 back afterwards to be on
// page 0 again.
#define MII_RTL821x_PAGE_SELECT 0x1f
// RTL8211F/FS (PHYID1 0x001c): on page 0xd08, extended register 0x11 bit 8 is
// the TX clock delay cell and extended register 0x15 bit 3 the RX one.
#define RTL8211F_DELAY_PAGE 0xd08
#define RTL8211F_DELAY_TX_REG 0x11
#define RTL8211F_DELAY_TX_BIT BIT(8)
#define RTL8211F_DELAY_RX_REG 0x15
#define RTL8211F_DELAY_RX_BIT BIT(3)
// RTL8211E: one register, page 0xd20 extended register 0x1e, whose bits 11
// (RGIGA1) and 10 (RGIGA2) select the internal delay ("11" = 2 ns both ways).
#define RTL8211E_DELAY_PAGE 0xd20
#define RTL8211E_DELAY_REG 0x1e
#define RTL8211E_DELAY_RX_BIT BIT(11)
#define RTL8211E_DELAY_TX_BIT BIT(10)

// -----------------------------------------------------------------------------
// Driver interface (emac_h616.c); the entry points match the H3 driver's, so a
// network stack only has to switch the header. emac_init() does its own CCU
// gating and pin multiplexing - the H3 sequence
// "BUS_CLK_GATING0/BUS_SOFT_RST0 |= BIT(17)" must not be repeated, those
// registers do not exist on the H616.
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

