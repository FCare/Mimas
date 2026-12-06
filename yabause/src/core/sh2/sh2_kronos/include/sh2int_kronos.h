#ifndef SH2INT_KRONOS_H
#define SH2INT_KRONOS_H

#define SH2CORE_KRONOS_INTERPRETER 8
#define SH2CORE_KRONOS_DEBUG_INTERPRETER 9

typedef void (FASTCALL *opcode_func)(SH2_struct *);
typedef u16 (FASTCALL *fetchfunc)(SH2_struct *context, u32);

extern SH2Interface_struct SH2KronosInterpreter;
/* Fin de la tranche par ExecSave quand un DMA du SCU démarre en cours de tranche (sh2int.c). */
void SH2KronosInterpreterExecSaveRest(SH2_struct *context);

extern fetchfunc krfetchlist[0x1000];
extern opcode_func opcodeTable[0x10000];

/* Cache éteint, chaque instruction est lue sur le bus (docs/modernisation/CACHE_SH2.md) :
   coût en quarts de cycle selon la zone du PC, rempli par memory.c (zéro dans le banc de
   test du jeu d'instructions). Compté avant l'exécution de l'instruction. Cache allumé,
   l'instruction est supposée en cache (À FAIRE : instructions dans le cache). */
extern u8 sh2FetchQ[0x1000];
static INLINE void SH2FetchCost(SH2_struct *sh, u32 pc) {
  const u32 q = sh2FetchQ[(pc >> 16) & 0xFFF];
  if (q) {
    if (SH2AheadBlock(sh)) return;   // avance privée : la lecture sortirait sur le bus
    SH2_DMA_STALL(sh, pc);   // la lecture sort sur le bus : attend un DMA du SCU qui le tient
    if (sh->dmaStall) return;
    SH2BusWait(sh);
    { u32 qq = q;
      if (sh->isslave) qq += 6;   // esclave : SLAVE_READ_Q (sh2core.c)
      if (g_bus_arb) SH2BusClaim(sh, qq);
      SH2BusQuarters(sh, qq); }
  }
}
/* Lecture d'une instruction, avant son exécution : sur le bus quand le cache est éteint ou que
   le PC est hors de la zone cachée ; par le cache quand le cache émulé est allumé ; rien sinon
   (cache allumé sans émulation : toujours un succès). */
static INLINE void SH2InstrFetch(SH2_struct *sh, u32 pc) {
  if (!sh->cacheCE || (pc >> 29) != 0) SH2FetchCost(sh, pc);
  else if (sh->cacheOn) SH2CacheFetch(sh, pc);
}


#endif
