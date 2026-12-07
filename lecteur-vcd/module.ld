OUTPUT_FORMAT("elf32-sh")
ENTRY(_module)
SECTIONS {
  . = 0x00200000;
  .text : { *(.entree) *(.text*) *(.rodata*) }
  .data : { *(.data*) }
  . = ALIGN(4);
  .bss : { *(.bss*) *(COMMON) }
  ASSERT(. <= 0x00201000, "module trop gros : pages 2 et 3 de la ROM, 4 Ko")
}
