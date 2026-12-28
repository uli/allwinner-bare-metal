/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Ulrich Hecht */

/* Linker script of the H3 SD-card SPL (h3_spl_head.S, h3_spl.c,
 * h3_spl_sys.c, h3_dram.c, ports.c, fatfs/mmc_sunxi.c).
 *
 * The SPL is the image the vendor BROM loads into SRAM A1 and executes in
 * AArch32 at Secure Supervisor mode, so it is linked at the base of SRAM A1,
 * which is AWBM_BOARD_SPL_LOAD_ADDR of the board file (0x0 on the H3, where
 * the BROM loads 32 KiB). The two have to stay in sync: the head of
 * h3_spl_head.S must sit at the very start of the image, and the stack top the
 * head loads (AWBM_BOARD_SPL_STACK_TOP = base + 32 KiB) must be above the
 * image.
 *
 * 32 KiB is the whole room there is, so nothing may end up in a section that
 * is not emitted below, and .bss stays in SRAM (DRAM does not exist when the
 * SPL starts). The image plus its .bss has to leave room for the stack that
 * grows down from 0x8000 (u-boot's SPL_MAX_SIZE for SRAM at 0 is 0x5fa0).
 */

ENTRY(_start)

SECTIONS
{
  . = 0x00000000;

  .text : {
    *(.text)
    *(.text.*)
    *(.rodata)
    *(.rodata.*)
    . = ALIGN(4);
  }

  .data : {
    *(.data)
    *(.data.*)
    *(.gnu.linkonce.d.*)
    . = ALIGN(4);
  }

  .bss (NOLOAD) : {
    . = ALIGN(4);
    /* NOLOAD: the .bin the BROM loads contains no data for this section, so
     * SRAM A1 holds whatever the BROM left behind when the SPL starts. The
     * entry code of h3_spl_head.S zeroes the range between the two symbols
     * before any C code runs. */
    __bss_start = .;
    *(.bss)
    *(.bss.*)
    *(.gnu.linkonce.b.*)
    *(COMMON)
    . = ALIGN(4);
    __bss_end = .;
  }

  /DISCARD/ : {
    *(.comment)
    *(.note*)
    *(.ARM.exidx*)
    *(.ARM.extab*)
    *(.ARM.attributes)
  }
}
