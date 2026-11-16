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
// The H616 driver is emac_h616.c (self-contained: CCU gates, pin multiplex,
// syscon, MDIO, rings); it exports the same entry points as lib-h3's H3
// driver and declares them all in its header.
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
// exist for the "this board has an EMAC behind a PHY" case only - netif_output
// and _netif_init() are the netif's glue (they call the driver's
// emac_eth_send() and read the MAC from its registers), and
// netif_status_callback() is the callback network_init() registers. On a board
// that says it has no Ethernet, network_init() never runs, so all four would be
// dead code.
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

  // NB: This reads the MAC from the EMAC's registers and thus only works if
  // the EMAC is clocked and unresetted. On the H616 the driver's version
  // (emac_h616.c) does the same, falling back to the SID e-fuses and to a
  // locally administered address, and it is clocked by emac_init() before.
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
  // lwIP is configured NO_SYS=1 with LWIP_NETIF_LOOPBACK=1, so a packet
  // destined for our own address is queued by netif_loop_output() and has to
  // be fed back into the stack from here; netif_poll_all() walks every
  // interface (the loop interface included, which has no link state), so it
  // runs before the link check below.
  netif_poll_all();

#if AWBM_BOARD_HAS_EMAC
  // Keep the interface's link state in step with the hardware: the H616
  // driver evaluates the PHY on demand (emac_get_link_state() reads the MII
  // status registers, programs the MAC's speed/duplex and reports the link),
  // so a cable that is plugged in after boot, a PHY reset and auto-negotiation
  // finishing late are all picked up here. Every call costs a handful of MDIO
  // transactions (tens of microseconds), which is acceptable in the main loop.
  bool link = emac_get_link_state();
  bool link_was_up = netif_is_link_up(&netif_eth0) != 0;

  if (link != link_was_up) {
    if (link)
      netif_set_link_up(&netif_eth0);
    else
      netif_set_link_down(&netif_eth0);
  }
#endif  // AWBM_BOARD_HAS_EMAC
#endif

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

  // bring link up
  emac_start(1);
  printf("emac started\n");

  netif_set_link_up(&netif_eth0);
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
  // BOARD-SPECIFIC (board.h AWBM_BOARD_HAS_EMAC): this board has no Ethernet
  // MAC/PHY wired at all (the OrangePi Zero 2W has no Ethernet connector), so
  // nothing is brought up: the EMAC register block stays gated - reading a
  // gated Allwinner module can stall the AHB -, the MDIO bus that no PHY
  // answers on is never scanned (phy_probe() over the whole bus costs ~3 s of
  // boot time on a board like this), and no interface is added to lwIP, so
  // netif_eth0 stays zeroed: netif_is_link_up() is false, which makes
  // network_task() drain the loop interface and return.
  return;
#else
  // fast initialization bits that do not delay boot

  // turn on hardware
#ifdef AWBM_PLATFORM_h3
  // H3: the EMAC sits on AHBS2; its gate and soft reset are the CCU's
  // BUS_CLK_GATING0 / BUS_SOFT_RST0 bit 17. These registers do not exist on
  // the H616 (the H3 CCU base is not even mapped there), and its driver
  // opens its own gates (EPHY_25M_CLK_REG, EMAC_BGR_REG) in emac_init().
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
