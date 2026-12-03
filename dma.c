#include <stdint.h>

// Platform-aware: DMA_BGR_REG on the H616, BUS_CLK_GATING0 / BUS_SOFT_RST0
// on the H3, so the use sites need no #ifdef.
#include "ccu.h"
#include "dma.h"
#include "mmu.h"
#include "system.h"

#ifdef AWBM_PLATFORM_h3
#define DMA_BASE    0x1c02000
#define DMA_REG(n)  (*(volatile uint32_t *)(DMA_BASE + (n)))
#define DMA_STA_REG DMA_REG(0x30)

#define DMA_EN_REG(n)        DMA_REG(0x100 + (n)*0x40)
#define DMA_DESC_ADDR_REG(n) DMA_REG(0x108 + (n)*0x40)

void dma_init(void)
{
  BUS_SOFT_RST0 &= ~0x40;   // reset
  BUS_CLK_GATING0 |= 0x40;  // enable clock

  for (int i = 0; i < 12; ++i)
    DMA_EN_REG(i) = 0;

  udelay(10);
  BUS_SOFT_RST0 |= 0x40;
}

volatile struct dma_desc memcpy_desc __attribute__((section("UNCACHED")));

void dma_memcpy(void *dest, void *src, int size, int channel)
{
  memcpy_desc.config    = 0x04c104c1;  // 32 bit, burst 16, linear, DRQ type 1
  memcpy_desc.src_addr  = (uint32_t)src;
  memcpy_desc.dest_addr = (uint32_t)dest;
  memcpy_desc.count     = size;
  memcpy_desc.param     = 8;           // NORMAL_WAIT
  memcpy_desc.next      = DMA_DESC_END;

  DMA_EN_REG(channel)        = 0;
  DMA_DESC_ADDR_REG(channel) = (uint32_t)&memcpy_desc;
  mmu_flush_dcache();   // the DMA master reads DRAM, it does not snoop the cache
  DMA_EN_REG(channel) = 1;
}

void dma_wait(int channel)
{
  while (DMA_STA_REG & (1 << channel)) {}
}

#endif	// AWBM_PLATFORM_h3
#ifdef AWBM_PLATFORM_h616

// H616 DMA controller: 16 channels, same register layout and the same
// 6-word descriptor as on H3; only the base address and the clock control
// differ (H616_User_Manual 3.9.6: base 0x03002000, DMA_BGR_REG at
// CCU + 0x70c, working clock = AHB1).

#define DMA_BASE    0x03002000
#define DMA_REG(n)  (*(volatile uint32_t *)(DMA_BASE + (n)))
#define DMA_STA_REG DMA_REG(0x30)
#define DMA_SEC_REG DMA_REG(0x20)

#define DMA_EN_REG(n)        DMA_REG(0x100 + (n)*0x40)
#define DMA_DESC_ADDR_REG(n) DMA_REG(0x108 + (n)*0x40)

#define DMA_AUTO_GATE_REG DMA_REG(0x28)

#define DMA_CHANNELS 16

void dma_init(void)
{
  // MBUS (DRAM interconnect) clocks: MBUS_MAT_CLK_GATING_REG resets to 0, so
  // no master reaches the DRAM until its gate (bit 0 = CLK_MBUS_DMA) is
  // opened. The MBUS clock (0x540) comes up enabled and out of reset, but a
  // boot loader may have touched it; leave its source field, which the
  // loader configured for the DRAM, alone.
  MBUS_CFG_REG |= BIT(31) | BIT(30);
  MBUS_MAT_CLK_GATING_REG |= BIT(0);

  // de-assert reset (bit 16) and pass the AHB1 clock (bit 0)
  DMA_BGR_REG |= BIT(16) | BIT(0);

  // The channels are "secure" out of reset and this framework runs
  // Non-secure: until DMA_SEC_REG bit n is set, that channel's registers
  // read as zero and its writes are ignored.
  DMA_SEC_REG = 0xffff;

  // Manual 3.9.6.6 tells the init code to program bit 2. Its sense is "auto
  // gating disable", and that is what mainline's sun6i-dma.c writes
  // (0x4 = SUNXI_H3_DMA_GATE_ENABLE): with auto gating enabled the MCLK
  // interface circuit can park between two DRQ blocks and a peripheral
  // transfer stalls.
  DMA_AUTO_GATE_REG = BIT(2);

  for (int i = 0; i < DMA_CHANNELS; ++i)
    DMA_EN_REG(i) = 0;

  udelay(10);
}

#define DMA_IRQ_EN_REG(n)   DMA_REG(0x00 + (n)*4)
#define DMA_IRQ_PEND_REG(n) DMA_REG(0x10 + (n)*4)
  // one 4-bit field per channel: bit 0 half of the transfer, bit 1 the whole
  // descriptor ("package"), bit 2 end of the descriptor list
#define DMA_IRQ_HALF  BIT(0)
#define DMA_IRQ_PKG   BIT(1)
#define DMA_IRQ_QUEUE BIT(2)

#define DMA_CHAN_REG(n, r) DMA_REG(0x100 + (n)*0x40 + (r))
#define DMA_CHAN_PAUSE     0x04
#define DMA_CHAN_CFG       0x0c
#define DMA_CHAN_CUR_CNT   0x18
#define DMA_CHAN_CUR_PARA  0x1c
#define DMA_CHAN_MODE      0x28	// bit 3 dst handshake, bit 2 src handshake
#define DMA_CHAN_FDESC     0x2c	// read-only mirror of the last descriptor addr

volatile struct dma_desc memcpy_desc __attribute__((section("UNCACHED")));

void dma_memcpy(void *dest, void *src, int size, int channel)
{
  memcpy_desc.config    = 0x04c104c1;  // 32 bit, burst 16, linear, DRQ type 1
  memcpy_desc.src_addr  = (uint32_t)src;
  memcpy_desc.dest_addr = (uint32_t)dest;
  memcpy_desc.count     = size;
  memcpy_desc.param     = 8;           // NORMAL_WAIT
  memcpy_desc.next      = 0xfffff800;  // end of list

  DMA_EN_REG(channel)        = 0;
  DMA_DESC_ADDR_REG(channel) = (uint32_t)&memcpy_desc;
  mmu_flush_dcache();   // the DMA master reads DRAM, it does not snoop the cache
  DMA_EN_REG(channel) = 1;
}

void dma_wait(int channel)
{
  while (DMA_STA_REG & (1 << channel)) {}
}

void dma_start_cyclic(int channel, volatile struct dma_desc *desc, int ndesc)
{
  const int reg = channel / 8, shift = (channel % 8) * 4;

  for (int i = 0; i < ndesc; ++i)	// a ring, so the never stops
    desc[i].next = (uint32_t)&desc[(i + 1) % ndesc];

  DMA_EN_REG(channel) = 0;
  DMA_CHAN_REG(channel, DMA_CHAN_MODE) = 0;	// dst/src in wait mode
  udelay(10);
  DMA_IRQ_PEND_REG(reg) = DMA_IRQ_PKG << shift;	// W1C, drop a stale status
  DMA_IRQ_EN_REG(reg) = (DMA_IRQ_EN_REG(reg) & ~(0xf << shift)) |
                        (DMA_IRQ_PKG << shift);

  DMA_DESC_ADDR_REG(channel) = (uint32_t)desc;
  DMA_EN_REG(channel) = 1;
}

int dma_cyclic_pos(int channel, volatile struct dma_desc *desc, int ndesc)
{
  // The channel's descriptor address register holds the descriptor it is
  // transferring now; bits 1:0 are the top two address bits (manual 3.9.6.10).
  const uint32_t addr = DMA_DESC_ADDR_REG(channel);
  const uint32_t pos = (((addr & 3) << 30) | (addr & ~3u)) - (uint32_t)desc;

  if (pos >= (uint32_t)ndesc * sizeof(*desc))
    return -1;
  return (int)(pos / sizeof(*desc));
}

void dma_irq_clear(int channel)
{
  DMA_IRQ_PEND_REG(channel / 8) = DMA_IRQ_PKG << ((channel % 8) * 4);
}

void dma_get_state(int channel, struct dma_channel_state *st)
{
  st->status = DMA_STA_REG;		// bit channel = busy, bit 30 MBUS FIFO
  st->irq_pend = DMA_IRQ_PEND_REG(channel / 8);
  st->enable = DMA_EN_REG(channel);
  st->desc_addr = DMA_DESC_ADDR_REG(channel);
  st->bcnt_left = DMA_CHAN_REG(channel, DMA_CHAN_CUR_CNT);
}

#endif	// AWBM_PLATFORM_h616