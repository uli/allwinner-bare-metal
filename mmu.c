#include <stdint.h>

#include "mmu.h"
#include "uart.h"

#define DRAM_START 0x40000000
#define DRAM_STEP  0x02000000

void *mmu_detect_dram_end(void)
{
  volatile uint32_t *dram_start = (uint32_t *)DRAM_START;
  volatile uint32_t *dram_end   = dram_start + DRAM_STEP / sizeof(uint32_t);

  uint32_t saved_dram_start = *dram_start;
  uint32_t saved_dram_end;

  *dram_start = 0xdeadbeef;

  while (dram_end < (volatile uint32_t *)DRAM_MAX) {
    // Check for wraparound by writing a value to DRAM, then checking
    // if it overwrote the value at the beginning.
    saved_dram_end = *dram_end;

    *dram_end = 0xcafebabe;
    asm volatile("dsb");
    if (*dram_start == 0xcafebabe)
      break;

    *dram_end = saved_dram_end;
    dram_end += DRAM_STEP / sizeof(uint32_t);
  }
  *dram_start = saved_dram_start;

  uart_print_uint32((uint32_t)dram_end);
  uart_print(" RAM limit\r\n");
  return (void *)dram_end;
}

uint32_t cache_line_size;

void mmu_flush_dcache_range(void *addr, unsigned long size, int flush)
{
        while (size > 0) {
                /* clean / invalidate by MVA to PoC */
                if (flush == MMU_DCACHE_CLEAN)
                        arm_write_sysreg(DCCMVAC, addr);
                else if (flush == MMU_DCACHE_INVALIDATE)
                        arm_write_sysreg(DCIMVAC, addr);
                else
                        arm_write_sysreg(DCCIMVAC, addr);
                size -= cache_line_size < size ? cache_line_size : size;
                addr += cache_line_size;
        }
}
