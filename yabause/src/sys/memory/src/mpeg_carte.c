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

    This file is part of Kronos (GPL v2 or later, see cs2.c).
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs2.h"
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

static u8 *rom;                  /* ROM de la carte (512 Ko), facultative */
static u8 *rom_kronos(void);     /* ROM du lecteur Video CD de Kronos (sans ROM fournie) */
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
      a->trouve = 1;
      a->sans_pack = 1;
      if (len >= 4 && d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 0xB9) a->fin = 1;
      if (envoie) {
         if (partie == P_VID) MpegDecVideoPousse(d, len); else MpegDecSonPousse(d, len);
      }
      return;
   }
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
      if (i + 6 > len) break;
      l = ((u32)d[i + 4] << 8) | d[i + 5];
      if (code >= 0xC0 && code <= 0xEF) {
         u32 fin_paquet = i + 6 + l;
         int a_pts = 0, h;
         u64 pts = 0;
         u32 std = 0;
         if (fin_paquet > len) fin_paquet = len;
         if (paquet_pour(partie, suivant, code, b->cn)) {
            h = entete_paquet(d + i + 6, (int)(fin_paquet - i - 6), &a_pts, &pts, &std);
            if (h >= 0) {
               if (!a->trouve && a_pts) { a->a_pts = 1; a->pts = pts; }
               if (!a->trouve && std) a->std = std;
               a->trouve = 1;
               if (envoie && (!depuis_pts || a_pts || a->trouve > 1)) {
                  const u8 *pl = d + i + 6 + h;
                  u32 n = fin_paquet - (i + 6 + h);
                  if (partie == P_VID) MpegDecVideoPousse(pl, n); else MpegDecSonPousse(pl, n);
                  if (partie == P_SON && a_pts) C.pts_a = (pts - 783) & 0x1FFFFFFFFull;
               }
               a->trouve++;
            }
         } else if ((partie == P_VID && code >= 0xE0) || (partie == P_SON && code < 0xE0)) {
            /* même type, autre flux : ignoré */
         } else a->autre = 1;
      }
      i += 6 + l;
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
               C.tampon_std = a.std ? (a.std + 2047) / 2048 : (a.sans_pack ? 28 : C.tampon_std);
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
         /* plus de secteur : tampon de partition vide, reprise (état 6) */
         if (partie == P_VID) C.stat_v |= SV_VIDE; else C.stat_a |= SA_VIDE;
         if (C.etat[partie] == E_TRNS && attente < 2048) {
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

/* KRONOS_MPEG_DUMP=dossier : chaque image affichée (une sur KRONOS_MPEG_DUMP_PAS) en PPM. Outil d'étude. */
static void dump_image(void) {
   static int pas = -1, n = 0;
   static const char *dossier;
   char nom[512];
   const MpegImage *im;
   FILE *f;
   int x, y;
   if (pas < 0) { const char *e = getenv("KRONOS_MPEG_DUMP_PAS"); dossier = getenv("KRONOS_MPEG_DUMP"); pas = e ? atoi(e) : 30; if (pas < 1) pas = 1; }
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
   C.champ ^= 1;
   if (C.champ) C.stat_v |= SV_FIELD; else C.stat_v &= ~SV_FIELD;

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
         int seuil = (C.jeu & J_AUTOV) ? (int)C.tampon_std : 1;
         if (nb_secteurs(P_VID, 0) >= seuil) { C.etat[P_VID] = C.etat_ancien[P_VID]; C.stat_v &= ~SV_VIDE; }
         video_intervalle();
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

void MpegCarteExec(void) {
   int p;
   if (!C.presente || !C.active) return;
   for (p = 0; p < 2; p++) {
      if (C.etat[p] == E_PREP1) prepare(p, 0);
      if (C.suivant[p] && !(C.prepare[p] & 2)) prepare(p, 1);
   }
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
   (void)scan;   /* balayage : PAL et entrelacé ; la cadence vient de la séquence */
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

static void cmd_a5(void) {
   u32 w = C.fen[3][0], h = C.fen[3][1];
   if (C.mode & MO_VDP2) { rejet(); return; }
   C.rgb_pos = 0;
   C.rgb_nb = w * h;
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | ((C.rgb_nb >> 16) & 0xFF));
   Cs2Area->reg.CR2 = (u16)C.rgb_nb;
   Cs2Area->reg.CR3 = 0x0A00;
   Cs2Area->reg.CR4 = 0;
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

/* ---- E0H, E1H, E2H, sous-code 1 (RE extensions.md « MPEG card requests ») ---- */

static void cmd_e0(void) {
   if (C.active) { rejet(); return; }
   Cs2Area->reg.CR1 = (u16)((Cs2Area->status << 8) | 0xFF);
   Cs2Area->reg.CR2 = 0xFFFF; Cs2Area->reg.CR3 = 0xFFFF; Cs2Area->reg.CR4 = 0xFFFF;
   /* contrôles de la carte réussis, code de la carte chargé : version 1 (code version 1 des
      cartes connues sauf MK-80310). PROVISOIRE : MPED immédiat (les contrôles prennent du temps). */
   C.version = 1;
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
   if (!rom) rom = rom_kronos();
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
   if (journal < 0) journal = getenv("KRONOS_MPEG_LOG") != NULL;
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
      case 0xAE: case 0xAF: cmd_ae_af(cmd); break;
      case 0xAB: case 0xAC: case 0xAD:
         Cs2Area->reg.CR1 = Cs2Area->reg.CR2 = Cs2Area->reg.CR3 = Cs2Area->reg.CR4 = 0xFFFF;
         Cs2LeveIRQ(HIRQ_CMOK);
         break;
      default:
         /* A7H-AAH : copies d'images et de secteurs. À FAIRE. */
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
   u32 w = C.fen[3][0] ? C.fen[3][0] : 1, x, y;
   int Y, Cb, Cr, r, g, b;
   if (C.rgb_pos >= C.rgb_nb || C.affiche < 0) return 0;
   im = MpegDecBanc(C.affiche);
   x = C.rgb_pos % w + C.fen[0][0];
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

/* ROM du lecteur Video CD de Kronos (lecteur-vcd/, GPL), servie quand aucune ROM de carte n'est
   fournie. Le bloc de sécurité et les codes de zone que le BIOS exige dans l'en-tête (pages 0 et 1)
   ne sont pas dans Kronos : ils sont recopiés du BIOS de l'utilisateur, qui les contient tels quels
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
static u8 *rom_kronos(void) {
   static const char *const zones[4] = { "For JAPAN.", "For TAIWAN", "For USA", "For EUROPE." };
   int sec, z, i;
   u8 *r;
   if (!BiosRom) return NULL;
   sec = bios_cherche("PRODUCED BY", 0);
   if (sec < 0x66C) { LOG("ROM du lecteur de Kronos : bloc de sécurité introuvable dans le BIOS\n"); return NULL; }
   sec -= 0x66C;
   r = (u8 *)calloc(0x80000, 1);
   if (!r) return NULL;
   memcpy(r + 0x5000, lecteur_vcd_rom, sizeof(lecteur_vcd_rom));
   for (i = 0; i < 0xD00; i++) r[0x5100 + i] = T2ReadByte(BiosRom, (u32)sec + i);
   for (z = 0; z < 4; z++) {
      int a = bios_cherche(zones[z], (u32)sec);
      if (a < 4) { LOG("ROM du lecteur de Kronos : code de zone absent du BIOS (%s)\n", zones[z]); free(r); return NULL; }
      for (i = 0; i < 32; i++) r[0x5E00 + z * 32 + i] = T2ReadByte(BiosRom, (u32)a - 4 + i);
   }
   LOG("ROM du lecteur Video CD de Kronos (sécurité du BIOS en %05XH)\n", sec);
   return r;
}

void MpegCarteInit(int presente, const char *chemin_rom) {
   memset(&C, 0, sizeof(C));
   C.presente = (u8)(presente != 0);
   free(rom);
   rom = NULL;
   if (chemin_rom && *chemin_rom) {
      FILE *f = fopen(chemin_rom, "rb");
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
}

/* Section « MPEG » des sauvegardes d'état (version 1) : la carte (structure entière, sans
   pointeur) puis les décodeurs. Carte absente : un octet. */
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
}
