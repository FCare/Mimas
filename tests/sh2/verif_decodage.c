/* Vérifie le décodage du modèle de référence contre la table de décodage de Mednafen
   (src/ss/sh7095_idecodetab.inc : 65 536 numéros d'opération, un par code de 16 bits).

   Les numéros de Mednafen et les classes du modèle ne se correspondent pas un à un
   (Mednafen regroupe par exemple STC SR/GBR/VBR). On vérifie donc deux choses :
   - les codes illégaux sont exactement les mêmes des deux côtés ;
   - deux codes d'une même classe du modèle ont le même numéro chez Mednafen.

   Usage : verif_decodage <chemin de sh7095_idecodetab.inc> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "sh2ref.h"

int main(int argc, char **argv) {
  static uint8_t tab[65536];
  static int cls_to_mdfn[512];
  FILE *f;
  long count = 0, errors = 0;
  unsigned value, op;
  int i;

  if (argc < 2 || !(f = fopen(argv[1], "r"))) {
    fprintf(stderr, "usage : %s <sh7095_idecodetab.inc de Mednafen>\n", argv[0]);
    return 2;
  }
  /* Le fichier est une liste de nombres hexadécimaux séparés par des virgules. */
  while (count < 65536 && fscanf(f, " 0x%x ,", &value) == 1) tab[count++] = (uint8_t)value;
  fclose(f);
  if (count != 65536) { fprintf(stderr, "table incomplète : %ld entrées lues\n", count); return 2; }

  for (i = 0; i < 512; i++) cls_to_mdfn[i] = -1;
  for (op = 0; op < 65536; op++) {
    const int cls = sh2ref_class((uint16_t)op);
    const int mdfn = tab[op];
    if ((cls == 0) != (mdfn == 0)) {
      if (errors++ < 20) printf("code %04X : %s pour le modèle, %s pour Mednafen\n", op, cls ? sh2ref_class_name(cls) : "illégal", mdfn ? "légal" : "illégal");
      continue;
    }
    if (cls_to_mdfn[cls] < 0) cls_to_mdfn[cls] = mdfn;
    else if (cls_to_mdfn[cls] != mdfn) {
      if (errors++ < 20) printf("code %04X : classe %s, opération Mednafen %02X au lieu de %02X\n", op, sh2ref_class_name(cls), mdfn, cls_to_mdfn[cls]);
    }
  }
  printf("Décodage comparé à Mednafen sur 65 536 codes : %ld désaccord(s)\n", errors);
  return errors ? 1 : 0;
}
