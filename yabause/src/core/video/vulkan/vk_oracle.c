/*  Comparaison du rendu Vulkan avec le rendu oracle (MIMAS_ORACLE=<dossier>).

    Le fil VDP2 du rendu Vulkan reçoit des SH-2 une file de commandes (vk_vdp2_snap.c) :
    écritures en VRAM et en CRAM, fin de chaque ligne affichée avec les registres de la ligne,
    fin d'image. L'oracle reçoit exactement les mêmes commandes, dans le même ordre (relevées au
    même endroit, dans le fil principal), et les rejoue sur sa propre copie de la VRAM et de la
    CRAM au moment de la composition, quand le tampon affiché du VDP1 est connu :

      - écriture : appliquée à sa VRAM ou sa CRAM ;
      - fin de la ligne L (L >= 1) : rangée L - 1 rendue avec les registres de la ligne L et la
        mémoire de ce moment (même convention que le rendu Vulkan, vk_nbg.c : « rangée r = état
        relevé à la ligne r + 1 ») ; la dernière rangée est rendue à la fin d'image, avec les
        registres de la dernière ligne et la mémoire de ce moment (vk_nbg.c, vknbg_fin_image) ;
      - fin d'image : l'image de l'oracle est complète.

    Les points du VDP1 viennent pour l'instant du tampon affiché du rendu Vulkan, relu et lu aux
    coordonnées où la composition Vulkan le lit (« mode A », docs/RENDU_ORACLE.md) : la
    comparaison porte sur le VDP2 et la composition. Le tracé exact du VDP1 (branche
    vdp1-exact) fournira ces points sans passer par le GPU.

    À l'image suivante, avant de recomposer, la sortie de la composition Vulkan (avant
    agrandissement et filtres) est relue et comparée point par point à celle de l'oracle.
    Chaque image est notée dans <dossier>/oracle.log (identique, ou nombre de points en écart,
    premier point en écart avec sa rangée, l'écran du dessus selon l'oracle, les deux couleurs,
    et le décompte par écran) ; les premières images en écart sont capturées
    (<dossier>/ecart-NNNNNN.ppm : oracle | Vulkan | écarts en rouge).

    Variables : MIMAS_ORACLE=<dossier> (active), MIMAS_ORACLE_CAPTURES=<n> (10 par défaut),
    MIMAS_ORACLE_DEPUIS=<image> (ne compare qu'à partir de cette image), MIMAS_ORACLE_PAS=<n>
    (ne compare qu'une image sur n : la file est toujours rejouée, seules les rangées et les
    relectures sont sautées). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "core.h"
#include "vdp1.h"
#include "vdp2.h"
#include "ygl.h"
#include "../oracle/vdp2_oracle.h"
#include "vk_nbg_regs.inc"

extern Ygl* _Ygl;

/* Points du VDP1 en mode B (vk_oracle_vdp1.c) */
extern int vk_oracle_v1_init(void);
extern void vk_oracle_v1_resync(void);
extern const uint16_t* vk_oracle_v1_rangee(int y, int w);
extern long vk_oracle_v1_comparer_tampon(int* px, int* py);
extern int vk_oracle_v1_mode(void);
extern void vk_oracle_v1_bilan(FILE* log);

enum { O_VRAM = 0, O_CRAM = 1, O_LIGNE = 2, O_FIN = 3, O_RESYNC = 4 };
typedef struct { uint8_t type, size; uint16_t line; uint32_t addr, val; } OMsg;

static struct {
  int etat;                 /* -1 : pas encore lu l'environnement ; 0 : éteint ; 1 : actif */
  char dossier[1024];
  FILE* log;
  int captures_max, captures;
  long depuis, pas;
  /* file relevée depuis le dernier rejeu */
  OMsg* msg;
  size_t nmsg, capmsg;
  uint16_t* regs;           /* registres des lignes relevées, VDP2O_NREGS mots chacune */
  size_t nregs, capregs;
  uint8_t* snaps;           /* copies de la mémoire (resynchronisation) : 512 Ko + 4 Ko chacune */
  size_t nsnaps;
  int besoin_resync;
  /* mémoire de l'oracle */
  uint8_t vram[0x80000];
  uint8_t cram[0x1000];
  Vdp2oContexte ctx;
  /* image de l'oracle en attente de comparaison */
  uint32_t* img;
  uint8_t* couche;
  uint16_t regs_rangee[512][VDP2O_NREGS];   /* registres de chaque rangée rendue (diagnostic) */
  uint16_t v1_rangee[512][VDP2O_LMAX];      /* points du VDP1 lus pour chaque rangée (diagnostic) */
  int w, h, dbl, trame, pret;
  long numero;              /* numéro de l'image composée */
  long images, identiques, differentes, ignorees;
  long mode_a;              /* rangées dont les points du VDP1 viennent du rendu (mode A) */
  long v1_ecart, v1_px, v1_py, v1_images, v1_comparees;   /* tracé du VDP1 comparé directement (mode B, 16 bits) */
} O = {-1};

/* Images de l'oracle en attente : la sortie Vulkan d'une image n'est relue qu'une fois le GPU passé
   (quand son emplacement de trame revient, vk_backend.c), quelques images plus tard. */
#define O_ATTENTE 8
typedef struct {
  long numero;              /* -1 : libre */
  uint32_t* img;
  uint8_t* couche;
  uint16_t (*regs_rangee)[VDP2O_NREGS];
  uint16_t (*v1_rangee)[VDP2O_LMAX];
  int w, h, dbl, trame;
  long v1_ecart, v1_px, v1_py;
} OAttente;
static OAttente attente[O_ATTENTE];
static int attente_suivante;

static void attente_ranger(void) {
  OAttente* a = &attente[attente_suivante];
  attente_suivante = (attente_suivante + 1) % O_ATTENTE;
  if (!a->img) {
    a->img = (uint32_t*)malloc((size_t)VDP2O_LMAX * 512 * 4);
    a->couche = (uint8_t*)malloc((size_t)VDP2O_LMAX * 512);
    a->regs_rangee = malloc(sizeof(O.regs_rangee));
    a->v1_rangee = malloc(sizeof(O.v1_rangee));
  }
  memcpy(a->img, O.img, (size_t)VDP2O_LMAX * 512 * 4);
  memcpy(a->couche, O.couche, (size_t)VDP2O_LMAX * 512);
  memcpy(a->regs_rangee, O.regs_rangee, sizeof(O.regs_rangee));
  memcpy(a->v1_rangee, O.v1_rangee, sizeof(O.v1_rangee));
  a->w = O.w; a->h = O.h; a->dbl = O.dbl; a->trame = O.trame;
  a->v1_ecart = O.v1_ecart; a->v1_px = O.v1_px; a->v1_py = O.v1_py;
  a->numero = O.numero;
}

/* Remet l'image d'attente `numero` dans l'état de travail ; 0 si elle n'y est pas. */
static int attente_reprendre(long numero) {
  for (int i = 0; i < O_ATTENTE; ++i) {
    OAttente* a = &attente[i];
    if (a->img && a->numero == numero) {
      memcpy(O.img, a->img, (size_t)VDP2O_LMAX * 512 * 4);
      memcpy(O.couche, a->couche, (size_t)VDP2O_LMAX * 512);
      memcpy(O.regs_rangee, a->regs_rangee, sizeof(O.regs_rangee));
      memcpy(O.v1_rangee, a->v1_rangee, sizeof(O.v1_rangee));
      O.w = a->w; O.h = a->h; O.dbl = a->dbl; O.trame = a->trame;
      O.v1_ecart = a->v1_ecart; O.v1_px = a->v1_px; O.v1_py = a->v1_py;
      a->numero = -1;
      return 1;
    }
  }
  return 0;
}

/* vk_backend.c : faut-il recopier la sortie Vulkan de l'image `numero` pour la comparer ? */
int vk_oracle_veut(long numero) {
  for (int i = 0; i < O_ATTENTE; ++i)
    if (attente[i].img && attente[i].numero == numero) return 1;
  return 0;
}

#define O_MAX_MSG (1u << 22)

void vk_oracle_bilan(void);
int vk_oracle_actif(void) {
  if (O.etat < 0) {
    const char* d = getenv("MIMAS_ORACLE");
    O.etat = 0;
    if (d && *d) {
      snprintf(O.dossier, sizeof(O.dossier), "%s", d);
#ifdef _WIN32
      mkdir(O.dossier);
#else
      mkdir(O.dossier, 0777);
#endif
      char f[1100];
      snprintf(f, sizeof(f), "%s/oracle.log", O.dossier);
      O.log = fopen(f, "w");
      const char* c = getenv("MIMAS_ORACLE_CAPTURES");
      O.captures_max = c ? atoi(c) : 10;
      c = getenv("MIMAS_ORACLE_DEPUIS");
      O.depuis = c ? atol(c) : 0;
      c = getenv("MIMAS_ORACLE_PAS");
      O.pas = c ? atol(c) : 1;
      if (O.pas < 1) O.pas = 1;
      O.img = (uint32_t*)calloc(VDP2O_LMAX * 512, 4);
      O.couche = (uint8_t*)calloc(VDP2O_LMAX * 512, 1);
      vdp2o_init(&O.ctx);
      O.besoin_resync = 1;
      O.etat = 1;
      atexit(vk_oracle_bilan);
      const int b = vk_oracle_v1_init();
      if (O.log) fprintf(O.log, "# rendu oracle : comparaison image par image avec le rendu Vulkan ; points du VDP1 : mode %c\n", b ? 'B' : 'A');
    }
  }
  return O.etat;
}

static void pousser(uint8_t type, uint8_t size, uint16_t line, uint32_t addr, uint32_t val) {
  if (O.nmsg >= O_MAX_MSG) {
    /* trop de commandes sans composition (affichage coupé longtemps) : on oublie et on repart
       de la mémoire vivante à la prochaine ligne 0 */
    O.nmsg = O.nregs = O.nsnaps = 0;
    O.besoin_resync = 1;
    return;
  }
  if (O.nmsg == O.capmsg) {
    O.capmsg = O.capmsg ? O.capmsg * 2 : 65536;
    O.msg = (OMsg*)realloc(O.msg, O.capmsg * sizeof(OMsg));
  }
  OMsg* m = &O.msg[O.nmsg++];
  m->type = type;
  m->size = size;
  m->line = line;
  m->addr = addr;
  m->val = val;
}

/* Fil principal : écriture en VRAM ou en CRAM telle qu'envoyée au fil VDP2 (v2_msg_write). */
void vk_oracle_ecriture(int cram, int size, u32 addr, u32 val) {
  if (O.besoin_resync) return;
  pousser(cram ? O_CRAM : O_VRAM, (uint8_t)size, 0, addr, val);
}

/* Fil principal, ligne 0 : resynchronisation sur la mémoire vivante (même moment que le fil
   VDP2 : reprise d'état, file pleine) ; force : l'oracle le demande. */
int vk_oracle_veut_resync(void) { return O.etat == 1 && O.besoin_resync; }
void vk_oracle_resync(const u8* vram, const u8* cram_t2) {
  O.snaps = (uint8_t*)realloc(O.snaps, (O.nsnaps + 1) * (0x80000 + 0x1000));
  uint8_t* s = O.snaps + O.nsnaps * (0x80000 + 0x1000);
  memcpy(s, vram, 0x80000);
  for (int i = 0; i < 0x800; ++i) {
    const u16 w = T2ReadWord((u8*)cram_t2, i * 2);
    s[0x80000 + i * 2] = (uint8_t)(w >> 8);
    s[0x80000 + i * 2 + 1] = (uint8_t)w;
  }
  O.besoin_resync = 0;
  vk_oracle_v1_resync();
  pousser(O_RESYNC, 0, 0, 0, (uint32_t)O.nsnaps++);
}

/* Fil principal, HBlankIN d'une ligne affichée : registres de la ligne. */
void vk_oracle_ligne(int line, const Vdp2* r) {
  if (O.besoin_resync) return;
  if (O.nregs == O.capregs) {
    O.capregs = O.capregs ? O.capregs * 2 : 1024;
    O.regs = (uint16_t*)realloc(O.regs, O.capregs * VDP2O_NREGS * sizeof(uint16_t));
  }
  uint32_t o[VK_NBG_NREGS];
  memset(o, 0, sizeof(o));
  vk_nbg_pack_regs(r, o);
  uint16_t* d = &O.regs[O.nregs * VDP2O_NREGS];
  for (int i = 0; i < VDP2O_NREGS; ++i) d[i] = (uint16_t)o[i];
  pousser(O_LIGNE, 0, (uint16_t)line, 0, (uint32_t)O.nregs++);
}

void vk_oracle_fin_image(void) {
  if (O.besoin_resync) return;
  pousser(O_FIN, 0, 0, 0, 0);
}

/* ------------------------------------------------------------------------------------------ */
/* Rejeu, au moment de la composition                                                            */
/* ------------------------------------------------------------------------------------------ */
static void appliquer(const OMsg* m) {
  if (m->type == O_VRAM) {
    const uint32_t a = m->addr & 0x7FFFF;
    if (m->size == 1) O.vram[a] = (uint8_t)m->val;
    else if (m->size == 2) { O.vram[a] = (uint8_t)(m->val >> 8); O.vram[(a + 1) & 0x7FFFF] = (uint8_t)m->val; }
    else for (int k = 0; k < 4; ++k) O.vram[(a + k) & 0x7FFFF] = (uint8_t)(m->val >> (24 - 8 * k));
  } else {
    const uint32_t a = m->addr & 0xFFF;
    if (m->size == 1) O.cram[a] = (uint8_t)m->val;
    else if (m->size == 2) { O.cram[a & 0xFFE] = (uint8_t)(m->val >> 8); O.cram[(a & 0xFFE) + 1] = (uint8_t)m->val; }
    else for (int k = 0; k < 4; ++k) O.cram[((a & 0xFFC) + k) & 0xFFF] = (uint8_t)(m->val >> (24 - 8 * k));
  }
}

/* Points du VDP1 de la rangée y (mode A : tampon affiché du rendu Vulkan, lu aux coordonnées
   de la composition, getFBCoord, sans rotation du tampon). */
static uint16_t ligne_vdp1[VDP2O_LMAX];
static const uint16_t* vdp1_rangee(const u8* fb, unsigned fw, unsigned fh, int huit, int y, int w) {
  if (!fb) return NULL;
  const float rx = _Ygl->vdp1ratio * _Ygl->vdp1wdensity / _Ygl->vdp2wdensity;
  const float ry = _Ygl->vdp1ratio * _Ygl->vdp1hdensity / _Ygl->vdp2hdensity;
  const int fy = (int)(((float)y + 0.5f) * ry);
  for (int x = 0; x < w; ++x) {
    const int fx = (int)(((float)x + 0.5f) * rx);
    uint16_t v = 0;
    if (fx >= 0 && fy >= 0 && (unsigned)fx < fw && (unsigned)fy < fh) {
      const u8* t = fb + ((size_t)fy * fw + (size_t)fx) * 4;
      v = huit ? (uint16_t)(0xFF00 | t[0]) : (uint16_t)(t[0] | (t[1] << 8));
    }
    ligne_vdp1[x] = v;
  }
  return ligne_vdp1;
}

extern u8* vk1_state_read(int frame, int kind, unsigned* w, unsigned* h);

static void fini(u8* fb, size_t fin, const uint16_t* regs0, int rendre, long numero);
/* Rend la rangée de la ligne v (rangée d'image 2v + trame en double densité). */
/* Tampon du VDP1 en mode rotation (TVM 2 et 3), lu comme MiSTer (VDP1.sv) : le VDP2 envoie au VDP1
   à chaque ligne Xst, Yst, DXst, DYst, DX, DY du jeu de paramètres A (table en VRAM) ; le VDP1
   garde RXst, RYst (Xst, Yst à la première ligne, puis + DXst, DYst), et pour chaque point
   OUT_RX = RXst + x DX, OUT_RY = RYst + x DY (11 bits entiers, 9 de fraction). Mot lu :
   TVM 2 (16 bits) {RY[7:0], RX[8:0]}, 0 si RX[10:9] ou RY[10:8] non nuls ; TVM 3 (8 bits)
   {RY[8:0], RX[8:1]}, octet haut pour un point d'écran pair, mot 00xx, 0 si RX[10:9] ou RY[10:9]
   non nuls. Lecture du tampon : mode B (tampon de l'oracle, mots matériels) ou mode A (texture du
   rendu, point (RX, RY) en 16 bits, octet (RX pair + parité de x, RY) en 8 bits). */
extern int vk_oracle_v1_mot(unsigned mot, uint16_t* v);   /* vk_oracle_vdp1.c, mode B */
static int32_t rot_rxst, rot_ryst;
static inline int32_t rc_debut(uint32_t w) {
  const unsigned i = (w >> 16) & 0x1FFF, v11 = (((i >> 12) & 1) << 10) | (i & 0x3FF);
  return ((int32_t)v11 - ((v11 & 0x400) ? 0x800 : 0)) * 512 + (int32_t)(((w >> 6) & 0x3FF) >> 1);
}
static inline int32_t rc_pas(uint32_t w) {
  const unsigned i = (w >> 16) & 7;
  return ((int32_t)i - ((i & 4) ? 8 : 0)) * 512 + (int32_t)(((w >> 6) & 0x3FF) >> 1);
}
static inline uint32_t o_v32(uint32_t a) {
  a &= 0x7FFFC;
  return ((uint32_t)O.vram[a] << 24) | ((uint32_t)O.vram[a + 1] << 16) | ((uint32_t)O.vram[a + 2] << 8) | O.vram[a + 3];
}
static uint16_t ligne_rot[VDP2O_LMAX];
static const uint16_t* vdp1_rot_rangee(int v, const uint16_t* r, const u8* fb, unsigned fw, unsigned fh, int w) {
  const unsigned tvm = Vdp1Regs->TVMR & 3;
  const uint32_t t = ((((uint32_t)r[0xBC >> 1] & 7) << 16 | r[0xBE >> 1]) << 1) & 0x7FF7C;
  if (v == 0) { rot_rxst = rc_debut(o_v32(t)); rot_ryst = rc_debut(o_v32(t + 4)); }
  else { rot_rxst += rc_pas(o_v32(t + 0x0C)); rot_ryst += rc_pas(o_v32(t + 0x10)); }
  const int32_t dx = rc_pas(o_v32(t + 0x14)), dy = rc_pas(o_v32(t + 0x18));
  int32_t rx = rot_rxst, ry = rot_ryst;
  for (int x = 0; x < w; ++x, rx += dx, ry += dy) {
    const unsigned ix = ((uint32_t)rx >> 9) & 0x7FF, iy = ((uint32_t)ry >> 9) & 0x7FF;
    uint16_t val = 0;
    if (tvm == 2) {
      if (!((ix >> 9) & 3) && !((iy >> 8) & 7)) {
        const unsigned mot = ((iy & 0xFF) << 9) | (ix & 0x1FF);
        if (!vk_oracle_v1_mot(mot, &val)) {
          const unsigned fx = ix & 0x1FF, fy = iy & 0xFF;
          val = (fb && fx < fw && fy < fh) ? (uint16_t)(fb[((size_t)fy * fw + fx) * 4] | (fb[((size_t)fy * fw + fx) * 4 + 1] << 8)) : 0;
        }
      }
    } else {
      if (!((ix >> 9) & 3) && !((iy >> 9) & 3)) {
        const unsigned mot = ((iy & 0x1FF) << 8) | ((ix & 0x1FF) >> 1);
        uint16_t m;
        if (vk_oracle_v1_mot(mot, &m)) val = (x & 1) ? (m & 0xFF) : (m >> 8);
        else {
          const unsigned fx = (ix & 0x1FE) | (x & 1), fy = iy & 0x1FF;
          val = (fb && fx < fw && fy < fh) ? fb[((size_t)fy * fw + fx) * 4] : 0;
        }
      }
    }
    ligne_rot[x] = val;
  }
  return ligne_rot;
}

static int disp_int;   /* affichage en service pour l'image (MiSTer DISP_INT) */
static void rangee(int v, const uint16_t* r0, const u8* fb, unsigned fw, unsigned fh, int huit, int nlignes) {
  if (v < 0 || v >= nlignes) return;
  /* TVMD.DISP : coupé aussitôt, rétabli seulement au retour vertical suivant (MiSTer DISP_INT, mis à
     1 pendant le retour vertical ; Mednafen InternalVB, recalculé en fin de retour vertical) */
  uint16_t r[VDP2O_NREGS];
  memcpy(r, r0, sizeof(r));
  if (!(r[0] & 0x8000)) disp_int = 0;
  if (!disp_int) r[0] &= 0x7FFF;
  Vdp2oEntree e;
  e.vram = O.vram;
  e.cram = O.cram;
  e.regs = r;
  e.ligne = v;
  e.trame = O.trame;
  { extern const uint32_t* vknbg_exbg_courant(void); e.exbg = vknbg_exbg_courant(); }
  e.y = O.dbl ? 2 * v + O.trame : v;
  if (Vdp1Regs->TVMR & 2) e.vdp1 = vdp1_rot_rangee(v, r, fb, fw, fh, O.w);
  else {
    e.vdp1 = vk_oracle_v1_rangee(e.y, O.w);
    if (!e.vdp1) { e.vdp1 = vdp1_rangee(fb, fw, fh, huit, e.y, O.w); O.mode_a++; }
  }
  Vdp2oSortie s;
  /* MIMAS_ORACLE_POINT=x,y : pile du point (x, y) dans oracle.log, à chaque image rendue */
  static int px = -2, py = -1;
  if (px == -2) { const char* pt = getenv("MIMAS_ORACLE_POINT"); px = -1; if (pt) sscanf(pt, "%d,%d", &px, &py); }
  vdp2o_detail_x = (px >= 0 && e.y == py) ? px : -1;
  vdp2o_ligne(&O.ctx, &e, &s);
  if (vdp2o_detail_x >= 0 && O.log) {
    fprintf(O.log, "point (%d, %d) image %ld : %s ; oracle %06X\n", px, py, O.numero + 1, vdp2o_detail, s.rgb[px] & 0xFFFFFF);
    vdp2o_detail_x = -1;
  }
  if (e.y < 512) {
    const int w = s.w < O.w ? s.w : O.w;
    memcpy(&O.img[(size_t)e.y * VDP2O_LMAX], s.rgb, (size_t)w * 4);
    memcpy(&O.couche[(size_t)e.y * VDP2O_LMAX], s.couche, (size_t)w);
    memcpy(O.regs_rangee[e.y], r, sizeof(O.regs_rangee[e.y]));
    if (e.vdp1) memcpy(O.v1_rangee[e.y], e.vdp1, (size_t)w * 2);
    else memset(O.v1_rangee[e.y], 0, sizeof(O.v1_rangee[e.y]));
  }
}

/* Fil principal, composition (VIDCSRender), après l'envoi du tracé VDP1 : rejoue la file jusqu'à
   la dernière fin d'image et prépare l'image de l'oracle. numero : rang de l'image composée. */
void vk_oracle_rendre(long numero) {
  if (O.etat != 1) return;
  size_t fin = O.nmsg;
  while (fin > 0 && O.msg[fin - 1].type != O_FIN) --fin;
  if (fin == 0) return;
  const int rendre = numero >= O.depuis && (numero % O.pas) == 0;
  unsigned fw = 0, fh = 0;
  /* tampon du rendu relu si les points viennent du mode A (mode B absent ou ne sachant pas lire) */
  uint16_t essai;
  u8* fb = rendre && (!vk_oracle_v1_rangee(0, 1) && !vk_oracle_v1_mot(0, &essai)) ? vk1_state_read(_Ygl->readframe, 0, &fw, &fh) : NULL;
  O.v1_ecart = -1;
  if (rendre) {
    int px = 0, py = 0;
    O.v1_ecart = vk_oracle_v1_comparer_tampon(&px, &py);
    O.v1_px = px;
    O.v1_py = py;
  }
  const int huit = (Vdp1Regs->TVMR & 1) != 0;
  const uint16_t* regs0 = NULL, *rlast = NULL;
  int derniere = -1;   /* dernière rangée rendue sur une fin de ligne */
  int nlignes = 224;
  for (size_t i = 0; i < fin; ++i) {
    const OMsg* m = &O.msg[i];
    switch (m->type) {
      case O_VRAM:
      case O_CRAM:
        appliquer(m);
        break;
      case O_RESYNC: {
        const uint8_t* s = O.snaps + (size_t)m->val * (0x80000 + 0x1000);
        memcpy(O.vram, s, 0x80000);
        memcpy(O.cram, s + 0x80000, 0x1000);
        break;
      }
      case O_LIGNE: {
        const uint16_t* r = &O.regs[(size_t)m->val * VDP2O_NREGS];
        const int L = m->line;
        if (L == 0) {
          regs0 = r;
          vdp2o_dimensions(r, &O.w, &O.h, &O.dbl);
          nlignes = O.dbl ? O.h / 2 : O.h;
          O.trame = ((r[0x02] >> 1) & 1) ? 0 : 1;   /* bit ODD de TVSTAT : rangées paires si 1 */
          disp_int = (r[0] & 0x8000) != 0;
          break;
        }
        if (!regs0 || !rendre) break;
        rlast = r;
        derniere = L - 1;
        rangee(L - 1, r, fb, fw, fh, huit, nlignes);
        break;
      }
      case O_FIN:
        /* dernière rangée : registres de la dernière ligne, mémoire de la fin d'image (comme le rendu
           Vulkan, vk_nbg.c, vknbg_fin_image) */
        /* seulement si aucune fin de ligne ne l'a rendue : en NTSC 224 lignes, la ligne 224 (la 225e,
           VBlankLineCount = 225) rend déjà la rangée 223 ; la rendre une deuxième fois avancerait les
           accumulateurs de rotation d'une ligne de trop (écart relevé au banc matériel, RBG0/RBG1) */
        if (regs0 && rendre && rlast && derniere < nlignes - 1) rangee(nlignes - 1, rlast, fb, fw, fh, huit, nlignes);
        rlast = NULL;
        derniere = -1;
        break;
      default:
        break;
    }
  }
  fini(fb, fin, regs0, rendre, numero);
}
/* Fin du rejeu : file consommée retirée, image prête à comparer. */
static void fini(u8* fb, size_t fin, const uint16_t* regs0, int rendre, long numero) {
  free(fb);
  /* ce qui suit la dernière fin d'image appartient à l'image suivante */
  memmove(O.msg, O.msg + fin, (O.nmsg - fin) * sizeof(OMsg));
  O.nmsg -= fin;
  /* les registres et copies consommés ne servent plus (les indices restants sont décalés) */
  {
    size_t r0 = (size_t)-1, s0 = (size_t)-1;
    for (size_t i = 0; i < O.nmsg; ++i) {
      if (O.msg[i].type == O_LIGNE && O.msg[i].val < r0) r0 = O.msg[i].val;
      if (O.msg[i].type == O_RESYNC && O.msg[i].val < s0) s0 = O.msg[i].val;
    }
    if (r0 == (size_t)-1) r0 = O.nregs;
    if (s0 == (size_t)-1) s0 = O.nsnaps;
    if (r0) {
      memmove(O.regs, O.regs + r0 * VDP2O_NREGS, (O.nregs - r0) * VDP2O_NREGS * sizeof(uint16_t));
      O.nregs -= r0;
    }
    if (s0) {
      memmove(O.snaps, O.snaps + s0 * (0x80000 + 0x1000), (O.nsnaps - s0) * (0x80000 + 0x1000));
      O.nsnaps -= s0;
    }
    for (size_t i = 0; i < O.nmsg; ++i) {
      if (O.msg[i].type == O_LIGNE) O.msg[i].val -= (uint32_t)r0;
      if (O.msg[i].type == O_RESYNC) O.msg[i].val -= (uint32_t)s0;
    }
  }
  O.pret = regs0 != NULL && rendre;
  O.numero = numero;
  if (O.pret) attente_ranger();
}

/* ------------------------------------------------------------------------------------------ */
/* Comparaison                                                                                  */
/* ------------------------------------------------------------------------------------------ */
static void capture(long n, const u8* vk, unsigned vw) {
  char f[1100];
  snprintf(f, sizeof(f), "%s/ecart-%06ld.ppm", O.dossier, n);
  FILE* p = fopen(f, "wb");
  if (!p) return;
  fprintf(p, "P6\n%d %d\n255\n", O.w * 3, O.h);
  uint8_t* row = (uint8_t*)malloc((size_t)O.w * 9);
  for (int y = 0; y < O.h; ++y) {
    for (int x = 0; x < O.w; ++x) {
      const uint32_t o = O.img[(size_t)y * VDP2O_LMAX + x];
      const u8* v = vk + ((size_t)y * vw + x) * 4;
      uint8_t* a = row + x * 3;
      uint8_t* b = row + (O.w + x) * 3;
      uint8_t* c = row + (2 * O.w + x) * 3;
      a[0] = (uint8_t)o; a[1] = (uint8_t)(o >> 8); a[2] = (uint8_t)(o >> 16);
      b[0] = v[0]; b[1] = v[1]; b[2] = v[2];
      /* entrelacé : les rangées de l'autre trame ne sont pas comparées */
      const int diff = !(O.dbl && (y & 1) != O.trame) && (a[0] != b[0] || a[1] != b[1] || a[2] != b[2]);
      const int lum = (a[0] + a[1] + a[2]) / 9;
      c[0] = diff ? 255 : (uint8_t)lum; c[1] = diff ? 0 : (uint8_t)lum; c[2] = diff ? 0 : (uint8_t)lum;
    }
    fwrite(row, 1, (size_t)O.w * 9, p);
  }
  free(row);
  fclose(p);
}

/* Compare la sortie Vulkan (RGBA, vw x vh) de l'image `numero` à l'image de l'oracle. */
void vk_oracle_comparer(const u8* vk, unsigned vw, unsigned vh, long numero) {
  if (O.etat != 1 || !attente_reprendre(numero)) return;
  {
    /* MIMAS_ORACLE_POINT : point des six cibles des plans du rendu Vulkan (format de la composition
       exacte : couleur 24 bits ou indice de CRAM ; alpha = priorité << 5 | calcul << 4 | palette << 3 | présent) */
    extern uint32_t vk_oracle_couches[6];
    extern int vk_oracle_couches_ok;
    if (vk_oracle_couches_ok && getenv("MIMAS_ORACLE_POINT") && O.log) {
      static const char* nm[6] = {"NBG0", "NBG1", "NBG2", "NBG3", "RBG0", "RBG1"};
      fprintf(O.log, "point image %ld, cibles Vulkan :", numero);
      for (int i = 0; i < 6; ++i) {
        const uint32_t t = vk_oracle_couches[i];
        const unsigned a = t >> 24;
        if (a & 1) fprintf(O.log, " [%s prio %u cc %u %s %06X]", nm[i], a >> 5, (a >> 4) & 1, (a & 8) ? "pal" : "rvb", t & 0xFFFFFF);
        else fprintf(O.log, " [%s absent]", nm[i]);
      }
      fprintf(O.log, "\n");
    }
  }
  if (numero < O.depuis) return;
  O.images++;
  if ((int)vw == O.w && (int)vh > O.h && O.log)
    /* sortie Vulkan plus haute que l'image (ex. 512 rangées en 480 entrelacé) : seules les O.h
       premières rangées sont comparées ; le surplus est noté */
    fprintf(O.log, "image %ld : sortie Vulkan de %u rangées pour %d : %d premières comparées\n", numero, vh, O.h, O.h);
  if ((int)vw != O.w || (int)vh < O.h) {
    O.ignorees++;
    if (O.log) fprintf(O.log, "image %ld : taille Vulkan %ux%u, oracle %dx%d (rendu agrandi ? comparaison impossible)\n", numero, vw, vh, O.w, O.h);
    return;
  }
  long n = 0, par_couche[9] = {0};
  int px = -1, py = -1;
  for (int y = 0; y < O.h; ++y) {
    if (O.dbl && (y & 1) != O.trame) continue;   /* entrelacé : seules les rangées de la trame */
    for (int x = 0; x < O.w; ++x) {
      const uint32_t o = O.img[(size_t)y * VDP2O_LMAX + x];
      const u8* v = vk + ((size_t)y * vw + x) * 4;
      if ((uint8_t)o != v[0] || (uint8_t)(o >> 8) != v[1] || (uint8_t)(o >> 16) != v[2]) {
        if (n == 0) { px = x; py = y; }
        ++n;
        par_couche[O.couche[(size_t)y * VDP2O_LMAX + x] % 9]++;
      }
    }
  }
  if (O.log && (O.images % 60) == 0) fflush(O.log);
  if (O.v1_ecart >= 0) O.v1_comparees++;
  if (O.v1_ecart > 0) {
    O.v1_images++;
    if (O.log) fprintf(O.log, "image %ld : tampon du VDP1 : %ld mots en écart (oracle contre GPU), premier en x %ld, y %ld\n", numero, O.v1_ecart, O.v1_px, O.v1_py);
  }
  if (n == 0) {
    O.identiques++;
    if (O.log) fprintf(O.log, "image %ld : identique\n", numero);
    return;
  }
  O.differentes++;
  if (O.log) {
    const uint32_t o = O.img[(size_t)py * VDP2O_LMAX + px];
    const u8* v = vk + ((size_t)py * vw + px) * 4;
    fprintf(O.log, "image %ld : %ld points en écart ; premier : rangée %d, point %d, écran %s, oracle %02X%02X%02X, Vulkan %02X%02X%02X ; par écran :",
            numero, n, py, px, vdp2o_noms[O.couche[(size_t)py * VDP2O_LMAX + px] % 9], o & 0xFF, (o >> 8) & 0xFF, (o >> 16) & 0xFF,
            v[0], v[1], v[2]);
    for (int k = 0; k < 9; ++k) if (par_couche[k]) fprintf(O.log, " %s %ld", vdp2o_noms[k], par_couche[k]);
    fprintf(O.log, "\n");
  }
  if (O.captures < O.captures_max) {
    O.captures++;
    capture(numero, vk, vw);
    /* registres de la rangée du premier écart, par adresse */
    char f[1100];
    snprintf(f, sizeof(f), "%s/ecart-%06ld.regs.txt", O.dossier, numero);
    if (getenv("MIMAS_ORACLE_MEMOIRE")) {
      /* diagnostic : CRAM et VRAM de l'oracle à la fin du rejeu, et la CRAM vivante */
      extern u8* Vdp2ColorRam;
      snprintf(f, sizeof(f), "%s/ecart-%06ld.cram", O.dossier, numero);
      FILE* m = fopen(f, "wb");
      if (m) {
        fwrite(O.cram, 1, 0x1000, m);
        for (int i = 0; i < 0x800; ++i) { const u16 w = T2ReadWord(Vdp2ColorRam, i * 2); fputc(w >> 8, m); fputc(w & 0xFF, m); }
        fclose(m);
      }
    }
    {
      /* état de scène KBE1 (format du banc matériel : vdp2sim, vdp2ref, tests/oracle/scene) : registres
         de la rangée du premier écart, CRAM et VRAM de l'oracle en fin d'image, points du VDP1 lus ;
         pour confronter l'image au VDP2 de MiSTer simulé */
      static uint8_t k[0xC2000];
      memset(k, 0, sizeof(k));
      memcpy(k, "KBE1", 4);
      for (int i = 0; i < VDP2O_NREGS; ++i) { k[4 + i * 2] = (uint8_t)(O.regs_rangee[py][i] >> 8); k[5 + i * 2] = (uint8_t)O.regs_rangee[py][i]; }
      memcpy(k + 0x200, O.cram, 0x1000);
      for (int y = 0; y < O.h && y < 256; ++y)
        for (int x = 0; x < O.w && x < 512; ++x) { const uint16_t v = O.v1_rangee[y][x]; k[0x2000 + (y * 512 + x) * 2] = (uint8_t)(v >> 8); k[0x2001 + (y * 512 + x) * 2] = (uint8_t)v; }
      memcpy(k + 0x42000, O.vram, 0x80000);
      snprintf(f, sizeof(f), "%s/ecart-%06ld.etat", O.dossier, numero);
      FILE* ke = fopen(f, "wb");
      if (ke) { fwrite(k, 1, sizeof(k), ke); fclose(ke); }
    }
    snprintf(f, sizeof(f), "%s/ecart-%06ld.regs.txt", O.dossier, numero);
    FILE* t = fopen(f, "w");
    if (t) {
      fprintf(t, "# point du VDP1 lu en (%d, %d) : %04X ; rangée : ", px, py, O.v1_rangee[py][px]);
      for (int x = 0; x < O.w; ++x) fprintf(t, "%04X%s", O.v1_rangee[py][x], x + 1 < O.w ? " " : "\n");
      fprintf(t, "# registres du VDP2 de la rangée %d (adresse : valeur)\n", py);
      for (int i = 0; i < VDP2O_NREGS; ++i) fprintf(t, "%03X: %04X%s", i * 2, O.regs_rangee[py][i], (i % 8) == 7 ? "\n" : "  ");
      /* toutes les rangées, une ligne chacune (registres 000 à ...) */
      fprintf(t, "# toutes les rangées : rangée puis registres depuis 000\n");
      for (int y = 0; y < O.h && y < 512; ++y) {
        fprintf(t, "%3d:", y);
        for (int i = 0; i < VDP2O_NREGS; ++i) fprintf(t, " %04X", O.regs_rangee[y][i]);
        fprintf(t, "\n");
      }
      fclose(t);
    }
  }
}

void vk_oracle_bilan(void) {
  if (O.etat != 1 || !O.log) return;
  fprintf(O.log, "# bilan : %ld images comparées, %ld identiques, %ld en écart, %ld impossibles\n", O.images, O.identiques,
          O.differentes, O.ignorees);
  if (vk_oracle_v1_mode() == 'B')
    fprintf(O.log, "# tampon du VDP1 : %ld images comparées, %ld en écart (oracle contre GPU) ; rangées lues en mode A : %ld\n", O.v1_comparees, O.v1_images, O.mode_a);
  vk_oracle_v1_bilan(O.log);
  fflush(O.log);
}
