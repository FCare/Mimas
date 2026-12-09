/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2006 Theo Berkau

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

/*! \file smpc.c
    \brief SMPC emulation functions.
*/

#include <stdlib.h>
#include <time.h>
#include "savestate.h"
#include "smpc.h"
#include "cs2.h"
#include "debug.h"
#include "peripheral.h"
#include "scsp.h"
#include "scu.h"
#include "sh2core.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yabause.h"
#include "movie.h"
#include "eeprom.h"

#ifdef _arch_dreamcast
# include "dreamcast/localtime.h"
#endif
#ifdef PSP
# include "psp/localtime.h"
#endif

extern YabSem * g_cpu_ready;

Smpc * SmpcRegs;
SmpcInternal * SmpcInternalVars;

static u8 * SmpcRegsT;
static int intback_wait_for_vblankout = 0;   /* 1 : collecte au V-BLANK-OUT ; 2 : collecte optimisée, à la ligne intback_ligne_opt ;
                                                3 : V-BLANK-OUT, puis comme 2 */
/* Optimisation du temps de collecte (IREG1 bit 1 = 0, ST-169 « Peripheral Data Collection Time Optimization ») :
   après une collecte optimisée menée à son terme, la suivante commence le plus tard possible avant V-BLANK-IN.
   SMPC du cœur MiSTer simulé avec son programme (tests/materiel/modele/smpc_mister/jeu.sh) : INTBACK à la ligne 0,
   suite aussitôt l'interruption d'état reçue (ligne 4) ; interruption des manettes à la ligne 10 la première
   fois, puis aux lignes 205 à 207 (V-BLANK-IN à 224) ; sans optimisation, toujours à la ligne 10. Mednafen pareil
   (smpc.cpp : début à V-BLANK-IN moins la durée de collecte et 5000 cycles du SMPC, 1,25 ms). Jissen Mahjong
   lance l'INTBACK juste après V-BLANK-OUT et ne lit les manettes que si elles arrivent après l'interruption d'état. */
static int intback_opt_pret = 0;     /* dernière collecte menée à son terme avec optimisation */
static int intback_ligne_opt = 0;    /* ligne de début de la collecte optimisée en attente */
#define INTBACK_OPT_AVANCE 19       /* lignes avant V-BLANK-IN : début de collecte (interruption 18 lignes avant, MiSTer) */
static u16 m_pmode = 0;
static u8 m_pdr2_readback = 0;
static u8 m_pdr1_readback = 0;
static u8 bustmp = 0;
static const char *smpcfilename = NULL;

// #define SMPCLOG printf
/* KRONOS_SMPC_LOG=1 : commandes, écritures des registres et déroulement des INTBACK sur la sortie d'erreur
   (image, ligne). KRONOS_SMPC_LOG=2 : aussi les lectures (SMPCLOG_LECT). */
#include <stdarg.h>
#include <stdio.h>
static int smpc_log_actif = -1;
static void smpc_log(const char *f, ...) {
   va_list ap;
   if (smpc_log_actif < 0) { const char *e = getenv("KRONOS_SMPC_LOG"); smpc_log_actif = e ? (atoi(e) > 1 ? 2 : 1) : 0; }
   if (!smpc_log_actif) return;
   fprintf(stderr, "[smpc] image %u ligne %d : ", (unsigned)yabsys.frame_count, yabsys.LineCount);
   va_start(ap, f); vfprintf(stderr, f, ap); va_end(ap);
}
#undef SMPCLOG
#define SMPCLOG smpc_log
/* KRONOS_SMPC_LOG=2 : aussi les lectures */
static void smpc_log_lect(const char *f, ...) {
   va_list ap;
   if (smpc_log_actif < 0) { const char *e = getenv("KRONOS_SMPC_LOG"); smpc_log_actif = e ? (atoi(e) > 1 ? 2 : 1) : 0; }
   if (smpc_log_actif < 2) return;
   fprintf(stderr, "[smpc] image %u ligne %d : ", (unsigned)yabsys.frame_count, yabsys.LineCount);
   va_start(ap, f); vfprintf(stderr, f, ap); va_end(ap);
}
#define SMPCLOG_LECT smpc_log_lect

//////////////////////////////////////////////////////////////////////////////

int SmpcInit(u8 regionid, u32 basetime, const char *smpcpath, u8 languageid) {
   if ((SmpcRegsT = (u8 *) calloc(1, sizeof(Smpc))) == NULL)
      return -1;

   SmpcRegs = (Smpc *) SmpcRegsT;

   if ((SmpcInternalVars = (SmpcInternal *) calloc(1, sizeof(SmpcInternal))) == NULL)
      return -1;

   SmpcInternalVars->regionsetting = regionid;
   SmpcInternalVars->regionid = regionid;
   SmpcInternalVars->basetime = basetime ? basetime : time(NULL);
   SmpcInternalVars->languageid = languageid;

   smpcfilename = smpcpath;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SmpcDeInit(void) {
   if (SmpcRegsT)
      free(SmpcRegsT);
   SmpcRegsT = NULL;

   if (SmpcInternalVars)
      free(SmpcInternalVars);
   SmpcInternalVars = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void SmpcRecheckRegion(void) {
   if (SmpcInternalVars == NULL)
      return;

   if (SmpcInternalVars->regionsetting == REGION_AUTODETECT)
   {
      // Time to autodetect the region using the cd block
      SmpcInternalVars->regionid = Cs2GetRegionID();

      // Since we couldn't detect the region from the CD, let's assume
      // it's japanese
      if (SmpcInternalVars->regionid == 0)
         SmpcInternalVars->regionid = 1;
   }
   else
      Cs2GetIP(0);
}

//////////////////////////////////////////////////////////////////////////////

static int SmpcSaveBiosSettings(void) {
   FILE *fp;
   if (smpcfilename == NULL)
      return -1;
   if ((fp = fopen(smpcfilename, "wb")) == NULL)
      return -1;
   fwrite(SmpcInternalVars->SMEM, 1, sizeof(SmpcInternalVars->SMEM), fp);
   fclose(fp);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static int SmpcLoadBiosSettings(void) {
   FILE *fp;
   size_t nbRead = 0;
   if (smpcfilename == NULL)
      return -1;
   if ((fp = fopen(smpcfilename, "rb")) == NULL)
      return -1;
   nbRead = fread(SmpcInternalVars->SMEM, 1, sizeof(SmpcInternalVars->SMEM), fp);
   SmpcInternalVars->languageid = SmpcInternalVars->SMEM[3] & 0xF;
   fclose(fp);
   return (nbRead == sizeof(SmpcInternalVars->SMEM))?0:-1;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSetLanguage(void) {
   SmpcInternalVars->SMEM[3] = (SmpcInternalVars->SMEM[3] & 0xF0) | SmpcInternalVars->languageid;
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

void SmpcReset(void) {
   memset((void *)SmpcRegs, 0, sizeof(Smpc));
   memset((void *)SmpcInternalVars->SMEM, 0, 4);

   SmpcRecheckRegion();
   SmpcLoadBiosSettings();
   SmpcSetLanguage(); // to (re)apply currently stored languageid

   SmpcInternalVars->dotsel = 0;
   SmpcInternalVars->mshnmi = 0;
   SmpcInternalVars->sysres = 0;
   SmpcInternalVars->sndres = 0;
   SmpcInternalVars->cdres = 1;  // lecteur de CD alimenté à la mise sous tension (MiSTer, Mednafen)
   SmpcInternalVars->resd = 1;
   SmpcInternalVars->ste = 0;
   SmpcInternalVars->resb = 0;

   SmpcInternalVars->firstPeri=0;

   SmpcInternalVars->timing=0;

   memset((void *)&SmpcInternalVars->port1, 0, sizeof(PortData_struct));
   memset((void *)&SmpcInternalVars->port2, 0, sizeof(PortData_struct));
   SmpcRegs->OREG[31] = 0xD;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSSHON(void) {
   YabauseStartSlave();
   SmpcRegs->OREG[31] = 0x2;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSSHOFF(void) {
   YabauseStopSlave();
   SmpcRegs->OREG[31] = 0x3;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSNDON(void) {
   if (!yabsys.isSTV) M68KStart(); //C68k wire is controlled by pdr2 on STV
   SmpcInternalVars->sndres = 1;
   SmpcRegs->OREG[31] = 0x6;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSNDOFF(void) {
   if (!yabsys.isSTV) M68KStop(); //C68k wire is controlled by pdr2 on STV
   SmpcInternalVars->sndres = 0;
   SmpcRegs->OREG[31] = 0x7;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSYSRES(void) {
  SmpcRegs->OREG[31] = 0xD;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcPreCKCHG(void) {
  ScspHalt();
}

void SmpcCKCHG352(void) {
   // Set DOTSEL
   SmpcInternalVars->dotsel = 1;
   SmpcInternalVars->mshnmi = 1;

   // Le changement d'horloge arrête aussi le 68000 (sndres à 0, comme SNDOFF) : Mednafen (smpc.cpp,
   // CMD_CKCHG352/320 : TurnSoundCPUOff), manuel du SMPC (le processeur du son est arrêté). Sans cela
   // l'ancien pilote son continuait de tourner et pouvait écraser un nouveau pilote en cours de
   // chargement (Athlete Kings : écran noir après le logo SEGA).
   if (!yabsys.isSTV) M68KStop();
   SmpcInternalVars->sndres = 0;
   // Reset VDP1, VDP2, SCU, and SCSP
   ScspReset();
   Vdp1Reset();
   Vdp2Reset();
   ScuReset(0);

   // Clear VDP1/VDP2 ram

   YabauseStopSlave();

   // change clock
   YabauseChangeTiming(CLKTYPE_28MHZ);
   // Send NMI
   SH2NMI(MSH2);

   YabSemPost(g_cpu_ready);
}

//////////////////////////////////////////////////////////////////////////////

void SmpcCKCHG320(void) {

   // Set DOTSEL
   SmpcInternalVars->dotsel = 0;
   SmpcInternalVars->mshnmi = 1;


   // Le changement d'horloge arrête aussi le 68000 (sndres à 0, comme SNDOFF) : Mednafen (smpc.cpp,
   // CMD_CKCHG352/320 : TurnSoundCPUOff), manuel du SMPC (le processeur du son est arrêté). Sans cela
   // l'ancien pilote son continuait de tourner et pouvait écraser un nouveau pilote en cours de
   // chargement (Athlete Kings : écran noir après le logo SEGA).
   if (!yabsys.isSTV) M68KStop();
   SmpcInternalVars->sndres = 0;
   // Reset VDP1, VDP2, SCU, and SCSP
   ScspReset();
   Vdp1Reset();
   Vdp2Reset();
   ScuReset(0);

   // Clear VDP1/VDP2 ram

   YabauseStopSlave();

   // change clock
   YabauseChangeTiming(CLKTYPE_26MHZ);
   // Send NMI
   SH2NMI(MSH2);

   YabSemPost(g_cpu_ready);
}

struct movietime {

	int tm_year;
	int tm_wday;
	int tm_mon;
	int tm_mday;
	int tm_hour;
	int tm_min;
	int tm_sec;
};

static struct movietime movietime;
int totalseconds;
int noon= 43200;

//////////////////////////////////////////////////////////////////////////////

static void SmpcINTBACKStatus(void) {
   // return time, cartidge, zone, etc. data
   int i;
   struct tm times;
   u8 year[4];
   time_t tmp;

   SmpcRegs->OREG[0] = 0x80 | (SmpcInternalVars->resd << 6);   // goto normal startup
   //SmpcRegs->OREG[0] = 0x0 | (SmpcInternalVars->resd << 6);  // goto setclock/setlanguage screen

   // write time data in OREG1-7
   if (yabsys.IsPal)
         tmp = SmpcInternalVars->basetime + ((u64)yabsys.frame_count * 1000 / 50000);
   else
    tmp = SmpcInternalVars->basetime + ((u64)yabsys.frame_count * 1001 / 60000);

#ifdef WIN32
   memcpy(&times, localtime(&tmp), sizeof(times));
#elif defined(_arch_dreamcast) || defined(PSP)
   internal_localtime_r(&tmp, &times);
#else
   localtime_r(&tmp, &times);
#endif
   year[0] = (1900 + times.tm_year) / 1000;
   year[1] = ((1900 + times.tm_year) % 1000) / 100;
   year[2] = (((1900 + times.tm_year) % 1000) % 100) / 10;
   year[3] = (((1900 + times.tm_year) % 1000) % 100) % 10;
   SmpcRegs->OREG[1] = (year[0] << 4) | year[1];
   SmpcRegs->OREG[2] = (year[2] << 4) | year[3];
   SmpcRegs->OREG[3] = (times.tm_wday << 4) | (times.tm_mon + 1);
   SmpcRegs->OREG[4] = ((times.tm_mday / 10) << 4) | (times.tm_mday % 10);
   SmpcRegs->OREG[5] = ((times.tm_hour / 10) << 4) | (times.tm_hour % 10);
   SmpcRegs->OREG[6] = ((times.tm_min / 10) << 4) | (times.tm_min % 10);
   SmpcRegs->OREG[7] = ((times.tm_sec / 10) << 4) | (times.tm_sec % 10);

   if(Movie.Status == Recording || Movie.Status == Playback) {
	   movietime.tm_year=0x62;
	   movietime.tm_wday=0x04;
	   movietime.tm_mday=0x01;
	   movietime.tm_mon=0;
	   totalseconds = ((framecounter / 60) + noon);

	   movietime.tm_sec=totalseconds % 60;
	   movietime.tm_min=totalseconds/60;
	   movietime.tm_hour=movietime.tm_min/60;

	   //convert to sane numbers
	   movietime.tm_min=movietime.tm_min % 60;
	   movietime.tm_hour=movietime.tm_hour % 24;

	   year[0] = (1900 + movietime.tm_year) / 1000;
	   year[1] = ((1900 + movietime.tm_year) % 1000) / 100;
	   year[2] = (((1900 + movietime.tm_year) % 1000) % 100) / 10;
	   year[3] = (((1900 + movietime.tm_year) % 1000) % 100) % 10;
	   SmpcRegs->OREG[1] = (year[0] << 4) | year[1];
	   SmpcRegs->OREG[2] = (year[2] << 4) | year[3];
	   SmpcRegs->OREG[3] = (movietime.tm_wday << 4) | (movietime.tm_mon + 1);
	   SmpcRegs->OREG[4] = ((movietime.tm_mday / 10) << 4) | (movietime.tm_mday % 10);
	   SmpcRegs->OREG[5] = ((movietime.tm_hour / 10) << 4) | (movietime.tm_hour % 10);
	   SmpcRegs->OREG[6] = ((movietime.tm_min / 10) << 4) | (movietime.tm_min % 10);
	   SmpcRegs->OREG[7] = ((movietime.tm_sec / 10) << 4) | (movietime.tm_sec % 10);
   }

   // write cartidge data in OREG8
   SmpcRegs->OREG[8] = 1; // SMPC du cœur MiSTer : 1 (Mednafen : 0, sans certitude)

   // write zone data in OREG9 bits 0-7
   // 1 -> japan
   // 2 -> asia/ntsc
   // 4 -> north america
   // 5 -> central/south america/ntsc
   // 6 -> corea
   // A -> asia/pal
   // C -> europe + others/pal
   // D -> central/south america/pal
   SmpcRegs->OREG[9] = SmpcInternalVars->regionid;

   // system state, first part in OREG10, bits 0-7
   // bit | value  | comment
   // ---------------------------
   // 7   | 0      |
   // 6   | DOTSEL |
   // 5   | 1      |
   // 4   | 1      |
   // 3   | MSHNMI |
   // 2   | 1      |
   // 1   | SYSRES |
   // 0   | SNDRES |
   // SMPC du cœur MiSTer et Mednafen (smpc.cpp, INTBACK) : bit 5 à 1, bit 4 = SH-2 esclave en
   // marche, bits 3 (MSHNMI), 2 et 1 (SYSRES) à 1, bit 0 = 68000 en marche.
   // bit 3 (MSHNMI) : 1, puis 0 après un changement d'horloge, qui envoie la NMI au maître (SMPC du cœur
   // MiSTer simulé avec son programme ; Mednafen le laisse à 1, le manuel ne le dit pas). PROVISOIRE :
   // retour à 1 inconnu, seulement à la remise à zéro du SMPC.
   SmpcRegs->OREG[10] = 0x26|(SmpcInternalVars->mshnmi ? 0 : 0x08)|(SmpcInternalVars->dotsel<<6)|((yabsys.IsSSH2Running ? 1 : 0)<<4)|SmpcInternalVars->sndres;

   // system state, second part in OREG11, bit 6
   // bit 6 -> CDRES
   // bit 6 : lecteur de CD alimenté (CDON/CDOFF), bit 1 à 1 (MiSTer et Mednafen)
   SmpcRegs->OREG[11] = (SmpcInternalVars->cdres << 6) | 0x02;

   // SMEM
   for(i = 0;i < 4;i++)
      SmpcRegs->OREG[12+i] = SmpcInternalVars->SMEM[i];

   SmpcRegs->OREG[31] = 0x10; // set to intback command
}

//////////////////////////////////////////////////////////////////////////////


static void SmpcINTBACKPeripheral(void) {
  int oregoffset;
  PortData_struct *port1, *port2;
  SmpcInternal *v = SmpcInternalVars;
  int lg1, lg2, pos, n, i;

  /* Port Status:
  0x04 - Sega-tap is connected
  0x16 - Multi-tap is connected
  0x21-0x2F - Clock serial peripheral is connected
  0xF0 - Not Connected or Unknown Device
  0xF1 - Peripheral is directly connected */

  /* PeripheralID:
  0x02 - Digital Device Standard Format
  0x13 - Racing Device Standard Format
  0x15 - Analog Device Standard Format
  0x23 - Pointing Device Standard Format
  0x23 - Shooting Device Standard Format
  0x34 - Keyboard Device Standard Format
  0xE1 - Mega Drive 3-Button Pad
  0xE2 - Mega Drive 6-Button Pad
  0xE3 - Saturn Mouse
  0xFF - Not Connected */

  /* Special Notes(for potential future uses):

  If a peripheral is disconnected from a port, you only return 1 byte for
  that port(which is the port status 0xF0), at the next OREG you then return
  the port status of the next port.

  e.g. If Port 1 has nothing connected, and Port 2 has a controller
       connected:

  OREG0 = 0xF0
  OREG1 = 0xF1
  OREG2 = 0x02
  etc.
  */

  // Flux des deux ports mis bout à bout et rendu par paquets de 32 OREG (ST-169, figures 3.3 et 3.4) :
  // SR bit 6 (PDL) au premier paquet, bit 5 (NPE) tant qu'il reste des données ; les OREG au-delà de la
  // fin gardent leur valeur (Mednafen). Port en mode 0 octet (P1MD/P2MD = 11) : rien de ce port. Le mode
  // 15 octets borne les données d'un périphérique (quartet bas de son identifiant), pas celles du port :
  // aucun périphérique du cœur n'en a plus. Position dans port1.offset, bit de suite attendu dans
  // port2.offset (même format de sauvegarde d'état).
  if (v->firstPeri != 2) {
     // début de la collecte
     (void)oregoffset; (void)port1; (void)port2;
     if(PERCore)
        PERCore->HandleEvents();
     memcpy(&v->port1, &PORTDATA1, sizeof(PortData_struct));
     memcpy(&v->port2, &PORTDATA2, sizeof(PortData_struct));
     PerFlush(&PORTDATA1);
     PerFlush(&PORTDATA2);
     if ((m_pmode & 0x3) == 0x3) v->port1.size = 0;
     if ((m_pmode & 0xC) == 0xC) v->port2.size = 0;
     v->port1.offset = 0;
     v->port2.offset = v->firstPeri == 1 ? 0 : 1;
     intback_opt_pret = 0;   // après l'état, la première suite (bit 7 à 1) est passée
     LagFrameFlag=0;
  }
  lg1 = v->port1.size;
  lg2 = v->port2.size;
  pos = v->port1.offset;
  n = lg1 + lg2 - pos;
  if (n > 32) n = 32;
  for (i = 0; i < n; i++, pos++)
     SmpcRegs->OREG[i] = pos < lg1 ? v->port1.data[pos] : v->port2.data[pos - lg1];
  SmpcRegs->SR = 0x80 | m_pmode | (v->port1.offset == 0 ? 0x40 : 0) | (pos < lg1 + lg2 ? 0x20 : 0);
  v->port1.offset = pos;
  v->firstPeri = pos < lg1 + lg2 ? 2 : 0;
  if (pos >= lg1 + lg2) intback_opt_pret = !(SmpcRegs->IREG[1] & 0x2);   // collecte menée à son terme   // 2 : collecte en cours, en attente de suite ou d'arrêt

/*
  Use this as a reference for implementing other peripherals
  // Port 1
  SmpcRegs->OREG[0] = 0xF1; //Port Status(Directly Connected)
  SmpcRegs->OREG[1] = 0xE3; //PeripheralID(Shuttle Mouse)
  SmpcRegs->OREG[2] = 0x00; //First Data
  SmpcRegs->OREG[3] = 0x00; //Second Data
  SmpcRegs->OREG[4] = 0x00; //Third Data

  // Port 2
  SmpcRegs->OREG[5] = 0xF0; //Port Status(Not Connected)
*/
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcINTBACK(void) {
  if (SmpcInternalVars->firstPeri != 0) {
     //in a continous mode (suite demandée après l'état ou après un paquet)
      SMPCLOG("Continue on command SF %d\n", SmpcRegs->SF);
      SmpcINTBACKPeripheral();
      SmpcRegs->SF = (SmpcRegs->SR & 0x20)!=0;
      SMPCLOG("Continue on command now SF is %d\n", SmpcRegs->SF);
      SMPCLOG("interruption SMPC (SR %02X SF %d)\n", SmpcRegs->SR, SmpcRegs->SF);
      ScuSendSystemManager();
      return;
  }
  // État demandé si l'un des bits 3-0 de IREG0 est à 1. Le manuel (ST-169, INTBACK) ne donne que 00H et
  // 01H ; le programme du SMPC de MiSTer simulé et Mednafen (IREG[0] & 0xF) ignorent les bits 7-4. Rayman
  // écrit IREG0 = 40H (arrêt) juste après COMREG : sans ce masque, Kronos rendait l'état au lieu des
  // manettes et START restait sans effet sur l'écran titre.
  if (SmpcRegs->IREG[0] & 0xF) {
      // Return non-peripheral data
      SMPCLOG("non peripheral require controlers %d\n", (SmpcRegs->IREG[1]&0x8)!=0);
      SmpcInternalVars->firstPeri = ((SmpcRegs->IREG[1] & 0x8) >> 3);   // 1 : périphériques après la suite
      SmpcInternalVars->port2.offset = 1;                                // première suite : bit 7 de IREG0 à 1
      for(int i=0;i<31;i++) SmpcRegs->OREG[i] = 0xff;
      m_pmode = (SmpcRegs->IREG[1] >> 4) & 0xF;   // P2MD, P1MD (IREG1 bits 7-4), report�s dans SR (manuel SMPC)
      SmpcINTBACKStatus();
      SmpcRegs->SR = 0x4F | (SmpcInternalVars->firstPeri << 5); // quartet bas à FH (MiSTer et Mednafen)
      SmpcRegs->SF = (SmpcRegs->IREG[1]&0x8)!=0;
      SMPCLOG("interruption SMPC (SR %02X SF %d)\n", SmpcRegs->SR, SmpcRegs->SF);
      ScuSendSystemManager();
      return;
  }
  if (SmpcRegs->IREG[1] & 0x8) {
      SMPCLOG("controlers only\n");
      SmpcInternalVars->firstPeri = 0;
      SmpcInternalVars->port2.offset = 1;
      m_pmode = (SmpcRegs->IREG[1] >> 4) & 0xF;
      SmpcINTBACKPeripheral();
      SMPCLOG("interruption SMPC (SR %02X SF %d)\n", SmpcRegs->SR, SmpcRegs->SF);
      ScuSendSystemManager();
      SmpcRegs->SF = (SmpcRegs->SR & 0x20)!=0;
  }
  else {
    SMPCLOG("Nothing to do\n");
    SmpcRegs->SF = 0;
  }
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcSETSMEM(void) {
   int i;

   for(i = 0;i < 4;i++)
      SmpcInternalVars->SMEM[i] = SmpcRegs->IREG[i];

   // language might have changed, let's store the new id
   SmpcInternalVars->languageid = SmpcInternalVars->SMEM[3] & 0xF;
   SmpcSaveBiosSettings();

   SmpcRegs->OREG[31] = 0x17;
}

//////////////////////////////////////////////////////////////////////////////

// SETTIME (16H) : IREG0 à 6 = année (siècle, puis année), jour de la semaine et mois, jour, heure,
// minute, seconde, en BCD (manuel SMPC ; Mednafen, smpc.cpp, CMD_SETTIME). L'horloge repart de là.
static void SmpcSETTIME(void) {
   struct tm t;
   time_t now;
   u64 elapsed;
   const u8 *r = SmpcRegs->IREG;
   memset(&t, 0, sizeof(t));
   t.tm_year = ((r[0] >> 4) * 1000 + (r[0] & 0xF) * 100 + (r[1] >> 4) * 10 + (r[1] & 0xF)) - 1900;
   t.tm_mon = (r[2] & 0xF) - 1;
   t.tm_mday = (r[3] >> 4) * 10 + (r[3] & 0xF);
   t.tm_hour = (r[4] >> 4) * 10 + (r[4] & 0xF);
   t.tm_min = (r[5] >> 4) * 10 + (r[5] & 0xF);
   t.tm_sec = (r[6] >> 4) * 10 + (r[6] & 0xF);
   t.tm_isdst = -1;
   now = mktime(&t);
   if (yabsys.IsPal) elapsed = (u64)yabsys.frame_count * 1000 / 50000;
   else elapsed = (u64)yabsys.frame_count * 1001 / 60000;
   if (now != (time_t)-1) SmpcInternalVars->basetime = (u32)(now - (time_t)elapsed);
   SmpcRegs->OREG[31] = 0x16;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcNMIREQ(void) {
   SH2IntcSetNmi(MSH2);
   SmpcRegs->OREG[31] = 0x18;
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

static void SmpcRESENAB(void) {
  SmpcInternalVars->resd = 0;
  SmpcRegs->OREG[31] = 0x19;
}

//////////////////////////////////////////////////////////////////////////////

static void SmpcRESDISA(void) {
  SmpcInternalVars->resd = 1;
  SmpcRegs->OREG[31] = 0x1A;
}

//////////////////////////////////////////////////////////////////////////////
static void processCommand(void) {
  SMPCLOG("commande %02X IREG %02X %02X %02X SF %d firstPeri %d\n", SmpcRegs->COMREG, SmpcRegs->IREG[0], SmpcRegs->IREG[1], SmpcRegs->IREG[2], SmpcRegs->SF, SmpcInternalVars->firstPeri);
  switch(SmpcRegs->COMREG) {
     case 0x0:
        SMPCLOG("smpc\t: MSHON not implemented\n");
        SmpcRegs->OREG[31]=0x0;
        SmpcRegs->SF = 0;
        break;
     case 0x2:
        SMPCLOG("smpc\t: SSHON\n");
        SmpcSSHON();
        SmpcRegs->SF = 0;
        break;
     case 0x3:
        SMPCLOG("smpc\t: SSHOFF\n");
        SmpcSSHOFF();
        SmpcRegs->SF = 0;
        break;
     case 0x6:
        SMPCLOG("smpc\t: SNDON\n");
        SmpcSNDON();
        SmpcRegs->SF = 0;
        break;
     case 0x7:
        SMPCLOG("smpc\t: SNDOFF\n");
        SmpcSNDOFF();
        SmpcRegs->SF = 0;
        break;
     case 0x8:
        SMPCLOG("smpc\t: CDON\n");
        SmpcInternalVars->cdres = 1;
        SmpcRegs->OREG[31] = 0x8;
        SmpcRegs->SF = 0;
        break;
     case 0x9:
        SMPCLOG("smpc\t: CDOFF\n");
        SmpcInternalVars->cdres = 0;  // lecteur de CD éteint (Mednafen, smpc.cpp : CDOn = false)
        SmpcRegs->OREG[31] = 0x9;
        SmpcRegs->SF = 0;
        break;
     case 0xD:
        SMPCLOG("smpc\t: SYSRES not implemented\n");
        SmpcSYSRES();
        SmpcRegs->SF = 0;
        break;
     case 0xE:
        SMPCLOG("smpc\t: CKCHG352\n");
        SmpcCKCHG352();
        SmpcRegs->OREG[31] = 0xE;
        SmpcRegs->SF = 0;
        break;
     case 0xF:
        SMPCLOG("smpc\t: CKCHG320\n");
        SmpcCKCHG320();
        SmpcRegs->OREG[31] = 0xF;
        SmpcRegs->SF = 0;
        break;
     case 0x10:
        SMPCLOG("smpc\t: INTBACK\n");
        SmpcINTBACK();
        break;
     case 0x16:
        SMPCLOG("smpc\t: SETTIME\n");
        SmpcSETTIME();
        SmpcRegs->SF = 0;
        break;
     case 0x17:
        SMPCLOG("smpc\t: SETSMEM\n");
        SmpcSETSMEM();
        SmpcRegs->SF = 0;
        break;
     case 0x18:
        SMPCLOG("smpc\t: NMIREQ\n");
        SmpcNMIREQ();
        SmpcRegs->SF = 0;
        break;
     case 0x19:
        SMPCLOG("smpc\t: RESENAB\n");
        SmpcRESENAB();
        SmpcRegs->SF = 0;
        break;
     case 0x1A:
        SMPCLOG("smpc\t: RESDISA\n");
        SmpcRESDISA();
        SmpcRegs->SF = 0;
        break;
     default:
        printf("smpc\t: Command %02X not implemented\n", SmpcRegs->COMREG);
        break;
  }
}

void SmpcExec(s32 t) {
  if (intback_wait_for_vblankout == 1 || intback_wait_for_vblankout == 3)
  {
    // après VBLANK-OUT, qui tombe à la déciligne 12 de la dernière ligne (yabause.c, VLINE_STEP)
    if ((yabsys.LineCount == yabsys.MaxLineCount - 1 && yabsys.DecilineCount > 12) || yabsys.LineCount == 0)
    {
      if (intback_wait_for_vblankout == 3) {   // collecte optimisée : attend encore sa ligne
        intback_wait_for_vblankout = 2;
        SMPCLOG("Intback after vblank out : collecte optimisée à la ligne %d\n", intback_ligne_opt);
        return;
      }
      intback_wait_for_vblankout = 0;
      SmpcInternalVars->timing = 1;
      SMPCLOG("Intback after vblank out\n");
    }
  }
  if (intback_wait_for_vblankout == 2 && yabsys.LineCount >= intback_ligne_opt && yabsys.LineCount < yabsys.VBlankLineCount)
  {
    intback_wait_for_vblankout = 0;
    SmpcInternalVars->timing = 1;
    SMPCLOG("Intback : collecte optimisée (ligne %d)\n", intback_ligne_opt);
  }
  if (SmpcInternalVars->timing > 0) {
    SmpcInternalVars->timing -= t;
    if (SmpcInternalVars->timing <= 0) {
        SMPCLOG("Command due to timing %d (%d)\n", SmpcInternalVars->timing, yabsys.LineCount);
        processCommand();
    }
  }
}

//////////////////////////////////////////////////////////////////////////////



void SmpcINTBACKEnd(void) {
  /* Collecte en cours (timing > 0) ou attendue à V-BLANK-OUT : rien n'est abandonné. SMPC du cœur MiSTer
     (modele/smpc_mister/jeu.sh peri) : INTBACK des périphériques lancé aux lignes 218 à 222, interruption
     5 à 6 lignes plus tard, après V-BLANK-IN (ligne 224) ; Kronos l'abandonnait au V-BLANK-IN. */
  if ((SmpcRegs->COMREG == 0x10) && intback_wait_for_vblankout != 1 && SmpcInternalVars->timing <= 0 && SmpcRegs->SF != 0) {
      SMPCLOG("Intback Abort %d\n", SmpcInternalVars->timing);
      SmpcRegs->SF = 0; //End command without interrupt - not enough time
      SmpcInternalVars->timing = -1;
      if (intback_wait_for_vblankout >= 2) intback_wait_for_vblankout = 0;   // collecte optimisée pas commencée
      // collecte en cours : arrêtée (manuel, Mednafen). Après l'état seul (firstPeri = 1), une suite tardive
      // reste acceptée : Sega Rally répond une image plus tard et attend alors l'interruption des données des
      // périphériques (l'ancien Kronos la lui donnait par accident). PROVISOIRE : sur la console, la réponse
      // arrive sans doute avant le retour vertical.
      if (SmpcInternalVars->firstPeri == 2) SmpcInternalVars->firstPeri = 0;
  }
}

//////////////////////////////////////////////////////////////////////////////


u8 FASTCALL SmpcReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x7F;
   if (addr == 0x063) {
     /* SF en bit 0, bits 7-1 : dernier octet écrit sur le bus du SMPC, quel que soit le registre
        (MiSTer SMPC.sv : DBO <= {IO_BUF[7:1],SF} ; Mednafen smpc.cpp : BusBuffer | SF). Avant, les bits
        7-1 venaient de la dernière écriture dans SF. Greatest Nine '97 lit SF juste après avoir lancé
        INTBACK (dernier octet écrit : 10H) et compare l'octet entier à 1 : sur la console il lit 11H,
        n'attend pas et envoie SNDOFF ; Kronos rendait 01H et le jeu tombait dans son attente `bt .`
        (060050E4H), qui ne relit jamais SF. */
     const u8 v = (u8)((bustmp & 0xFE) | (SmpcRegs->SF & 1));
     SMPCLOG_LECT("Read SMPC[0x63] 0x%x %d\n", v, yabsys.LineCount);
     return v;
   }
   if (addr == 0x77){
     //PDR2
    if((SmpcRegs->DDR[1] & 0x7F) == 0x18) {
     u8 val = (((0x67 & ~0x19) | 0x18 | (eeprom_do_read()<<0)) & ~SmpcRegs->DDR[1]) | m_pdr2_readback;
     return val; //Shall use eeprom normally look at mame stv driver
   } else {
     return SmpcRegsT[addr >> 1];
   }
   }
   if (addr == 0x75){
     //PDR1
     if ((SmpcRegs->DDR[0] & 0x7F) == 0x3f) {
       u8 val = (((0x40 & 0x40) | 0x3f) & ~SmpcRegs->DDR[0]) | m_pdr1_readback;
       return val;
     } else {
       return SmpcRegsT[addr >> 1];
     }
   }

   SMPCLOG_LECT("Read SMPC[0x%x] = 0x%x (%d %d)\n",addr, SmpcRegsT[addr >> 1], yabsys.LineCount, yabsys.DecilineCount);
   return SmpcRegsT[addr >> 1];
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL SmpcReadWord(SH2_struct *context, UNUSED u8* mem, USED_IF_SMPC_DEBUG u32 addr) {
   // byte access only
   SMPCLOG("smpc\t: SMPC register read word - %08X\n", addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL SmpcReadLong(SH2_struct *context, u8* mem, USED_IF_SMPC_DEBUG u32 addr) {
   // byte access only
   SMPCLOG("smpc\t: SMPC register read long - %08X\n", addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

// Durée d'exécution d'une commande, en cycles du SMPC (4 MHz), mesurée sur le SMPC du cœur MiSTer
// simulé (tests/materiel/modele/smpc_mister) : 120 pour une commande simple, 324 pour SETSMEM, 474
// pour SETTIME, 1080 pour INTBACK sans périphériques. Mednafen (smpc.cpp, SMPC_EAT_CLOCKS) donne
// 92 + 234, 92 + 380, 92 + 952 : les mêmes à quelques cycles près. SmpcExec retire à chaque pas
// de ligne la valeur de la table « cycles » de yabause.c : environ une unité pour SMPC_PAR_UNITE cycles.
#define SMPC_PAR_UNITE 4
#define SMPC_DUREE(c) ((c) / SMPC_PAR_UNITE)

/* Début d'une collecte des manettes : 1 si elle attend la ligne de la collecte optimisée. Demandée pendant
   le retour vertical, la collecte optimisée part à cette ligne de l'image suivante (MiSTer : INTBACK à la
   ligne 240, interruption des manettes à la ligne 206 de l'image d'après ; Mednafen : attente comptée depuis
   V-BLANK-IN) ; demandée après cette ligne, elle part tout de suite. */
static int SmpcAttenteOptimisee(void) {
   const int l = yabsys.VBlankLineCount - INTBACK_OPT_AVANCE;
   const int retour = yabsys.LineCount >= yabsys.VBlankLineCount;
   if ((SmpcRegs->IREG[1] & 0x2) || !intback_opt_pret || (!retour && yabsys.LineCount >= l)) return 0;
   intback_ligne_opt = l;
   intback_wait_for_vblankout = retour ? 3 : 2;
   SmpcInternalVars->timing = 0;
   SmpcRegs->SF = 1;
   SMPCLOG("Intback : collecte optimisée attendue à la ligne %d\n", l);
   return 1;
}

static void SmpcSetTiming(void) {
   switch(SmpcRegs->COMREG) {
      case 0x0:
      case 0x8:
      case 0x9:
         SmpcInternalVars->timing = SMPC_DUREE(120);
         return;
      case 0xD:
         SmpcPreCKCHG();
         SmpcInternalVars->timing = 400;
         return;
      case 0xE:
      case 0xF:
         // CKCHG : 406 560 cycles du SMPC (101,6 ms) jusqu'à SF = 0 et la NMI, mesurés sur le SMPC du cœur
         // MiSTer simulé avec son programme (banc matériel, CKCHG352 DUREE) ; Mednafen attend aussi
         // plusieurs retours de trame avant la NMI
         SmpcPreCKCHG();
         SmpcInternalVars->timing = SMPC_DUREE(406560);
         return;
      case 0x10:
          if (SmpcInternalVars->firstPeri != 0) {
            //Continue
            if (SmpcInternalVars->firstPeri == 1 && SmpcAttenteOptimisee()) {
            }
            else if (yabsys.LineCount >= yabsys.VBlankLineCount) {
              SMPCLOG("Continue on read for peri 1 - wait for vblankout\n");
              SmpcInternalVars->timing = 0;
              intback_wait_for_vblankout = 1;
              SmpcRegs->SF = 1;
            }
            else {
              /* durée de la collecte : SMPC du cœur MiSTer simulé (jeu.sh), suite écrite à la ligne 4,
                 interruption des manettes à la ligne 10, soit environ 1500 cycles du SMPC. Kronos la
                 faisait en 60 : Jissen Mahjong, dont l'interruption d'état est servie après la suite,
                 y trouvait déjà les données des manettes (SR bit 7) et les lisait deux fois. */
              SmpcInternalVars->timing = SMPC_DUREE(1500);
            }
          } else {
            // Calculate timing based on what data is being retrieved

            if ((SmpcRegs->IREG[0] == 0x01) && (SmpcRegs->IREG[1] & 0x8))
            {
               //status followed by peripheral data
               // A voir s'il faut attendre Vblankout
               SmpcInternalVars->timing = 18; //4.5ms => 18
            }
            else if ((SmpcRegs->IREG[0] == 0x01) && ((SmpcRegs->IREG[1] & 0x8) == 0))
            {
               //status only
               //Pas de lecture des periph, peut se faire tout le temps
               SmpcInternalVars->timing = SMPC_DUREE(1080);
            }
            else if ((SmpcRegs->IREG[0] == 0) && (SmpcRegs->IREG[1] & 0x8))
            {
               //peripheral only
               //In case of Vblank - wait for Vblankout
               if (SmpcAttenteOptimisee()) {
               }
               else if (yabsys.LineCount >= yabsys.VBlankLineCount) {
                 SMPCLOG("Peripheral only - wait for vblankout\n");
                 SmpcInternalVars->timing = 0;
                 intback_wait_for_vblankout = 1;
                 SmpcRegs->SF = 1;
               }
               else {
                 SmpcInternalVars->timing = 272;
               }
            }
            else SmpcInternalVars->timing = 10;
         }
         SmpcRegs->OREG[31] = 0x10;
         return;
      case 0x16:
         SmpcInternalVars->timing = SMPC_DUREE(474);
         return;
      case 0x17:
         SmpcInternalVars->timing = SMPC_DUREE(324);
         return;
      case 0x2:
      case 0x3:
      case 0x6:
      case 0x7:
      case 0x18:
      case 0x19:
      case 0x1A:
         SmpcInternalVars->timing = SMPC_DUREE(120);
         return;
      default:
         SMPCLOG("smpc\t: unimplemented command: %02X\n", SmpcRegs->COMREG);
         SmpcRegs->SF = 0;
         break;
   }
}

//////////////////////////////////////////////////////////////////////////////

//acquiring megadrive id
//world heroes perfect wants to find a saturn pad
//id = 0xb
u8 do_th_mode(u8 val, PortData_struct* port)
{
  u8 id;

  switch (port->data[1]) {
    default:
      id = 0xCF;
    break;
    case PERGUN:
      id = 0xCC;
    break;
  }
   switch (val & 0x40) {
   case 0x40:
      return 0x70 | (id>>4);
      break;
   case 0x00:
      return 0x30 | (id&0xF);
      break;
   }

   //should not happen
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SmpcWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
   u8 oldVal;
   if(!(addr & 0x1)) return;
   addr &= 0x7F;
   oldVal = SmpcRegsT[addr >> 1];
   bustmp = val;
   if (addr == 0x1F) {
      //COMREG
      SmpcRegsT[0xF] = val&0x1F;
   } else
     SmpcRegsT[addr >> 1] = val;
      SMPCLOG("Write SMPC[0x%x] = 0x%x SF = 0x%x (%d %d) %d \n",addr, SmpcRegsT[addr >> 1], SmpcRegs->SF, yabsys.LineCount, yabsys.DecilineCount, yabsys.VBlankLineCount);

   switch(addr) {
      case 0x01: // Maybe an INTBACK continue/break request
         if (SmpcRegs->SF ==0) SMPCLOG("Request a continue/break but no intback on going\n");
         if ((SmpcInternalVars->firstPeri != 0) && (SmpcInternalVars->timing <= 0))
         {
            if (SmpcRegs->IREG[0] & 0x40) {
               // Break : fin de la commande, SR inchangé (Mednafen)
               SMPCLOG("INTBACK Break\n");
               SmpcInternalVars->firstPeri = 0;
               SmpcRegs->SF = 0;
               break;
            }
            // suite : bit 7 de IREG0 inversé à chaque demande (ST-169 « reversing », Mednafen : 1 d'abord)
            else if (((SmpcRegs->IREG[0] >> 7) & 1) == (u32)SmpcInternalVars->port2.offset) {
               // Continue
               SMPCLOG("INTBACK Continue\n");
               SmpcInternalVars->port2.offset ^= 1;
               SmpcRegs->COMREG = 0x10;   // la suite relance l'INTBACK, même après une autre commande
               SmpcSetTiming();
               SmpcRegs->SF = 1;
            }
         }
         return;
      case 0x1F:
         if ((val & 0x1F) == 0x10)
            SmpcInternalVars->firstPeri = 0;   // nouvel INTBACK : la collecte précédente est abandonnée
         if (intback_wait_for_vblankout >= 2) intback_wait_for_vblankout = 0;   // nouvelle commande : collecte optimisée en attente abandonnée
         SmpcSetTiming();
         return;
      case 0x63:
         SmpcRegs->SF &= val;
         SMPCLOG("Limit SF = 0%x (0%x)\n", SmpcRegs->SF, val);
         return;
      case 0x75: // PDR1
         // FIX ME (should support other peripherals)
         switch (SmpcRegs->DDR[0] & 0x7F) { // Which Control Method do we use?
            case 0x00:
               if (PORTDATA1.data[1] == PERGUN && (val & 0x7F) == 0x7F){
                 SmpcRegs->PDR[0] = PORTDATA1.data[2];
               }
               break;
            //th control mode (acquire id)
            case 0x40:
              if(PERCore)
                   PERCore->HandleEvents();
               SmpcRegs->PDR[0] = do_th_mode(val, &PORTDATA1);
               SMPCLOG("PDR 0 %x %x %x => %x\n", val, PORTDATA1.data[2], PORTDATA1.data[3], SmpcRegs->PDR[0]);
               break;
            //th tr control mode
            case 0x60:
               switch (val & 0x60) {
                  case 0x60: // 1st Data
                     val = (val & 0x80) | 0x14 | (PORTDATA1.data[3] & 0x8);
                     break;
                  case 0x20: // 2nd Data
                     val = (val & 0x80) | 0x10 | ((PORTDATA1.data[2] >> 4) & 0xF);
                     break;
                  case 0x40: // 3rd Data
                     val = (val & 0x80) | 0x10 | (PORTDATA1.data[2] & 0xF);
                     break;
                  case 0x00: // 4th Data
                     val = (val & 0x80) | 0x10 | ((PORTDATA1.data[3] >> 4) & 0xF);
                     break;
                  default: break;
               }

               SmpcRegs->PDR[0] = val;
               break;
            case 0x3f:
               m_pdr1_readback = (val & SmpcRegs->DDR[0]) & 0x7f;
	       eeprom_set_clk((val & 0x08) ? 1 : 0);
	       eeprom_set_di((val >> 4) & 1);
	       eeprom_set_cs((val & 0x04) ? 1 : 0);
               SmpcRegs->PDR[0] = m_pdr1_readback;
               m_pdr1_readback |= (val & 0x80);
               break;
            default:
               SMPCLOG("smpc\t: PDR1 Peripheral Unknown Control Method not implemented 0x%x\n", SmpcRegs->DDR[0] & 0x7F);
               break;
         }
	break;
	  case 0x77: // PDR2
		  // FIX ME (should support other peripherals)
		  switch (SmpcRegs->DDR[1] & 0x7F) { // Which Control Method do we use?
		  case 0x00:
			  if (PORTDATA2.data[1] == PERGUN && (val & 0x7F) == 0x7F)
				  SmpcRegs->PDR[1] = PORTDATA2.data[2];
			  break;
        //th control mode (acquire id)
      case 0x40:
        if(PERCore)
             PERCore->HandleEvents();
         SmpcRegs->PDR[1] = do_th_mode(val, &PORTDATA2);
         SMPCLOG("PDR 1 %x %x %x => %x\n", val, PORTDATA2.data[2], PORTDATA2.data[3], SmpcRegs->PDR[1]);
         break;
		  case 0x60:
			  switch (val & 0x60) {
			  case 0x60: // 1st Data
				  val = (val & 0x80) | 0x14 | (PORTDATA2.data[3] & 0x8);
				  break;
			  case 0x20: // 2nd Data
				  val = (val & 0x80) | 0x10 | ((PORTDATA2.data[2] >> 4) & 0xF);
				  break;
			  case 0x40: // 3rd Data
				  val = (val & 0x80) | 0x10 | (PORTDATA2.data[2] & 0xF);
				  break;
			  case 0x00: // 4th Data
				  val = (val & 0x80) | 0x10 | ((PORTDATA2.data[3] >> 4) & 0xF);
				  break;
			  default: break;
			  }

			  SmpcRegs->PDR[1] = val;
			  break;
                  case 0x18:
                          m_pdr2_readback = ((val & SmpcRegs->DDR[1] ) & 0x7F);
	                  if (m_pdr2_readback & 0x10){
                            M68KStop();
                          } else {
                            M68KStart();
                          }
                          SmpcRegs->PDR[1] = m_pdr2_readback;
	                  m_pdr2_readback |= val & 0x80;
                          break;
		  default:
			  SMPCLOG("smpc\t: PDR2 Peripheral Unknown Control Method not implemented 0x%x\n", SmpcRegs->DDR[1] & 0x7F);
			  break;
		  }
		  break;
	  case 0x79: // DDR1
         switch (SmpcRegs->DDR[0] & 0x7F) { // Which Control Method do we use?
            case 0x00: // Low Nibble of Peripheral ID
            case 0x40: // High Nibble of Peripheral ID
               switch (PORTDATA1.data[0])
               {
                  case 0xA0:
                  {
                     if (PORTDATA1.data[1] == PERGUN)
                        SmpcRegs->PDR[0] = 0x7C;
                           break;
                  }
                  case 0xF0:
                     SmpcRegs->PDR[0] = 0x7F;
                     break;
                  case 0xF1:
                  {
                     switch(PORTDATA1.data[1])
                     {
                        case PERPAD:
                           SmpcRegs->PDR[0] = 0x7C;
                           break;
                        case PER3DPAD:
                        case PERKEYBOARD:
                           SmpcRegs->PDR[0] = 0x71;
                           break;
                        case PERMOUSE:
                           SmpcRegs->PDR[0] = 0x70;
                           break;
                        case PERWHEEL:
                        case PERMISSIONSTICK:
                        case PERTWINSTICKS:
                        default:
                           SMPCLOG("smpc\t: Peripheral TH Control Method not supported for peripherl id %02X\n", PORTDATA1.data[1]);
                           break;
                     }
                     break;
                  }
                  default:
                     SmpcRegs->PDR[0] = 0x71;
                     break;
               }

               break;
            default: break;
         }
         SmpcRegs->DDR[0] = (val & 0x7F);
         break;
         case 0x7B: // DDR2
         switch (SmpcRegs->DDR[1] & 0x7F) { // Which Control Method do we use?
            case 0x00: // Low Nibble of Peripheral ID
            case 0x40: // High Nibble of Peripheral ID
               switch (PORTDATA2.data[0])
               {
                  case 0xA0:
                  {
                    SMPCLOG("value 0x%x\n", PORTDATA2.data[1]);
                     if (PORTDATA2.data[1] == PERGUN)
                        SmpcRegs->PDR[1] = 0x7C;
                           break;
                  }
                  case 0xF0:
                     SmpcRegs->PDR[1] = 0x7F;
                     break;
                  case 0xF1:
                  {
                     switch(PORTDATA2.data[1])
                     {
                        case PERPAD:
                           SmpcRegs->PDR[1] = 0x7C;
                           break;
                        case PER3DPAD:
                        case PERKEYBOARD:
                           SmpcRegs->PDR[1] = 0x71;
                           break;
                        case PERMOUSE:
                           SmpcRegs->PDR[1] = 0x70;
                           break;
                        case PERWHEEL:
                        case PERMISSIONSTICK:
                        case PERTWINSTICKS:
                        case PERGUN:
                        default:
                           SmpcRegs->PDR[1] = 0xA0;
                           SMPCLOG("smpc\t: Peripheral TH Control Method not supported for peripherl id %02X\n", PORTDATA1.data[1]);
                           break;
                     }
                     break;
                  }
                  default:
                     SmpcRegs->PDR[1] = 0x71;
                     break;
               }

               break;
            default: break;
         }
        SmpcRegs->DDR[1] = (val & 0x7F);
         break;
	  case 0x7D: // IOSEL
		  SmpcRegs->IOSEL = val;
		  break;
	  case 0x7F: // EXLE
		  SmpcRegs->EXLE = val;
		  break;
      default:
         return;
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SmpcWriteWord(SH2_struct *context, UNUSED u8* mem, USED_IF_SMPC_DEBUG u32 addr, UNUSED u16 val) {
   // byte access only
   SMPCLOG("smpc\t: SMPC register write word - %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SmpcWriteLong(SH2_struct *context, UNUSED u8* mem, USED_IF_SMPC_DEBUG u32 addr, UNUSED u32 val) {
   // byte access only
   SMPCLOG("smpc\t: SMPC register write long - %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, section « SMPC » (docs/SAVESTATE.md) : registres, commande INTBACK en
   cours, données des ports, états internes. La date de départ de l'horloge (basetime) est
   écrite : l'heure lue par le jeu est basetime + le temps émulé. */
static void SmpcPortStateSync(PortData_struct *p, StateIO *io)
{
   STS32(io, p->offset); STS32(io, p->size);
   STBYTES(io, p->data, 256);
}

void SmpcStateSync(StateIO *io)
{
   SmpcInternal *v = SmpcInternalVars;

   STBYTES(io, SmpcRegs->IREG, 7);
   ST8(io, SmpcRegs->COMREG);
   STBYTES(io, SmpcRegs->OREG, 32);
   ST8(io, SmpcRegs->SR); ST8(io, SmpcRegs->SF);
   STBYTES(io, SmpcRegs->PDR, 2);
   STBYTES(io, SmpcRegs->DDR, 2);
   ST8(io, SmpcRegs->IOSEL); ST8(io, SmpcRegs->EXLE);

   ST8(io, v->dotsel); ST8(io, v->mshnmi); ST8(io, v->sndres); ST8(io, v->cdres); ST8(io, v->sysres);
   ST8(io, v->resb); ST8(io, v->ste); ST8(io, v->resd);
   ST8(io, v->intback); ST8(io, v->intbackIreg0); ST8(io, v->firstPeri);
   ST8(io, v->regionid); ST8(io, v->regionsetting); ST8(io, v->languageid);
   STBYTES(io, v->SMEM, 4);
   STS32(io, v->timing);
   SmpcPortStateSync(&v->port1, io);
   SmpcPortStateSync(&v->port2, io);
   ST32(io, v->basetime);

   STS32(io, intback_wait_for_vblankout);
   if (io->version >= 2) {   /* section SMPC version 2 : optimisation du temps de collecte */
      STS32(io, intback_opt_pret); STS32(io, intback_ligne_opt);
   }
   ST16(io, m_pmode);
   ST8(io, m_pdr1_readback); ST8(io, m_pdr2_readback);
   /* À FAIRE : bustmp (dernier octet écrit, lu dans les bits 7-1 de SF) n'est pas encore sauvé : à
      ajouter avec la prochaine version de la section SMPC (une nouvelle version change l'empreinte
      d'état de toutes les parties de la campagne). Après chargement, il vaut 0 jusqu'à la première
      écriture dans le SMPC. */
   if (io->loading) bustmp = 0;
}

//////////////////////////////////////////////////////////////////////////////

