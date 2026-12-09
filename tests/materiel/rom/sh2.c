// Périphériques du SH7604 vus du programme : diviseur (DIVU), contrôleur de DMA (DMAC), minuterie libre
// (FRT, comparaison). Cas normaux d'après le manuel du SH7604 ; dépassements du diviseur d'après Mednafen
// (sh7095.inc, relevés sur console), MiSTer (SH7604 simulé) n'étant pas encore branché ici.
#include "banc.h"

// Kronos s'arrête net (division entière de l'hôte : SIGFPE) sur 80000000H / FFFFFFFFH, en 32 et en
// 64 bits : ces deux cas ne sont joués qu'avec la tranche 1024 (BANC_TRANCHES), sinon la passe entière
// est perdue. Voir ECARTS.md.
#ifndef BM_TRANCHES
#define BM_TRANCHES 0xBFF
#endif
#define PLANTAGES ((BM_TRANCHES & 1024) != 0)

#define DVSR    REG32(0xFFFFFF00)
#define DVDNT   REG32(0xFFFFFF04)
#define DVCR    REG32(0xFFFFFF08)
#define DVDNTH  REG32(0xFFFFFF10)
#define DVDNTL  REG32(0xFFFFFF14)
#define IPRA    REG16(0xFFFFFEE2)

static u32 graine = 0x2468ACE1;
static u32 hasard(void) { graine ^= graine << 13; graine ^= graine >> 17; graine ^= graine << 5; return graine; }

// attendus : sémantique de Mednafen (DIVU_S32_S32, DIVU_S64_S32)
static void attendu32(u32 dvsr, u32 dvdnt, int ovfie, u32 *q, u32 *r, u32 *ovf) {
  *ovf = 0;
  if (!dvsr) {
    *ovf = 1;
    *r = (u32)((s32)dvdnt >> 29);
    *q = !ovfie ? 0x7FFFFFFFu + ((s32)dvdnt < 0) : (dvdnt << 3) | (((u32)((s32)~dvdnt >> 31)) & 7);
  } else if (dvsr == 0xFFFFFFFF && dvdnt == 0x80000000) {
    *q = 0x80000000; *r = 0;
  } else {
    *r = (u32)((s32)dvdnt % (s32)dvsr);
    *q = (u32)((s32)dvdnt / (s32)dvsr);
  }
}

static unsigned long long partiel64(unsigned long long dividend, u32 divisor) {
  int M, Q, x;
  Q = (int)(dividend >> 63);
  M = (int)(divisor >> 31);
  for (x = 0; x < 3; x++) {
    if (!(Q ^ M)) dividend -= (unsigned long long)divisor << 32;
    else dividend += (unsigned long long)divisor << 32;
    Q = (int)(dividend >> 63);
    dividend <<= 1;
    dividend |= (unsigned long long)(Q ^ 1 ^ M);
  }
  return dividend;
}

static void attendu64(u32 h, u32 l, u32 dvsr, int ovfie, u32 *q, u32 *r, u32 *ovf) {
  s32 divisor = (s32)dvsr;
  long long dividend = (long long)(((unsigned long long)h << 32) | l), quotient;
  *ovf = 0;
  if (!divisor || ((unsigned long long)dividend == (1ULL << 63) && dvsr == 0xFFFFFFFF)) goto depasse;
  quotient = dividend / divisor;
  if (quotient == 2147483648LL && divisor < 0 && (dividend % divisor) == 0) goto normal;
  if (quotient < -2147483647LL || quotient > 2147483647LL) {
    unsigned long long t;
  depasse:
    *ovf = 1;
    t = partiel64((unsigned long long)dividend, dvsr);
    *r = (u32)(t >> 32);
    *q = ovfie ? (u32)t : 0x7FFFFFFFu + ((s32)((u32)(dividend >> 32) ^ dvsr) < 0);
    return;
  }
normal:
  *r = (u32)(dividend % divisor);
  *q = (u32)quotient;
}

static void divu(void) {
  static const u32 bords[][2] = {
    {7, 100}, {0xFFFFFFF9u, 100}, {7, 0xFFFFFF9Cu}, {3, 0x7FFFFFFF}, {0xFFFFFFFF, 0x80000000}, {1, 0x80000000},
    {0, 1234}, {0, 0xFFFFF000u}, {0x10000, 0xFFFFFFFF},
  };
  u32 i, q, rr, o, ipra;
  ipra = IPRA;
  IPRA = (u16)(ipra & 0x0FFF);                               // DIVU sans priorité : jamais d'interruption
  bm_ref("SH7604 DIVU");
  for (i = 0; i < sizeof bords / sizeof bords[0] + 12; i++) {
    u32 d, n;
    int ovfie = (int)(i & 1);
    if (i < sizeof bords / sizeof bords[0]) { d = bords[i][0]; n = bords[i][1]; }
    else { d = hasard() >> (hasard() & 31); n = hasard(); }
    if (d == 0xFFFFFFFF && n == 0x80000000 && !PLANTAGES) continue;
    DVCR = (u32)(ovfie << 1);
    DVSR = d; DVDNT = n;
    attendu32(d, n, ovfie, &q, &rr, &o);
    bm_verifie("DIVU 32 QUOTIENT", q, DVDNTL);
    bm_verifie("DIVU 32 RESTE", rr, DVDNTH);
    bm_verifie("DIVU 32 OVF", o, DVCR & 1);
  }
  for (i = 0; i < 14; i++) {
    u32 h, l, d;
    int ovfie = (int)(i & 1);
    if (i == 0) { h = 0; l = 1000; d = 7; }
    else if (i == 1) { h = 0xFFFFFFFF; l = 0xFFFFFC18u; d = 7; }        // -1000 / 7
    else if (i == 2) { h = 1; l = 0; d = 2; }                            // dépassement : quotient 2^31
    else if (i == 3) { if (!PLANTAGES) continue; h = 0x80000000; l = 0; d = 0xFFFFFFFF; }
    else if (i == 4) { h = 5; l = 6; d = 0; }
    else if (i == 5) { h = 0xFFFFFFFF; l = 0x80000000; d = 0xFFFFFFFF; } // -2^31 / -1 = 2^31 : dépassement
    else { h = hasard() >> (hasard() & 31); if (hasard() & 1) h = ~h; l = hasard(); d = hasard() | 0x10000; }
    DVCR = (u32)(ovfie << 1);
    DVSR = d; DVDNTH = h; DVDNTL = l;
    attendu64(h, l, d, ovfie, &q, &rr, &o);
    bm_verifie("DIVU 64 QUOTIENT", q, DVDNTL);
    bm_verifie("DIVU 64 RESTE", rr, DVDNTH);
    bm_verifie("DIVU 64 OVF", o, DVCR & 1);
  }
  DVCR = 0;
  IPRA = (u16)ipra;
}

// DMAC, voie 0 : copie mémoire à mémoire de 64 mots longs, adresses croissantes, sans déclenchement externe
#define SAR0  REG32(0xFFFFFF80)
#define DAR0  REG32(0xFFFFFF84)
#define TCR0  REG32(0xFFFFFF88)
#define CHCR0 REG32(0xFFFFFF8C)
#define DRCR0 REG8(0xFFFFFE71)
#define DMAOR REG32(0xFFFFFFB0)
static void dmac(void) {
  volatile u32 *src = (volatile u32 *)0x26070000, *dst = (volatile u32 *)0x26071000;   // zone sans cache
  u32 i, ok = 0;
  bm_ref("SH7604 DMAC");
  for (i = 0; i < 64; i++) { src[i] = 0x11000000u + i * 0x01010101u; dst[i] = 0; }
  DMAOR = 0;
  CHCR0 = 0;
  SAR0 = (u32)src; DAR0 = (u32)dst; TCR0 = 64;
  DRCR0 = 0;
  // CHCR : DM = 01 (destination croissante), SM = 01 (source croissante), TS = 10 (mot long), AR = 1
  // (auto-requête), DE = 1
  CHCR0 = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000; i++) if (CHCR0 & 2) break;
  for (i = 0; i < 64; i++) ok += dst[i] == 0x11000000u + i * 0x01010101u;
  bm_verifie("DMAC MOTS COPIES", 64, ok);
  bm_verifie("DMAC TE", 2, CHCR0 & 2);
  bm_verifie("DMAC TCR A ZERO", 0, TCR0 & 0xFFFFFF);
  bm_verifie("DMAC SAR APRES", (u32)src + 256, SAR0);
  bm_verifie("DMAC DAR APRES", (u32)dst + 256, DAR0);
  CHCR0 = 0;
  DMAOR = 0;
  // durée : 256 mots longs RAM haute -> RAM haute, vol de cycle (CHCR 5A01), de l'écriture de CHCR à TE
  // vu par le processeur : 2898 cycles sur le SH7604 de MiSTer simulé (outils/temps-sh7604/scu, prog_dma.S,
  // essai 55), soit 11,3 cycles par unité (lecture puis écriture). Kronos doublait la tranche du DMAC en
  // adressage double et allait deux fois trop vite. Mesure au FRT (φ/8), tolérance 3 %.
  {
    u16 f0, f1;
    u32 cyc;
    REG8(0xFFFFFE16) = 0;
    SAR0 = 0x26040000; DAR0 = 0x26050000; TCR0 = 256;
    DMAOR = 1;
    f0 = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
    CHCR0 = 0x5A01;
    for (i = 0; i < 1000000; i++) if (CHCR0 & 2) break;
    f1 = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
    cyc = bm_tics_vers_reels((u16)(f1 - f0)) * 8;
    bm_verifie("DMAC DUREE 256 LONGS (CYCLES)", 2898, (cyc + 87 >= 2898 && cyc <= 2898 + 87) ? 2898 : cyc);
    CHCR0 = 0;
    DMAOR = 0;
  }
}

// DMAC sur demande d'un périphérique interne : voie 1 vers le registre d'émission de la SCI (TDR), à la
// demande TXI (DRCR1 : RS = 10), octet par octet, source croissante, destination fixe ; SCI en asynchrone,
// émetteur en marche, TIE = 1 (manuel SH7604, chapitres DMAC et SCI)
#define SAR1  REG32(0xFFFFFF90)
#define DAR1  REG32(0xFFFFFF94)
#define TCR1  REG32(0xFFFFFF98)
#define CHCR1 REG32(0xFFFFFF9C)
#define DRCR1 REG8(0xFFFFFE72)
static void dmac_sci(void) {
  volatile u8 *src = (volatile u8 *)0x26072000;
  u32 i;
  bm_ref("SH7604 DMAC SCI");
  for (i = 0; i < 8; i++) src[i] = (u8)(0x41 + i);
  DMAOR = 0; CHCR1 = 0;
  REG8(0xFFFFFE02) = 0;                          // SCR
  REG8(0xFFFFFE00) = 0;                          // SMR : asynchrone, 8 bits, φ/4
  REG8(0xFFFFFE01) = 0;                          // BRR : le plus rapide
  SAR1 = (u32)src; DAR1 = 0xFFFFFE03; TCR1 = 8;
  DRCR1 = 2;                                     // TXI
  CHCR1 = (1u << 12) | 1u;                       // DM = 00, SM = 01, TS = 00 (octet), AR = 0, DE = 1
  DMAOR = 1;
  REG8(0xFFFFFE02) = 0xA0;                       // SCR : TIE, TE
  for (i = 0; i < 2000000; i++) if (CHCR1 & 2) break;
  bm_verifie("DMAC SCI TE", 2, CHCR1 & 2);
  bm_verifie("DMAC SCI TCR A ZERO", 0, TCR1 & 0xFFFFFF);
  bm_verifie("DMAC SCI SAR APRES", (u32)src + 8, SAR1);
  bm_verifie("DMAC SCI DAR FIXE", 0xFFFFFE03, DAR1);
  REG8(0xFFFFFE02) = 0;
  CHCR1 = 0; DMAOR = 0; DRCR1 = 0;
}

// FRT : OCFA (FTCSR bit 3) passe à 1 quand FRC atteint OCRA
#define FTCSR REG8(0xFFFFFE11)
#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)
#define OCR_H REG8(0xFFFFFE14)
#define OCR_L REG8(0xFFFFFE15)
#define TCR_  REG8(0xFFFFFE16)
#define TOCR  REG8(0xFFFFFE17)
static void frt(void) {
  u16 f, cible, t;
  u32 i;
  bm_ref("SH7604 FRT");
  TCR_ = 0;                                     // φ/8
  TOCR = (u8)(TOCR & ~0x10);                    // OCRA choisi
  FTCSR = (u8)(FTCSR & ~0x08);
  f = (u16)((FRC_H << 8) | FRC_L);
  cible = (u16)(f + 2000);
  OCR_H = (u8)(cible >> 8); OCR_L = (u8)cible;
  bm_verifie("FRT OCFA PAS ENCORE", 0, (u32)(FTCSR & 0x08));
  for (i = 0; i < 1000000; i++) if (FTCSR & 0x08) break;
  t = (u16)((FRC_H << 8) | FRC_L);
  bm_verifie("FRT OCFA A LA COMPARAISON", 0x08, (u32)(FTCSR & 0x08));
  // FRC lu juste après la montée : entre la cible et la cible + 200 tics
  bm_verifie("FRT FRC A LA MONTEE", 1, (u32)((u16)(t - cible) < 200));
  FTCSR = (u8)(FTCSR & ~0x08);
  bm_verifie("FRT OCFA EFFACE", 0, (u32)(FTCSR & 0x08));
}

// WDT en minuterie d'intervalle : écriture par mot (A5H, valeur) en FFFFFE80H (WTCSR) et (5AH, valeur)
// pour WTCNT ; OVF (bit 7 de WTCSR) monte au passage de FFH à 00H. Horloge φ / 2^k (CKS : 2, 64, 128,
// 256, 512, 1024, 4096, 8192). Durée attendue : (256 - départ) x diviseur / φ.
static void wdt(void) {
  static const u16 div[8] = {2, 64, 128, 256, 512, 1024, 4096, 8192};
  static const u8 cks[3] = {5, 6, 7};
  u32 k;
  bm_ref("SH7604 WDT");
  TCR_ = 0;
  for (k = 0; k < 3; k++) {
    u32 t = 0, attendu, mesure, marge;
    u16 av, tt;
    u8 depart = 0xC0;
    REG16(0xFFFFFE80) = 0xA500;                               // arrêt, mode intervalle
    (void)REG8(0xFFFFFE80);
    // TME = 1, WT/IT = 0, OVF effacé ; WTCNT ne s'écrit que compteur en marche (MiSTer, Mednafen)
    REG16(0xFFFFFE80) = (u16)(0xA500 | 0x20 | cks[k]);
    REG16(0xFFFFFE80) = 0x5A00 | depart;
    av = (u16)((FRC_H << 8) | FRC_L);
    while (!(REG8(0xFFFFFE80) & 0x80)) { tt = (u16)((FRC_H << 8) | FRC_L); t += (u16)(tt - av); av = tt; if (t > 50000000u) break; }
    // en tics du FRT (φ / 8)
    attendu = (256u - depart) * div[cks[k]] / 8u;
    mesure = bm_tics_vers_reels(t);
    marge = attendu / 10 + 20;
    bm_verifie(k == 0 ? "WDT OVF CKS 5" : k == 1 ? "WDT OVF CKS 6" : "WDT OVF CKS 7", attendu,
               (mesure + marge >= attendu && mesure <= attendu + marge) ? attendu : mesure);
    REG16(0xFFFFFE80) = 0xA500;
  }
}

// INTC : deux sources internes, le diviseur (dépassement, OVFIE ; vecteur dans VCRDIV, niveau dans IPRA
// bits 15-12) et le FRT (comparaison A, OCIAE ; vecteur FOCV dans VCRC, niveau dans IPRB bits 11-8).
// Les gestionnaires notent leur passage et l'ordre ; le masque du SR (I3-I0) doit les retenir.
#define VCRC  REG16(0xFFFFFE66)
#define IPRB  REG16(0xFFFFFE60)
#define TIER  REG8(0xFFFFFE10)
#define VCRDIV REG32(0xFFFFFF0C)
static volatile u32 it_ordre, it_divu, it_frt;
static void __attribute__((interrupt_handler)) gest_divu(void) { it_divu = ++it_ordre; DVCR = DVCR & ~1u; }
static void __attribute__((interrupt_handler)) gest_frt(void) { it_frt = ++it_ordre; FTCSR = (u8)(FTCSR & ~0x08); }
static u32 lit_vbr(void) { u32 v; __asm__ volatile("stc vbr,%0" : "=r"(v)); return v; }
static u32 lit_sr(void) { u32 v; __asm__ volatile("stc sr,%0" : "=r"(v)); return v; }
static void ecrit_sr(u32 v) { __asm__ volatile("ldc %0,sr" : : "r"(v)); }
static void intc(void) {
  volatile u32 *vbr = (volatile u32 *)lit_vbr();
  u32 anc_d = vbr[0x60], anc_f = vbr[0x61], sr = lit_sr(), ipra = IPRA, iprb = IPRB, vcrc = VCRC, vcrdiv = VCRDIV, i;
  u16 f;
  bm_ref("SH7604 INTC");
  vbr[0x60] = (u32)gest_divu; vbr[0x61] = (u32)gest_frt;
  VCRDIV = 0x60; VCRC = (u16)((vcrc & 0x7F00) | 0x61);
  IPRA = (u16)((ipra & 0x0FFF) | (10u << 12));                  // diviseur : niveau 10
  IPRB = (u16)((iprb & ~0x0F00) | (6u << 8));                    // FRT : niveau 6
  // 1. masque à 15 : le dépassement du diviseur reste en attente
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  it_ordre = it_divu = it_frt = 0;
  DVCR = 2; DVSR = 0; DVDNT = 5;
  for (i = 0; i < 1000; i++) {}
  bm_verifie("INTC MASQUE 15 RETIENT", 0, it_divu);
  // 2. masque à 9 (sous 10) : il part, par le vecteur de VCRDIV
  ecrit_sr((sr & ~0xF0u) | 0x90u);
  for (i = 0; i < 1000 && !it_divu; i++) {}
  bm_verifie("INTC DIVU NIVEAU 10 SOUS 9", 1, it_divu);
  // 3. masque à 10 : pas de départ (niveau égal au masque)
  ecrit_sr((sr & ~0xF0u) | 0xA0u);
  it_divu = 0;
  DVCR = 2; DVSR = 0; DVDNT = 5;
  for (i = 0; i < 1000; i++) {}
  bm_verifie("INTC NIVEAU EGAL AU MASQUE", 0, it_divu);
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  DVCR = 0;
  // 4. les deux en attente sous un masque à 15, puis masque à 0 : le niveau 10 (diviseur) passe avant le 6 (FRT)
  it_ordre = it_divu = it_frt = 0;
  TCR_ = 0;
  FTCSR = (u8)(FTCSR & ~0x08);
  f = (u16)((FRC_H << 8) | FRC_L);
  f = (u16)(f + 50);
  OCR_H = (u8)(f >> 8); OCR_L = (u8)f;
  TIER = (u8)(TIER | 0x08);
  for (i = 0; i < 100000 && !(FTCSR & 0x08); i++) {}
  DVCR = 2; DVSR = 0; DVDNT = 5;
  ecrit_sr(sr & ~0xF0u);
  for (i = 0; i < 1000 && !(it_divu && it_frt); i++) {}
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  bm_verifie("INTC PRIORITE DIVU D'ABORD", 1, it_divu);
  bm_verifie("INTC PRIORITE FRT ENSUITE", 2, it_frt);
  TIER = (u8)(TIER & ~0x08);
  DVCR = 0;
  // remise en état
  IPRA = (u16)ipra; IPRB = (u16)iprb; VCRC = (u16)vcrc; VCRDIV = vcrdiv;
  vbr[0x60] = anc_d; vbr[0x61] = anc_f;
  ecrit_sr(sr);
}

void tests_sh2(void) {
  bm_section("SH7604 PERIPHERIQUES");
  frt();
  dmac();
  dmac_sci();
  divu();
  wdt();
  intc();
  tests_sh2_suite();
  tests_esclave();
}
