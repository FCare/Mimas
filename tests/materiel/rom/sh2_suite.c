// Périphériques du SH7604 restants (manuel matériel du SH7604) : FRT (comparaison B, remise à zéro sur la
// comparaison A, débordement), WDT en mode chien de garde sans remise à zéro, SCI (valeurs de départ, émission),
// DMAC (tailles octet et 16 octets, adresses décroissantes ou fixes, interruption de fin), UBC (points d'arrêt
// sur accès aux données et sur lecture d'instruction : drapeaux de BRCR). Attendus du manuel.
#include "banc.h"

#define TIER   REG8(0xFFFFFE10)
#define FTCSR  REG8(0xFFFFFE11)
#define FRC_H  REG8(0xFFFFFE12)
#define FRC_L  REG8(0xFFFFFE13)
#define OCR_H  REG8(0xFFFFFE14)
#define OCR_L  REG8(0xFFFFFE15)
#define TCR_   REG8(0xFFFFFE16)
#define TOCR   REG8(0xFFFFFE17)

static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }
static void frc_pose(u16 v) { FRC_H = (u8)(v >> 8); FRC_L = (u8)v; }
static void ocr_pose(int b, u16 v) {
  TOCR = (u8)((TOCR & ~0x10) | (b ? 0x10 : 0));        // OCRS : 0 OCRA, 1 OCRB
  OCR_H = (u8)(v >> 8); OCR_L = (u8)v;
}

static void frt(void) {
  u32 i;
  bm_ref("SH7604 11");
  TCR_ = 0;                                              // φ/8
  // comparaison B : OCFB (bit 2) monte quand FRC atteint OCRB
  FTCSR = 0;
  frc_pose(0);
  ocr_pose(1, 300);
  for (i = 0; i < 1000000 && !(FTCSR & 0x04); i++) {}
  bm_verifie("FRT OCFB", 0x04, FTCSR & 0x04);
  // CCLRA (bit 0) : FRC remis à 0 à l'égalité avec OCRA
  ocr_pose(1, 0xFFFF);
  ocr_pose(0, 400);
  FTCSR = 0x01;
  frc_pose(0);
  for (i = 0; i < 1000000 && !(FTCSR & 0x08); i++) {}
  bm_verifie("FRT CCLRA : OCFA", 0x08, FTCSR & 0x08);
  bm_verifie("FRT CCLRA : FRC REPART DE 0", 1, (u32)(frc() < 400));
  FTCSR = 0;
  ocr_pose(0, 0xFFFF);
  // débordement : OVF (bit 1) quand FRC passe de FFFFH à 0
  frc_pose(0xFF00);
  for (i = 0; i < 1000000 && !(FTCSR & 0x02); i++) {}
  bm_verifie("FRT OVF", 0x02, FTCSR & 0x02);
  FTCSR = 0;
  TIER = 0x01;
}

// WDT en mode chien de garde (WT/IT = 1) avec RSTE = 0 : le débordement met WOVF (RSTCSR bit 7) à 1 sans
// remise à zéro (manuel, 12.3.1). Écritures : WTCSR et WTCNT par mot A5xxH / 5Axx en FE80H, RSTCSR par
// A500H (efface WOVF) ou 5Axx (RSTE, RSTS) en FE82H.
static void wdt_chien(void) {
  u32 i;
  bm_ref("SH7604 12");
  REG16(0xFFFFFE82) = 0xA500;                            // WOVF à 0
  REG16(0xFFFFFE82) = 0x5A00;                            // RSTE = 0 : pas de remise à zéro
  REG16(0xFFFFFE80) = 0x5A00;                            // WTCNT = 0
  REG16(0xFFFFFE80) = 0xA560;                            // WT/IT = 1, TME = 1, φ/2
  for (i = 0; i < 1000000 && !(REG8(0xFFFFFE83) & 0x80); i++) {}
  bm_verifie("WDT CHIEN DE GARDE : WOVF", 0x80, REG8(0xFFFFFE83) & 0x80);
  REG16(0xFFFFFE80) = 0xA500;                            // arrêt
  REG16(0xFFFFFE82) = 0xA500;
  bm_verifie("WDT WOVF EFFACE", 0, REG8(0xFFFFFE83) & 0x80);
}

// SCI : registres après la remise à zéro (manuel, 13.2 : SMR 0, BRR FFH, SCR 0, TDR FFH, SSR 84H, RDR 0) puis
// émission d'un octet : TDRE retombe à l'écriture (on l'efface), remonte quand l'octet part
#define SMR REG8(0xFFFFFE00)
#define BRR REG8(0xFFFFFE01)
#define SCR REG8(0xFFFFFE02)
#define TDR REG8(0xFFFFFE03)
#define SSR REG8(0xFFFFFE04)
static void sci(void) {
  u32 i;
  bm_ref("SH7604 13");
  bm_releve("SCI SMR AU DEPART", SMR);
  bm_releve("SCI BRR AU DEPART", BRR);
  SCR = 0;
  SMR = 0; BRR = 0;
  SCR = 0x20;                                            // TE
  for (i = 0; i < 1000 && !(SSR & 0x80); i++) {}
  bm_verifie("SCI TDRE AVANT EMISSION", 0x80, SSR & 0x80);
  TDR = 0x55;
  SSR = (u8)(SSR & ~0x80);                               // TDRE effacé après l'écriture de TDR
  bm_verifie("SCI TDRE EFFACE", 0, SSR & 0x80);
  for (i = 0; i < 1000000 && !(SSR & 0x80); i++) {}
  bm_verifie("SCI TDRE APRES EMISSION", 0x80, SSR & 0x80);
  for (i = 0; i < 1000000 && !(SSR & 0x04); i++) {}
  bm_verifie("SCI TEND", 0x04, SSR & 0x04);
  SCR = 0;
}

// DMAC voie 0 : octets avec destination décroissante, puis unités de 16 octets ; source fixe ; drapeau TE
#define SAR0  REG32(0xFFFFFF80)
#define DAR0  REG32(0xFFFFFF84)
#define TCR0  REG32(0xFFFFFF88)
#define CHCR0 REG32(0xFFFFFF8C)
#define DMAOR REG32(0xFFFFFFB0)
#define DRCR0 REG8(0xFFFFFE71)
static void dmac(void) {
  volatile u8 *s8 = (volatile u8 *)0x26073000, *d8 = (volatile u8 *)0x26073100;
  volatile u32 *s32 = (volatile u32 *)0x26073200, *d32 = (volatile u32 *)0x26073400;
  u32 i, ok;
  bm_ref("SH7604 9");
  for (i = 0; i < 16; i++) { s8[i] = (u8)(0x30 + i); d8[i] = 0; }
  DMAOR = 0; CHCR0 = 0; DRCR0 = 0;
  // octets : source croissante (SM = 01), destination décroissante (DM = 10), TS = 00
  SAR0 = (u32)s8; DAR0 = (u32)(d8 + 15); TCR0 = 16;
  CHCR0 = (2u << 14) | (1u << 12) | (0u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000; i++) if (CHCR0 & 2) break;
  for (ok = 0, i = 0; i < 16; i++) ok += d8[15 - i] == (u8)(0x30 + i);
  bm_verifie("DMAC OCTETS DESTINATION DECROISSANTE", 16, ok);
  CHCR0 = 0; DMAOR = 0;
  // 16 octets par unité (TS = 11) : TCR compte des mots longs (manuel, 9.2.3), 32 mots = 8 unités
  for (i = 0; i < 32; i++) { s32[i] = 0x7E000000u + i; d32[i] = 0; }
  SAR0 = (u32)s32; DAR0 = (u32)d32; TCR0 = 32;
  CHCR0 = (1u << 14) | (1u << 12) | (3u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000; i++) if (CHCR0 & 2) break;
  for (ok = 0, i = 0; i < 32; i++) ok += d32[i] == 0x7E000000u + i;
  bm_verifie("DMAC UNITES DE 16 OCTETS", 32, ok);
  bm_verifie("DMAC 16 OCTETS : SAR APRES", (u32)s32 + 128, SAR0);
  CHCR0 = 0; DMAOR = 0;
  // source fixe (SM = 00) : la même valeur partout
  s32[0] = 0x0BADCAFEu;
  for (i = 0; i < 8; i++) d32[i] = 0;
  SAR0 = (u32)s32; DAR0 = (u32)d32; TCR0 = 8;
  CHCR0 = (1u << 14) | (0u << 12) | (2u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000; i++) if (CHCR0 & 2) break;
  for (ok = 0, i = 0; i < 8; i++) ok += d32[i] == 0x0BADCAFEu;
  bm_verifie("DMAC SOURCE FIXE", 8, ok);
  CHCR0 = 0; DMAOR = 0;
}

// UBC : canal A sur l'accès aux données d'une variable, canal B sur la lecture de la première instruction
// d'une fonction ; drapeaux CMFCA (bit 15) et CMFCB (bit 7) de BRCR (manuel, 6.2.9). Interruptions masquées
// (niveau 15 du SR) : seuls les drapeaux montent.
#define BARA  REG32(0xFFFFFF40)
#define BAMRA REG32(0xFFFFFF44)
#define BBRA  REG16(0xFFFFFF48)
#define BARB  REG32(0xFFFFFF60)
#define BAMRB REG32(0xFFFFFF64)
#define BBRB  REG16(0xFFFFFF68)
#define BDRB  REG32(0xFFFFFF70)
#define BDMRB REG32(0xFFFFFF74)
#define BRCR  REG16(0xFFFFFF78)
static volatile u32 cible_ubc;
static u32 __attribute__((noinline)) fonction_ubc(u32 x) { return x * 3u + 1u; }
static void ubc(void) {
  u32 v;
  bm_ref("SH7604 6");
  BBRA = 0; BBRB = 0; BRCR = 0;
  BARA = (u32)&cible_ubc; BAMRA = 0;
  BBRA = (u16)((1u << 6) | (2u << 4) | (3u << 2));      // CPU, données, lecture ou écriture, toute taille
  v = cible_ubc;
  (void)v;
  bm_verifie("UBC CANAL A : DONNEE", 0x8000, BRCR & 0x8000);
  BBRA = 0; BRCR = 0;
  bm_verifie("UBC DRAPEAU EFFACE", 0, BRCR & 0x8080);
  BARB = (u32)fonction_ubc; BAMRB = 0; BDRB = 0; BDMRB = 0;
  BBRB = (u16)((1u << 6) | (1u << 4) | (1u << 2));      // CPU, instruction, lecture
  v = fonction_ubc(5);
  bm_verifie("UBC CANAL B : INSTRUCTION", 0x0080, BRCR & 0x0080);
  BBRB = 0; BRCR = 0;
  bm_verifie("UBC FONCTION TOUJOURS JUSTE", 16, v);
}

void tests_sh2_suite(void) {
  bm_section("SH7604 SUITE");
  frt();
  wdt_chien();
  dmac();
  // UBC et SCI : hors du banc (Francois, 7 décembre : sans intérêt pour la Saturn) ; fonctions gardées
  (void)sci; (void)ubc;
}
