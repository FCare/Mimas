// Rendu oracle d'un état de scène du banc matériel (format KBE1 de tests/materiel, le même que
// lisent vdp2ref et vdp2sim) :
//
//   scene <état de scène> <image.ppm>
//
// Sert à confronter l'oracle (yabause/src/core/video/oracle/vdp2_oracle.c) au modèle du manuel
// (vdp2ref) et au VDP2 du cœur MiSTer simulé (vdp2sim) sur les mêmes états (tests/oracle/lancer.sh).
// Code de retour : 0 image écrite, 1 erreur de fichier, 2 état non pris en charge (changement au
// milieu d'une ligne, liste KBL3).
#include "vdp2_oracle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { O_REGS = 4, O_CRAM = 0x200, O_TAMPON = 0x2000, O_VRAM = 0x42000, TAILLE = 0xC2000 };
static uint8_t e[TAILLE];

static void regs_de(uint16_t* r) {
  for (int i = 0; i < VDP2O_NREGS; ++i) r[i] = (uint16_t)((e[O_REGS + i * 2] << 8) | e[O_REGS + i * 2 + 1]);
}

int main(int argc, char** argv) {
  FILE* f;
  if (argc < 3 || !(f = fopen(argv[1], "rb")) || fread(e, 1, TAILLE, f) != TAILLE || memcmp(e, "KBE1", 4)) {
    fprintf(stderr, "usage : scene <état de scène KBE1> <image.ppm>\n");
    return 1;
  }
  fclose(f);
  if (!memcmp(e + 0x130, "KBL3", 4)) { fprintf(stderr, "changement au milieu d'une ligne (KBL3) : non pris en charge\n"); return 2; }
  const int multi = !memcmp(e + 0x130, "KBL2", 4), un = !memcmp(e + 0x130, "KBL1", 4);
  int coupe = -1, nc = 0;
  if (un || multi) { coupe = (e[0x134] << 8) | e[0x135]; nc = (e[0x136] << 8) | e[0x137]; if (nc > 25) nc = 25; }
  uint16_t regs[VDP2O_NREGS];
  regs_de(regs);
  int w, h, dbl;
  vdp2o_dimensions(regs, &w, &h, &dbl);
  static uint8_t image[VDP2O_LMAX * 512 * 3];
  static uint16_t vdp1[VDP2O_LMAX];
  Vdp2oContexte c;
  vdp2o_init(&c);
  const int haute = (regs[0] & 2) != 0, huit = haute;   // le banc range un tampon 8 bits en haute résolution
  for (int y = 0; y < h; ++y) {
    // changements à partir d'une rangée (vdp2ref : « KBL1 », « KBL2 »)
    if (y == coupe || multi)
      for (int n = 0; n < nc; ++n) {
        const uint8_t* q = e + 0x138 + n * 8;
        const unsigned adr = ((unsigned)q[0] << 24) | (q[1] << 16) | (q[2] << 8) | q[3];
        if (multi && ((q[4] << 8) | q[5]) != y) continue;
        const unsigned o = adr < 0x200 ? O_REGS + adr : adr >= 0x100000 ? O_CRAM + ((adr - 0x100000) & 0xFFF) : O_VRAM + (adr & 0x7FFFF);
        e[o] = q[6];
        e[o + 1] = q[7];
      }
    regs_de(regs);
    // points du VDP1 tels que le VDP1 les envoie : tampon de 512 x 256 mots, ou 1024 x 256 octets
    // en haute résolution (octet haut à FFH, MiSTer VOUTO) ; en double densité, une seule trame
    const int fy = dbl ? y >> 1 : y;
    for (int x = 0; x < w; ++x) {
      if (huit) vdp1[x] = (uint16_t)(0xFF00 | e[O_TAMPON + fy * 1024 + x]);
      else { const unsigned p = O_TAMPON + (fy * 512 + x) * 2; vdp1[x] = (uint16_t)((e[p] << 8) | e[p + 1]); }
    }
    Vdp2oEntree in;
    in.vram = e + O_VRAM;
    in.cram = e + O_CRAM;
    in.regs = regs;
    in.vdp1 = vdp1;
    in.ligne = dbl ? y >> 1 : y;
    in.y = y;
    in.trame = y & 1;
    in.exbg = NULL;
    Vdp2oSortie s;
    /* SCENE_POINT=x,y : pile du point (x, y) sur la sortie d'erreur (diagnostic) */
    static int px = -2, py = -1;
    if (px == -2) { const char* pt = getenv("SCENE_POINT"); px = -1; if (pt) sscanf(pt, "%d,%d", &px, &py); }
    vdp2o_detail_x = (px >= 0 && y == py) ? px : -1;
    vdp2o_ligne(&c, &in, &s);
    if (vdp2o_detail_x >= 0) fprintf(stderr, "point (%d, %d) : %s ; oracle %06X\n", px, py, vdp2o_detail, s.rgb[px] & 0xFFFFFF);
    for (int x = 0; x < w; ++x) {
      image[(y * w + x) * 3] = (uint8_t)s.rgb[x];
      image[(y * w + x) * 3 + 1] = (uint8_t)(s.rgb[x] >> 8);
      image[(y * w + x) * 3 + 2] = (uint8_t)(s.rgb[x] >> 16);
    }
  }
  if (!(f = fopen(argv[2], "wb"))) return 1;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  fwrite(image, 1, (size_t)w * h * 3, f);
  fclose(f);
  return 0;
}
