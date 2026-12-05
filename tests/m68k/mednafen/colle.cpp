// Exécute une instruction sur le 68000 de Mednafen (src/hw_cpu/m68k), pour le banc.
#include <mednafen/mednafen.h>
#include "m68k.h"
using namespace Mednafen;

extern "C" {
extern uint8_t *ram;
void banc_note(uint32_t a);
int mednafen_un_pas(const uint32_t *dep, uint32_t *arr);
}

static M68K *cpu;
static inline uint8 lit8(uint32 a) { return ram[a & 0xFFFFFF]; }
static inline void ecrit8(uint32 a, uint8 v) { a &= 0xFFFFFF; banc_note(a); ram[a] = v; }
static MDFN_FASTCALL uint16 br16(uint32 a) { cpu->timestamp += 4; return lit8(a) << 8 | lit8(a + 1); }
static MDFN_FASTCALL uint8 br8(uint32 a) { cpu->timestamp += 4; return lit8(a); }
static MDFN_FASTCALL void bw8(uint32 a, uint8 v) { cpu->timestamp += 4; ecrit8(a, v); }
static MDFN_FASTCALL void bw16(uint32 a, uint16 v) { cpu->timestamp += 4; ecrit8(a, v >> 8); ecrit8(a + 1, v); }
static MDFN_FASTCALL void brmw(uint32 a, uint8 (MDFN_FASTCALL *cb)(M68K*, uint8)) {
  // TAS : lecture, modification, écriture dans un seul cycle de bus de 10 cycles d'horloge.
  uint8 v = lit8(a);
  cpu->timestamp += 10;
  v = cb(cpu, v);
  ecrit8(a, v);
}
static MDFN_FASTCALL unsigned ack(uint8) { cpu->timestamp += 4; return M68K::BUS_INT_ACK_AUTO; }

// dep, arr : d0-d7, a0-a6, usp, ssp, sr, pc. Rend la durée en cycles.
int mednafen_un_pas(const uint32_t *dep, uint32_t *arr) {
  if (!cpu) {
    cpu = new M68K(false);
    cpu->BusReadInstr = br16; cpu->BusRead8 = br8; cpu->BusRead16 = br16;
    cpu->BusWrite8 = bw8; cpu->BusWrite16 = bw16; cpu->BusRMW = brmw; cpu->BusIntAck = ack;
  }
  cpu->XPending = 0;
  cpu->SetRegister(M68K::GSREG_SR, dep[17] | 0x2000);   // en superviseur, le temps de poser les deux piles
  cpu->SetRegister(M68K::GSREG_SSP, dep[16]);
  cpu->SetRegister(M68K::GSREG_USP, dep[15]);
  cpu->SetRegister(M68K::GSREG_SR, dep[17]);
  for (int i = 0; i < 8; i++) cpu->SetRegister(M68K::GSREG_D0 + i, dep[i]);
  for (int i = 0; i < 7; i++) cpu->SetRegister(M68K::GSREG_A0 + i, dep[8 + i]);
  cpu->SetRegister(M68K::GSREG_PC, dep[18]);
  cpu->timestamp = 0;
  cpu->Step();
  for (int i = 0; i < 8; i++) arr[i] = cpu->GetRegister(M68K::GSREG_D0 + i);
  for (int i = 0; i < 7; i++) arr[8 + i] = cpu->GetRegister(M68K::GSREG_A0 + i);
  arr[15] = cpu->GetRegister(M68K::GSREG_USP); arr[16] = cpu->GetRegister(M68K::GSREG_SSP);
  arr[17] = cpu->GetRegister(M68K::GSREG_SR); arr[18] = cpu->GetRegister(M68K::GSREG_PC);
  return cpu->timestamp;
}
