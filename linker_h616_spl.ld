/* Linker script of the H616 SD-card SPL (h616_spl_head.S, h616_spl.c,
 * h616_spl_sys.c, h616_dram.c, ports.c, fatfs/mmc_sunxi.c).
 *
 * The SPL is the image the vendor BROM loads into SRAM A1 and executes in
 * AArch32 at EL3, so it is linked at the base of SRAM A1 - the address the
 * BROM uses (AGENT_PROGRESS 18), and AWBM_BOARD_SPL_LOAD_ADDR of board.h 7b.
 * The two have to stay in sync: the head of h616_spl_head.S must sit at the
 * very start of the image, and the stack top the head loads
 * (AWBM_BOARD_SPL_STACK_TOP = base + 32 KiB) must be above the image.
 *
 * 32 KiB is the whole room there is, so nothing may end up in a section that
 * is not emitted below, and .bss stays in SRAM (DRAM does not exist when the
 * SPL starts).
 */

ENTRY(_start)

SECTIONS
{
  . = 0x00020000;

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
     * entry code of h616_spl_head.S zeroes the range between the two symbols
     * before any C code runs - the CLEAR_BSS macro of u-boot's SPL (arch/arm/
     * lib/crt0.S: "Set up final environment ... BSS (initialized to 0)") and
     * the framework's init_bss() do the same for their stages. */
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

