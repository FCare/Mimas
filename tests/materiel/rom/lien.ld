OUTPUT_FORMAT("elf32-sh")
ENTRY(_start)
SECTIONS {
  . = 0x06004000;
  .text : { *(.entree) *(.text*) *(.rodata*) }
  .data : { *(.data*) }
  . = ALIGN(4);
  __bss_debut = .;
  .bss : { *(.bss*) *(COMMON) }
  . = ALIGN(4);
  __bss_fin = .;
  ASSERT(. < 0x06080000, "programme trop gros : il recouvre le bloc de résultats")
}
