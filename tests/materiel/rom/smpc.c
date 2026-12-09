// SMPC (ST-169-R1) : scripts de commandes de smpc_scripts.h, joués ici sur les registres du SMPC.
// Les attendus viennent du SMPC du cœur MiSTer simulé (microcontrôleur HMCS400 et son programme),
// rangés à la construction dans smpc_attendus.h (modele/smpc_mister/construire.sh).
#include "banc.h"
#include "smpc_scripts.h"
#include "smpc_attendus.h"

#define SMPC(r) REG8(0x20100000 + (r))
#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)
#define TCR_ REG8(0xFFFFFE16)

static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }

#ifndef SMPC_SANS_ATTENDU
static const struct smpc_op *reprise = smpc_script;
static unsigned n;
// joue le script jusqu'à S_PAUSE ou S_FIN
static void joue(void) {
  const struct smpc_op *o;
  bm_section("SMPC");
  bm_ref("SMPC");
  TCR_ = 0;                                       // compteur libre à φ/8
  // le programme de démarrage peut avoir laissé une commande en cours
  while (SMPC(0x63) & 1) {}
  for (o = reprise; o->op != S_FIN; o++) {
    if (o->op == S_PAUSE) { reprise = o + 1; return; }
    if (o->op == S_ECRIT) SMPC(o->reg) = o->val;
    else if (o->op == S_ATTEND) {
      // val x 100 cycles du SMPC (4 MHz) = val x 25 µs, soit val x 84 tics à φ/8 (26,87 MHz)
      u32 t = 0, b = (u32)o->val * 84;
      b = (u32)(((unsigned long long)b * b) / (bm_tics_vers_reels(b) ? bm_tics_vers_reels(b) : 1));   // en tics mesurés
      u16 av = frc(), tt;
      while (t < b) { tt = frc(); t += (u16)(tt - av); av = tt; }
    } else if (o->op == S_LIT) {
      u32 v = SMPC(o->reg);
      bm_verifie(o->nom, smpc_attendu[n], v);
      n++;
    } else if (o->op == S_SF) {
      // durée jusqu'à SF = 0, en cycles du SMPC : tics x 8 x 4 MHz / φ (φ = 26,874 MHz en 320 points NTSC)
      u32 t = 0, c;
      u16 av = frc(), tt;
      while (SMPC(0x63) & 1) { tt = frc(); t += (u16)(tt - av); av = tt; if (t > 50000000u) break; }
      tt = frc(); t += (u16)(tt - av);
      c = (u32)(((unsigned long long)bm_tics_vers_reels(t) * 32000000ull) / (unsigned long long)bm_phi_hz());
      if (o->nom) {
        u32 a = smpc_attendu[n];
        // à 25 % près (et au moins 40 cycles : la lecture de SF en boucle a son propre temps)
        u32 marge = a / 4 > 40 ? a / 4 : 40;
        bm_verifie(o->nom, a, (c + marge >= a && c <= a + marge) ? a : c);
      }
      n++;
    }
  }
  reprise = o;
}
#endif

static volatile u32 nmi_recue;
static void __attribute__((interrupt_handler)) gest_nmi(void) { nmi_recue++; }
static u32 lit_vbr(void) { u32 v; __asm__ volatile("stc vbr,%0" : "=r"(v)); return v; }

void tests_smpc_fin(void) {
#ifndef SMPC_SANS_ATTENDU
  volatile u32 *vbr = (volatile u32 *)lit_vbr();
  u32 anc = vbr[11];                              // vecteur 11 : NMI
  vbr[11] = (u32)gest_nmi;
  nmi_recue = 0;
  joue();
  // CKCHG remet à zéro VDP1, VDP2, SCU et son, puis envoie une NMI au maître (Mednafen, smpc.cpp) : trois
  // NMI en tout avec NMIREQ ; l'affichage est remis en place (VDP2 remis à zéro : écran éteint)
  bm_affichage();
  bm_ref("SMPC NMI");
  bm_verifie("NMI : NMIREQ ET DEUX CKCHG", 3, nmi_recue);
  vbr[11] = anc;
#endif
}

void tests_smpc(void) {
#ifndef SMPC_SANS_ATTENDU
  joue();
#endif
  // Lecture de SF : bit 0 = SF, bits 7-1 = dernier octet écrit sur le bus du SMPC, quel que soit le
  // registre (MiSTer SMPC.sv : {IO_BUF[7:1],SF} ; Mednafen smpc.cpp : BusBuffer | SF ; le manuel ne définit
  // que le bit 0). Greatest Nine '97 compare l'octet entier à 1 juste après INTBACK (10H écrit) et
  // n'attend donc pas : avec 01H, il restait dans son attente.
  {
    bm_ref("SMPC SF");
    while (SMPC(0x63) & 1) {}
    SMPC(0x0D) = 0xA5;                                   // IREG6 : aucune commande lancée
    bm_verifie("SF BITS 7-1 DERNIER OCTET ECRIT", 0xA4, SMPC(0x63));
    SMPC(0x0D) = 0x00;
    bm_verifie("SF BITS 7-1 APRES 00H", 0x00, SMPC(0x63));
  }
  // INTBACK des périphériques seuls (IREG1 = 0AH : PEN, OPE, ports en mode 15 octets). Attendu tiré du
  // manuel (ST-169, données des périphériques) pour une manette numérique au repos sur chaque port, ce que
  // kronos-run branche : état du port F1H (direct, un périphérique), identifiant 02H (manette numérique,
  // 2 octets), puis FFFFH. À FAIRE : la simulation de MiSTer ne reconnaît pas encore la manette simulée.
  {
    static const u8 attendu[8] = {0xF1, 0x02, 0xFF, 0xFF, 0xF1, 0x02, 0xFF, 0xFF};
    static const char *noms[8] = {"MANETTES PORT 1 ETAT", "MANETTES PORT 1 ID", "MANETTES PORT 1 DONNEE 1",
                                  "MANETTES PORT 1 DONNEE 2", "MANETTES PORT 2 ETAT", "MANETTES PORT 2 ID",
                                  "MANETTES PORT 2 DONNEE 1", "MANETTES PORT 2 DONNEE 2"};
    u32 i, k;
    bm_ref("SMPC INTBACK");
    while (SMPC(0x63) & 1) {}
    SMPC(0x01) = 0x00; SMPC(0x03) = 0x0A; SMPC(0x05) = 0xF0;
    SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
    for (k = 0; k < 4; k++) attente_vblank();
    for (i = 0; i < 8; i++) bm_verifie(noms[i], attendu[i], SMPC(0x21 + i * 2));
    bm_verifie("MANETTES SR", 0xC0, SMPC(0x61));      // SR : 1, PDL = 1 (première donnée), NPE = 0, ports en 15 octets
    // fin : arrêt de la demande (IREG0 bit 6)
    SMPC(0x01) = 0x40;
    for (k = 0; k < 2; k++) attente_vblank();
    // port 1 en mode 0 octet (P1MD = 11) : ses données sont retirées, OREG0 commence par le port 2 (figure 3.11)
    while (SMPC(0x63) & 1) {}
    SMPC(0x01) = 0x00; SMPC(0x03) = 0x3A; SMPC(0x05) = 0xF0;   // P1MD = 11, PEN, OPE
    SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
    for (k = 0; k < 4; k++) attente_vblank();
    bm_verifie("MANETTES 0 OCTET ETAT", 0xF1, SMPC(0x21));
    bm_verifie("MANETTES 0 OCTET ID", 0x02, SMPC(0x23));
    bm_verifie("MANETTES 0 OCTET SR", 0xC3, SMPC(0x61));
    SMPC(0x01) = 0x40;
    for (k = 0; k < 2; k++) attente_vblank();
  }
  // mode direct du SH-2 (IOSEL1 = 1, DDR1 : TH et TR en sortie) : manette standard au repos, table 3.36 :
  // TH TR = 11 -> TL, L, 1, 0, 0 ; 01 -> haut, bas, gauche, droite ; 10 -> Start, A, C, B ; 00 -> R, X, Y, Z
  {
    static const u8 sel[4] = {0x60, 0x20, 0x40, 0x00}, att[4] = {0x1C, 0x1F, 0x1F, 0x1F};
    static const char *noms[4] = {"DIRECT TH 1 TR 1", "DIRECT TH 0 TR 1", "DIRECT TH 1 TR 0", "DIRECT TH 0 TR 0"};
    u32 i, j;
    bm_ref("SMPC DIRECT");
    SMPC(0x7D) = 0x01;                                   // IOSEL1
    SMPC(0x79) = 0x60;                                   // DDR1 : TH, TR en sortie
    for (i = 0; i < 4; i++) {
      SMPC(0x75) = sel[i];
      for (j = 0; j < 2000; j++) {}                      // le manuel demande d'attendre la réponse (2 µs)
      bm_verifie(noms[i], att[i], SMPC(0x75) & 0x1F);
    }
    SMPC(0x75) = 0x60;
    SMPC(0x79) = 0x00;
    SMPC(0x7D) = 0x00;
  }  tests_manettes();
}
