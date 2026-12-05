/* Second avis du banc de la SCU : le moteur de DMA de Mednafen, compilé tel quel (voir
   adapte.py), joue les scripts de DMA. Il ne connaît que les registres des trois niveaux de
   DMA, la RAM haute et les bus A et B du banc ; les autres lectures rendent 0. Sert à vérifier
   que la SCU de Kronos, qui reprend ce moteur, donne les mêmes adresses et la même mémoire.

     mednafen <scripts.bin> <resultats.bin> */
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "../script.h"
typedef uint8_t uint8; typedef uint16_t uint16; typedef uint32_t uint32; typedef uint64_t uint64;
typedef int8_t int8; typedef int16_t int16; typedef int32_t int32; typedef int32_t sscpu_timestamp_t;
#define INLINE inline
#define NO_INLINE
#define MDFN_UNLIKELY(x) (x)
#define MDFN_LIKELY(x) (x)
#define SS_DBG(...) ((void)0)
#define SS_DBGTI(...) ((void)0)

static uint8 WorkRAMH[0x100000];
static uint16 mot_bus_a(uint32 a) { a &= 0x03FFFFFE; return (uint16)(((a >> 1) * 0x9E37u + 0x1234u) ^ (a >> 13)); }
#include "mednafen_dma.inc"

static void joue(DMALevelS *d, int niveau, bool indirect) {
  d->Active = 0; d->FinalTransfer = true; d->TableReadFunc = NULL; d->Indirect = indirect;
  if (indirect) {
    d->CurTableAddr = d->StartWriteAddr & 0x07FFFFFC;
    const int tb = AddressToBus(d->CurTableAddr);
    if (tb >= 0) { d->TableReadFunc = rftab[tb]; if (NextIndirect(d)) d->Active = 1; }
  } else if (StartDMATransfer(d, d->StartReadAddr, d->StartWriteAddr, !d->StartByteCount ? (niveau ? 0x1000 : 0x100000) : d->StartByteCount))
    d->Active = 1;
  SCU_DMA_TimeCounter = 0; SCU_DMA_RunUntil = 0x7FFFFFFF;
  while (d->Active > 0) UpdateDMAInner(d);
}

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  FILE *fs = fopen(argv[1], "rb"), *fr = fopen(argv[2], "wb"); uint32 nmots;
  if (!fs || !fr) return 2;
  while (fread(&nmots, 4, 1, fs) == 1) {
    static uint32 s[65536], res[4096]; uint32 nres = 0, i = 0, zero = 0, md[3] = {0, 0, 0};
    if (nmots > 65536 || fread(s, 4, nmots, fs) != nmots) break;
    memset(WorkRAMH, 0, sizeof WorkRAMH); memset(DMALevel, 0, sizeof DMALevel);
    while (i < nmots) {
      const uint32 w = s[i++], op = w >> 24, arg = w & 0xFFFFFF;
      if (op == OP_FIN) break;
      if (op == OP_ECRIT_REG) {
        const uint32 v = s[i++];
        if (arg < 0x60) {
          DMALevelS *d = &DMALevel[arg >> 5];
          switch (arg & 0x1F) {
            case 0x00: d->StartReadAddr = v & 0x07FFFFFF; break;
            case 0x04: d->StartWriteAddr = v & 0x07FFFFFF; break;
            case 0x08: d->StartByteCount = v & ((arg >> 5) ? 0xFFF : 0xFFFFF); break;
            case 0x0C: d->ReadAdd = (v >> 8) & 1; d->WriteAdd = v & 7; break;
            case 0x14: md[arg >> 5] = v; d->ReadUpdate = (v >> 16) & 1; d->WriteUpdate = (v >> 8) & 1; break;
            case 0x10: if ((v & 0x101) == 0x101 && (md[arg >> 5] & 7) == 7) joue(d, arg >> 5, (md[arg >> 5] >> 24) & 1); break;
          }
        }
      } else if (op == OP_LIT_REG) {
        uint32 v = 0;
        if (arg < 0x60 && (arg & 0x1F) == 0) v = DMALevel[arg >> 5].StartReadAddr;
        if (arg < 0x60 && (arg & 0x1F) == 4) v = DMALevel[arg >> 5].StartWriteAddr;
        if (nres < 4096) res[nres++] = v;
      } else if (op == OP_ECRIT_MEM) {
        const uint32 a = s[i++], v = s[i++];
        if ((a & 0x07000000) == 0x06000000) for (int b = 0; b < 4; b++) WorkRAMH[(a + b) & 0xFFFFF] = (uint8)(v >> (24 - 8 * b));
      } else if (op == OP_LIT_MEM) {
        const uint32 a = s[i++]; uint32 v = 0;
        for (int b = 0; b < 4; b++) v = v << 8 | WorkRAMH[(a + b) & 0xFFFFF];
        if (nres < 4096) res[nres++] = v;
      }
    }
    fwrite(&nres, 4, 1, fr); fwrite(res, 4, nres, fr); fwrite(&zero, 4, 1, fr);
  }
  fclose(fs); fclose(fr);
  return 0;
}
