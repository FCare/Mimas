// Cache du SH-2 (SH7604 Hardware Manual, section 8). Les attendus viennent du manuel seul.
//
// Le cache est commun aux instructions et aux données : tout ce que le programme lit, cache
// allumé, y entre. Pour qu'un test ne dépende pas de l'endroit où le compilateur a rangé son
// code et ses constantes, le cache n'est allumé que le temps d'un accès, dans trois routines
// en assembleur de moins d'une ligne (16 octets), alignées sur 1024 octets : elles occupent
// l'entrée 0, les données de test l'entrée ENT. Tout le reste (relecture du tableau
// d'adresses, du tableau de données, enregistrement des résultats) se fait cache éteint,
// ce qui ne doit rien changer à son contenu (8.2, bit CE).
#include "banc.h"

#define CCR 0xFFFFFE92
#define ENT 0x30                                   // entrée (bits 9 à 4 de l'adresse) des données de test
#define A(k) (0x060C0000u + (ENT << 4) + ((u32)(k) << 10))   // même entrée, étiquettes différentes
#define HORS(a) ((a) | 0x20000000u)               // même adresse par la zone sans cache

u32 cp_lit(u32 adresse, u32 ccr, u32 marche);
void cp_ecrit(u32 adresse, u32 ccr, u32 marche, u32 valeur);
u32 cp_tas(u32 adresse, u32 ccr, u32 marche);
__asm__(
  ".section .text.cachep,\"ax\"\n"
  ".balign 1024\n"
  ".global _cp_lit\n"
  "_cp_lit:\n"
  "  mov.b r6,@r5\n"        // cache allumé
  "  mov.l @r4,r0\n"
  "  mov #0,r1\n"
  "  mov.b r1,@r5\n"        // cache éteint
  "  rts\n"
  "  nop\n"
  ".balign 1024\n"
  ".global _cp_ecrit\n"
  "_cp_ecrit:\n"
  "  mov.b r6,@r5\n"
  "  mov.l r7,@r4\n"
  "  mov #0,r1\n"
  "  mov.b r1,@r5\n"
  "  rts\n"
  "  nop\n"
  ".balign 1024\n"
  ".global _cp_tas\n"
  "_cp_tas:\n"
  "  mov.b r6,@r5\n"
  "  tas.b @r4\n"
  "  movt r0\n"
  "  mov #0,r1\n"
  "  mov.b r1,@r5\n"
  "  rts\n"
  "  nop\n"
  ".balign 1024\n"
  ".global _cp_appel\n"          // appelle le code en r4 cache allumé (CCR en r5, valeur en r6)
  "_cp_appel:\n"
  "  sts.l pr,@-r15\n"
  "  mov.b r6,@r5\n"
  "  jsr @r4\n"
  "  nop\n"
  "  mov #0,r1\n"
  "  mov.b r1,@r5\n"
  "  lds.l @r15+,pr\n"
  "  rts\n"
  "  nop\n"
  ".text\n");
u32 cp_appel(u32 adresse, u32 ccr, u32 marche);

static u32 etiquette(u32 a) { return (a >> 10) & 0x7FFFF; }
static void purge(void) { REG8(CCR) = 0x00; REG8(CCR) = 0x10; REG8(CCR) = 0x00; }
// Tableau d'adresses de l'entrée ENT, voie v (8.4.9) : étiquette en 28-10, LRU en 9-4, V en 2.
static u32 adresses(int v) { REG8(CCR) = (u8)(v << 6); return REG32(0x60000000u | (ENT << 4)); }
static u32 lru(void) { u32 r = (adresses(0) >> 4) & 0x3F; REG8(CCR) = 0; return r; }
static u32 voie(u32 a) {   // voie qui contient l'adresse, 4 si aucune
  int v;
  u32 r = 4;
  for (v = 0; v < 4; v++) { const u32 x = adresses(v); if ((x & 4) && ((x >> 10) & 0x7FFFF) == etiquette(a)) r = (u32)v; }
  REG8(CCR) = 0;
  return r;
}
static u32 valides(void) { int v; u32 n = 0; for (v = 0; v < 4; v++) n += (adresses(v) >> 2) & 1; REG8(CCR) = 0; return n; }
static u32 donnees(u32 v, u32 a) { return REG32(0xC0000000u + (v << 10) + (ENT << 4) + (a & 0xC)); }

void tests_cache(void) {
  int k;
  u32 v;

  bm_section("CACHE SH-2");
  for (k = 0; k < 6; k++) REG32(HORS(A(k))) = 0x11110000u + (u32)k;

  bm_ref("SH7604 8.4.6");
  purge();
  bm_verifie("PURGE : AUCUNE VOIE VALIDE", 0, valides());
  bm_verifie("PURGE : LRU A ZERO", 0, lru());

  // Ordre de remplacement et valeurs du LRU (tables 8.3 et 8.4)
  bm_ref("SH7604 8.4.5");
  bm_verifie("DEFAUT : DONNEE LUE", 0x11110000u, cp_lit(A(0), CCR, 0x01));
  bm_verifie("1ER DEFAUT : VOIE 3", 3, voie(A(0)));
  bm_verifie("LRU APRES VOIE 3", 0x0B, lru());
  cp_lit(A(1), CCR, 0x01);
  bm_verifie("2E DEFAUT : VOIE 2", 2, voie(A(1)));
  bm_verifie("LRU APRES VOIE 2", 0x1E, lru());
  cp_lit(A(2), CCR, 0x01);
  bm_verifie("3E DEFAUT : VOIE 1", 1, voie(A(2)));
  bm_verifie("LRU APRES VOIE 1", 0x38, lru());
  cp_lit(A(3), CCR, 0x01);
  bm_verifie("4E DEFAUT : VOIE 0", 0, voie(A(3)));
  bm_verifie("LRU APRES VOIE 0", 0x00, lru());
  bm_verifie("QUATRE VOIES VALIDES", 4, valides());
  cp_lit(A(4), CCR, 0x01);
  bm_verifie("5E DEFAUT : REMPLACE VOIE 3", 3, voie(A(4)));
  bm_verifie("L'ANCIENNE LIGNE EST SORTIE", 4, voie(A(0)));
  cp_lit(A(2), CCR, 0x01);
  bm_verifie("SUCCES VOIE 1 : LRU", 0x29, lru());
  bm_verifie("SUCCES : PAS DE REMPLACEMENT", 3, voie(A(4)));

  // Le cache garde sa copie : pas d'espionnage du bus (8.5.3), zone sans cache (8.4.3)
  bm_ref("SH7604 8.4.3");
  purge();
  REG32(HORS(A(0))) = 0x11111111u;
  cp_lit(A(0), CCR, 0x01);
  REG32(HORS(A(0))) = 0x22222222u;
  bm_verifie("CACHE : ANCIENNE VALEUR", 0x11111111u, cp_lit(A(0), CCR, 0x01));
  bm_verifie("SANS CACHE : NOUVELLE VALEUR", 0x22222222u, REG32(HORS(A(0))));
  bm_ref("SH7604 8.4.8");
  v = voie(A(0));
  bm_verifie("TABLEAU DE DONNEES = VOIE", 0x11111111u, v < 4 ? donnees(v, A(0)) : 0xDEAD0000u);

  // Écriture au travers (8.4.2)
  bm_ref("SH7604 8.4.2");
  cp_ecrit(A(0), CCR, 0x01, 0x33333333u);
  bm_verifie("ECRITURE : EN MEMOIRE", 0x33333333u, REG32(HORS(A(0))));
  bm_verifie("ECRITURE : DANS LA VOIE", 0x33333333u, cp_lit(A(0), CCR, 0x01));
  purge();
  cp_ecrit(A(1), CCR, 0x01, 0x44444444u);
  bm_verifie("ECRITURE SANS SUCCES : MEMOIRE", 0x44444444u, REG32(HORS(A(1))));
  bm_verifie("ECRITURE SANS SUCCES : PAS DE LIGNE", 4, voie(A(1)));

  // Purge associative (8.4.7)
  bm_ref("SH7604 8.4.7");
  purge();
  REG32(HORS(A(0))) = 0xAAAA0000u;
  cp_lit(A(0), CCR, 0x01);
  cp_lit(A(1), CCR, 0x01);
  REG32(HORS(A(0))) = 0x55555555u;
  REG32(0x40000000u | A(0)) = 0;
  bm_verifie("PURGE ASSOC. : LIGNE INVALIDE", 4, voie(A(0)));
  bm_verifie("PURGE ASSOC. : VOISINE GARDEE", 2, voie(A(1)));
  bm_verifie("PURGE ASSOC. : LRU INCHANGE", 0x1E, lru());
  bm_verifie("PURGE ASSOC. : RELECTURE MEMOIRE", 0x55555555u, cp_lit(A(0), CCR, 0x01));
  v = valides();
  REG32(0x40000000u | A(5)) = 0;
  bm_verifie("PURGE ASSOC. ABSENTE : RIEN", v, valides());

  // Bit OD : pas de remplacement sur défaut de donnée (8.2)
  bm_ref("SH7604 8.2");
  purge();
  bm_verifie("OD : DONNEE LUE", 0x55555555u, cp_lit(A(0), CCR, 0x05));
  bm_verifie("OD : PAS DE LIGNE", 4, voie(A(0)));
  // Éteindre le cache ne le vide pas
  purge();
  cp_lit(A(0), CCR, 0x01);
  REG8(CCR) = 0x00;
  bm_verifie("CE A 0 : LIGNE GARDEE", 3, voie(A(0)));

  // TAS : lecture hors cache, écriture avec mise à jour de la voie (8.4.4)
  bm_ref("SH7604 8.4.4");
  purge();
  REG32(HORS(A(0))) = 0x00FFFFFFu;
  cp_lit(A(0), CCR, 0x01);
  REG32(HORS(A(0))) = 0x01FFFFFFu;
  bm_verifie("TAS : LIT LA MEMOIRE (T = 0)", 0, cp_tas(A(0), CCR, 0x01));
  bm_verifie("TAS : ECRIT LA MEMOIRE", 0x81FFFFFFu, REG32(HORS(A(0))));
  bm_verifie("TAS : MET LA VOIE A JOUR", 0x81FFFFFFu, cp_lit(A(0), CCR, 0x01));

  // Mode deux voies : seules les voies 3 et 2 sont remplacées (8.4.5, 8.5.4)
  bm_ref("SH7604 8.5.4");
  purge();
  cp_lit(A(0), CCR, 0x09);
  bm_verifie("DEUX VOIES : 1ER DEFAUT VOIE 3", 3, voie(A(0)));
  cp_lit(A(1), CCR, 0x09);
  bm_verifie("DEUX VOIES : 2E DEFAUT VOIE 2", 2, voie(A(1)));
  cp_lit(A(2), CCR, 0x09);
  bm_verifie("DEUX VOIES : 3E DEFAUT VOIE 3", 3, voie(A(2)));
  bm_verifie("DEUX VOIES : VOIE 2 GARDEE", 2, voie(A(1)));

  // Le cache contient aussi les instructions (8.1) : un code modifié en mémoire derrière le
  // cache continue de s'exécuter tel qu'il est dans le cache, jusqu'à la purge (8.5.3).
  bm_ref("SH7604 8.1");
  {
    const u32 code = 0x060C0000u + (0x20u << 4);            // entrée 0x20 : pas celle des données
    REG32(HORS(code)) = 0xE001000Bu;                        // mov #1,r0 ; rts
    REG32(HORS(code) + 4) = 0x00090009u;                    // nop (créneau) ; nop
    purge();
    bm_verifie("CODE : PREMIERE EXECUTION", 1, cp_appel(code, CCR, 0x01));
    REG32(HORS(code)) = 0xE002000Bu;                        // mov #2 écrit en mémoire, hors cache
    bm_verifie("CODE MODIFIE HORS CACHE : ANCIEN", 1, cp_appel(code, CCR, 0x01));
    purge();
    bm_verifie("CODE APRES PURGE : NOUVEAU", 2, cp_appel(code, CCR, 0x01));
    cp_ecrit(code, CCR, 0x01, 0xE003000Bu);                 // écrit par la zone cachée : la ligne suit
    bm_verifie("CODE ECRIT PAR LE CACHE : NOUVEAU", 3, cp_appel(code, CCR, 0x01));
    REG32(HORS(code)) = 0xE004000Bu;
    REG32(0x40000000u | code) = 0;                          // purge associative de la ligne
    bm_verifie("CODE APRES PURGE ASSOC. : NOUVEAU", 4, cp_appel(code, CCR, 0x01));
    REG32(HORS(code)) = 0xE005000Bu;
    bm_verifie("CODE, CACHE ETEINT : MEMOIRE", 5, cp_appel(code, CCR, 0x00));
  }

  // Bit ID (8.2) : les instructions ne remplacent plus de ligne ; les données si
  bm_ref("SH7604 8.2 ID");
  {
    const u32 code = 0x060C0000u + (0x20u << 4);
    REG32(HORS(code)) = 0xE006000Bu;
    REG32(HORS(code) + 4) = 0x00090009u;
    purge();
    bm_verifie("ID : CODE EXECUTE", 6, cp_appel(code, CCR, 0x03));
    REG32(HORS(code)) = 0xE007000Bu;
    bm_verifie("ID : CODE NON GARDE", 7, cp_appel(code, CCR, 0x03));
    REG32(HORS(A(0))) = 0x66666666u;
    purge();
    bm_verifie("ID : DONNEE LUE", 0x66666666u, cp_lit(A(0), CCR, 0x03));
    bm_verifie("ID : DONNEE GARDEE", 3, voie(A(0)));
  }

  purge();
}
