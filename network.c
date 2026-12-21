// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"

#include "ccu.h"
#include "network.h"
#include "board.h"  // BOARD-SPECIFIC: AWBM_BOARD_HAS_EMAC
#include "util.h"
#include "system.h"

#ifdef AWBM_PLATFORM_h616
// The H616's driver is emac_h616.c; it exports the same entry points as
// lib-h3's H3 driver and declares them in its header.
#include "emac_h616.h"
#else
#include <device/emac.h>
#endif

#include <string.h>

extern void emac_eth_send(void*, int);
extern int emac_eth_recv(uint8_t **);
extern void emac_free_pkt(void);

static struct pbuf *eth_recv_pbuf(void)
{
  uint8_t *eth_data;
  int eth_data_count = emac_eth_recv(&eth_data);
  if (!eth_data_count)
    return NULL;

  struct pbuf* p = pbuf_alloc(PBUF_RAW, eth_data_count, PBUF_POOL);

  if(p != NULL)
    pbuf_take(p, eth_data, eth_data_count);

  emac_free_pkt();

  return p;
}

// BOARD-SPECIFIC (board.h AWBM_BOARD_HAS_EMAC): the four entry points below
// are the netif glue of a board that has an EMAC behind a PHY. On a board
// without Ethernet network_init() never runs, so they would all be dead code.
#if AWBM_BOARD_HAS_EMAC
static err_t netif_output(struct netif *netif, struct pbuf *p)
{
  (void)netif;
  // XXX: This is a lot of copying. (emac_eth_send() copies the buffer, too.)
  uint8_t send_buffer[p->tot_len];
  pbuf_copy_partial(p, send_buffer, p->tot_len, 0);
  emac_eth_send(send_buffer, p->tot_len);

  return ERR_OK;
}

static void netif_status_callback(struct netif *netif)
{
  printf("netif status changed %s\n", ip4addr_ntoa(netif_ip4_addr(netif)));
}

extern int32_t hardware_get_mac_address(uint8_t *mac_address);

static err_t _netif_init(struct netif *netif)
{
  uint8_t mac[6];

  netif->linkoutput = netif_output;
  netif->output     = etharp_output;
  netif->mtu        = 1500;
  netif->flags      = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP | NETIF_FLAG_MLD6;

  // Reads the MAC from the EMAC's registers, so the EMAC has to be clocked
  // and out of reset already (emac_init() did that); the H616 driver falls
  // back to the SID e-fuses and to a locally administered address.
  hardware_get_mac_address(mac);
  //printf("==mac %02X %02X %02X %02X %02X %02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  SMEMCPY(netif->hwaddr, mac, ETH_HWADDR_LEN);
  netif->hwaddr_len = ETH_HWADDR_LEN;

  return ERR_OK;
}
#endif  // AWBM_BOARD_HAS_EMAC

struct netif netif_eth0 = {};

void network_task(void)
{
  struct pbuf *p = NULL;

#ifdef AWBM_PLATFORM_h616
  // lwIP is NO_SYS=1 with LWIP_NETIF_LOOPBACK=1: a packet for our own address
  // is queued by netif_loop_output() and has to be fed back from here. This
  // runs before the link check, because the loop interface has no link state.
  netif_poll_all();
#endif

#if AWBM_BOARD_HAS_EMAC
  // Keep the netif's link state in step with the hardware: the driver
  // evaluates the PHY on demand, so a cable plugged in after boot, a PHY
  // reset or a late auto-negotiation are picked up here. A call costs a few
  // MDIO transfers, which the main loop tolerates.
  bool link = emac_get_link_state();
  bool link_was_up = netif_is_link_up(&netif_eth0) != 0;

  if (link != link_was_up) {
    if (link)
      netif_set_link_up(&netif_eth0);
    else
      netif_set_link_down(&netif_eth0);
  }
#endif  // AWBM_BOARD_HAS_EMAC

  if (!netif_is_link_up(&netif_eth0))
    return;

  do {
#if 0	// XXX
    if(link_state_changed()) {
      if(link_is_up()) {
        netif_set_link_up(&netif_eth0);
      } else {
        netif_set_link_down(&netif_eth0);
      }
    }
#endif

    /* Check for received frames, feed them to lwIP */
    p = eth_recv_pbuf();

    if(p != NULL) {
      if(netif_eth0.input(p, &netif_eth0) != ERR_OK) {
        pbuf_free(p);
      }
    }

    sys_check_timeouts();	/* lwip timers */
  } while (p);
}

void network_if_start(void)
{
#if !AWBM_BOARD_HAS_EMAC
  // BOARD-SPECIFIC (board.h AWBM_BOARD_HAS_EMAC): no Ethernet on this board,
  // see network_init(). emac_start() is MDIO and MAC register traffic on a
  // module that was never clocked here, so it must not run.
  return;
#else
  // slow and/or blocking stuff

  // start the MAC and PHY
  emac_start(1);
  printf("emac started\n");

  // emac_start() waited for auto-negotiation, but a missing cable leaves the
  // link down; report the PHY's real state instead of an assumed one.
  if (emac_get_link_state())
    netif_set_link_up(&netif_eth0);
  else
    netif_set_link_down(&netif_eth0);
#endif  // AWBM_BOARD_HAS_EMAC
}

void network_if_stop(void)
{
#if !AWBM_BOARD_HAS_EMAC
  return;
#else
  netif_set_link_down(&netif_eth0);
  emac_shutdown();
#endif  // AWBM_BOARD_HAS_EMAC
}

void network_init(void)
{
#if !AWBM_BOARD_HAS_EMAC
  // BOARD-SPECIFIC (board.h AWBM_BOARD_HAS_EMAC): no Ethernet MAC/PHY on this
  // board, so nothing is brought up: the gated EMAC register block is never
  // read (reading a gated Allwinner module can stall the AHB), the MDIO bus
  // no PHY answers on is never scanned (a full phy_probe() costs ~3 s), and
  // netif_eth0 stays zeroed, so network_task() only drains the loop interface.
  return;
#else
  // fast initialization bits that do not delay boot

  // turn on hardware
#ifdef AWBM_PLATFORM_h3
  // The H3's EMAC sits on AHBS2: gate and soft reset are BUS_CLK_GATING0 /
  // BUS_SOFT_RST0 bit 17, registers that do not exist on the H616, whose
  // driver opens its own gates in emac_init().
  BUS_CLK_GATING0 |= BIT(17);
  BUS_SOFT_RST0 |= BIT(17);
#endif
  emac_init();
  printf("emac inited\n");

  // initialize IP stack
  lwip_init();

  // create interface
  netif_add(&netif_eth0, IP4_ADDR_ANY, IP4_ADDR_ANY, IP4_ADDR_ANY, NULL, _netif_init, netif_input);
  netif_eth0.name[0] = 'e';
  netif_eth0.name[1] = 'n';
  netif_set_status_callback(&netif_eth0, netif_status_callback);
  netif_set_default(&netif_eth0);
  netif_set_up(&netif_eth0);
  netif_set_link_down(&netif_eth0);
#endif  // AWBM_BOARD_HAS_EMAC
}

u32_t sys_now(void)
{
  return sys_get_msec();
}
