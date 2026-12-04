/* Modèle de référence SH-2 (SH7604). Voir sh2ref.h. */
#include "sh2ref.h"

#include <stddef.h>

/* Classes d'instruction : X(identifiant, nom affiché). L'ordre n'a pas de sens. */
#define SH2REF_CLASSES(X) \
  X(ILLEGAL, "(illegal)") \
  X(STC_SR, "STC SR,Rn") X(STC_GBR, "STC GBR,Rn") X(STC_VBR, "STC VBR,Rn") \
  X(BSRF, "BSRF Rm") X(BRAF, "BRAF Rm") \
  X(MOVBS0, "MOV.B Rm,@(R0,Rn)") X(MOVWS0, "MOV.W Rm,@(R0,Rn)") X(MOVLS0, "MOV.L Rm,@(R0,Rn)") \
  X(MULL, "MUL.L Rm,Rn") \
  X(CLRT, "CLRT") X(SETT, "SETT") X(CLRMAC, "CLRMAC") \
  X(NOP, "NOP") X(DIV0U, "DIV0U") X(MOVT, "MOVT Rn") \
  X(STS_MACH, "STS MACH,Rn") X(STS_MACL, "STS MACL,Rn") X(STS_PR, "STS PR,Rn") \
  X(RTS, "RTS") X(SLEEP, "SLEEP") X(RTE, "RTE") \
  X(MOVBL0, "MOV.B @(R0,Rm),Rn") X(MOVWL0, "MOV.W @(R0,Rm),Rn") X(MOVLL0, "MOV.L @(R0,Rm),Rn") \
  X(MACL, "MAC.L @Rm+,@Rn+") \
  X(MOVLS4, "MOV.L Rm,@(disp,Rn)") \
  X(MOVBS, "MOV.B Rm,@Rn") X(MOVWS, "MOV.W Rm,@Rn") X(MOVLS, "MOV.L Rm,@Rn") \
  X(MOVBM, "MOV.B Rm,@-Rn") X(MOVWM, "MOV.W Rm,@-Rn") X(MOVLM, "MOV.L Rm,@-Rn") \
  X(DIV0S, "DIV0S Rm,Rn") X(TST, "TST Rm,Rn") X(AND, "AND Rm,Rn") X(XOR, "XOR Rm,Rn") \
  X(OR, "OR Rm,Rn") X(CMPSTR, "CMP/STR Rm,Rn") X(XTRCT, "XTRCT Rm,Rn") \
  X(MULU, "MULU.W Rm,Rn") X(MULS, "MULS.W Rm,Rn") \
  X(CMPEQ, "CMP/EQ Rm,Rn") X(CMPHS, "CMP/HS Rm,Rn") X(CMPGE, "CMP/GE Rm,Rn") \
  X(DIV1, "DIV1 Rm,Rn") X(DMULU, "DMULU.L Rm,Rn") X(CMPHI, "CMP/HI Rm,Rn") \
  X(CMPGT, "CMP/GT Rm,Rn") X(SUB, "SUB Rm,Rn") X(SUBC, "SUBC Rm,Rn") X(SUBV, "SUBV Rm,Rn") \
  X(ADD, "ADD Rm,Rn") X(DMULS, "DMULS.L Rm,Rn") X(ADDC, "ADDC Rm,Rn") X(ADDV, "ADDV Rm,Rn") \
  X(SHLL, "SHLL Rn") X(DT, "DT Rn") X(SHAL, "SHAL Rn") \
  X(SHLR, "SHLR Rn") X(CMPPZ, "CMP/PZ Rn") X(SHAR, "SHAR Rn") \
  X(STSM_MACH, "STS.L MACH,@-Rn") X(STSM_MACL, "STS.L MACL,@-Rn") X(STSM_PR, "STS.L PR,@-Rn") \
  X(STCM_SR, "STC.L SR,@-Rn") X(STCM_GBR, "STC.L GBR,@-Rn") X(STCM_VBR, "STC.L VBR,@-Rn") \
  X(ROTL, "ROTL Rn") X(ROTCL, "ROTCL Rn") X(ROTR, "ROTR Rn") X(CMPPL, "CMP/PL Rn") \
  X(ROTCR, "ROTCR Rn") \
  X(LDSM_MACH, "LDS.L @Rm+,MACH") X(LDSM_MACL, "LDS.L @Rm+,MACL") X(LDSM_PR, "LDS.L @Rm+,PR") \
  X(LDCM_SR, "LDC.L @Rm+,SR") X(LDCM_GBR, "LDC.L @Rm+,GBR") X(LDCM_VBR, "LDC.L @Rm+,VBR") \
  X(SHLL2, "SHLL2 Rn") X(SHLL8, "SHLL8 Rn") X(SHLL16, "SHLL16 Rn") \
  X(SHLR2, "SHLR2 Rn") X(SHLR8, "SHLR8 Rn") X(SHLR16, "SHLR16 Rn") \
  X(LDS_MACH, "LDS Rm,MACH") X(LDS_MACL, "LDS Rm,MACL") X(LDS_PR, "LDS Rm,PR") \
  X(JSR, "JSR @Rm") X(TAS, "TAS.B @Rn") X(JMP, "JMP @Rm") \
  X(LDC_SR, "LDC Rm,SR") X(LDC_GBR, "LDC Rm,GBR") X(LDC_VBR, "LDC Rm,VBR") \
  X(MACW, "MAC.W @Rm+,@Rn+") \
  X(MOVLL4, "MOV.L @(disp,Rm),Rn") \
  X(MOVBL, "MOV.B @Rm,Rn") X(MOVWL, "MOV.W @Rm,Rn") X(MOVLL, "MOV.L @Rm,Rn") \
  X(MOV, "MOV Rm,Rn") \
  X(MOVBP, "MOV.B @Rm+,Rn") X(MOVWP, "MOV.W @Rm+,Rn") X(MOVLP, "MOV.L @Rm+,Rn") \
  X(NOT, "NOT Rm,Rn") X(SWAPB, "SWAP.B Rm,Rn") X(SWAPW, "SWAP.W Rm,Rn") \
  X(NEGC, "NEGC Rm,Rn") X(NEG, "NEG Rm,Rn") \
  X(EXTUB, "EXTU.B Rm,Rn") X(EXTUW, "EXTU.W Rm,Rn") X(EXTSB, "EXTS.B Rm,Rn") X(EXTSW, "EXTS.W Rm,Rn") \
  X(ADDI, "ADD #imm,Rn") \
  X(MOVBS4, "MOV.B R0,@(disp,Rn)") X(MOVWS4, "MOV.W R0,@(disp,Rn)") \
  X(MOVBL4, "MOV.B @(disp,Rm),R0") X(MOVWL4, "MOV.W @(disp,Rm),R0") \
  X(CMPIM, "CMP/EQ #imm,R0") X(BT, "BT") X(BF, "BF") X(BTS, "BT/S") X(BFS, "BF/S") \
  X(MOVWI, "MOV.W @(disp,PC),Rn") \
  X(BRA, "BRA") X(BSR, "BSR") \
  X(MOVBSG, "MOV.B R0,@(disp,GBR)") X(MOVWSG, "MOV.W R0,@(disp,GBR)") X(MOVLSG, "MOV.L R0,@(disp,GBR)") \
  X(TRAPA, "TRAPA #imm") \
  X(MOVBLG, "MOV.B @(disp,GBR),R0") X(MOVWLG, "MOV.W @(disp,GBR),R0") X(MOVLLG, "MOV.L @(disp,GBR),R0") \
  X(MOVA, "MOVA @(disp,PC),R0") \
  X(TSTI, "TST #imm,R0") X(ANDI, "AND #imm,R0") X(XORI, "XOR #imm,R0") X(ORI, "OR #imm,R0") \
  X(TSTM, "TST.B #imm,@(R0,GBR)") X(ANDM, "AND.B #imm,@(R0,GBR)") \
  X(XORM, "XOR.B #imm,@(R0,GBR)") X(ORM, "OR.B #imm,@(R0,GBR)") \
  X(MOVLI, "MOV.L @(disp,PC),Rn") \
  X(MOVI, "MOV #imm,Rn")

enum {
#define X(id, name) C_##id,
  SH2REF_CLASSES(X)
#undef X
  C_COUNT
};

static const char *const class_names[C_COUNT] = {
#define X(id, name) name,
  SH2REF_CLASSES(X)
#undef X
};

const char *sh2ref_class_name(int cls) {
  return (cls >= 0 && cls < C_COUNT) ? class_names[cls] : "?";
}

int sh2ref_class_count(void) { return C_COUNT; }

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

int sh2ref_slot_illegal(uint16_t op) {
  switch (sh2ref_class(op)) {
    case C_ILLEGAL:
    case C_BF: case C_BT: case C_BFS: case C_BTS: case C_BRA: case C_BSR: case C_BRAF: case C_BSRF:
    case C_JMP: case C_JSR: case C_RTS: case C_RTE: case C_TRAPA:
      return 1;
    default:
      return 0;
  }
}

/* ------------------------------------------------------------------------------------ */

static uint32_t rd(Sh2Ref *c, uint32_t a, int size) { return c->read(c->bus, a, size); }
static void wr(Sh2Ref *c, uint32_t a, int size, uint32_t v) { c->write(c->bus, a, size, v); }
static uint32_t sx8(uint32_t v) { return (uint32_t)(int32_t)(int8_t)v; }
static uint32_t sx16(uint32_t v) { return (uint32_t)(int32_t)(int16_t)v; }
static uint32_t sx12(uint32_t v) { return (v & 0x800) ? (v | 0xFFFFF000u) : (v & 0xFFF); }

static unsigned get_t(const Sh2Ref *c) { return c->g.sr & 1; }
static void set_t(Sh2Ref *c, unsigned v) { c->g.sr = (c->g.sr & ~1u) | (v ? 1u : 0u); }
static void set_bit(Sh2Ref *c, uint32_t bit, unsigned v) { c->g.sr = v ? (c->g.sr | bit) : (c->g.sr & ~bit); }

/* Empile SR puis le PC donné, et charge le PC depuis la table des vecteurs. */
static void exception(Sh2Ref *c, unsigned vector, uint32_t saved_pc) {
  c->g.r[15] -= 4;
  wr(c, c->g.r[15], 4, c->g.sr);
  c->g.r[15] -= 4;
  wr(c, c->g.r[15], 4, saved_pc);
  c->g.pc = rd(c, c->g.vbr + (vector << 2), 4);
}

/* Exécute une instruction qui ne modifie pas le PC par elle-même.
   pcv : valeur du PC vue par l'instruction (adresse + 4 hors case de retard ; adresse de
   destination + 2 dans une case de retard, comme l'indique le manuel pour MOVA et les
   MOV relatifs au PC). Rend le nombre d'états d'exécution. */
static int exec_plain(Sh2Ref *c, int cls, uint16_t op, uint32_t pcv) {
  uint32_t *R = c->g.r;
  const unsigned n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
  const uint32_t d4 = op & 0xF, d8 = op & 0xFF;
  switch (cls) {
    case C_NOP: return 1;
    case C_CLRT: set_t(c, 0); return 1;
    case C_SETT: set_t(c, 1); return 1;
    case C_CLRMAC: c->g.mach = 0; c->g.macl = 0; return 1;
    case C_DIV0U: c->g.sr &= ~(SH2REF_SR_M | SH2REF_SR_Q | SH2REF_SR_T); return 1;
    case C_MOVT: R[n] = get_t(c); return 1;

    /* Registres de contrôle et système. Toutes ces instructions retiennent les interruptions. */
    case C_STC_SR: R[n] = c->g.sr; c->int_inhibit = 1; return 1;
    case C_STC_GBR: R[n] = c->g.gbr; c->int_inhibit = 1; return 1;
    case C_STC_VBR: R[n] = c->g.vbr; c->int_inhibit = 1; return 1;
    case C_STS_MACH: R[n] = c->g.mach; c->int_inhibit = 1; return 1;
    case C_STS_MACL: R[n] = c->g.macl; c->int_inhibit = 1; return 1;
    case C_STS_PR: R[n] = c->g.pr; c->int_inhibit = 1; return 1;
    case C_LDC_SR: c->g.sr = R[n] & SH2REF_SR_MASK; c->int_inhibit = 1; return 1;
    case C_LDC_GBR: c->g.gbr = R[n]; c->int_inhibit = 1; return 1;
    case C_LDC_VBR: c->g.vbr = R[n]; c->int_inhibit = 1; return 1;
    case C_LDS_MACH: c->g.mach = R[n]; c->int_inhibit = 1; return 1;
    case C_LDS_MACL: c->g.macl = R[n]; c->int_inhibit = 1; return 1;
    case C_LDS_PR: c->g.pr = R[n]; c->int_inhibit = 1; return 1;
    case C_STCM_SR: R[n] -= 4; wr(c, R[n], 4, c->g.sr); c->int_inhibit = 1; return 2;
    case C_STCM_GBR: R[n] -= 4; wr(c, R[n], 4, c->g.gbr); c->int_inhibit = 1; return 2;
    case C_STCM_VBR: R[n] -= 4; wr(c, R[n], 4, c->g.vbr); c->int_inhibit = 1; return 2;
    case C_STSM_MACH: R[n] -= 4; wr(c, R[n], 4, c->g.mach); c->int_inhibit = 1; return 1;
    case C_STSM_MACL: R[n] -= 4; wr(c, R[n], 4, c->g.macl); c->int_inhibit = 1; return 1;
    case C_STSM_PR: R[n] -= 4; wr(c, R[n], 4, c->g.pr); c->int_inhibit = 1; return 1;
    case C_LDCM_SR: { uint32_t a = R[n]; R[n] += 4; c->g.sr = rd(c, a, 4) & SH2REF_SR_MASK; c->int_inhibit = 1; return 3; }
    case C_LDCM_GBR: { uint32_t a = R[n]; R[n] += 4; c->g.gbr = rd(c, a, 4); c->int_inhibit = 1; return 3; }
    case C_LDCM_VBR: { uint32_t a = R[n]; R[n] += 4; c->g.vbr = rd(c, a, 4); c->int_inhibit = 1; return 3; }
    case C_LDSM_MACH: { uint32_t a = R[n]; R[n] += 4; c->g.mach = rd(c, a, 4); c->int_inhibit = 1; return 1; }
    case C_LDSM_MACL: { uint32_t a = R[n]; R[n] += 4; c->g.macl = rd(c, a, 4); c->int_inhibit = 1; return 1; }
    case C_LDSM_PR: { uint32_t a = R[n]; R[n] += 4; c->g.pr = rd(c, a, 4); c->int_inhibit = 1; return 1; }

    /* Transferts. */
    case C_MOV: R[n] = R[m]; return 1;
    case C_MOVI: R[n] = sx8(d8); return 1;
    case C_MOVWI: R[n] = sx16(rd(c, pcv + (d8 << 1), 2)); return 1;
    case C_MOVLI: R[n] = rd(c, (pcv & ~3u) + (d8 << 2), 4); return 1;
    case C_MOVA: R[0] = (pcv & ~3u) + (d8 << 2); return 1;
    case C_MOVBS: wr(c, R[n], 1, R[m] & 0xFF); return 1;
    case C_MOVWS: wr(c, R[n], 2, R[m] & 0xFFFF); return 1;
    case C_MOVLS: wr(c, R[n], 4, R[m]); return 1;
    case C_MOVBL: R[n] = sx8(rd(c, R[m], 1)); return 1;
    case C_MOVWL: R[n] = sx16(rd(c, R[m], 2)); return 1;
    case C_MOVLL: R[n] = rd(c, R[m], 4); return 1;
    /* Prédécrément : la valeur écrite est celle de Rm avant la décrémentation de Rn. */
    case C_MOVBM: { uint32_t v = R[m]; R[n] -= 1; wr(c, R[n], 1, v & 0xFF); return 1; }
    case C_MOVWM: { uint32_t v = R[m]; R[n] -= 2; wr(c, R[n], 2, v & 0xFFFF); return 1; }
    case C_MOVLM: { uint32_t v = R[m]; R[n] -= 4; wr(c, R[n], 4, v); return 1; }
    /* Postincrément : si m = n, c'est la valeur lue qui reste dans le registre. */
    case C_MOVBP: { uint32_t a = R[m]; R[m] += 1; R[n] = sx8(rd(c, a, 1)); return 1; }
    case C_MOVWP: { uint32_t a = R[m]; R[m] += 2; R[n] = sx16(rd(c, a, 2)); return 1; }
    case C_MOVLP: { uint32_t a = R[m]; R[m] += 4; R[n] = rd(c, a, 4); return 1; }
    case C_MOVBS4: wr(c, R[m] + d4, 1, R[0] & 0xFF); return 1;           /* 80nd : n est dans le champ m */
    case C_MOVWS4: wr(c, R[m] + (d4 << 1), 2, R[0] & 0xFFFF); return 1;
    case C_MOVLS4: wr(c, R[n] + (d4 << 2), 4, R[m]); return 1;
    case C_MOVBL4: R[0] = sx8(rd(c, R[m] + d4, 1)); return 1;
    case C_MOVWL4: R[0] = sx16(rd(c, R[m] + (d4 << 1), 2)); return 1;
    case C_MOVLL4: R[n] = rd(c, R[m] + (d4 << 2), 4); return 1;
    case C_MOVBS0: wr(c, R[n] + R[0], 1, R[m] & 0xFF); return 1;
    case C_MOVWS0: wr(c, R[n] + R[0], 2, R[m] & 0xFFFF); return 1;
    case C_MOVLS0: wr(c, R[n] + R[0], 4, R[m]); return 1;
    case C_MOVBL0: R[n] = sx8(rd(c, R[m] + R[0], 1)); return 1;
    case C_MOVWL0: R[n] = sx16(rd(c, R[m] + R[0], 2)); return 1;
    case C_MOVLL0: R[n] = rd(c, R[m] + R[0], 4); return 1;
    case C_MOVBSG: wr(c, c->g.gbr + d8, 1, R[0] & 0xFF); return 1;
    case C_MOVWSG: wr(c, c->g.gbr + (d8 << 1), 2, R[0] & 0xFFFF); return 1;
    case C_MOVLSG: wr(c, c->g.gbr + (d8 << 2), 4, R[0]); return 1;
    case C_MOVBLG: R[0] = sx8(rd(c, c->g.gbr + d8, 1)); return 1;
    case C_MOVWLG: R[0] = sx16(rd(c, c->g.gbr + (d8 << 1), 2)); return 1;
    case C_MOVLLG: R[0] = rd(c, c->g.gbr + (d8 << 2), 4); return 1;
    case C_SWAPB: R[n] = (R[m] & 0xFFFF0000u) | ((R[m] & 0xFF) << 8) | ((R[m] >> 8) & 0xFF); return 1;
    case C_SWAPW: R[n] = (R[m] << 16) | (R[m] >> 16); return 1;
    case C_XTRCT: R[n] = (R[m] << 16) | (R[n] >> 16); return 1;

    /* Arithmétique. */
    case C_ADD: R[n] += R[m]; return 1;
    case C_ADDI: R[n] += sx8(d8); return 1;
    case C_ADDC: { uint64_t s = (uint64_t)R[n] + R[m] + get_t(c); R[n] = (uint32_t)s; set_t(c, (unsigned)(s >> 32) & 1); return 1; }
    case C_ADDV: { uint32_t a = R[n], b = R[m], s = a + b; set_t(c, ((~(a ^ b)) & (a ^ s)) >> 31); R[n] = s; return 1; }
    case C_SUB: R[n] -= R[m]; return 1;
    case C_SUBC: { uint64_t s = (uint64_t)R[n] - R[m] - get_t(c); R[n] = (uint32_t)s; set_t(c, (unsigned)(s >> 32) & 1); return 1; }
    case C_SUBV: { uint32_t a = R[n], b = R[m], s = a - b; set_t(c, ((a ^ b) & (a ^ s)) >> 31); R[n] = s; return 1; }
    case C_NEG: R[n] = 0u - R[m]; return 1;
    case C_NEGC: { uint64_t s = (uint64_t)0 - R[m] - get_t(c); R[n] = (uint32_t)s; set_t(c, (unsigned)(s >> 32) & 1); return 1; }
    case C_CMPEQ: set_t(c, R[n] == R[m]); return 1;
    case C_CMPHS: set_t(c, R[n] >= R[m]); return 1;
    case C_CMPGE: set_t(c, (int32_t)R[n] >= (int32_t)R[m]); return 1;
    case C_CMPHI: set_t(c, R[n] > R[m]); return 1;
    case C_CMPGT: set_t(c, (int32_t)R[n] > (int32_t)R[m]); return 1;
    case C_CMPPZ: set_t(c, (int32_t)R[n] >= 0); return 1;
    case C_CMPPL: set_t(c, (int32_t)R[n] > 0); return 1;
    case C_CMPIM: set_t(c, R[0] == sx8(d8)); return 1;
    case C_CMPSTR: {
      uint32_t x = R[n] ^ R[m];
      set_t(c, !(x & 0xFF000000u) || !(x & 0x00FF0000u) || !(x & 0x0000FF00u) || !(x & 0x000000FFu));
      return 1;
    }
    case C_DT: R[n] -= 1; set_t(c, R[n] == 0); return 1;
    case C_EXTSB: R[n] = sx8(R[m]); return 1;
    case C_EXTSW: R[n] = sx16(R[m]); return 1;
    case C_EXTUB: R[n] = R[m] & 0xFF; return 1;
    case C_EXTUW: R[n] = R[m] & 0xFFFF; return 1;
    case C_DIV0S: {
      unsigned q = R[n] >> 31, mm = R[m] >> 31;
      set_bit(c, SH2REF_SR_Q, q); set_bit(c, SH2REF_SR_M, mm); set_t(c, q ^ mm);
      return 1;
    }
    case C_DIV1: {
      /* Un pas de division sans restauration. */
      const unsigned old_q = (c->g.sr & SH2REF_SR_Q) != 0, mm = (c->g.sr & SH2REF_SR_M) != 0;
      unsigned q = R[n] >> 31;
      uint32_t before;
      R[n] = (R[n] << 1) | get_t(c);
      before = R[n];
      q ^= mm;
      if (old_q == mm) { R[n] -= R[m]; q ^= (R[n] > before); }
      else { R[n] += R[m]; q ^= (R[n] < before); }
      set_bit(c, SH2REF_SR_Q, q);
      set_t(c, q == mm);
      return 1;
    }
    case C_MULL: c->g.macl = R[n] * R[m]; return 2;
    case C_MULS: c->g.macl = (uint32_t)((int32_t)(int16_t)R[n] * (int32_t)(int16_t)R[m]); return 1;
    case C_MULU: c->g.macl = (R[n] & 0xFFFF) * (R[m] & 0xFFFF); return 1;
    case C_DMULS: { int64_t p = (int64_t)(int32_t)R[n] * (int32_t)R[m]; c->g.macl = (uint32_t)p; c->g.mach = (uint32_t)((uint64_t)p >> 32); return 2; }
    case C_DMULU: { uint64_t p = (uint64_t)R[n] * R[m]; c->g.macl = (uint32_t)p; c->g.mach = (uint32_t)(p >> 32); return 2; }
    case C_MACL: {
      /* Lecture de @Rm+ d'abord, puis de @Rn+ (si m = n, deux lectures successives). */
      int32_t a, b;
      uint64_t mac, sum;
      a = (int32_t)rd(c, R[m], 4); R[m] += 4;
      b = (int32_t)rd(c, R[n], 4); R[n] += 4;
      mac = ((uint64_t)c->g.mach << 32) | c->g.macl;
      sum = mac + (uint64_t)((int64_t)a * b);
      if ((c->g.sr & SH2REF_SR_S) && sum > 0x00007FFFFFFFFFFFull && sum < 0xFFFF800000000000ull)
        sum = ((a ^ b) < 0) ? 0xFFFF800000000000ull : 0x00007FFFFFFFFFFFull; /* saturation sur 48 bits */
      c->g.mach = (uint32_t)(sum >> 32); c->g.macl = (uint32_t)sum;
      return 3;
    }
    case C_MACW: {
      int32_t a, b, p;
      a = (int16_t)rd(c, R[m], 2); R[m] += 2;
      b = (int16_t)rd(c, R[n], 2); R[n] += 2;
      p = a * b;
      if (c->g.sr & SH2REF_SR_S) {
        /* Saturation sur 32 bits dans MACL ; le bit 0 de MACH note le dépassement. */
        uint64_t sum = (uint64_t)((int64_t)(int32_t)c->g.macl + p);
        if (sum > 0x000000007FFFFFFFull && sum < 0xFFFFFFFF80000000ull) {
          c->g.mach |= 1;
          sum = (p < 0) ? 0x80000000ull : 0x7FFFFFFFull;
        }
        c->g.macl = (uint32_t)sum;
      } else {
        uint64_t mac = (((uint64_t)c->g.mach << 32) | c->g.macl) + (uint64_t)(int64_t)p;
        c->g.mach = (uint32_t)(mac >> 32); c->g.macl = (uint32_t)mac;
      }
      return 3;
    }

    /* Logique. */
    case C_AND: R[n] &= R[m]; return 1;
    case C_OR: R[n] |= R[m]; return 1;
    case C_XOR: R[n] ^= R[m]; return 1;
    case C_NOT: R[n] = ~R[m]; return 1;
    case C_TST: set_t(c, (R[n] & R[m]) == 0); return 1;
    case C_ANDI: R[0] &= d8; return 1;
    case C_ORI: R[0] |= d8; return 1;
    case C_XORI: R[0] ^= d8; return 1;
    case C_TSTI: set_t(c, (R[0] & d8) == 0); return 1;
    case C_TSTM: set_t(c, (rd(c, c->g.gbr + R[0], 1) & d8) == 0); return 3;
    case C_ANDM: { uint32_t a = c->g.gbr + R[0]; wr(c, a, 1, rd(c, a, 1) & d8); return 3; }
    case C_ORM: { uint32_t a = c->g.gbr + R[0]; wr(c, a, 1, rd(c, a, 1) | d8); return 3; }
    case C_XORM: { uint32_t a = c->g.gbr + R[0]; wr(c, a, 1, rd(c, a, 1) ^ d8); return 3; }
    case C_TAS: { uint32_t v = rd(c, R[n], 1); set_t(c, v == 0); wr(c, R[n], 1, v | 0x80); return 4; }

    /* Décalages. */
    case C_SHLL: case C_SHAL: set_t(c, R[n] >> 31); R[n] <<= 1; return 1;
    case C_SHLR: set_t(c, R[n] & 1); R[n] >>= 1; return 1;
    case C_SHAR: set_t(c, R[n] & 1); R[n] = (uint32_t)((int32_t)R[n] >> 1); return 1;
    case C_ROTL: { unsigned b = R[n] >> 31; R[n] = (R[n] << 1) | b; set_t(c, b); return 1; }
    case C_ROTR: { unsigned b = R[n] & 1; R[n] = (R[n] >> 1) | ((uint32_t)b << 31); set_t(c, b); return 1; }
    case C_ROTCL: { unsigned b = R[n] >> 31; R[n] = (R[n] << 1) | get_t(c); set_t(c, b); return 1; }
    case C_ROTCR: { unsigned b = R[n] & 1; R[n] = (R[n] >> 1) | ((uint32_t)get_t(c) << 31); set_t(c, b); return 1; }
    case C_SHLL2: R[n] <<= 2; return 1;
    case C_SHLL8: R[n] <<= 8; return 1;
    case C_SHLL16: R[n] <<= 16; return 1;
    case C_SHLR2: R[n] >>= 2; return 1;
    case C_SHLR8: R[n] >>= 8; return 1;
    case C_SHLR16: R[n] >>= 16; return 1;
    default: return 0;
  }
}

/* Branchement retardé pris : exécute la case de retard, puis saute. */
static void delayed_branch(Sh2Ref *c, uint32_t slot_addr, uint32_t target, int branch_cycles) {
  const uint16_t sop = c->fetch(c->bus, slot_addr);
  const int scls = sh2ref_class(sop);
  c->delayed = 1;
  if (sh2ref_slot_illegal(sop)) {
    /* Le PC empilé est l'adresse de destination du branchement. */
    c->event = SH2REF_EV_SLOT_ILLEGAL;
    c->cycles = -1;
    exception(c, 6, target);
    return;
  }
  if (scls == C_SLEEP) {
    /* SLEEP en case de retard : le processeur s'endort, le branchement est fait. */
    c->event = SH2REF_EV_SLEEP;
    c->cycles = branch_cycles + 3;
    c->g.pc = target;
    return;
  }
  c->cycles = branch_cycles + exec_plain(c, scls, sop, target + 2);
  c->g.pc = target;
}

void sh2ref_step(Sh2Ref *c) {
  const uint32_t pc = c->g.pc;
  const uint16_t op = c->fetch(c->bus, pc);
  const int cls = sh2ref_class(op);
  const unsigned n = (op >> 8) & 0xF;
  uint32_t target;

  c->event = SH2REF_EV_NONE;
  c->int_inhibit = 0;
  c->delayed = 0;
  c->cycles = 0;

  switch (cls) {
    case C_ILLEGAL:
      /* Le PC empilé est l'adresse de l'instruction illégale. */
      c->event = SH2REF_EV_ILLEGAL;
      c->cycles = -1;
      exception(c, 4, pc);
      return;
    case C_TRAPA:
      /* Le PC empilé est l'adresse de l'instruction qui suit TRAPA. */
      c->event = SH2REF_EV_TRAP;
      c->cycles = 8;
      exception(c, op & 0xFF, pc + 2);
      return;
    case C_SLEEP:
      c->event = SH2REF_EV_SLEEP;
      c->cycles = 3;
      return; /* le PC ne bouge pas : le processeur attend une interruption */
    case C_BT: case C_BF:
      if ((get_t(c) != 0) == (cls == C_BT)) { c->g.pc = pc + 4 + (sx8(op & 0xFF) << 1); c->cycles = 3; }
      else { c->g.pc = pc + 2; c->cycles = 1; }
      return;
    case C_BTS: case C_BFS:
      if ((get_t(c) != 0) == (cls == C_BTS)) delayed_branch(c, pc + 2, pc + 4 + (sx8(op & 0xFF) << 1), 2);
      else { c->g.pc = pc + 2; c->cycles = 1; }
      return;
    case C_BRA:
      delayed_branch(c, pc + 2, pc + 4 + (sx12(op & 0xFFF) << 1), 2);
      return;
    case C_BSR:
      c->g.pr = pc + 4;
      delayed_branch(c, pc + 2, pc + 4 + (sx12(op & 0xFFF) << 1), 2);
      return;
    case C_BRAF:
      delayed_branch(c, pc + 2, pc + 4 + c->g.r[n], 2);
      return;
    case C_BSRF:
      target = pc + 4 + c->g.r[n];
      c->g.pr = pc + 4;
      delayed_branch(c, pc + 2, target, 2);
      return;
    case C_JMP:
      delayed_branch(c, pc + 2, c->g.r[n], 2);
      return;
    case C_JSR:
      target = c->g.r[n];
      c->g.pr = pc + 4;
      delayed_branch(c, pc + 2, target, 2);
      return;
    case C_RTS:
      delayed_branch(c, pc + 2, c->g.pr, 2);
      return;
    case C_RTE:
      /* Dépile le PC puis SR ; la case de retard s'exécute avec le SR restauré. */
      target = rd(c, c->g.r[15], 4);
      c->g.r[15] += 4;
      c->g.sr = rd(c, c->g.r[15], 4) & SH2REF_SR_MASK;
      c->g.r[15] += 4;
      delayed_branch(c, pc + 2, target, 4);
      return;
    default:
      c->cycles = exec_plain(c, cls, op, pc + 4);
      c->g.pc = pc + 2;
      return;
  }
}
