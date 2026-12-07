// Manettes de tous types (ST-169, chapitre 3) : INTBACK des périphériques en mode 15 octets sur les deux
// ports, puis lecture des données selon le format du manuel, quel que soit ce qui est branché (kronos-run
// --manette1 / --manette2, multitap par option ; tests/materiel/manettes.sh joue chaque branchement).
// État de port (figures 3.11 à 3.20) : F0H rien, F1H un périphérique direct, 1nH multitap à n connecteurs ;
// identifiant de périphérique : type dans le quartet haut, taille des données dans le bas (FFH : connecteur
// vide). Au repos, d'après les tables du manuel : manette numérique (02H) 2 octets à FFH (bouton enfoncé =
// 0) ; périphérique analogique (1nH, manette 3D 16H, volant 13H) : 2 octets de boutons à FFH puis les axes
// (absolus, relevés) ; souris (E3H) : boutons à 0 (1 = enfoncé), déplacements et signes à 0.
#include "banc.h"

#define SMPC(r) REG8(0x20100000 + (r))

static u8 oreg[32];

static void nom_fmt(char *d, const char *pre, u32 port, const char *suf, u32 id) {
  static const char hex[] = "0123456789ABCDEF";
  u32 i = 0, k;
  for (k = 0; pre[k]; k++) d[i++] = pre[k];
  d[i++] = (char)('1' + port);
  d[i++] = ' ';
  d[i++] = hex[(id >> 4) & 15]; d[i++] = hex[id & 15];
  d[i++] = ' ';
  for (k = 0; suf[k] && i < 27; k++) d[i++] = suf[k];
  d[i] = 0;
}

// vérifie un périphérique dont l'identifiant est en oreg[p] ; rend la position suivante
static u32 peripherique(u32 port, u32 p) {
  char nom[28];
  u32 id = oreg[p], n = id & 15, k, ok;
  if (id == 0xFF) return p + 1;                  // connecteur vide
  nom_fmt(nom, "MANETTE P", port, "TAILLE", id);
  bm_verifie(nom, 1, (u32)(p + 1 + n <= 32));
  switch (id >> 4) {
    case 0x0:                                     // numérique
      for (ok = 1, k = 0; k < n; k++) ok &= oreg[p + 1 + k] == 0xFF;
      nom_fmt(nom, "MANETTE P", port, "REPOS", id);
      bm_verifie(nom, 1, ok);
      break;
    case 0x1:                                     // analogique : boutons, puis axes absolus
      nom_fmt(nom, "MANETTE P", port, "BOUTONS REPOS", id);
      bm_verifie(nom, 0xFFFF, (u32)((oreg[p + 1] << 8) | oreg[p + 2]));
      for (k = 2; k < n; k++) {
        char suf[6] = "AXE 0";
        suf[4] = (char)('0' + k - 2);
        nom_fmt(nom, "MANETTE P", port, suf, id);
        bm_releve(nom, oreg[p + 1 + k]);
      }
      break;
    case 0xE:                                     // souris
      for (ok = 1, k = 0; k < n; k++) ok &= oreg[p + 1 + k] == 0x00;
      nom_fmt(nom, "MANETTE P", port, "SOURIS REPOS", id);
      bm_verifie(nom, 1, ok);
      break;
    default:
      nom_fmt(nom, "MANETTE P", port, "TYPE INCONNU", id);
      bm_verifie(nom, 0, 1);
  }
  return p + 1 + n;
}

void tests_manettes(void) {
  char nom[28];
  u32 i, k, p, port;
  bm_section("MANETTES");
  bm_ref("SMPC 3");
  while (SMPC(0x63) & 1) {}
  SMPC(0x01) = 0x00; SMPC(0x03) = 0x0A; SMPC(0x05) = 0xF0;   // périphériques seuls, 15 octets par port
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (k = 0; k < 4; k++) attente_vblank();
  for (i = 0; i < 32; i++) oreg[i] = SMPC(0x21 + i * 2);
  SMPC(0x01) = 0x40;                                         // fin
  for (k = 0; k < 2; k++) attente_vblank();
  for (p = 0, port = 0; port < 2 && p < 32; port++) {
    u32 st = oreg[p++];
    nom_fmt(nom, "MANETTE P", port, "ETAT DE PORT", st);
    bm_verifie(nom, 1, (u32)(st == 0xF0 || st == 0xF1 || (st >> 4) == 1));
    if (st == 0xF0) continue;
    if (st == 0xF1) { p = peripherique(port, p); continue; }
    if ((st >> 4) == 1)                                       // multitap : n connecteurs
      for (k = 0; k < (st & 15) && p < 32; k++) p = peripherique(port, p);
  }
}
