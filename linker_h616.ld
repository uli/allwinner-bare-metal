/* H616 bare metal: the app is loaded to the DRAM base 0x40000000 (by the
 * SD-card SPL, or by u-boot (AArch64) and entered through the
 * aarch64_shim.S trampoline). The uncached/DMA pool sits behind the image
 * and is mapped Non-cacheable by mmu_h616.c. Same layout as H3's linker.ld.
 */
SECTIONS
{
  . = 0x40000000;
  _hend = . ;
  .text : {
    *boot.o(.text)
    *tzvecs.o(.text)
    *(.text)
    . = ALIGN(4);
    __preinit_array_start = .;
    KEEP (*(.preinit_array))
    __preinit_array_end = .;

    . = ALIGN(4);
    __init_array_start = .;
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array))
    __init_array_end = .;
  }
  .ARM.extab   : { *(.ARM.extab* .gnu.linkonce.armextab.*) }
   PROVIDE_HIDDEN (__exidx_start = .);
  .ARM.exidx   : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) }
   PROVIDE_HIDDEN (__exidx_end = .);
  .data :  {
    *(.data)
    *(.rodata) *(.rodata.*)
  }
  .bss : {
    _bstart1 = . ;
    *(.bss); *(COMMON);
    _bend1 = . ;
  }
  /* Exception-mode stacks. The handlers in exceptions.c are compiled with
   * the GCC "interrupt" attribute, which pushes r0-r3, LR and SPSR to the
   * *current mode's* stack. The ABT / UND / FIQ mode stacks are 0 after
   * reset, so those writes hit the read-only BROM at 0x0 (a write to a
   * device: silently discarded) and the handlers report garbage. Reserve a
   * small stack per mode right behind the .bss (real DRAM, untouched by
   * init_bss, inside the cacheable DRAM mapping of mmu_h616.c) and hand their
   * top addresses to boot.S.
   */
  . = ALIGN(8);
  . = . + 0x800; _exc_abt_sp = . ;
  . = . + 0x800; _exc_und_sp = . ;
  . = . + 0x800; _exc_fiq_sp = . ;
  .uncached 0x41000000 : {
    _bstart2 = . ;
    *(UNCACHED);
    _bend2 = . ;
  }
}