// Common headers for both platform variants below. They must be outside the
// platform guards: ccu.h is platform-aware (it provides DMA_BGR_REG only for
// H616 and BUS_CLK_GATING0 / BUS_SOFT_RST0 only for H3), util.h - via ccu.h -
// provides BIT(), and udelay() / mmu_flush_dcache() come from system.h /
// mmu.h.
#include <stdint.h>

#include "ccu.h"
#include "dma.h"
#include "mmu.h"
#include "system.h"

#if !defined(JAILHOUSE) && defined(AWBM_PLATFORM_h3)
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

struct dma_desc {
  uint32_t config;
  uint32_t src_addr;
  uint32_t dest_addr;
  uint32_t count;
  uint32_t param;
  uint32_t next;
};

volatile struct dma_desc memcpy_desc __attribute__((section("UNCACHED")));

void dma_memcpy(void *dest, void *src, int size, int channel)
{
  memcpy_desc.config    = 0x04c104c1;  // 0x04810481;
  memcpy_desc.src_addr  = (uint32_t)src;
  memcpy_desc.dest_addr = (uint32_t)dest;
  memcpy_desc.count     = size;
  memcpy_desc.param     = 8;           // NORMAL_WAIT
  memcpy_desc.next      = 0xfffff800;  // end of list

  DMA_EN_REG(channel)        = 0;
  DMA_DESC_ADDR_REG(channel) = (uint32_t)&memcpy_desc;
  mmu_flush_dcache();
  DMA_EN_REG(channel) = 1;
}

void dma_wait(int channel)
{
  while (DMA_STA_REG & (1 << channel)) {}
}

#endif	// !JAILHOUSE && AWBM_PLATFORM_h3
#if !defined(JAILHOUSE) && defined(AWBM_PLATFORM_h616)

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

#define DMA_CHANNELS 16

void dma_init(void)
{
  // MBUS (DRAM interconnect) clocks. MBUS_MAT_CLK_GATING_REG (CCU + 0x804)
  // resets to zero, i.e. the MBUS clock of every master is masked, so the
  // DMA engine can not reach the DRAM until its gate (bit 0) is opened;
  // mainline Linux' DMA driver does the same (it enables the "mbus" clock,
  // CLK_MBUS_DMA = 0x804 bit 0, in sun6i_dma_probe()). The MBUS clock
  // itself (0x540) comes up enabled and out of reset (reset value
  // 0xC000_0000), but a boot loader may have touched it, so make sure the
  // gate is on and the reset is de-asserted. Leave the source/M field
  // (which the boot loader configured for the DRAM) alone.
  MBUS_CFG_REG |= BIT(31) | BIT(30);
  MBUS_MAT_CLK_GATING_REG |= BIT(0);

  // de-assert reset (bit 16) and pass the AHB1 clock (bit 0)
  DMA_BGR_REG |= BIT(16) | BIT(0);

  // The channels are "secure" out of reset; the framework runs in the
  // Non-secure world, so all channels have to be marked Non-secure
  // (DMA_SEC_REG bit n = 1), otherwise their registers read as zero and
  // writes are ignored.
  DMA_SEC_REG = 0xffff;

  for (int i = 0; i < DMA_CHANNELS; ++i)
    DMA_EN_REG(i) = 0;

  udelay(10);
}

struct dma_desc {
  uint32_t config;
  uint32_t src_addr;
  uint32_t dest_addr;
  uint32_t count;
  uint32_t param;
  uint32_t next;
};

volatile struct dma_desc memcpy_desc __attribute__((section("UNCACHED")));

void dma_memcpy(void *dest, void *src, int size, int channel)
{
  memcpy_desc.config    = 0x04c104c1;  // 32 bit, burst 4, m2m, no DRQ
  memcpy_desc.src_addr  = (uint32_t)src;
  memcpy_desc.dest_addr = (uint32_t)dest;
  memcpy_desc.count     = size;
  memcpy_desc.param     = 8;           // NORMAL_WAIT
  memcpy_desc.next      = 0xfffff800;  // end of list

  DMA_EN_REG(channel)        = 0;
  DMA_DESC_ADDR_REG(channel) = (uint32_t)&memcpy_desc;
  mmu_flush_dcache();
  DMA_EN_REG(channel) = 1;
}

void dma_wait(int channel)
{
  while (DMA_STA_REG & (1 << channel)) {}
}

#endif	// !JAILHOUSE && AWBM_PLATFORM_h616