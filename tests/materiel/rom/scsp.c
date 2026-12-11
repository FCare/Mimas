// SCSP (ST-077-R2) vu du SH-2 : mémoire du son, minuteries et drapeaux d'interruption vers le processeur
// principal (MCIPD, MCIRE). Durée d'une minuterie : le manuel donne (FFH - TIM) x cycle de comptage ; MiSTer et
// Mednafen comptent un cycle de plus (chargement de TIM au premier cycle, drapeau à FFH), ils font foi :
// (100H - TIM) x cycle, cycle = 22,6757 µs x 2^TxCTL (table 4.36). Le 68000 est arrêté (SMPC, SNDOFF) pendant ces essais.
#include "banc.h"
#include "scsp_debit.h"

#define SON(a)   REG32(0x25A00000 + (a))
#define SREG(a)  REG16(0x25B00000 + (a))
#define TIMA_    SREG(0x418)
#define TIMB_    SREG(0x41A)
#define TIMC_    SREG(0x41C)
#define SCIEB_   SREG(0x41E)
#define SCIPD_   SREG(0x420)
#define SCIRE_   SREG(0x422)
#define MCIPD_   SREG(0x42C)
#define MCIRE_   SREG(0x42E)
#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)
#define TCR_ REG8(0xFFFFFE16)

static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }

// durée en µs jusqu'à ce que le bit `bit` de MCIPD passe à 1 (FRT à φ/8, φ = 26,874 MHz)
static u32 attend_bit(u16 bit) {
  u32 t = 0;
  u16 av = frc(), tt;
  while (!(MCIPD_ & bit)) { tt = frc(); t += (u16)(tt - av); av = tt; if (t > 50000000u) break; }
  return (u32)(((unsigned long long)bm_tics_vers_reels(t) * 8000000ull) / (unsigned long long)bm_phi_hz());
}

// TIM n'est chargé qu'au premier coup de l'horloge de la minuterie (tous les 2^CTL échantillons, sur le
// compteur d'échantillons), puis le compteur avance à chaque coup et lève le drapeau à FFH (Mednafen,
// scsp.inc, RunSample ; MiSTer SCSP.sv pareil) : la durée tombe entre (FFH - TIM) cycles plus un échantillon
// et (100H - TIM) cycles, selon l'instant de l'écriture dans le cycle. Marge : 3 % et 25 µs (sondage).
static void minuterie(const char *nom, volatile u16 *reg, u16 bit, u16 ctl, u16 tim) {
  u32 haut = (u32)((256u - tim) * 226757ull * (1u << ctl) / 10000u);
  u32 bas = (u32)(((255u - tim) * (1ull << ctl) + 1u) * 226757ull / 10000u), mesure, marge = haut / 33 + 25;
  MCIRE_ = 0x07FF;
  *reg = (u16)((ctl << 8) | tim);
  mesure = attend_bit(bit);
  bm_verifie(nom, haut, (mesure + marge >= bas && mesure <= haut + marge) ? haut : mesure);
}

// attente de `us` microsecondes de temps émulé (FRT ramené au temps émulé)
static void attend_us(u32 us) {
  u32 t = 0, cible = (u32)(((unsigned long long)us * (unsigned long long)bm_phi_hz()) / 8000000ull);
  u16 av = frc(), tt;
  while (bm_tics_vers_reels(t) < cible) { tt = frc(); t += (u16)(tt - av); av = tt; }
}

// Une tranche jouée et suivie par MSLC (100408H) : CA (bits 10-7) = nombre d'échantillons lus depuis SA,
// par pas de 4096 ; SGC (bits 6-5) = état de l'enveloppe (0 attaque, 1 décroissance 1, 2 décroissance 2,
// 3 relâchement). Tranche 0 : PCM 16 bits en 10000H, boucle normale 0 à FFFFH, hauteur 1 (44 100
// échantillons par seconde), attaque instantanée (AR = 31), D1R = 0, sortie coupée (DISDL = 0).
static void tranche(void) {
  volatile u16 *t = (volatile u16 *)0x25B00000;
  u32 i, v;
  for (i = 0; i < 16; i++) t[i] = 0;
  t[0] = (u16)((1u << 5) | 0x1);                               // LPCTL = 1 (boucle normale), SA[19:16] = 1
  t[1] = 0x0000; t[2] = 0x0000; t[3] = 0xFFFF;                 // SA[15:0], LSA, LEA
  t[4] = 0x001F;                                               // AR = 31, D1R = D2R = 0
  t[5] = 0x001F;                                               // RR = 31, DL = 0
  t[8] = 0x0000;                                               // OCT = 0, FNS = 0
  t[0] = (u16)(t[0] | 0x1800);                                 // KYONB = 1, KYONEX = 1
  attend_us(2000);
  SREG(0x408) = 0x0000;                                        // MSLC = 0
  v = SREG(0x408);
  // DL = 0 : le niveau 0 atteint DL dès la décroissance 1, qui passe aussitôt en décroissance 2 (MiSTer,
  // SCSP.sv, et Mednafen comparent EG[9:5] à DL ; le manuel ne dit pas ce cas)
  bm_verifie("TRANCHE ETAT APRES ATTAQUE", 2, (v >> 5) & 3);
  attend_us(140000 - 2000);                                    // 6174 échantillons : CA = 1
  bm_verifie("TRANCHE CA A 140 MS", 1, (SREG(0x408) >> 7) & 15);
  attend_us(330000 - 140000);                                  // 14 553 échantillons : CA = 3
  bm_verifie("TRANCHE CA A 330 MS", 3, (SREG(0x408) >> 7) & 15);
  t[0] = (u16)((t[0] & ~0x0800) | 0x1000);                     // KYONB = 0, KYONEX = 1 : relâchement
  attend_us(2000);
  bm_verifie("TRANCHE ETAT RELACHEMENT", 3, (SREG(0x408) >> 5) & 3);
  for (i = 0; i < 16; i++) t[i] = 0;
}

// DMA du SCSP (100412H à 100416H, formats de Mednafen) : 16 mots entre la mémoire du son et les
// coefficients du DSP (COEF, 100700H, bits 15-3) ; DGATE remplit de zéros. Attente de la fin : DEXE à 0.
static void dma_scsp(u32 mem, u32 reg, u32 mots, int dir, int gate) {
  u32 i;
  SREG(0x412) = (u16)(mem & 0xFFFE);
  SREG(0x414) = (u16)(((mem >> 16) & 0xF) << 12 | (reg & 0xFFE));
  SREG(0x416) = (u16)((gate << 14) | (dir << 13) | (1u << 12) | ((mots * 2) & 0xFFE));
  for (i = 0; i < 1000000; i++) if (!(SREG(0x416) & 0x1000)) break;
}
static void dma(void) {
  u32 i, ok;
  for (i = 0; i < 16; i++) REG16(0x25A30000 + i * 2) = (u16)(0x1238 + i * 0x0418);
  for (i = 0; i < 16; i++) REG16(0x25B00700 + i * 2) = 0;
  MCIRE_ = 0x07FF;
  dma_scsp(0x30000, 0x700, 16, 0, 0);
  bm_verifie("DMA DEXE A ZERO A LA FIN", 0, SREG(0x416) & 0x1000);
  bm_verifie("DMA FIN : MCIPD BIT 4", 0x10, MCIPD_ & 0x10);       // Mednafen : SCIPD et MCIPD bit 4
  MCIRE_ = 0x07FF;
  for (ok = 0, i = 0; i < 16; i++) ok += (REG16(0x25B00700 + i * 2) & 0xFFF8) == ((0x1238 + i * 0x0418) & 0xFFF8);
  bm_verifie("DMA MEMOIRE VERS COEF", 16, ok);
  for (i = 0; i < 16; i++) REG16(0x25A31000 + i * 2) = 0xFFFF;
  dma_scsp(0x31000, 0x700, 16, 1, 0);
  for (ok = 0, i = 0; i < 16; i++) ok += (REG16(0x25A31000 + i * 2) & 0xFFF8) == ((0x1238 + i * 0x0418) & 0xFFF8);
  bm_verifie("DMA COEF VERS MEMOIRE", 16, ok);
  for (i = 0; i < 16; i++) REG16(0x25A32000 + i * 2) = 0x5555;
  dma_scsp(0x32000, 0x700, 16, 1, 1);
  for (ok = 0, i = 0; i < 16; i++) ok += REG16(0x25A32000 + i * 2) == 0;
  bm_verifie("DMA DGATE REMPLIT DE ZEROS", 16, ok);
  bm_verifie("DMA DGATE SOURCE INTACTE", 0x1238 & 0xFFF8, REG16(0x25B00700) & 0xFFF8);
  for (i = 0; i < 16; i++) REG16(0x25B00700 + i * 2) = 0;
}

// Le 68000 reçoit-il l'interruption du SCSP ? Petit programme 68000 en mémoire du son : boucle qui
// compte en 1000H, gestionnaire de l'autovecteur de niveau 6 qui compte en 1004H et efface SCIPD par SCIRE.
// La minuterie A (bit 6) est reliée au niveau 6 par SCILV0-2 (bit 6 : 0, 1, 1) et permise par SCIEB.
static void smpc_cmd(u8 c) {
  while (REG8(0x20100063) & 1) {}
  REG8(0x20100063) = 1; REG8(0x2010001F) = c;
  while (REG8(0x20100063) & 1) {}
}
static void it_68000(void) {
  static const u16 boucle[] = {0x46FC, 0x2000, 0x52B8, 0x1000, 0x60FA};
  static const u16 gest[] = {0x52B8, 0x1004, 0x33FC, 0x0040, 0x0010, 0x0422, 0x4E73};
  u32 i, n1, n2;
  bm_ref("SCSP 68000");
  smpc_cmd(0x07);                                              // SNDOFF
  for (i = 0; i < 0x2000; i += 4) REG32(0x25A00000 + i) = 0;
  REG32(0x25A00000) = 0x0007F000;                              // SSP
  REG32(0x25A00004) = 0x00000400;                              // PC
  REG32(0x25A00078) = 0x00000500;                              // autovecteur de niveau 6
  for (i = 0; i < sizeof boucle / 2; i++) REG16(0x25A00400 + i * 2) = boucle[i];
  for (i = 0; i < sizeof gest / 2; i++) REG16(0x25A00500 + i * 2) = gest[i];
  SCIRE_ = 0x07FF; SCIEB_ = 0x0040;
  SREG(0x424) = 0x00; SREG(0x426) = 0x40; SREG(0x428) = 0x40; // SCILV0, SCILV1, SCILV2
  smpc_cmd(0x06);                                              // SNDON
  attend_us(20000);
  n1 = REG32(0x25A01000);
  bm_verifie("68000 EN MARCHE", 1, (u32)(n1 != 0));
  TIMA_ = 0x00F0;
  attend_us(5000);
  n2 = REG32(0x25A01004);
  bm_verifie("68000 INTERRUPTION NIVEAU 6", 1, (u32)(n2 >= 1));
  bm_verifie("68000 SCIPD EFFACE PAR LUI", 0, SCIPD_ & 0x40);
  smpc_cmd(0x07);
  SCIEB_ = 0; SCIRE_ = 0x07FF;
  SREG(0x426) = 0; SREG(0x428) = 0;
}

// Débit du 68000 sur le bus du son : un programme du 68000 (scsp_debit.h, écrit par tests/scsp-bus/debit.py)
// règle des voix qui lisent la mémoire et un programme du DSP qui y lit, puis tourne sans fin sur une
// suite d'accès (lectures ou écritures de la mémoire, lectures de registre) et compte ses tours en 1000H.
// Le SH-2 compte les tours faits en 20 ms (FRT) : cycles du 68000 (11,2896 MHz) par tour. Attendu :
// SCSP.sv et FX68K du cœur MiSTer simulés (le manuel, ST-077-R2 3.2, donne l'ordre de priorité du
// générateur, du DSP, du DMA, du processeur principal et du 68000, pas la durée des accès), plus les deux
// cycles de rafraîchissement par échantillon du manuel, que MiSTer ne réserve pas (calculé par le 68000 et
// l'arbitre de Kronos seuls, égaux à MiSTer sans cette réserve ; voir tests/scsp-bus/debit.py).
// Marge : 1 % (horloge du son rapportée à celle du SH-2).
static void debit_68000(const DebitSon *d) {
  volatile u16 *t = (volatile u16 *)0x25B00000;
  u32 i, c1, c2, t1 = 0, dt = 0;
  u16 av, tt;
  unsigned long long cyc;
  smpc_cmd(0x07);                                              // SNDOFF
  // départ propre : programme du DSP effacé (le pilote du son du BIOS en laisse un qui lit la mémoire),
  // voix relâchées au plus vite (RR = 31) et éteintes
  for (i = 0; i < 128 * 4; i++) REG16(0x25B00800 + i * 2) = 0;
  SREG(0x402) = 0;
  for (i = 0; i < 32; i++) { t[i * 16 + 5] = 0x001F; t[i * 16] = 0; }
  t[0] = 0x1000;
  attend_us(5000);
  for (i = 0; i < 0x2000; i += 4) REG32(0x25A00000 + i) = 0;
  for (i = 0; i < 0x800; i += 2) REG16(0x25A10000 + i) = (u16)i;
  REG32(0x25A00000) = 0x0007F000;                              // SSP
  REG32(0x25A00004) = 0x00000400;                              // PC
  for (i = 0; i < d->mots; i++) REG16(0x25A00400 + i * 2) = d->prog[i];
  smpc_cmd(0x06);                                              // SNDON
  attend_us(30000);                                            // voix, DSP et boucle lancés
  c1 = REG32(0x25A01000);
  av = frc();
  while (bm_tics_vers_reels(dt) < (u32)(20000ull * bm_phi_hz() / 8000000ull)) { tt = frc(); dt += (u16)(tt - av); av = tt; }
  (void)t1;
  c2 = REG32(0x25A01000);
  smpc_cmd(0x07);                                              // SNDOFF
  cyc = (unsigned long long)bm_tics_vers_reels(dt) * 8ull * 11289600ull / bm_phi_hz();
  {
    const u32 n = c2 - c1, mes = n ? (u32)(cyc * 1000ull / n) : 0, marge = d->cycles_x1000 / 100;
    bm_verifie(d->nom, d->cycles_x1000, (mes + marge >= d->cycles_x1000 && mes <= d->cycles_x1000 + marge) ? d->cycles_x1000 : mes);
  }
  // voix au repos (KYONB = 0, KYONEX), programme du DSP effacé, tampon du DSP en 0
  for (i = 0; i < 32; i++) t[i * 16] = 0;
  t[0] = 0x1000;
  for (i = 0; i < 128 * 4; i++) REG16(0x25B00800 + i * 2) = 0;
  SREG(0x402) = 0;
}

void tests_scsp(void) {
  static const u32 adr[4] = {0x00000, 0x12344, 0x40000, 0x7FFFC};
  u32 i;
  bm_section("SCSP");
  bm_ref("SCSP ST-077");
  REG8(0x20100063) = 1; REG8(0x2010001F) = 0x07;            // SNDOFF : le 68000 s'arrête
  while (REG8(0x20100063) & 1) {}
  // mémoire du son (512 Ko) : écriture et relecture en 32 bits, en 16 bits et en 8 bits
  for (i = 0; i < 4; i++) SON(adr[i]) = 0xA5000000u | (i << 16) | 0x5AC3u;
  for (i = 0; i < 4; i++) bm_verifie("SON 32 BITS", 0xA5000000u | (i << 16) | 0x5AC3u, SON(adr[i]));
  REG16(0x25A00102) = 0x1357;
  bm_verifie("SON 16 BITS", 0x1357, REG16(0x25A00102));
  REG8(0x25A00203) = 0x9B;
  bm_verifie("SON 8 BITS", 0x9B, REG8(0x25A00203));
  bm_verifie("SON 8 BITS VOISIN INTACT", 0x00009B, REG32(0x25A00200) & 0xFF00FF);
  // minuteries A et B : le drapeau de MCIPD (bits 6 et 7) monte au bout de (FFH - TIM) cycles
  TCR_ = 0;
  minuterie("MINUTERIE A TIM F0 CTL 0", &TIMA_, 0x0040, 0, 0xF0);
  minuterie("MINUTERIE A TIM 80 CTL 0", &TIMA_, 0x0040, 0, 0x80);
  minuterie("MINUTERIE A TIM FE CTL 3", &TIMA_, 0x0040, 3, 0xFE);
  minuterie("MINUTERIE A TIM F8 CTL 7", &TIMA_, 0x0040, 7, 0xF8);
  minuterie("MINUTERIE B TIM E0 CTL 1", &TIMB_, 0x0080, 1, 0xE0);
  minuterie("MINUTERIE C TIM C0 CTL 2", &TIMC_, 0x0100, 2, 0xC0);
  // côté 68000 (arrêté) : SCIPD voit les mêmes demandes (bit 6, minuterie A), effacées par SCIRE ;
  // le bit 5 de SCIPD s'écrit à 1 (demande manuelle) ; SCIEB se relit
  SCIRE_ = 0x07FF;
  TIMA_ = 0x00F0;
  attend_bit(0x0040);
  bm_verifie("SCIPD MINUTERIE A", 0x40, SCIPD_ & 0x40);
  SCIRE_ = 0x0040;
  bm_verifie("SCIRE EFFACE MINUTERIE A", 0, SCIPD_ & 0x40);
  SCIPD_ = 0x0020;
  bm_verifie("SCIPD DEMANDE MANUELLE", 0x20, SCIPD_ & 0x20);
  SCIRE_ = 0x07FF;
  SCIEB_ = 0x0155;
  bm_verifie("SCIEB RELU", 0x0155, SCIEB_ & 0x07FF);
  SCIEB_ = 0;
  // MCIRE remet le drapeau à 0
  MCIRE_ = 0x0040;
  bm_verifie("MCIRE EFFACE LE DRAPEAU A", 0, (u32)(MCIPD_ & 0x0040));
  MCIRE_ = 0x07FF;
  // demande d'interruption vers le SH-2 : avec MCIEB bit 6, la minuterie A met à 1 le bit 6 (Sound
  // Request) de l'état des interruptions du SCU (IST, ST-097) ; masquée dans IMS, elle ne part pas
  {
    u32 ims = REG32(0x25FE00A0);
    REG32(0x25FE00A0) = ims | 0x40;
    REG32(0x25FE00A4) = ~0x40u;                                // efface IST bit 6
    SREG(0x42A) = 0x0040;                                      // MCIEB : minuterie A
    MCIRE_ = 0x07FF;
    TIMA_ = 0x00F0;
    attend_bit(0x0040);
    for (i = 0; i < 1000; i++) {}
    bm_verifie("SCU IST SOUND REQUEST", 0x40, REG32(0x25FE00A4) & 0x40);
    SREG(0x42A) = 0;
    MCIRE_ = 0x07FF;
    REG32(0x25FE00A4) = ~0x40u;
    bm_verifie("SCU IST SANS MCIEB", 0, REG32(0x25FE00A4) & 0x40);
    REG32(0x25FE00A0) = ims;
  }
  // bit 10 de MCIPD : un échantillon (22,7 µs) ; il remonte au plus un échantillon après son effacement
  MCIRE_ = 0x0400;
  {
    u32 d = attend_bit(0x0400);
    bm_verifie("MCIPD UN ECHANTILLON", 23, d <= 23 + 10 ? 23 : d);
  }
  MCIRE_ = 0x07FF;
  // MIDI (100404H, octet haut) sans appareil branché : entrée vide (MIEMP, bit 8) et sortie vide (MOEMP,
  // bit 11) ; un octet envoyé dans MOBUF (100406H) part au rythme du MIDI (31 250 bit/s, 320 µs) et la
  // sortie redevient vide (drapeaux de Mednafen, scsp.h)
  bm_ref("SCSP MIDI");
  bm_verifie("MIDI REPOS MIEMP ET MOEMP", 0x09, (SREG(0x404) >> 8) & 0x1F);
  SREG(0x406) = 0x00F8;
  attend_us(5000);
  bm_verifie("MIDI SORTIE VIDEE", 0x09, (SREG(0x404) >> 8) & 0x1F);
  bm_ref("SCSP ST-077");
  tranche();
  // registres du DSP (COEF 100700H, MADRS 100780H) en mots longs : bus du SCSP sur 16 bits, un mot long
  // fait deux accès mot (Mednafen, scsp.inc ; MiSTer SCSP.sv). 32 MADRS jusqu'à 1007BEH (MASA sur 5 bits),
  // pas de miroir en 1007A0H. Tunnel B1 écrit ces registres par mots longs et les relit.
  REG32(0x25B00700) = 0x7FF84000u;
  bm_verifie("DSP COEF EN MOT LONG", 0x7FF84000u, REG32(0x25B00700));
  bm_verifie("DSP COEF MOT LU EN MOT", 0x4000, REG16(0x25B00702));
  REG16(0x25B00780) = 0x1234; REG16(0x25B007A0) = 0x5678;
  bm_verifie("DSP MADRS 00 ET 10 DISTINCTS", 0x12345678u, ((u32)REG16(0x25B00780) << 16) | REG16(0x25B007A0));
  REG32(0x25B007BC) = 0x9ABCDEF0u;
  bm_verifie("DSP MADRS 1E-1F EN MOT LONG", 0x9ABCDEF0u, REG32(0x25B007BC));
  bm_verifie("DSP MADRS OCTET", 0xDE, REG8(0x25B007BE));
  REG32(0x25B00700) = 0; REG32(0x25B00780) = 0; REG16(0x25B007A0) = 0; REG32(0x25B007BC) = 0;
  dma();
  it_68000();
  bm_ref("SCSP 68000 DUREES");
  for (i = 0; i < sizeof debits_son / sizeof debits_son[0]; i++) debit_68000(&debits_son[i]);
  tests_scsp_tranches();
}
