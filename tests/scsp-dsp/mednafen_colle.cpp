// DSP du SCSP de Mednafen, pour le banc : la classe est réduite à ce que RunDSP utilise.
#include <stdint.h>
#include <string.h>
#include <algorithm>
typedef uint8_t uint8; typedef uint16_t uint16; typedef uint32_t uint32; typedef uint64_t uint64;
typedef int16_t int16; typedef int32_t int32; typedef int64_t int64;
#define INLINE inline
#define MDFN_HIDE
#define SS_DBG(...) ((void)0)
#define sign_x_to_s32(n, v) ((int32)((uint32)(v) << (32 - (n))) >> (32 - (n)))
static inline unsigned MDFN_lzcount32(uint32 v) { return v ? __builtin_clz(v) : 32; }
struct SS_SCSP {
  uint16 EXTS[2];
  uint8 RBP, RBL;
  struct {
    uint64 MPROG[0x80]; uint32 TEMP[0x80]; uint32 MEMS[0x20]; uint16 COEF[64]; uint16 MADRS[32];
    uint32 MIXS[0x10]; uint16 EFREG[0x10];
    uint32 INPUTS, SFT_REG; uint16 FRC_REG; uint32 Y_REG; uint16 ADRS_REG; uint16 MDEC_CT;
    uint32 RWAddr; bool WritePending; uint16 WriteValue; uint8 ReadPending; uint32 ReadValue; bool MPROG_Dirty;
  } DSP;
  uint16 RAM[262144 * 2];
  void RunDSP(void);
};
#include "mednafen_scsp_dsp.inc"
#include "etat.h"
static SS_SCSP m;
extern "C" void mednafen_charger(const EtatDsp *e, const uint16_t *ram) {
  memset(&m.DSP, 0, sizeof m.DSP);
  memcpy(m.DSP.MPROG, e->mpro, sizeof m.DSP.MPROG);
  for (int i = 0; i < 128; i++) m.DSP.TEMP[i] = e->temp[i] & 0xFFFFFF;
  for (int i = 0; i < 32; i++) { m.DSP.MEMS[i] = e->mems[i] & 0xFFFFFF; m.DSP.MADRS[i] = e->madrs[i]; }
  for (int i = 0; i < 64; i++) m.DSP.COEF[i] = e->coef[i];
  for (int i = 0; i < 16; i++) { m.DSP.MIXS[i] = e->mixs[i] & 0xFFFFF; m.DSP.EFREG[i] = e->efreg[i]; }
  m.DSP.MDEC_CT = e->mdec_ct; m.RBP = e->rbp; m.RBL = e->rbl;
  memcpy(m.RAM, ram, 262144 * 2);
  memset(m.RAM + 262144, 0, 262144 * 2);
}
extern "C" void mednafen_echantillon(const EtatDsp *e) {
  m.EXTS[0] = e->exts[0]; m.EXTS[1] = e->exts[1];
  for (int i = 0; i < 16; i++) m.DSP.MIXS[i] = e->mixs[i] & 0xFFFFF;
  m.RunDSP();
}
extern "C" void mednafen_relever(EtatDsp *e, uint16_t *ram) {
  for (int i = 0; i < 128; i++) e->temp[i] = m.DSP.TEMP[i] & 0xFFFFFF;
  for (int i = 0; i < 32; i++) e->mems[i] = m.DSP.MEMS[i] & 0xFFFFFF;
  for (int i = 0; i < 16; i++) e->efreg[i] = m.DSP.EFREG[i];
  e->mdec_ct = m.DSP.MDEC_CT;
  memcpy(ram, m.RAM, 262144 * 2);
}
