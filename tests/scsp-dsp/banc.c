/* Banc du DSP du SCSP : celui de Kronos (scspdsp.c) contre celui de Mednafen, sur des
   programmes tirés au hasard.

   Chaque essai tire un programme de 128 pas, les coefficients, les adresses, les mémoires
   TEMP et MEMS, la RAM du son, puis fait tourner plusieurs échantillons avec des entrées MIXS
   et EXTS nouvelles à chaque fois. On compare après chaque échantillon : EFREG (les sorties
   du DSP), TEMP, MEMS, le compteur MDEC_CT, et à la fin la RAM du son.

   Kronos est appelé comme le fait scsp.c : les 128 pas à chaque échantillon (avec
   -DKRONOS_DSP_TRONQUE, comme avant la correction : arrêt au dernier pas non nul).

     banc [--essais N] [--echantillons N] [--detail N]

   Dernière ligne : empreinte des résultats de Kronos. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scsp.h"
#include "scspdsp.h"
#include "etat.h"

ScspDsp scsp_dsp;
void mednafen_charger(const EtatDsp *e, const uint16_t *ram);
void mednafen_echantillon(const EtatDsp *e);
void mednafen_relever(EtatDsp *e, uint16_t *ram);

static uint64_t g = 0x1234567;
static uint64_t alea(void) { uint64_t z = (g += 0x9E3779B97F4A7C15ull); z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }
static uint64_t mel(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); h *= 0xBF58476D1CE4E5B9ull; return h ^ (h >> 29); }

static uint16_t ram0[262144], ramk[262144], ramm[262144];
enum { NB_CHAMPS = 5 };
static const char *const nom_champ[NB_CHAMPS] = { "EFREG", "TEMP", "MEMS", "MDEC_CT", "RAM du son" };

/* Un échantillon de Kronos, comme dans scsp.c. */
static void kronos_echantillon(const EtatDsp *e) {
  int i;
  scsp_dsp.rbp = e->rbp; scsp_dsp.rbl = e->rbl;
  scsp_dsp.exts[0] = (s16)e->exts[0]; scsp_dsp.exts[1] = (s16)e->exts[1];
  for (i = 0; i < 16; i++) scsp_dsp.mixs[i] = (s32)e->mixs[i];
#ifdef KRONOS_DSP_TRONQUE
  /* Copies des sources d'avant la correction : arrêt au dernier pas non nul. */
  if (scsp_dsp.updated) {
    for (i = 127; i >= 0; --i) if (scsp_dsp.mpro[i] != 0) break;
    scsp_dsp.last_step = i + 1;
    scsp_dsp.updated = 0;
  }
  for (i = 0; i < scsp_dsp.last_step; i++) ScspDspExec(&scsp_dsp, i, (u8 *)ramk);
#else
  for (i = 0; i < 128; i++) ScspDspExec(&scsp_dsp, i, (u8 *)ramk);
#endif
  if (!scsp_dsp.mdec_ct) scsp_dsp.mdec_ct = (0x2000 << e->rbl);
  scsp_dsp.mdec_ct--;
}

int main(int argc, char **argv) {
  long essais = 20000, n, ecarts = 0, par_champ[NB_CHAMPS] = { 0 }, par_bit[64] = { 0 }, tous_bits[64] = { 0 };
  int echantillons = 6, detail = 6, i, k, montres = 0;
  uint64_t empreinte = 0;
  static EtatDsp e, rk, rm;
  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--essais")) essais = atol(argv[++i]);
    else if (!strcmp(argv[i], "--echantillons")) echantillons = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
  }
  for (n = 0; n < essais; n++) {
    unsigned masque = 0;
    const int pas = 1 + (int)(alea() % 128), plein = (alea() & 3) == 0;
    uint64_t bits = 0;
    memset(&e, 0, sizeof e);
    /* Programme : `pas` instructions au hasard (toutes si `plein`), le reste nul. Les bits non
       attribués (7, 15, 44, 63) sont tirés aussi, une fois sur quatre. */
    for (i = 0; i < (plein ? 128 : pas); i++) {
      uint64_t ins = alea();
      if (alea() & 3) ins &= ~((1ull << 7) | (1ull << 15) | (1ull << 44) | (1ull << 63));
      if (alea() & 1) ins &= ~((1ull << 29) | (1ull << 30));     /* accès mémoire une fois sur deux */
      e.mpro[i] = ins; bits |= ins;
    }
    for (i = 0; i < 128; i++) e.temp[i] = (uint32_t)alea() & 0xFFFFFF;
    for (i = 0; i < 32; i++) { e.mems[i] = (uint32_t)alea() & 0xFFFFFF; e.madrs[i] = (uint16_t)alea(); }
    for (i = 0; i < 64; i++) e.coef[i] = (uint16_t)alea() & 0x1FFF;
    for (i = 0; i < 16; i++) e.efreg[i] = (uint16_t)alea();
    e.rbl = (uint8_t)(alea() & 3); e.rbp = (uint8_t)(alea() & 0x7F);
    e.mdec_ct = (uint32_t)(alea() % (0x2000u << e.rbl));
    if (n < 4 || (alea() & 255) == 0) for (i = 0; i < 262144; i++) ram0[i] = (uint16_t)alea();
    memcpy(ramk, ram0, sizeof ramk);
    memset(&scsp_dsp, 0, sizeof scsp_dsp);
    memcpy(scsp_dsp.mpro, e.mpro, sizeof e.mpro);
    for (i = 0; i < 128; i++) scsp_dsp.temp[i] = (s32)e.temp[i];
    for (i = 0; i < 32; i++) { scsp_dsp.mems[i] = (s32)e.mems[i]; scsp_dsp.madrs[i] = e.madrs[i]; }
    for (i = 0; i < 64; i++) scsp_dsp.coef[i] = e.coef[i];
    for (i = 0; i < 16; i++) scsp_dsp.efreg[i] = (s16)e.efreg[i];
    scsp_dsp.mdec_ct = e.mdec_ct; scsp_dsp.updated = 1;
    mednafen_charger(&e, ram0);
    for (k = 0; k < echantillons; k++) {
      for (i = 0; i < 16; i++) e.mixs[i] = (uint32_t)alea() & 0xFFFFF;
      e.exts[0] = (uint16_t)alea(); e.exts[1] = (uint16_t)alea();
      kronos_echantillon(&e);
      mednafen_echantillon(&e);
      mednafen_relever(&rm, ramm);
      for (i = 0; i < 16; i++) { rk.efreg[i] = (uint16_t)scsp_dsp.efreg[i]; empreinte = mel(empreinte, rk.efreg[i]); if (rk.efreg[i] != rm.efreg[i]) masque |= 1; }
      for (i = 0; i < 128; i++) { rk.temp[i] = (uint32_t)scsp_dsp.temp[i] & 0xFFFFFF; empreinte = mel(empreinte, rk.temp[i]); if (rk.temp[i] != rm.temp[i]) masque |= 2; }
      for (i = 0; i < 32; i++) { rk.mems[i] = (uint32_t)scsp_dsp.mems[i] & 0xFFFFFF; empreinte = mel(empreinte, rk.mems[i]); if (rk.mems[i] != rm.mems[i]) masque |= 4; }
      if (scsp_dsp.mdec_ct != rm.mdec_ct) masque |= 8;
    }
    if (memcmp(ramk, ramm, sizeof ramk)) masque |= 16;
    { uint64_t h = 0; for (i = 0; i < 262144; i += 97) h = mel(h, ramk[i]); empreinte = mel(empreinte, h); }
    for (i = 0; i < 64; i++) if (bits >> i & 1) tous_bits[i]++;
    if (masque) {
      ecarts++;
      for (i = 0; i < NB_CHAMPS; i++) if (masque >> i & 1) par_champ[i]++;
      for (i = 0; i < 64; i++) if (bits >> i & 1) par_bit[i]++;
      if (montres < detail) {
        montres++;
        printf("  essai %ld (%d pas%s) :", n, pas, plein ? ", programme plein" : "");
        for (i = 0; i < NB_CHAMPS; i++) if (masque >> i & 1) printf(" %s", nom_champ[i]);
        printf("\n");
      }
    }
  }
  printf("DSP du SCSP : Kronos contre Mednafen, %ld essais de %d echantillons : %ld en ecart\n", essais, echantillons, ecarts);
  for (i = 0; i < NB_CHAMPS; i++) printf("  %-12s %ld\n", nom_champ[i], par_champ[i]);
  printf("%016llX\n", (unsigned long long)empreinte);
  return ecarts != 0;
}
