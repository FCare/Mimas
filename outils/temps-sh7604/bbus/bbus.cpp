// Attentes d'un accès à la VRAM du VDP2 par le bus B, sur le VDP2 du cœur MiSTer simulé (Verilator).
// Le bus B est piloté comme la SCU le pilote (SCU.sv : BBUS_ADDR16_H/L, BBUS_READ16_START/WAIT,
// BBUS_WRITE16_L/END2), un pas = un front CE_R = un cycle du SH-2. On mesure, pour un accès lancé à
// chaque position de la ligne :
//   lecture : pas entre la demande (REQ_N bas) et RDY_N bas ;
//   écriture : pas entre la fin de la donnée (DTEN_N haut) et RDY_N bas (écriture faite en VRAM).
// usage : bbus <scénario> ; scénarios dans main(). Sortie : « scénario genre H_dem pas » par accès.
#include "Vhaut_bbus.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static Vhaut_bbus *t;
static long cycle;
static int t_dot = 100, attente = -1;
static bool lat_ra, lat_rb;

static void horloge() {   // un front de l'horloge du système ; VRAM servie comme dans vdp2sim.cpp
  t->CE_R = (cycle & 1) == 0;
  t->CE_F = (cycle & 1) == 1;
  if (attente == 0) {
    if (lat_ra) { t->RA0_Q = 0x11112222; t->RA1_Q = 0x33334444; }
    if (lat_rb) { t->RB0_Q = 0x55556666; t->RB1_Q = 0x77778888; }
  }
  if (attente >= 0) attente--;
  t->CLK = 0; t->eval();
  t->CLK = 1; t->eval();
  if (t->DBG_DOT) t_dot = 0; else t_dot++;
  if (t_dot == 7) { lat_ra = t->RA_RD; lat_rb = t->RB_RD; attente = 5; }
  cycle++;
}
static void pas() { horloge(); horloge(); }   // un cycle du SH-2 (CE_R puis CE_F)

static void ecrit_reg(uint32_t adr, uint16_t v) {   // comme vdp2sim.cpp
  t->CS_N = 0; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1;
  t->DI = (uint16_t)((adr >> 9) & 0xFFF);
  pas();
  t->DI = (uint16_t)(0x8000 | ((adr >> 1) & 0xFF));
  pas();
  t->AD_N = 0; t->DTEN_N = 0; t->REQ_N = 0; t->DI = v;
  pas();
  t->REQ_N = 1; t->DTEN_N = 1; t->CS_N = 1; t->AD_N = 1;
  pas(); pas();
  for (int i = 0; i < 64 && t->RDY_N; i++) pas();
}

// Accès VRAM comme la SCU : rend le nombre de pas d'attente (voir l'en-tête).
static int acces(uint32_t adr, bool ecr) {
  t->CS_N = 0; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1;
  t->DI = (uint16_t)((ecr ? 0 : 0x4000) | ((adr >> 9) & 0xFFF));
  pas();
  while (t->RDY_N) pas();                       // BBUS_ADDR16_L attend BBUS_RDY
  t->DI = (uint16_t)(0x8000 | ((adr >> 1) & 0xFF));
  pas();
  while (t->RDY_N) pas();
  int n = 0;
  if (!ecr) {
    t->AD_N = 0; t->REQ_N = 0;                  // BBUS_READ16_START
    pas();
    t->REQ_N = 1;
    while (t->RDY_N) { pas(); n++; if (n > 4000) break; }   // BBUS_READ16_WAIT
  } else {
    t->AD_N = 0; t->DI = 0xA5A5; t->DTEN_N = 0; t->REQ_N = 0;   // BBUS_WRITE16_L
    pas();
    t->REQ_N = 1; t->DTEN_N = 1;                // BBUS_WRITE16_END2
    pas();
    while (t->RDY_N) { pas(); n++; if (n > 4000) break; }
  }
  t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1;
  pas(); pas();
  return n;
}

struct Scen { const char *nom; uint16_t bgon, ramctl, cyc[8]; };
static const Scen scen[] = {
  // affichage allumé, aucun plan : accès libres (référence)
  { "aucun",      0x0000, 0x0000, { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // NBG0 seul, A0 : T0-T7 tous pris par NBG0 (motifs, caractères)
  { "a0_plein",   0x0001, 0x0000, { 0x0444, 0x4444, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // NBG0, A0 : 2 pris (T0 motif, T1 caractère), 6 libres
  { "a0_2",       0x0001, 0x0000, { 0x04FF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // NBG0, A0 : 4 pris, 4 accès processeur (E)
  { "a0_4e",      0x0001, 0x0000, { 0x0444, 0xEEEE, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // NBG0, A0 : 6 pris, 2 libres non consécutifs
  { "a0_6",       0x0001, 0x0000, { 0x044F, 0x44F4, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // même chose, VRAM A partagée en A0/A1 (RAMCTL VRAMD)
  { "a0_6_part",  0x0001, 0x0100, { 0x044F, 0x44F4, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // A0 partagé : A0 6 pris par NBG0, A1 2 pris ; accès à A0
  { "a01_part",   0x0001, 0x0100, { 0x044F, 0x44F4, 0x44FF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // NBG0 et NBG1 sur A0 : 0,1,4,5 pris ; NBG1 éteint (BGON = 1) : seuls ceux de NBG0 comptent
  { "a0_n1off",   0x0001, 0x0000, { 0x0145, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  // T7 seul libre
  { "a0_t7",      0x0001, 0x0000, { 0x0444, 0x444F, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
};

int main(int argc, char **argv) {
  Verilated::commandArgs(argc, argv);
  setvbuf(stdout, NULL, _IOLBF, 0);
  const int ns = (int)(sizeof(scen) / sizeof(scen[0]));
  const int pas_h = argc > 1 ? atoi(argv[1]) : 1;   // pas de la position de départ, en cycles
  for (int s = 0; s < ns; s++) {
    t = new Vhaut_bbus;
    cycle = 0;
    t->RST_N = 0; t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0;
    for (int i = 0; i < 40; i++) horloge();
    t->RST_N = 1;
    for (int i = 0; i < 40; i++) horloge();
    ecrit_reg(0x18000E, scen[s].ramctl);
    for (int i = 0; i < 8; i++) ecrit_reg(0x180010 + 2 * i, scen[s].cyc[i]);
    ecrit_reg(0x180020, scen[s].bgon);
    ecrit_reg(0x180000, 0x8000);   // TVMD : affichage, 320 points, 224 lignes, NTSC
    for (long i = 0; i < 2L * 263 * 1708 * 2 + 1000; i++) horloge();   // DISP est pris au début d'image : deux images
    /* écritures : avec ce pilote, une écriture lancée à certaines phases du point laisse RDY_N haut
       (vu à H = 17, phase 3) ; non retenues ici, voir docs/BUS_CYCLE_ETAPE_D.md */
    for (int ecr = 0; ecr < 1; ecr++)
      for (int k = 0; k < 1708; k += ((k >= 64 && k < 128) || k >= 1600) ? 1 : pas_h) {
        // une ligne affichée (20 à 199), puis k cycles après son début (H = 0)
        while (!(t->DBG_V >= 20 && t->DBG_V < 200 && t->DBG_H == 0 && t->DBG_DOT)) horloge();
        if (cycle & 1) horloge();
        for (int i = 0; i < k; i++) pas();
        // la demande part 2 pas après le début (deux mots d'adresse sans attente)
        const int h = t->DBG_H;
        const int n = acces(0x000100, ecr);
        printf("%s %s %d %d %d\n", scen[s].nom, ecr ? "ecr" : "lec", k, h, n);
      }
    delete t;
  }
  return 0;
}
