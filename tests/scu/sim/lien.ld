OUTPUT_FORMAT("elf32-sh")
/* L'interprète tourne en RAM haute (le banc l'y charge) : la ROM, lente, ne garde que les vecteurs et le script. */
SECTIONS { . = 0x06004000; .text : { *(.text.debut) *(.text*) *(.rodata*) } }
