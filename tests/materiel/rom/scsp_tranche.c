// SCSP : sortie des tranches vue du SH-2. Le DSP du SCSP recopie à chaque échantillon les piles de
// mélange MIXS0 et MIXS1 dans EFREG0 et EFREG1 (100EC0H, 100EC2H), que le SH-2 relit : une tranche y
// envoie son échantillon (ISEL, IMXL), après enveloppe, atténuation TL et modulations. Une onde
// constante (4000H) donne le gain de la tranche ; une rampe (échantillon = rang) donne sa position.
//
// Attendus : le manuel (ST-077) pour le sens des registres, les rapports de TL (table 4.18), la hauteur
// (2^OCT x (1 + FNS / 1024), table 4.20), les boucles (table 4.14), les fréquences du LFO (table 4.21)
// et le décalage d'adresse de la FM (table 4.17). Le manuel ne donne ni les durées de l'enveloppe ni
// les valeurs exactes : elles viennent du modèle de Mednafen (scsp.inc : RunEG, GetALFO, GetPLFO,
// RunLFO, calcul du volume), que suit aussi SCSP.sv de MiSTer (mêmes pas d'enveloppe, départ de
// l'attaque à 280H), recalculé ici sur le SH-2.
#include "banc.h"

#define SREG(a)   REG16(0x25B00000 + (a))
#define EFREG0    REG16(0x25B00EC0)
#define EFREG1    REG16(0x25B00EC2)
#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)

#define ONDE_DC    0x20000          // 4096 échantillons de 4000H
#define ONDE_RAMPE 0x40000          // 32768 échantillons : rang (0 à 7FFFH)
#define ONDE_8B    0x60000          // 4096 octets de 40H (PCM 8 bits)

static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }

// temps émulé en µs depuis `*av` (FRT à φ/8, rythme de l'émulateur corrigé), cumulé dans *t
static u32 tics_us(u32 t) { return (u32)(((unsigned long long)bm_tics_vers_reels(t) * 8000000ull) / (unsigned long long)bm_phi_hz()); }
static void attend_us(u32 us) {
  u32 t = 0, cible = (u32)(((unsigned long long)us * (unsigned long long)bm_phi_hz()) / 8000000ull);
  u16 av = frc(), tt;
  while (bm_tics_vers_reels(t) < cible) { tt = frc(); t += (u16)(tt - av); av = tt; }
}

static volatile u16 *tr(int n) { return (volatile u16 *)(0x25B00000 + n * 0x20); }

static void dsp_vers_efreg(void) {
  u32 i, p;
  for (i = 0; i < 128 * 4; i++) REG16(0x25B00800 + i * 2) = 0;
  REG16(0x25B00700) = 0x7FF8;                         // COEF0 = 0FFFH (13 bits, 4095/4096)
  // mot 1 = bits 47-32 (XSEL 47, YSEL 46-45, IRA 43-38), mot 2 = bits 31-16 (EWT 28, EWA 27-24, ZERO 17)
  for (p = 0; p < 2; p++) {
    u32 b = 0x25B00800 + p * 16;
    // pas 2p : IRA = 20H + p (MIXSp), XSEL = 1 (INPUTS), YSEL = 1 (COEF[0]), ZERO = 1
    REG16(b + 2) = (u16)((1u << 15) | (1u << 13) | ((0x20u + p) << 6));
    REG16(b + 4) = (u16)(1u << 1);
    // pas 2p + 1 : EWT, EWA = p : EFREGp = sortie du décaleur (produit du pas précédent)
    REG16(b + 8 + 4) = (u16)((1u << 12) | (p << 8));
  }
}

static void tranches_a_zero(void) {
  u32 i;
  for (i = 0; i < 32 * 16; i++) REG16(0x25B00000 + i * 2) = 0;
}

// ---- Modèle (Mednafen) ----------------------------------------------------------------------------
static s32 sx(u32 v, int bits) { return (s32)(v << (32 - bits)) >> (32 - bits); }
// échantillon après le volume (vlevel = enveloppe + TL x 4 + ALFO, borné à 3FFH)
static s32 volume(s32 e, u32 v) {
  if (v > 0x3FF) v = 0x3FF;
  return (s32)(s16)(((s16)e * (s32)((v & 0x3F) ^ 0x7F)) >> ((v >> 6) + 7));
}
// échantillon -> EFREG (IMXL = 7, puis le programme du DSP ci-dessus)
static u16 vers_efreg(s32 e) {
  s32 inputs = sx(((u32)(e << 4) & 0xFFFFF) << 4, 24);
  s32 sft = (s32)(((long long)0x0FFF * inputs) >> 12), sh = sx((u32)sft & 0x3FFFFFF, 26);
  if (sh > 0x7FFFFF) sh = 0x7FFFFF;
  if (sh < -0x800000) sh = -0x800000;
  return (u16)((sh & 0xFFFFFF) >> 8);
}
static u16 gain(u32 v) { return vers_efreg(volume(0x4000, v)); }

enum { ATT, D1, D2, REL };
struct eg { u32 phase, niveau, taux[4], dl, ks, lpslnk; };
static void eg_pas(struct eg *g, u32 sc) {
  u32 cache = g->niveau, brut = g->taux[g->phase], taux = brut + g->ks > 0x1F ? 0x1F : brut + g->ks;
  u32 wbt = (0x18 - (taux < 0x18 ? taux : 0x18)) >> 1, adj = (taux < 0x18) & taux;
  u32 xc = (sc ^ (sc - 1)) & (sc ^ 1);
  int horloge = (((xc | (xc >> adj)) >> (wbt + adj)) & 1) && brut;
  if (g->phase == ATT && brut + g->ks >= 0x20) horloge = 0;
  if (horloge) {
    u32 em = taux < 0x18 ? 0x18 : taux > 0x1E ? 0x1E : taux;
    u32 srac = ((0x20 - em) >> 1) + (em & 1 & (sc >> (wbt + 1)));
    s32 base = g->phase == ATT ? (s32)~cache : 16, n = (s32)cache + (base >> srac);
    g->niveau = n > 0x3FF ? 0x3FF : n < 0 ? 0 : (u32)n;
  }
  if (g->phase == D1) { if ((cache >> 5) == g->dl) g->phase = D2; }
  else if (g->phase == ATT) { if (!g->lpslnk && cache == 0) g->phase = D1; }
}
// échantillons jusqu'à ce que la sortie (onde constante, TL = 0) vaille `cible` ; *fin : niveau atteint
static u32 eg_duree(struct eg *g, u16 cible, u32 max) {
  u32 n;
  for (n = 1; n < max; n++) {
    eg_pas(g, n);
    if (gain(g->niveau) == cible) return n;
  }
  return max;
}

// ---- Mesures --------------------------------------------------------------------------------------
// µs jusqu'à EFREG0 == cible (au plus `max_us`)
static u32 attend_efreg(u16 cible, u32 max_us) {
  u32 t = 0, lim = (u32)(((unsigned long long)max_us * (unsigned long long)bm_phi_hz()) / 8000000ull);
  u16 av = frc(), tt;
  while (EFREG0 != cible) { tt = frc(); t += (u16)(tt - av); av = tt; if (bm_tics_vers_reels(t) > lim) break; }
  return tics_us(t);
}
// durée comparée à 5 % + 1 ms près
static void verifie_duree(const char *nom, u32 attendu_us, u32 mesure_us) {
  u32 marge = attendu_us / 20 + 1000;
  bm_verifie(nom, attendu_us / 100, (mesure_us + marge >= attendu_us && mesure_us <= attendu_us + marge) ? attendu_us / 100 : mesure_us / 100);
}
static u32 ech_vers_us(u32 n) { return (u32)(((unsigned long long)n * 1000000ull) / 44100ull); }
// position (rampe) relue -> rang (gain de 7FH / 80H puis 4095 / 4096)
static s32 rang(s32 diff) { return (s32)(((long long)diff * 128 * 4096) / (127 * 4095)); }

static void cle(volatile u16 *t, int on) {
  t[0] = (u16)((t[0] & ~0x1800) | (on ? 0x1800 : 0x1000));
}
static void relache_tout(void) {
  u32 i;
  for (i = 0; i < 32; i++) tr(i)[0] = (u16)(tr(i)[0] & ~0x0800);
  tr(0)[0] = (u16)(tr(0)[0] | 0x1000);
  attend_us(3000);
  tranches_a_zero();
}

// tranche n : onde à `onde` (LPCTL normal sur [lsa, lea]), entrée MIXS isel au niveau 7, sortie coupée
static void prepare(int n, u32 onde, u16 lsa, u16 lea, u16 eg1, u16 eg2, u16 isel) {
  volatile u16 *t = tr(n);
  u32 i;
  for (i = 0; i < 16; i++) t[i] = 0;
  t[0] = (u16)((1u << 5) | ((onde >> 16) & 0xF));
  t[1] = (u16)(onde & 0xFFFF);
  t[2] = lsa; t[3] = lea;
  t[4] = eg1; t[5] = eg2;
  t[10] = (u16)((isel << 3) | 7);
}

static void tl_et_sources(void) {
  static const u8 tls[6] = {0x01, 0x04, 0x08, 0x10, 0x40, 0x80};
  static const char *noms[6] = {"TL 01", "TL 04", "TL 08", "TL 10 MOITIE", "TL 40 SEIZIEME", "TL 80"};
  volatile u16 *t = tr(0);
  u32 i;
  bm_ref("SCSP 4.18");
  prepare(0, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 0);   // AR = 31, KRS = F, RR = 31
  cle(t, 1);
  attend_us(3000);
  bm_verifie("TL 00 ONDE 4000", gain(0), EFREG0);
  for (i = 0; i < 6; i++) { t[6] = tls[i]; attend_us(1000); bm_verifie(noms[i], gain(tls[i] << 2), EFREG0); }
  t[6] = 0x0140;                                       // SDIR = 1 : enveloppe et TL ignorés
  attend_us(1000);
  bm_ref("SCSP SDIR");
  bm_verifie("SDIR SANS TL", vers_efreg(0x4000), EFREG0);
  t[6] = 0;
  bm_ref("SCSP 4.26");
  t[10] = 6;                                           // IMXL = 6 : moitié
  attend_us(1000);
  bm_verifie("IMXL 6", vers_efreg(volume(0x4000, 0) >> 1), EFREG0);
  t[10] = 7;
  bm_ref("SCSP SBCTL");
  t[0] = (u16)(t[0] | (1u << 9));                      // SBCTL = 1 : bits 14-0 inversés
  attend_us(1000);
  bm_verifie("SBCTL 1", vers_efreg(volume(0x4000 ^ 0x7FFF, 0)), EFREG0);
  t[0] = (u16)((t[0] & ~(3u << 9)) | (2u << 9));       // SBCTL = 2 : bit 15 inversé
  attend_us(1000);
  bm_verifie("SBCTL 2", vers_efreg(volume((s16)(0x4000 ^ 0x8000), 0)), EFREG0);
  t[0] = (u16)((t[0] & ~(3u << 9)) | (2u << 7));       // SBCTL = 0, SSCTL = 2 : données nulles
  attend_us(1000);
  bm_ref("SCSP 4.12");
  bm_verifie("SSCTL 2 DONNEES NULLES", 0, EFREG0);
  t[0] = (u16)(t[0] & ~(3u << 7));
  // deux tranches dans MIXS0 : somme
  bm_ref("SCSP MIXS");
  prepare(1, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 0);
  tr(1)[6] = 0x10;
  cle(tr(1), 1);
  attend_us(2000);
  bm_verifie("MIXS SOMME DE DEUX", vers_efreg(volume(0x4000, 0) + volume(0x4000, 0x40)), EFREG0);
  relache_tout();
  // PCM 8 bits : octet 40H -> 4000H
  bm_ref("SCSP 4.13");
  prepare(0, ONDE_8B, 0, 4095, 0x001F, 0x3C1F, 0);
  t[0] = (u16)(t[0] | 0x10);
  cle(t, 1);
  attend_us(2000);
  bm_verifie("PCM 8 BITS", gain(0), EFREG0);
  relache_tout();
}

static void enveloppe(void) {
  volatile u16 *t = tr(0);
  struct eg g;
  u32 n, m;
  bm_ref("SCSP EG");
  // attaque AR = 10H depuis 280H jusqu'au plein volume
  prepare(0, ONDE_DC, 0, 4095, 0x0010, 0x3C1F, 0);
  g.phase = ATT; g.niveau = 0x280; g.taux[ATT] = 0x10; g.taux[D1] = 0; g.taux[D2] = 0; g.taux[REL] = 0x1F;
  g.dl = 0; g.ks = 0; g.lpslnk = 0;
  n = eg_duree(&g, gain(0), 100000);
  cle(t, 1);
  m = attend_efreg(gain(0), 500000);
  verifie_duree("EG ATTAQUE AR 10 (X100 US)", ech_vers_us(n), m);
  relache_tout();
  // EGHOLD : sortie pleine pendant l'attaque ; sans lui, presque nulle au départ (280H). AR = 2 : un pas
  // toutes les 4096 échantillons, au plus un pas en 2 ms (280H - 28H) selon la phase du compteur
  prepare(0, ONDE_DC, 0, 4095, 0x0002, 0x3C1F, 0);
  cle(t, 1);
  attend_us(2000);
  {
    u16 v = EFREG0;
    bm_verifie("EG ATTAQUE LENTE AU DEPART 280", gain(0x280), v == gain(0x258) ? gain(0x280) : v);
  }
  relache_tout();
  prepare(0, ONDE_DC, 0, 4095, 0x0028, 0x3C1F, 0);   // EGHOLD (bit 5)
  cle(t, 1);
  attend_us(2000);
  bm_verifie("EGHOLD PLEIN PENDANT L'ATTAQUE", gain(0), EFREG0);
  relache_tout();
  // KRS = 4, OCT = 0 : taux + 4 (AR 10H joué comme 14H)
  prepare(0, ONDE_DC, 0, 4095, 0x0010, 0x101F, 0);   // KRS = 4
  g.phase = ATT; g.niveau = 0x280; g.taux[ATT] = 0x10; g.ks = 4;
  n = eg_duree(&g, gain(0), 100000);
  cle(t, 1);
  m = attend_efreg(gain(0), 500000);
  verifie_duree("EG KRS 4 (X100 US)", ech_vers_us(n), m);
  relache_tout();
  // décroissance 1 (D1R = 14H) jusqu'à DL = 8, puis D2R = 0 : palier
  prepare(0, ONDE_DC, 0, 4095, (u16)((0x14 << 6) | 0x1F), (u16)(0x3C1F | (8 << 5)), 0);
  g.phase = ATT; g.niveau = 0; g.taux[ATT] = 0x1F; g.taux[D1] = 0x14; g.taux[D2] = 0; g.dl = 8; g.ks = 0;
  for (n = 1; n < 200000 && g.phase != D2; n++) eg_pas(&g, n);
  for (m = 0; m < 64; m++) eg_pas(&g, n + m);
  {
    u16 palier = gain(g.niveau);
    struct eg h = {ATT, 0, {0x1F, 0x14, 0, 0x1F}, 8, 0, 0};
    u32 n2 = eg_duree(&h, palier, 200000);
    cle(t, 1);
    m = attend_efreg(palier, 1000000);
    verifie_duree("EG D1R 14 JUSQU'A DL 8 (X100 US)", ech_vers_us(n2), m);
    attend_us(20000);
    bm_verifie("EG PALIER DL 8", palier, EFREG0);
    // relâchement RR = 16H depuis le palier jusqu'au silence
    h.phase = REL; h.taux[REL] = 0x16;
    t[5] = (u16)(0x3C00 | (8 << 5) | 0x16);
    n2 = eg_duree(&h, 0, 200000);
    cle(t, 0);
    m = attend_efreg(0, 1000000);
    verifie_duree("EG RELACHEMENT RR 16 (X100 US)", ech_vers_us(n2), m);
  }
  relache_tout();
}

// Toutes les vitesses d'enveloppe (1 à 1FH, KRS coupé) pour chaque phase : niveau lu N échantillons
// après la clé (ou après son relâchement), comparé aux niveaux du modèle entre N - d et N + d. N : moment
// où le modèle atteint 8 (attaque depuis 280H) ou le milieu de la course (1F0H pour D1R jusqu'à DL = 1FH,
// 200H pour D2R après un D1 immédiat et pour RR depuis le plein volume), entre 0,5 ms et 0,5 s ;
// d = 5 % + 9 échantillons + l'écart le plus long entre deux pas du taux (la phase du compteur
// d'échantillons du SCSP à la clé est inconnue). Le banc ne sépare pas de leurs voisines les attaques
// de 18H à 1FH (finies en moins de 3 ms), les taux 1 et 2 (trop lents pour 0,5 s), ni 1EH de 1FH en
// décroissance (identiques dans le modèle : pas borné à 1EH).
static void eg_init(struct eg *g, u32 phase, u32 r) {
  g->phase = phase == REL ? REL : ATT;
  g->niveau = phase == REL ? 0 : 0x280;                // clé : 280H (AR + KRS < 20H)
  g->taux[ATT] = phase == ATT ? r : 0x1F;
  g->taux[D1] = phase == D1 ? r : phase == D2 ? 0x1F : 0;
  g->taux[D2] = phase == D2 ? r : 0;
  g->taux[REL] = phase == REL ? r : 0x1F;
  g->dl = phase == D1 ? 0x1F : 0; g->ks = 0; g->lpslnk = 0;
}
static void eg_vitesse(const char *nom, u32 phase, u32 r) {
  volatile u16 *t = tr(0);
  struct eg g;
  u32 wbt = (0x18 - (r < 0x18 ? r : 0x18)) >> 1, per = 3u << wbt, n, d, k, ga = 0, gb, gn = 0, v, lo, hi;
  u32 mi = phase == ATT ? 8 : phase == D1 ? 0x1F0 : 0x200;
  u16 eg1 = (u16)((phase == ATT ? r : 0x1F) | (phase == D1 ? r << 6 : phase == D2 ? (0x1Fu << 6) | (r << 11) : 0));
  u16 eg2 = (u16)(0x3C00 | ((phase == D1 ? 0x1Fu : 0u) << 5) | (phase == REL ? r : 0x1F));
  eg_init(&g, phase, r);
  for (n = 1; n < 22050; n++) {
    eg_pas(&g, n);
    if (phase == ATT ? g.niveau <= mi : (g.phase != ATT && g.niveau >= mi)) break;
  }
  if (n < 22) n = 22;
  d = n / 20 + 9 + per;
  eg_init(&g, phase, r);
  if (n <= d) ga = gain(g.niveau);
  for (k = 1; k <= n + d; k++) {
    eg_pas(&g, k);
    if (k + d == n) ga = gain(g.niveau);
    if (k == n) gn = gain(g.niveau);
  }
  gb = gain(g.niveau);
  prepare(0, ONDE_DC, 0, 4095, eg1, eg2, 0);
  cle(t, 1);
  if (phase == REL) { attend_us(3000); cle(t, 0); }
  attend_us(ech_vers_us(n));
  v = EFREG0;
  lo = ga < gb ? ga : gb; hi = ga < gb ? gb : ga;      // EFREG positif ici : ordre des valeurs
  bm_verifie(nom, gn, (v >= lo && v <= hi) ? gn : v);
  relache_tout();
}
static void enveloppe_vitesses(void) {
  static const char *ph[4] = {"EG AR ", "EG D1R ", "EG D2R ", "EG RR "};
  static const char hex[] = "0123456789ABCDEF";
  char nom[16];
  u32 p, r, i;
  bm_ref("SCSP EG");
  for (p = 0; p < 4; p++)
    for (r = 1; r < 32; r++) {
      for (i = 0; ph[p][i]; i++) nom[i] = ph[p][i];
      nom[i++] = hex[r >> 4]; nom[i++] = hex[r & 15]; nom[i] = 0;
      eg_vitesse(nom, p, r);
    }
}

// Bruit (SSCTL = 1, Mednafen) : échantillon = octet bas d'un registre à décalage de 17 bits mis dans
// l'octet haut, registre avancé d'un pas par tranche (32 par échantillon). La tranche 1 lit donc le
// registre décalé d'un pas de plus que la tranche 0 : son octet = celui de la tranche 0 décalé d'un bit.
static void bruit(void) {
  static u16 tab[256];
  u32 b, k, dans = 0, suite = 0, diff = 0;
  u16 av = 0;
  bm_ref("SCSP 4.12");
  for (b = 0; b < 256; b++) tab[b] = vers_efreg(volume((s16)(b << 8), 0));
  prepare(0, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 0);
  prepare(1, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 1);
  tr(0)[0] = (u16)(tr(0)[0] | (1u << 7));
  tr(1)[0] = (u16)(tr(1)[0] | (1u << 7) | 0x0800);
  cle(tr(0), 1);
  attend_us(5000);
  for (k = 0; k < 64; k++) {
    u16 e0 = EFREG0, e1 = EFREG1;
    u32 b0 = 256, b1 = 256;
    for (b = 0; b < 256; b++) { if (tab[b] == e0) b0 = b; if (tab[b] == e1) b1 = b; }
    if (b0 < 256 && b1 < 256) dans++;
    if (b0 < 256 && b1 < 256 && (b1 & 0x7F) == (b0 >> 1)) suite++;
    if (e0 != av) diff++;
    av = e0;
    attend_us(200);
  }
  bm_verifie("BRUIT OCTET HAUT SEUL", 64, dans);
  bm_verifie("BRUIT VARIE", 1, diff >= 48);
  bm_verifie("BRUIT TRANCHE 1 DECALEE", 1, suite >= 56);
  relache_tout();
}

// hauteur : avance de la rampe en 20 ms (882 échantillons à OCT = 0, FNS = 0)
static void hauteur(void) {
  static const u16 pitch[4] = {0x0000, 0x0800, 0x7800, 0x0200};
  static const u32 rapport[4] = {1024, 2048, 512, 1536};
  static const char *noms[4] = {"HAUTEUR OCT 0", "HAUTEUR OCT 1", "HAUTEUR OCT -1", "HAUTEUR FNS 200"};
  volatile u16 *t = tr(0);
  u32 i;
  bm_ref("SCSP 4.20");
  for (i = 0; i < 4; i++) {
    u32 a, b, att = (882 * rapport[i]) / 1024, d;
    prepare(0, ONDE_RAMPE, 0, 0x7FFF, 0x001F, 0x3C1F, 0);
    t[8] = pitch[i];
    cle(t, 1);
    attend_us(2000);
    a = EFREG0; attend_us(20000); b = EFREG0;
    d = (u32)rang((s32)(b - a));
    bm_verifie(noms[i], att, (d + att / 50 + 2 >= att && d <= att + att / 50 + 2) ? att : d);
    relache_tout();
  }
}

// boucles sur [1000H, 1400H] (1024 échantillons, 23 ms par passage) : positions relevées toutes les
// 0,5 ms (22 échantillons) pendant 60 ms ; sens et bornes
static void boucles(void) {
  static const char *noms[4] = {"BOUCLE 0 ARRET", "BOUCLE 1 NORMALE", "BOUCLE 2 INVERSE", "BOUCLE 3 ALTERNEE"};
  volatile u16 *t = tr(0);
  u32 mode;
  bm_ref("SCSP 4.14");
  for (mode = 0; mode < 4; mode++) {
    u32 k, avant = 0, arriere = 0, dehors = 0, zero = 0;
    s32 p, q = -1;
    prepare(0, ONDE_RAMPE, 0x1000, 0x1400, 0x001F, 0x3C1F, 0);
    t[0] = (u16)((t[0] & ~0x60) | (mode << 5));
    cle(t, 1);
    attend_us(140000);                                // entrée dans la boucle (4096 échantillons : 93 ms), fin à 5120 (116 ms)
    for (k = 0; k < 120; k++) {
      p = rang((s32)EFREG0);
      if (p == 0) zero++;
      else if (p < 0x1000 - 2 || p > 0x1400 + 2) dehors++;
      if (q >= 0 && p != q) {
        s32 d = p - q;
        if (d > 0 && d < 60) avant++;
        else if (d < 0 && d > -60) arriere++;
      }
      q = p;
      attend_us(500);
    }
    if (mode == 0) bm_verifie(noms[0], 120, zero);   // fin de boucle atteinte : plus de lecture
    else {
      u32 att = mode == 1 ? 1 : mode == 2 ? 2 : 3, obt;
      obt = dehors ? 0x100 + dehors : (avant > 20 ? 1 : 0) | (arriere > 20 ? 2 : 0);
      bm_verifie(noms[mode], att, obt);               // 1 : en avant, 2 : en arrière, 3 : les deux
    }
    relache_tout();
  }
}

// LFO d'amplitude en créneau (ALFOWS = 1), ALFOS = 4, LFOF = 14H : 7168 échantillons par période
// (Mednafen : ((8 - (LFOF & 3)) << 7 >> (LFOF >> 2)) - 4 = 28 échantillons par pas, 256 pas ; table
// 4.21 : 6,15 Hz) ; niveaux gain(0) et gain(FEH >> 3)
static void lfo(void) {
  volatile u16 *t = tr(0);
  u32 k, haut = 0, fronts = 0, t0 = 0, t1 = 0, tt = 0;
  u16 h = gain(0), b = gain(0xFE >> 3), v, pr = 0, mini = 0xFFFF;
  u16 av, x;
  bm_ref("SCSP 4.21");
  prepare(0, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 0);
  t[9] = (u16)((0x14 << 10) | (1u << 3) | 4);
  cle(t, 1);
  attend_us(2000);
  av = frc();
  for (k = 0; k < 4000; k++) {                         // 400 ms, toutes les 100 µs
    v = EFREG0;
    if (v == h) haut++;
    if (v < mini) mini = v;
    if (k && v == h && pr != h) { if (!fronts) t0 = tt; t1 = tt; fronts++; }
    pr = v;
    attend_us(100);
    x = frc(); tt += (u16)(x - av); av = x;
  }
  bm_verifie("ALFO CRENEAU HAUT", 1, haut > 100);
  bm_verifie("ALFO CRENEAU BAS ALFOS 4", b, mini);
  {
    u32 att = ech_vers_us(7168), per = fronts > 1 ? tics_us(t1 - t0) / (fronts - 1) : 0;
    verifie_duree("ALFO PERIODE LFOF 14 (X100 US)", att, per);
  }
  relache_tout();
  // LFO de hauteur en créneau (PLFOWS = 1), PLFOS = 7, LFOF = 10H (174 ms par demi-période) : LFORE
  // relâché au départ des tranches, compteur parti de 0, première moitié à +7EH : hauteur x (1 + 126 /
  // 1024) ; écart avec une tranche sans LFO en 20 ms : 882 x 126 / 1024 = 108 échantillons
  bm_ref("SCSP 4.24");
  prepare(0, ONDE_RAMPE, 0, 0x7FFF, 0x001F, 0x3C1F, 0);
  prepare(1, ONDE_RAMPE, 0, 0x7FFF, 0x001F, 0x3C1F, 1);
  t[9] = (u16)(0x8000 | (0x10 << 10) | (1u << 8) | (7u << 5));
  attend_us(1000);
  t[9] = (u16)((0x10 << 10) | (1u << 8) | (7u << 5));
  t[0] = (u16)(t[0] | 0x0800);
  tr(1)[0] = (u16)(tr(1)[0] | 0x1800);                 // KYONEX : les deux partent ensemble
  attend_us(2000);
  {
    s32 d0 = (s32)EFREG0 - (s32)EFREG1, d1;
    u32 d, att = (882 * 126) / 1024;
    attend_us(20000);
    d1 = (s32)EFREG0 - (s32)EFREG1;
    d = (u32)rang(d1 - d0);
    bm_verifie("PLFO CRENEAU PLFOS 7", att, (d + att / 10 + 2 >= att && d <= att + att / 10 + 2) ? att : d);
  }
  relache_tout();
}

// FM : tranche 2 (onde constante, hors MIXS) module la tranche 0 (rampe) par MDXSL = MDYSL = 22H
// (tranche 2 de la génération précédente, table 4.16) ; la tranche 1 joue la même rampe sans
// modulation. Décalage = (X + Y) >> (16 - MDL) (table 4.17 : MDL = AH, ±1024 à pleine échelle) :
// 2 x 3F80H >> 6 = 508 échantillons.
static void fm(void) {
  static const u8 mdl[3] = {0x4, 0x9, 0xA};
  static const char *noms[3] = {"FM MDL 4 SANS EFFET", "FM MDL 9", "FM MDL A"};
  u32 i;
  bm_ref("SCSP 4.17");
  for (i = 0; i < 3; i++) {
    s32 e = volume(0x4000, 0), att = mdl[i] <= 4 ? 0 : (((2 * e) << 6) >> (16 - mdl[i])) >> 6, d;
    prepare(2, ONDE_DC, 0, 4095, 0x001F, 0x3C1F, 0);
    tr(2)[10] = 0;                                     // IMXL = 0 : hors MIXS
    prepare(0, ONDE_RAMPE, 0, 0x7FFF, 0x001F, 0x3C1F, 0);
    prepare(1, ONDE_RAMPE, 0, 0x7FFF, 0x001F, 0x3C1F, 1);
    tr(0)[7] = (u16)((mdl[i] << 12) | (0x22 << 6) | 0x22);
    tr(2)[0] = (u16)(tr(2)[0] | 0x0800);
    tr(0)[0] = (u16)(tr(0)[0] | 0x0800);
    tr(1)[0] = (u16)(tr(1)[0] | 0x1800);
    attend_us(5000);
    d = rang((s32)EFREG0 - (s32)EFREG1);
    bm_verifie(noms[i], (u32)att, (d + 3 >= att && d <= att + 3) ? (u32)att : (u32)d);
    relache_tout();
  }
}

void tests_scsp_tranches(void) {
  u32 i;
  bm_section("SCSP TRANCHES");
  for (i = 0; i < 4096; i++) REG16(0x25A00000 + ONDE_DC + i * 2) = 0x4000;
  for (i = 0; i < 32768; i++) REG16(0x25A00000 + ONDE_RAMPE + i * 2) = (u16)i;
  for (i = 0; i < 4096; i++) REG8(0x25A00000 + ONDE_8B + i) = 0x40;
  tranches_a_zero();
  dsp_vers_efreg();
  tl_et_sources();
  enveloppe();
  enveloppe_vitesses();
  bruit();
  hauteur();
  boucles();
  lfo();
  fm();
  for (i = 0; i < 128 * 4; i++) REG16(0x25B00800 + i * 2) = 0;
}
