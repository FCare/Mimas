/* Interprète de scripts d'essai de la SCU (voir ../script.h), exécuté par le SH7604 du cœur
   MiSTer en simulation. Les valeurs lues vont en RAM haute à partir de 06080008H, leur
   nombre en 06080000H. La fin est signalée au banc par l'écriture de 127 en 260FFFF0H ; une
   demande de mouvement d'une ligne d'interruption par une écriture en 260FFFE0H. */
#define R32(a) (*(volatile unsigned *)(a))
void regle_sr(unsigned sr);

void principal(void) {
  const unsigned *s = (const unsigned *)0x00020000;
  volatile unsigned *res = (volatile unsigned *)0x06080000;
  unsigned n = 0;
  R32(0x060C0000) = 0;
  for (;;) {
    const unsigned w = *s++, op = w >> 24, arg = w & 0xFFFFFF;
    switch (op) {
      case 1: R32(0x25FE0000 + arg) = *s++; break;
      case 2: res[2 + n++] = R32(0x25FE0000 + arg); break;
      case 3: { const unsigned a = *s++; R32(a) = *s++; break; }
      case 4: res[2 + n++] = R32(*s++); break;
      case 5: { volatile unsigned i = arg; while (i) i--; break; }
      case 6: R32(0x260FFFE0) = arg; break;
      case 7: regle_sr(arg << 4); break;
      default:
        res[0] = n;
        R32(0x260FFFF0) = 127;
        for (;;) ;
    }
  }
}
