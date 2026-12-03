#ifndef AWBM_DMA_H
#define AWBM_DMA_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void dma_memcpy(void *dest, void *src, int size, int channel);
void dma_wait(int channel);
void dma_init(void);

// The controller's descriptor format: six words, all fields are loaded from
// the descriptor when the channel fetches it (H616_User_Manual 3.9.6.11 marks
// the mirror registers in the channel "R").
struct dma_desc {
	uint32_t config;
	uint32_t src_addr;
	uint32_t dest_addr;
	uint32_t count;		// bytes
	uint32_t param;		// wait cycles between DRQ blocks
	uint32_t next;		// descriptor address, DMA_DESC_END = end of list
};

#define DMA_DESC_END		0xfffff800

#ifdef AWBM_PLATFORM_h616
#include "util.h"	// BIT(), for the config field defines below

// DRQ ports, H616_User_Manual table 3-7
#define DMA_DRQ_DRAM		1
#define DMA_DRQ_DST(drq)	(((drq) & 0x3f) << 16)
#define DMA_DRQ_SRC(drq)	((drq) & 0x3f)
// Data width codes 00 8bit, 01 16bit, 10 32bit; burst codes 00 1, 01 4,
// 10 8, 11 16 items per burst
#define DMA_DST_WIDTH(n)	(((n) & 3) << 25)
#define DMA_DST_IO		BIT(24)		// destination address fixed
#define DMA_DST_BURST(n)	(((n) & 3) << 22)
#define DMA_SRC_WIDTH(n)	(((n) & 3) << 9)
#define DMA_SRC_BURST(n)	(((n) & 3) << 6)

// Cyclic transfer over the ndesc descriptors at desc: desc[i].next points to
// desc[i+1] and desc[ndesc-1].next back to desc[0], which keeps the channel
// running forever. Enables that channel's "package" interrupt (one descriptor
// transferred). The descriptors and the buffers must be in "UNCACHED".
void dma_start_cyclic(int channel, volatile struct dma_desc *desc, int ndesc);
// Ring index of the descriptor the channel is transferring now, -1 when the
// channel has left the ring (e.g. loaded the end-of-list marker).
int dma_cyclic_pos(int channel, volatile struct dma_desc *desc, int ndesc);
// Clear that channel's pending package interrupt
void dma_irq_clear(int channel);

// Read-only mirror of the registers that tell whether a channel runs; for
// diagnostics only.
struct dma_channel_state {
	uint32_t status;	// DMA_STA_REG
	uint32_t irq_pend;
	uint32_t enable;
	uint32_t desc_addr;
	uint32_t bcnt_left;
};
void dma_get_state(int channel, struct dma_channel_state *st);
#endif

#ifdef __cplusplus
}
#endif

#endif
