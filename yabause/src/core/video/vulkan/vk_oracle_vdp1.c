/*  Rendu oracle, points du VDP1 en « mode B » (docs/RENDU_ORACLE.md).

    Le mode A lit les points du VDP1 dans le tampon affiché du rendu Vulkan : la comparaison ne
    porte que sur le VDP2 et la composition. Le mode B tient sur le processeur ses deux propres
    tampons d'image du VDP1 (131 072 mots chacun, disposition matérielle) et les remplit sans
    passer par le GPU :

      - lignes tracées : le marcheur du tracé exact (branche vdp1-exact, vdp1_exact.h) rend
        chaque ligne par les crochets g_v1x_cmd_hook / g_v1x_ligne_hook de vdp1.c ; l'oracle la
        trace aussitôt dans le tampon de tracé avec v1x_tracer_ligne, le code du modèle de
        référence (tests/vdp1, identique à MiSTer simulé) : dans le fil des SH-2, avec la VRAM
        du VDP1 de cet instant ;
      - écritures du processeur dans le tampon (vdp1.c, Vdp1FrameBuffer*Write*) : appliquées
        comme une mémoire (octet, mot, long à l'adresse en octets), au moment où elles ont lieu ;
      - effacement : au moment où Kronos le fait (VIDCSEraseWriteVdp1), sur la zone du manuel
        corrigé (4.4 ; un point si X1 >= X3 ou Y1 > Y3) ;
      - échange des tampons : celui de Kronos (_Ygl->drawframe / readframe), lu à chaque usage.

    Le moment de l'effacement et de l'échange reste celui de Kronos : l'oracle juge le tracé,
    la disposition du tampon et la lecture par le VDP2, pas l'ordonnancement du VDP1.

    Lecture par le VDP2 (VDP1.sv, FB_DISP_A et VOUTO) :
      TVM 0 (16 bits)             : mot y × 512 + x ;
      TVM 1 (8 bits, haute rés.)  : octet y × 1024 + x (octet haut pour x pair), mot FFxx ;
      TVM 2 et 3 (rotation)       : pas modélisé ici, l'image retombe en mode A (notée).
    Les coordonnées (x, y) du tampon sont celles que lit la composition Vulkan (rapports
    vdp1ratio et densités), comme en mode A.

    Ce fichier ne fait quelque chose que si vdp1_exact.h est présent (branche vdp1-exact
    fusionnée) ; sinon il ne fournit que des fonctions vides et l'oracle reste en mode A.
    KRONOS_ORACLE_VDP1=A force le mode A. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "vdp1.h"
#include "ygl.h"

extern Ygl* _Ygl;

/* Écritures du processeur dans le tampon d'image (vdp1.c) : posé par l'oracle en mode B. */
extern void (*g_vdp1_fb_hook)(u32 addr, u32 val, int size);

#if defined(__has_include)
#if __has_include("vdp1_exact.h")
#define ORACLE_VDP1_EXACT 1
#endif
#endif

#ifdef ORACLE_VDP1_EXACT
#include "vdp1_exact.h"

extern void (*g_v1x_cmd_hook)(const V1xCmd*);
extern void (*g_v1x_ligne_hook)(const V1xLigne*);
extern int (*g_v1x_actif)(void);
extern void VIDCSStateVdp1FB(int frame, u16* pix, int loading);

static struct {
  int etat;                 /* -1 pas décidé, 0 mode A, 1 mode B */
  int valide;               /* tampons repris du rendu (au démarrage, après un chargement) */
  uint16_t fb[2][0x20000];
  V1xCmd cmd;               /* commande en cours (crochet de commande) */
  void (*cmd_suivant)(const V1xCmd*);
  void (*ligne_suivant)(const V1xLigne*);
  long lignes, ecritures, effacements;
} B = {-1};

static void ecrire_mot(int f, u32 mot, uint16_t v, int masque) {
  uint16_t* w = &B.fb[f][mot & 0x1FFFF];
  if (masque == 3) *w = v;
  else if (masque == 2) *w = (uint16_t)((*w & 0x00FF) | (v & 0xFF00));
  else *w = (uint16_t)((*w & 0xFF00) | (v & 0x00FF));
}

static void crochet_fb(u32 addr, u32 val, int size) {
  const int f = _Ygl->drawframe & 1;
  addr &= 0x3FFFF;
  B.ecritures++;
  if (size == 1) ecrire_mot(f, addr >> 1, (uint16_t)((val & 0xFF) * 0x101), (addr & 1) ? 1 : 2);
  else if (size == 2) ecrire_mot(f, addr >> 1, (uint16_t)val, 3);
  else {
    ecrire_mot(f, addr >> 1, (uint16_t)(val >> 16), 3);
    ecrire_mot(f, (addr >> 1) + 1, (uint16_t)val, 3);
  }
}

static void crochet_cmd(const V1xCmd* c) {
  B.cmd = *c;
  if (B.cmd_suivant) B.cmd_suivant(c);
}

static void crochet_ligne(const V1xLigne* l) {
  if (B.valide) {
    V1xMemoire m;
    uint16_t perime[2];
    memset(&m, 0, sizeof(m));
    m.vram = Vdp1Ram;
    m.fb = B.fb[_Ygl->drawframe & 1];
    perime[0] = (uint16_t)l->perime[0];
    perime[1] = (uint16_t)l->perime[1];
    v1x_tracer_ligne(&B.cmd, l, &m, perime, NULL, NULL, NULL);
    B.lignes++;
  }
  if (B.ligne_suivant) B.ligne_suivant(l);
}

/* Appelée par vk_oracle_actif quand l'oracle s'active. */
int vk_oracle_v1_init(void) {
  if (B.etat >= 0) return B.etat;
  const char* e = getenv("KRONOS_ORACLE_VDP1");
  B.etat = 0;
  if (e && (*e == 'A' || *e == 'a')) return 0;
  if (!g_v1x_cmd_hook || !g_v1x_ligne_hook) return 0;   /* tracé exact absent du rendu */
  B.cmd_suivant = g_v1x_cmd_hook;
  B.ligne_suivant = g_v1x_ligne_hook;
  g_v1x_cmd_hook = crochet_cmd;
  g_v1x_ligne_hook = crochet_ligne;
  g_vdp1_fb_hook = crochet_fb;
  B.etat = 1;
  return 1;
}

/* Fil principal : resynchronisation (démarrage, chargement d'état, file pleine) : les deux
   tampons sont repris du rendu, tels que la machine les voit. */
void vk_oracle_v1_resync(void) {
  if (B.etat != 1) return;
  VIDCSStateVdp1FB(0, B.fb[0], 0);
  VIDCSStateVdp1FB(1, B.fb[1], 0);
  B.valide = 1;
}

/* VIDCSEraseWriteVdp1(id) : zone du manuel VDP1 corrigé (4.4), règle de Francois (6 décembre
   2026 : le manuel fait foi quand il est clair ; MiSTer s'il ne l'est pas ; MiSTer et Mednafen
   s'ils sont précisément d'accord contre lui). En mots du tampon : X1 = réglage × 8, X3 = réglage
   × 8 − 1, Y1 à Y3, bornes comprises. Si X1 >= X3 ou Y1 > Y3, l'effacement porte sur un point en
   (X1, Y1) (huit points de 8 bits, quatre mots, en 8 bits par point) : le manuel est clair, MiSTer
   (rien) et Mednafen (2 ou 8 points) divergent. */
void vk_oracle_v1_effacer(int id) {
  if (B.etat != 1 || !B.valide) return;
  u32 x1 = ((Vdp1Regs->EWLR >> 9) & 0x3F) * 8, y1 = Vdp1Regs->EWLR & 0x1FF;
  int x3 = (int)((Vdp1Regs->EWRR >> 9) & 0x7F) * 8 - 1;
  u32 y3 = Vdp1Regs->EWRR & 0x1FF;
  if ((int)x1 >= x3 || y1 > y3) {
    x3 = (int)x1 + ((Vdp1Regs->TVMR & 1) ? 4 : 1) - 1;
    y3 = y1;
  }
  if (x3 > 511) x3 = 511;
  B.effacements++;
  for (u32 y = y1; y <= y3 && y < 256; ++y)
    for (int x = (int)x1; x <= x3; ++x) B.fb[id & 1][y * 512 + (u32)x] = Vdp1Regs->EWDR;
}

/* Points de la rangée y lus par le VDP2 dans le tampon affiché ; NULL si le mode B ne sait pas
   lire ce mode (rotation) : l'appelant prend alors le mode A. */
static uint16_t ligne_b[1024];
const uint16_t* vk_oracle_v1_rangee(int y, int w) {
  if (B.etat != 1 || !B.valide || !g_v1x_actif || !g_v1x_actif()) return NULL;   /* ancien tracé (agrandi) */
  const int tvm = Vdp1Regs->TVMR & 3;
  if (tvm >= 2) return NULL;
  const uint16_t* fb = B.fb[_Ygl->readframe & 1];
  const float rx = _Ygl->vdp1ratio * _Ygl->vdp1wdensity / _Ygl->vdp2wdensity;
  const float ry = _Ygl->vdp1ratio * _Ygl->vdp1hdensity / _Ygl->vdp2hdensity;
  const int fy = (int)(((float)y + 0.5f) * ry / _Ygl->vdp1ratio);
  for (int x = 0; x < w && x < 1024; ++x) {
    const int fx = (int)(((float)x + 0.5f) * rx / _Ygl->vdp1ratio);
    uint16_t v = 0;
    if (fy >= 0 && fy < 256 && fx >= 0) {
      if (tvm == 0) v = fx < 512 ? fb[fy * 512 + fx] : 0;
      else if (fx < 1024) {
        const uint16_t m = fb[fy * 512 + (fx >> 1)];
        v = (uint16_t)(0xFF00 | ((fx & 1) ? (m & 0xFF) : (m >> 8)));
      }
    }
    ligne_b[x] = v;
  }
  return ligne_b;
}

/* Tracé comparé directement : tampon affiché de l'oracle contre celui du rendu (vu par la
   machine), en 16 bits seulement (en 8 bits la disposition du rendu n'est pas matérielle).
   Rend le nombre de mots en écart, -1 si non comparé ; premier écart dans *px, *py. */
long vk_oracle_v1_comparer_tampon(int* px, int* py) {
  if (B.etat != 1 || !B.valide || (Vdp1Regs->TVMR & 7) != 0 || !g_v1x_actif || !g_v1x_actif()) return -1;
  static uint16_t vk[0x20000];
  const int f = _Ygl->readframe & 1;
  long n = 0;
  VIDCSStateVdp1FB(f, vk, 0);
  for (int i = 0; i < 0x20000; ++i)
    if (vk[i] != B.fb[f][i]) {
      if (n == 0) { *px = i & 511; *py = i >> 9; }
      ++n;
    }
  return n;
}

int vk_oracle_v1_mode(void) { return B.etat == 1 ? 'B' : 'A'; }
/* Mot `mot` du tampon affiché de l'oracle (mode B) ; 0 si le mode B ne sert pas. */
int vk_oracle_v1_mot(unsigned mot, uint16_t* v) {
  if (B.etat != 1 || !B.valide || !g_v1x_actif || !g_v1x_actif()) return 0;
  *v = B.fb[_Ygl->readframe & 1][mot & 0x1FFFF];
  return 1;
}
void vk_oracle_v1_bilan(FILE* log) {
  if (log && B.etat == 1)
    fprintf(log, "# VDP1 (mode B) : %ld lignes tracées, %ld écritures du processeur, %ld effacements\n", B.lignes, B.ecritures,
            B.effacements);
}

#else  /* sans le tracé exact : mode A seul */

int vk_oracle_v1_init(void) { return 0; }
void vk_oracle_v1_resync(void) {}
void vk_oracle_v1_effacer(int id) { (void)id; }
const uint16_t* vk_oracle_v1_rangee(int y, int w) { (void)y; (void)w; return NULL; }
long vk_oracle_v1_comparer_tampon(int* px, int* py) { (void)px; (void)py; return -1; }
int vk_oracle_v1_mode(void) { return 'A'; }
int vk_oracle_v1_mot(unsigned mot, uint16_t* v) { (void)mot; (void)v; return 0; }
void vk_oracle_v1_bilan(FILE* log) { (void)log; }

#endif
