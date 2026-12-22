/*  Carte MPEG (Video CD / Movie Card) : voir mpeg_carte.h.

    Références (« RE » = rétro-ingénierie LysergicWarp, dossier docs/ du dépôt
    Sega-Saturn-CDblock-Reverse-Engineering-Documentation ; « guide » = guide Sega, CD
    communication I/F, MPEG part) :
    - commandes : RE cdblock/host-commands.md « Groups 9 and A » et mpeg-card/commands.md ;
    - états, drapeaux, intervalles : RE mpeg-card/video-and-audio.md, task-8.md, task-9.md,
      cdblock/extensions.md « The card while it is on » ;
    - formats des réponses et des drapeaux : guide 7.2.

    Ce qui n'est pas mesuré (délais en intervalles, capacité des tampons de la carte, moment de
    l'intervalle) est marqué PROVISOIRE.

    This file is part of Mimas (GPL v2 or later, see cs2.c).
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs2.h"
#include "vfs_fopen.h"
#include "memory.h"
#include "mpeg_carte.h"
#include "mpeg_dec.h"
#include "savestate.h"
#include "scsp.h"
#include "yabause.h"

extern void Cs2LeveIRQ(u16 irq);

#define HIRQ_CMOK 0x0001
#define HIRQ_CSCT 0x0004
#define HIRQ_MPED 0x0800
#define HIRQ_MPCM 0x1000
#define HIRQ_MPST 0x2000

#define STAT_WAIT   0x80
#define STAT_REJECT 0xFF

/* drapeaux d'interruption (guide 7.2.3) */
#define I_VSRDY  0x000001
#define I_VSCHG  0x000002
#define I_VORDY  0x000004
#define I_VOSTRT 0x000008
#define I_VDERR  0x000010
#define I_VSERR  0x000020
#define I_VBERR  0x000040
#define I_VNERR  0x000080
#define I_PSTRT  0x000100
#define I_GSTRT  0x000200
#define I_SQEND  0x000400
#define I_SQSTRT 0x000800
#define I_VTRG   0x001000
#define I_VEOR   0x002000
#define I_ATRG   0x004000
#define I_AEOR   0x008000
#define I_ASRDY  0x010000
#define I_ASCHG  0x020000
#define I_AORDY  0x040000
#define I_AOSTRT 0x080000
#define I_ADERR  0x100000
#define I_ASERR  0x200000
#define I_ABERR  0x400000
#define I_ANERR  0x800000

/* état vidéo (guide 7.2.2, stat_v) */
#define SV_DEC    0x0001
#define SV_DISP   0x0002
#define SV_PAUSE  0x0004
#define SV_FREEZE 0x0008
#define SV_LSTPIC 0x0010
#define SV_FIELD  0x0020
#define SV_UPDPIC 0x0040
#define SV_ERR    0x0080
#define SV_RDY    0x0100
#define SV_1STPIC 0x0800
#define SV_VIDE   0x1000

/* état audio (stat_a) */
#define SA_DEC  0x01
#define SA_ILG  0x08
#define SA_VIDE 0x10
#define SA_ERR  0x20
#define SA_OUTL 0x40
#define SA_OUTR 0x80

/* états d'une partie (actst) */
enum { E_STOP = 1, E_PREP1 = 2, E_PREP2 = 3, E_TRNS = 4, E_CHNG = 5, E_RCV = 6 };

/* parties : 0 son, 1 vidéo (ordre des registres : son dans CR1/CR2, vidéo dans CR3/CR4) */
#define P_SON 0
#define P_VID 1

/* mode de connexion (CDC_MPCMOD) */
#define CM_EOR   0x01
#define CM_SEC   0x02
#define CM_DEL   0x04
#define CM_IGPTS 0x08

/* mot de mode (RE host-commands.md, « The handlers the cards replace ») */
#define MO_VSYNC  0x01   /* décodage cadencé par VSYNC (sinon par l'hôte) */
#define MO_VDP2   0x02   /* sortie vers le VDP2 (sinon vers l'hôte) */
#define MO_NPAUSE 0x04   /* effacé pendant la pause */
#define MO_NGEL   0x08   /* effacé pendant le gel */
#define MO_FILM   0x40   /* film (sinon image fixe) */
#define MO_NSBUF  0x80   /* effacé en mode tampon de secteurs */

/* drapeaux de lecture (RE « MPEG flags », play flags 0x0f000890) */
#define J_SYNC0   0x01
#define J_SYNC1   0x02
#define J_AUTOV   0x04
#define J_VCON    0x08
#define J_SYNC    0x10
#define J_DECOFF  0x20
#define J_AUTOA   0x40

typedef struct { u8 mode, couche, part; } MpCon;
typedef struct { u8 mode, id, canal; } MpStm;

/* Capacité des tampons de flux de la carte (octets reçus pas encore décodés). PROVISOIRE : la
   carte a 1 Mo de mémoire, dont les quatre bancs d'images ; on prend le tampon VBV de MPEG-1
   (40 Ko) et une marge, et 4 Ko pour le son. */
#define CAP_VIDEO  (48 * 1024)
#define CAP_SON    (4 * 1024)

static struct {
   u8  presente;
   u8  version;
   u16 statut_ac, statut_ae;     /* E1H sous-code 1 */
   u8  active;                   /* bit de la carte (commandes ouvertes) */
   u8  etat[2], etat_ancien[2];  /* état de chaque partie */
   u8  decode_arret;             /* bit 3 de actst : 1 arrêté */
   u8  jeu;                      /* drapeaux de lecture */
   u8  tampon_secteurs;          /* mode tampon de secteurs */
   u16 controle, mode, mot86a, bord;
   u16 effets[3];
   u16 fen[5][2];
   u32 drapeaux, masque;
   u8  pict, stat_a;
   u16 stat_v;
   u16 vcnt;
   u16 pause_iv, pause_cpt, gel_iv, gel_cpt;
   u8  pause_etat, gel_etat;     /* 2 tenu, 5 intervalle, 0 relâché */
   u16 mot884;                   /* registre audio (coupure du son dans les bits 10 et 11) */
   MpCon con[2][2];              /* [courant, suivant][son, vidéo] */
   MpStm stm[2][2];
   u8  suivant[2];               /* une connexion suivante est enregistrée */
   u16 img[4][2][2];             /* A6H : [banc][position, taille][x, y] */
   u16 pos[2], pos_suiv[2];      /* position dans la partition */
   u8  fin_flux[2];              /* fin du flux vue (plus rien à envoyer) */
   u8  prepare[2];               /* préparation faite (premier paquet trouvé) */
   u8  vbv_vide;                 /* VBV à vider au démarrage du transfert */
   u32 tampon_std;               /* taille du tampon STD en secteurs (attente du transfert auto) */
   u64 pts_v1, pts_v2, pts_a;
   u8  pts_v_vu;
   /* affichage */
   s8  affiche;                  /* banc affiché, -1 aucun */
   u8  file[4], nfile;           /* bancs décodés qui attendent l'affichage */
   u8  libre;                    /* prochain banc à remplir */
   u8  pret_vu, vordy_fait, premier, son_attend_image;
   u32 horloge;                  /* dixièmes de tic à 90 kHz depuis le dernier changement d'image */
   u8  champ;
   u8  cadence;                  /* code de cadence de la séquence */
   u8  dernier;                  /* dernière image affichée */
   /* son */
   u8  son_demarre;
   u32 son_frac;
   /* sortie vers l'hôte (A5H) */
   u32 rgb_pos, rgb_nb;
} C;

/* Travaux de copie A7H à AAH (RE mpeg-card/task-9.md « Jobs ») : un seul à la fois, un secteur par
   passage de MpegCarteExec (la tâche 9 de la carte en déplace un par tour de sa boucle).
   PROVISOIRE : la durée d'un passage n'est pas mesurée (la carte fait 4 blocs de 512 octets par
   secteur, mot par mot, à travers la fenêtre de sa mémoire). */
static struct {
   u8  type;                     /* 0 aucun, sinon la commande (A7H à AAH) */
   u8  sel[3];                   /* filtres (A7H, A9H) ou partitions (A8H, AAH) : Y, Cr, Cb */
   u8  banc, efface;             /* A7H, A8H : banc d'images ; A8H : mode d'effacement */
   u16 pos;                      /* AAH : position dans la partition (FFFFH : la dernière) */
   u16 msp, nb, fait;            /* secteur MPEG suivant, nombre demandé (AAH FFFFH : jusqu'au bout), faits */
   u8  plan;                     /* A7H : plan en cours */
   u32 off[3];                   /* octets copiés de chaque plan */
   u16 pris[3];                  /* A8H, mode 0 : secteurs pris dans la partition de chaque plan */
} T;

/* Tampon de secteurs MPEG (guide 6.3) : 256 secteurs de 2048 octets, le secteur n à l'octet
   2048 × n de la mémoire de la carte. PROVISOIRE : sur la carte, la même mémoire porte les bancs
   d'images ; ici les deux sont séparés (le mode tampon de secteurs n'affiche rien). */
#define MSP_NB 256
static u8 memoire[MSP_NB * 2048];

/* Ajouts de la section MPEG version 3 (relevés sur console du 19 décembre 2026,
   docs/modernisation/MPEG_LOGICIELS.md, « À corriger dans Mimas ») ; à part de C pour que les
   sauvegardes plus anciennes se relisent. */
static struct {
   u8  balayage;                 /* dernier balayage accepté par 94H (bit 0 : non entrelacé, bit 1 : PAL) */
   u8  erreur_video;             /* erreur du décodeur vue : VDERR et bit 7 de l'état vidéo à l'intervalle */
   u8  erreur_son;               /* erreur du décodeur du son (capture A) : ADERR, bit 5 de l'état audio */
   u8  bit_affiche;              /* état matériel « image affichée » (bit 1 de l'état vidéo) */
} N;

static u8 version_branchee;      /* version du code SH-1 de la carte branchée : 1 NTSC, 2 MK-80310 */
static u8 *rom;                  /* ROM de la carte (512 Ko), facultative */
static u8 *rom_mimas(void);     /* ROM du lecteur Video CD de Mimas (sans ROM fournie) */
static MpegSortie sortie;
static int journal = -1;

#define LOG(...) do { if (journal) fprintf(stderr, "[mpeg] " __VA_ARGS__); } while (0)

/* ------------------------------------------------------------------------ */

static void drapeau(u32 f) {
   C.drapeaux |= f;
   if (f & C.masque) Cs2LeveIRQ(HIRQ_MPST);
}

static u8 actst(void) {
   return (u8)((C.etat[P_SON] << 4) | (C.decode_arret ? 8 : 0) | C.etat[P_VID]);
}

/* Réponse d'état MPEG (guide 7.2.1, RE entrée 68) */
static void rapport(u8 statut) {
   Cs2Area->reg.CR1 = (u16)((statut << 8) | actst());
   Cs2Area->reg.CR2 = C.vcnt;
   Cs2Area->reg.CR3 = (u16)((C.pict << 8) | C.stat_a);
   Cs2Area->reg.CR4 = C.stat_v;
   Cs2LeveIRQ(HIRQ_CMOK);
}
static void rapport_ok(void) { rapport(Cs2Area->status); }
static void rapport_wait(void) { rapport((u8)(Cs2Area->status | STAT_WAIT)); }
static void rejet(void) {
   Cs2Area->reg.CR1 = (u16)((STAT_REJECT << 8) | 0xFF);
   Cs2Area->reg.CR2 = 0xFFFF;
   Cs2Area->reg.CR3 = 0xFFFF;
   Cs2Area->reg.CR4 = 0xFFFF;
   Cs2LeveIRQ(HIRQ_CMOK);
}

/* ------------------------------------------------------------------------ */
/* Secteurs                                                                 */
/* ------------------------------------------------------------------------ */

static partition_struct *partition(int p) {
   if (p >= MAX_SELECTORS) return NULL;
   return &Cs2Area->partition[p];
}

/* Données utiles d'un secteur tel que le bloc CD l'a rangé (selon la longueur de secteur). */
static const u8 *donnees(block_struct *b, u32 *len) {
   switch (b->size) {
      case 2352:
         if (b->data[15] == 2) { *len = (b->data[18] & 0x20) ? 2324 : 2048; return b->data + 24; }
         *len = 2048; return b->data + 16;
      case 2340:
         if (b->data[3] == 2) { *len = (b->data[6] & 0x20) ? 2324 : 2048; return b->data + 12; }
         *len = 2048; return b->data + 4;
      case 2336: *len = (b->data[2] & 0x20) ? 2324 : 2048; return b->data + 8;
      case 2324: *len = 2324; return b->data;
      default:   *len = 2048; return b->data;
   }
}

static u8 sous_mode(block_struct *b) {
   if (b->size == 2352 && b->data[15] == 2) return b->data[18];
   return b->sm;
}

/* Un secteur de fin (sous-mode : EOR bit 0, ou EOF bit 7) est déjà dans la partition de la partie :
   le flux est complet même s'il ne remplit pas le tampon (image fixe d'un Video CD : quelques
   secteurs, le dernier marqué EOF par vcdimager). */
static int fin_dans_partition(int partie) {
   partition_struct *pt = partition(C.con[0][partie].part);
   int i;
   if (!pt) return 0;
   for (i = C.pos[partie]; i < pt->numblocks; i++) if (pt->block[i] && (sous_mode(pt->block[i]) & 0x81)) return 1;
   return 0;
}

static int nb_secteurs(int partie, int suivant) {
   partition_struct *pt = partition(C.con[suivant][partie].part);
   u16 pos = suivant ? C.pos_suiv[partie] : C.pos[partie];
   if (!pt) return 0;
   return pt->numblocks > pos ? pt->numblocks - pos : 0;
}

static void retire_secteur(partition_struct *pt, int i) {
   pt->size -= pt->block[i]->size;
   Cs2FreeBlock(pt->block[i]);
   pt->block[i] = NULL;
   pt->blocknum[i] = 0xFF;
   Cs2SortBlocks(pt);
   pt->numblocks--;
}

/* Passe le secteur à la position : effacé en mode effacement, sinon la position avance. */
static void passe_secteur(int partie, int suivant) {
   MpCon *c = &C.con[suivant][partie];
   partition_struct *pt = partition(c->part);
   u16 *pos = suivant ? &C.pos_suiv[partie] : &C.pos[partie];
   if (!pt || *pos >= pt->numblocks) return;
   if (c->mode & CM_DEL) retire_secteur(pt, *pos);
   else (*pos)++;
}

static u64 lit_pts(const u8 *p) {
   return ((u64)((p[0] >> 1) & 7) << 30) | ((u64)p[1] << 22) | ((u64)(p[2] >> 1) << 15)
        | ((u64)p[3] << 7) | (p[4] >> 1);
}

/* En-tête de paquet MPEG-1 après le champ de longueur (RE task-8.md, « Packet headers »).
   Retourne la longueur de l'en-tête, -1 s'il est mauvais. */
static int entete_paquet(const u8 *p, int n, int *a_pts, u64 *pts, u32 *std) {
   int i = 0;
   *a_pts = 0;
   while (i < n && p[i] == 0xFF) i++;
   if (i < n && (p[i] & 0xC0) == 0x40) {
      if (std) *std = (u32)(((p[i] & 0x1F) << 8) | p[i + 1]) * ((p[i] & 0x20) ? 1024 : 128);
      i += 2;
   }
   if (i >= n) return -1;
   if ((p[i] & 0xF0) == 0x20) { *a_pts = 1; *pts = lit_pts(p + i); return i + 5; }
   if ((p[i] & 0xF0) == 0x30) { *a_pts = 1; *pts = lit_pts(p + i); return i + 10; }
   if (p[i] == 0x0F) return i + 1;
   /* en-tête MPEG-2 (non attendu sur la carte) */
   if ((p[i] & 0xC0) == 0x80 && i + 3 <= n) {
      int hl = p[i + 2];
      if ((p[i + 1] & 0x80) && i + 8 <= n) { *a_pts = 1; *pts = lit_pts(p + i + 3); }
      return i + 3 + hl;
   }
   return -1;
}

/* Paquet accepté pour la partie selon le flux demandé (9DH) */
static int paquet_pour(int partie, int suivant, u8 id, u8 canal) {
   MpStm *s = &C.stm[suivant][partie];
   if (partie == P_VID) {
      if (id < 0xE0 || id > 0xEF) return 0;
      if ((s->mode & 0x02) && (id & 0x0F) != (s->id & 0x0F)) return 0;
   } else {
      if (id < 0xC0 || id > 0xDF) return 0;
      if ((s->mode & 0x02) && (id & 0x1F) != (s->id & 0x1F)) return 0;
   }
   if ((s->mode & 0x20) && canal != s->canal) return 0;
   return 1;
}

typedef struct {
   int trouve;       /* un paquet de la partie */
   int autre;        /* un paquet qui n'est pas de la partie */
   int fin;          /* code de fin du système */
   int sans_pack;    /* données sans en-tête de pack (ou couche élémentaire) : le secteur entier */
   int a_pts;
   u64 pts;
   u32 std;
} Analyse;

/* Parcourt un secteur de la couche système ; envoie au décodeur ce qui est pour la partie
   (si envoie), à partir du premier paquet avec PTS si depuis_pts. */
static void analyse_secteur(int partie, int suivant, block_struct *b, int envoie, int depuis_pts, Analyse *a) {
   u32 len, i = 0;
   const u8 *d = donnees(b, &len);
   MpCon *c = &C.con[suivant][partie];
   memset(a, 0, sizeof(*a));
   /* couche élémentaire, ou couche système sans en-tête de pack : le secteur compte entier
      (RE task-9.md « The video » : « Data without a pack ... starts the stream at once » ;
      task-8.md « Video data » : mode 1 et forme 1, 2048 octets, forme 2, 2324). Vatlva. */
   if ((c->couche & 0x01) || len < 4 || !(d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 0xBA)) {
      /* son de la couche système : seulement un paquet après un en-tête de pack (RE task-8.md, « Audio
         data ») ; un secteur sans pack n'est pas du son (ASERR) et il est sauté. La vidéo, elle, part
         entière (« Video data » : forme 2, 2324 octets). Disque témoin « Crocodile Dundee II » :
         secteurs nuls marqués son ou vidéo ; ASERR et VDERR sur console. */
      if (partie == P_SON && !(c->couche & 0x01)) { a->autre = 1; return; }
      a->trouve = 1;
      a->sans_pack = 1;
      if (len >= 4 && d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 0xB9) a->fin = 1;
      if (envoie) {
         if (partie == P_VID) MpegDecVideoPousse(d, len); else MpegDecSonPousse(d, len);
      }
      return;
   }
   /* Couche système (RE task-8.md, « Video data » et « Audio data ») : après l'en-tête de pack, un
      seul paquet est lu. Un en-tête de système à sa place fait sauter le secteur ; un paquet qui
      n'est pas de la partie (autre type, autre flux, bourrage) est une erreur de données (VSERR,
      ASERR) et le secteur est sauté ; seules les données du paquet partent, ce qui le suit dans le
      secteur (bourrage, code de fin) reste. Relevés console du 19 décembre : ASERR avec un vrai
      flux de Video CD. */
   while (i + 4 <= len) {
      u8 code;
      u32 l;
      if (!(d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1)) break;
      code = d[i + 3];
      if (code == 0xB9) { a->fin = 1; i += 4; break; }
      if (code == 0xBA) {
         if (i + 4 < len && (d[i + 4] & 0xC0) == 0x40) i += 14 + (i + 13 < len ? (d[i + 13] & 7) : 0);
         else i += 12;
         continue;
      }
      if (code == 0xBB) break;                    /* en-tête de système : secteur sauté */
      if (i + 6 > len) break;
      l = ((u32)d[i + 4] << 8) | d[i + 5];
      if (code >= 0xC0 && code <= 0xEF && paquet_pour(partie, suivant, code, b->cn)) {
         u32 fin_paquet = i + 6 + l;
         int a_pts = 0, h;
         u64 pts = 0;
         u32 std = 0;
         if (fin_paquet > len) fin_paquet = len;
         h = entete_paquet(d + i + 6, (int)(fin_paquet - i - 6), &a_pts, &pts, &std);
         if (h >= 0) {
            if (a_pts) { a->a_pts = 1; a->pts = pts; }
            if (std) a->std = std;
            a->trouve = 1;
            if (envoie && (!depuis_pts || a_pts)) {
               const u8 *pl = d + i + 6 + h;
               u32 n = fin_paquet - (i + 6 + h);
               if (partie == P_VID) {
                  /* La vidéo part par mots de 16 bits (DMA, RE bugs-and-oddities.md, entrée 51) : depuis
                     le début des données arrondi au pair dans le secteur (un début impair envoie l'octet
                     d'avant), et une longueur impaire laisse le dernier octet. Validé sur console le 19
                     décembre : charges paires (2296, 2304 + 1 octet FFH) jouées ; charge impaire de
                     ffmpeg (2305) décalée d'un octet, VDERR et reprise. */
                  if ((pl - b->data) & 1) pl--;
                  n &= ~1u;
                  MpegDecVideoPousse(pl, n);
               } else MpegDecSonPousse(pl, n);
               if (partie == P_SON && a_pts) C.pts_a = (pts - 783) & 0x1FFFFFFFFull;
            }
         } else a->autre = 1;                     /* en-tête de paquet mauvais */
      } else a->autre = 1;
      i += 6 + l;
      break;                                      /* un seul paquet par secteur */
   }
   /* code de fin dans le dernier mot long des données d'un secteur du système */
   if (len >= 4 && d[len - 4] == 0 && d[len - 3] == 0 && d[len - 2] == 1 && d[len - 1] == 0xB9) a->fin = 1;
}

/* ------------------------------------------------------------------------ */
/* Préparation d'une connexion (RE task-9.md, « Preparations »)             */
/* ------------------------------------------------------------------------ */

static void prepare(int partie, int suivant) {
   partition_struct *pt;
   u16 *pos;
   MpCon *c = &C.con[suivant][partie];
   if (suivant ? (C.prepare[partie] & 2) : (C.prepare[partie] & 1)) return;
   if (!suivant && C.etat[partie] != E_PREP1) return;
   if (suivant && !C.suivant[partie]) return;
   pt = partition(c->part);
   if (!pt) return;
   pos = suivant ? &C.pos_suiv[partie] : &C.pos[partie];
   while (*pos < pt->numblocks) {
      Analyse a;
      block_struct *b = pt->block[*pos];
      if (!b) break;
      analyse_secteur(partie, suivant, b, 0, 0, &a);
      if (a.trouve && (a.sans_pack || a.a_pts || (partie == P_VID && (c->mode & CM_IGPTS)))) {
         if (!suivant) {
            if (partie == P_VID) {
               if (a.a_pts) { C.pts_v1 = a.pts; C.pts_v_vu = 1; }
               /* taille du tampon STD du flux en secteurs, 28 sans pack (RE task-9.md, « The
                  video ») ; un flux système sans taille P-STD dans son premier paquet (multiplexage de
                  ffmpeg) n'en donne aucune : le transfert automatique part alors sur 16 Ko seulement
                  (guide Sega, MPEG part : « taille du tampon STD + 16 Ko »), et la console reste en
                  reprise (relevés du 19 décembre). PROVISOIRE : valeur gardée par la carte sans P-STD. */
               C.tampon_std = a.std ? (a.std + 2047) / 2048 : (a.sans_pack ? 28 : 0);
            } else if (a.a_pts) C.pts_a = (a.pts - 783) & 0x1FFFFFFFFull;
            C.etat[partie] = E_PREP2;
            C.prepare[partie] |= 1;
            LOG("préparation %s faite, partition %d position %d\n", partie ? "vidéo" : "son", c->part, *pos);
         } else {
            C.prepare[partie] |= 2;
         }
         return;
      }
      if (a.autre && !a.trouve) drapeau(partie == P_VID ? (suivant ? I_VNERR : I_VSERR) : (suivant ? I_ANERR : I_ASERR));
      /* secteur sauté */
      if (c->mode & CM_DEL) retire_secteur(pt, *pos);
      else (*pos)++;
   }
}

/* ------------------------------------------------------------------------ */
/* Alimentation des décodeurs pendant le transfert                          */
/* ------------------------------------------------------------------------ */

static void bascule_suivant(int partie);
static void dump_image(void);

/* Envoie des secteurs au décodeur de la partie tant que son tampon a de la place. */
static void alimente(int partie) {
   u32 cap = partie == P_VID ? CAP_VIDEO : CAP_SON;
   MpCon *c = &C.con[0][partie];
   int envoyes = 0;
   while (!C.fin_flux[partie]) {
      partition_struct *pt = partition(c->part);
      block_struct *b;
      Analyse a;
      u8 sm;
      u32 attente = partie == P_VID ? MpegDecVideoEnAttente() : MpegDecSonEnAttente();
      if (attente >= cap) break;
      if (!pt || C.pos[partie] >= pt->numblocks) {
         /* plus de secteur à la position quand le décodeur en demande : tampon de partition vide,
            reprise (état 6), sans attendre que le décodeur ait vidé ce qu'il a reçu (RE task-8.md,
            « Sector feeds »). Avant : seulement sous 2 Ko d'avance, et la console restait en
            reprise là où Mimas continuait (relevés du 19 décembre). */
         if (partie == P_VID) C.stat_v |= SV_VIDE; else C.stat_a |= SA_VIDE;
         if (C.etat[partie] == E_TRNS) {
            C.etat_ancien[partie] = C.etat[partie];
            C.etat[partie] = E_RCV;
            LOG("%s : partition vide, reprise\n", partie ? "vidéo" : "son");
         }
         break;
      }
      b = pt->block[C.pos[partie]];
      sm = sous_mode(b);
      analyse_secteur(partie, 0, b, 1, 0, &a);
      if (!a.trouve && a.autre) {
         drapeau(partie == P_VID ? I_VSERR : I_ASERR);
         if (partie == P_VID) C.stat_v |= SV_ERR; else C.stat_a |= SA_ERR;
      }
      if (sm & 0x10) drapeau(partie == P_VID ? I_VTRG : I_ATRG);
      if (sm & 0x01) drapeau(partie == P_VID ? I_VEOR : I_AEOR);
      passe_secteur(partie, 0);
      envoyes++;
      /* fin : bit EOR, ou EOF (fin de fichier : PROVISOIRE, le guide ne parle que d'EOR ; les images
         fixes de vcdimager n'ont qu'EOF), ou code de fin du système */
      if (((c->mode & CM_EOR) && (sm & 0x81)) || ((c->mode & CM_SEC) && a.fin)) {
         LOG("%s : fin du flux\n", partie ? "vidéo" : "son");
         C.fin_flux[partie] = 1;
         if (C.suivant[partie] && (C.prepare[partie] & 2)) {
            if (partie == P_VID) C.etat[partie] = E_CHNG;     /* bascule à l'intervalle suivant */
            else bascule_suivant(P_SON);
         } else {
            C.etat[partie] = E_STOP;
            if (partie == P_VID) { MpegDecVideoFin(); C.jeu &= ~J_VCON; }
         }
         break;
      }
   }
   if (envoyes) { if (partie == P_VID) C.stat_v &= ~SV_VIDE; else C.stat_a &= ~SA_VIDE; }
}

static void bascule_suivant(int partie) {
   C.con[0][partie] = C.con[1][partie];
   C.stm[0][partie] = C.stm[1][partie];
   C.pos[partie] = C.pos_suiv[partie];
   C.suivant[partie] = 0;
   C.prepare[partie] = 1;
   C.fin_flux[partie] = 0;
   C.etat[partie] = E_TRNS;
   if (partie == P_VID) {
      drapeau(I_VSCHG);
      C.pts_v2 = C.pts_v1;
   } else drapeau(I_ASCHG | I_AOSTRT);
   LOG("%s : bascule vers la connexion suivante\n", partie ? "vidéo" : "son");
}

/* ------------------------------------------------------------------------ */
/* Images                                                                   */
/* ------------------------------------------------------------------------ */

static u32 duree_image(void) {   /* en dixièmes de tic 90 kHz */
   switch (C.cadence) {
      case 1: case 2: return 37538;
      case 3: return 36000;
      default: return 30030;
   }
}

static u32 duree_champ(void) {
   return yabsys.IsPal ? 18000 : 15015;
}

/* Décode jusqu'à remplir la file (deux images d'avance, comme la carte avec ses bancs) */
static void decode(void) {
   while (C.nfile < 2) {
      MpegDecEvt e;
      u8 banc = C.libre;
      MpegImage *img;
      int i, pris = 0;
      /* le banc ne doit être ni affiché ni en file */
      for (i = 0; i < 4 && !pris; i++) {
         int k, occupe = (C.affiche == (s8)banc);
         for (k = 0; k < C.nfile; k++) if (C.file[k] == banc) occupe = 1;
         if (!occupe) pris = 1; else banc = (banc + 1) & 3;
      }
      img = MpegDecBanc(banc);
      if (!MpegDecVideoDecode(img, &e)) {
         if (e.images) {
            drapeau(I_PSTRT);
            C.pict = e.derniere.type;
            if (e.gop) drapeau(I_GSTRT);
            if (e.sequence) drapeau(I_SQSTRT);
         }
         if (e.fin_sequence && !C.decode_arret) { drapeau(I_SQEND); C.decode_arret = 1; }
         break;
      }
      if (e.images) {
         drapeau(I_PSTRT);
         C.pict = e.derniere.type;
         if (e.gop) drapeau(I_GSTRT);
         if (e.sequence) drapeau(I_SQSTRT);
         C.decode_arret = 0;
      }
      {
         int w, h, cad;
         if (MpegDecVideoTaille(&w, &h, &cad)) C.cadence = (u8)cad;
      }
      C.file[C.nfile++] = banc;
      C.libre = (banc + 1) & 3;
   }
}

static void montre_suivante(void) {
   int k;
   C.affiche = (s8)C.file[0];
   for (k = 1; k < C.nfile; k++) C.file[k - 1] = C.file[k];
   C.nfile--;
   C.stat_v |= SV_UPDPIC;
   C.stat_v &= ~(SV_1STPIC | SV_LSTPIC);
   C.pts_v2 += duree_image() / 10;
   dump_image();
}

/* Intervalle de la partie vidéo en transfert (ou qui vide ce qui reste après la fin du flux) */
static void video_intervalle(void) {
   int pause = !(C.mode & MO_NPAUSE);
   int gel = !(C.mode & MO_NGEL);
   int decode_on = (C.controle & 1) != 0;

   C.stat_v &= ~(SV_UPDPIC | SV_PAUSE | SV_FREEZE | SV_DEC);
   if (pause) C.stat_v |= SV_PAUSE;
   if (gel) C.stat_v |= SV_FREEZE;

   if (C.etat[P_VID] == E_TRNS) alimente(P_VID);
   if (decode_on && !(pause && C.premier)) {
      decode();
      if (C.nfile) C.stat_v |= SV_DEC;
   }
   /* prêt : deux images d'avance, ou la dernière d'un flux fini (image fixe seule, menus des Video CD) */
   if (!C.pret_vu && (C.nfile >= 2 || (C.nfile >= 1 && (C.fin_flux[P_VID] || C.etat[P_VID] == E_STOP)))) {
      C.pret_vu = 1;
      C.stat_v |= SV_RDY;
      if (!C.vordy_fait) { C.vordy_fait = 1; drapeau(I_VORDY); }
      return;   /* affichage à l'intervalle suivant */
   }
   if (!C.pret_vu) return;

   if (!C.premier) {
      if (pause) return;   /* prêt sans affichage : la première avance montre l'image */
      if (!C.nfile) return;
      montre_suivante();
      C.premier = 1;
      C.horloge = 0;
      C.stat_v |= SV_1STPIC;
      C.pts_v2 = C.pts_v1;
      drapeau(I_VOSTRT);
      if (C.son_attend_image) {
         C.son_attend_image = 0;
         C.etat[P_SON] = E_TRNS;
         C.son_demarre = 1;
         drapeau(I_AORDY | I_AOSTRT);
      }
      return;
   }
   if (pause) return;
   C.horloge += duree_champ();
   if (C.horloge >= duree_image()) {
      C.horloge -= duree_image();
      if (C.nfile) {
         if (gel) {
            /* gel : le décodage continue, l'affichage garde l'image */
            int k;
            for (k = 1; k < C.nfile; k++) C.file[k - 1] = C.file[k];
            C.nfile--;
            C.stat_v |= SV_UPDPIC;
         } else montre_suivante();
      } else if (C.fin_flux[P_VID] || C.etat[P_VID] == E_STOP) {
         C.stat_v |= SV_LSTPIC;
      }
   }
}

/* Échantillons du son pour un intervalle, vers l'entrée CD du SCSP */
static void son_intervalle(void) {
   static s16 tmp[2048 * 2];
   u32 freq = 44100, n, fait;
   u32 par_champ_num = yabsys.IsPal ? 50 : 5994;     /* champs par seconde (x100 en NTSC) */
   if (C.etat[P_SON] == E_TRNS) alimente(P_SON);
   if (!C.son_demarre) return;
   /* pause (96H) en lecture synchronisée : le son s'arrête avec l'image, sans rien consommer, pour
      repartir ensemble. PROVISOIRE : le guide ne dit pas ce que fait le son pendant la pause. */
   if ((C.jeu & J_SYNC) && !(C.mode & MO_NPAUSE) && C.premier) return;
   C.stat_a |= SA_DEC;
   if (yabsys.IsPal) { C.son_frac += freq; n = C.son_frac / 50; C.son_frac %= 50; }
   else { C.son_frac += freq * 100; n = C.son_frac / par_champ_num; C.son_frac %= par_champ_num; }
   if (n > 2048) n = 2048;
   fait = MpegDecSonEchantillons(tmp, n);
   if (fait < n) {
      memset(tmp + fait * 2, 0, (n - fait) * 4);
      if (C.etat[P_SON] != E_TRNS && !MpegDecSonEnAttente()) { C.son_demarre = 0; C.stat_a &= ~SA_DEC; }
   }
   if (C.mot884 & 0x0400) { u32 k; for (k = 0; k < n; k++) tmp[k * 2] = 0; }       /* gauche coupée */
   if (C.mot884 & 0x0800) { u32 k; for (k = 0; k < n; k++) tmp[k * 2 + 1] = 0; }   /* droite coupée */
   ScspReceiveMpeg(tmp, n);
}

/* ------------------------------------------------------------------------ */
/* Intervalle (RE extensions.md « Capture B » et task-8.md « Card events ») */
/* ------------------------------------------------------------------------ */

/* MIMAS_MPEG_DUMP=dossier : chaque image affichée (une sur MIMAS_MPEG_DUMP_PAS) en PPM. Outil d'étude. */
static void dump_image(void) {
   static int pas = -1, n = 0;
   static const char *dossier;
   char nom[512];
   const MpegImage *im;
   FILE *f;
   int x, y;
   if (pas < 0) { const char *e = getenv("MIMAS_MPEG_DUMP_PAS"); dossier = getenv("MIMAS_MPEG_DUMP"); pas = e ? atoi(e) : 30; if (pas < 1) pas = 1; }
   if (!dossier || C.affiche < 0) return;
   if ((n++ % pas) != 0) return;
   im = MpegDecBanc(C.affiche);
   snprintf(nom, sizeof(nom), "%s/mpeg_%06u_%05d.ppm", dossier, yabsys.frame_count, n - 1);
   f = fopen(nom, "wb");
   if (!f) return;
   fprintf(f, "P6\n%d %d\n255\n", im->largeur, im->hauteur);
   for (y = 0; y < im->hauteur; y++) for (x = 0; x < im->largeur; x++) {
      int Y = (im->y[y * im->largeur + x] - 16) * 298;
      int Cb = im->cb[(y / 2) * (im->largeur / 2) + x / 2] - 128, Cr = im->cr[(y / 2) * (im->largeur / 2) + x / 2] - 128;
      int r = (Y + 409 * Cr + 128) >> 8, g = (Y - 100 * Cb - 208 * Cr + 128) >> 8, b = (Y + 516 * Cb + 128) >> 8;
      fputc(r < 0 ? 0 : r > 255 ? 255 : r, f); fputc(g < 0 ? 0 : g > 255 ? 255 : g, f); fputc(b < 0 ? 0 : b > 255 ? 255 : b, f);
   }
   fclose(f);
}

/* Erreurs des décodeurs (RE extensions.md, « Capture A » et « Capture B » ; task-8.md, « Intervals »
   et « Decode errors ») : VDERR (bit 15 de l'état du décodeur vidéo), puis bit 7 de l'état vidéo à
   l'intervalle ; ADERR et bit 5 de l'état audio pour le son. La reprise du décodeur (remise à zéro
   du VLD, impulsion du bit de décodage) n'a pas d'effet ici : le décodeur cherche lui-même le code de
   départ suivant. Relevés console du 19 décembre : VDERR, ADERR et ASERR aussi avec un vrai flux. */
static void erreurs_decodeur(void) {
   if (MpegDecVideoErreurs()) { N.erreur_video = 1; drapeau(I_VDERR); }
   if (MpegDecSonErreurs()) { N.erreur_son = 1; C.stat_a |= SA_ERR; drapeau(I_ADERR); }
   if (MpegDecSonIllegal()) C.stat_a |= SA_ILG; else C.stat_a &= ~SA_ILG;
   if (C.drapeaux & I_VDERR) C.stat_v |= SV_ERR;
}

void MpegCarteIntervalle(void) {
   int p;
   static u32 n_iv;
   if (!C.presente || !C.active) return;
   if (journal > 0 && (n_iv++ % 60) == 0)
      LOG("image %u : états v%d a%d, décodage %d, file %d, affiché %d, attente v %u a %u, partitions %d/%d, son %d, drapeaux %06x, mode %02x contrôle %04x, CD %02x FAD %u\n",
          yabsys.frame_count, C.etat[P_VID], C.etat[P_SON], !C.decode_arret, C.nfile, C.affiche, MpegDecVideoEnAttente(), MpegDecSonEnAttente(),
          nb_secteurs(P_VID, 0), nb_secteurs(P_SON, 0), C.son_demarre, C.drapeaux, C.mode, C.controle, Cs2Area->status, Cs2Area->FAD);
   Cs2LeveIRQ(HIRQ_MPCM);
   if ((C.mode & (MO_VSYNC | MO_FILM)) == (MO_VSYNC | MO_FILM)) C.vcnt++;
   /* Bits matériels de l'état vidéo, remplacés à chaque intervalle (RE extensions.md, « Capture B »).
      Champ : il n'alterne qu'en balayage entrelacé (bit 0 du balayage clair) ; relevés sur console en
      PAL non entrelacé (03H) : jamais posé. Image affichée (bit 1) : posé quand le décodeur montre
      une image (relevés console 0103H à 0143H pendant la vidéo ; Mimas rendait 0101H). PROVISOIRE :
      moment exact où le bit tombe. */
   C.champ ^= 1;
   if (C.champ && !(N.balayage & 1)) C.stat_v |= SV_FIELD; else C.stat_v &= ~SV_FIELD;
   N.bit_affiche = C.affiche >= 0 && !(C.controle & 0x0002) && (C.mode & MO_VDP2);
   if (N.bit_affiche) C.stat_v |= SV_DISP; else C.stat_v &= ~SV_DISP;
   erreurs_decodeur();

   /* sortie du son : bits 6 et 7 de l'état audio = bits 10 et 11 du registre, inversés */
   C.stat_a = (u8)((C.stat_a & ~(SA_OUTL | SA_OUTR)) | ((C.mot884 & 0x0400) ? 0 : SA_OUTL) | ((C.mot884 & 0x0800) ? 0 : SA_OUTR));

   /* comptes à rebours du ralenti et du stroboscope (RE « Countdowns ») */
   if ((C.etat[P_VID] == E_TRNS || C.etat[P_VID] == E_CHNG) && (C.mode & (MO_VSYNC | MO_FILM)) == (MO_VSYNC | MO_FILM)) {
      if (C.pause_etat == 5 && C.pause_iv > 1 && --C.pause_cpt <= 1) { C.pause_cpt = C.pause_iv; C.mode |= MO_NPAUSE; }
      if (C.gel_etat == 5 && C.gel_iv > 1 && --C.gel_cpt <= 1) { C.gel_cpt = C.gel_iv; C.mode |= MO_NGEL; }
   }

   for (p = 0; p < 2; p++) {
      prepare(p, 0);
      prepare(p, 1);
   }

   /* vidéo */
   switch (C.etat[P_VID]) {
      case E_PREP2: {
         /* départ du transfert (RE « Starting a transfer », entrée 74) */
         int ok = 1;
         if (C.jeu & J_AUTOV) ok = nb_secteurs(P_VID, 0) >= (int)(C.tampon_std + 8) || fin_dans_partition(P_VID);
         if ((C.jeu & J_SYNC) && C.etat[P_SON] < E_PREP2) ok = 0;
         if (ok) {
            if (C.vbv_vide) { MpegDecVideoRaz(); C.nfile = 0; C.pret_vu = 0; C.premier = 0; C.vordy_fait = 0; }
            if (C.mode & MO_FILM) C.controle |= 1;
            C.etat[P_VID] = E_TRNS;
            C.fin_flux[P_VID] = 0;
            C.decode_arret = 1;
            drapeau(I_VSRDY);
            LOG("vidéo : transfert (%d secteurs)\n", nb_secteurs(P_VID, 0));
         }
         break;
      }
      case E_CHNG:
         video_intervalle();
         if (C.nfile == 0 || C.etat[P_VID] == E_CHNG) {
            bascule_suivant(P_VID);
            C.fin_flux[P_VID] = 0;
         }
         break;
      case E_RCV: {
         /* Reprise (RE extensions.md, « Recovery », entrée 41) : la carte reçoit le mot de mode sans les
            bits 2 et 3 (pause) jusqu'à ce que la partition ait assez de secteurs, le tampon STD avec le
            transfert automatique, un secteur sinon ; puis l'état d'avant revient. Relevé console en
            reprise : état vidéo 0106H (prête, pause, image affichée ; décodage arrêté). */
         int seuil = (C.jeu & J_AUTOV) && C.tampon_std > 1 ? (int)C.tampon_std : 1;   /* 0 secteur : reste */
         C.stat_v = (u16)((C.stat_v & ~(SV_DEC | SV_UPDPIC | SV_FREEZE)) | SV_PAUSE);
         if (nb_secteurs(P_VID, 0) >= seuil) { C.etat[P_VID] = C.etat_ancien[P_VID]; C.stat_v &= ~SV_VIDE; }
         break;
      }
      default:
         break;
   }
   if (C.etat[P_VID] == E_TRNS || (C.etat[P_VID] == E_STOP && (C.nfile || C.affiche >= 0)))
      video_intervalle();

   /* son */
   switch (C.etat[P_SON]) {
      case E_PREP2: {
         int ok = (C.jeu & J_AUTOA) ? (nb_secteurs(P_SON, 0) >= 2 || fin_dans_partition(P_SON)) : 1;
         if (ok) {
            if ((C.jeu & J_SYNC) && (C.jeu & J_AUTOA) && !C.premier) {
               if (!C.son_attend_image) { C.son_attend_image = 1; drapeau(I_ASRDY); MpegDecSonRaz(); C.son_frac = 0; }
               /* le son se remplit en attendant la première image */
               alimente(P_SON);
            } else {
               if (!C.son_attend_image) { MpegDecSonRaz(); C.son_frac = 0; }
               C.son_attend_image = 0;
               C.etat[P_SON] = E_TRNS;
               C.son_demarre = 1;
               drapeau(I_ASRDY | I_AORDY | I_AOSTRT);
            }
         }
         break;
      }
      case E_RCV:
         if (nb_secteurs(P_SON, 0) >= 4) { C.etat[P_SON] = C.etat_ancien[P_SON]; C.stat_a &= ~SA_VIDE; }
         break;
      default:
         break;
   }
   son_intervalle();
}

static void travail(void);

void MpegCarteExec(void) {
   int p;
   if (!C.presente || !C.active) return;
   for (p = 0; p < 2; p++) {
      if (C.etat[p] == E_PREP1) prepare(p, 0);
      if (C.suivant[p] && !(C.prepare[p] & 2)) prepare(p, 1);
   }
   if (T.type) travail();
}

/* ------------------------------------------------------------------------ */
/* Mise en route (RE extensions.md, « Card activation »)                    */
/* ------------------------------------------------------------------------ */

static void etat_initial(void) {
   int i;
   C.etat[0] = C.etat[1] = E_STOP;
   C.etat_ancien[0] = C.etat_ancien[1] = E_STOP;
   C.decode_arret = 1;
   C.jeu = 0x67;                 /* 0x67818022 : lecture, décodage, carte, pause */
   C.tampon_secteurs = 0;
   C.controle = 0x88FE;          /* entrée 33 : décodage coupé, affichage éteint, fondu nul */
   C.mode = 0xF3;
   C.mot86a = 0xFF7E;
   C.bord = 0x8000;
   C.effets[0] = C.effets[1] = C.effets[2] = 0;
   memset(C.fen, 0, sizeof(C.fen));
   C.fen[1][0] = C.fen[1][1] = 1;       /* agrandissement 1 */
   C.fen[3][0] = 352; C.fen[3][1] = 240;
   C.fen[4][0] = 150; C.fen[4][1] = 38;
   C.drapeaux = 0;
   C.pict = 0;
   C.stat_a = SA_OUTL | SA_OUTR;
   C.stat_v = 0;
   C.vcnt = 0;
   C.pause_iv = C.gel_iv = 0;
   C.pause_cpt = C.gel_cpt = 0;
   C.pause_etat = C.gel_etat = 2;
   C.mot884 = 0x8209;
   for (i = 0; i < 2; i++) {
      C.con[0][i].mode = C.con[1][i].mode = 0;
      C.con[0][i].couche = C.con[1][i].couche = 0;
      C.con[0][i].part = C.con[1][i].part = 0xFF;
      memset(&C.stm[0][i], 0, sizeof(MpStm));
      memset(&C.stm[1][i], 0, sizeof(MpStm));
      C.pos[i] = C.pos_suiv[i] = 0;
      C.suivant[i] = 0;
      C.fin_flux[i] = 0;
      C.prepare[i] = 0;
   }
   C.tampon_std = 20;
   C.pts_v1 = C.pts_v2 = C.pts_a = 0;
   C.pts_v_vu = 0;
   C.affiche = -1;
   C.nfile = 0;
   C.libre = 0;
   C.pret_vu = C.vordy_fait = C.premier = C.son_attend_image = 0;
   C.horloge = 0;
   C.champ = 0;
   C.cadence = 4;
   C.son_demarre = 0;
   C.son_frac = 0;
   C.rgb_pos = C.rgb_nb = 0;
   C.vbv_vide = 0;
   memset(&T, 0, sizeof(T));     /* 93H efface les demandes de travaux : pas de MPED */
   MpegDecVideoRaz();
   MpegDecSonRaz();
}

/* ------------------------------------------------------------------------ */
/* Commandes                                                                */
/* ------------------------------------------------------------------------ */

static void cmd_90(void) { rapport_ok(); }

static void cmd_91(void) {
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | ((C.drapeaux >> 16) & 0xFF));
   Cs2Area->reg.CR2 = (u16)C.drapeaux;
   Cs2Area->reg.CR3 = 0;
   Cs2Area->reg.CR4 = 0;
   C.drapeaux = 0;
   C.stat_a &= ~SA_ERR;
   C.stat_v &= ~SV_ERR;
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_92(void) {
   C.masque = ((u32)(Cs2Area->reg.CR1 & 0xFF) << 16) | Cs2Area->reg.CR2;
   rapport_ok();
}

static void cmd_93(void) {
   int on = Cs2Area->reg.CR2 & 1;
   if (!C.version) {
      Cs2Area->reg.CR1 = 0xFF00; Cs2Area->reg.CR2 = 0; Cs2Area->reg.CR3 = 0; Cs2Area->reg.CR4 = 0;
      Cs2LeveIRQ(HIRQ_CMOK);
      return;
   }
   /* arrêt ou remise à zéro, puis mise en route (tâche 8) ; MPED à la fin. PROVISOIRE : immédiat. */
   C.active = 0;
   etat_initial();
   if (on) C.active = 1;
   rapport_ok();
   Cs2LeveIRQ(HIRQ_MPED);
   LOG("93 : carte %s\n", on ? "en route" : "arrêtée");
}

static void cmd_94(void) {
   u8 act = Cs2Area->reg.CR1 & 0xFF, tim = Cs2Area->reg.CR2 >> 8, out = Cs2Area->reg.CR2 & 0xFF, scan = Cs2Area->reg.CR3 >> 8;
   /* Contrôle du balayage par le code SH-1 de la carte (RE mpeg-firmware-revisions.md, « Video
      mode ») : la version 1 (cartes NTSC) rejette un balayage PAL (bit 1 posé), la version 2
      (MK-80310) un balayage NTSC (bit 1 clair) ; bit 7 posé : balayage inchangé. Relevé sur console
      PAL le 19 décembre : la MK-80310 rejette 94H avec le balayage 01H. PROVISOIRE : ordre exact
      rejet / autres champs. */
   if (!(scan & 0x80) && ((C.version == 1) == ((scan & 2) != 0))) {
      LOG("94 : balayage %02x rejeté par le code de la carte version %d\n", scan, C.version);
      rejet(); return;
   }
   if (!(act & 0x80)) {
      if (act == 2 || act > 4) { rejet(); return; }
      if (C.tampon_secteurs && act != 4) C.tampon_secteurs = 0;
      if (act == 4) { C.tampon_secteurs = 1; C.mode &= ~MO_NSBUF; }
      else {
         if (act & 2) C.controle &= ~0x0008; else C.controle |= 0x0008;
         if (act & 1) { C.mode &= ~MO_FILM; C.controle |= 1; }
         else { C.mode |= MO_FILM | MO_NSBUF; if (C.jeu & J_DECOFF) C.controle &= ~1; else C.controle |= 1; }
      }
   }
   if (!(tim & 0x80)) { if (tim == 0) C.mode |= MO_VSYNC; else C.mode &= ~MO_VSYNC; }
   if (!(out & 0x80)) { if (out == 0) C.mode |= MO_VDP2; else C.mode &= ~MO_VDP2; }
   /* balayage : bit 0 non entrelacé (sinon le champ alterne dans l'état vidéo), bit 1 PAL ; la cadence
      vient de la séquence */
   if (!(scan & 0x80)) N.balayage = scan;
   if ((C.mode & (MO_VSYNC | MO_FILM)) != (MO_VSYNC | MO_FILM)) C.jeu &= ~(J_SYNC0 | J_SYNC1 | J_SYNC);
   rapport_ok();
}

static void majsync(void) {
   if ((C.jeu & (J_SYNC0 | J_AUTOV | J_VCON | J_AUTOA)) == (J_SYNC0 | J_AUTOV | J_VCON | J_AUTOA)) C.jeu |= J_SYNC;
   else C.jeu &= ~J_SYNC;
}

static void cmd_95(void) {
   u8 ply = Cs2Area->reg.CR1 & 0xFF, ta = Cs2Area->reg.CR2 >> 8, tv = Cs2Area->reg.CR2 & 0xFF, dec = Cs2Area->reg.CR4 & 0xFF;
   C.jeu &= ~J_SYNC;
   if (!(tv & 0x80)) { if (tv & 1) C.jeu &= ~J_AUTOV; else C.jeu |= J_AUTOV; }
   if (!(ta & 0x80)) { if (ta & 1) C.jeu &= ~J_AUTOA; else C.jeu |= J_AUTOA; }
   if (!(ply & 0x80)) {
      if (ply & 1) C.jeu &= ~(J_SYNC0 | J_SYNC1);
      else if ((C.mode & (MO_VSYNC | MO_FILM)) == (MO_VSYNC | MO_FILM)) C.jeu |= J_SYNC0 | J_SYNC1;
   }
   majsync();
   if (!(dec & 0x80)) {
      if (dec & 1) { C.jeu |= J_DECOFF; C.controle &= ~1; }
      else { C.jeu &= ~J_DECOFF; C.controle |= 1; }
   }
   rapport_ok();
}

static void cmd_96(void) {
   u8 mute = Cs2Area->reg.CR1 & 0xFF;
   u16 pau = Cs2Area->reg.CR2, gel = Cs2Area->reg.CR4;
   if (!(mute & 0x80)) {
      C.mot884 &= ~0x0D00;
      if (mute & 1) C.mot884 |= 0x0800;   /* droite */
      if (mute & 2) C.mot884 |= 0x0400;   /* gauche */
      if (mute & 4) C.mot884 |= 0x0100;
   }
   if (pau != 0xFFFF && C.etat[P_VID] != E_RCV) {
      if (pau == 0) {
         if (C.pause_etat == 2 && !(C.mode & MO_NPAUSE)) C.mode |= MO_NPAUSE;   /* image par image : une avance */
         else C.mode &= ~MO_NPAUSE;
         C.pause_etat = 2;
      } else if (pau == 1) { C.mode |= MO_NPAUSE; C.pause_etat = 0; }
      else { C.pause_iv = C.pause_cpt = pau; C.pause_etat = 5; C.mode &= ~MO_NPAUSE; }
   }
   if (gel != 0xFFFF) {
      if (gel == 0) { C.mode &= ~MO_NGEL; C.gel_etat = 2; }
      else if (gel == 1) { C.mode |= MO_NGEL; C.gel_etat = 0; }
      else { C.gel_iv = C.gel_cpt = gel; C.gel_etat = 5; C.mode &= ~MO_NGEL; }
   }
   rapport_ok();
}

static void cmd_97(void) {
   if ((C.mode & (MO_VSYNC | MO_FILM)) == (MO_VSYNC | MO_FILM)) { rapport_ok(); return; }
   /* décodage cadencé par l'hôte : un intervalle de décodage */
   if (C.etat[P_VID] == E_TRNS || C.etat[P_VID] == E_CHNG) {
      C.horloge = duree_image();   /* une image par synchro */
      video_intervalle();
   }
   C.vcnt += 2;
   rapport_ok();
   Cs2LeveIRQ(HIRQ_MPCM);
}

static void cmd_98(void) {
   MpegImageInfo inf;
   u32 tc;
   memset(&inf, 0, sizeof(inf));
   if (C.affiche >= 0) inf = MpegDecBanc(C.affiche)->info;
   tc = inf.timecode;
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | (C.affiche >= 0 ? C.affiche : 0));
   Cs2Area->reg.CR2 = (u16)((inf.type << 8) | (inf.tref & 0xFF));
   /* code temporel : heures (5 bits) et indicateur, minutes ; secondes, images */
   Cs2Area->reg.CR3 = (u16)((((tc >> 19) & 0x3F) << 8) | ((tc >> 13) & 0x3F));
   Cs2Area->reg.CR4 = (u16)((((tc >> 6) & 0x3F) << 8) | (tc & 0x3F));
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_99(void) {
   Cs2Area->reg.CR1 = (u16)(Cs2Area->status << 8);
   Cs2Area->reg.CR2 = 0;
   Cs2Area->reg.CR3 = (u16)(C.pts_a >> 16);
   Cs2Area->reg.CR4 = (u16)C.pts_a;
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_9a(void) {
   int suivant = (Cs2Area->reg.CR3 >> 8) & 1;
   u8 m[2] = { (u8)(Cs2Area->reg.CR1 & 0xFF), (u8)(Cs2Area->reg.CR3 & 0xFF) };
   u8 l[2] = { (u8)(Cs2Area->reg.CR2 >> 8), (u8)(Cs2Area->reg.CR4 >> 8) };
   u8 pa[2] = { (u8)(Cs2Area->reg.CR2 & 0xFF), (u8)(Cs2Area->reg.CR4 & 0xFF) };
   int p;
   for (p = 0; p < 2; p++) {
      if (m[p] & 0x80) continue;
      if (pa[p] != 0xFF && pa[p] >= MAX_SELECTORS) { rejet(); return; }
   }
   if (C.tampon_secteurs && !(m[P_VID] & 0x80)) { rapport_wait(); return; }
   for (p = 0; p < 2; p++) {
      if (m[p] & 0x80) continue;
      if (!suivant) {
         if (pa[p] == 0xFF) {
            if (C.etat[p] > E_PREP2) { rapport_wait(); return; }
         } else if (C.etat[p] != E_STOP) { rapport_wait(); return; }
      } else if (pa[p] != 0xFF && C.suivant[p]) { rapport_wait(); return; }
   }
   for (p = 0; p < 2; p++) {
      if (m[p] & 0x80) continue;
      if (!suivant) {
         C.con[0][p].mode = m[p]; C.con[0][p].couche = l[p]; C.con[0][p].part = pa[p];
         if (pa[p] == 0xFF) { C.etat[p] = E_STOP; C.prepare[p] &= ~1; if (p == P_VID) C.jeu &= ~J_VCON; continue; }
         C.etat[p] = E_PREP1;
         C.pos[p] = 0;
         C.prepare[p] &= ~1;
         C.fin_flux[p] = 0;
         if (p == P_VID) {
            C.jeu |= J_VCON;
            C.stat_v &= ~SV_VIDE;
            /* effacement du VBV (et des images en attente) demandé par le mode, bits 4 et 5 */
            C.vbv_vide = (m[p] & 0x30) != 0 || C.decode_arret;
            C.pret_vu = 0; C.premier = 0; C.vordy_fait = 0;
         } else C.stat_a &= ~SA_VIDE;
      } else {
         C.con[1][p].mode = m[p]; C.con[1][p].couche = l[p]; C.con[1][p].part = pa[p];
         if (pa[p] == 0xFF) { C.suivant[p] = 0; C.prepare[p] &= ~2; continue; }
         C.suivant[p] = 1;
         C.pos_suiv[p] = 0;
         C.prepare[p] &= ~2;
      }
   }
   majsync();
   rapport_ok();
   MpegCarteExec();
}

static void cmd_9b(void) {
   int s = (Cs2Area->reg.CR3 >> 8) & 1;
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | C.con[s][P_SON].mode);
   Cs2Area->reg.CR2 = (u16)((C.con[s][P_SON].couche << 8) | C.con[s][P_SON].part);
   Cs2Area->reg.CR3 = C.con[s][P_VID].mode;
   Cs2Area->reg.CR4 = (u16)((C.con[s][P_VID].couche << 8) | C.con[s][P_VID].part);
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_9c(void) {
   u8 b[2] = { (u8)(Cs2Area->reg.CR2 >> 8), (u8)(Cs2Area->reg.CR2 & 0xFF) };
   int p;
   for (p = 0; p < 2; p++) {
      if (b[p] & 0x80) continue;
      if ((b[p] & 1) && !C.suivant[p]) { rapport_wait(); return; }
      if ((b[p] & 1) && C.etat[p] != E_TRNS) { rapport_wait(); return; }
   }
   for (p = 0; p < 2; p++) {
      if (b[p] & 0x80) continue;
      if (b[p] & 1) {
         /* bascule forcée */
         if (p == P_VID) {
            if (!(Cs2Area->reg.CR3 & 0x02)) { MpegDecVideoRaz(); C.nfile = 0; C.pret_vu = 0; C.premier = 0; }
         }
         if (C.prepare[p] & 2) bascule_suivant(p);
         else { C.etat[p] = E_CHNG; C.fin_flux[p] = 1; }
      } else {
         /* coupure */
         C.etat[p] = E_STOP;
         C.prepare[p] = 0;
         C.fin_flux[p] = 1;
         if (p == P_VID) { C.jeu &= ~J_VCON; MpegDecVideoFin(); }
         else { C.son_demarre = 0; C.son_attend_image = 0; }
      }
   }
   majsync();
   rapport_ok();
}

static void cmd_9d(void) {
   int s = (Cs2Area->reg.CR3 >> 8) & 1;
   u8 m[2] = { (u8)(Cs2Area->reg.CR1 & 0xFF), (u8)(Cs2Area->reg.CR3 & 0xFF) };
   u16 v[2] = { Cs2Area->reg.CR2, Cs2Area->reg.CR4 };
   int p;
   for (p = 0; p < 2; p++) {
      if (m[p] & 0x80) continue;
      if ((m[p] & 1) && (v[p] >> 8) > (p == P_VID ? 15 : 31)) { rejet(); return; }
   }
   for (p = 0; p < 2; p++) {
      if (m[p] & 0x80) continue;
      C.stm[s][p].mode = m[p];
      if (m[p] & 0x01) C.stm[s][p].id = (u8)(v[p] >> 8);
      if (m[p] & 0x10) C.stm[s][p].canal = (u8)(v[p] & 0xFF);
   }
   rapport_ok();
}

static void cmd_9e(void) {
   int s = (Cs2Area->reg.CR3 >> 8) & 1;
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | (C.stm[s][P_SON].mode & 0x22));
   Cs2Area->reg.CR2 = (u16)((C.stm[s][P_SON].id << 8) | C.stm[s][P_SON].canal);
   Cs2Area->reg.CR3 = (u16)(C.stm[s][P_VID].mode & 0x22);
   Cs2Area->reg.CR4 = (u16)((C.stm[s][P_VID].id << 8) | C.stm[s][P_VID].canal);
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_9f(void) {
   int w = 0, h = 0;
   MpegDecVideoTaille(&w, &h, NULL);
   Cs2Area->reg.CR1 = (u16)(Cs2Area->status << 8);
   Cs2Area->reg.CR2 = 0;
   Cs2Area->reg.CR3 = (u16)(w & 0xFFF);
   Cs2Area->reg.CR4 = (u16)(h & 0xFFF);
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_a0(void) {
   u8 sw = Cs2Area->reg.CR2 >> 8;
   if (!(C.mode & MO_FILM)) C.mode = (u16)((C.mode & ~0x30) | ((Cs2Area->reg.CR2 & 3) << 4));
   if (!(sw & 0x80)) { if (sw & 1) C.controle &= ~0x0002; else C.controle |= 0x0002; }
   rapport_ok();
}

static void cmd_a1(void) {
   u8 sel = Cs2Area->reg.CR1 & 0xFF;
   u16 x = Cs2Area->reg.CR3, y = Cs2Area->reg.CR4;
   u16 garde = sel == 1 ? 0x4000 : 0x8000;
   if (sel > 4) { rejet(); return; }
   if (!(x & garde)) C.fen[sel][0] = x;
   if (!(y & garde)) C.fen[sel][1] = y;
   rapport_ok();
}

static void cmd_a2(void) { C.bord = Cs2Area->reg.CR2; rapport_ok(); }

static void cmd_a3(void) {
   s8 lo = (s8)(Cs2Area->reg.CR2 & 0xFF), hi = (s8)(Cs2Area->reg.CR2 >> 8);
   if (lo < -8 || lo > 7 || hi < -8 || hi > 7) { rejet(); return; }
   C.controle = (u16)((C.controle & 0x00FF) | ((((lo + 8) << 4) | (hi + 8)) << 8));
   rapport_ok();
}

static void cmd_a4(void) {
   C.effets[0] = Cs2Area->reg.CR2;
   C.effets[1] = Cs2Area->reg.CR3;
   C.effets[2] = Cs2Area->reg.CR4;
   if (!((Cs2Area->reg.CR2 >> 8) & 0x80)) C.controle = (u16)((C.controle & ~0x00F0) | (((~(Cs2Area->reg.CR2 >> 8)) & 0x0F) << 4));
   rapport_ok();
}

/* Points de sortie par point d'image vers l'hôte : 2 en résolution normale (bit 3 du mot de contrôle),
   1 en haute définition. Relevé sur console PAL (MK-80310, 19 décembre) : pour une fenêtre de 240 × 128
   points, A5H annonce 01E0H en CR3 et F000H mots (480 × 128), et MPEGRGB rend deux mots par point (la
   carte compte en points de l'écran, un point d'image en vaut deux en largeur). Avant : un mot par point,
   CR3 = 0A00H. PROVISOIRE : CR4 (hauteur), contenu exact du second mot (ici le même point) et cas de la
   haute définition non relevés. */
static u32 rgb_pas(void) { return (C.controle & 0x0008) ? 2 : 1; }

static void cmd_a5(void) {
   u32 w = C.fen[3][0] * rgb_pas(), h = C.fen[3][1];
   if (C.mode & MO_VDP2) { rejet(); return; }
   C.rgb_pos = 0;
   C.rgb_nb = w * h;
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | ((C.rgb_nb >> 16) & 0xFF));
   Cs2Area->reg.CR2 = (u16)C.rgb_nb;
   Cs2Area->reg.CR3 = (u16)w;
   Cs2Area->reg.CR4 = (u16)h;
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_a6(void) {
   u8 sel = Cs2Area->reg.CR1 & 0xFF, banc = Cs2Area->reg.CR2 & 0xFF;
   if (sel > 1 || banc > 3) { rejet(); return; }
   C.img[banc][sel][0] = Cs2Area->reg.CR3 & ~1;
   C.img[banc][sel][1] = Cs2Area->reg.CR4 & ~1;
   rapport_ok();
}

static void cmd_ae_af(u8 cmd) {
   /* registres de la carte : on garde ce que l'émulation connaît (contrôle, mode, bord) */
   u8 off = Cs2Area->reg.CR2 & 0xFE;
   u16 v = 0;
   switch (off) {
      case 0x00: v = C.controle; break;
      case 0x12: v = C.bord; break;
      case 0x14: v = C.mode | 0xFF00; break;
      case 0x1A: v = C.mot86a; break;
      case 0x06:
         /* registre 06H du décodeur vidéo : bit 14, tampon VBV vide (bibliothèque MPEG de Sega, SBL 6.01,
            MPG_SYS.C, MPSYS_IsVbvEmpty : lu par AF, registre 6) ; bits 0 à 5, référence temporelle de
            l'image montrée, bits 6 et 7 son banc (RE, video-and-audio.md et 98H). Lunar MPEG-ban, après
            START pendant une vidéo, remet le VBV à zéro puis attend ce bit. */
         if (C.affiche >= 0) {
            MpegImage *im = MpegDecBanc(C.affiche);
            v = (u16)((im->info.tref & 0x3F) | ((C.affiche & 3) << 6));
         }
         if (MpegDecVideoEnAttente() == 0) v |= 0x4000;
         break;
      default: v = 0; break;
   }
   if (cmd == 0xAF && !(Cs2Area->reg.CR1 & 1)) {
      /* écriture : registre 1AH du décodeur vidéo, bit 12 à 0 remet le tampon VBV à zéro, bit 13 à 0
         remet à zéro le décodage (VLD) (SBL 6.01, MPG_MVE2.C resetVbv et MPG_SYS.C resetVld : lecture
         par AE, écriture du mot sans ces bits par AF). Les autres registres ne sont pas émulés. */
      u16 w = Cs2Area->reg.CR4;
      if (off == 0x1A && !(Cs2Area->reg.CR1 & 2)) {
         if (!(w & 0x1000) || !(w & 0x2000)) {
            MpegDecVideoRaz();
            C.nfile = 0; C.pret_vu = 0; C.premier = 0;
         }
         C.mot86a = w;
      } else LOG("AF : écriture %04x au registre %02x ignorée\n", w, off);
      rapport_ok();
      return;
   }
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | ((v & 0x8000) ? 0xFF : 0));
   Cs2Area->reg.CR2 = (v & 0x8000) ? 0xFFFF : 0;
   Cs2Area->reg.CR3 = (v & 0x8000) ? 0xFFFF : 0;
   Cs2Area->reg.CR4 = v;
   Cs2LeveIRQ(HIRQ_CMOK);
}

/* ---- A7H à AAH : copies d'images et de secteurs (RE mpeg-card/commands.md « Image and sector
   jobs », task-9.md « Jobs » ; guide 6.2.2, 6.3, 8.2.4 et 8.2.5). Formats des registres : ceux
   que remplissent CDC_MpReadImg, CDC_MpWriteImg, CDC_MpReadSct et CDC_MpWriteSct du SBL 6
   (cdc_mfb.o, cdc_mbu.o de SEGA_CDC.A). ---- */

/* Range 2048 octets dans le tampon du bloc CD à travers un filtre, comme E2H range les pages de la
   ROM : en-tête et fin à zéro, données à +24 (guide 6.2.2 : « les 24 premiers octets à 0 »). */
static void classe(const u8 *src, u8 filtre) {
   memset(Cs2Area->workblock.data, 0, sizeof(Cs2Area->workblock.data));
   Cs2Area->workblock.data[15] = 2;
   memcpy(Cs2Area->workblock.data + 24, src, 2048);
   Cs2Area->workblock.size = Cs2Area->getsectsize;
   Cs2Area->workblock.FAD = 0;
   Cs2Area->workblock.fn = Cs2Area->workblock.cn = Cs2Area->workblock.sm = Cs2Area->workblock.ci = 0;
   if (Cs2FilterData(&Cs2Area->filter[filtre], 0)) Cs2LeveIRQ(HIRQ_CSCT);
}

static void fin_travail(void) {
   LOG("%02X : fini (%u secteurs)\n", T.type, T.fait);
   T.type = 0;
   Cs2LeveIRQ(HIRQ_MPED);
}

/* Fenêtre d'image d'un plan (0 Y, 1 Cr, 2 Cb) : Cr et Cb à demi-largeur et demi-hauteur. */
static void plan_fenetre(int p, int *x0, int *y0, int *w, int *h) {
   int d = p ? 2 : 1;
   *x0 = C.img[T.banc][0][0] / d; *y0 = C.img[T.banc][0][1] / d;
   *w = C.img[T.banc][1][0] / d;  *h = C.img[T.banc][1][1] / d;
}
static u32 plan_taille(int p) { int x, y, w, h; plan_fenetre(p, &x, &y, &w, &h); return (u32)(w * h); }

/* Point du plan p du banc, NULL hors de l'image que le banc porte. PROVISOIRE : sur la carte, la
   mémoire du banc existe en entier (256 rangées de 512 octets) ; ici seule l'image décodée. */
static u8 *plan_point(MpegImage *im, int p, int x, int y) {
   int l = p ? im->largeur / 2 : im->largeur, h = p ? im->hauteur / 2 : im->hauteur;
   u8 *b = p == 0 ? im->y : p == 1 ? im->cr : im->cb;
   if (!b || x < 0 || y < 0 || x >= l || y >= h) return NULL;
   return b + y * l + x;
}

/* A7H : pixels de la fenêtre, rangée par rangée, dans des secteurs de 2048 octets ; le dernier
   secteur d'un plan finit par des zéros. */
static void passe_a7(void) {
   MpegImage *im = MpegDecBanc(T.banc);
   u8 buf[2048];
   int x0, y0, w, h, k;
   while (T.plan < 3 && T.off[T.plan] >= plan_taille(T.plan)) T.plan++;
   if (T.plan >= 3) { fin_travail(); return; }
   if (Cs2Area->blockfreespace == 0) return;      /* tampon plein : attend */
   plan_fenetre(T.plan, &x0, &y0, &w, &h);
   for (k = 0; k < 2048; k++) {
      u32 i = T.off[T.plan] + (u32)k;
      u8 *pt = i < (u32)(w * h) ? plan_point(im, T.plan, x0 + (int)(i % (u32)w), y0 + (int)(i / (u32)w)) : NULL;
      buf[k] = pt ? *pt : 0;
   }
   classe(buf, T.sel[T.plan]);
   T.off[T.plan] += 2048;
   T.fait++;
}

/* A8H : chaque plan depuis sa partition ; un passage prend un secteur pour le premier plan pas fini
   dont la partition en a un, sinon attend. Console (MK-80310, mesure tests/mpeg/rom/formats.c du
   19 décembre 2026) : la carte ne prend un secteur que si la partition en contient encore un après
   lui (A8H ne finit qu'avec un secteur de plus que nécessaire par plan, sinon il reste en cours et
   fait rejeter les travaux suivants), et le secteur pris sort de la partition quel que soit le mode
   d'effacement (CR3 bas = 0 : secteurs retirés). PROVISOIRE : la mesure 2 a vu deux secteurs de Y
   retirés pour un seul utile quand quatre étaient présents (lecture anticipée non modélisée). */
static void passe_a8(void) {
   MpegImage *im = MpegDecBanc(T.banc);
   int p, fini = 1;
   for (p = 0; p < 3; p++) {
      partition_struct *pt;
      block_struct *b;
      const u8 *d;
      u32 len, total = plan_taille(p), n, k;
      int x0, y0, w, h, i;
      if (T.off[p] >= total) continue;
      fini = 0;
      pt = partition(T.sel[p]);
      i = 0;
      if (!pt || i + 1 >= pt->numblocks || !pt->block[i]) continue;   /* il faut le suivant aussi */
      b = pt->block[i];
      d = donnees(b, &len);
      plan_fenetre(p, &x0, &y0, &w, &h);
      n = total - T.off[p] < len ? total - T.off[p] : len;
      for (k = 0; k < n; k++) {
         u32 j = T.off[p] + k;
         u8 *q = plan_point(im, p, x0 + (int)(j % (u32)w), y0 + (int)(j / (u32)w));
         if (q) *q = d[k];
      }
      T.off[p] += n;
      retire_secteur(pt, i);
      T.fait++;
      return;
   }
   if (fini) fin_travail();
}

/* A9H : le secteur MPEG suivant, rangé à travers le filtre. */
static void passe_a9(void) {
   if (T.fait >= T.nb) { fin_travail(); return; }
   if (Cs2Area->blockfreespace == 0) return;
   classe(memoire + 2048 * (u32)T.msp, T.sel[0]);
   T.msp++; T.fait++;
   if (T.fait >= T.nb) fin_travail();
}

/* AAH : le secteur à la position sort de la partition, ses 2048 premiers octets de données (à +16
   en mode 1, +24 sinon) vont au secteur MPEG suivant. Console (MK-80310, mesure du 19 décembre
   2026) : AAH n'aboutit qu'avec un seul secteur ; avec 2 ou 3, la carte les prend tous puis reste en
   cours (pas de MPED, A9H suivant rejeté). PROVISOIRE : reproduit tel quel ; cause inconnue. */
static void passe_aa(void) {
   partition_struct *pt = partition(T.sel[0]);
   block_struct *b;
   const u8 *d;
   u32 len;
   int i;
   if ((T.nb != 0xFFFF && T.fait >= T.nb) || T.msp >= MSP_NB) { fin_travail(); return; }
   if (!pt || pt->numblocks == 0) { if (T.nb == 0xFFFF) fin_travail(); return; }
   i = T.pos == 0xFFFF ? pt->numblocks - 1 : T.pos;
   if (i >= pt->numblocks || !pt->block[i]) return;
   b = pt->block[i];
   d = donnees(b, &len);
   memcpy(memoire + 2048 * (u32)T.msp, d, 2048);
   retire_secteur(pt, i);
   T.msp++; T.fait++;
   if ((T.nb != 0xFFFF && T.fait >= T.nb) || T.msp >= MSP_NB) {
      if (T.nb == 1 || T.nb == 0xFFFF) fin_travail();
      else T.type = 0xFE;                         /* plusieurs secteurs : reste en cours (console) */
   }
}

static void travail(void) {
   switch (T.type) {
      case 0xA7: passe_a7(); break;
      case 0xA8: passe_a8(); break;
      case 0xA9: passe_a9(); break;
      case 0xAA: passe_aa(); break;
      case 0xFE: break;                            /* AAH de plusieurs secteurs resté en cours */
      default: T.type = 0; break;
   }
}

/* Fenêtre du banc dans 352 × 240 (RE commands.md ; la carte de version 1 ne connaît pas la haute
   définition ici). */
static int fenetre_valide(u8 banc) {
   return C.img[banc][0][0] + C.img[banc][1][0] <= 352 && C.img[banc][0][1] + C.img[banc][1][1] <= 240;
}

static void cmd_a7_a8(u8 cmd) {
   u8 s0 = Cs2Area->reg.CR1 & 0xFF, s1 = Cs2Area->reg.CR2 >> 8, s2 = Cs2Area->reg.CR2 & 0xFF;
   u8 banc = Cs2Area->reg.CR3 >> 8;
   if (T.type || s0 >= MAX_SELECTORS || s1 >= MAX_SELECTORS || s2 >= MAX_SELECTORS || banc > 3 ||
       (C.mode & MO_FILM) || C.tampon_secteurs || !fenetre_valide(banc)) { rejet(); return; }
   memset(&T, 0, sizeof(T));
   T.sel[0] = s0; T.sel[1] = s1; T.sel[2] = s2;
   T.banc = banc;
   T.efface = (u8)(Cs2Area->reg.CR3 & 1);
   if (cmd == 0xA8) {
      /* banc jamais décodé : il prend la taille d'une image de Video CD */
      MpegImage *im = MpegDecBanc(banc);
      if (im->largeur == 0 || im->hauteur == 0) { im->largeur = 352; im->hauteur = 240; }
   }
   T.type = cmd;
   rapport_ok();
}

static void cmd_a9_aa(u8 cmd) {
   u8 s = Cs2Area->reg.CR1 & 0xFF;
   u16 pos = Cs2Area->reg.CR2, msp = Cs2Area->reg.CR3, nb = Cs2Area->reg.CR4;
   if (T.type || s >= MAX_SELECTORS || !C.tampon_secteurs || msp >= MSP_NB) { rejet(); return; }
   if (cmd == 0xA9 && (u32)msp + nb > MSP_NB) { rejet(); return; }
   if (cmd == 0xAA && ((pos != 0xFFFF && pos >= 199) || (nb != 0xFFFF && (u32)msp + nb > MSP_NB))) { rejet(); return; }
   memset(&T, 0, sizeof(T));
   T.sel[0] = s;
   T.pos = pos; T.msp = msp; T.nb = nb;
   T.type = cmd;
   rapport_ok();
}

/* ---- E0H, E1H, E2H, sous-code 1 (RE extensions.md « MPEG card requests ») ---- */

static void cmd_e0(void) {
   if (C.active) { rejet(); return; }
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | 0xFF);
   Cs2Area->reg.CR2 = 0xFFFF; Cs2Area->reg.CR3 = 0xFFFF; Cs2Area->reg.CR4 = 0xFFFF;
   /* contrôles de la carte réussis, code de la carte chargé : version 1 (code version 1 des
      cartes NTSC connues, version 2 de la MK-80310, selon la carte branchée). PROVISOIRE : MPED
      immédiat (les contrôles prennent du temps). */
   C.version = version_branchee;
   C.statut_ac = (u16)((C.statut_ac & 0xFF00) | 0x0002);
   Cs2LeveIRQ(HIRQ_CMOK | HIRQ_MPED);
   LOG("E0 : carte reconnue\n");
}

static void cmd_e1(void) {
   if (C.active) { rejet(); return; }
   Cs2Area->reg.CR1 = (u16)(Cs2Area->status << 8);
   Cs2Area->reg.CR2 = C.statut_ac;
   Cs2Area->reg.CR3 = 0;
   Cs2Area->reg.CR4 = C.statut_ae;
   Cs2LeveIRQ(HIRQ_CMOK);
}

static void cmd_e2(void) {
   u32 offset = ((u32)(Cs2Area->reg.CR1 & 0xFF) << 16) | Cs2Area->reg.CR2;
   u8 f = Cs2Area->reg.CR3 >> 8;
   u32 nb = Cs2Area->reg.CR4, page, pages = 0;
   int plein = 0;
   if (!C.version || C.active || f >= MAX_SELECTORS || offset > 0x7FF || offset + nb > 0x800) { rejet(); return; }
   if (!rom) rom = rom_mimas();
   if (!rom) { LOG("E2 : pas de ROM de carte, rien à lire\n"); rejet(); return; }
   doCDReportExterne();
   Cs2LeveIRQ(HIRQ_CMOK);
   for (page = offset; page < offset + nb; page++) {
      partition_struct *pt;
      if (Cs2Area->blockfreespace == 0) { plein = 1; break; }
      memset(Cs2Area->workblock.data, 0, sizeof(Cs2Area->workblock.data));
      Cs2Area->workblock.data[15] = 2;   /* données à +24, comme le bloc CD les range */
      memcpy(Cs2Area->workblock.data + 24, rom + ((0x5000 + 2048 * page) & 0x7FFFF), 2048);
      Cs2Area->workblock.size = Cs2Area->getsectsize;
      Cs2Area->workblock.FAD = 0;
      Cs2Area->workblock.fn = Cs2Area->workblock.cn = Cs2Area->workblock.sm = Cs2Area->workblock.ci = 0;
      pt = Cs2FilterData(&Cs2Area->filter[f], 0);
      if (!pt) { plein = Cs2Area->blockfreespace == 0; break; }
      pages++;
   }
   C.statut_ae = (u16)pages;
   C.statut_ac = (u16)(((plein ? 2 : 3) << 8) | (C.statut_ac & 0xFF));
   if (pages) Cs2LeveIRQ(HIRQ_CSCT);
   Cs2LeveIRQ(HIRQ_MPED);
   LOG("E2 : %u pages de la ROM (offset %u)\n", pages, offset);
}

int MpegCarteCommande(u8 cmd) {
   if (journal < 0) journal = getenv("MIMAS_MPEG_LOG") != NULL;
   if (cmd >= 0xE0 && cmd <= 0xE2) {
      if (cmd != 0xE2 && (Cs2Area->reg.CR2 & 0xFF) != 1) return 0;   /* sous-code 0 : le disque */
      if (!C.presente) { rejet(); return 1; }
      LOG("commande %02x CR %04x %04x %04x %04x\n", cmd, Cs2Area->reg.CR1, Cs2Area->reg.CR2, Cs2Area->reg.CR3, Cs2Area->reg.CR4);
      if (cmd == 0xE0) cmd_e0(); else if (cmd == 0xE1) cmd_e1(); else cmd_e2();
      return 1;
   }
   if (cmd < 0x90 || cmd > 0xAF) return 0;
   /* les deux groupes demandent le bit 1 de l'indicateur matériel, et le bit de la carte sauf 93H */
   if (!C.presente || (cmd != 0x93 && !C.active)) { rejet(); return 1; }
   if (cmd != 0x90) LOG("commande %02x CR %04x %04x %04x %04x\n", cmd, Cs2Area->reg.CR1, Cs2Area->reg.CR2, Cs2Area->reg.CR3, Cs2Area->reg.CR4);
   switch (cmd) {
      case 0x90: cmd_90(); break;
      case 0x91: cmd_91(); break;
      case 0x92: cmd_92(); break;
      case 0x93: cmd_93(); break;
      case 0x94: cmd_94(); break;
      case 0x95: cmd_95(); break;
      case 0x96: cmd_96(); break;
      case 0x97: cmd_97(); break;
      case 0x98: cmd_98(); break;
      case 0x99: cmd_99(); break;
      case 0x9A: cmd_9a(); break;
      case 0x9B: cmd_9b(); break;
      case 0x9C: cmd_9c(); break;
      case 0x9D: cmd_9d(); break;
      case 0x9E: cmd_9e(); break;
      case 0x9F: cmd_9f(); break;
      case 0xA0: cmd_a0(); break;
      case 0xA1: cmd_a1(); break;
      case 0xA2: cmd_a2(); break;
      case 0xA3: cmd_a3(); break;
      case 0xA4: cmd_a4(); break;
      case 0xA5: cmd_a5(); break;
      case 0xA6: cmd_a6(); break;
      case 0xA7: case 0xA8: cmd_a7_a8(cmd); break;
      case 0xA9: case 0xAA: cmd_a9_aa(cmd); break;
      case 0xAE: case 0xAF: cmd_ae_af(cmd); break;
      case 0xAB: case 0xAC: case 0xAD:
         Cs2Area->reg.CR1 = Cs2Area->reg.CR2 = Cs2Area->reg.CR3 = Cs2Area->reg.CR4 = 0xFFFF;
         Cs2LeveIRQ(HIRQ_CMOK);
         break;
      default:
         LOG("commande %02x non émulée\n", cmd);
         rejet();
         break;
   }
   return 1;
}

/* ------------------------------------------------------------------------ */
/* Sortie vers l'hôte : registre MPEGRGB (A5H)                              */
/* ------------------------------------------------------------------------ */

static u8 sat8(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

u16 MpegCarteLitRGB(void) {
   const MpegImage *im;
   u32 pas = rgb_pas(), w = (C.fen[3][0] ? C.fen[3][0] : 1) * pas, x, y;
   int Y, Cb, Cr, r, g, b;
   if (C.rgb_pos >= C.rgb_nb || C.affiche < 0) return 0;
   im = MpegDecBanc(C.affiche);
   x = (C.rgb_pos % w) / pas + C.fen[0][0];
   y = C.rgb_pos / w + C.fen[0][1];
   C.rgb_pos++;
   if ((int)x >= im->largeur || (int)y >= im->hauteur) return 0;
   Y = im->y[y * im->largeur + x];
   Cb = im->cb[(y / 2) * (im->largeur / 2) + x / 2] - 128;
   Cr = im->cr[(y / 2) * (im->largeur / 2) + x / 2] - 128;
   /* BT.601, plage réduite. PROVISOIRE : matrice et arrondi de la carte non mesurés. */
   Y = (Y - 16) * 298;
   r = sat8((Y + 409 * Cr + 128) >> 8);
   g = sat8((Y - 100 * Cb - 208 * Cr + 128) >> 8);
   b = sat8((Y + 516 * Cb + 128) >> 8);
   return (u16)(((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3) | 0x8000);
}

const MpegSortie *MpegCarteSortie(void) {
   sortie.actif = C.presente && C.active && (C.mode & MO_VDP2) && !(C.controle & 0x0002);
   sortie.image = C.affiche >= 0 ? MpegDecBanc(C.affiche) : NULL;
   sortie.bord = C.bord;
   memcpy(sortie.fen, C.fen, sizeof(sortie.fen));
   sortie.controle = C.controle;
   memcpy(sortie.effets, C.effets, sizeof(sortie.effets));
   sortie.haute_def = !(C.controle & 0x0008);
   return &sortie;
}

/* ------------------------------------------------------------------------ */

int MpegCartePresente(void) { return C.presente; }
u8 MpegCarteVersion(void) { return C.version; }

/* ROM du lecteur Video CD de Mimas (lecteur-vcd/, GPL), servie quand aucune ROM de carte n'est
   fournie. Le bloc de sécurité et les codes de zone que le BIOS exige dans l'en-tête (pages 0 et 1)
   ne sont pas dans Mimas : ils sont recopiés du BIOS de l'utilisateur, qui les contient tels quels
   (v1.01 : sécurité en 6200H, codes de zone en 6F00H). Repérés par leurs textes : « PRODUCED BY » à
   66CH du début du bloc de sécurité (long de D00H), « For JAPAN. » etc. 4 octets après le début de
   chaque code de zone (32 octets). PROVISOIRE : vérifié sur le BIOS v1.01 seulement. */
#include "lecteur_vcd_rom.h"
static int bios_cherche(const char *t, u32 depuis) {
   u32 n = (u32)strlen(t), a, k;
   for (a = depuis; a + n <= 0x80000; a++) {
      for (k = 0; k < n && T2ReadByte(BiosRom, a + k) == (u8)t[k]; k++) {}
      if (k == n) return (int)a;
   }
   return -1;
}
static u8 *rom_mimas(void) {
   static const char *const zones[4] = { "For JAPAN.", "For TAIWAN", "For USA", "For EUROPE." };
   int sec, z, i;
   u8 *r;
   if (!BiosRom) return NULL;
   sec = bios_cherche("PRODUCED BY", 0);
   if (sec < 0x66C) { LOG("ROM du lecteur de Mimas : bloc de sécurité introuvable dans le BIOS\n"); return NULL; }
   sec -= 0x66C;
   r = (u8 *)calloc(0x80000, 1);
   if (!r) return NULL;
   memcpy(r + 0x5000, lecteur_vcd_rom, sizeof(lecteur_vcd_rom));
   for (i = 0; i < 0xD00; i++) r[0x5100 + i] = T2ReadByte(BiosRom, (u32)sec + i);
   for (z = 0; z < 4; z++) {
      int a = bios_cherche(zones[z], (u32)sec);
      if (a < 4) { LOG("ROM du lecteur de Mimas : code de zone absent du BIOS (%s)\n", zones[z]); free(r); return NULL; }
      for (i = 0; i < 32; i++) r[0x5E00 + z * 32 + i] = T2ReadByte(BiosRom, (u32)a - 4 + i);
   }
   LOG("ROM du lecteur Video CD de Mimas (sécurité du BIOS en %05XH)\n", sec);
   return r;
}

void MpegCarteInit(int presente, const char *chemin_rom) {
   memset(&C, 0, sizeof(C));
   C.presente = (u8)(presente != 0);
   version_branchee = presente == 2 ? 2 : 1;
   free(rom);
   rom = NULL;
   if (chemin_rom && *chemin_rom) {
      FILE *f = mimas_fopen(chemin_rom, "rb");
      if (f) {
         rom = (u8 *)calloc(0x80000, 1);
         if (fread(rom, 1, 0x80000, f) == 0) { free(rom); rom = NULL; }
         fclose(f);
      }
   }
   MpegDecInit();
   MpegCarteReset();
}

void MpegCarteDeInit(void) {
   free(rom);
   rom = NULL;
   MpegDecDeInit();
}

void MpegCarteReset(void) {
   u8 presente = C.presente;
   memset(&C, 0, sizeof(C));
   C.presente = presente;
   etat_initial();
   C.active = 0;
   C.version = 0;
   memset(&N, 0, sizeof(N));
   N.balayage = version_branchee == 2 ? 0x03 : 0x01;   /* PROVISOIRE : balayage avant le premier 94H */
}

/* Section « MPEG » des sauvegardes d'état : la carte (structure entière, sans pointeur) puis les
   décodeurs ; depuis la version 2, le travail A7H-AAH en cours et le tampon de secteurs MPEG.
   Depuis la version 3, l'état N (relevés sur console du 19 décembre). Carte absente : un octet. */
void MpegCarteStateSync(struct StateIO *io) {
   u8 presente = C.presente;
   ST8(io, presente);
   if (!presente) {
      if (io->loading && C.presente) MpegCarteReset();
      return;
   }
   if (io->loading && !C.presente) {
      /* la carte n'est pas branchée ici : lire et jeter */
      static u8 jete[sizeof(C)];
      STBYTES(io, jete, sizeof(jete));
      io->error = 1;
      return;
   }
   STBYTES(io, &C, sizeof(C));
   MpegDecStateSync(io);
   if (io->version >= 2) {
      STBYTES(io, &T, sizeof(T));
      STBYTES(io, memoire, sizeof(memoire));
   } else if (io->loading) memset(&T, 0, sizeof(T));
   if (io->version >= 3) {   /* balayage, erreurs des décodeurs, image affichée */
      ST8(io, N.balayage); ST8(io, N.erreur_video); ST8(io, N.erreur_son); ST8(io, N.bit_affiche);
   } else if (io->loading) {
      memset(&N, 0, sizeof(N));
      N.balayage = version_branchee == 2 ? 0x03 : 0x01;
   }
}
