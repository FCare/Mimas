/*  Décodeurs de la carte MPEG : voir mpeg_dec.h.

    This file is part of Mimas (GPL v2 or later, see cs2.c).
*/

#include <stdlib.h>
#include <string.h>
#include "mpeg_dec.h"

#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#include "../../../tools/pl_mpeg/pl_mpeg.h"

/* ------------------------------------------------------------------------ */
/* Vidéo                                                                    */
/* ------------------------------------------------------------------------ */

#define FILE_INFOS 64

static plm_buffer_t *vbuf;
static plm_video_t *vdec;
static int vdec_vus;               /* pictures_decoded_total déjà comptées */

/* Découpage du flux reçu : les infos des images, dans l'ordre de décodage */
static MpegImageInfo infos[FILE_INFOS];
static int infos_tete, infos_nb;
static u32 scan_mot;               /* derniers octets vus (recherche des codes de départ) */
static int scan_attente;           /* code dont on attend les octets suivants */
static u8  scan_octets[8];
static int scan_n;
static u32 scan_timecode;
static int scan_gop, scan_seq;
static int fin_vue, fin_signalee;
static int evt_seq, evt_fin;

/* Erreurs de décodage vues dans le flux (VDERR de la carte, bit 15 de l'état du HD814102). Le critère
   exact du décodeur n'est pas connu (relevés sur console du 19 décembre : VDERR aussi avec un vrai flux
   de Video CD, coupé au bout de 62 s) ; on compte les fautes de syntaxe qu'un décodeur matériel ne
   peut pas décoder. PROVISOIRE (docs/modernisation/MPEG_LOGICIELS.md, « À corriger dans Mimas ») :
   - image sans en-tête de séquence depuis la remise à zéro ;
   - type d'image 0 ou au-delà de 4 ; image P sans image I avant, image B sans deux références ;
   - en-tête de séquence hors de 768 × 576, de taille nulle ou de cadence 0 ou au-delà de 8 ;
   - tranche dont la position verticale dépasse la hauteur de l'image ;
   - image sans aucune tranche (flux coupé) ;
   - trois octets nuls ou plus suivis d'autre chose que 01H : dans un flux vidéo MPEG-1, 23 bits nuls
     de suite n'existent que devant un code de départ ; c'est ce que donne un secteur vide (rempli de
     zéros, sans pack) glissé au milieu d'une image, que le bloc CD envoie tel quel (le disque témoin
     « Crocodile Dundee II » en a six : VDERR sur console). */
static int err_video;
static u32 zeros_suite;
static int seq_vue, mb_hauteur, refs_vues, image_ouverte, tranches_image;

/* image de référence en attente d'affichage (règle de pl_mpeg) */
static MpegImageInfo ref_attente;
static int ref_presente;

static MpegImage bancs[4];

MpegImage *MpegDecBanc(int i) { return &bancs[i & 3]; }

static void info_ajoute(u8 type, u16 tref) {
   MpegImageInfo *i;
   if (infos_nb >= FILE_INFOS) { infos_tete = (infos_tete + 1) % FILE_INFOS; infos_nb--; }
   i = &infos[(infos_tete + infos_nb) % FILE_INFOS];
   i->type = type;
   i->tref = tref;
   i->timecode = scan_timecode;
   i->gop = (u8)scan_gop;
   i->sequence = (u8)scan_seq;
   scan_gop = scan_seq = 0;
   infos_nb++;
}

static MpegImageInfo info_retire(void) {
   MpegImageInfo r;
   memset(&r, 0, sizeof(r));
   if (infos_nb) {
      r = infos[infos_tete];
      infos_tete = (infos_tete + 1) % FILE_INFOS;
      infos_nb--;
   }
   return r;
}

/* Recherche des codes de départ dans ce qui arrive (images, GOP, séquences) */
static void fin_image(void) {
   if (image_ouverte && !tranches_image) err_video++;
   image_ouverte = 0;
}

static void image_vue(u8 type) {
   fin_image();
   if (!seq_vue || type == 0 || type > 4) err_video++;
   else if (type == 1 || type == 4) refs_vues = refs_vues < 2 ? refs_vues + 1 : 2;
   else if (type == 2) { if (refs_vues < 1) err_video++; else refs_vues = 2; }
   else if (refs_vues < 2) err_video++;
   image_ouverte = 1;
   tranches_image = 0;
}

static void scan(const u8 *d, u32 n) {
   u32 k;
   for (k = 0; k < n; k++) {
      u8 b = d[k];
      if (b == 0) zeros_suite++;
      else { if (zeros_suite >= 3 && b != 1) err_video++; zeros_suite = 0; }
      if (scan_attente) {
         scan_octets[scan_n++] = b;
         if (scan_attente == 0x100 && scan_n == 2) {
            info_ajoute((scan_octets[1] >> 3) & 7, (u16)((scan_octets[0] << 2) | (scan_octets[1] >> 6)));
            image_vue((scan_octets[1] >> 3) & 7);
            scan_attente = 0;
         } else if (scan_attente == 0x1B3 && scan_n == 4) {
            const int w = (scan_octets[0] << 4) | (scan_octets[1] >> 4), h = ((scan_octets[1] & 15) << 8) | scan_octets[2];
            const int cad = scan_octets[3] & 15;
            if (w == 0 || h == 0 || w > MPEGDEC_LARGEUR_MAX || h > MPEGDEC_HAUTEUR_MAX || cad == 0 || cad > 8) err_video++;
            else { seq_vue = 1; mb_hauteur = (h + 15) / 16; }
            scan_attente = 0;
         } else if (scan_attente == 0x1B8 && scan_n == 4) {
            scan_timecode = ((u32)scan_octets[0] << 17) | ((u32)scan_octets[1] << 9) | ((u32)scan_octets[2] << 1) | (scan_octets[3] >> 7);
            scan_gop = 1;
            scan_attente = 0;
         }
      }
      scan_mot = (scan_mot << 8) | b;
      if ((scan_mot & 0xFFFFFF00) == 0x00000100) {
         switch (b) {
            case 0x00: scan_attente = 0x100; scan_n = 0; break;
            case 0xB8: fin_image(); scan_attente = 0x1B8; scan_n = 0; break;
            case 0xB3: fin_image(); scan_seq = 1; scan_attente = 0x1B3; scan_n = 0; break;
            case 0xB7: fin_image(); fin_vue = 1; break;
            default:
               /* tranches : codes 01H à AFH, position verticale = code */
               if (b >= 0x01 && b <= 0xAF) {
                  if (!image_ouverte || (mb_hauteur && b > mb_hauteur)) err_video++;
                  else tranches_image++;
               }
               break;
         }
      }
   }
}

static void video_libere(void) {
   if (vdec) plm_video_destroy(vdec);   /* détruit aussi vbuf (destroy_when_done) */
   vdec = NULL;
   vbuf = NULL;
}

void MpegDecVideoRaz(void) {
   video_libere();
   vbuf = plm_buffer_create_for_appending(64 * 1024);
   vdec = plm_video_create_with_buffer(vbuf, 1);
   vdec_vus = 0;
   infos_tete = infos_nb = 0;
   scan_mot = 0xFFFFFFFF;
   scan_attente = scan_n = 0;
   scan_timecode = 0;
   scan_gop = scan_seq = 0;
   fin_vue = fin_signalee = 0;
   evt_seq = evt_fin = 0;
   ref_presente = 0;
   err_video = 0;
   zeros_suite = 0;
   seq_vue = mb_hauteur = refs_vues = image_ouverte = tranches_image = 0;
}

int MpegDecVideoErreurs(void) { int e = err_video; err_video = 0; return e; }

void MpegDecVideoPousse(const u8 *d, u32 n) {
   if (!vbuf || !n) return;
   scan(d, n);
   plm_buffer_write(vbuf, (uint8_t *)d, n);
}

u32 MpegDecVideoEnAttente(void) {
   if (!vbuf) return 0;
   return (u32)plm_buffer_get_remaining(vbuf);
}

void MpegDecVideoFin(void) {
   if (vbuf && !fin_signalee) { plm_buffer_signal_end(vbuf); fin_signalee = 1; }
}

int MpegDecVideoFinVue(void) { return fin_vue; }

int MpegDecVideoTaille(int *largeur, int *hauteur, int *code_cadence) {
   if (!vdec || !plm_video_has_header(vdec)) return 0;
   if (largeur) *largeur = plm_video_get_width(vdec);
   if (hauteur) *hauteur = plm_video_get_height(vdec);
   if (code_cadence) {
      double f = plm_video_get_framerate(vdec);
      *code_cadence = f < 23.99 ? 1 : f < 24.5 ? 2 : f < 26 ? 3 : f < 29.98 ? 4 : 5;
   }
   return 1;
}

static void copie_plan(u8 *dst, const plm_plane_t *p, int w, int h) {
   int y;
   for (y = 0; y < h; y++) memcpy(dst + y * w, p->data + y * p->width, w);
}

int MpegDecVideoDecode(MpegImage *img, MpegDecEvt *evt) {
   plm_frame_t *f;
   int nouvelles, i;
   MpegImageInfo aff;
   memset(evt, 0, sizeof(*evt));
   if (!vdec) return 0;
   f = plm_video_decode(vdec);
   nouvelles = vdec->pictures_decoded_total - vdec_vus;
   vdec_vus = vdec->pictures_decoded_total;
   memset(&aff, 0, sizeof(aff));
   for (i = 0; i < nouvelles; i++) {
      MpegImageInfo inf = info_retire();
      evt->images++;
      evt->derniere = inf;
      if (inf.gop) evt->gop = 1;
      if (inf.sequence) evt->sequence = 1;
      /* ordre d'affichage, comme pl_mpeg le rend */
      if (inf.type == 3) aff = inf;
      else {
         if (ref_presente) aff = ref_attente;
         ref_attente = inf;
         ref_presente = 1;
      }
   }
   if (fin_vue && fin_signalee && !evt->images && f) aff = ref_attente;
   if (fin_vue && !f && plm_buffer_has_ended(vbuf)) evt->fin_sequence = 1;
   if (!f) return 0;
   img->largeur = f->width;
   img->hauteur = f->height;
   if (img->largeur > MPEGDEC_LARGEUR_MAX) img->largeur = MPEGDEC_LARGEUR_MAX;
   if (img->hauteur > MPEGDEC_HAUTEUR_MAX) img->hauteur = MPEGDEC_HAUTEUR_MAX;
   copie_plan(img->y, &f->y, img->largeur, img->hauteur);
   copie_plan(img->cb, &f->cb, img->largeur / 2, img->hauteur / 2);
   copie_plan(img->cr, &f->cr, img->largeur / 2, img->hauteur / 2);
   img->info = aff;
   return 1;
}

/* ------------------------------------------------------------------------ */
/* Son                                                                      */
/* ------------------------------------------------------------------------ */

static plm_buffer_t *abuf;
static plm_audio_t *adec;
static s16 pcm[PLM_AUDIO_SAMPLES_PER_FRAME * 2];
static u32 pcm_pos, pcm_nb;
/* Erreurs du décodeur du son (capture A de la carte, ADERR) : trame qui ne commence pas par un en-tête
   de couche II valable (synchronisation, couche, débit, fréquence). PROVISOIRE : critère du décodeur
   de la carte non connu. */
static int err_son, son_illegal;

/* En-tête de la trame suivante : 0 sans synchronisation (ADERR), sinon 1 ; son_illegal suit la couche,
   le débit et la fréquence (« audio illegal », bit 3 de l'état du son : guide Sega, MPEG part ;
   RE task-8.md, « Audio data »). *debut et *taille : la trame en octets (taille 0 si inconnue), pour
   reprendre la trame suivante à sa place comme un décodeur matériel (les données annexes d'une
   trame, que pl_mpeg ne lit pas, ne sont pas une erreur). */
static int entete_son(size_t *debut, u32 *taille) {
   static const u16 debits[15] = { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384 };
   static const u32 freqs[3] = { 44100, 48000, 32000 };
   const u8 *p;
   size_t o = abuf->bit_index >> 3;
   *taille = 0;
   if (abuf->bit_index & 7) return 1;     /* pas au début d'un octet : laissé à pl_mpeg */
   while (o < abuf->length && abuf->bytes[o] == 0) o++;   /* octets nuls entre trames : sautés (pl_mpeg aussi) */
   if (abuf->length < o + 4) return 1;
   p = abuf->bytes + o;
   if (p[0] != 0xFF || (p[1] & 0xF0) != 0xF0) return 0;
   son_illegal = ((p[1] >> 1) & 3) != 2                       /* couche II */
              || (p[2] >> 4) == 0 || (p[2] >> 4) == 15        /* débit libre ou interdit */
              || ((p[2] >> 2) & 3) == 3;                      /* fréquence réservée */
   if (!son_illegal) {
      *debut = o;
      *taille = 144000u * debits[p[2] >> 4] / freqs[(p[2] >> 2) & 3] + ((p[2] >> 1) & 1);
   }
   return 1;
}
int MpegDecSonErreurs(void) { int e = err_son; err_son = 0; return e; }
int MpegDecSonIllegal(void) { return son_illegal; }

void MpegDecSonRaz(void) {
   if (adec) plm_audio_destroy(adec);
   abuf = plm_buffer_create_for_appending(16 * 1024);
   adec = plm_audio_create_with_buffer(abuf, 1);
   pcm_pos = pcm_nb = 0;
   err_son = son_illegal = 0;
}

void MpegDecSonPousse(const u8 *d, u32 n) {
   if (!abuf || !n) return;
   plm_buffer_write(abuf, (uint8_t *)d, n);
}

u32 MpegDecSonEnAttente(void) {
   if (!abuf) return 0;
   return (u32)plm_buffer_get_remaining(abuf);
}

int MpegDecSonFrequence(void) {
   if (!adec || !plm_audio_has_header(adec)) return 44100;
   return plm_audio_get_samplerate(adec);
}

static s16 sature(float v) {
   int x = (int)(v * 32767.0f);
   if (x > 32767) x = 32767;
   if (x < -32768) x = -32768;
   return (s16)x;
}

u32 MpegDecSonEchantillons(s16 *dst, u32 n) {
   u32 fait = 0;
   while (fait < n) {
      if (pcm_pos >= pcm_nb) {
         plm_samples_t *s;
         u32 k;
         /* une trame entière doit être là : sinon pl_mpeg la sauterait */
         if (!adec || plm_buffer_get_remaining(abuf) < 1500) break;
         {
            size_t debut = 0;
            u32 taille = 0;
            if (!adec->next_frame_data_size && !entete_son(&debut, &taille)) err_son++;
            s = plm_audio_decode(adec);
            if (!s) break;
            if (taille && (debut + taille) * 8 > abuf->bit_index && debut + taille <= abuf->length)
               abuf->bit_index = (debut + taille) * 8;   /* trame suivante à sa place */
         }
         for (k = 0; k < s->count * 2; k++) pcm[k] = sature(s->interleaved[k]);
         pcm_pos = 0;
         pcm_nb = s->count;
      }
      dst[fait * 2] = pcm[pcm_pos * 2];
      dst[fait * 2 + 1] = pcm[pcm_pos * 2 + 1];
      pcm_pos++;
      fait++;
   }
   return fait;
}

/* ------------------------------------------------------------------------ */

void MpegDecInit(void) {
   int i;
   for (i = 0; i < 4; i++) {
      if (!bancs[i].y) {
         bancs[i].y = (u8 *)calloc(MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX, 1);
         bancs[i].cb = (u8 *)malloc(MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX / 4);
         bancs[i].cr = (u8 *)malloc(MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX / 4);
         memset(bancs[i].cb, 128, MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX / 4);
         memset(bancs[i].cr, 128, MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX / 4);
      }
   }
   MpegDecVideoRaz();
   MpegDecSonRaz();
}

void MpegDecDeInit(void) {
   int i;
   video_libere();
   if (adec) plm_audio_destroy(adec);
   adec = NULL; abuf = NULL;
   for (i = 0; i < 4; i++) {
      free(bancs[i].y); free(bancs[i].cb); free(bancs[i].cr);
      bancs[i].y = bancs[i].cb = bancs[i].cr = NULL;
   }
}

/* ------------------------------------------------------------------------ */
/* Sauvegarde d'état : décodeurs entiers (images de référence, position dans le flux, tampons)   */
/* ------------------------------------------------------------------------ */
#include "savestate.h"

static void tampon_sync(StateIO *io, plm_buffer_t **pb, size_t cap) {
   plm_buffer_t *b;
   u32 len, bit, total, fin;
   if (io->loading) {
      /* le décodeur qui le possède est recréé par l'appelant */
      b = *pb;
      ST32(io, len); ST32(io, bit); ST32(io, total); ST32(io, fin);
      if (b->capacity < len) { b->bytes = (uint8_t *)PLM_REALLOC(b->bytes, len); b->capacity = len; }
      STBYTES(io, b->bytes, len);
      b->length = len; b->bit_index = bit; b->total_size = total; b->has_ended = (int)fin;
   } else {
      b = *pb;
      len = (u32)b->length; bit = (u32)b->bit_index; total = (u32)b->total_size; fin = (u32)b->has_ended;
      ST32(io, len); ST32(io, bit); ST32(io, total); ST32(io, fin);
      STBYTES(io, b->bytes, len);
   }
   (void)cap;
}

static void image_sync(StateIO *io, MpegImage *im) {
   u32 n;
   STS32(io, im->largeur); STS32(io, im->hauteur);
   ST8(io, im->info.type); ST16(io, im->info.tref); ST32(io, im->info.timecode); ST8(io, im->info.gop); ST8(io, im->info.sequence);
   n = (u32)(im->largeur * im->hauteur);
   if (n > MPEGDEC_LARGEUR_MAX * MPEGDEC_HAUTEUR_MAX) { io->error = 1; return; }
   STBYTES(io, im->y, n);
   STBYTES(io, im->cb, n / 4);
   STBYTES(io, im->cr, n / 4);
}

void MpegDecStateSync(StateIO *io) {
   int i;
   u32 taille_images;
   /* --- vidéo --- */
   if (io->loading) MpegDecVideoRaz();
   {
      plm_video_t sauve = *vdec;
      plm_buffer_t *buf = vdec->buffer;
      uint8_t *fd = vdec->frames_data;
      u32 off[3] = {0, 0, 0};
      if (!io->loading && fd) {
         off[0] = (u32)(vdec->frame_current.y.data - fd);
         off[1] = (u32)(vdec->frame_forward.y.data - fd);
         off[2] = (u32)(vdec->frame_backward.y.data - fd);
      }
      /* pointeurs hors de l'image écrite : elle doit être la même d'un processus à l'autre */
      sauve.buffer = NULL; sauve.frames_data = NULL;
      sauve.frame_current.y.data = sauve.frame_current.cr.data = sauve.frame_current.cb.data = NULL;
      sauve.frame_forward.y.data = sauve.frame_forward.cr.data = sauve.frame_forward.cb.data = NULL;
      sauve.frame_backward.y.data = sauve.frame_backward.cr.data = sauve.frame_backward.cb.data = NULL;
      STBYTES(io, &sauve, sizeof(sauve));
      STA32(io, off, 3);
      if (io->loading) {
         *vdec = sauve;
         vdec->buffer = buf;
         vdec->frames_data = NULL;
         if (vdec->has_sequence_header) {
            size_t taille = (size_t)vdec->luma_width * vdec->luma_height + 2 * (size_t)vdec->chroma_width * vdec->chroma_height;
            vdec->frames_data = (uint8_t *)PLM_MALLOC(taille * 3 + PLM_VIDEO_FRAMES_PADDING(vdec->luma_width));
            memset(vdec->frames_data + taille * 3, 0, PLM_VIDEO_FRAMES_PADDING(vdec->luma_width));
            plm_video_init_frame(vdec, &vdec->frame_current, vdec->frames_data + off[0]);
            plm_video_init_frame(vdec, &vdec->frame_forward, vdec->frames_data + off[1]);
            plm_video_init_frame(vdec, &vdec->frame_backward, vdec->frames_data + off[2]);
         }
      }
      taille_images = vdec->frames_data ? (u32)(((size_t)vdec->luma_width * vdec->luma_height + 2 * (size_t)vdec->chroma_width * vdec->chroma_height) * 3) : 0;
      ST32(io, taille_images);
      if (taille_images) STBYTES(io, vdec->frames_data, taille_images);
      tampon_sync(io, &vdec->buffer, 0);
   }
   ST32(io, vdec_vus);
   STBYTES(io, infos, sizeof(infos));
   STS32(io, infos_tete); STS32(io, infos_nb);
   ST32(io, scan_mot); STS32(io, scan_attente); STBYTES(io, scan_octets, sizeof(scan_octets)); STS32(io, scan_n);
   ST32(io, scan_timecode); STS32(io, scan_gop); STS32(io, scan_seq);
   STS32(io, fin_vue); STS32(io, fin_signalee);
   STBYTES(io, &ref_attente, sizeof(ref_attente)); STS32(io, ref_presente);
   for (i = 0; i < 4; i++) image_sync(io, &bancs[i]);

   /* --- son --- */
   if (io->loading) MpegDecSonRaz();
   {
      plm_audio_t sauve = *adec;
      plm_buffer_t *buf = adec->buffer;
      u32 alloc[2][32];
      int c, k;
      for (c = 0; c < 2; c++) for (k = 0; k < 32; k++)
         alloc[c][k] = adec->allocation[c][k] ? (u32)(adec->allocation[c][k] - PLM_AUDIO_QUANT_TAB) : 0xFFFFFFFFu;
      sauve.buffer = NULL;
      memset(sauve.allocation, 0, sizeof(sauve.allocation));
      STBYTES(io, &sauve, sizeof(sauve));
      STA32(io, alloc, 64);
      if (io->loading) {
         *adec = sauve;
         adec->buffer = buf;
         for (c = 0; c < 2; c++) for (k = 0; k < 32; k++)
            adec->allocation[c][k] = alloc[c][k] == 0xFFFFFFFFu ? NULL : PLM_AUDIO_QUANT_TAB + alloc[c][k];
      }
      tampon_sync(io, &adec->buffer, 0);
   }
   STA16(io, pcm, sizeof(pcm) / 2);
   ST32(io, pcm_pos); ST32(io, pcm_nb);
}
