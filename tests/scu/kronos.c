/* Joue des scripts d'essai de la SCU (script.h) sur la SCU de Kronos.

   scu.c et scudsp.c sont compilés tels quels ; ce fichier fournit la mémoire (RAM haute, bus A
   et B du banc de simulation), le SH-2 réduit à son masque d'interruption, et joue chaque
   opération : écriture et lecture de registre par ScuWriteLong et ScuReadLong, attente par
   ScuExec, lignes d'interruption par les fonctions ScuSend*.

     kronos <scripts.bin> <resultats.bin> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sh2core.h"
#include "memory.h"
#include "scu.h"
#include "yabause.h"
#include "script.h"

SH2_struct *MSH2 = NULL, *SSH2 = NULL;
yabsys_struct yabsys;
static SH2_struct faux_sh2;
static u8 hwram[0x100000];
static int masque, attente_niveau = -1, attente_vecteur, en_vblank;
static u32 journal[4096]; static u32 njournal;
/* Durées du programme de la simulation, en cycles du SH-2 : un tour de la boucle d'attente,
   une commande de script (mesurées sur la simulation, voir LISEZMOI.md). */
static u32 cyc_unite = 40, cyc_op = 30;

/* Les cibles du banc de simulation : bus A, chaque mot de 16 bits est une fonction de son
   adresse ; bus B, toujours 5678H ; RAM haute sur le bus C. */
static u16 mot_bus_a(u32 a) { a &= 0x03FFFFFE; return (u16)(((a >> 1) * 0x9E37u + 0x1234u) ^ (a >> 13)); }
static int en_ram_haute(u32 a) { a &= 0x07FFFFFF; return a >= 0x06000000; }
static u16 lit16(u32 a) {
  if (en_ram_haute(a)) return (u16)(hwram[a & 0xFFFFE] << 8 | hwram[(a & 0xFFFFE) + 1]);
  a &= 0x07FFFFFF;
  if (a >= 0x05A00000) return 0x5678;
  return mot_bus_a(a);
}
static void ecrit16(u32 a, u16 v) { if (en_ram_haute(a)) { hwram[a & 0xFFFFE] = (u8)(v >> 8); hwram[(a & 0xFFFFE) + 1] = (u8)v; } }
u32 FASTCALL DMAMappedMemoryReadLong(u32 a) { return (u32)lit16(a) << 16 | lit16(a + 2); }
u16 FASTCALL DMAMappedMemoryReadWord(u32 a) { return lit16(a); }
void FASTCALL DMAMappedMemoryWriteLong(u32 a, u32 v) { ecrit16(a, (u16)(v >> 16)); ecrit16(a + 2, (u16)v); }
void FASTCALL DMAMappedMemoryWriteWord(u32 a, u16 v) { ecrit16(a, v); }
void FASTCALL DMAMappedMemoryWriteByte(u32 a, u8 v) { if (en_ram_haute(a)) hwram[a & 0xFFFFF] = v; }
void SH2IntcSetIrl(SH2_struct *sh, u8 irl, u8 vec) { (void)sh; attente_niveau = irl; attente_vecteur = vec; }
void SH2WriteNotify(SH2_struct *sh, u32 a, u32 n) { (void)sh; (void)a; (void)n; }
void SH2SetCPUConcurrency(SH2_struct *sh, u8 m) { (void)sh; (void)m; }
u8 g_exact_mode = 0, g_exact_break = 0, g_bus_arb = 0;   // mode exact de l'ordonnanceur (sh2core.c) : jamais dans le banc
void SH2ExactBreak(void) { g_exact_break = 1; }
void SH2ClearCPUConcurrency(SH2_struct *sh, u8 m) { (void)sh; (void)m; }
void (*SH2CacheStateHook)(SH2_struct *) = NULL;
void SH2BusSetASR0(u32 v) { (void)v; }
void Vdp1SetDMAConcurrency(void) { }
void Vdp1ClearDMAConcurrency(void) { }
void MemStateWrite(void *p, size_t s, size_t n, void **st) { (void)p; (void)s; (void)n; (void)st; }
void MemStateRead(void *p, size_t s, size_t n, const void *st) { (void)p; (void)s; (void)n; (void)st; }
int MemStateWriteHeader(void **st, const char *nom, int v) { (void)st; (void)nom; (void)v; return 0; }
int MemStateFinishHeader(void **st, int o) { (void)st; (void)o; return 0; }

/* Le SH-2 prend l'interruption présentée si son niveau dépasse le masque. */
static void interruptions(void) {
  int garde = 0;
  while (attente_niveau > masque && garde++ < 64) {
    if (njournal < 4096) journal[njournal++] = (u32)attente_vecteur;
    attente_niveau = -1;
    ScuAcceptInterrupt(&faux_sh2);
    ScuExec(0);
  }
}

int main(int argc, char **argv) {
  if (getenv("BANC_CYC_UNITE")) cyc_unite = (u32)atoi(getenv("BANC_CYC_UNITE"));
  if (getenv("BANC_CYC_OP")) cyc_op = (u32)atoi(getenv("BANC_CYC_OP"));
  FILE *fs, *fr; u32 nmots; long n = 0;
  if (argc < 3) { fprintf(stderr, "usage : kronos <scripts.bin> <resultats.bin>\n"); return 2; }
  fs = fopen(argv[1], "rb"); fr = fopen(argv[2], "wb");
  if (!fs || !fr) { perror("fichier"); return 2; }
  ScuInit(); MSH2 = SSH2 = &faux_sh2;
  while (fread(&nmots, 4, 1, fs) == 1) {
    static u32 s[65536], res[4096]; u32 nres = 0, i = 0;
    if (nmots > 65536 || fread(s, 4, nmots, fs) != nmots) break;
    memset(hwram, 0, sizeof hwram); memset(&yabsys, 0, sizeof yabsys);
    ScuReset(1);
    ScuWriteLong(&faux_sh2, NULL, 0xA0, 0xBFFF);
    masque = 15; attente_niveau = -1; njournal = 0; en_vblank = 0;
    while (i < nmots) {
      const u32 w = s[i++], op = w >> 24, arg = w & 0xFFFFFF;
      if (op == OP_FIN) break;
      switch (op) {
        case OP_ECRIT_REG: ScuWriteLong(&faux_sh2, NULL, arg, s[i++]); break;
        case OP_LIT_REG: if (nres < 4096) res[nres++] = ScuReadLong(&faux_sh2, NULL, arg); break;
        case OP_ECRIT_MEM: { const u32 a = s[i++], v = s[i++]; ecrit16(a, (u16)(v >> 16)); ecrit16(a + 2, (u16)v); break; }
        case OP_LIT_MEM: { const u32 a = s[i++]; if (nres < 4096) res[nres++] = (u32)lit16(a) << 16 | lit16(a + 2); break; }
        case OP_ATTEND: { u32 k; for (k = 0; k < arg; k += 4) { ScuExec(4 * cyc_unite); interruptions(); } break; }
        case OP_LIGNE:
          switch (arg) {
            /* La ligne de suppression verticale est un niveau : seul un changement compte. */
            case L_VBLANK_IN: if (!en_vblank) { en_vblank = 1; ScuSendVBlankIN(); } break;
            case L_VBLANK_OUT: if (en_vblank) { en_vblank = 0; ScuSendVBlankOUT(); } break;
            case L_HBLANK_IN: ScuSendHBlankIN(); break;
            case L_SCSP: ScuSendSoundRequest(); break;
            case L_VDP1: ScuSendDrawEnd(); break;
            case L_PAD: ScuSendPadInterrupt(); break;
            case L_SMPC: ScuSendSystemManager(); break;
          }
          break;
        case OP_MASQUE: masque = (int)arg; break;
      }
      ScuExec(cyc_op);
      interruptions();
    }
    fwrite(&nres, 4, 1, fr); fwrite(res, 4, nres, fr);
    fwrite(&njournal, 4, 1, fr); fwrite(journal, 4, njournal, fr);
    n++;
  }
  fclose(fs); fclose(fr);
  fprintf(stderr, "%ld scripts joues\n", n);
  return 0;
}
