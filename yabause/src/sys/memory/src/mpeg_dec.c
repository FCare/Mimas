/*  Décodeurs de la carte MPEG : voir mpeg_dec.h.

    This file is part of Kronos (GPL v2 or later, see cs2.c).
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
static int evt_gop, evt_seq, evt_fin;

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
static void scan(const u8 *d, u32 n) {
   u32 k;
   for (k = 0; k < n; k++) {
      u8 b = d[k];
      if (scan_attente) {
         scan_octets[scan_n++] = b;
         if (scan_attente == 0x100 && scan_n == 2) {
            info_ajoute((scan_octets[1] >> 3) & 7, (u16)((scan_octets[0] << 2) | (scan_octets[1] >> 6)));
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
            case 0xB8: scan_attente = 0x1B8; scan_n = 0; break;
            case 0xB3: scan_seq = 1; break;
            case 0xB7: fin_vue = 1; break;
            default: break;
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
   evt_gop = evt_seq = evt_fin = 0;
   ref_presente = 0;
}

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

void MpegDecSonRaz(void) {
   if (adec) plm_audio_destroy(adec);
   abuf = plm_buffer_create_for_appending(16 * 1024);
   adec = plm_audio_create_with_buffer(abuf, 1);
   pcm_pos = pcm_nb = 0;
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
         s = plm_audio_decode(adec);
         if (!s) break;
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
