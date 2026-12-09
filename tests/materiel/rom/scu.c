// SCU (ST-097-R5) vue du programme, dans la machine entière : minuterie 0 comptée sur les débuts de
// HBLANK depuis la fin du retour vertical (T0C), minuterie 1 relancée à chaque ligne (T1S), drapeaux
// d'état IST (bits 3 et 4) avec les interruptions masquées (IMS). Ligne relue au VCNT du VDP2.
#include "banc.h"

#define T0C   REG32(0x25FE0090)
#define T1S   REG32(0x25FE0094)
#define T1MD  REG32(0x25FE0098)
#define IMS   REG32(0x25FE00A0)
#define IST   REG32(0x25FE00A4)
#define TVSTAT REG16(0x25F80004)
#define VCNT  REG16(0x25F8000A)
#define EXTEN REG16(0x25F80002)

static u32 ligne_du_drapeau(u32 bit) {
  u32 i;
  IST = ~bit;
  for (i = 0; i < 4000000; i++) if (IST & bit) break;
  (void)EXTEN;                                    // la lecture d'EXTEN fige HCNT et VCNT (comme rom/registres.c)
  return VCNT & 0x3FF;
}

// DMA de la SCU (niveaux 0 à 2, ST-097 chapitre DMA) : registres DnR, DnW, DnC, DnAD, DnEN, DnMD aux
// adresses 25FE0000H + 20H x n ; départ par DnEN (facteur 7), fin vue sur IST (bits 11, 10, 9)
#define DMA(n, o) REG32(0x25FE0000 + (n) * 0x20 + (o))
static u32 dma_attend(int n) {
  static const u32 bit[3] = {0x800, 0x400, 0x200};
  u32 i;
  for (i = 0; i < 4000000; i++) if (IST & bit[n]) break;
  return (IST & bit[n]) ? 1 : 0;
}
// Registres du bus A et de la SCU (ST-097 3.7) : ASR0, ASR1 et AREF en écriture seule (relus 0 dans
// MiSTer, SCU.sv, et dans Mednafen, scu.inc ; on ne les écrit pas : le CD est sur CS2), RSEL en
// lecture et écriture sur son seul bit 0 (le BIOS le met à 1 : mémoire de travail haute en 4 Mbit x 2,
// on n'y écrit jamais 0), version de la SCU : 4 (MiSTer et Mednafen ; le manuel ne donne pas le nombre).
static void registres_bus(void) {
  u32 rsel = REG32(0x25FE00C4);
  bm_ref("SCU ST-097 3.7");
  bm_verifie("ASR0 RELU", 0, REG32(0x25FE00B0));
  bm_verifie("ASR1 RELU", 0, REG32(0x25FE00B4));
  bm_verifie("AREF RELU", 0, REG32(0x25FE00B8));
  bm_verifie("RSEL APRES LE BIOS", 1, rsel);
  REG32(0x25FE00C4) = 0xFFFFFFFF;
  bm_verifie("RSEL SEUL BIT 0", 1, REG32(0x25FE00C4));
  REG32(0x25FE00C4) = 1;
  bm_verifie("VERSION DE LA SCU", 4, REG32(0x25FE00C8));
}

// Interruption de la minuterie 0 reçue par le SH-2 (vecteur 43H, niveau 12) : IMS n'est qu'en écriture,
// on le pose en entier (tout masqué sauf la minuterie 0)
// Une interruption prise remet IMS à BFFFH (MiSTer et Mednafen) : chaque gestionnaire récrit IMS, comme
// les jeux. Une interruption déjà présentée au SH-2 pendant qu'il la masquait part la première quand le
// masque du SR baisse : les vecteurs 40H à 4DH reçoivent un gestionnaire qui ne fait que récrire IMS.
static volatile u32 t0_compte, t0_ligne, t0_autres;
static void __attribute__((interrupt_handler)) gest_t0(void) {
  (void)EXTEN;
  t0_ligne = VCNT & 0x3FF;
  t0_compte++;
  IMS = 0xBFFF & ~0x08u;
}
static void __attribute__((interrupt_handler)) gest_autre(void) {
  t0_autres++;
  IMS = 0xBFFF & ~0x08u;
}
static void it_minuterie0(void) {
  volatile u32 *vbr;
  u32 anc[14], sr, i;
  __asm__ volatile("stc vbr,%0" : "=r"(vbr));
  __asm__ volatile("stc sr,%0" : "=r"(sr));
  for (i = 0; i < 14; i++) { anc[i] = vbr[0x40 + i]; vbr[0x40 + i] = (u32)gest_autre; }
  bm_ref("SCU ST-097 IT");
  vbr[0x43] = (u32)gest_t0;
  t0_compte = 0; t0_ligne = 0xFFFF; t0_autres = 0;
  T0C = 60; T1MD = 1;
  IST = ~0x08u;
  IMS = 0xBFFF & ~0x08u;
  __asm__ volatile("ldc %0,sr" : : "r"((sr & ~0xF0u) | 0xB0u));
  for (i = 0; i < 4; i++) attente_vblank();
  __asm__ volatile("ldc %0,sr" : : "r"(sr | 0xF0u));
  IMS = 0xBFFF;
  T1MD = 0;
  for (i = 0; i < 14; i++) vbr[0x40 + i] = anc[i];
  __asm__ volatile("ldc %0,sr" : : "r"(sr));
  bm_verifie("IT MINUTERIE 0 RECUES", 1, t0_compte >= 3 && t0_compte <= 5);
  bm_releve("IT MINUTERIE 0 NOMBRE", t0_compte);
  bm_verifie("IT MINUTERIE 0 T0C 60 LIGNE 58", 58, (t0_ligne + 1 >= 58 && t0_ligne <= 59) ? 58 : t0_ligne);   // T0C - 2, comme T0 A LA LIGNE n   // à une ligne près, comme T0 A LA LIGNE n
}

// DMA lancé par un facteur (ST-097 2.4, exemple du niveau 0 à V-Blank-IN) : « After DMA has ended, DMA
// is activated each time the start factor set in step 5) occurs ». DxEN reste donc à 1 et le DMA repart à
// chaque V-Blank-IN, sans rien récrire, jusqu'à ce que le programme remette DxEN à 0 (SCU de MiSTer et
// Mednafen pareil). World Heroes Perfect règle ainsi une seule fois l'envoi de sa liste VDP1.
// Niveau 0, 16 octets de la RAM haute vers la VRAM du VDP2, adresses non mises à jour (D0MD = 0) ;
// la source change entre deux V-Blank-IN : la VRAM doit suivre, puis plus rien une fois D0EN à 0.
static void dma_facteur_repete(volatile u32 *src) {
  volatile u32 *dst = (volatile u32 *)0x25E72000;
  u32 i, fins = 0, suit = 0, arret;
  for (i = 0; i < 4; i++) { src[i] = 0x11110000u + i; dst[i] = 0; }
  DMA(0, 0x00) = (u32)src; DMA(0, 0x04) = (u32)dst; DMA(0, 0x08) = 16;
  DMA(0, 0x0C) = 0x101;
  DMA(0, 0x14) = 0;                           // facteur 0 : V-Blank-IN, ni RUP ni WUP
  attente_vblank();                           // partir juste après un V-Blank-IN
  IST = ~0x800u;
  DMA(0, 0x10) = 0x100;                       // validation seule
  for (i = 1; i <= 3; i++) {
    fins += dma_attend(0);                    // fin du DMA de ce V-Blank-IN
    IST = ~0x800u;
    suit += dst[0] == 0x11110000u * i;
    src[0] = 0x11110000u * (i + 1);           // le suivant doit recopier la nouvelle valeur
    attente_vblank();
  }
  DMA(0, 0x10) = 0;
  attente_vblank(); attente_vblank();
  arret = dst[0] == 0x11110000u * 4 || dst[0] == 0x11110000u * 3;   // au plus celui en cours, puis rien
  src[0] = 0x55555555u;
  attente_vblank(); attente_vblank();
  arret = arret && dst[0] != 0x55555555u;
  IST = ~0x800u;
  bm_verifie("DMA 0 V-BLANK-IN TROIS FINS", 3, fins);
  bm_verifie("DMA 0 V-BLANK-IN RECOPIE CHAQUE IMAGE", 3, suit);
  bm_verifie("DMA 0 ARRETE PAR D0EN A 0", 1, arret);
}


// Prise de l'interruption de fin de DMA (SH7604 5.4 : une interruption est acceptée à la fin de
// l'instruction en cours ; ST-097 : fin du niveau 0 = IST bit 11, niveau 5, vecteur 4BH). Le niveau 0
// envoie 256 octets de la RAM haute (zone sans cache) vers la VRAM du VDP2 ; douze instructions plus
// loin, le processeur écrit sur le bus B, ce qui l'arrête jusqu'à la fin du DMA (la SCU tient le bus C).
// Cache allumé, la suite est d'abord passée une fois sans DMA pour être dans le cache (sinon la lecture
// d'une instruction attend déjà le bus et l'interruption tombe juste après le départ).
// L'interruption doit tomber dans les quelques instructions qui suivent cette écriture : le gestionnaire
// relève le PC empilé. Kronos la prenait au début de sa tranche suivante, jusqu'à 128 cycles plus tard :
// le portage de Wipeout (libyaul) se figeait, la fin du DMA de la liste VDP1 tombant au milieu d'une
// lecture-écriture non protégée faite une centaine de cycles après la fin réelle.
static volatile u32 it_dma_pc;
void dma_it_suite(volatile u32 *d0en, volatile u32 *busb);
extern char dma_it_apres[] __asm__("_dma_it_apres");
extern char dma_it_fin[] __asm__("_dma_it_fin");
void gest_dma_pc(void);
__asm__(
  ".text\n"
  ".balign 4\n"
  ".global _gest_dma_pc\n"
  "_gest_dma_pc:\n"
  "  mov.l r0,@-r15\n"
  "  mov.l r1,@-r15\n"
  "  mov.l @(8,r15),r0\n"      // PC empilé par l'interruption
  "  mov.l 1f,r1\n"
  "  mov.l r0,@r1\n"
  "  mov.l 2f,r1\n"
  "  mov.l 3f,r0\n"
  "  mov.l r0,@r1\n"           // IMS : une interruption prise le remet à BFFFH, on le récrit
  "  mov.l @r15+,r1\n"
  "  mov.l @r15+,r0\n"
  "  rte\n"
  "  nop\n"
  ".balign 4\n"
  "1: .long _it_dma_pc\n"
  "2: .long 0x25FE00A0\n"
  "3: .long 0x0000B7FF\n"
  ".balign 4\n"
  ".global _dma_it_suite\n"
  "_dma_it_suite:\n"
  "  mov.w 4f,r0\n"
  "  mov.l r0,@r4\n"           // D0EN = 101H : départ
  "  nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n"
  "  mov.l r0,@r5\n"           // bus B : attend la fin du DMA
  ".global _dma_it_apres\n"
  "_dma_it_apres:\n"
  ".rept 96\n nop\n.endr\n"
  ".global _dma_it_fin\n"
  "_dma_it_fin:\n"
  "  rts\n"
  "  nop\n"
  "4: .word 0x0101\n"
  ".balign 4\n");
static void __attribute__((interrupt_handler)) gest_dma_autre(void) { IMS = 0xB7FF; }
static void it_fin_dma(volatile u32 *src) {
  volatile u32 *vbr;
  u32 anc[14], sr, i;
  s32 n;
  __asm__ volatile("stc vbr,%0" : "=r"(vbr));
  __asm__ volatile("stc sr,%0" : "=r"(sr));
  bm_ref("SH7604 5.4 / SCU ST-097 IT");
  // une interruption déjà présentée pendant que le SR la masquait part la première quand il baisse
  // (comme it_minuterie0) : vecteurs 40H à 4DH vers un gestionnaire qui récrit IMS, puis une attente
  for (i = 0; i < 14; i++) { anc[i] = vbr[0x40 + i]; vbr[0x40 + i] = (u32)gest_dma_autre; }
  vbr[0x4B] = (u32)gest_dma_pc;
  it_dma_pc = 0;
  for (i = 0; i < 64; i++) src[i] = 0xD11A0000u | i;
  IST = ~0x800u;
  DMA(0, 0x00) = 0x20000000u | (u32)src; DMA(0, 0x04) = 0x25E73000; DMA(0, 0x08) = 256;
  DMA(0, 0x0C) = 0x101; DMA(0, 0x14) = 7;
  IMS = 0xB7FF;                                   // seule la fin du niveau 0
  __asm__ volatile("ldc %0,sr" : : "r"(sr & ~0xF0u));
  {
    // cache allumé (le banc tourne cache éteint), vidé d'abord ; un premier passage sans DMA met la
    // suite dans le cache : seule l'écriture sur le bus B attend
    static volatile u32 leurre[2];
    REG8(0xFFFFFE92) = 0x10; REG8(0xFFFFFE92) = 0x01;
    dma_it_suite(&leurre[0], &leurre[1]);
  }
  for (i = 0; i < 2000; i++) __asm__ volatile("nop");
  dma_it_suite(&DMA(0, 0x10), (volatile u32 *)0x25E73400);
  for (i = 0; i < 2000; i++) __asm__ volatile("nop");
  REG8(0xFFFFFE92) = 0x00; REG8(0xFFFFFE92) = 0x10;   // cache éteint et vidé, comme avant
  __asm__ volatile("ldc %0,sr" : : "r"(sr | 0xF0u));
  DMA(0, 0x10) = 0;
  IMS = 0xBFFF;                                   // dma_scu remet ensuite son masque
  for (i = 0; i < 14; i++) vbr[0x40 + i] = anc[i];
  __asm__ volatile("ldc %0,sr" : : "r"(sr));
  IST = ~0x800u;
  n = it_dma_pc ? (s32)(it_dma_pc - (u32)dma_it_apres) / 2 : -1;   // instructions faites après l'écriture
  bm_releve("IT FIN DMA 0 INSTRUCTIONS APRES", (u32)n);
  bm_verifie("IT FIN DMA 0 PRISE", 1, it_dma_pc != 0);
  bm_verifie("IT FIN DMA 0 TOUT DE SUITE", 1, n >= 0 && n <= 4);
  (void)dma_it_fin;
}

static void dma_scu(void) {
  volatile u32 *src = (volatile u32 *)0x060F0000;
  volatile u32 *tab = (volatile u32 *)0x060F1000;
  u32 i, ok, ims = IMS;
  bm_ref("SCU ST-097 DMA");
  IMS = ims | 0xE00;
  for (i = 0; i < 64; i++) src[i] = 0xC0DE0000u | (i * 0x0101u);
  // niveau 0 : mémoire de travail haute vers la VRAM du VDP2 (bus B), 256 octets, écriture +2 par mot
  for (i = 0; i < 64; i++) REG32(0x25E70000 + i * 4) = 0;
  IST = ~0x800u;
  DMA(0, 0x00) = (u32)src; DMA(0, 0x04) = 0x25E70000; DMA(0, 0x08) = 256;
  DMA(0, 0x0C) = 0x101;                       // lecture +4, écriture +2
  DMA(0, 0x14) = 7;                           // mode direct, départ par D0EN
  DMA(0, 0x10) = 0x101;
  bm_verifie("DMA 0 FIN DANS IST", 1, dma_attend(0));
  for (ok = 0, i = 0; i < 64; i++) ok += REG32(0x25E70000 + i * 4) == src[i];
  bm_verifie("DMA 0 VERS LA VRAM DU VDP2", 64, ok);
  DMA(0, 0x10) = 0;
  // niveau 1 : vers la mémoire du son
  for (i = 0; i < 64; i++) REG32(0x25A40000 + i * 4) = 0;
  IST = ~0x400u;
  DMA(1, 0x00) = (u32)src; DMA(1, 0x04) = 0x25A40000; DMA(1, 0x08) = 256;
  DMA(1, 0x0C) = 0x101; DMA(1, 0x14) = 7; DMA(1, 0x10) = 0x101;
  bm_verifie("DMA 1 FIN DANS IST", 1, dma_attend(1));
  for (ok = 0, i = 0; i < 64; i++) ok += REG32(0x25A40000 + i * 4) == src[i];
  bm_verifie("DMA 1 VERS LE SON", 64, ok);
  DMA(1, 0x10) = 0;
  // niveau 2 en mode indirect : table de deux transferts (nombre, destination, source ; bit 31 de la
  // source du dernier) vers la VRAM du VDP2
  for (i = 0; i < 64; i++) REG32(0x25E71000 + i * 4) = 0;
  tab[0] = 64; tab[1] = 0x25E71000; tab[2] = (u32)src;
  tab[3] = 32; tab[4] = 0x25E71100; tab[5] = 0x80000000u | (u32)&src[32];
  IST = ~0x200u;
  DMA(2, 0x04) = (u32)tab;                    // en indirect, DnW porte l'adresse de la table
  DMA(2, 0x0C) = 0x101; DMA(2, 0x14) = 0x01000007; DMA(2, 0x10) = 0x101;
  bm_verifie("DMA 2 INDIRECT FIN DANS IST", 1, dma_attend(2));
  for (ok = 0, i = 0; i < 16; i++) ok += REG32(0x25E71000 + i * 4) == src[i];
  for (i = 0; i < 8; i++) ok += REG32(0x25E71100 + i * 4) == src[32 + i];
  bm_verifie("DMA 2 INDIRECT DEUX BLOCS", 24, ok);
  DMA(2, 0x10) = 0;
  dma_facteur_repete(src);
  it_fin_dma(src);
  IST = ~0xE00u;
  IMS = ims;
}

// Attentes du bus A (ST-097 3.7, ASR0 : moitié basse pour CS1, bits 4-7 A1NW, nombre d'attentes par accès
// normal, de 0 à 15 cycles). Lecture de mot dans CS1 (identifiant de la cartouche, 24FFFFFEH) : le bus A
// a 16 bits et une lecture du processeur y sort toujours deux mots (Mednafen, scu.inc ABusRW_DB, et MiSTer,
// 51,6 cycles pour un mot comme pour un mot long), donc 15 attentes allongent chaque lecture de 30 cycles.
// Mesure au FRT (φ/8) sur 64 lectures, A1NW = 0 puis 15 ; ASR0 remis à la valeur du BIOS (1FF01FF0H,
// MiSTer et Mednafen : registre en écriture seule).
static u32 lectures_cs1(u32 asr0) {
  volatile u16 *p = (volatile u16 *)0x24FFFFFE;
  u32 i, t0, t1;
  REG32(0x25FE00B0) = asr0;
  (void)*p;
  t0 = (u32)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
  for (i = 0; i < 64; i++) (void)*p;
  t1 = (u32)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
  return bm_tics_vers_reels((t1 - t0) & 0xFFFF);
}
static void attentes_bus_a(void) {
  u32 a, b, d;
  bm_ref("SCU ST-097 3.7");
  REG8(0xFFFFFE16) = 0;                            // FRT à φ/8
  a = lectures_cs1(0x1FF01F00);
  b = lectures_cs1(0x1FF01FF0);
  REG32(0x25FE00B0) = 0x1FF01FF0;
  d = b > a ? ((b - a) * 8 + 32) / 64 : 0;         // cycles de plus par lecture
  bm_releve("BUS A CS1 LECTURE 0 ATTENTE", (a * 8 + 32) / 64);
  bm_verifie("BUS A CS1 15 ATTENTES : +30", 30, (d + 4 >= 30 && d <= 34) ? 30 : d);
}

void tests_scu(void) {
  u32 ims = IMS, v, k;
  static const u16 cibles[3] = {40, 100, 200};
  bm_section("SCU DANS LA MACHINE");
  attentes_bus_a();
  bm_ref("SCU ST-097 TIMER");
  IMS = ims | 0x18;                               // minuteries masquées : seuls les drapeaux montent
  T1MD = 1;                                       // TENB : minuteries en service, T1 à chaque ligne
  // TENB remet la minuterie 0 à zéro à l'instant de l'écriture : attendre une sortie du retour vertical
  // (qui la remet à zéro aussi) pour que la première mesure parte d'une image entière
  attente_vblank(); while (TVSTAT & 8) {}
  for (k = 0; k < 3; k++) {
    T0C = cibles[k];
    attente_vblank();
    v = ligne_du_drapeau(0x08);
    // VCNT compte les lignes depuis le haut de l'affichage ; la minuterie 0 compte les HBLANK-IN depuis
    // V-Blank-OUT, qui arrive au début de la dernière ligne du retour vertical, et HBLANK-IN compte aussi
    // pendant le retour vertical : drapeau à la ligne T0C - 2 (MiSTer, VDP2.sv et SCU.sv, et Mednafen,
    // vdp2.cpp et scu.inc, d'accord ; le manuel ne le montre que par une figure) ; à une ligne près
    bm_verifie(k == 0 ? "T0 A LA LIGNE 40" : k == 1 ? "T0 A LA LIGNE 100" : "T0 A LA LIGNE 200",
               cibles[k] - 2, (v + 1 >= cibles[k] - 2 && v <= cibles[k] - 1) ? cibles[k] - 2 : v);
  }
  // minuterie 1 : son drapeau remonte à chaque ligne ; deux montées de suite sont sur des lignes voisines
  T1S = 100;
  attente_vblank();
  {
    u32 a = ligne_du_drapeau(0x10), b = ligne_du_drapeau(0x10);
    bm_verifie("T1 CHAQUE LIGNE", 1, (u32)(b == a + 1));
  }
  // T1MD bit 8 : la minuterie 1 ne part que sur la ligne où la minuterie 0 a atteint T0C
  T0C = 120;
  T1MD = 0x101;
  attente_vblank();
  v = ligne_du_drapeau(0x10);
  bm_verifie("T1 SUR LA LIGNE DE T0", 120, (v + 1 >= 120 && v <= 121) ? 120 : v);
  T1MD = 0;
  IST = ~0x18u;
  // drapeaux V-blank IN (bit 0), V-blank OUT (bit 1), H-blank IN (bit 2) : V-blank IN à l'entrée du retour
  // vertical (ligne 224, VBLANK de TVSTAT à 1), V-blank OUT à sa fin (VBLANK à 0), H-blank IN avec HBLANK
  bm_ref("SCU ST-097 IST");
  IMS = ims | 0x07;
  attente_vblank();
  v = ligne_du_drapeau(0x01);
  bm_verifie("VBI A LA LIGNE 224", 224, (v + 1 >= 224 && v <= 225) ? 224 : v);
  bm_verifie("VBI AVEC VBLANK", 8, TVSTAT & 8);
  ligne_du_drapeau(0x02);
  // V-Blank-OUT arrive au début de la dernière ligne, le drapeau VBLANK ne retombe qu'à la ligne 0 : il vaut
  // encore 1 (MiSTer et Mednafen d'accord ; le manuel ne dit rien du drapeau à cet instant)
  bm_verifie("VBO AVEC VBLANK ENCORE", 8, TVSTAT & 8);
  IST = ~0x04u;
  {
    u32 i, h = 0;
    for (i = 0; i < 4000000; i++) if (IST & 0x04) break;
    h = TVSTAT & 4;
    bm_verifie("HBI AVEC HBLANK", 4, h);
  }
  IST = ~0x07u;
  IMS = ims;
  dma_scu();
  registres_bus();
  it_minuterie0();
}
