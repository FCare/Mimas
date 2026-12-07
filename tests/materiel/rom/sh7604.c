// SH7604 vu de la machine entière, ce que rom/sh2.c et rom/sh2_suite.c ne couvrent pas (manuel matériel
// du SH7604) :
//   4    exceptions : instruction illégale générale (vecteur 4) et en créneau (6), erreur d'adresse du
//        processeur (9) et du DMAC (10), TRAPA ; PC et SR empilés (table 4.11)
//   5    INTC : VCRWDT (minuterie d'intervalle du WDT), VCRDMA0 et VCRDMA1 (fin de transfert), ICR
//   7    BSC : écriture protégée par la clé A55AH, compteur de rafraîchissement (RTCNT, RTCOR, CMF)
//   9    DMAC : tailles mot et mot long, priorité fixe ou tournante, interruption de fin, erreur d'adresse
//   14   veille : SLEEP réveillé par une interruption, arrêt de module (MSTP1 : FRT remis à zéro),
//        mode d'attente profonde (SBY) réveillé par la NMI (SMPC NMIREQ) avec le FRT remis à zéro
// Attendus du manuel. Le WDT en remise à zéro (RSTE) n'est pas joué : il relancerait la console.
#include "banc.h"

#define TIER   REG8(0xFFFFFE10)
#define FTCSR  REG8(0xFFFFFE11)
#define FRC_H  REG8(0xFFFFFE12)
#define FRC_L  REG8(0xFFFFFE13)
#define OCR_H  REG8(0xFFFFFE14)
#define OCR_L  REG8(0xFFFFFE15)
#define TCR_   REG8(0xFFFFFE16)
#define TOCR   REG8(0xFFFFFE17)
#define SBYCR  REG8(0xFFFFFE91)
#define IPRB   REG16(0xFFFFFE60)
#define VCRC   REG16(0xFFFFFE66)
#define ICR    REG16(0xFFFFFEE0)
#define IPRA   REG16(0xFFFFFEE2)
#define VCRWDT REG16(0xFFFFFEE4)
#define SAR(c)  REG32(0xFFFFFF80 + (c) * 0x10)
#define DAR(c)  REG32(0xFFFFFF84 + (c) * 0x10)
#define TCRD(c) REG32(0xFFFFFF88 + (c) * 0x10)
#define CHCR(c) REG32(0xFFFFFF8C + (c) * 0x10)
#define VCRDMA(c) REG32(0xFFFFFFA0 + (c) * 8)
#define DRCR(c) REG8(0xFFFFFE71 + (c))
#define DMAOR  REG32(0xFFFFFFB0)
#define BCR1   REG32(0xFFFFFFE0)
#define BCR2   REG32(0xFFFFFFE4)
#define WCR    REG32(0xFFFFFFE8)
#define MCR    REG32(0xFFFFFFEC)
#define RTCSR  REG32(0xFFFFFFF0)
#define RTCNT  REG32(0xFFFFFFF4)
#define RTCOR  REG32(0xFFFFFFF8)
#define SMPC(r) REG8(0x20100000 + (r))

static u32 lit_vbr(void) { u32 v; __asm__ volatile("stc vbr,%0" : "=r"(v)); return v; }
static u32 lit_sr(void) { u32 v; __asm__ volatile("stc sr,%0" : "=r"(v)); return v; }
static void ecrit_sr(u32 v) { __asm__ volatile("ldc %0,sr" : : "r"(v)); }
static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }
static void frc_pose(u16 v) { FRC_H = (u8)(v >> 8); FRC_L = (u8)v; }
static void ocr_pose(int b, u16 v) { TOCR = (u8)((TOCR & ~0x10) | (b ? 0x10 : 0)); OCR_H = (u8)(v >> 8); OCR_L = (u8)v; }
// TE (bit 1 de CHCR) ne s'efface qu'en écrivant 0 après l'avoir lu à 1 (manuel 9.2.4)
static void chcr_zero(int c) { (void)CHCR(c); CHCR(c) = 0; }
static u16 ocr_lit(int b) { u16 h; TOCR = (u8)((TOCR & ~0x10) | (b ? 0x10 : 0)); h = OCR_H; return (u16)((h << 8) | OCR_L); }

// ---- Exceptions ----------------------------------------------------------------------------------------
// essai(f) appelle f ; une exception passe par un petit relais (numéro de vecteur dans r0) puis par
// exc_commun, qui note PC et SR empilés et le vecteur, puis reprend après l'appel avec la pile d'avant.
volatile u32 exc_vec, exc_pc, exc_sr, reprise_sp, reprise_pc;
u32 essai(void (*f)(void));
void exc_v4(void); void exc_v6(void); void exc_v9(void); void exc_v10(void); void exc_v33(void);
void f_illegal(void); void f_illegal_fin(void);
void f_creneau(void); void f_creneau_cible(void);
void f_creneau_saut(void); void f_creneau_saut_cible(void);
void f_impair(void); void f_impair_suite(void);
void f_trapa(void); void f_trapa_suite(void);
__asm__(
  "        .text\n"
  "        .align 2\n"
  "_exc_v4:  mov #4,r0\n        bra _exc_commun\n        nop\n"
  "_exc_v6:  mov #6,r0\n        bra _exc_commun\n        nop\n"
  "_exc_v9:  mov #9,r0\n        bra _exc_commun\n        nop\n"
  "_exc_v10: mov #10,r0\n        bra _exc_commun\n        nop\n"
  "_exc_v33: mov #33,r0\n        bra _exc_commun\n        nop\n"
  "_exc_commun:\n"
  "        mov.l @r15+,r1\n"            // PC empilé
  "        mov.l @r15+,r2\n"            // SR empilé
  "        mov.l 1f,r3\n        mov.l r1,@r3\n"
  "        mov.l 2f,r3\n        mov.l r2,@r3\n"
  "        mov.l 3f,r3\n        mov.l r0,@r3\n"
  "        mov.l 4f,r3\n        mov.l @r3,r15\n"
  "        mov.l 5f,r3\n        mov.l @r3,r3\n"
  "        jmp @r3\n        nop\n"
  "        .align 2\n"
  "1:      .long _exc_pc\n"
  "2:      .long _exc_sr\n"
  "3:      .long _exc_vec\n"
  "4:      .long _reprise_sp\n"
  "5:      .long _reprise_pc\n"
  // u32 essai(void (*f)(void)) : rend exc_vec (0 sans exception)
  "        .global _essai\n"
  "_essai:\n"
  "        sts.l pr,@-r15\n"
  "        mov.l r14,@-r15\n        mov.l r13,@-r15\n        mov.l r12,@-r15\n        mov.l r11,@-r15\n"
  "        mov.l r10,@-r15\n        mov.l r9,@-r15\n        mov.l r8,@-r15\n"
  "        mov #0,r0\n        mov.l 6f,r1\n        mov.l r0,@r1\n"
  "        mov.l 7f,r1\n        mov.l r15,@r1\n"
  "        mova 9f,r0\n        mov.l 8f,r1\n        mov.l r0,@r1\n"
  "        jsr @r4\n        nop\n"
  "        .align 2\n"
  "9:      mov.l 6f,r1\n        mov.l @r1,r0\n"
  "        mov.l @r15+,r8\n        mov.l @r15+,r9\n        mov.l @r15+,r10\n        mov.l @r15+,r11\n"
  "        mov.l @r15+,r12\n        mov.l @r15+,r13\n        mov.l @r15+,r14\n"
  "        lds.l @r15+,pr\n"
  "        rts\n        nop\n"
  "        .align 2\n"
  "6:      .long _exc_vec\n"
  "7:      .long _reprise_sp\n"
  "8:      .long _reprise_pc\n"
  // instruction illégale générale : PC empilé = son adresse
  "        .align 2\n"
  "_f_illegal:\n"
  "        nop\n"
  "_f_illegal_fin:\n"
  "        .word 0xFFFD\n"
  "        rts\n        nop\n"
  // code indéfini en créneau : PC empilé = destination du branchement
  "_f_creneau:\n"
  "        bra _f_creneau_cible\n"
  "        .word 0xFFFD\n"
  "        nop\n"
  "_f_creneau_cible:\n"
  "        rts\n        nop\n"
  // branchement en créneau (réécrit PC) : même exception
  "_f_creneau_saut:\n"
  "        bra _f_creneau_saut_cible\n"
  "        bra _f_creneau_saut_cible\n"
  "        nop\n"
  "_f_creneau_saut_cible:\n"
  "        rts\n        nop\n"
  // lecture de mot à une adresse impaire : PC empilé = instruction suivante
  "        .align 2\n"
  "_f_impair:\n"
  "        mov.l 10f,r1\n"
  "        mov.w @r1,r0\n"
  "_f_impair_suite:\n"
  "        rts\n        nop\n"
  "        .align 2\n"
  "10:     .long 0x06002001\n"
  // TRAPA #33 : PC empilé = instruction suivante
  "_f_trapa:\n"
  "        trapa #33\n"
  "_f_trapa_suite:\n"
  "        rts\n        nop\n"
);

static void f_dma_ae(void) {
  volatile u32 *s = (volatile u32 *)0x26074000, *d = (volatile u32 *)0x26074100;
  u32 i;
  DMAOR = 0; chcr_zero(0);
  SAR(0) = (u32)s + 2; DAR(0) = (u32)d; TCRD(0) = 4;
  CHCR(0) = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 10000; i++) __asm__ volatile("nop");
}
static void exceptions(void) {
  volatile u32 *vbr = (volatile u32 *)lit_vbr();
  u32 anc[5] = {vbr[4], vbr[6], vbr[9], vbr[10], vbr[33]}, sr = lit_sr(), v;
  bm_ref("SH7604 4");
  vbr[4] = (u32)exc_v4; vbr[6] = (u32)exc_v6; vbr[9] = (u32)exc_v9; vbr[10] = (u32)exc_v10; vbr[33] = (u32)exc_v33;
  v = essai(f_illegal);
  bm_verifie("EXC ILLEGALE : VECTEUR 4", 4, v);
  bm_verifie("EXC ILLEGALE : PC = ELLE", 1, (u32)(v == 4 && exc_pc == (u32)f_illegal_fin));
  bm_verifie("EXC ILLEGALE : MASQUE EMPILE", sr & 0xF0, exc_sr & 0xF0);
  v = essai(f_creneau);
  bm_verifie("EXC CRENEAU : VECTEUR 6", 6, v);
  bm_verifie("EXC CRENEAU : PC = CIBLE", 1, (u32)(v == 6 && exc_pc == (u32)f_creneau_cible));
  v = essai(f_creneau_saut);
  bm_verifie("EXC SAUT EN CRENEAU : VECT 6", 6, v);
  bm_verifie("EXC SAUT EN CRENEAU : PC", 1, (u32)(v == 6 && exc_pc == (u32)f_creneau_saut_cible));
  v = essai(f_impair);
  bm_verifie("EXC ADRESSE CPU : VECTEUR 9", 9, v);
  bm_verifie("EXC ADRESSE CPU : PC SUIVANT", 1, (u32)(v == 9 && exc_pc == (u32)f_impair_suite));
  v = essai(f_trapa);
  bm_verifie("TRAPA 33 : VECTEUR", 33, v);
  bm_verifie("TRAPA 33 : PC SUIVANT", 1, (u32)(v == 33 && exc_pc == (u32)f_trapa_suite));
  // DMAC en mots longs depuis une adresse non alignée : erreur d'adresse du DMAC (vecteur 10), AE de
  // DMAOR (bit 2) à 1, transfert arrêté (manuel 9.3.7)
  v = essai(f_dma_ae);
  bm_verifie("EXC ADRESSE DMAC : VECTEUR 10", 10, v);
  bm_verifie("EXC ADRESSE DMAC : AE", 0x4, DMAOR & 0x4);
  chcr_zero(0); DMAOR = 0;
  vbr[4] = anc[0]; vbr[6] = anc[1]; vbr[9] = anc[2]; vbr[10] = anc[3]; vbr[33] = anc[4];
  ecrit_sr(sr);
}

// ---- INTC : WDT en minuterie d'intervalle, fin de DMA, ICR ---------------------------------------------
static volatile u32 it_wdt, it_dma0, it_dma1, it_ordre;
static void __attribute__((interrupt_handler)) gest_wdt(void) {
  it_wdt++;
  REG16(0xFFFFFE80) = (u16)(0xA500 | (REG8(0xFFFFFE80) & 0x7F & ~0x80));   // OVF à 0
}
static void __attribute__((interrupt_handler)) gest_dma0(void) { it_dma0 = ++it_ordre; CHCR(0) = CHCR(0) & ~7u; }
static void __attribute__((interrupt_handler)) gest_dma1(void) { it_dma1 = ++it_ordre; CHCR(1) = CHCR(1) & ~7u; }

static void intc(void) {
  volatile u32 *vbr = (volatile u32 *)lit_vbr();
  u32 anc[3] = {vbr[0x62], vbr[0x63], vbr[0x64]}, sr = lit_sr(), ipra = IPRA, vcrwdt = VCRWDT, icr = ICR, i, ok;
  u32 vd0 = VCRDMA(0), vd1 = VCRDMA(1);
  volatile u32 *s = (volatile u32 *)0x26074000, *d = (volatile u32 *)0x26074400;
  bm_ref("SH7604 5");
  vbr[0x62] = (u32)gest_wdt; vbr[0x63] = (u32)gest_dma0; vbr[0x64] = (u32)gest_dma1;
  // WDT en minuterie d'intervalle (WT/IT = 0) : ITI par le vecteur WITV de VCRWDT, niveau IPRA bits 7-4
  VCRWDT = (u16)((0x62u << 8) | (vcrwdt & 0x7F));
  IPRA = (u16)((ipra & ~0x0FF0u) | (5u << 4) | (7u << 8));     // WDT niveau 5, DMAC niveau 7
  bm_verifie("INTC VCRWDT RELU", 0x62, (VCRWDT >> 8) & 0x7F);
  it_wdt = 0;
  REG16(0xFFFFFE80) = 0x5A00;                                    // WTCNT = 0
  REG16(0xFFFFFE80) = 0xA520;                                    // WT/IT = 0, TME = 1, φ/2
  ecrit_sr((sr & ~0xF0u) | 0x40u);
  for (i = 0; i < 100000 && !it_wdt; i++) {}
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  REG16(0xFFFFFE80) = 0xA500;
  bm_verifie("INTC WDT INTERVALLE PAR VCRWDT", 1, (u32)(it_wdt != 0));
  // fin de DMA (IE de CHCR) par VCRDMA0 et VCRDMA1, niveau IPRA bits 11-8 ; priorité fixe (DMAOR PR = 0) :
  // la voie 0 passe d'abord, donc finit la première
  VCRDMA(0) = 0x63; VCRDMA(1) = 0x64;
  bm_verifie("INTC VCRDMA0 RELU", 0x63, VCRDMA(0) & 0x7F);
  for (i = 0; i < 64; i++) { s[i] = 0x5A000000u + i; d[i] = 0; d[64 + i] = 0; }
  DMAOR = 0; chcr_zero(0); chcr_zero(1); DRCR(0) = 0; DRCR(1) = 0;
  SAR(0) = (u32)s; DAR(0) = (u32)d; TCRD(0) = 64;
  SAR(1) = (u32)s; DAR(1) = (u32)(d + 64); TCRD(1) = 64;
  it_ordre = it_dma0 = it_dma1 = 0;
  ecrit_sr((sr & ~0xF0u) | 0x40u);
  CHCR(1) = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | (1u << 2) | 1u;   // IE
  CHCR(0) = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | (1u << 2) | 1u;
  DMAOR = 1;                                                     // PR = 0 : voie 0 prioritaire
  for (i = 0; i < 100000 && !(it_dma0 && it_dma1); i++) {}
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  for (ok = 0, i = 0; i < 128; i++) ok += d[i] == 0x5A000000u + (i & 63);
  bm_verifie("DMAC DEUX VOIES : DONNEES", 128, ok);
  bm_verifie("INTC FIN DMA VOIE 0 D'ABORD", 1, it_dma0);
  bm_verifie("INTC FIN DMA VOIE 1 ENSUITE", 2, it_dma1);
  chcr_zero(0); chcr_zero(1); DMAOR = 0;
  // priorité : la voie 0 copie s vers d, la voie 1 relit sans cesse d[63] (dernier mot écrit par la voie 0)
  // vers e. Priorité fixe : la voie 0 finit avant que la voie 1 ne commence, e ne contient que s[63] ;
  // priorité tournante (PR = 1) : les voies passent tour à tour unité par unité (manuel 9.3.4), d[63] n'est
  // écrit qu'au dernier tour, e ne contient presque que l'ancienne valeur.
  {
    u32 pr, n63;
    for (pr = 0; pr < 2; pr++) {
      for (i = 0; i < 64; i++) { d[i] = 0; d[64 + i] = 0; }
      SAR(0) = (u32)s; DAR(0) = (u32)d; TCRD(0) = 64;
      SAR(1) = (u32)(d + 63); DAR(1) = (u32)(d + 64); TCRD(1) = 64;
      CHCR(1) = (1u << 14) | (0u << 12) | (2u << 10) | (1u << 9) | 1u;
      CHCR(0) = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | 1u;
      DMAOR = pr ? 0x9 : 0x1;
      for (i = 0; i < 100000 && !((CHCR(0) & 2) && (CHCR(1) & 2)); i++) {}
      for (n63 = 0, i = 0; i < 64; i++) n63 += d[64 + i] == 0x5A000000u + 63;
      if (pr == 0) bm_verifie("DMAC PRIORITE FIXE", 64, n63);
      else { bm_verifie("DMAC PRIORITE TOURNANTE", 1, (u32)(n63 <= 2)); bm_releve("DMAC TOURNANTE : NOUVELLES", n63); }
      chcr_zero(0); chcr_zero(1); DMAOR = 0;
    }
  }
  // ICR : NMIE (bit 8, front de la NMI) et VECMD (bit 0) en lecture-écriture ; NMIL (bit 15) suit la
  // broche (relevé)
  ICR = (u16)((icr & ~0x0101u) | 0x0100u);
  bm_verifie("INTC ICR NMIE RELU", 0x0100, ICR & 0x0101);
  ICR = (u16)(icr & ~0x0101u);
  bm_verifie("INTC ICR NMIE A 0", 0, ICR & 0x0101);
  bm_releve("INTC ICR NMIL", (ICR >> 15) & 1);
  ICR = (u16)icr;
  IPRA = (u16)ipra; VCRWDT = (u16)vcrwdt; VCRDMA(0) = vd0; VCRDMA(1) = vd1;
  vbr[0x62] = anc[0]; vbr[0x63] = anc[1]; vbr[0x64] = anc[2];
  ecrit_sr(sr);
}

// ---- DMAC : tailles mot et mot long, priorité tournante ------------------------------------------------
static void dmac(void) {
  volatile u16 *s16 = (volatile u16 *)0x26074800, *d16 = (volatile u16 *)0x26074900;
  volatile u32 *s32 = (volatile u32 *)0x26074A00, *d32 = (volatile u32 *)0x26074B00;
  u32 i, ok;
  bm_ref("SH7604 9");
  for (i = 0; i < 32; i++) { s16[i] = (u16)(0x4100 + i); d16[i] = 0; s32[i] = 0x12340000u + i; d32[i] = 0; }
  DMAOR = 0; chcr_zero(1); DRCR(1) = 0;
  // voie 1, mots (TS = 01), source et destination croissantes
  SAR(1) = (u32)s16; DAR(1) = (u32)d16; TCRD(1) = 32;
  CHCR(1) = (1u << 14) | (1u << 12) | (1u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000 && !(CHCR(1) & 2); i++) {}
  for (ok = 0, i = 0; i < 32; i++) ok += d16[i] == (u16)(0x4100 + i);
  bm_verifie("DMAC MOTS", 32, ok);
  bm_verifie("DMAC MOTS : TCR A 0", 0, TCRD(1));
  bm_verifie("DMAC MOTS : DAR APRES", (u32)d16 + 64, DAR(1));
  chcr_zero(1); DMAOR = 0;
  // mots longs, source décroissante
  SAR(1) = (u32)(s32 + 31); DAR(1) = (u32)d32; TCRD(1) = 32;
  CHCR(1) = (1u << 14) | (2u << 12) | (2u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 100000 && !(CHCR(1) & 2); i++) {}
  for (ok = 0, i = 0; i < 32; i++) ok += d32[i] == 0x12340000u + 31 - i;
  bm_verifie("DMAC MOTS LONGS SOURCE DECR", 32, ok);
  bm_verifie("DMAC TE", 2, CHCR(1) & 2);
  chcr_zero(1);
  // DE à 1 avec TE à 1 : pas de nouveau transfert tant que TE n'est pas effacé (manuel 9.3.1)
  DMAOR = 0;
  // MSTP4 (SBYCR bit 4) : horloge du DMAC coupée, le transfert attend ; repart en l'effaçant (manuel 14.2.1)
  for (i = 0; i < 32; i++) d32[i] = 0;
  SBYCR = 0x10;
  SAR(1) = (u32)s32; DAR(1) = (u32)d32; TCRD(1) = 32;
  CHCR(1) = (1u << 14) | (1u << 12) | (2u << 10) | (1u << 9) | 1u;
  DMAOR = 1;
  for (i = 0; i < 20000; i++) __asm__ volatile("nop");
  bm_verifie("MSTP4 : DMAC A L'ARRET", 32, TCRD(1));
  SBYCR = 0;
  for (i = 0; i < 100000 && !(CHCR(1) & 2); i++) {}
  bm_verifie("MSTP4 LEVE : DMAC REPART", 0, TCRD(1));
  chcr_zero(1); DMAOR = 0;
  // DMAOR : PR (bit 3) en lecture-écriture, DME (bit 0)
  DMAOR = 0x9;
  bm_verifie("DMAC DMAOR PR DME RELUS", 0x9, DMAOR & 0xF);
  DMAOR = 0;
}

// ---- BSC : clé d'écriture, compteur de rafraîchissement -------------------------------------------------
static volatile u32 it_cmi;
static void __attribute__((interrupt_handler)) gest_cmi(void) {
  it_cmi++;
  (void)RTCSR; RTCSR = 0xA55A0000u | (RTCSR & 0x7F);            // CMF à 0, CMIE gardé
}
static void bsc(void) {
  u32 bcr1 = BCR1, bcr2 = BCR2, wcr = WCR, mcr = MCR, rtcsr = RTCSR, rtcor = RTCOR, a, b, i;
  bm_ref("SH7604 7");
  bm_releve("BSC BCR1 (BIOS)", bcr1);
  bm_releve("BSC BCR2 (BIOS)", bcr2);
  bm_releve("BSC WCR (BIOS)", wcr);
  bm_releve("BSC MCR (BIOS)", mcr);
  bm_releve("BSC RTCSR (BIOS)", rtcsr);
  bm_releve("BSC RTCOR (BIOS)", rtcor);
  // sans la clé A55AH dans les 16 bits hauts, l'écriture est sans effet (manuel 7.2)
  WCR = wcr ^ 0x00FF;
  bm_verifie("BSC WCR SANS CLE INCHANGE", wcr & 0xFFFF, WCR & 0xFFFF);
  RTCOR = 0xA55A0000u | ((rtcor + 1) & 0xFF);
  bm_verifie("BSC RTCOR AVEC CLE", (rtcor + 1) & 0xFF, RTCOR & 0xFF);
  RTCOR = 0xA55A0000u | (rtcor & 0xFF);
  // RTCNT compte (horloge de RTCSR CKS2-0, mise par le BIOS) ; CMF (bit 7 de RTCSR) monte à RTCNT = RTCOR
  a = RTCNT & 0xFF;
  for (b = a, i = 0; i < 20000 && b == a; i++) b = RTCNT & 0xFF;
  bm_verifie("BSC RTCNT AVANCE", 1, (u32)(a != b || ((rtcsr >> 3) & 7) == 0));
  RTCSR = 0xA55A0000u | (rtcsr & 0x78);                          // CMF à 0
  for (i = 0; i < 200000 && !(RTCSR & 0x80); i++) {}
  bm_verifie("BSC RTCSR CMF", 0x80, ((rtcsr >> 3) & 7) ? RTCSR & 0x80 : 0x80);
  RTCSR = 0xA55A0000u | (rtcsr & 0x7F);
  // CMIE (bit 6 de RTCSR) : interruption de comparaison par le vecteur BCMV de VCRWDT (bits 6-0), au
  // niveau du WDT (IPRA bits 7-4) (manuel 5.3.6 et 7.2.6)
  if ((rtcsr >> 3) & 7) {
    volatile u32 *vbr = (volatile u32 *)lit_vbr();
    u32 anc = vbr[0x66], ipra = IPRA, vcrwdt = VCRWDT, sr = lit_sr();
    vbr[0x66] = (u32)gest_cmi;
    VCRWDT = (u16)((vcrwdt & 0x7F00) | 0x66);
    IPRA = (u16)((ipra & ~0x00F0u) | (5u << 4));
    it_cmi = 0;
    (void)RTCSR; RTCSR = 0xA55A0000u | (rtcsr & 0x38) | 0x40;
    ecrit_sr((sr & ~0xF0u) | 0x40u);
    for (i = 0; i < 400000 && !it_cmi; i++) __asm__ volatile("nop");
    ecrit_sr((sr & ~0xF0u) | 0xF0u);
    RTCSR = 0xA55A0000u | (rtcsr & 0x7F);
    bm_verifie("BSC CMIE INTERRUPTION", 1, (u32)(it_cmi != 0));
    IPRA = (u16)ipra; VCRWDT = (u16)vcrwdt; vbr[0x66] = anc;
    ecrit_sr(sr);
  }
}

// ---- Veille ----------------------------------------------------------------------------------------------
static volatile u32 it_frt, it_nmi;
static void __attribute__((interrupt_handler)) gest_frt(void) { it_frt++; FTCSR = (u8)(FTCSR & ~0x08); }
static void __attribute__((interrupt_handler)) gest_nmi(void) { it_nmi++; }
static void veille(void) {
  volatile u32 *vbr = (volatile u32 *)lit_vbr();
  u32 anc_f = vbr[0x65], anc_n = vbr[11], sr = lit_sr(), iprb = IPRB, vcrc = VCRC, i;
  u16 f;
  bm_ref("SH7604 14");
  bm_releve("SBYCR (BIOS)", SBYCR);
  // SLEEP (SBY = 0) : le processeur s'arrête jusqu'à l'interruption de comparaison A du FRT
  vbr[0x65] = (u32)gest_frt;
  VCRC = (u16)((vcrc & 0x7F00) | 0x65);
  IPRB = (u16)((iprb & ~0x0F00u) | (6u << 8));
  SBYCR = 0;
  TCR_ = 2;                                                      // φ/128
  (void)FTCSR; FTCSR = 0;                                        // drapeaux effacés : lus à 1 d'abord
  frc_pose(0);
  ocr_pose(0, 1000);                                             // 1000 x 128 φ
  it_frt = 0;
  TIER = 0x09;                                                   // OCIAE
  ecrit_sr((sr & ~0xF0u) | 0x50u);
  __asm__ volatile("sleep");
  f = frc();
  ecrit_sr((sr & ~0xF0u) | 0xF0u);
  TIER = 0x01;
  bm_verifie("SLEEP REVEIL PAR IT FRT", 1, it_frt);
  bm_verifie("SLEEP DORT JUSQU'A OCRA", 1, (u32)(f >= 1000 && f < 1050));
  bm_releve("SLEEP FRC AU REVEIL", f);
  ocr_pose(0, 0xFFFF);
  TCR_ = 0;
  // arrêt de module (MSTP1) : registres du FRT remis à leur valeur de départ, compteur arrêté
  frc_pose(0x1234);
  ocr_pose(1, 0x4321);
  TCR_ = 1;
  SBYCR = 0x02;
  bm_verifie("SBYCR MSTP1 RELU", 0x02, SBYCR & 0x3F);
  bm_verifie("MSTP1 : FRC A 0", 0, frc());
  bm_verifie("MSTP1 : OCRB A FFFF", 0xFFFF, ocr_lit(1));
  bm_verifie("MSTP1 : TCR A 0", 0, TCR_);
  for (i = 0; i < 20000; i++) __asm__ volatile("nop");
  bm_verifie("MSTP1 : FRC ARRETE", 0, frc());
  SBYCR = 0;
  TCR_ = 0;
  for (i = 0; i < 20000; i++) __asm__ volatile("nop");
  bm_verifie("MSTP1 LEVE : FRC REPART", 1, (u32)(frc() != 0));
  // attente profonde (SBY = 1) : horloges arrêtées, réveil par la NMI (SMPC NMIREQ), FRT remis à zéro
  // (table 14.3) ; le WDT doit être arrêté (TME = 0) et règle l'attente de reprise
  vbr[11] = (u32)gest_nmi;
  REG16(0xFFFFFE80) = 0xA500;                                    // TME = 0, φ/2
  frc_pose(0x8000);
  ocr_pose(1, 0x5555);
  it_nmi = 0;
  while (SMPC(0x63) & 1) {}
  SBYCR = 0x80;
  SMPC(0x63) = 1; SMPC(0x1F) = 0x18;                             // NMIREQ
  __asm__ volatile("sleep");
  SBYCR = 0;
  bm_verifie("VEILLE REVEIL PAR NMI", 1, it_nmi);
  bm_verifie("VEILLE : OCRB REMIS A FFFF", 0xFFFF, ocr_lit(1));
  bm_verifie("VEILLE : FRC REMIS A 0", 1, (u32)(frc() < 0x8000));
  while (SMPC(0x63) & 1) {}
  vbr[0x65] = anc_f; vbr[11] = anc_n;
  IPRB = (u16)iprb; VCRC = (u16)vcrc;
  ecrit_sr(sr);
}

void tests_sh7604(void) {
  bm_section("SH7604 MACHINE");
  exceptions();
  intc();
  dmac();
  bsc();
  veille();
}
