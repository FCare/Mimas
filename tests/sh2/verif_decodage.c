/* Vérifie le décodage du modèle de référence contre le tableau des codes d'instruction des
   manuels Hitachi.

   Les 142 motifs ci-dessous sont la colonne « Code » de la section 6 du manuel de
   programmation SH-1/SH-2 ; le tableau des instructions du manuel matériel du SH7604 donne
   exactement les mêmes. Lettres : n et m registres, d déplacement, i valeur immédiate.

   Pour chacun des 65 536 codes :
   - il correspond à un motif au plus (les motifs du manuel ne se recouvrent pas) ;
   - le modèle le dit légal si et seulement s'il correspond à un motif ;
   - à chaque motif correspond une classe du modèle et une seule. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sh2ref.h"

static const char *const patterns[] = {
  "0000000000001000",  "0000000000001001",  "0000000000001011",  "0000000000011000",
  "0000000000011001",  "0000000000011011",  "0000000000101000",  "0000000000101011",
  "0000mmmm00000011",  "0000mmmm00100011",  "0000nnnn00000010",  "0000nnnn00001010",
  "0000nnnn00010010",  "0000nnnn00011010",  "0000nnnn00100010",  "0000nnnn00101001",
  "0000nnnn00101010",  "0000nnnnmmmm0100",  "0000nnnnmmmm0101",  "0000nnnnmmmm0110",
  "0000nnnnmmmm0111",  "0000nnnnmmmm1100",  "0000nnnnmmmm1101",  "0000nnnnmmmm1110",
  "0000nnnnmmmm1111",  "0001nnnnmmmmdddd",  "0010nnnnmmmm0000",  "0010nnnnmmmm0001",
  "0010nnnnmmmm0010",  "0010nnnnmmmm0100",  "0010nnnnmmmm0101",  "0010nnnnmmmm0110",
  "0010nnnnmmmm0111",  "0010nnnnmmmm1000",  "0010nnnnmmmm1001",  "0010nnnnmmmm1010",
  "0010nnnnmmmm1011",  "0010nnnnmmmm1100",  "0010nnnnmmmm1101",  "0010nnnnmmmm1110",
  "0010nnnnmmmm1111",  "0011nnnnmmmm0000",  "0011nnnnmmmm0010",  "0011nnnnmmmm0011",
  "0011nnnnmmmm0100",  "0011nnnnmmmm0101",  "0011nnnnmmmm0110",  "0011nnnnmmmm0111",
  "0011nnnnmmmm1000",  "0011nnnnmmmm1010",  "0011nnnnmmmm1011",  "0011nnnnmmmm1100",
  "0011nnnnmmmm1101",  "0011nnnnmmmm1110",  "0011nnnnmmmm1111",  "0100mmmm00000110",
  "0100mmmm00000111",  "0100mmmm00001010",  "0100mmmm00001011",  "0100mmmm00001110",
  "0100mmmm00010110",  "0100mmmm00010111",  "0100mmmm00011010",  "0100mmmm00011110",
  "0100mmmm00100110",  "0100mmmm00100111",  "0100mmmm00101010",  "0100mmmm00101011",
  "0100mmmm00101110",  "0100nnnn00000000",  "0100nnnn00000001",  "0100nnnn00000010",
  "0100nnnn00000011",  "0100nnnn00000100",  "0100nnnn00000101",  "0100nnnn00001000",
  "0100nnnn00001001",  "0100nnnn00010000",  "0100nnnn00010001",  "0100nnnn00010010",
  "0100nnnn00010011",  "0100nnnn00010101",  "0100nnnn00011000",  "0100nnnn00011001",
  "0100nnnn00011011",  "0100nnnn00100000",  "0100nnnn00100001",  "0100nnnn00100010",
  "0100nnnn00100011",  "0100nnnn00100100",  "0100nnnn00100101",  "0100nnnn00101000",
  "0100nnnn00101001",  "0100nnnnmmmm1111",  "0101nnnnmmmmdddd",  "0110nnnnmmmm0000",
  "0110nnnnmmmm0001",  "0110nnnnmmmm0010",  "0110nnnnmmmm0011",  "0110nnnnmmmm0100",
  "0110nnnnmmmm0101",  "0110nnnnmmmm0110",  "0110nnnnmmmm0111",  "0110nnnnmmmm1000",
  "0110nnnnmmmm1001",  "0110nnnnmmmm1010",  "0110nnnnmmmm1011",  "0110nnnnmmmm1100",
  "0110nnnnmmmm1101",  "0110nnnnmmmm1110",  "0110nnnnmmmm1111",  "0111nnnniiiiiiii",
  "10000000nnnndddd",  "10000001nnnndddd",  "10000100mmmmdddd",  "10000101mmmmdddd",
  "10001000iiiiiiii",  "10001001dddddddd",  "10001011dddddddd",  "10001101dddddddd",
  "10001111dddddddd",  "1001nnnndddddddd",  "1010dddddddddddd",  "1011dddddddddddd",
  "11000000dddddddd",  "11000001dddddddd",  "11000010dddddddd",  "11000011iiiiiiii",
  "11000100dddddddd",  "11000101dddddddd",  "11000110dddddddd",  "11000111dddddddd",
  "11001000iiiiiiii",  "11001001iiiiiiii",  "11001010iiiiiiii",  "11001011iiiiiiii",
  "11001100iiiiiiii",  "11001101iiiiiiii",  "11001110iiiiiiii",  "11001111iiiiiiii",
  "1101nnnndddddddd",  "1110nnnniiiiiiii",
};
#define NPATTERNS (int)(sizeof(patterns) / sizeof(patterns[0]))

static int matches(unsigned op, const char *p) {
  int b;
  for (b = 0; b < 16; b++) {
    const int bit = (op >> (15 - b)) & 1;
    if ((p[b] == '0' && bit) || (p[b] == '1' && !bit)) return 0;
  }
  return 1;
}

int main(void) {
  static int pattern_class[512], class_pattern[512];
  long errors = 0, legal = 0;
  unsigned op;
  int i;

  for (i = 0; i < 512; i++) pattern_class[i] = class_pattern[i] = -1;
  for (op = 0; op < 65536; op++) {
    const int cls = sh2ref_class((uint16_t)op);
    int found = -1, count = 0;
    for (i = 0; i < NPATTERNS; i++) if (matches(op, patterns[i])) { found = i; count++; }
    if (count > 1) { if (errors++ < 20) printf("code %04X : %d motifs du manuel lui correspondent\n", op, count); continue; }
    if ((count == 1) != (cls != 0)) {
      if (errors++ < 20) printf("code %04X : %s pour le modèle, %s pour le manuel\n", op, cls ? sh2ref_class_name(cls) : "illégal", count ? patterns[found] : "aucun motif");
      continue;
    }
    if (!count) continue;
    legal++;
    if (pattern_class[found] < 0) pattern_class[found] = cls;
    else if (pattern_class[found] != cls) { if (errors++ < 20) printf("code %04X : motif %s, classes %s et %s\n", op, patterns[found], sh2ref_class_name(cls), sh2ref_class_name(pattern_class[found])); }
    if (class_pattern[cls] < 0) class_pattern[cls] = found;
    else if (class_pattern[cls] != found) { if (errors++ < 20) printf("code %04X : classe %s, motifs %s et %s\n", op, sh2ref_class_name(cls), patterns[found], patterns[class_pattern[cls]]); }
  }
  for (i = 0; i < NPATTERNS; i++) if (pattern_class[i] < 0) { errors++; printf("motif %s : aucun code\n", patterns[i]); }
  printf("Décodage comparé au tableau des codes du manuel : %d motifs, %ld codes légaux, %ld codes illégaux, %ld désaccord(s)\n",
         NPATTERNS, legal, 65536 - legal, errors);
  return errors ? 1 : 0;
}
