OUTPUT_FORMAT("elf32-sh")
ENTRY(_start)
SECTIONS {
  . = 0x06040000;
  .text : { *(.entree) *(.text*) *(.rodata*) }
  .data : { *(.data*) }
  . = ALIGN(4);
  __bss_debut = .;
  .bss : { *(.bss*) *(COMMON) }
  . = ALIGN(4);
  __bss_fin = .;
  ASSERT(. < 0x060F0000, "lecteur trop gros : il recouvre la pile")
}
