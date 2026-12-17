#include <stdint.h>

#include "mmu.h"

void mmu_init()
{
    uint32_t ctr;
    arm_read_sysreg(CTR_EL0, ctr);
    /* Extract the minimal cache line size */
    cache_line_size = 4 << (ctr >> 16 & 0xf);

  // Disable MMU
  asm("ldr r8, =0x0;    mcr p15, 0, r8, c1, c0, 0;" : : : "r8");

  // Enable cache coherency
  asm(
    "mrc p15, 0, r8, c1, c0, 1;"
    "orr r8, r8, #0x40;"
    "mcr p15, 0, r8, c1, c0, 1;" ::
      : "r8");

  // Populate the pagetable
  volatile uint32_t *pagetable = (volatile uint32_t *)0xc000;
  for (uint32_t n = 0; n < 0x1000; n++) {
    if (n == 0) {
      // SRAM.  Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else if (n >= 0x400 && n < 0x410) {
      // First half of DRAM. Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else if (n >= 0x410 && n < 0x420) {
      // DMA buffers and such. Normal uncached.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (0 << 2) | 2;
    } else if (n >= 0x420 && n < 0xc00) {
      // Second half of DRAM. Write back.
      pagetable[n] = (n << 20) | (1 << 16) | (1 << 12) | (3 << 10) | (3 << 2) | 2;
    } else {
      // Other stuff. Strictly ordered for safety.
      pagetable[n] = (n << 20) | (0 << 12) | (3 << 10) | (0 << 2) | 2;
    }
  }

  // Set up the pagetable
  asm("ldr r8, =0xc000; mcr p15, 0, r8, c2, c0, 0" : : : "r8");
  asm("ldr r8, =0x0;    mcr p15, 0, r8, c2, c0, 2" : : : "r8");
  asm("ldr r8, =0x3;    mcr p15, 0, r8, c3, c0, 0" : : : "r8");

  // Word on the street (i.e. in lib-h3) has it that it is necessary to
  // invalidate the L1 cache here because it comes out of reset
  // uninitialized and bogus data might be flushed to RAM. Any attempt to do
  // so at any place (by calling invalidate_data_cache_l1_only()) resulted
  // in crashes of secondary cores that would not be there otherwise, so I'm
  // ignoring this.

  // Enable MMU
  asm(
    "ldr r8, =0x0;"
    "MCR p15, 0, r8, c8, C3, 0;"
    "MCR p15, 0, r8, c8, C5, 0;"
    "MCR p15, 0, r8, c8, C6, 0;"
    "MCR p15, 0, r8, c8, C7, 0;"
    "mcr p15, 0, r8, c12, c0, 0;"

    "ldr r8, =0x1005;"
    "mcr p15, 0, r8, c1, c0, 0;"
    :
    :
    : "r8");
}
