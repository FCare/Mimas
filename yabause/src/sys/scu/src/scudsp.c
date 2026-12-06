/*  DSP de la SCU.

    Écrit d'après le manuel de la SCU (ST-097-R5-072694, chapitre 4) et aligné sur le cœur
    MiSTer (rtl/Saturn/SCU/DSP.sv), puis sur Mednafen quand les deux sont d'accord. Le
    comportement est vérifié par tests/scu-dsp (modèle de référence validé au cycle près
    contre le DSP de MiSTer simulé).

    Le matériel lit une instruction d'avance : IC est l'instruction qui va s'exécuter, PC
    pointe déjà sur la suivante. Un saut ne change que PC, l'instruction déjà lue s'exécute
    donc encore (case de retard). Le DSP exécute une instruction tous les deux cycles du SH-2.

    Chaque mot de programme est décodé une fois, à son écriture en RAM de programme.

    Le DMA du DSP est fait d'un coup au lancement, puis T0 reste levé le temps qu'il aurait
    pris. C'est exact tant que le programme ne touche pas à ce que le DMA utilise : s'il y
    touche (banque de RAM du transfert, RA0, WA0, autre DMA), le matériel le fait attendre
    la fin du transfert, et on fait de même. */

#include <string.h>
#include "scu.h"
#include "memory.h"
#include "debug.h"

extern scudspregs_struct *ScuDsp;

#define M48 0xFFFFFFFFFFFFull

enum { K_NOP, K_OP, K_MVI, K_DMA, K_JMP, K_BTM, K_LPS, K_END };
enum { D_RIEN, D_RX, D_P, D_RA0, D_WA0, D_LOP, D_TOP, D_PC };
enum { S_UN, S_IMM, S_ALUL, S_ALUH, S_RAM };

typedef struct {
  u8 classe;
  u8 cond;          // bits 25..19 si l'instruction est conditionnelle, 0 sinon
  u8 alu;
  u8 xb, xinc, xrx, xp;       // bus X : banque, incrément de CT, charge RX, P (1 : RX*RY, 2 : bus)
  u8 yb, yinc, yry, yac;      // bus Y : banque, incrément de CT, charge RY, AC (1 : 0, 2 : ALU, 3 : bus)
  u8 dsrc, dsb;               // bus D1 : source, banque lue
  u8 ddst;                    // registre écrit par D1
  u8 dramw, dctw;             // banque écrite, pointeur CT écrit (masques)
  u8 dramb, dctb;             // les mêmes, en numéro de banque
  u8 dinc;                    // incréments de CT dus à D1 (sauf conflit sur RX)
  u8 ctmaj;                   // l'instruction modifie un pointeur CT
  u8 sort;                    // END ou DMA : la boucle rapide s'arrête après elle
  u8 dcti, ddcti;             // incréments de CT demandés par la source et par la destination
  u8 lu;                      // banques lues par X, Y et D1
  u8 touche;                  // banques dont dépend l'instruction (attente si un DMA s'en sert)
  u8 attend;                  // attend toujours la fin d'un DMA en cours (DMA, RA0, WA0)
  u8 mdir, mram, mcntm, mcnts, mcti;   // DMA
  u32 imm;
} ScuDspDec;

static ScuDspDec dec[256];
static ScuDspDec dec_ic;      // décodage de IC quand il ne vient plus de dec[PC-1]
static const ScuDspDec *cur;  // décodage de IC

static void decode_champs(u32 ic, ScuDspDec *d) {
  memset(d, 0, sizeof *d);
  switch (ic >> 28) {
    case 0: case 1: case 2: case 3: {
      const u32 xop = (ic >> 23) & 7, yop = (ic >> 17) & 7, dop = (ic >> 12) & 3;
      d->alu = (ic >> 26) & 15;
      d->xb = (ic >> 20) & 3; d->yb = (ic >> 14) & 3;
      d->xrx = (xop >> 2) & 1;
      d->xp = (xop & 2) ? ((xop & 1) ? 2 : 1) : 0;
      if (xop >= 3) { d->lu |= 1 << d->xb; d->xinc = ((ic >> 22) & 1) << d->xb; }
      d->yry = (yop >> 2) & 1;
      d->yac = yop & 3;
      if (yop >= 3) { d->lu |= 1 << d->yb; d->yinc = ((ic >> 16) & 1) << d->yb; }
      d->dsrc = S_UN;
      if (dop == 1) { d->dsrc = S_IMM; d->imm = (u32)(s32)(s8)ic; }
      else if (dop == 3) {
        const u32 s = ic & 15;
        if (s == 9) d->dsrc = S_ALUL;
        else if (s == 10) d->dsrc = S_ALUH;
        else if (!(s & 8)) { d->dsrc = S_RAM; d->dsb = s & 3; d->lu |= 1 << (s & 3); if (s & 4) d->dcti = 1 << (s & 3); }
      }
      if (dop & 1) {
        const u32 dst = (ic >> 8) & 15;
        switch (dst) {
          case 0: case 1: case 2: case 3: d->dramw = 1 << dst; d->ddcti = 1 << dst; break;
          case 4: d->ddst = D_RX; break;
          case 5: d->ddst = D_P; break;
          case 6: d->ddst = D_RA0; break;
          case 7: d->ddst = D_WA0; break;
          case 10: d->ddst = D_LOP; break;
          case 11: d->ddst = D_TOP; break;
          case 12: case 13: case 14: case 15: d->dctw = 1 << (dst - 12); break;
          default: break;
        }
      }
      d->touche = d->lu | d->dramw | d->dctw | d->xinc | d->yinc | d->dcti;
      d->attend = d->ddst == D_RA0 || d->ddst == D_WA0;
      if (!d->alu && !d->xrx && !d->xp && !d->xinc && !d->yry && !d->yac && !d->yinc && !(dop & 1)) d->classe = K_NOP;
      else d->classe = K_OP;
      break;
    }
    case 8: case 9: case 10: case 11: {
      const u32 dst = (ic >> 26) & 15;
      d->classe = K_MVI;
      d->dsrc = S_IMM;
      if (ic & 0x02000000u) { d->cond = (ic >> 19) & 0x7F; d->imm = (u32)((s32)(ic << 13) >> 13); }
      else d->imm = (u32)((s32)(ic << 7) >> 7);
      switch (dst) {
        case 0: case 1: case 2: case 3: d->dramw = 1 << dst; d->dcti = 1 << dst; break;
        case 4: d->ddst = D_RX; break;
        case 5: d->ddst = D_P; break;
        case 6: d->ddst = D_RA0; break;
        case 7: d->ddst = D_WA0; break;
        case 10: d->ddst = D_LOP; break;
        case 12: d->ddst = D_PC; break;
        default: d->classe = K_NOP; break;
      }
      d->touche = d->dramw;
      d->attend = d->ddst == D_RA0 || d->ddst == D_WA0;
      break;
    }
    case 12:
      d->classe = K_DMA;
      d->mdir = (ic >> 12) & 1; d->mram = (ic >> 8) & 7;
      d->mcntm = (ic >> 13) & 1; d->mcnts = ic & 3;
      if (d->mcntm && (ic & 4)) d->mcti = 1 << (ic & 3);
      d->imm = ic;
      d->attend = 1;
      break;
    case 13:
      d->classe = K_JMP;
      if (ic & 0x02000000u) d->cond = (ic >> 19) & 0x7F;
      d->imm = ic & 0xFF;
      break;
    case 14: d->classe = (ic & 0x08000000u) ? K_LPS : K_BTM; break;
    case 15: d->classe = K_END; d->imm = (ic >> 27) & 1; break;
    default: d->classe = K_NOP; break;
  }
}

static void decode(u32 ic, ScuDspDec *d) {
  int i;
  decode_champs(ic, d);
  for (i = 0; i < 4; i++) { if (d->dramw & (1 << i)) d->dramb = (u8)i; if (d->dctw & (1 << i)) d->dctb = (u8)i; }
  // D1 avance le pointeur de sa source, sauf si la destination est la même banque ; il avance
  // celui de sa destination, sauf si cette banque est lue dans la même instruction.
  d->dinc = (d->dcti & ~d->ddcti) | (d->ddcti & ~d->lu);
  d->ctmaj = (d->xinc | d->yinc | d->dinc | d->dctw | d->dcti | d->ddcti) != 0;
  d->sort = d->classe == K_END || d->classe == K_DMA;
}

void ScuDspDecodeAll(void) {
  int i;
  for (i = 0; i < 256; i++) decode(ScuDsp->ProgramRam[i], &dec[i]);
  if (ScuDsp->ic_latch) { decode(ScuDsp->IC, &dec_ic); cur = &dec_ic; }
  else cur = &dec[ScuDsp->ic_adr];
}

/* Écrit un mot de programme. Si IC en venait, IC garde l'ancienne instruction. */
static INLINE void ecrit_programme(scudspregs_struct *s, u8 adr, u32 val) {
  if (!s->ic_latch && s->ic_adr == adr) { dec_ic = dec[adr]; cur = &dec_ic; s->ic_latch = 1; }
  s->ProgramRam[adr] = val;
  decode(val, &dec[adr]);
}

static INLINE void ic_zero(scudspregs_struct *s) {
  s->IC = 0;
  memset(&dec_ic, 0, sizeof dec_ic);
  cur = &dec_ic;
  s->ic_latch = 1;
}

static INLINE void lit_suivante(scudspregs_struct *s) {
  s->IC = s->ProgramRam[s->PC];
  cur = &dec[s->PC];
  s->ic_adr = s->PC;
  s->ic_latch = 0;
}

/* Condition : bit 5 = sens, bits 3..0 = T0, C, S, Z. Sens 1 : vraie si l'un des drapeaux
   désignés est à 1 ; sens 0 : vraie si tous sont à 0. */
static INLINE int condition(const scudspregs_struct *s, u32 c) {
  const u32 f = (u32)s->fZ | (u32)s->fS << 1 | (u32)s->fC << 2 | (u32)s->fT0 << 3;
  return ((c & f & 15) != 0) == ((c >> 5) & 1);
}

//////////////////////////////////////////////////////////////////////////////
// DMA

static INLINE int bus_de(u32 adr) {
  if (adr >= 0x06000000) return 2;                       // bus C : RAM haute
  if (adr >= 0x05A00000) return 1;                       // bus B
  return 0;                                              // bus A
}

static void range_programme(scudspregs_struct *s) {
  u32 i;
  for (i = 0; i < s->dma_prg_count; i++) { ecrit_programme(s, s->PC, s->dma_prg_buf[i & 0xFF]); s->PC++; }
  s->dma_prg_count = 0;
}

static void fin_dma(scudspregs_struct *s) {
  if (s->dma_prg) {
    // PROVISOIRE : sans MVI vers PC juste après l'instruction de DMA, le matériel range les
    // mots au fil du transfert, là où PC se trouve à chaque mot ; ici, tous à la fin.
    range_programme(s);
    s->PC = s->TOP;
  }
  s->fT0 = 0; s->paused = 0; s->dma_prg = 0; s->dma_reste = 0;
}

/* Lance le DMA de l'instruction ic ; les pointeurs CT sont déjà à jour. */
static void lance_dma(scudspregs_struct *s, const ScuDspDec *d, u32 compte) {
  const u32 add = (d->imm >> 15) & 7, hold = (d->imm >> 14) & 1;
  const int k = d->mram & 3;
  u32 i, cout;
  s->fT0 = 1; s->dma_bank = (u8)k; s->dma_prg = 0; s->dma_prg_count = 0;
  s->dma_add = (u8)add; s->dma_hold = (u8)hold;
  if (!d->mdir) {
    // D0 vers la RAM de données ou de programme
    u32 ra = s->RA0B & 0x07FFFFFF;
    const int bus = bus_de(ra);
    const u32 pas = (add && (bus == 1 || (add & 2))) ? 4 : 0;
    cout = bus == 2 ? 1 : 2;
    for (i = 0; i < compte; i++) {
      const u32 v = DMAMappedMemoryReadLong(ra);
      ra = (ra + pas) & 0x07FFFFFF;
      if (d->mram < 4) { s->MD[k][s->CT[k]] = v; s->CT[k] = (s->CT[k] + 1) & 0x3F; }
      else if (d->mram == 4) s->dma_prg_buf[s->dma_prg_count++ & 0xFF] = v;
    }
    if (d->mram == 4) s->dma_prg = 1;
    if (!hold) s->RA0B = (add & 2) ? ra : ((s->RA0B + 4) & 0x07FFFFFF);
  } else {
    // RAM de données vers D0
    u32 wa = s->WA0B & 0x07FFFFFF, avant = wa;
    const int bus = bus_de(wa);
    cout = bus == 2 ? 1 : 2;
    for (i = 0; i < compte; i++) {
      // Sources 4 à 7 : la banque désignée par les deux bits bas est relue sans avancer.
      const u32 v = s->MD[k][s->CT[k]];
      if (d->mram < 4) s->CT[k] = (s->CT[k] + 1) & 0x3F;
      avant = wa;
      if (bus == 1) {
        DMAMappedMemoryWriteWord(wa, (u16)(v >> 16));
        if (add) wa = (wa + (1u << add)) & 0x07FFFFFF;
        DMAMappedMemoryWriteWord(wa, (u16)v);
        if (add) wa = (wa + (1u << add)) & 0x07FFFFFF;
      } else if (bus == 2) {
        DMAMappedMemoryWriteLong(wa & ~3u, v);
        SH2WriteNotify(NULL, wa & ~3u, 4);   // RAM haute : le code décodé du SH-2 doit suivre
        if (add) wa = (wa + (1u << add)) & 0x07FFFFFF;
      } else {
        DMAMappedMemoryWriteLong(wa & ~3u, v);
        if (add) wa = (wa + 4) & 0x07FFFFFF;
      }
    }
    // PROVISOIRE : valeur finale de WA0 d'après SCU.sv du cœur MiSTer (l'adresse du dernier
    // mot, plus 4) ; à confirmer par la simulation de la SCU entière.
    if (!hold) s->WA0B = (avant + 4) & 0x07FFFFFF;
  }
  // PROVISOIRE : durée du transfert, à caler sur la SCU du cœur MiSTer.
  s->dma_reste = (s32)(2 + compte * cout);
}

//////////////////////////////////////////////////////////////////////////////
// Une instruction

/* Exécute l'instruction décodée d ; pc est le pointeur de lecture (l'adresse de la
   suivante). Rend le nouveau pointeur de lecture. *pris : un MVI vers PC a eu lieu. */
static INLINE u8 execute(scudspregs_struct *s, const ScuDspDec *d, const u8 pc, int *pris) {
  u8 npc = pc + 1;
  const u16 lop0 = s->LOP;

  if (s->lps_exe && d->classe != K_LPS) {
    if (lop0) npc = pc; else s->lps_exe = 0;
    s->LOP = (lop0 - 1) & 0xFFF;
  }

  switch (d->classe) {
    case K_NOP:
      break;

    case K_MVI:
      if (d->cond && !condition(s, d->cond)) break;
      /* fall through */
    case K_OP: {
      const u64 ac = (u64)s->AC.all, p = (u64)s->P.all;
      const u32 al = (u32)ac, pl = (u32)p;
      u64 alu_q = ac;
      u32 xbus, ybus, d1;

      if (d->alu) {
        const u64 haut = ac & ~0xFFFFFFFFull;
        u64 t; u32 r; int c = 0;
        switch (d->alu) {
          case 1: r = al & pl; goto logique;
          case 2: r = al | pl; goto logique;
          case 3: r = al ^ pl; goto logique;
          case 4:
            t = (u64)al + pl; r = (u32)t; c = (int)(t >> 32) & 1;
            s->fV |= ((~(al ^ pl)) & (al ^ r)) >> 31;
            goto logique;
          case 5:
            t = (u64)al - pl; r = (u32)t; c = (int)(t >> 32) & 1;
            s->fV |= ((al ^ pl) & (al ^ r)) >> 31;
            goto logique;
          case 6:
            t = ac + p;
            alu_q = t & M48;
            s->fC = (u8)((t >> 48) & 1); s->fS = (u8)((t >> 47) & 1); s->fZ = alu_q == 0;
            s->fV |= (u8)((((~(ac ^ p)) & (ac ^ t)) >> 47) & 1);
            break;
          case 8: c = al & 1; r = (u32)((s32)al >> 1); goto logique;
          case 9: c = al & 1; r = (al >> 1) | (al << 31); goto logique;
          case 10: c = al >> 31; r = al << 1; goto logique;
          case 11: c = al >> 31; r = (al << 1) | (al >> 31); goto logique;
          case 15: c = (al >> 24) & 1; r = (al << 8) | (al >> 24); goto logique;
          default: break;                       // 7, 12, 13, 14 : aucun effet
          logique:
            alu_q = haut | r;
            s->fC = (u8)c; s->fS = (u8)(r >> 31); s->fZ = r == 0;
            break;
        }
      }

      // Toutes les lectures de RAM se font aux pointeurs CT d'avant l'instruction.
      xbus = s->MD[d->xb][s->CT[d->xb]];
      ybus = s->MD[d->yb][s->CT[d->yb]];
      switch (d->dsrc) {
        case S_IMM: d1 = d->imm; break;
        case S_ALUL: d1 = (u32)alu_q; break;
        case S_ALUH: d1 = (u32)(alu_q >> 16); break;
        case S_RAM: d1 = s->MD[d->dsb][s->CT[d->dsb]]; break;
        default: d1 = 0xFFFFFFFF; break;
      }

      // Le bus X l'emporte sur le bus D1 pour RX et pour P.
      {
        const s32 rx = s->RX, ry = s->RY;
        if (d->xrx) s->RX = (s32)xbus; else if (d->ddst == D_RX) s->RX = (s32)d1;
        if (d->yry) s->RY = (s32)ybus;
        switch (d->yac) {
          case 1: s->AC.all = 0; break;
          case 2: s->AC.all = (s64)alu_q; break;
          case 3: s->AC.all = (s64)((u64)(s64)(s32)ybus & M48); break;
          default: break;
        }
        if (d->xp == 1) s->P.all = (s64)((u64)((s64)rx * (s64)ry) & M48);
        else if (d->xp == 2) s->P.all = (s64)((u64)(s64)(s32)xbus & M48);
        else if (d->ddst == D_P) s->P.all = (s64)((u64)(s64)(s32)d1 & M48);
      }

      // Écriture en RAM au pointeur d'avant, puis pointeurs CT. Une écriture de RX par X et
      // par D1 à la fois bloque les incréments demandés par D1.
      if (d->dramw) s->MD[d->dramb][s->CT[d->dramb]] = d1;
      if (d->ctmaj) {
        u8 inc = d->xinc | d->yinc;
        if (!(d->xrx && d->ddst == D_RX)) inc |= d->dinc;
        if (inc & 1) s->CT[0] = (s->CT[0] + 1) & 0x3F;
        if (inc & 2) s->CT[1] = (s->CT[1] + 1) & 0x3F;
        if (inc & 4) s->CT[2] = (s->CT[2] + 1) & 0x3F;
        if (inc & 8) s->CT[3] = (s->CT[3] + 1) & 0x3F;
        if (d->dctw) s->CT[d->dctb] = d1 & 0x3F;
      }
      switch (d->ddst) {
        case D_RA0: s->RA0B = (d1 << 2) & 0x07FFFFFF; break;
        case D_WA0: s->WA0B = (d1 << 2) & 0x07FFFFFF; break;
        case D_LOP: s->LOP = d1 & 0xFFF; break;
        case D_TOP: s->TOP = (u8)d1; break;
        case D_PC: npc = (u8)d1; s->TOP = pc; *pris = 1; break;
        default: break;
      }
      break;
    }

    case K_JMP:
      if (!d->cond || condition(s, d->cond)) npc = (u8)d->imm;
      break;

    case K_BTM:
      if (lop0) npc = s->TOP;
      s->LOP = (lop0 - 1) & 0xFFF;
      break;

    case K_LPS:
      if (lop0) { s->lps_exe = 1; npc = pc; }
      s->LOP = (lop0 - 1) & 0xFFF;
      break;

    case K_DMA: {
      u32 compte = d->mcntm ? (s->MD[d->mcnts][s->CT[d->mcnts]] & 0xFF) : (d->imm & 0xFF);
      int i;
      if (!compte) compte = 256;
      for (i = 0; i < 4; i++) if (d->mcti & (1 << i)) s->CT[i] = (s->CT[i] + 1) & 0x3F;
      lance_dma(s, d, compte);
      break;
    }

    case K_END:
      s->fEX = 0;
      if (d->imm) { s->fE = 1; ScuSendDSPEnd(); }
      break;
  }

  return npc;
}

/* Un cycle du DSP, cas général. */
static void pas(scudspregs_struct *s) {
  const ScuDspDec *d = cur;
  int pris = 0;
  const u8 npc = execute(s, d, s->PC, &pris);
  // Lecture de l'instruction suivante, puis avance de PC.
  lit_suivante(s);
  s->PC = npc;
  s->fES = 0;
  // Chargement de programme suivi de MVI vers PC : le programme s'arrête jusqu'à la fin du
  // transfert, les mots sont rangés à partir du nouveau PC, puis PC reprend à TOP.
  if (pris && s->fT0 && s->dma_prg) {
    s->paused = 1;
    ic_zero(s);
  }
}

/* Jusqu'à n cycles d'affilée dans le cas courant : programme lancé, pas de DMA en cours,
   instruction en cours venue de la RAM de programme. L'adresse de l'instruction en cours et
   le pointeur de lecture restent dans des registres de la machine hôte. Rend les cycles
   non consommés ; s'arrête après un END ou un lancement de DMA. */
static u32 rafale(scudspregs_struct *s, u32 n) {
  const ScuDspDec *d = cur;
  u8 pc = s->PC, adr = s->ic_adr;
  int pris = 0;
  s->fES = 0;
  do {
    const u8 npc = execute(s, d, pc, &pris);
    const int sort = d->sort;
    adr = pc; d = &dec[pc]; pc = npc;
    n--;
    if (sort) break;
  } while (n);
  s->PC = pc; s->ic_adr = adr; s->IC = s->ProgramRam[adr]; cur = d;
  return n;
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspRun(u32 sh2_cycles) {
  scudspregs_struct *s = ScuDsp;
  u32 n = sh2_cycles + s->demi_cycle;
  int fait = 0;   // un pas ou une attente de DMA a eu lieu pendant cet appel
  s->demi_cycle = n & 1;
  n >>= 1;
  while (n) {
    const int marche = (s->fEX || s->fES) && !s->fEP;
    if (s->fT0) {
      // Un DMA est en cours : il se termine dans dma_reste cycles. Le programme attend s'il
      // est arrêté ou si son instruction touche à ce dont le transfert se sert.
      int attend = !marche || s->paused;
      if (!attend && (cur->attend || (cur->touche & (1 << s->dma_bank))))
        attend = !(cur->classe == K_MVI && cur->cond && !condition(s, cur->cond));   // un MVI non pris ne touche à rien
      if (attend) {
        const u32 saut = (u32)s->dma_reste < n ? (u32)s->dma_reste : n;
        n -= saut; s->dma_reste -= (s32)saut; fait = 1;
        if (s->dma_reste <= 0) fin_dma(s);
        continue;
      }
      pas(s); fait = 1;
      n--;
      if (s->fT0 && --s->dma_reste <= 0) fin_dma(s);
      continue;
    }
    if (!marche) {
      /* Le DSP s'est arrêté (fin de programme, fin du DMA programme arrêté) pendant cet appel : la
         SCU ne l'appelle plus ensuite, et appelée cycle par cycle (ordonnanceur à un cycle) elle
         aurait laissé le demi-cycle à zéro au pas qui l'arrête. Le reste de la tranche ne compte
         pas : ScuExec(a) puis ScuExec(b) donne alors la même chose que ScuExec(a + b) (mode exact,
         docs/BUS_CYCLE_ETAPE_D.md ; Burning Rangers divergeait à l'image 344). */
      if (fait) s->demi_cycle = 0;
      return;
    }
    if (s->fEX && !s->ic_latch) n = rafale(s, n);
    else { pas(s); n--; }
    fait = 1;
  }
}

void ScuDspReset(void) {
  scudspregs_struct *s = ScuDsp;
  s->AC.all = 0; s->P.all = 0; s->RX = 0; s->RY = 0;
  memset(s->CT, 0, 4);
  s->PC = 0; s->TOP = 0; s->LOP = 0;
  s->fS = s->fZ = s->fC = s->fV = s->fE = 0;
  s->fEX = s->fEP = s->fES = s->fLE = s->fT0 = 0;
  s->paused = s->lps_exe = s->dma_prg = 0;
  s->dma_reste = 0; s->dma_prg_count = 0; s->demi_cycle = 0;
  s->ProgControlPort.all = 0;
  s->DataRamPage = 0; s->DataRamReadAddress = 0;
  ScuDspDecodeAll();
  ic_zero(s);
}

/* Reprise d'une sauvegarde d'avant la réécriture : PC désignait la prochaine instruction
   exécutée, les drapeaux étaient dans ProgControlPort, un saut pris attendait dans jmpaddr. */
void ScuDspFromOldState(void) {
  scudspregs_struct *s = ScuDsp;
  const u8 pc = s->PC;
  s->fS = s->ProgControlPort.part.S; s->fZ = s->ProgControlPort.part.Z; s->fC = s->ProgControlPort.part.C;
  s->fV = s->ProgControlPort.part.V; s->fE = s->ProgControlPort.part.E; s->fEX = s->ProgControlPort.part.EX;
  s->fEP = s->ProgControlPort.part.EP; s->fES = 0; s->fLE = s->ProgControlPort.part.LE; s->fT0 = 0;
  s->paused = s->lps_exe = s->dma_prg = 0; s->dma_reste = 0; s->dma_prg_count = 0; s->demi_cycle = 0;
  s->AC.all &= (s64)M48; s->P.all &= (s64)M48;
  s->LOP &= 0xFFF;
  s->CT[0] &= 0x3F; s->CT[1] &= 0x3F; s->CT[2] &= 0x3F; s->CT[3] &= 0x3F;
  s->RA0B = (s->RA0 << 2) & 0x07FFFFFF; s->WA0B = (s->WA0 << 2) & 0x07FFFFFF;
  s->IC = s->ProgramRam[pc];
  s->PC = (s->jmpaddr != (s32)0xFFFFFFFF && s->delayed) ? (u8)s->jmpaddr : (u8)(pc + 1);
  s->jmpaddr = (s32)0xFFFFFFFF; s->delayed = 0;
  s->ic_latch = 1;
  ScuDspDecodeAll();
}

/* Tient à jour les champs lus par le débogueur. */
void ScuDspSyncPublic(void) {
  scudspregs_struct *s = ScuDsp;
  s->ProgControlPort.part.S = s->fS; s->ProgControlPort.part.Z = s->fZ; s->ProgControlPort.part.C = s->fC;
  s->ProgControlPort.part.V = s->fV; s->ProgControlPort.part.E = s->fE; s->ProgControlPort.part.EX = s->fEX;
  s->ProgControlPort.part.EP = s->fEP; s->ProgControlPort.part.ES = s->fES; s->ProgControlPort.part.LE = s->fLE;
  s->ProgControlPort.part.T0 = s->fT0; s->ProgControlPort.part.P = s->PC;
  s->RA0 = s->RA0B >> 2; s->WA0 = s->WA0B >> 2;
}

//////////////////////////////////////////////////////////////////////////////
// Ports 25FE0080 à 25FE008C

u32 ScuDspReadPort(u32 addr) {
  scudspregs_struct *s = ScuDsp;
  const int marche = (s->fEX || s->fES) && !s->fEP && !s->paused;
  u32 v;
  switch (addr) {
    case 0x80:
      v = (u32)s->fT0 << 23 | (u32)s->fS << 22 | (u32)s->fZ << 21 | (u32)s->fC << 20 | (u32)s->fV << 19 |
          (u32)s->fE << 18 | (u32)(s->fEX && !s->fEP) << 16 | s->PC;
      s->fV = 0; s->fE = 0;      // la lecture efface V et E
      return v;
    case 0x8C: {
      const int b = s->DataRamPage & 3;
      v = (!s->fEX || s->fEP) ? s->MD[b][(marche || s->fT0) ? s->CT[b] : (s->DataRamReadAddress & 0x3F)] : 0xFFFFFFFF;
      if (++s->DataRamReadAddress > 0x3F) { s->DataRamReadAddress = 0; s->DataRamPage = (s->DataRamPage + 1) & 3; }
      return v;
    }
    default: return 0;
  }
}

void ScuDspWritePort(u32 addr, u32 val) {
  scudspregs_struct *s = ScuDsp;
  const int marche = (s->fEX || s->fES) && !s->fEP && !s->paused;
  switch (addr) {
    case 0x80: {
      const int ex = s->fEX;
      if (val & 0x02000000) s->fEP = 1;
      else if (val & 0x04000000) s->fEP = 0;
      else {
        if (!ex && (val & 0x10000)) s->fEX = 1;
        else if (ex && !(val & 0x10000)) s->fEX = 0;
        if (!ex && (val & 0x20000)) s->fES = 1;
      }
      if (val & 0x8000) {
        s->fLE = 1;
        if (!ex) {
          // Chargement de PC : l'instruction déjà lue est abandonnée, un DMA en cours aussi.
          s->PC = (u8)val;
          ic_zero(s);
          s->fT0 = 0; s->paused = 0; s->dma_prg = 0; s->dma_prg_count = 0; s->dma_reste = 0;
        }
      }
      break;
    }
    case 0x84:
      if (!marche && !s->fT0) ecrit_programme(s, s->PC, val);
      if (!s->fEX) s->PC++;
      break;
    case 0x88:
      s->DataRamPage = (val >> 6) & 3;
      s->DataRamReadAddress = val & 0x3F;
      break;
    case 0x8C: {
      const int b = s->DataRamPage & 3;
      if (!marche) s->MD[b][s->fT0 ? s->CT[b] : (s->DataRamReadAddress & 0x3F)] = val;
      if (++s->DataRamReadAddress > 0x3F) { s->DataRamReadAddress = 0; s->DataRamPage = (s->DataRamPage + 1) & 3; }
      break;
    }
    default: break;
  }
}
