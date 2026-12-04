/* Modèle de référence SH-2 (SH7604) : le listing C du manuel, exécuté. Voir sh2ref.h.

   Sources, et seules sources :
   - « SuperH RISC Engine SH-1/SH-2 Programming Manual » (Hitachi, 3 septembre 1996) :
     section 6 pour le comportement de chaque instruction (listing dans manuel_listing.inc),
     colonne « State » pour les cycles, mention « Interrupt disabled instruction » pour la
     retenue des interruptions, notes de MOV et MOVA pour le PC vu d'une case de retard ;
   - « SH7604 Hardware Manual » (Hitachi, ADE-602-085C) : sections 4.5 à 4.7 pour les
     exceptions (instruction illégale, case de retard illégale, TRAPA, contenu de la pile).

   Ce fichier ne contient que le décodage (tableau des codes du manuel), les ressources que
   le manuel demande au lecteur de fournir en 6.1, et les trois endroits où le manuel ne
   donne pas de listing ou se contredit (voir « Écarts au listing » plus bas). */
#include "sh2ref.h"

#include <stddef.h>

/* Classes d'instruction : X(identifiant, nom affiché, appel du listing du manuel, cycles
   minimum, cycles maximum, retient les interruptions). Les branchements conditionnels ont
   leurs cycles calculés à part. */
#define SH2REF_CLASSES(X) \
  X(ILLEGAL, "(illegal)", (void)0, 0, 0, 0) \
  X(STC_SR, "STC SR,Rn", STCSR(n), 1, 1, 1) \
  X(STC_GBR, "STC GBR,Rn", STCGBR(n), 1, 1, 1) \
  X(STC_VBR, "STC VBR,Rn", STCVBR(n), 1, 1, 1) \
  X(BSRF, "BSRF Rm", BSRF(n), 2, 2, 0) \
  X(BRAF, "BRAF Rm", BRAF(n), 2, 2, 0) \
  X(MOVBS0, "MOV.B Rm,@(R0,Rn)", MOVBS0(m,n), 1, 1, 0) \
  X(MOVWS0, "MOV.W Rm,@(R0,Rn)", MOVWS0(m,n), 1, 1, 0) \
  X(MOVLS0, "MOV.L Rm,@(R0,Rn)", MOVLS0(m,n), 1, 1, 0) \
  X(MULL, "MUL.L Rm,Rn", MULL(m,n), 2, 4, 0) \
  X(CLRT, "CLRT", CLRT(), 1, 1, 0) \
  X(SETT, "SETT", SETT(), 1, 1, 0) \
  X(CLRMAC, "CLRMAC", CLRMAC(), 1, 1, 0) \
  X(NOP, "NOP", NOP(), 1, 1, 0) \
  X(DIV0U, "DIV0U", DIV0U(), 1, 1, 0) \
  X(MOVT, "MOVT Rn", MOVT(n), 1, 1, 0) \
  X(STS_MACH, "STS MACH,Rn", STSMACH(n), 1, 1, 1) \
  X(STS_MACL, "STS MACL,Rn", STSMACL(n), 1, 1, 1) \
  X(STS_PR, "STS PR,Rn", STSPR(n), 1, 1, 1) \
  X(RTS, "RTS", RTS(), 2, 2, 0) \
  X(SLEEP, "SLEEP", SLEEP(), 3, 3, 0) \
  X(RTE, "RTE", RTE(), 4, 4, 0) \
  X(MOVBL0, "MOV.B @(R0,Rm),Rn", MOVBL0(m,n), 1, 1, 0) \
  X(MOVWL0, "MOV.W @(R0,Rm),Rn", MOVWL0(m,n), 1, 1, 0) \
  X(MOVLL0, "MOV.L @(R0,Rm),Rn", MOVLL0(m,n), 1, 1, 0) \
  X(MACL, "MAC.L @Rm+,@Rn+", macl(m,n), 2, 4, 0) \
  X(MOVLS4, "MOV.L Rm,@(disp,Rn)", MOVLS4(m,d4,n), 1, 1, 0) \
  X(MOVBS, "MOV.B Rm,@Rn", MOVBS(m,n), 1, 1, 0) \
  X(MOVWS, "MOV.W Rm,@Rn", MOVWS(m,n), 1, 1, 0) \
  X(MOVLS, "MOV.L Rm,@Rn", MOVLS(m,n), 1, 1, 0) \
  X(MOVBM, "MOV.B Rm,@-Rn", MOVBM(m,n), 1, 1, 0) \
  X(MOVWM, "MOV.W Rm,@-Rn", MOVWM(m,n), 1, 1, 0) \
  X(MOVLM, "MOV.L Rm,@-Rn", MOVLM(m,n), 1, 1, 0) \
  X(DIV0S, "DIV0S Rm,Rn", DIV0S(m,n), 1, 1, 0) \
  X(TST, "TST Rm,Rn", TST(m,n), 1, 1, 0) \
  X(AND, "AND Rm,Rn", AND(m,n), 1, 1, 0) \
  X(XOR, "XOR Rm,Rn", XOR(m,n), 1, 1, 0) \
  X(OR, "OR Rm,Rn", OR(m,n), 1, 1, 0) \
  X(CMPSTR, "CMP/STR Rm,Rn", CMPSTR(m,n), 1, 1, 0) \
  X(XTRCT, "XTRCT Rm,Rn", XTRCT(m,n), 1, 1, 0) \
  X(MULU, "MULU.W Rm,Rn", MULU(m,n), 1, 3, 0) \
  X(MULS, "MULS.W Rm,Rn", MULS(m,n), 1, 3, 0) \
  X(CMPEQ, "CMP/EQ Rm,Rn", CMPEQ(m,n), 1, 1, 0) \
  X(CMPHS, "CMP/HS Rm,Rn", CMPHS(m,n), 1, 1, 0) \
  X(CMPGE, "CMP/GE Rm,Rn", CMPGE(m,n), 1, 1, 0) \
  X(DIV1, "DIV1 Rm,Rn", DIV1(m,n), 1, 1, 0) \
  X(DMULU, "DMULU.L Rm,Rn", DMULU(m,n), 2, 4, 0) \
  X(CMPHI, "CMP/HI Rm,Rn", CMPHI(m,n), 1, 1, 0) \
  X(CMPGT, "CMP/GT Rm,Rn", CMPGT(m,n), 1, 1, 0) \
  X(SUB, "SUB Rm,Rn", SUB(m,n), 1, 1, 0) \
  X(SUBC, "SUBC Rm,Rn", SUBC(m,n), 1, 1, 0) \
  X(SUBV, "SUBV Rm,Rn", SUBV(m,n), 1, 1, 0) \
  X(ADD, "ADD Rm,Rn", ADD(m,n), 1, 1, 0) \
  X(DMULS, "DMULS.L Rm,Rn", DMULS(m,n), 2, 4, 0) \
  X(ADDC, "ADDC Rm,Rn", ADDC(m,n), 1, 1, 0) \
  X(ADDV, "ADDV Rm,Rn", ADDV(m,n), 1, 1, 0) \
  X(SHLL, "SHLL Rn", SHLL(n), 1, 1, 0) \
  X(DT, "DT Rn", DT(n), 1, 1, 0) \
  X(SHAL, "SHAL Rn", SHAL(n), 1, 1, 0) \
  X(SHLR, "SHLR Rn", SHLR(n), 1, 1, 0) \
  X(CMPPZ, "CMP/PZ Rn", CMPPZ(n), 1, 1, 0) \
  X(SHAR, "SHAR Rn", SHAR(n), 1, 1, 0) \
  X(STSM_MACH, "STS.L MACH,@-Rn", STSMMACH(n), 1, 1, 1) \
  X(STSM_MACL, "STS.L MACL,@-Rn", STSMMACL(n), 1, 1, 1) \
  X(STSM_PR, "STS.L PR,@-Rn", STSMPR(n), 1, 1, 1) \
  X(STCM_SR, "STC.L SR,@-Rn", STCMSR(n), 2, 2, 1) \
  X(STCM_GBR, "STC.L GBR,@-Rn", STCMGBR(n), 2, 2, 1) \
  X(STCM_VBR, "STC.L VBR,@-Rn", STCMVBR(n), 2, 2, 1) \
  X(ROTL, "ROTL Rn", ROTL(n), 1, 1, 0) \
  X(ROTCL, "ROTCL Rn", ROTCL(n), 1, 1, 0) \
  X(ROTR, "ROTR Rn", ROTR(n), 1, 1, 0) \
  X(CMPPL, "CMP/PL Rn", CMPPL(n), 1, 1, 0) \
  X(ROTCR, "ROTCR Rn", ROTCR(n), 1, 1, 0) \
  X(LDSM_MACH, "LDS.L @Rm+,MACH", LDSMMACH(n), 1, 1, 1) \
  X(LDSM_MACL, "LDS.L @Rm+,MACL", LDSMMACL(n), 1, 1, 1) \
  X(LDSM_PR, "LDS.L @Rm+,PR", LDSMPR(n), 1, 1, 1) \
  X(LDCM_SR, "LDC.L @Rm+,SR", LDCMSR(n), 3, 3, 1) \
  X(LDCM_GBR, "LDC.L @Rm+,GBR", LDCMGBR(n), 3, 3, 1) \
  X(LDCM_VBR, "LDC.L @Rm+,VBR", LDCMVBR(n), 3, 3, 1) \
  X(SHLL2, "SHLL2 Rn", SHLL2(n), 1, 1, 0) \
  X(SHLL8, "SHLL8 Rn", SHLL8(n), 1, 1, 0) \
  X(SHLL16, "SHLL16 Rn", SHLL16(n), 1, 1, 0) \
  X(SHLR2, "SHLR2 Rn", SHLR2(n), 1, 1, 0) \
  X(SHLR8, "SHLR8 Rn", SHLR8(n), 1, 1, 0) \
  X(SHLR16, "SHLR16 Rn", SHLR16(n), 1, 1, 0) \
  X(LDS_MACH, "LDS Rm,MACH", LDSMACH(n), 1, 1, 1) \
  X(LDS_MACL, "LDS Rm,MACL", LDSMACL(n), 1, 1, 1) \
  X(LDS_PR, "LDS Rm,PR", LDSPR(n), 1, 1, 1) \
  X(JSR, "JSR @Rm", JSR(n), 2, 2, 0) \
  X(TAS, "TAS.B @Rn", TAS(n), 4, 4, 0) \
  X(JMP, "JMP @Rm", JMP(n), 2, 2, 0) \
  X(LDC_SR, "LDC Rm,SR", LDCSR(n), 1, 1, 1) \
  X(LDC_GBR, "LDC Rm,GBR", LDCGBR(n), 1, 1, 1) \
  X(LDC_VBR, "LDC Rm,VBR", LDCVBR(n), 1, 1, 1) \
  X(MACW, "MAC.W @Rm+,@Rn+", macw(m,n), 2, 3, 0) \
  X(MOVLL4, "MOV.L @(disp,Rm),Rn", MOVLL4(m,d4,n), 1, 1, 0) \
  X(MOVBL, "MOV.B @Rm,Rn", MOVBL(m,n), 1, 1, 0) \
  X(MOVWL, "MOV.W @Rm,Rn", MOVWL(m,n), 1, 1, 0) \
  X(MOVLL, "MOV.L @Rm,Rn", MOVLL(m,n), 1, 1, 0) \
  X(MOV, "MOV Rm,Rn", MOV(m,n), 1, 1, 0) \
  X(MOVBP, "MOV.B @Rm+,Rn", MOVBP(m,n), 1, 1, 0) \
  X(MOVWP, "MOV.W @Rm+,Rn", MOVWP(m,n), 1, 1, 0) \
  X(MOVLP, "MOV.L @Rm+,Rn", MOVLP(m,n), 1, 1, 0) \
  X(NOT, "NOT Rm,Rn", NOT(m,n), 1, 1, 0) \
  X(SWAPB, "SWAP.B Rm,Rn", SWAPB(m,n), 1, 1, 0) \
  X(SWAPW, "SWAP.W Rm,Rn", SWAPW(m,n), 1, 1, 0) \
  X(NEGC, "NEGC Rm,Rn", NEGC(m,n), 1, 1, 0) \
  X(NEG, "NEG Rm,Rn", NEG(m,n), 1, 1, 0) \
  X(EXTUB, "EXTU.B Rm,Rn", EXTUB(m,n), 1, 1, 0) \
  X(EXTUW, "EXTU.W Rm,Rn", EXTUW(m,n), 1, 1, 0) \
  X(EXTSB, "EXTS.B Rm,Rn", EXTSB(m,n), 1, 1, 0) \
  X(EXTSW, "EXTS.W Rm,Rn", EXTSW(m,n), 1, 1, 0) \
  X(ADDI, "ADD #imm,Rn", ADDI(i,n), 1, 1, 0) \
  X(MOVBS4, "MOV.B R0,@(disp,Rn)", MOVBS4(d4,m), 1, 1, 0) \
  X(MOVWS4, "MOV.W R0,@(disp,Rn)", MOVWS4(d4,m), 1, 1, 0) \
  X(MOVBL4, "MOV.B @(disp,Rm),R0", MOVBL4(m,d4), 1, 1, 0) \
  X(MOVWL4, "MOV.W @(disp,Rm),R0", MOVWL4(m,d4), 1, 1, 0) \
  X(CMPIM, "CMP/EQ #imm,R0", CMPIM(i), 1, 1, 0) \
  X(BT, "BT", BT(i), 0, 0, 0) \
  X(BF, "BF", BF(i), 0, 0, 0) \
  X(BTS, "BT/S", BTS(i), 0, 0, 0) \
  X(BFS, "BF/S", BFS(i), 0, 0, 0) \
  X(MOVWI, "MOV.W @(disp,PC),Rn", MOVWI(i,n), 1, 1, 0) \
  X(BRA, "BRA", BRA(d12), 2, 2, 0) \
  X(BSR, "BSR", BSR(d12), 2, 2, 0) \
  X(MOVBSG, "MOV.B R0,@(disp,GBR)", MOVBSG(i), 1, 1, 0) \
  X(MOVWSG, "MOV.W R0,@(disp,GBR)", MOVWSG(i), 1, 1, 0) \
  X(MOVLSG, "MOV.L R0,@(disp,GBR)", MOVLSG(i), 1, 1, 0) \
  X(TRAPA, "TRAPA #imm", TRAPA(i), 8, 8, 0) \
  X(MOVBLG, "MOV.B @(disp,GBR),R0", MOVBLG(i), 1, 1, 0) \
  X(MOVWLG, "MOV.W @(disp,GBR),R0", MOVWLG(i), 1, 1, 0) \
  X(MOVLLG, "MOV.L @(disp,GBR),R0", MOVLLG(i), 1, 1, 0) \
  X(MOVA, "MOVA @(disp,PC),R0", MOVA(i), 1, 1, 0) \
  X(TSTI, "TST #imm,R0", TSTI(i), 1, 1, 0) \
  X(ANDI, "AND #imm,R0", ANDI(i), 1, 1, 0) \
  X(XORI, "XOR #imm,R0", XORI(i), 1, 1, 0) \
  X(ORI, "OR #imm,R0", ORI(i), 1, 1, 0) \
  X(TSTM, "TST.B #imm,@(R0,GBR)", TSTM(i), 3, 3, 0) \
  X(ANDM, "AND.B #imm,@(R0,GBR)", ANDM(i), 3, 3, 0) \
  X(XORM, "XOR.B #imm,@(R0,GBR)", XORM(i), 3, 3, 0) \
  X(ORM, "OR.B #imm,@(R0,GBR)", ORM(i), 3, 3, 0) \
  X(MOVLI, "MOV.L @(disp,PC),Rn", MOVLI(i,n), 1, 1, 0) \
  X(MOVI, "MOV #imm,Rn", MOVI(i,n), 1, 1, 0)

enum {
#define X(id, name, call, cmin, cmax, inh) C_##id,
  SH2REF_CLASSES(X)
#undef X
  C_COUNT
};

static const char *const class_names[C_COUNT] = {
#define X(id, name, call, cmin, cmax, inh) name,
  SH2REF_CLASSES(X)
#undef X
};

const char *sh2ref_class_name(int cls) {
  return (cls >= 0 && cls < C_COUNT) ? class_names[cls] : "?";
}

int sh2ref_class_count(void) { return C_COUNT; }

/* Décodage : tableau des codes de l'annexe A du manuel de programmation. Tout code qui
   n'y figure pas est une instruction illégale (note 2 de la section 6.1). */
int sh2ref_class(uint16_t op) {
  const unsigned hi = op >> 12, n = (op >> 8) & 0xF, m = (op >> 4) & 0xF, lo = op & 0xF;
  const unsigned low8 = op & 0xFF;
  switch (hi) {
    case 0x0:
      switch (lo) {
        case 0x2: return m == 0 ? C_STC_SR : m == 1 ? C_STC_GBR : m == 2 ? C_STC_VBR : C_ILLEGAL;
        case 0x3: return m == 0 ? C_BSRF : m == 2 ? C_BRAF : C_ILLEGAL;
        case 0x4: return C_MOVBS0;
        case 0x5: return C_MOVWS0;
        case 0x6: return C_MOVLS0;
        case 0x7: return C_MULL;
        case 0x8: if (n != 0) return C_ILLEGAL;
                  return m == 0 ? C_CLRT : m == 1 ? C_SETT : m == 2 ? C_CLRMAC : C_ILLEGAL;
        case 0x9: if (m == 2) return C_MOVT;
                  if (n != 0) return C_ILLEGAL;
                  return m == 0 ? C_NOP : m == 1 ? C_DIV0U : C_ILLEGAL;
        case 0xA: return m == 0 ? C_STS_MACH : m == 1 ? C_STS_MACL : m == 2 ? C_STS_PR : C_ILLEGAL;
        case 0xB: if (n != 0) return C_ILLEGAL;
                  return m == 0 ? C_RTS : m == 1 ? C_SLEEP : m == 2 ? C_RTE : C_ILLEGAL;
        case 0xC: return C_MOVBL0;
        case 0xD: return C_MOVWL0;
        case 0xE: return C_MOVLL0;
        case 0xF: return C_MACL;
        default: return C_ILLEGAL;
      }
    case 0x1: return C_MOVLS4;
    case 0x2: {
      static const int t[16] = { C_MOVBS, C_MOVWS, C_MOVLS, C_ILLEGAL, C_MOVBM, C_MOVWM, C_MOVLM, C_DIV0S,
                                 C_TST, C_AND, C_XOR, C_OR, C_CMPSTR, C_XTRCT, C_MULU, C_MULS };
      return t[lo];
    }
    case 0x3: {
      static const int t[16] = { C_CMPEQ, C_ILLEGAL, C_CMPHS, C_CMPGE, C_DIV1, C_DMULU, C_CMPHI, C_CMPGT,
                                 C_SUB, C_ILLEGAL, C_SUBC, C_SUBV, C_ADD, C_DMULS, C_ADDC, C_ADDV };
      return t[lo];
    }
    case 0x4:
      if (lo == 0xF) return C_MACW;
      switch (low8) {
        case 0x00: return C_SHLL;  case 0x10: return C_DT;    case 0x20: return C_SHAL;
        case 0x01: return C_SHLR;  case 0x11: return C_CMPPZ; case 0x21: return C_SHAR;
        case 0x02: return C_STSM_MACH; case 0x12: return C_STSM_MACL; case 0x22: return C_STSM_PR;
        case 0x03: return C_STCM_SR;   case 0x13: return C_STCM_GBR;  case 0x23: return C_STCM_VBR;
        case 0x04: return C_ROTL;  case 0x24: return C_ROTCL;
        case 0x05: return C_ROTR;  case 0x15: return C_CMPPL; case 0x25: return C_ROTCR;
        case 0x06: return C_LDSM_MACH; case 0x16: return C_LDSM_MACL; case 0x26: return C_LDSM_PR;
        case 0x07: return C_LDCM_SR;   case 0x17: return C_LDCM_GBR;  case 0x27: return C_LDCM_VBR;
        case 0x08: return C_SHLL2; case 0x18: return C_SHLL8; case 0x28: return C_SHLL16;
        case 0x09: return C_SHLR2; case 0x19: return C_SHLR8; case 0x29: return C_SHLR16;
        case 0x0A: return C_LDS_MACH;  case 0x1A: return C_LDS_MACL;  case 0x2A: return C_LDS_PR;
        case 0x0B: return C_JSR;   case 0x1B: return C_TAS;   case 0x2B: return C_JMP;
        case 0x0E: return C_LDC_SR;    case 0x1E: return C_LDC_GBR;   case 0x2E: return C_LDC_VBR;
        default: return C_ILLEGAL;
      }
    case 0x5: return C_MOVLL4;
    case 0x6: {
      static const int t[16] = { C_MOVBL, C_MOVWL, C_MOVLL, C_MOV, C_MOVBP, C_MOVWP, C_MOVLP, C_NOT,
                                 C_SWAPB, C_SWAPW, C_NEGC, C_NEG, C_EXTUB, C_EXTUW, C_EXTSB, C_EXTSW };
      return t[lo];
    }
    case 0x7: return C_ADDI;
    case 0x8:
      switch (n) {
        case 0x0: return C_MOVBS4; case 0x1: return C_MOVWS4;
        case 0x4: return C_MOVBL4; case 0x5: return C_MOVWL4;
        case 0x8: return C_CMPIM;
        case 0x9: return C_BT; case 0xB: return C_BF; case 0xD: return C_BTS; case 0xF: return C_BFS;
        default: return C_ILLEGAL;
      }
    case 0x9: return C_MOVWI;
    case 0xA: return C_BRA;
    case 0xB: return C_BSR;
    case 0xC: {
      static const int t[16] = { C_MOVBSG, C_MOVWSG, C_MOVLSG, C_TRAPA, C_MOVBLG, C_MOVWLG, C_MOVLLG, C_MOVA,
                                 C_TSTI, C_ANDI, C_XORI, C_ORI, C_TSTM, C_ANDM, C_XORM, C_ORM };
      return t[n];
    }
    case 0xD: return C_MOVLI;
    case 0xE: return C_MOVI;
    default: return C_ILLEGAL;
  }
}

/* Instructions qui deviennent « illégales en case de retard » : liste de la section 6.1
   du manuel de programmation (Delay_Slot) et du tableau 4.9 du manuel matériel, plus tout
   code indéfini. */
int sh2ref_slot_illegal(uint16_t op) {
  switch (sh2ref_class(op)) {
    case C_ILLEGAL:
    case C_BF: case C_BT: case C_BRA: case C_BSR: case C_JMP: case C_JSR: case C_RTS: case C_RTE:
    case C_TRAPA: case C_BFS: case C_BTS: case C_BRAF: case C_BSRF:
      return 1;
    default:
      return 0;
  }
}

/* ---------------------------------------------------------------------------------------
   Ressources du listing (section 6.1 du manuel de programmation).

   Le manuel écrit pour des « long » de 32 bits : toute cette partie est compilée avec
   long = int. Le PC du listing pointe quatre octets après l'instruction en cours. */

static Sh2Ref *cur;
static int cyc_min, cyc_max, cyc_undefined;
static uint32_t last_words[2]; /* deux derniers mots lus, pour reconnaître le dépassement de MAC.W */

#define long int

static unsigned long R[16];
static unsigned long SR, GBR, VBR;
static unsigned long MACH, MACL, PR;
static unsigned long PC;

/* Le manuel déclare ces champs du bit fort au bit faible ; l'ordre est inversé ici parce
   que le compilateur range les champs à partir du bit faible. Mêmes positions : T bit 0,
   S bit 1, I bits 4 à 7, Q bit 8, M bit 9. */
struct SR0 {
  unsigned long T0:1;
  unsigned long S0:1;
  unsigned long dummy1:2;
  unsigned long I0:4;
  unsigned long Q0:1;
  unsigned long M0:1;
  unsigned long dummy0:22;
};
#define M ((*(struct SR0 *)(&SR)).M0)
#define Q ((*(struct SR0 *)(&SR)).Q0)
#define S ((*(struct SR0 *)(&SR)).S0)
#define T ((*(struct SR0 *)(&SR)).T0)

static unsigned char Read_Byte(unsigned long Addr) { return (unsigned char)cur->read(cur->bus, Addr, 1); }
static unsigned short Read_Word(unsigned long Addr) {
  const unsigned short v = (unsigned short)cur->read(cur->bus, Addr, 2);
  last_words[0] = last_words[1]; last_words[1] = v;
  return v;
}
static unsigned long Read_Long(unsigned long Addr) { return cur->read(cur->bus, Addr, 4); }
static void Write_Byte(unsigned long Addr, unsigned long Data) { cur->write(cur->bus, Addr, 1, Data & 0xFF); }
static void Write_Word(unsigned long Addr, unsigned long Data) { cur->write(cur->bus, Addr, 2, Data & 0xFFFF); }
static void Write_Long(unsigned long Addr, unsigned long Data) { cur->write(cur->bus, Addr, 4, Data); }
static void Delay_Slot(unsigned long Addr);
static void wait_for_exception(void) { cur->event = SH2REF_EV_SLEEP; }
#define Wait_for_exception wait_for_exception()

#include "manuel_listing.inc"

/* ---------------------------------------------------------------------------------------
   Écarts au listing. Trois endroits, pas un de plus.

   1. MAC.L avec S = 1. Le listing imprimé ajoute les 16 bits bas de MACH sans leur signe et
      sature vers H'00008000 00000000 : un accumulateur négatif y devient positif. Le texte
      de la même rubrique est sans équivoque : « addition to the MAC register is a
      saturation operation at the 48th bit [...] only the lower 48 bits of the MACL registers
      are enabled and the result is limited to a range of H'FFFF800000000000 (minimum) to
      H'00007FFFFFFFFFFF (maximum) ». On applique le texte : accumulateur de 48 bits signé,
      somme exacte, bornée à cet intervalle. Les lectures restent dans l'ordre du listing.
      Si les 16 bits hauts de MACH ne prolongent pas le signe du bit 47, « enabled » peut
      se lire de deux façons : le cas est signalé ambigu. */
static void macl(long m, long n) {
  if (S == 1) {
    int32_t tempn, tempm;
    int64_t acc, sum;
    tempn = (int32_t)Read_Long(R[n]);
    R[n] += 4;
    tempm = (int32_t)Read_Long(R[m]);
    R[m] += 4;
    acc = (int64_t)((((uint64_t)MACH << 32) | MACL) << 16) >> 16; /* 48 bits bas, signés */
    if ((uint64_t)acc != (((uint64_t)MACH << 32) | MACL)) cur->ambiguous = 1;
    sum = acc + (int64_t)tempn * tempm;
    if (sum > (int64_t)0x00007FFFFFFFFFFF) sum = (int64_t)0x00007FFFFFFFFFFF;
    if (sum < -(int64_t)0x0000800000000000) sum = -(int64_t)0x0000800000000000;
    MACH = (uint32_t)((uint64_t)sum >> 32);
    MACL = (uint32_t)sum;
    PC += 2;
  } else {
    MACL_(m, n);
  }
}

/* 2. MAC.W avec S = 1 et dépassement. Le texte dit « If an overflow occurs, the LSB of the
      MACH register is set to 1 » ; le listing marque la ligne qui le fait « For SH-1 CPU,
      not needed for SH-2 CPU ». On exécute le listing tel qu'il est annoté pour le SH-2
      (MACH inchangé) et on signale le cas ambigu : le manuel ne tranche pas. */
static void macw(long m, long n) {
  const int32_t macl_before = (int32_t)MACL;
  const int saturating = S == 1;
  MACW(m, n);
  if (saturating) {
    const int64_t sum = (int64_t)macl_before + (int32_t)(int16_t)last_words[0] * (int32_t)(int16_t)last_words[1];
    if (sum > 0x7FFFFFFF || sum < -(int64_t)0x80000000) cur->ambiguous = 1;
  }
}

static void execute(int cls, unsigned op) {
  const long n = (op >> 8) & 0xF, m = (op >> 4) & 0xF, i = op & 0xFF, d4 = op & 0xF, d12 = op & 0xFFF;
  (void)n; (void)m; (void)i; (void)d4; (void)d12;
  switch (cls) {
#define X(id, name, call, cmin, cmax, inh) case C_##id: call; cyc_min += cmin; cyc_max += cmax; if (inh) cur->int_inhibit = 1; break;
    SH2REF_CLASSES(X)
#undef X
    default: break;
  }
}

/* 3. Exceptions d'instruction illégale : le manuel de programmation n'en donne pas de
      listing. Manuel matériel, 4.5.3, 4.5.4 et tableau 4.11 : SR est empilé, puis le PC,
      puis le PC est chargé depuis le vecteur (4 : instruction illégale générale, 6 : case
      de retard illégale), sans branchement retardé. Le manuel ne donne pas le nombre de
      cycles. */
static void exception(unsigned vector, unsigned long saved_pc) {
  R[15] -= 4;
  Write_Long(R[15], SR);
  R[15] -= 4;
  Write_Long(R[15], saved_pc);
  PC = Read_Long(VBR + (vector << 2)) + 4;
  cyc_undefined = 1;
}

/* « Starts execution from the slot instruction located at an address (Addr - 4). » Au
   moment de l'appel, le PC du listing vaut déjà destination + 4. L'instruction de la case
   voit PC = destination + 2 (notes de MOV @(disp,PC) et de MOVA), et son « PC += 2 »
   ramène le PC sur la destination. */
static void Delay_Slot(unsigned long Addr) {
  const uint16_t op = cur->fetch(cur->bus, Addr - 4);
  cur->delayed = 1;
  if (sh2ref_slot_illegal(op)) {
    /* PC empilé : « the jump address of the delayed branch instruction ». */
    cur->event = SH2REF_EV_SLOT_ILLEGAL;
    exception(6, PC - 4);
    return;
  }
  PC -= 2;
  execute(sh2ref_class(op), op);
}

#undef long
#undef M
#undef Q
#undef S
#undef T

void sh2ref_step(Sh2Ref *c) {
  const uint32_t pc = c->g.pc;
  const uint16_t op = c->fetch(c->bus, pc);
  const int cls = sh2ref_class(op);
  const int t_before = (int)(c->g.sr & 1);
  int i;

  cur = c;
  c->event = SH2REF_EV_NONE;
  c->int_inhibit = 0;
  c->delayed = 0;
  c->ambiguous = 0;
  cyc_min = cyc_max = 0;
  cyc_undefined = 0;

  for (i = 0; i < 16; i++) R[i] = c->g.r[i];
  SR = c->g.sr; GBR = c->g.gbr; VBR = c->g.vbr; MACH = c->g.mach; MACL = c->g.macl; PR = c->g.pr;
  PC = pc + 4;

  if (cls == C_ILLEGAL) {
    /* PC empilé : « the start address of the undefined code ». */
    c->event = SH2REF_EV_ILLEGAL;
    exception(4, pc);
  } else {
    if (cls == C_TRAPA) c->event = SH2REF_EV_TRAP;
    /* Branchements conditionnels : « 3/1 » pour BT et BF, « 2/1 » pour BT/S et BF/S. */
    if (cls == C_BT) cyc_min = cyc_max = t_before ? 3 : 1;
    if (cls == C_BF) cyc_min = cyc_max = t_before ? 1 : 3;
    if (cls == C_BTS) cyc_min = cyc_max = t_before ? 2 : 1;
    if (cls == C_BFS) cyc_min = cyc_max = t_before ? 1 : 2;
    execute(cls, op);
  }

  for (i = 0; i < 16; i++) c->g.r[i] = R[i];
  c->g.sr = SR; c->g.gbr = GBR; c->g.vbr = VBR; c->g.mach = MACH; c->g.macl = MACL; c->g.pr = PR;
  c->g.pc = PC - 4;
  c->cycles_min = cyc_undefined ? -1 : cyc_min;
  c->cycles_max = cyc_undefined ? -1 : cyc_max;
  cur = NULL;
}
