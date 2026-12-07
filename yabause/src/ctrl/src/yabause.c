/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2006 Theo Berkau
    Copyright 2006      Anders Montonen

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file yabause.c
    \brief Yabause main emulation functions and interface for the ports
*/


#include <sys/types.h>
#ifdef WIN32
#include <windows.h>
#endif
#include <string.h>
#include "savestate.h"
#include "yabause.h"
#include "cheat.h"
#include "cs0.h"
#include "cs2.h"
#include "debug.h"
#include "error.h"
#include "memory.h"
#include "m68kcore.h"
#include "peripheral.h"
#include "scsp.h"
#include "scspdsp.h"
#include "scu.h"
#include "sh2core.h"
#include "smpc.h"
#include "ygl.h"
#include "vdp2.h"
#include "yui.h"
#include "bios.h"
#include "movie.h"
#include "osdcore.h"
#include "stv.h"
#include "db.h"
#include "mpeg_carte.h"

#ifdef HAVE_LIBSDL
#if defined(__APPLE__) || defined(GEKKO)
 #ifdef HAVE_LIBSDL2
  #include <SDL2/SDL.h>
 #else
  #include <SDL/SDL.h>
 #endif
#else
 #include "SDL.h"
#endif
#endif
#if defined(_MSC_VER) || !defined(HAVE_SYS_TIME_H)
#include <time.h>
#else
#include <sys/time.h>
#endif
#ifdef _arch_dreamcast
#include <arch/timer.h>
#endif
#ifdef GEKKO
#include <ogc/lwp_watchdog.h>
#endif
#ifdef PSP
#include "psp/common.h"
#endif


#ifdef SYS_PROFILE_H
 #include SYS_PROFILE_H
#else
 #define DONT_PROFILE
 #include "profile.h"
#endif

#if HAVE_GDBSTUB
    #include "gdb/stub.h"
#endif

#include "perfetto_trace.h"

#ifdef _USE_PERFETTO_TRACE_

#include <fstream>
PERFETTO_TRACK_EVENT_STATIC_STORAGE();
#endif

//#define DEBUG_ACCURACY

#define THREAD_LOG //printf

//////////////////////////////////////////////////////////////////////////////
yabsys_struct yabsys;
u64 tickfreq;
//todo this ought to be in scspdsp.c
ScspDsp scsp_dsp = { 0 };

/* Mesure (KRONOS_TIMING=1) : temps réel passé par la boucle principale dans chaque
   famille d'appels, écrit à l'arrêt. */
#include <time.h>
static unsigned long long tm_ns[5];  /* 0 événements VDP, 1 SH-2+SCU, 2 son, 3 SMPC+CD, 4 fin d'image */
/* KRONOS_TIMING=2 : en plus, temps processeur du fil principal par famille (un appel
   système par mesure : la boucle en est ralentie, ne comparer que les proportions). */
static unsigned long long tm_cpu_ns[5];
static unsigned long long tm_loop_ns, tm_loop_cpu_ns;  /* boucle entière : temps réel, temps processeur du fil */
static unsigned long long tm_slices, tm_slices_ssh2, tm_frames;  /* tranches de MIN_STEP_RUN cycles */
static int tm_on = -1;
static inline unsigned long long tm_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
static inline unsigned long long tm_cpu_now(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
void YabauseTimingReport(void) {
  extern unsigned long long g_tm_vdp1_ns, g_tm_vdp2_ns, g_tm_compose_ns;
  extern unsigned long long g_tm_prep_wait_ns, g_tm_prep_run_ns;
  if (tm_on > 0) YuiMsg("[temps] fil VDP2 : relevés %.2f s, attente du fil %.2f s\n", g_tm_prep_run_ns / 1e9, g_tm_prep_wait_ns / 1e9);
  extern unsigned long long g_tm_render_ns[4], g_tm_vdp1_add_ns, g_vdp1_add_count, g_tm_vdp1_sync_ns, g_vdp1_syncs, g_vdp1_syncs_waited;
  if (tm_on > 0) YuiMsg("[temps] fil VDP1 : attentes %.2f s (%llu synchronisations dont %llu avec attente)\n", g_tm_vdp1_sync_ns / 1e9, g_vdp1_syncs, g_vdp1_syncs_waited);
  if (tm_on > 0) YuiMsg("[temps] VDP1 : vdp1_add %.2f s (%llu commandes)\n", g_tm_vdp1_add_ns / 1e9, g_vdp1_add_count);
  if (tm_on > 0) YuiMsg("[temps] composition : tracé VDP1 en attente %.2f s, attente de l'image GPU %.2f s, données par ligne %.2f s, plans + composition %.2f s\n",
                        g_tm_render_ns[0] / 1e9, g_tm_render_ns[1] / 1e9, g_tm_render_ns[2] / 1e9, g_tm_render_ns[3] / 1e9);
  extern unsigned long long g_tm_prep_cpu_ns;
  if (tm_on > 0) YuiMsg("[temps] fil VDP2 : temps processeur des relevés %.2f s\n", g_tm_prep_cpu_ns / 1e9);
  extern void vknbg_report(void);
  if (tm_on > 0) vknbg_report();
  extern void kvk_timer_report(void);
  if (tm_on > 0) kvk_timer_report();
  if (tm_on > 0) YuiMsg("[temps] dont VDP1 (commandes) %.2f s, VDP2 (préparation des plans) %.2f s, fin de tracé VDP2 + composition %.2f s\n",
                        g_tm_vdp1_ns / 1e9, g_tm_vdp2_ns / 1e9, g_tm_compose_ns / 1e9);
  { extern unsigned long long g_tm_vdp1_file_pleine_ns;
    if (tm_on > 0) YuiMsg("[temps] dont attente du fil VDP1 (file de messages pleine) %.2f s\n", g_tm_vdp1_file_pleine_ns / 1e9); }
  if (tm_on > 0) YuiMsg("[temps] événements VDP %.2f s, SH-2+SCU %.2f s, son %.2f s, SMPC+CD %.2f s, fin d'image %.2f s\n",
                        tm_ns[0] / 1e9, tm_ns[1] / 1e9, tm_ns[2] / 1e9, tm_ns[3] / 1e9, tm_ns[4] / 1e9);
  if (tm_on > 1) YuiMsg("[temps] processeur du fil principal : événements VDP %.2f s, SH-2+SCU %.2f s, son %.2f s, SMPC+CD %.2f s, fin d'image %.2f s\n",
                        tm_cpu_ns[0] / 1e9, tm_cpu_ns[1] / 1e9, tm_cpu_ns[2] / 1e9, tm_cpu_ns[3] / 1e9, tm_cpu_ns[4] / 1e9);
  if (tm_on > 0) YuiMsg("[temps] boucle principale : %.2f s réels, %.2f s de processeur (attentes %.2f s) ; %llu images, %llu tranches (%llu avec le SH-2 esclave)\n",
                        tm_loop_ns / 1e9, tm_loop_cpu_ns / 1e9, (tm_loop_ns - tm_loop_cpu_ns) / 1e9, tm_frames, tm_slices, tm_slices_ssh2);
  extern unsigned long long g_tm_hz_join_ns;
  if (tm_on > 0) YuiMsg("[temps] attente active du fil son par le fil principal %.2f s\n", g_tm_hz_join_ns / 1e9);
  extern void SH2TimingReport(void);
  if (tm_on > 0) SH2TimingReport();
}

//////////////////////////////////////////////////////////////////////////////

#ifndef NO_CLI
void print_usage(const char *program_name) {
   YuiMsg("Yabause v" VERSION "\n");
   YuiMsg("\n"
          "Purpose:\n"
          "  This program is intended to be a Sega Saturn emulator\n"
          "\n"
          "Usage: %s [OPTIONS]...\n", program_name);
   YuiMsg("   -h         --help                 Print help and exit\n");
   YuiMsg("   -b STRING  --bios=STRING          bios file\n");
   YuiMsg("   -l STRING  --language=STRING      english, deutsch, french, spanish,\n                                     italian, japanese\n");
   YuiMsg("   -i STRING  --iso=STRING           iso/cue file\n");
   YuiMsg("   -c STRING  --cdrom=STRING         cdrom path\n");
   YuiMsg("   -ns        --nosound              turn sound off\n");
   YuiMsg("   -a         --autostart            autostart emulation\n");
   YuiMsg("   -f         --fullscreen           start in fullscreen mode\n");
}
#endif

//////////////////////////////////////////////////////////////////////////////


static int64_t nextFrameTime = 0;
static int autoframeskipenab=0;

#ifdef TIMING_SWAP
void YuiTimedSwapBuffers(){
  unsigned u64 now = YabauseGetTicks();
  YuiSwapBuffers();
  YuiMsg("delay %ld\n",YabauseGetTicks() - now);
}
#endif

static int fpsframecount = 0;
static int vdp1fpsframecount = 0;
static int fps = 0;
static int vdp1fps = 0;

static void syncVideoMode(void) {
  int64_t sleep = 0;
  int64_t now;
  int64_t delay = 0;
  YuiEndOfFrame();
  now = YabauseGetTicks();
  if (nextFrameTime == 0) nextFrameTime = YabauseGetTicks();
  if(nextFrameTime > now) {
    if (isAutoFrameSkip() == 0) {
      sleep = ((nextFrameTime - now)*1000000.0)/yabsys.tickfreq;
      delay = YabThreadUSleep(sleep) * yabsys.tickfreq/1000000.0;
      nextFrameTime += delay;
    }
  }
  nextFrameTime  += yabsys.OneFrameTime;
  // if ((isAutoFrameSkip() == 0)||(fpsframecount == 0)) {
  //   now = YabauseGetTicks();
  // }
  if (fpsframecount == 0) nextFrameTime = YabauseGetTicks() + yabsys.OneFrameTime;

}

void resetSyncVideo(void) {
  nextFrameTime = 0;
  resetFrameSkip();
}

// PAL
// CLKTYPE_26MHZ
// 28437500 * 15.0/16.0 / 50 /313 = 533203 cycles/313 lines = 1703 cycles/line => 38 ns/cycle
// CLKTYPE_28MHZ
// 28437500 * 1.0 / 50 /313 = 568750/313 lines = 1817 cycles => 35 ns/cycle
//
// NTSC
// CLKTYPE_26MHZ
// (39375000.0 / 11.0) * 8.0 * 15.0/16.0 / (60/1.001) / 263 = 447890/263 lines = 1703 cycles/line => 37ns/cycle
// CLKTYPE_28MHZ
// (39375000.0 / 11.0) * 8.0 * 1.0 / (60/1.001) / 263 = 477750cycles/263 lines = 1817 cycles/lines => 35ns/cycle
#define MIN_STEP_RUN (32)
/* Quantum par défaut : l'intervalle entier jusqu'au prochain événement de la ligne, plafonné
   à 128 cycles. Le seul intervalle plus long est le dernier de la ligne (161 cycles en 320
   points, 263 en 352). Le quantum est aussi le délai de réponse d'un SH-2 à l'autre : l'introduction de
   Mass Destruction ne s'affiche plus quand il atteint 256 cycles (elle s'affiche de 32 à
   240), et ni le SCU ni un seul des deux SH-2 découpé plus fin n'y change rien : c'est
   l'alternance elle-même qui compte. 128 laisse une marge de deux. */
#define SPAN_STEP_RUN (128)
#define SIGNAL_STEP (16)
#define SIGNAL_WINDOW (1024)
extern int g_sh2_signal;

#define DECILINE_STEP     (18)
#define HBLANKOUT_STEP    (1)
#define HBLANKIN_IT_STEP  (10)
#define HBLANKIN_STEP     (11)
/* Début d'une ligne du VDP2 (le compteur V avance) : au retour horizontal, après HBLANK-IN, au début
   de la déciligne VLINE_STEP de la ligne de Kronos du même numéro. Une ligne de Kronos L montre la
   rangée L - 1 (décilignes 1 à 9, copie des registres à HBLANK-IN, Vdp2Lines[L]) ; la ligne L du VDP2
   va donc de la déciligne VLINE_STEP de la ligne L de Kronos à la même déciligne de la ligne L + 1.
   Le VDP2 de MiSTer (VDP2.sv : VCT avance au point BREAK_DOT, 15AH en 320 points, 22 points après
   HBLANK) et Mednafen (vdp2.cpp, IncVCounter dans la phase HSYNC) placent le changement de ligne au
   même endroit ; le manuel (VDP2, chapitre 2) ne le date pas. VBLANK-IN et VBLANK-OUT tombent sur ce
   changement de ligne (VINT de VDP2.sv, Out_VB de Mednafen). */
#define VLINE_STEP        (12)
#define VBLANKIN_IT_STEP  (12)
#define VBLANKIN_STEP     (13)
#define VBLANKOUT_IT_STEP (12)
#define VBLANKOUT_STEP    (13)

int Vdp2VlineStep(void) { return VLINE_STEP; }   // vdp2.c (VCNT)
/* Durée des décilignes : [déciligne][0 : SH-2, 1 : SMPC et CD][horloge : 0 = 320 points
   (CLKTYPE_26MHZ), 1 = 352 points (CLKTYPE_28MHZ)]. Une ligne dure 427 points en 320 et 455 en
   352, un point valant 4 cycles du SH-2, soit 1708 et 1820 cycles, en NTSC comme en PAL :
   VDP2.sv de MiSTer (BREAK_DOT 15AH puis saut de 3B0H à 3FFH : 347 + 80 points ; 176H : 375 + 80 ;
   un point tous les 4 fronts, DOTCLK_DIV, sans dépendance à PAL) et Mednafen (vdp2.cpp, HTimings :
   1ABH et 1C7H points ; ss.cpp : point = horloge / 4) concordent ; le manuel du SMPC (CKCHG352,
   CKCHG320) change l'horloge du système, et donc la durée de la ligne en cycles. Avant : la colonne
   était choisie par la norme (NTSC 1817 cycles, PAL 1702), quelle que soit l'horloge ; en NTSC
   320 points le FRT comptait 6,4 % de trop par image (banc matériel). */
static const u32 cycles[DECILINE_STEP][2][2] = {
  {{12,12},{1,1}}, //HBlankout //Start of displayed line
  {{128,128},{4,5}},
  {{128,128},{5,4}},
  {{128,128},{5,5}},
  {{128,128},{4,4}},
  {{128,128},{5,4}},
  {{128,128},{5,5}},
  {{128,128},{5,4}},
  {{128,128},{5,5}},
  {{128,128},{5,4}},
  {{25,25},{4,4}},  //HBLANKIN_IT_STEP
  {{103,103},{5,5}}, //HBLANKIN_STEP
  {{50,50},{1,2}}, //1292 cycles //End of displayed line ; VLINE_STEP : début de ligne du VDP2, VBLANK-IN/OUT
  {{25,25},{1,1}},
  {{125,125},{5,4}},
  {{40,40},{2,1}},
  {{15,25},{1,1}},
  {{161,263},{5,9}}
};
static int clockCol(void) { return yabsys.CurSH2FreqType == CLKTYPE_28MHZ; }

void YabauseChangeTiming(int freqtype) {

   yabsys.DecilineCount = 0;
   yabsys.LineCount = 0;
   yabsys.CurSH2FreqType = freqtype;

   MSH2->cycleFrac = 0;
   SSH2->cycleFrac = 0;
}

//////////////////////////////////////////////////////////////////////////////
extern int tweak_backup_file_size;
extern YabSem * g_scsp_ready;
extern YabSem * g_cpu_ready;

static void sh2ExecuteSync( SH2_struct* sh, int req ) {
   int unbiasedReq = req + sh->cdiff;
   if (unbiasedReq > 0) {
     int sh2start = sh->cycles;
     SH2Exec(sh, unbiasedReq);
     sh->cdiff = unbiasedReq - (sh->cycles-sh2start);
   } else {
     sh->cdiff += req;
   }
}

int YabauseSh2Init(yabauseinit_struct *init)
{
   // Need to set this first, so init routines see it
   yabsys.usecache = init->usecache;
   yabsys.vsyncon = init->vsyncon;
   yabsys.wireframe_mode = init->wireframe_mode;
   yabsys.isRotated = 0;
   nextFrameTime = 0;

   // Initialize both cpu's
   if (SH2Init(init->sh2coretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("SH2"));
      return -1;
   }

   if ((BiosRom = T2MemoryInit(0x80000)) == NULL)
      return -1;

   if ((HighWram = T2MemoryInit(0x100000)) == NULL)
      return -1;

   if ((LowWram = T2MemoryInit(0x100000)) == NULL)
      return -1;

   BackupInit(init->buppath, init->extend_backup);

   if (CartInit(init->cartpath, init->carttype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Cartridge"));
      return -1;
   }
   // Only an ST-V game carries these, and a Saturn disc has neither. Running it
   // regardless fails for every Saturn game and takes the whole init down with
   // it, since both calls refuse a null path and a null romset.
   if (init->stvgamepath != NULL || init->stvgame != NULL)
   {
     if (STVSingleInit(init->stvgamepath, init->stvbiospath, init->eepromdir, init->stv_favorite_region) != 0) {
       if (STVInit(init->stvgame, init->cartpath, init->eepromdir, init->stv_favorite_region) != 0)
       {
         YabSetError(YAB_ERR_CANNOTINIT, _("STV emulation"));
         return -1;
       }
     }
   }

   MappedMemoryInit();

   MSH2->cycleFrac = 0;
   MSH2->cycleLost = 0;
   MSH2->cdiff = 0;

   SSH2->cycleFrac = 0;
   SSH2->cycleLost = 0;
   SSH2->cdiff = 0;
   return 0;
}

static u64 fpsticks = 0;

#ifdef _USE_PERFETTO_TRACE_

std::unique_ptr<perfetto::TracingSession> myTracingSession;

void InitializePerfetto() {
  perfetto::TracingInitArgs args;
  args.backends = perfetto::kInProcessBackend;

  perfetto::Tracing::Initialize(args);
  perfetto::TrackEvent::Register();
}

std::unique_ptr<perfetto::TracingSession> StartTracing() {
  perfetto::TraceConfig cfg;
  cfg.add_buffers()->set_size_kb(1024);
  auto* ds_cfg = cfg.add_data_sources()->mutable_config();
  ds_cfg->set_name("track_event");

  auto tracing_session = perfetto::Tracing::NewTrace();
  tracing_session->Setup(cfg);
  tracing_session->StartBlocking();
  return tracing_session;
}

void StopTracing(std::unique_ptr<perfetto::TracingSession> tracing_session) {
  perfetto::TrackEvent::Flush();

  // Stop tracing and read the trace data.
  tracing_session->StopBlocking();
  std::vector<char> trace_data(tracing_session->ReadTraceBlocking());

  // Write the result into a file.
  // Note: To save memory with longer traces, you can tell Perfetto to write
  // directly into a file by passing a file descriptor into Setup() above.
  std::ofstream output;
  output.open("kronos.pftrace", std::ios::out | std::ios::binary);
  output.write(&trace_data[0], std::streamsize(trace_data.size()));
  output.close();
  PERFETTO_LOG(
      "Trace written in kronos.pftrace file. To read this trace in "
      "text form, run `./tools/traceconv text kronos.pftrace`");
}
#endif

static int YabauseFullInit(yabauseinit_struct *init)
{
#ifdef _USE_PERFETTO_TRACE_
  InitializePerfetto();
  myTracingSession = StartTracing();

TRACE_EMULATOR("YabauseInit");

#endif
   // Need to set this first, so init routines see it
   yabsys.usecache = init->usecache;
   yabsys.vsyncon = init->vsyncon;
   yabsys.wireframe_mode = init->wireframe_mode;
   yabsys.skipframe = init->skipframe;
   yabsys.isRotated = 0;
   nextFrameTime = 0;

   // Initialize both cpu's
   if (SH2Init(init->sh2coretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("SH2"));
      return -1;
   }

   if ((BiosRom = T2MemoryInit(0x80000)) == NULL)
      return -1;

   if ((HighWram = T2MemoryInit(0x100000)) == NULL)
      return -1;

   if ((LowWram = T2MemoryInit(0x100000)) == NULL)
      return -1;

   if (BackupInit(init->buppath, init->extend_backup) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Backup Ram"));
      return -1;
   }
   // check if format is needed?

   if (Cs2Init(init->cdcoretype, init->cdpath, init->mpegpath) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("CS2"));
      return -1;
   }

   // Now that we have some informations on current game, trying to auto-detect required settings
   if (init->auto_cart != 0)
      DBLookup(&init->carttype, &init->cartpath, init->supportdir);

   if (CartInit(init->cartpath, init->carttype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Cartridge"));
      return -1;
   }

   // Only an ST-V game carries these, and a Saturn disc has neither. Running it
   // regardless fails for every Saturn game and takes the whole init down with
   // it, since both calls refuse a null path and a null romset.
   if (init->stvgamepath != NULL || init->stvgame != NULL)
   {
     if (STVSingleInit(init->stvgamepath, init->stvbiospath, init->eepromdir, init->stv_favorite_region) != 0) {
       if (STVInit(init->stvgame, init->cartpath, init->eepromdir, init->stv_favorite_region) != 0)
       {
         YabSetError(YAB_ERR_CANNOTINIT, _("STV emulation"));
         return -1;
       }
     }
   }

   MappedMemoryInit();

   MSH2->cycleFrac = 0;
   MSH2->cycleLost = 0;
   MSH2->cdiff = 0;

   SSH2->cycleFrac = 0;
   SSH2->cycleLost = 0;
   SSH2->cdiff = 0;

   if (VideoInit(init->vidcoretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Video"));
      return -1;
   }

// Fix : Enum doesn't exist without those defines
   // Settings
   VideoSetSetting(VDP_SETTING_FILTERMODE,init->video_filter_type);
   VideoSetSetting(VDP_SETTING_UPSCALMODE,init->video_upscale_type);
   VideoSetSetting(VDP_SETTING_RESOLUTION_MODE, init->resolution_mode);
   VideoSetSetting(VDP_SETTING_ASPECT_RATIO, init->stretch);
   VideoSetSetting(VDP_SETTING_WIREFRAME, init->wireframe_mode);
   VideoSetSetting(VDP_SETTING_MESH_MODE, init->meshmode);
   VideoSetSetting(VDP_SETTING_BANDING_MODE, init->bandingmode);

   // Initialize input core
   if (PerInit(init->percoretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Peripheral"));
      return -1;
   }

   if (ScuInit() != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("SCU"));
      return -1;
   }

   if (M68KInit(init->m68kcoretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("M68K"));
      return -1;
   }

   if (ScspInit(init->sndcoretype) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("SCSP/M68K"));
      return -1;
   }

   if (Vdp1Init() != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("VDP1"));
      return -1;
   }

   if (Vdp2Init() != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("VDP2"));
      return -1;
   }

   if (SmpcInit(init->regionid, init->basetime, init->smpcpath, init->languageid) != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("SMPC"));
      return -1;
   }

   if (CheatInit() != 0)
   {
      YabSetError(YAB_ERR_CANNOTINIT, _("Cheat System"));
      return -1;
   }

   YabauseChangeTiming(CLKTYPE_26MHZ);

   if (init->vsyncon == 0)
      EnableAutoFrameSkip();

#ifdef YAB_PORT_OSD
   OSDChangeCore(init->osdcoretype);
#else
   OSDChangeCore(OSDCORE_DEFAULT);
#endif
   if (yabsys.isSTV == 0) {
	   if (init->biospath != NULL && strlen(init->biospath))
	   {
		   if (LoadBios(init->biospath) != 0)
		   {
			   YabSetError(YAB_ERR_FILENOTFOUND, (void *)init->biospath);
			   return -2;
		   }
		   yabsys.emulatebios = 0;
	   }
	   else {
		   yabsys.emulatebios = 1;
       T2WriteLong(BiosRom, 0x04, 0x06002000); // set base stack pointer
     }
   }
   else yabsys.emulatebios = 0;

   yabsys.usequickload = 0;

   YabauseResetNoLoad();

   if (init->skip_load)
   {
	   return 0;
   }

   if (yabsys.usequickload || yabsys.emulatebios)
   {
      if (YabauseQuickLoadGame() != 0)
      {
         if (yabsys.emulatebios)
         {
            YabSetError(YAB_ERR_CANNOTINIT, _("Game"));
            return -2;
         }
         else
            YabauseResetNoLoad();
      }
   }

   if (Cs2GetRegionID() >= 0xA) YabauseSetVideoFormat(VIDEOFORMATTYPE_PAL);
   else YabauseSetVideoFormat(VIDEOFORMATTYPE_NTSC);

#ifdef HAVE_GDBSTUB
   GdbStubInit(MSH2, 43434);
#endif

   fpsticks = YabauseGetTicks();
   return 0;
}

static int YabauseRefreshInit(yabauseinit_struct *init) {
  Cs2DeInit();
  if (Cs2Init(init->cdcoretype, init->cdpath, init->mpegpath) != 0)
  {
     YabSetError(YAB_ERR_CANNOTINIT, _("CS2"));
     return -1;
  }

  if (init->auto_cart != 0)
     DBLookup(&init->carttype, &init->cartpath, init->supportdir);

  if (CartInit(init->cartpath, init->carttype) != 0)
  {
     YabSetError(YAB_ERR_CANNOTINIT, _("Cartridge"));
     return -1;
  }

  // Only an ST-V game carries these, and a Saturn disc has neither. Running it
  // regardless fails for every Saturn game and takes the whole init down with
  // it, since both calls refuse a null path and a null romset.
  if (init->stvgamepath != NULL || init->stvgame != NULL)
  {
    if (STVSingleInit(init->stvgamepath, init->stvbiospath, init->eepromdir, init->stv_favorite_region) != 0) {
      if (STVInit(init->stvgame, init->cartpath, init->eepromdir, init->stv_favorite_region) != 0)
      {
        YabSetError(YAB_ERR_CANNOTINIT, _("STV emulation"));
        return -1;
      }
    }
  }

  MappedMemoryInit();

  if (yabsys.isSTV == 0) {
    if (init->biospath != NULL && strlen(init->biospath))
    {
      if (LoadBios(init->biospath) != 0)
      {
        YabSetError(YAB_ERR_FILENOTFOUND, (void *)init->biospath);
        return -2;
      }
      yabsys.emulatebios = 0;
    }
    else {
      yabsys.emulatebios = 1;
      T2WriteLong(BiosRom, 0x04, 0x06002000); // set base stack pointer
    }
  }
  else {
    yabsys.emulatebios = 0;
  }

  yabsys.usequickload = 0;

  YabauseResetNoLoad();

  if (init->skip_load)
  {
    return 0;
  }

  if (yabsys.usequickload || yabsys.emulatebios)
  {
     if (YabauseQuickLoadGame() != 0)
     {
        if (yabsys.emulatebios)
        {
           YabSetError(YAB_ERR_CANNOTINIT, _("Game"));
           return -2;
        }
        else
           YabauseResetNoLoad();
     }
  }

  if (Cs2GetRegionID() >= 0xA) YabauseSetVideoFormat(VIDEOFORMATTYPE_PAL);
  else YabauseSetVideoFormat(VIDEOFORMATTYPE_NTSC);

  YabSemTryWait(g_cpu_ready);
  YabSemPost(g_cpu_ready);
  YabSemTryWait(g_scsp_ready);
  YabSemPost(g_scsp_ready);
  return 0;
}

int YabauseInit(yabauseinit_struct *init)
{
  if (BiosRom == NULL) return YabauseFullInit(init);
  else return YabauseRefreshInit(init);
}

//////////////////////////////////////////////////////////////////////////////

void YabFlushBackups(void)
{
  BackupFlush();
  CartFlush();
}

//////////////////////////////////////////////////////////////////////////////

void YabauseDeInit(void) {

   STVDeInit();
   Vdp2DeInit();
   Vdp1DeInit();

   SH2DeInit();

   if (BiosRom)
      T2MemoryDeInit(BiosRom);
   BiosRom = NULL;

   if (HighWram)
      T2MemoryDeInit(HighWram);
   HighWram = NULL;

   if (LowWram)
      T2MemoryDeInit(LowWram);
   LowWram = NULL;

   BackupDeinit();

   CartDeInit();
   Cs2DeInit();
   ScuDeInit();
   ScspDeInit();
   SmpcDeInit();
   PerDeInit();
   VideoDeInit();
   CheatDeInit();

#ifdef _USE_PERFETTO_TRACE_
   StopTracing(std::move(myTracingSession));
#endif
}

//////////////////////////////////////////////////////////////////////////////

void YabauseResetNoLoad(void) {
   SH2Reset(MSH2);
   YabauseStopSlave();
   memset(HighWram, 0, 0x100000);
   memset(LowWram, 0, 0x100000);

   // Reset CS0 area here
   // Reset CS1 area here
   Cs2Reset();
   ScuReset(1);
   ScspReset();
   Vdp1Reset();
   Vdp2Reset();
   SmpcReset();

   nextFrameTime = 0;

   SH2PowerOn(MSH2);
}

//////////////////////////////////////////////////////////////////////////////

void YabauseReset(void) {

   YabauseResetNoLoad();

   if (yabsys.usequickload || yabsys.emulatebios)
   {
      if (YabauseQuickLoadGame() != 0)
      {
         if (yabsys.emulatebios)
            YabSetError(YAB_ERR_CANNOTINIT, _("Game"));
         else
            YabauseResetNoLoad();
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

void YabauseResetButton(void) {
   // This basically emulates the reset button behaviour of the saturn. This
   // is the better way of reseting the system since some operations (like
   // backup ram access) shouldn't be interrupted and this allows for that.

   SmpcResetButton();
}

//////////////////////////////////////////////////////////////////////////////

int YabauseExec(void) {
  TRACE_EMULATOR("YabauseExec");
#if 0
	//automatically advance lag frames, this should be optional later
	if (FrameAdvanceVariable > 0 && LagFrameFlag == 1){
		FrameAdvanceVariable = NeedAdvance; //advance a frame
		YabauseEmulate();
		FrameAdvanceVariable = Paused; //pause next time
		return(0);
	}

	if (FrameAdvanceVariable == Paused){
		ScspMuteAudio(SCSP_MUTE_SYSTEM);
		return(0);
	}

	if (FrameAdvanceVariable == NeedAdvance){  //advance a frame
		FrameAdvanceVariable = Paused; //pause next time
		ScspUnMuteAudio(SCSP_MUTE_SYSTEM);
		YabauseEmulate();
	}

	if (FrameAdvanceVariable == RunNormal ) { //run normally
		ScspUnMuteAudio(SCSP_MUTE_SYSTEM);
		YabauseEmulate();
	}
#else
  // ScspUnMuteAudio(SCSP_MUTE_SYSTEM);
  YabauseEmulate();
#endif
	return 0;
}

//////////////////////////////////////////////////////////////////////////////
int saved_centicycles;

u32 YabauseGetCpuTime(){

  return MSH2->cycles;
}

//////////////////////////////////////////////////////////////////////////////
static void FPSDisplay(void)
{
  fpsframecount++;
  u64 now = YabauseGetTicks();
  if (now >= fpsticks + yabsys.tickfreq)
  {
    u64 delta = now - (fpsticks + yabsys.tickfreq);
    fps = fpsframecount;
    vdp1fps = vdp1fpsframecount;
    fpsframecount = 0;
    vdp1fpsframecount = 0;
    fpsticks = YabauseGetTicks() - delta;
  }
  if (isAutoFrameSkip() == 0) {
    OSDPushMessage(OSDMSG_FPS, 1, "VDP2 %02d/%02d FPS", fps, yabsys.IsPal ? 50 : 60);
    OSDPushMessage(OSDMSG_VDP1_FPS, 1, "VDP1 %02d FPS", vdp1fps);
  } else {
    OSDPushMessage(OSDMSG_FPS, 1, "VDP2 %02d FPS", fps);
    OSDPushMessage(OSDMSG_VDP1_FPS, 1, "VDP1 %02d FPS", vdp1fps);
  }
}

void addVdp1Framecount (){
  vdp1fpsframecount++;
}

void dropFrameDisplay() {
  fpsframecount--;
  if (fpsframecount < -1) fpsframecount = -1;
}

u32 YabauseGetFrameCount() {
  return yabsys.frame_count;
}

//#define YAB_STATICS
void SyncCPUtoSCSP();
u64 g_m68K_dec_cycle = 0;


/* KRONOS_SH2_TRACE=<fichier> : une ligne par image avec un condensé de l'état des deux SH-2
   (registres, cycles) et de la RAM de travail. Deux exécutions qui se comportent de la même
   façon donnent le même fichier : c'est le critère pour comparer l'interpréteur et le
   recompilateur dynamique. */
static FILE *sh2_trace_file;
static int sh2_trace_on = -1;
static u64 sh2_trace_mix(u64 h, const void *data, size_t len) {
  const u8 *p = (const u8 *)data;
  size_t i;
  for (i = 0; i + 8 <= len; i += 8) { u64 v; memcpy(&v, p + i, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
  for (; i < len; i++) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}
/* KRONOS_DUMP_HWRAM=<fichier> : la RAM haute (1 Mo, octets dans l'ordre de la Saturn) et les
   registres des deux SH-2 à la fin de l'image KRONOS_DUMP_FRAME (1000 par défaut), pour désassembler l'endroit où un jeu reste bloqué. */
static void sh2_dump_hwram(void) {
  FILE *f = fopen(getenv("KRONOS_DUMP_HWRAM"), "wb");
  u32 a; int c, i;
  if (!f) return;
  for (a = 0; a < 0x100000; a++) fputc(T2ReadByte(HighWram, a), f);
  fclose(f);
  for (c = 0; c < 2; c++) {
    const SH2_struct *sh = c ? SSH2 : MSH2;
    fprintf(stderr, "[dump] %s PC %08x PR %08x SR %03x GBR %08x", c ? "esclave" : "maître", sh->regs.PC, sh->regs.PR, sh->regs.SR.all, sh->regs.GBR);
    for (i = 0; i < 16; i++) fprintf(stderr, " R%d %08x", i, sh->regs.R[i]);
    fprintf(stderr, "\n");
  }
}

static void sh2_trace_frame(void) {
  static unsigned long frame;
  static long dump_at = -2, dump_n = 0;
  if (dump_at == -2) dump_at = getenv("KRONOS_DUMP_HWRAM") ? (getenv("KRONOS_DUMP_FRAME") ? atol(getenv("KRONOS_DUMP_FRAME")) : 1000) : -1;
  if (dump_n++ == dump_at) sh2_dump_hwram();
  u64 hreg = 0xCBF29CE484222325ull, hram;
  if (sh2_trace_on < 0) {
    const char *f = getenv("KRONOS_SH2_TRACE");
    sh2_trace_on = (f != NULL) && ((sh2_trace_file = fopen(f, "w")) != NULL);
  }
  if (!sh2_trace_on) return;
  hreg = sh2_trace_mix(hreg, &MSH2->regs, sizeof(MSH2->regs));
  hreg = sh2_trace_mix(hreg, &MSH2->cycles, sizeof(MSH2->cycles));
  hreg = sh2_trace_mix(hreg, &SSH2->regs, sizeof(SSH2->regs));
  hreg = sh2_trace_mix(hreg, &SSH2->cycles, sizeof(SSH2->cycles));
  hram = sh2_trace_mix(hreg, HighWram, 0x100000);
  hram = sh2_trace_mix(hram, LowWram, 0x100000);
  /* après les condensés : PC et PR des deux SH-2, cache actif, pour situer un écart */
  fprintf(sh2_trace_file, "%lu %016llx %016llx M %08x %08x c%d S %08x %08x c%d\n", frame++, (unsigned long long)hreg, (unsigned long long)hram,
          MSH2->regs.PC, MSH2->regs.PR, MSH2->cacheOn | (MSH2->cacheCE << 1), SSH2->regs.PC, SSH2->regs.PR, SSH2->cacheOn | (SSH2->cacheCE << 1));
  fflush(sh2_trace_file);
}

/* KRONOS_SCHED_STATS=1 : mesure de ce que font les tranches de MIN_STEP_RUN cycles, écrite
   sur la sortie d'erreur à l'arrêt (instrumentation de l'étape 5, voir
   docs/modernisation/ORDONNANCEUR.md). Une tranche « au même état » rend le SH-2 avec
   exactement les registres qu'il avait en entrant, PC compris : il attend. */
extern scudspregs_struct * ScuDsp;
int ScuEvalPending(void);   // scu.c
unsigned long long g_sched_ici[2];   /* captures d'entrée du FRT : [0] vers le maître, [1] vers l'esclave */
static int sched_on = -1;
static struct {
  unsigned long long slices, same, irq, run[4]; /* run : tranches dans des suites de 1, 2-7, 8-63, 64+ tranches au même état */
  unsigned streak;
} sched_cpu[2];
static unsigned long long sched_scu_dma, sched_scu_dsp, sched_scu_t1, sched_scu_idle, sched_frames;
static void sched_streak_end(int c) {
  const unsigned n = sched_cpu[c].streak;
  if (n) sched_cpu[c].run[n >= 64 ? 3 : n >= 8 ? 2 : n >= 2 ? 1 : 0] += n;
  sched_cpu[c].streak = 0;
}
static void sched_report(void) {
  int c;
  for (c = 0; c < 2; c++) {
    sched_streak_end(c);
    if (sched_cpu[c].slices == 0) continue;
    fprintf(stderr, "[ordo] %s : %llu tranches (%.0f par image), %.1f %% au même état (suites de 1 : %.1f %%, 2-7 : %.1f %%, 8-63 : %.1f %%, 64+ : %.1f %%), %.1f interruptions prises par image, %.1f captures FRT reçues par image\n",
            c ? "esclave" : "maître", sched_cpu[c].slices, (double)sched_cpu[c].slices / sched_frames,
            100.0 * sched_cpu[c].same / sched_cpu[c].slices, 100.0 * sched_cpu[c].run[0] / sched_cpu[c].slices, 100.0 * sched_cpu[c].run[1] / sched_cpu[c].slices,
            100.0 * sched_cpu[c].run[2] / sched_cpu[c].slices, 100.0 * sched_cpu[c].run[3] / sched_cpu[c].slices,
            (double)sched_cpu[c].irq / sched_frames, (double)g_sched_ici[c] / sched_frames);
  }
  fprintf(stderr, "[ordo] SCU : %.1f %% des tranches sans rien à faire, DMA %.1f %%, DSP %.1f %%, minuterie 1 %.1f %%\n",
          100.0 * sched_scu_idle / sched_cpu[0].slices, 100.0 * sched_scu_dma / sched_cpu[0].slices,
          100.0 * sched_scu_dsp / sched_cpu[0].slices, 100.0 * sched_scu_t1 / sched_cpu[0].slices);
}
static void sched_slice(SH2_struct *sh, int req) {
  const int c = sh->isslave;
  sh2regs_struct before = sh->regs;
  sched_cpu[c].slices++;
  if (sh->intPriority != 0) sched_cpu[c].irq++;
  sh2ExecuteSync(sh, req);
  if (memcmp(&before, &sh->regs, sizeof(before)) == 0) { sched_cpu[c].same++; sched_cpu[c].streak++; }
  else sched_streak_end(c);
}

/* Étape 5, ligne de temps : fait avancer les deux SH-2 et le SCU de nb_cycles cycles, de
   l'événement courant de la ligne au suivant. C'est ici, et seulement ici, que se décide
   l'entrelacement (aujourd'hui : maître, esclave, SCU par quantum de MIN_STEP_RUN cycles). */
/* Réglages et état de l'entrelacement, au niveau du fichier pour la sauvegarde d'état. */
static int step_run = 0;      /* quantum (KRONOS_STEP), 0 : pas encore lu */
static int signal_on = -1;    /* fenêtre de dialogue (KRONOS_SIGNAL), -1 : pas encore lu */
static int signal_left = 0;   /* cycles restants de la fenêtre de dialogue en cours : ÉTAT de la machine */

static void sched_settings(void) {
  if (step_run == 0) { const char *e = getenv("KRONOS_STEP"); step_run = e ? atoi(e) : SPAN_STEP_RUN; if (step_run < 1) step_run = SPAN_STEP_RUN; }
  if (signal_on < 0) { const char *e = getenv("KRONOS_SIGNAL"); signal_on = !(e && *e == '0'); }
}

/* Réglages d'entrelacement écrits dans l'en-tête des sauvegardes d'état. */
int YabauseStateQuantum(int *signal) {
  sched_settings();
  *signal = signal_on;
  return step_run;
}

/* Section « SYS » des sauvegardes d'état : ligne de temps de la machine. Une sauvegarde se
   prend entre deux images : LineCount et DecilineCount valent alors la fin de l'image
   précédente et sont remis à zéro au début de la suivante ; ils sont écrits quand même
   pour que l'empreinte de l'état les couvre. */
void YabauseStateSync(StateIO *io) {
  ST32(io, yabsys.frame_count);
  ST64(io, g_master_cycles);
  STS32(io, yabsys.DecilineCount);
  STS32(io, yabsys.LineCount);
  STS32(io, yabsys.VBlankLineCount);
  STS32(io, yabsys.MaxLineCount);
  ST32(io, yabsys.DecilineStop);
  ST32(io, yabsys.DecilineUsec);
  ST32(io, yabsys.UsecFrac);
  STS32(io, yabsys.CurSH2FreqType);
  STS32(io, yabsys.IsPal);
  ST8(io, yabsys.IsSSH2Running);
  STS32(io, yabsys.vdp1cycles);
  STS32(io, signal_left);
  STS32(io, g_sh2_signal);
  if (io->version >= 2) { ST32(io, g_bus_free_q); ST64(io, *SH2BusFrameBase()); }   // bus partagé des SH-2, phase du SCSP (sh2core.c)
}

/* Étape D, mode exact (KRONOS_SCHED=exact, docs/BUS_CYCLE_ETAPE_D.md) : même entrelacement que la
   référence à un cycle (KRONOS_STEP=1), où chaque tour d'un cycle fait avancer le maître, puis
   l'esclave, puis la SCU d'un cycle. Un SH-2 dont l'instruction suivante commence à l'instant t
   l'exécute au tour t + 1, le maître avant l'esclave : la référence exécute donc les instructions
   dans l'ordre de leur instant de départ, maître d'abord à égalité, et la SCU a avancé jusqu'à t
   quand une instruction commence à t. Le mode exact fait la même chose sans passer par chaque
   cycle : il prend le SH-2 dont l'instruction suivante commence le plus tôt, fait avancer la SCU
   jusqu'à cet instant (ScuExec est additif quand aucune instruction ne s'exécute entre deux
   tours), puis exécute l'instruction (SH2Exec(sh, 1), comme un tour de la référence). */
void SH2DynMemRefresh(void);
static int sched_mode = -1;   /* 0 : quantum (défaut), 1 : exact */
static INLINE u32 sh2Now(const SH2_struct *sh) { return sh->cycles + (u32)sh->frameOff; }
/* Fenêtre d'un SH-2 : ses unités qui commencent avant limit (temps de l'image), en un ou plusieurs
   appels à SH2Exec. Un appel SH2Exec(sh, n) exécute les unités qui commencent avant cycles + n et
   prend ses interruptions au début ; il équivaut à n tours de la référence tant que rien de ce que
   voit le SH-2 ne change pendant l'appel. Ce qui peut changer est borné ou arrête l'appel :
   - échéance du FRT : elle termine l'appel (SH2Exec fait FRTExec à la fin, comme la référence après
     l'unité qui franchit l'échéance) ;
   - DMAC du SH-2 en marche, chien de garde en marche : une unité par appel ;
   - interruption devenue présente, registre interne écrit, registre de la SCU qui fera réévaluer
     les interruptions : g_exact_break arrête l'appel après l'unité en cours (sh2int.c). */
/* KRONOS_SCHED_STATS=1 en mode exact : par SH-2, nombre d'appels à SH2Exec et cycles exécutés ;
   g_bus_claims (sh2core.c) : accès qui sortent sur le bus partagé. Le rapport donne la longueur
   moyenne d'une fenêtre et celle d'une suite d'instructions sans accès partagé (docs/BUS_CYCLE_ETAPE_D.md). */
static unsigned long long exact_stats[2][2];
extern unsigned long long g_bus_claims[2];
static unsigned long long ahead_stats[3];    // avances de l'esclave, retours arrière, cycles avancés
static void exact_report(void) {
  if (ahead_stats[0]) fprintf(stderr, "[ordo exact] avances de l'esclave : %llu, retours arrière %llu, %.1f cycles en moyenne\n",
                              ahead_stats[0], ahead_stats[1], (double)ahead_stats[2] / ahead_stats[0]);
  {
    int c;
    for (c = 0; c < 2; c++)
      if (exact_stats[c][0])
        fprintf(stderr, "[ordo exact] %s : %llu fenêtres, %.1f cycles par fenêtre, %llu accès au bus partagé, %.1f cycles entre deux\n",
                c ? "esclave" : "maître", exact_stats[c][0], (double)exact_stats[c][1] / exact_stats[c][0], g_bus_claims[c],
                g_bus_claims[c] ? (double)exact_stats[c][1] / g_bus_claims[c] : 0.0);
  }
}
/* Avance privée de l'esclave (docs/BUS_CYCLE_ETAPE_D.md, « Longueur des fenêtres »). Quand la
   fenêtre de l'esclave s'arrête parce qu'il a rejoint l'instant du maître, il continue tant que ses
   instructions restent privées (succès de cache, registres, registres internes en lecture) : il
   tourne par l'interpréteur rejouable, et la première instruction qui sortirait sur le bus est
   défaite (SH2AheadBlock). Ce qu'il a fait ne touche rien de partagé : le maître peut ensuite avancer
   jusqu'au nouvel instant de l'esclave. Seul le maître peut agir sur l'esclave pendant ce temps :
   capture d'entrée du FRT de l'esclave (0x21800000... ici 0x21000000 côté maître) et niveau
   d'interruption que la SCU lui présente. Si cela arrive, l'esclave revient à l'état copié au début
   de l'avance (aheadSnap) et l'effet est différé jusqu'à ce qu'il rejoigne l'instant où il est
   arrivé (ce que ferait la référence : ses instructions qui commencent avant ne le voient pas).
   Active par défaut en mode exact (identique à la référence à un cycle sur les huit jeux de
   tests/ordonnanceur) ; KRONOS_SCHED_AHEAD=0 pour l'éteindre. */
void SH2ItraceAhead(int keep);   // sh2int.c (KRONOS_ITRACE)
static int ahead_on = -1;
static SH2_struct *exact_running;            // SH-2 dont une fenêtre est en cours
static SH2_struct aheadSnap;                 // esclave au début de son avance
static u8 aheadValid;
static u8 pendCap; static u32 capLim;        // capture d'entrée différée
static u8 pendIrl, irlLevel, irlVec; static u32 irlLim;   // niveau d'interruption différé
/* Chaîne non interruptible : l'avance s'est arrêtée sur une instruction qui suit sans interruption
   possible la précédente (doNotInterrupt). La référence l'exécute dans la même tranche que celle
   qui commence la chaîne (sh2int.c, boucle tant que doNotInterrupt) : l'esclave compte pour
   l'instant du début de la chaîne (chainT) et la finit dès que le maître a passé cet instant. */
static u8 chainP; static u32 chainT;
static int aheadHook(SH2_struct *t, int what, u32 lim, u8 irl, u8 vec) {
  if (t != SSH2 || !aheadValid) return 0;
  if (exact_running && exact_running != t && what == 1) { const u32 us = exact_running->unitStart + (u32)exact_running->frameOff; lim = us; }   // niveau changé par une écriture : visible dès le début de cette instruction (référence : instruction atomique)
  /* l'esclave n'a rien exécuté qui commence après l'effet : il le verra à sa prochaine instruction,
     comme dans la référence ; pas de retour arrière (le maître a pu agir sur le bus jusqu'ici) */
  if ((s32)(sh2Now(t) - lim) <= 0) return 0;
  { static int at = -1; static u32 af;   // KRONOS_AHEAD_TRACE=image : retours arrière de l'avance (étude)
    if (at < 0) { const char *e = getenv("KRONOS_AHEAD_TRACE"); at = e != NULL; af = e ? (u32)atoi(e) : 0; }
    if (at && yabsys.frame_count == af)
      fprintf(stderr, "[avance] retour : %s lim %u, esclave %u -> %u, maître %u, scu %u, irl %u\n", what ? "irl" : "capture", lim, sh2Now(t), aheadSnap.cycles + (u32)aheadSnap.frameOff, sh2Now(MSH2), ScuNow(), irl); }
  *t = aheadSnap;          // retour arrière : l'esclave reprend au début de son avance
  chainP = 0;
  SH2ItraceAhead(0);
  aheadValid = 0;
  ahead_stats[1]++;
  if (what == 0) { pendCap = 1; capLim = lim; }
  else { pendIrl = 1; irlLevel = irl; irlVec = vec; irlLim = lim; }
  SH2ExactBreak();         // la fenêtre du maître s'arrête après cette instruction
  return 1;
}
static void aheadApply(void) {
  if (pendCap && (s32)(sh2Now(SSH2) - capLim) >= 0) {
    pendCap = 0; SH2InputCapture(SSH2);
    { static int at = -1; static u32 af;
      if (at < 0) { const char *e = getenv("KRONOS_AHEAD_TRACE"); at = e != NULL; af = e ? (u32)atoi(e) : 0; }
      if (at && yabsys.frame_count == af) fprintf(stderr, "[avance] capture appliquée à %u (prio %u, SR.I %u, TIER %02x)\n", sh2Now(SSH2), SSH2->intPriority, SSH2->regs.SR.part.I, SSH2->onchip.TIER); }
  }
  if (pendIrl && (s32)(sh2Now(SSH2) - irlLim) >= 0) {
    pendIrl = 0; SH2IntcSetIrlNow(SSH2, irlLevel, irlVec);
    { static int at = -1; static u32 af;
      if (at < 0) { const char *e = getenv("KRONOS_AHEAD_TRACE"); at = e != NULL; af = e ? (u32)atoi(e) : 0; }
      if (at && yabsys.frame_count == af) fprintf(stderr, "[avance] irl %u appliqué à %u (prio %u, SR.I %u)\n", irlLevel, sh2Now(SSH2), SSH2->intPriority, SSH2->regs.SR.part.I); }
  }
}
static void aheadWindow(SH2_struct *sh, u32 limit) {
  const u32 c0 = sh2Now(sh);
  aheadSnap = *sh;
  aheadValid = 1;
  ahead_stats[0]++;
  g_ahead_cpu = sh; g_ahead_stop = 0;
  while ((s32)(sh2Now(sh) - limit) < 0 && !g_ahead_stop) {
    u32 n = limit - sh2Now(sh);
    const u32 frt = sh->frtWake - (sh->cycles - sh->frtcycles);
    if ((s32)frt <= 0) n = 1; else if (n > frt) n = frt;
    g_exact_break = 0;
    SH2ExecAhead(sh, n);
    if (g_exact_break) break;
  }
  g_ahead_cpu = NULL; g_ahead_stop = 0; g_exact_break = 0;
  ahead_stats[2] += sh2Now(sh) - c0;
  if (sh2Now(sh) == c0) { aheadValid = 0; SH2ItraceAhead(1); }   // rien d'avancé
}
static void exactWindow(SH2_struct *sh, u32 limit) {
  while ((s32)(sh2Now(sh) - limit) < 0) {
    u32 n = limit - sh2Now(sh);
    const u32 frt = sh->frtWake - (sh->cycles - sh->frtcycles);
    if ((s32)frt <= 0) n = 1; else if (n > frt) n = frt;
    if ((!(sh->onchip.DMAOR & 0x6) && (((sh->onchip.CHCR0 & 0x3) == 0x01) || ((sh->onchip.CHCR1 & 0x3) == 0x01)))
        || (sh->wdt.isenable && !(sh->onchip.WTCSR & 0x80) && !(sh->onchip.RSTCSR & 0x80) && (sh->onchip.WTCSR & 0x20)))
      n = 1;
    g_exact_break = 0;
    exact_running = sh;
    { const u32 c0 = sh2Now(sh);
      { static int et = -1; static u32 ef, e0, e1;
        if (et < 0) { const char *e = getenv("KRONOS_ETRACE"); et = e && sscanf(e, "%u:%u:%u", &ef, &e0, &e1) == 3; }
        if (et && yabsys.frame_count == ef && c0 >= e0 && c0 <= e1)
          fprintf(stderr, "[exact]     SH2Exec(%s, %u) à %u, cycles %u, frameOff %d, PC %08x, bloqué %d, ExecSave %d\n", sh->isslave ? "esclave" : "maître", n, c0, sh->cycles, sh->frameOff, sh->regs.PC, sh->isBlocked, (sh->blockingMask & A_BUS_ACCESS) != 0); }
      SH2Exec(sh, n);
      exact_stats[sh->isslave][0]++; exact_stats[sh->isslave][1] += sh2Now(sh) - c0; }
    exact_running = NULL;
    if (g_exact_break) return;
  }
}
/* La SCU jusqu'à t : d'un coup, sauf DSP en marche, avancé cycle par cycle comme dans la référence
   (Burning Rangers scrute le PC du DSP, PPAF : l'avance par morceaux du DSP ne redonnait pas le même
   pas au cycle près, image 344). */
static void scuAdvanceTo(u32 t) {
  while ((s32)(t - ScuNow()) > 0) {
    if (ScuDsp->fEX | ScuDsp->fES | ScuDsp->fT0) ScuExec(1);
    else { ScuExec(t - ScuNow()); break; }
  }
}
static void sh2RunSpanExact(int nb_cycles) {
  const u32 end = ScuNow() + (u32)nb_cycles;
  /* avance privée : par défaut, KRONOS_SCHED_AHEAD=0 pour l'éteindre */
  if (ahead_on < 0) { const char *e = getenv("KRONOS_SCHED_AHEAD"); ahead_on = !(e && *e == '0'); if (ahead_on) SH2AheadHook = aheadHook; }
  { extern u8 g_ahead_nodata; static int nd = -1; if (nd < 0) { nd = getenv("KRONOS_AHEAD_NODATA") != NULL; g_ahead_nodata = (u8)nd; } }
  for (;;) {
    SH2_struct *sh = MSH2, *other = yabsys.IsSSH2Running ? SSH2 : NULL;
    u32 t, limit = end, h, sbound;
    int ahead_ok;
    if (other) {
      if (aheadValid && (s32)(sh2Now(MSH2) - sh2Now(SSH2)) >= 0) { aheadValid = 0; SH2ItraceAhead(1); }   // le maître a rattrapé : l'avance est acquise
      aheadApply();
    }
    t = sh2Now(MSH2);
    if (other) { const u32 ts = chainP ? chainT : sh2Now(SSH2); if ((s32)(ts - t) < 0) { sh = SSH2; other = MSH2; t = ts; } }
    if ((s32)(t - end) >= 0) break;
    scuAdvanceTo(t);
    if (sh == SSH2 && chainP) {   // fin de la chaîne non interruptible, comme dans la référence
      chainP = 0;
      exact_running = sh; g_exact_break = 0;
      SH2Exec(sh, 1);
      exact_running = NULL; g_exact_break = 0;
      continue;
    }
    /* l'autre SH-2 n'a encore rien fait à partir de son instant : celui-ci peut exécuter ce qui
       commence avant (à égalité, le maître passe d'abord) */
    sbound = limit;   // bornes hors de l'autre SH-2 (SCU, son, fin de tranche) : celles de l'avance
    if (other) { const u32 lo = (other == SSH2 && chainP ? chainT : sh2Now(other)) + (sh == MSH2 ? 1 : 0); if ((s32)(lo - limit) < 0) limit = lo; }
    h = ScuNextEvent();
    if ((s32)(h - limit) < 0) limit = h;
    if ((s32)(h - sbound) < 0) sbound = h;
    if (sh == SSH2 && pendCap && (s32)(capLim - limit) < 0) limit = capLim;   // effets différés : l'esclave s'arrête à leur instant
    if (sh == SSH2 && pendIrl && (s32)(irlLim - limit) < 0) limit = irlLim;
    if (g_scsp_exact) {
      /* son au cycle (son-68k) : rattrapé à l'instant de la fenêtre, et la fenêtre s'arrête à la
         prochaine interruption prévisible du SCSP vers la SCU (ScspExactNextEvent, en cycles depuis t) */
      const u32 ev = ScspExactNextEvent(t);
      ScspExactSyncTo(t);
      if (ev < 0x7FFFFFFFu && (s32)(t + ev - limit) < 0) limit = t + (ev ? ev : 1);
      if (ev < 0x7FFFFFFFu && (s32)(t + ev - sbound) < 0) sbound = t + (ev ? ev : 1);
    }
    { static int et = -1; static u32 ef, e0, e1;   // KRONOS_ETRACE=image:de:à : décisions du mode exact (étude)
      if (et < 0) { const char *e = getenv("KRONOS_ETRACE"); et = e && sscanf(e, "%u:%u:%u", &ef, &e0, &e1) == 3; }
      if (et && yabsys.frame_count == ef && t >= e0 && t <= e1)
        fprintf(stderr, "[exact] %s t=%u autre=%d limite=%u scu=%u évt-scu=%u son=%d dsp=%d%d%d/%02x éval=%d ist=%08x\n", sh->isslave ? "esclave" : "maître", t, other ? (int)sh2Now(other) : -1, limit, ScuNow(), h,
                g_scsp_exact ? (int)ScspExactNextEvent(t) : -1, ScuDsp->fEX, ScuDsp->fES, ScuDsp->fT0, ScuDsp->PC, ScuEvalPending(), ScuRegs->IST); }
    exactWindow(sh, limit);
    /* avance privée de l'esclave : sa fenêtre s'est arrêtée sur l'instant du maître, sans autre raison */
    ahead_ok = ahead_on && other && sh == SSH2 && !g_exact_break && !pendCap && !pendIrl
               && (s32)(sh2Now(sh) - limit) >= 0 && (s32)(sh2Now(sh) - sbound) < 0
               && limit == sh2Now(MSH2)
               && !(sh->intPriority > sh->regs.SR.part.I)
               && !(!(sh->onchip.DMAOR & 0x6) && (((sh->onchip.CHCR0 & 0x3) == 0x01) || ((sh->onchip.CHCR1 & 0x3) == 0x01)))
               && !(sh->wdt.isenable && !(sh->onchip.WTCSR & 0x80) && !(sh->onchip.RSTCSR & 0x80) && (sh->onchip.WTCSR & 0x20));
    if (ahead_ok) { aheadWindow(sh, sbound); if (sh->doNotInterrupt) { chainP = 1; chainT = g_ahead_chain; } }
    { static int et2 = -1; static u32 ef2, e02, e12;
      if (et2 < 0) { const char *e = getenv("KRONOS_ETRACE"); et2 = e && sscanf(e, "%u:%u:%u", &ef2, &e02, &e12) == 3; }
      if (et2 && yabsys.frame_count == ef2 && t >= e02 && t <= e12)
        fprintf(stderr, "[exact]   -> %s fin %u\n", sh->isslave ? "esclave" : "maître", sh2Now(sh)); }
  }
  if (aheadValid) SH2ItraceAhead(1);
  aheadValid = 0;
  chainP = 0;   // (toujours fini avant : chainT est avant la fin de la tranche)
  if (pendCap || pendIrl) aheadApply();   // l'esclave est arrivé à la fin de la tranche
  pendCap = pendIrl = 0;
  scuAdvanceTo(end);
  if (g_scsp_exact) ScspExactSyncTo(end);
  /* écart à la fin de la tranche, comme sh2ExecuteSync le laisse (temps de l'image suivante) */
  MSH2->cdiff = (int)(s32)(end - sh2Now(MSH2));
  if (yabsys.IsSSH2Running) SSH2->cdiff = (int)(s32)(end - sh2Now(SSH2));
}

static void sh2RunSpan(int nb_cycles) {
    if (sched_mode < 0) {
      const char *e = getenv("KRONOS_SCHED"); sched_mode = (e && !strcmp(e, "exact")) ? 1 : 0; g_exact_mode = (u8)(sched_mode == 1);
      sched_settings();
      /* accès des deux SH-2 dans l'ordre du temps (mode exact, référence à un cycle) : bus partagé
         (SH2BusClaim, sh2core.c) */
      g_bus_arb = (u8)(sched_mode == 1 || step_run == 1);
      if (g_bus_arb) SH2DynMemRefresh();   // le recompilateur ne lit plus la RAM haute en direct (memory.c)
      if (sched_mode == 1 && getenv("KRONOS_SCHED_STATS")) atexit(exact_report);
    }
    if (sched_mode == 1) { sh2RunSpanExact(nb_cycles); return; }
    /* Quantum d'entrelacement : par défaut, l'intervalle jusqu'au prochain événement de la
       ligne, 128 cycles au plus (décision de Francois, 4 décembre 2026 : le découpage fixe à 32 cycles
       coûtait 15 à 27 % du temps des SH-2 sans rien garantir). KRONOS_STEP=n : quantum fixe
       de n cycles (32 = l'ancien comportement), pour comparer. */
    if (step_run == 0) { const char *e = getenv("KRONOS_STEP"); step_run = e ? atoi(e) : SPAN_STEP_RUN; if (step_run < 1) step_run = SPAN_STEP_RUN; }
    /* Fenêtre de dialogue : après une écriture d'un SH-2 en RAM de travail par la zone sans
       cache (g_sh2_signal, memory.c), l'autre SH-2 peut attendre cette valeur ; pendant
       SIGNAL_WINDOW cycles le quantum descend à SIGNAL_STEP pour que la réponse arrive à peu
       près quand elle arriverait sur la machine (les deux processeurs y tournent ensemble).
       Hors de ces fenêtres, le quantum reste celui d'au-dessus. KRONOS_SIGNAL=0 : sans. */
    if (signal_on < 0) { const char *e = getenv("KRONOS_SIGNAL"); signal_on = !(e && *e == '0'); }
    while (nb_cycles > 0) {
      int step = step_run;
      if (signal_on && yabsys.IsSSH2Running) {
        if (g_sh2_signal) { g_sh2_signal = 0; signal_left = SIGNAL_WINDOW; }
        if (signal_left > 0 && step > SIGNAL_STEP) step = SIGNAL_STEP;
      }
      if (g_scsp_exact) {
        /* prochaine interruption prévisible du son vers la SCU (minuteries) : la tranche
           s'arrête à sa date */
        const u32 ev = ScspExactNextEvent(sh2Now(MSH2));   // temps de l'image, comme le mode exact
        if ((u32)step > ev) step = (int)ev;
      }
      int cycles_to_run = (nb_cycles >= step)?step:nb_cycles;
      if (signal_left > 0) signal_left -= cycles_to_run;
      nb_cycles -= cycles_to_run;
      if (sched_on) {
        int w = 0;
        sched_slice(MSH2, cycles_to_run);
        if (yabsys.IsSSH2Running) sched_slice(SSH2, cycles_to_run);
        if ((ScuRegs->dma0.TransferNumber > 0) || (ScuRegs->dma1.TransferNumber > 0) || (ScuRegs->dma2.TransferNumber > 0)) { sched_scu_dma++; w = 1; }
        if (ScuDsp->ProgControlPort.part.EX) { sched_scu_dsp++; w = 1; }
        if (ScuRegs->T1MD & 0x1) { sched_scu_t1++; w = 1; }
        if (!w) sched_scu_idle++;
      } else {
      sh2ExecuteSync(MSH2, cycles_to_run);
      tm_slices++;
      if (yabsys.IsSSH2Running) {
        sh2ExecuteSync(SSH2, cycles_to_run);
        tm_slices_ssh2++;
      }
      }
      PROFILE_START("SCU");
      ScuExec(cycles_to_run);
      PROFILE_STOP("SCU");
      /* Son (mode exact) : rattrapé jusqu'à la fin de la tranche, pour que ses interruptions
         vers la SCU partent au plus tard ici (les accès des SH-2 le rattrapent eux-mêmes). */
      if (g_scsp_exact) ScspExactSyncTo(sh2Now(MSH2));
    }

}

int YabauseEmulate(void) {
   int ret = 0;
   yabsys.frame_count++;

   unsigned int m68kcycles;       // Integral M68k cycles per call
   unsigned int m68kcenticycles;  // 1/100 M68k cycles per call

   int frames = 0;

   if (yabsys.IsPal)
   {
     frames = 50;
   }
   else
   {
     frames = 60;
   }

   DoMovie();

   SH2TimersFrameEnd(MSH2);
   SH2TimersFrameEnd(SSH2);
   MSH2->cycles = 0;
   MSH2->divcycles = 0;
   MSH2->frtcycles = 0;
   // MSH2->depth = 0;
   // SSH2->depth = 0;
   SSH2->cycles = 0;
   SSH2->divcycles = 0;
   SSH2->frtcycles = 0;
   /* temps de l'image d'un SH-2 = cycles + frameOff : un processeur qui a dépassé la fin de l'image
      précédente (cdiff < 0) y est déjà de -cdiff cycles (moteur de DMA daté, scu.c) */
   MSH2->frameOff = -MSH2->cdiff;
   SSH2->frameOff = -SSH2->cdiff;
   SH2BusFrameStart(ScuNow());   // bus partagé : avant ScuFrameStart, qui remet le temps de la SCU à zéro
   ScuFrameStart();
//   SH2OnFrame(MSH2);
//   SH2OnFrame(SSH2);
   u64 cpu_emutime = 0;

   if (sched_on < 0) { sched_on = getenv("KRONOS_SCHED_STATS") != NULL; if (sched_on) atexit(sched_report);
     { extern u32 g_watch_addr; if (getenv("KRONOS_WATCH")) g_watch_addr = (u32)strtoul(getenv("KRONOS_WATCH"), NULL, 16) & 0x1FFFFFFC; } }
   sched_frames++;
   TRACE_EMULATOR("YabauseEmulate");
   yabsys.LineCount = 0;
   yabsys.DecilineCount = 0;

   const u64 scsp_frame_cycles = (u64)(44100 * 256) / frames;
   const u64 scsp_slices = (u64)yabsys.MaxLineCount * DECILINE_STEP;
   u64 scsp_slice = 0, scsp_done = 0;
   ScspAddCycles(scsp_frame_cycles);
   if (g_scsp_exact) {
     /* durée de l'image des SH-2 : somme de la table des décilignes sur toutes les lignes */
     u64 sh2_frame = 0;
     int d;
     for (d = 0; d < DECILINE_STEP; d++) sh2_frame += cycles[d][0][clockCol()];
     ScspExactFrameBegin(sh2_frame * (u64)yabsys.MaxLineCount);
   }
   SyncCPUtoSCSP();

   if (tm_on < 0) { const char *e = getenv("KRONOS_TIMING"); tm_on = e ? (atoi(e) > 1 ? 2 : 1) : 0; }
   unsigned long long tm_t = tm_on ? tm_now() : 0;
   unsigned long long tm_c = tm_on ? tm_cpu_now() : 0;
   const unsigned long long tm_t0 = tm_t, tm_c0 = tm_c;
#define TM_MARK(k) do { if (tm_on) { unsigned long long n_ = tm_now(); tm_ns[k] += n_ - tm_t; tm_t = n_; \
     if (tm_on > 1) { n_ = tm_cpu_now(); tm_cpu_ns[k] += n_ - tm_c; tm_c = n_; } } } while (0)
   while (yabsys.LineCount < yabsys.MaxLineCount)
   {
      PROFILE_START("Total Emulation");
      VIDCore->setupFrame();
#ifdef YAB_STATICS
		 u64 current_cpu_clock = YabauseGetTicks();
#endif

#ifdef YAB_STATICS
		 cpu_emutime += (YabauseGetTicks() - current_cpu_clock) * 1000000 / yabsys.tickfreq;
#endif
    if (yabsys.DecilineCount == 0) Vdp2BusLineStart(ScuNow(), yabsys.LineCount);   // attentes de la VRAM du VDP2 (vdp2.c)
    if (yabsys.DecilineCount == HBLANKOUT_STEP)
    {
      PROFILE_START("hblankout");
      Vdp1StartVisibleLine();
      Vdp2StartVisibleLine();
      PROFILE_STOP("hblankout");
    }
    if(yabsys.DecilineCount == HBLANKIN_IT_STEP) //Hblankin
    {
      // HBlankIN
      PROFILE_START("hblankin");
      Vdp2HBlankIN_It();
      PROFILE_STOP("hblankin");
    }
    if(yabsys.DecilineCount == HBLANKIN_STEP) //Hblankin
    {
      // HBlankIN
      PROFILE_START("hblankin");
      Vdp1HBlankIN();
      Vdp2HBlankIN();
      PROFILE_STOP("hblankin");
    }
    /* VBLANK-IN : début de la ligne VBL du VDP2 (224, 240 ou 256), c'est-à-dire déciligne VLINE_STEP de
       la ligne de Kronos VBlankLineCount - 1, juste après la copie des registres de la dernière rangée
       (VDP2.sv : VBLANK et VINT montent au passage de VCT à VBL_START ; Mednafen : Out_VB à la ligne
       0E0H, F0H ou 100H). Avant : une ligne plus tard. */
    if ((yabsys.DecilineCount == VBLANKIN_IT_STEP) && (yabsys.LineCount == yabsys.VBlankLineCount - 1))
    {

      PROFILE_START("vblankin");
      // VBlankIN
      SmpcINTBACKEnd();
      Vdp2VBlankIN_It();
      Vdp1VBlankIN_It();
      PROFILE_STOP("vblankin");
    }
    if ((yabsys.DecilineCount == VBLANKIN_STEP) && (yabsys.LineCount == yabsys.VBlankLineCount - 1))
    {
      PROFILE_START("vblankin_out");
      Vdp2VBlankIN();
      Vdp1VBlankIN();
      /* intervalle de la carte MPEG, un par VSYNC (PROVISOIRE : moment non mesuré) ; après la fin
         d'image du VDP2 : l'image choisie ici sera celle de l'image suivante */
      MpegCarteIntervalle();
      PROFILE_STOP("vblankin_out");
      CheatDoPatches(MSH2);
    }

    /* VBLANK-OUT (interruption de la SCU, fin de VB vers le VDP1) : début de la dernière ligne de
       l'image (VDP2.sv : VINT retombe à VCT = 1FFH, ligne 262 en NTSC ; Mednafen : Out_VB retombe à
       la ligne total - 1). Le drapeau VBLANK de TVSTAT ne retombe qu'au début de la ligne 0
       (Vdp2VBlankEnd ; VDP2.sv : VBLANK jusqu'à la fin de LAST_LINE ; Mednafen : InternalVB jusqu'à
       la phase active). Le manuel (SCU, 2.2, figure 2.11) dit seulement que VBLANK-OUT annonce le
       début de l'affichage, un peu avant. Avant : deux lignes plus tôt (MaxLineCount - 2), drapeau
       compris. */
    if ((yabsys.DecilineCount == VLINE_STEP) && (yabsys.LineCount == 0)) Vdp2VBlankEnd();
    if ((yabsys.DecilineCount == VDP1_FRAME_CHANGE_STEP) && (yabsys.LineCount == 0)) Vdp1FrameChange();
    if ((yabsys.DecilineCount == VBLANKOUT_IT_STEP) && (yabsys.LineCount == (yabsys.MaxLineCount-1))) {
      // VBlankOUT
      PROFILE_START("VDP2");
      Vdp2VBlankOUT_It();
      PROFILE_STOP("VDP2");
    }

    if ((yabsys.DecilineCount == VBLANKOUT_STEP) && (yabsys.LineCount == (yabsys.MaxLineCount-1))) {
      // VBlankOUT
      PROFILE_START("VDP2");
      Vdp2VBlankOUT();
      Vdp1VBlankOUT();
      PROFILE_STOP("VDP2");
    }

    TM_MARK(0);
    THREAD_LOG("Unlock MSH2\n");

    g_master_cycles += cycles[yabsys.DecilineCount][0][clockCol()];
    sh2RunSpan(cycles[yabsys.DecilineCount][0][clockCol()]);

    TM_MARK(1);
    if (g_scsp_horizon) {
      /* fin de ligne : rendez-vous avec le fil son, qui émule cette ligne pendant que les
         SH-2 font la suivante */
      if (yabsys.DecilineCount == DECILINE_STEP - 1) {
        scsp_slice += DECILINE_STEP;
        const u64 target = scsp_frame_cycles * scsp_slice / scsp_slices;
        const int last = (yabsys.LineCount + 1 >= yabsys.MaxLineCount);
        ScspHorizonLine(target - scsp_done, last);
        scsp_done = target;
      }
    } else if (g_scsp_exact) {
      /* rien : le son est rattrapé par les tranches et les accès */
    } else if (g_scsp_sync) {
      /* 68000 et SCSP : leur part de l'image, au prorata des tranches écoulées */
      const u64 target = scsp_frame_cycles * (++scsp_slice) / scsp_slices;
      if (target > scsp_done) scsp_done += ScspSyncRun(target - scsp_done);
    }

    TM_MARK(2);
    PROFILE_START("SMPC");
    SmpcExec(cycles[yabsys.DecilineCount][1][clockCol()]);
    PROFILE_STOP("SMPC");
    PROFILE_START("CDB");
    Cs2Exec(cycles[yabsys.DecilineCount][1][clockCol()]);
    PROFILE_STOP("CDB");
    // }
      // printf("Deciline %d line %d\n", yabsys.DecilineCount, yabsys.LineCount);
      TM_MARK(3);
      yabsys.DecilineCount  = (yabsys.DecilineCount+1)%DECILINE_STEP;
      if (yabsys.DecilineCount == 0) {
        yabsys.LineCount++;
      }
      PROFILE_STOP("Total Emulation");
   }

   if (g_scsp_exact) ScspExactFrameEnd();
   else if (g_scsp_sync && !g_scsp_horizon) ScspSyncRun((u64)-1);  /* fin de l'image du SCSP */
   TM_MARK(2);
   if (tm_on) { tm_loop_ns += tm_now() - tm_t0; tm_loop_cpu_ns += tm_cpu_now() - tm_c0; tm_frames++; }
   syncVideoMode();
   FPSDisplay();

#ifdef YAB_STATICS
   YuiMsg("CPUTIME = %" PRId64 " @ %d \n", cpu_emutime, yabsys.frame_count );
#if 1
   if (yabsys.frame_count >= 4000 ) {
     static FILE * pfm = NULL;
     if (pfm == NULL) {
#ifdef ANDROID
       pfm = fopen("/mnt/sdcard/cpu.txt", "w");
#else
       pfm = fopen("cpu.txt", "w");
#endif
     }
     if (pfm) {
       fprintf(pfm, "%d\t%" PRId64 "\n", yabsys.frame_count, cpu_emutime);
       fflush(pfm);
     }
     if( yabsys.frame_count >= 6100) {
       fclose(pfm);
       exit(0);
     }
   }
#endif
#endif

   sh2_trace_frame();
   return ret;
}


void SyncCPUtoSCSP() {
  if (g_scsp_sync) return;
  //LOG("[SH2] WAIT SCSP");
    YabSemWait(g_scsp_ready);
    // YabThreadWake(YAB_THREAD_SCSP);
    YabSemPost(g_cpu_ready);
  //LOG("[SH2] START SCSP");
}

//////////////////////////////////////////////////////////////////////////////

void YabauseStartSlave(void) {
   if (yabsys.IsSSH2Running == 1) return;
   if (yabsys.emulatebios)
   {
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFE0, 0xA55A03F1); // BCR1
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFE4, 0xA55A00FC); // BCR2
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFE8, 0xA55A5555); // WCR
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFEC, 0xA55A0070); // MCR

      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFEE0, 0x0000); // ICR
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFEE2, 0x0000); // IPRA
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFE60, 0x0F00); // VCRWDT
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFE62, 0x6061); // VCRA
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFE64, 0x6263); // VCRB
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFE66, 0x6465); // VCRC
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFE68, 0x6600); // VCRD
      SH2MappedMemoryWriteWord(SSH2, 0xFFFFFEE4, 0x6869); // VCRWDT
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFA8, 0x0000006C); // VCRDMA1
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFFA0, 0x0000006D); // VCRDMA0
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFF0C, 0x0000006E); // VCRDIV
      SH2MappedMemoryWriteLong(SSH2, 0xFFFFFE10, 0x00000081); // TIER

      SH2GetRegisters(SSH2, &SSH2->regs);
      SSH2->regs.R[15] = Cs2GetSlaveStackAdress();
      SSH2->regs.VBR = 0x06000400;
      SSH2->regs.PC = SH2MappedMemoryReadLong(SSH2, 0x06000250);
      if (SH2MappedMemoryReadLong(SSH2, 0x060002AC) != 0)
         SSH2->regs.R[15] = SH2MappedMemoryReadLong(SSH2, 0x060002AC);

      SSH2->regs.SR.part.I = 0;
      SH2SetRegisters(SSH2, &SSH2->regs);
   }
   else {
     SH2PowerOn(SSH2);
     SH2GetRegisters(SSH2, &SSH2->regs);
     SSH2->regs.PC = 0x20000200;
     SH2SetRegisters(SSH2, &SSH2->regs);

   }

   /* l'esclave démarre maintenant : son temps de l'image (cycles + frameOff) part de celui de la
      SCU, et il est dû dès la tranche suivante (avant : il gardait le retard accumulé à l'arrêt
      jusqu'à la fin de l'image, ce qui faussait les instants vus par le moteur de DMA) */
   SSH2->cdiff = 0;
   SSH2->frameOff = (s32)(ScuNow() - SSH2->cycles);
   yabsys.IsSSH2Running = 1;
}

//////////////////////////////////////////////////////////////////////////////

void YabauseStopSlave(void) {
   if (yabsys.IsSSH2Running == 0) return;
   SH2Reset(SSH2);
   yabsys.IsSSH2Running = 0;
}

//////////////////////////////////////////////////////////////////////////////

u64 YabauseGetTicks(void) {
#ifdef WIN32
    LARGE_INTEGER ticks;
    if (!QueryPerformanceCounter(&ticks))
    {
        YuiMsg("GetCounter failed!\n");
    }
    return ticks.QuadPart;
#elif defined(_arch_dreamcast)
   return (u64) timer_ms_gettime64();
#elif defined(GEKKO)
   return gettime();
#elif defined(PSP)
   return sceKernelGetSystemTimeWide();
#elif defined(ANDROID)
	struct timespec clock_time;
	clock_gettime(CLOCK_REALTIME , &clock_time);
	return (u64)clock_time.tv_sec * 1000000 + clock_time.tv_nsec/1000;
#elif defined(HAVE_GETTIMEOFDAY)
   struct timeval tv;
   gettimeofday(&tv, NULL);
   return (u64)tv.tv_sec * 1000000 + tv.tv_usec;
#elif defined(HAVE_LIBSDL)
   return (u64)SDL_GetTicks();
#endif
}

//////////////////////////////////////////////////////////////////////////////

void YabauseSetVideoFormat(int type) {
   if (Vdp2Regs == NULL) return;
   yabsys.IsPal = (type == VIDEOFORMATTYPE_PAL);
   yabsys.MaxLineCount = type ? 313 : 263;
#ifdef WIN32
   QueryPerformanceFrequency((LARGE_INTEGER *)&yabsys.tickfreq);
#elif defined(_arch_dreamcast)
   yabsys.tickfreq = 1000;
#elif defined(GEKKO)
   yabsys.tickfreq = secs_to_ticks(1);
#elif defined(PSP)
   yabsys.tickfreq = 1000000;
#elif defined(ANDROID)
   yabsys.tickfreq = 1000000;
#elif defined(HAVE_GETTIMEOFDAY)
   yabsys.tickfreq = 1000000;
#elif defined(HAVE_LIBSDL)
   yabsys.tickfreq = 1000;
#endif
   yabsys.OneFrameTime =
      type ? (yabsys.tickfreq / 50) : (yabsys.tickfreq * 1001 / 60000);
   Vdp2Regs->TVSTAT = (Vdp2Regs->TVSTAT & ~0x1) | (type & 0x1);
   ScspChangeVideoFormat(type);
   YabauseChangeTiming(yabsys.CurSH2FreqType);
}

//////////////////////////////////////////////////////////////////////////////

void YabauseSetSkipframe(int skipframe) {
   yabsys.skipframe = skipframe;
}

//////////////////////////////////////////////////////////////////////////////

void YabauseSpeedySetup(void)
{
   u32 data;
   int i;

   if (yabsys.emulatebios)
      BiosInit(MSH2);
   else
   {
      // Setup the vector table area, etc.(all bioses have it at 0x00000600-0x00000810)
      for (i = 0; i < 0x210; i+=4)
      {
         data = SH2MappedMemoryReadLong(MSH2, 0x00000600+i);
         SH2MappedMemoryWriteLong(MSH2, 0x06000000+i, data);
      }

      // Setup the bios function pointers, etc.(all bioses have it at 0x00000820-0x00001100)
      for (i = 0; i < 0x8E0; i+=4)
      {
         data = SH2MappedMemoryReadLong(MSH2, 0x00000820+i);
         SH2MappedMemoryWriteLong(MSH2, 0x06000220+i, data);
      }

      // I'm not sure this is really needed
      for (i = 0; i < 0x700; i+=4)
      {
         data = SH2MappedMemoryReadLong(MSH2, 0x00001100+i);
         SH2MappedMemoryWriteLong(MSH2, 0x06001100+i, data);
      }

      // Fix some spots in 0x06000210-0x0600032C area
      SH2MappedMemoryWriteLong(MSH2, 0x06000234, 0x000002AC);
      SH2MappedMemoryWriteLong(MSH2, 0x06000238, 0x000002BC);
      SH2MappedMemoryWriteLong(MSH2, 0x0600023C, 0x00000350);
      SH2MappedMemoryWriteLong(MSH2, 0x06000240, 0x32524459);
      SH2MappedMemoryWriteLong(MSH2, 0x0600024C, 0x00000000);
      SH2MappedMemoryWriteLong(MSH2, 0x06000268, SH2MappedMemoryReadLong(MSH2, 0x00001344));
      SH2MappedMemoryWriteLong(MSH2, 0x0600026C, SH2MappedMemoryReadLong(MSH2, 0x00001348));
      SH2MappedMemoryWriteLong(MSH2, 0x0600029C, SH2MappedMemoryReadLong(MSH2, 0x00001354));
      SH2MappedMemoryWriteLong(MSH2, 0x060002C4, SH2MappedMemoryReadLong(MSH2, 0x00001104));
      SH2MappedMemoryWriteLong(MSH2, 0x060002C8, SH2MappedMemoryReadLong(MSH2, 0x00001108));
      SH2MappedMemoryWriteLong(MSH2, 0x060002CC, SH2MappedMemoryReadLong(MSH2, 0x0000110C));
      SH2MappedMemoryWriteLong(MSH2, 0x060002D0, SH2MappedMemoryReadLong(MSH2, 0x00001110));
      SH2MappedMemoryWriteLong(MSH2, 0x060002D4, SH2MappedMemoryReadLong(MSH2, 0x00001114));
      SH2MappedMemoryWriteLong(MSH2, 0x060002D8, SH2MappedMemoryReadLong(MSH2, 0x00001118));
      SH2MappedMemoryWriteLong(MSH2, 0x060002DC, SH2MappedMemoryReadLong(MSH2, 0x0000111C));
      SH2MappedMemoryWriteLong(MSH2, 0x06000328, 0x000004C8);
      SH2MappedMemoryWriteLong(MSH2, 0x0600032C, 0x00001800);

      // Fix SCU interrupts
      for (i = 0; i < 0x80; i+=4)
         SH2MappedMemoryWriteLong(MSH2, 0x06000A00+i, 0x0600083C);
   }

   // Set the cpu's, etc. to sane states

   // Set CD block to a sane state
   Cs2Area->reg.HIRQ = 0xFC1;
   Cs2Area->isdiskchanged = 0;
   Cs2Area->reg.CR1 = (Cs2Area->status << 8) | ((Cs2Area->options & 0xF) << 4) | (Cs2Area->repcnt & 0xF);
   Cs2Area->reg.CR2 = (Cs2Area->ctrladdr << 8) | Cs2Area->track;
   Cs2Area->reg.CR3 = (Cs2Area->index << 8) | ((Cs2Area->FAD >> 16) & 0xFF);
   Cs2Area->reg.CR4 = (u16) Cs2Area->FAD;
   Cs2Area->satauth = 4;

   // Set Master SH2 registers accordingly
   SH2GetRegisters(MSH2, &MSH2->regs);
   for (i = 0; i < 15; i++)
      MSH2->regs.R[i] = 0x00000000;
   MSH2->regs.R[15] = 0x06002000;
   MSH2->regs.SR.all = 0x00000000;
   MSH2->regs.GBR = 0x00000000;
   MSH2->regs.VBR = 0x06000000;
   MSH2->regs.MACH = 0x00000000;
   MSH2->regs.MACL = 0x00000000;
   MSH2->regs.PR = 0x00000000;
   SH2SetRegisters(MSH2, &MSH2->regs);

   // Set SCU registers to sane states
   ScuRegs->D1AD = ScuRegs->D2AD = 0;
   ScuRegs->D0EN = 0x101;
   ScuRegs->IST = 0x2006;
   ScuRegs->AIACK = 0x1;
   ScuRegs->ASR0 = ScuRegs->ASR1 = 0x1FF01FF0;
   ScuRegs->AREF = 0x1F;
   ScuRegs->RSEL = 0x1;

   // Set SMPC registers to sane states
   SmpcRegs->COMREG = 0x10;
   SmpcInternalVars->resd = 0;

   // Set VDP1 registers to sane states
   Vdp1Regs->EDSR = 3;
   Vdp1Regs->localX = 160;
   Vdp1Regs->localY = 112;
   Vdp1Regs->systemclipX2 = 319;
   Vdp1Regs->systemclipY2 = 223;

   // Set VDP2 registers to sane states
   memset(Vdp2Regs, 0, sizeof(Vdp2));
   Vdp2Regs->TVMD = 0x8000;
   Vdp2Regs->TVSTAT = 0x020A;
   Vdp2Regs->CYCA0L = 0x0F44;
   Vdp2Regs->CYCA0U = 0xFFFF;
   Vdp2Regs->CYCA1L = 0xFFFF;
   Vdp2Regs->CYCA1U = 0xFFFF;
   Vdp2Regs->CYCB0L = 0xFFFF;
   Vdp2Regs->CYCB0U = 0xFFFF;
   Vdp2Regs->CYCB1L = 0xFFFF;
   Vdp2Regs->CYCB1U = 0xFFFF;
   Vdp2Regs->BGON = 0x0001;
   Vdp2Regs->PNCN0 = 0x8000;
   Vdp2Regs->MPABN0 = 0x0303;
   Vdp2Regs->MPCDN0 = 0x0303;
   Vdp2Regs->ZMXN0.all = 0x00010000;
   Vdp2Regs->ZMYN0.all = 0x00010000;
   Vdp2Regs->ZMXN1.all = 0x00010000;
   Vdp2Regs->ZMYN1.all = 0x00010000;
   Vdp2Regs->BKTAL = 0x4000;
   Vdp2Regs->SPCTL = 0x0020;
   Vdp2Regs->PRINA = 0x0007;
   Vdp2Regs->CLOFEN = 0x0001;
   Vdp2Regs->COAR = 0x0200;
   Vdp2Regs->COAG = 0x0200;
   Vdp2Regs->COAB = 0x0200;
}

//////////////////////////////////////////////////////////////////////////////

int YabauseQuickLoadGame(void)
{
   partition_struct * lgpartition;
   u8 *buffer;
   u32 addr;
   u32 size;
   u32 blocks;
   unsigned int i, i2;
   dirrec_struct dirrec;

   Cs2Area->outconcddev = Cs2Area->filter + 0;
   Cs2Area->outconcddevnum = 0;
   Cs2Area->cdi->ReadTOC(Cs2Area->TOC);

   // read in lba 0/FAD 150
   if ((lgpartition = Cs2ReadUnFilteredSector(150)) == NULL)
      return -1;

   // Make sure we're dealing with a saturn game
   buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

   YabauseSpeedySetup();

   if (memcmp(buffer, "SEGA SEGASATURN", 15) == 0)
   {
      // figure out how many more sectors we need to read
      size = (buffer[0xE0] << 24) |
             (buffer[0xE1] << 16) |
             (buffer[0xE2] << 8) |
              buffer[0xE3];
      blocks = size >> 11;
      if ((size % 2048) != 0)
         blocks++;

      // Lastbronx for 0x8000
      size = 16 * 2048;
      blocks = 16;

      // Figure out where to load the first program
      addr = (buffer[0xF0] << 24) |
             (buffer[0xF1] << 16) |
             (buffer[0xF2] << 8) |
              buffer[0xF3];

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Copy over ip to 0x06002000
      for (i = 0; i < blocks; i++)
      {
         if ((lgpartition = Cs2ReadUnFilteredSector(150+i)) == NULL)
            return -1;

         buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

         if (size >= 2048)
         {
            for (i2 = 0; i2 < 2048; i2++)
               SH2MappedMemoryWriteByte(MSH2, 0x06002000 + (i * 0x800) + i2, buffer[i2]);
         }
         else
         {
            for (i2 = 0; i2 < size; i2++)
               SH2MappedMemoryWriteByte(MSH2, 0x06002000 + (i * 0x800) + i2, buffer[i2]);
         }

         size -= 2048;

         // Free Block
         lgpartition->size = 0;
         Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
         lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
         lgpartition->numblocks = 0;
      }

      SH2WriteNotify(NULL, 0x6002000, blocks<<11);

      // Ok, now that we've loaded the ip, now it's time to load the
      // First Program

      // Figure out where the first program is located
      if ((lgpartition = Cs2ReadUnFilteredSector(166)) == NULL)
         return -1;

      // Figure out root directory's location

      // Retrieve directory record's lba
      Cs2CopyDirRecord(lgpartition->block[lgpartition->numblocks - 1]->data + 0x9C, &dirrec);

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Now then, fetch the root directory's records
      if ((lgpartition = Cs2ReadUnFilteredSector(dirrec.lba+150)) == NULL)
         return -1;

      buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

      // Skip the first two records, read in the last one
      for (i = 0; i < 3; i++)
      {
         Cs2CopyDirRecord(buffer, &dirrec);
         buffer += dirrec.recordsize;
      }

      size = dirrec.size;
      blocks = size >> 11;
      if ((dirrec.size % 2048) != 0)
         blocks++;

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Copy over First Program to addr
      for (i = 0; i < blocks; i++)
      {
         if ((lgpartition = Cs2ReadUnFilteredSector(150+dirrec.lba+i)) == NULL)
            return -1;

         buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

         if (size >= 2048)
         {
            for (i2 = 0; i2 < 2048; i2++)
               SH2MappedMemoryWriteByte(MSH2, addr + (i * 0x800) + i2, buffer[i2]);
         }
         else
         {
            for (i2 = 0; i2 < size; i2++)
               SH2MappedMemoryWriteByte(MSH2, addr + (i * 0x800) + i2, buffer[i2]);
         }

         size -= 2048;

         // Free Block
         lgpartition->size = 0;
         Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
         lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
         lgpartition->numblocks = 0;
      }

      SH2WriteNotify(NULL, addr, blocks<<11);

      // Now setup SH2 registers to start executing at ip code
      SH2GetRegisters(MSH2, &MSH2->regs);
      MSH2->onchip.VCRC = 0x64 << 8;
      MSH2->onchip.VCRWDT = 0x6869;
      MSH2->onchip.IPRB = 0x0F00;
      MSH2->regs.PC = Cs2GetMasterExecutionAdress();
      MSH2->regs.R[15] = Cs2GetMasterStackAdress();
      SH2SetRegisters(MSH2, &MSH2->regs);
      //OnchipWriteByte(0x92, 0X1); //Enable cache support

      Cs2InitializeCDSystem();
      Cs2Area->reg.CR1 = 0x48fc;
      Cs2Area->reg.CR2 = 0x0;
      Cs2Area->reg.CR3 = 0x0;
      Cs2Area->reg.CR4 = 0x0;
      Cs2ResetSelector();
      Cs2GetToc();

      // LANGRISSER Dramatic Edition #531
      // This game uses Color ram data written by BIOS
      // So it need to write them before start game on no bios mode.
      Vdp2WriteWord(MSH2, NULL, 0x0E,0); // set color mode to 0
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x0, 0x8000);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x2, 0x9908);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x4, 0xCA94);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x6, 0xF39C);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x8, 0xFBDE);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0xA, 0xFB16);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0xC, 0x9084);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0xE, 0xF20C);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x10, 0xF106);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x12, 0xF18A);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x14, 0xB9CE);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x16, 0xA14A);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x18, 0xE318);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x1A, 0xEB5A);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x1C, 0xF39C);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0x1E, 0xFBDE);
      Vdp2ColorRamWriteWord(MSH2, Vdp2ColorRam, 0xFF, 0x0000);

      //Workaround for Radiant silergun boot in Emulated bios
      for (int i = 0; i < 0x80000; i += 0x20) {
        Vdp1RamWriteWord(NULL, Vdp1Ram, i, 0x8000);
      }

   }
   else
   {
      // Ok, we're not. Time to bail!

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      return -1;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

void EnableAutoFrameSkip(void)
{
   autoframeskipenab = 1;
   nextFrameTime = 0;
   YabauseSetVideoFormat((yabsys.IsPal==1)?VIDEOFORMATTYPE_PAL:VIDEOFORMATTYPE_NTSC);
}

int isAutoFrameSkip(void)
{
   return autoframeskipenab;
}


//////////////////////////////////////////////////////////////////////////////

void DisableAutoFrameSkip(void)
{
   autoframeskipenab = 0;
   nextFrameTime = 0;
   YabauseSetVideoFormat((yabsys.IsPal==1)?VIDEOFORMATTYPE_PAL:VIDEOFORMATTYPE_NTSC);
}

//////////////////////////////////////////////////////////////////////////////
