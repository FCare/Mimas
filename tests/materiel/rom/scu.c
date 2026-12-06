// SCU (ST-097-R5) vue du programme, dans la machine entière : minuterie 0 comptée sur les débuts de
// HBLANK depuis la fin du retour vertical (T0C), minuterie 1 relancée à chaque ligne (T1S), drapeaux
// d'état IST (bits 3 et 4) avec les interruptions masquées (IMS). Ligne relue au VCNT du VDP2.
#include "banc.h"

#define T0C   REG32(0x25FE0090)
#define T1S   REG32(0x25FE0094)
#define T1MD  REG32(0x25FE0098)
#define IMS   REG32(0x25FE00A0)
#define IST   REG32(0x25FE00A4)
#define TVSTAT REG16(0x25F80004)
#define VCNT  REG16(0x25F8000A)
#define EXTEN REG16(0x25F80002)

static u32 ligne_du_drapeau(u32 bit) {
  u32 i;
  IST = ~bit;
  for (i = 0; i < 4000000; i++) if (IST & bit) break;
  (void)EXTEN;                                    // la lecture d'EXTEN fige HCNT et VCNT (comme rom/registres.c)
  return VCNT & 0x3FF;
}

void tests_scu(void) {
  u32 ims = IMS, v, k;
  static const u16 cibles[3] = {40, 100, 200};
  bm_section("SCU DANS LA MACHINE");
  bm_ref("SCU ST-097 TIMER");
  IMS = ims | 0x18;                               // minuteries masquées : seuls les drapeaux montent
  T1MD = 1;                                       // TENB : minuteries en service, T1 à chaque ligne
  for (k = 0; k < 3; k++) {
    T0C = cibles[k];
    attente_vblank();
    v = ligne_du_drapeau(0x08);
    // VCNT compte les lignes depuis le haut de l'affichage ; la minuterie 0 compte les HBLANK depuis la
    // fin du retour vertical : drapeau à la ligne T0C (à une ligne près, le temps de relire)
    bm_verifie(k == 0 ? "T0 A LA LIGNE 40" : k == 1 ? "T0 A LA LIGNE 100" : "T0 A LA LIGNE 200",
               cibles[k], (v + 1 >= cibles[k] && v <= cibles[k] + 1) ? cibles[k] : v);
  }
  // minuterie 1 : son drapeau remonte à chaque ligne ; deux montées de suite sont sur des lignes voisines
  T1S = 100;
  attente_vblank();
  {
    u32 a = ligne_du_drapeau(0x10), b = ligne_du_drapeau(0x10);
    bm_verifie("T1 CHAQUE LIGNE", 1, (u32)(b == a + 1));
  }
  // T1MD bit 8 : la minuterie 1 ne part que sur la ligne où la minuterie 0 a atteint T0C
  T0C = 120;
  T1MD = 0x101;
  attente_vblank();
  v = ligne_du_drapeau(0x10);
  bm_verifie("T1 SUR LA LIGNE DE T0", 120, (v + 1 >= 120 && v <= 121) ? 120 : v);
  T1MD = 0;
  IST = ~0x18u;
  // drapeaux V-blank IN (bit 0), V-blank OUT (bit 1), H-blank IN (bit 2) : V-blank IN à l'entrée du retour
  // vertical (ligne 224, VBLANK de TVSTAT à 1), V-blank OUT à sa fin (VBLANK à 0), H-blank IN avec HBLANK
  bm_ref("SCU ST-097 IST");
  IMS = ims | 0x07;
  attente_vblank();
  v = ligne_du_drapeau(0x01);
  bm_verifie("VBI A LA LIGNE 224", 224, (v + 1 >= 224 && v <= 225) ? 224 : v);
  bm_verifie("VBI AVEC VBLANK", 8, TVSTAT & 8);
  ligne_du_drapeau(0x02);
  bm_verifie("VBO SANS VBLANK", 0, TVSTAT & 8);
  IST = ~0x04u;
  {
    u32 i, h = 0;
    for (i = 0; i < 4000000; i++) if (IST & 0x04) break;
    h = TVSTAT & 4;
    bm_verifie("HBI AVEC HBLANK", 4, h);
  }
  IST = ~0x07u;
  IMS = ims;
}
