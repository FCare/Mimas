// Banc des cycles de bus du 68000 : le cœur de Kronos (Moira, réglé comme dans Kronos) contre
// FX68K, le 68000 du cœur MiSTer simulé (mister/valide).
//
// Pour chaque test de la suite SingleStepTests/680x0, FX68K a relevé chaque cycle de bus de
// l'instruction (fichier .bus : début, fin, lecture ou écriture, UDS/LDS, FC, adresse). Le cœur
// exécute la même instruction ; on compare l'état d'arrivée (fichier .fx), la durée et chaque
// cycle de bus, date comprise. Avec --attente N (et les résultats de FX68K obtenus avec
// FX_ATTENTE=N), chaque cycle de bus est allongé de 0 à N cycles d'attente (DTACK retardé),
// tirés de (numéro du test, rang de l'accès) par la même formule des deux côtés.
//
//   bus_banc <dossier des .bin> <résultats de FX68K> [--attente N] [--fichier NOM] [--detail N]
//
// Dernière ligne : empreinte de tous les résultats du cœur.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <dirent.h>
#include <string>
#include <vector>
#include "m68kbus.h"

enum { R_D0, R_A0 = 8, R_USP = 15, R_SSP, R_SR, R_PC, NREG };
struct Octet { uint32_t adr; uint8_t val; };
struct Test {
  char nom[64];
  uint32_t dep[NREG]; uint16_t pre[2]; int ndep; Octet mdep[64];
  uint32_t arr[NREG]; int narr; Octet marr[64];
  uint32_t duree; uint16_t lectures, ecritures;
};
static const uint8_t *lire(const uint8_t *p, Test *t) {
  uint16_t n; int i;
  memcpy(t->nom, p, 64); p += 64;
  memcpy(t->dep, p, 4 * NREG); p += 4 * NREG;
  memcpy(t->pre, p, 4); p += 4;
  memcpy(&n, p, 2); p += 2; t->ndep = n;
  for (i = 0; i < n; i++, p += 5) if (i < 64) { memcpy(&t->mdep[i].adr, p, 4); t->mdep[i].val = p[4]; }
  memcpy(t->arr, p, 4 * NREG); p += 4 * NREG;
  memcpy(&n, p, 2); p += 2; t->narr = n;
  for (i = 0; i < n; i++, p += 5) if (i < 64) { memcpy(&t->marr[i].adr, p, 4); t->marr[i].val = p[4]; }
  memcpy(&t->duree, p, 4); memcpy(&t->lectures, p + 4, 2); memcpy(&t->ecritures, p + 6, 2); p += 8;
  if (t->ndep > 64) t->ndep = 64;
  if (t->narr > 64) t->narr = 64;
  return p;
}
struct Ref { int valide; uint32_t r[NREG]; uint32_t duree; std::vector<Octet> m; };
static const uint8_t *lire_fx(const uint8_t *p, Ref *x) {
  uint16_t n;
  x->valide = *p++;
  memcpy(x->r, p, 4 * NREG); p += 4 * NREG;
  memcpy(&x->duree, p, 4); p += 4;
  memcpy(&n, p, 2); p += 2;
  x->m.clear();
  for (int j = 0; j < n; j++, p += 5) { Octet o; memcpy(&o.adr, p, 4); o.val = p[4]; x->m.push_back(o); }
  return p;
}
struct Bus { int debut, fin; uint8_t sorte; uint32_t adr; };
static const uint8_t *lire_bus(const uint8_t *p, std::vector<Bus> *v) {
  const int n = *p++;
  v->clear();
  for (int j = 0; j < n; j++) {
    Bus b; int16_t d, e;
    memcpy(&d, p, 2); memcpy(&e, p + 2, 2); b.sorte = p[4]; memcpy(&b.adr, p + 5, 4); p += 9;
    b.debut = d; b.fin = e; v->push_back(b);
  }
  return p;
}

// Le test attend-il une erreur d'adresse d'après la suite (PC final = vecteur 3) ?
static int erreur_adresse(const Test *t) {
  uint32_t vec = 0; int trouve = 0;
  if (t->dep[R_SSP] - t->arr[R_SSP] == 14) return 1;
  for (int i = 0; i < t->ndep; i++) if (t->mdep[i].adr >= 12 && t->mdep[i].adr < 16) { vec |= (uint32_t)t->mdep[i].val << ((15 - t->mdep[i].adr) * 8); trouve++; }
  return trouve == 4 && t->arr[R_PC] == vec;
}

int attente_de(long k, int j, int nmax) {   // la même formule que mister/valide.cpp
  uint64_t h = (uint64_t)k * 0x9E3779B97F4A7C15ull + (uint64_t)j * 0xBF58476D1CE4E5B9ull;
  h ^= h >> 31; h *= 0x94D049BB133111EBull; h ^= h >> 29;
  return (int)(h % (uint64_t)(nmax + 1));
}

// --- le cœur, branché sur une mémoire de 16 Mo ---
static uint8_t *ram;
static std::vector<uint32_t> touche;
static std::vector<Bus> vus;
static int attente_max; static long test_k;
static long t_base;          // date du début de l'instruction (cycles du cœur)

static int acces(uint32_t a, int ecriture, int taille, int fc) {
  // Appelé au début de chaque cycle de bus ; rend les cycles d'attente.
  if (taille & M68KBUS_SUITE_RMW) {   // écriture de TAS : le cycle de lecture se prolonge
    if (!vus.empty()) vus.back().fin = (int)(M68kBusNow() - t_base) + 3;
    return 0;
  }
  Bus b;
  b.debut = (int)(M68kBusNow() - t_base);
  b.adr = a & 0xFFFFFE;
  b.sorte = (uint8_t)((ecriture ? 1 : 0) | (fc << 3));
  if (taille == 2) b.sorte |= 6; else b.sorte |= (a & 1) ? 4 : 2;
  // FX_ATTENTE donne la date de DTACK (wd cycles après AS) ; le 68000 ne la regarde qu'à la fin
  // de S4, un cycle après AS : wd - 1 états d'attente.
  const int wd = attente_max ? attente_de(test_k, (int)vus.size(), attente_max) : 0;
  const int w = wd > 0 ? wd - 1 : 0;
  b.fin = b.debut + 3 + w;
  vus.push_back(b);
  return w;
}
extern "C" {
static uint32_t lit8(uint32_t a) { return ram[a & 0xFFFFFF]; }
static uint32_t lit16(uint32_t a) { return (uint32_t)ram[a & 0xFFFFFF] << 8 | ram[(a + 1) & 0xFFFFFF]; }
static void ecrit8(uint32_t a, uint32_t v) { a &= 0xFFFFFF; touche.push_back(a); ram[a] = (uint8_t)v; }
static void ecrit16(uint32_t a, uint32_t v) { ecrit8(a, v >> 8); ecrit8(a + 1, v); }
}

static uint64_t mel(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); h *= 0xBF58476D1CE4E5B9ull; return h ^ (h >> 29); }

int main(int argc, char **argv) {
  const char *dossier = nullptr, *dfx = nullptr, *seul = nullptr;
  int detail = 5;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--attente")) attente_max = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--fichier")) seul = argv[++i];
    else if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
    else if (!dossier) dossier = argv[i];
    else dfx = argv[i];
  }
  if (!dossier || !dfx) { fprintf(stderr, "usage : bus_banc <tests> <resultats FX68K> [--attente N]\n"); return 2; }
  ram = (uint8_t *)calloc(1, 0x1000000);
  M68kBusInit(lit8, lit16, ecrit8, ecrit16);
  M68kBusSetHook(acces);
  struct dirent **liste;
  const int nf = scandir(dossier, &liste, nullptr, alphasort);
  unsigned long tot[7] = { 0 };
  uint64_t empreinte = 0;
  printf("Banc des cycles de bus du 68000 : coeur de Kronos contre FX68K%s\n", attente_max ? " (avec etats d'attente)" : "");
  printf("%-12s %7s %8s %8s %8s %8s %8s\n", "instruction", "tests", "conforme", "etat", "duree", "bus", "err.adr");
  for (int fi = 0; fi < nf; fi++) {
    const char *nomf = liste[fi]->d_name; const size_t l = strlen(nomf);
    if (l < 5 || strcmp(nomf + l - 4, ".bin")) continue;
    const std::string nom(nomf, l - 4);
    if (seul && nom != seul) continue;
    auto charger = [](const std::string &c, std::vector<uint8_t> &b) {
      FILE *f = fopen(c.c_str(), "rb"); if (!f) return false;
      fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET);
      b.resize((size_t)n); const bool ok = fread(b.data(), 1, (size_t)n, f) == (size_t)n; fclose(f); return ok;
    };
    std::vector<uint8_t> buf, bfx, bbus;
    if (!charger(std::string(dossier) + "/" + nomf, buf)) continue;
    if (!charger(std::string(dfx) + "/" + nom + ".fx", bfx) || !charger(std::string(dfx) + "/" + nom + ".bus", bbus)) {
      fprintf(stderr, "resultats de FX68K absents pour %s\n", nom.c_str()); return 2;
    }
    uint32_t n; memcpy(&n, buf.data(), 4);
    const uint8_t *p = buf.data() + 4, *pfx = bfx.data(), *pbus = bbus.data();
    unsigned long c[6] = { 0 }; int montres = 0;   // 4 : jugés d'après la suite
    static Test t; Ref x; std::vector<Bus> attendu;
    for (uint32_t k = 0; k < n; k++) {
      p = lire(p, &t); pfx = lire_fx(pfx, &x); pbus = lire_bus(pbus, &attendu);
      // Erreur d'adresse : FX68K commence un cycle de bus (AS) sans UDS ni LDS ; aucun accès
      // n'a lieu (le cœur ne le signale pas) : on l'ôte de la trace attendue.
      { std::vector<Bus> v; for (const Bus &b : attendu) if (b.sorte & 6) v.push_back(b); attendu.swap(v); }
      if (!x.valide) continue;
      int ae = t.dep[R_SSP] - x.r[R_SSP] == 14;
      // La suite voit une erreur d'adresse sur la dernière écriture, le banc FX68K non : il
      // arrête l'instruction au décodage de la suivante, avant cette écriture (voir LISEZMOI).
      // La suite fait alors foi pour l'état et la durée ; pas de trace de bus à comparer.
      int selon_suite = 0;
      if (!ae && x.r[R_PC] != t.arr[R_PC] && erreur_adresse(&t)) {
        selon_suite = ae = 1;
        memcpy(x.r, t.arr, sizeof x.r); x.duree = t.duree;
        x.m.clear(); for (int j = 0; j < t.narr; j++) x.m.push_back(t.marr[j]);
      }
      // état de départ
      for (int j = 0; j < t.ndep; j++) { ram[t.mdep[j].adr & 0xFFFFFF] = t.mdep[j].val; touche.push_back(t.mdep[j].adr & 0xFFFFFF); }
      for (int j = 0; j < 4; j++) { const uint32_t a = (t.dep[R_PC] + (uint32_t)j) & 0xFFFFFF; ram[a] = (uint8_t)(t.pre[j >> 1] >> ((j & 1) ? 0 : 8)); touche.push_back(a); }
      M68kBusState s; memset(&s, 0, sizeof s);
      memcpy(s.d, t.dep, 32); memcpy(s.a, t.dep + 8, 28);
      s.usp = t.dep[R_USP]; s.ssp = t.dep[R_SSP]; s.sr = (uint16_t)t.dep[R_SR]; s.pc = t.dep[R_PC];
      s.ird = t.pre[0]; s.irc = t.pre[1];
      M68kBusSetState(&s);
      vus.clear(); test_k = k; t_base = M68kBusNow() + 1;
      const long t0 = M68kBusNow();
      M68kBusStep();
      const long duree = M68kBusNow() - t0;
      M68kBusGetState(&s);
      uint32_t r[NREG];
      memcpy(r, s.d, 32); memcpy(r + 8, s.a, 28); r[R_USP] = s.usp; r[R_SSP] = s.ssp; r[R_SR] = s.sr; r[R_PC] = s.pc;
      // comparaison
      int m_etat = 0, m_duree = 0, m_bus = 0;
      for (int j = 0; j < NREG; j++) if (j != R_SR && r[j] != x.r[j]) m_etat = 1;
      if ((r[R_SR] ^ x.r[R_SR]) & 0xA71F) m_etat = 1;
      for (const Octet &o : x.m) if (ram[o.adr & 0xFFFFFF] != o.val) m_etat = 1;
      if ((uint32_t)duree != x.duree) m_duree = 1;
      int premier = -1;
      if (selon_suite) { c[4]++; attendu = vus; }
      if (vus.size() != attendu.size()) { m_bus = 1; premier = (int)std::min(vus.size(), attendu.size()); }
      for (size_t j = 0; j < vus.size() && j < attendu.size(); j++) {
        const Bus &a = vus[j], &b = attendu[j];
        if (a.debut != b.debut || a.fin != b.fin || a.adr != (b.adr & 0xFFFFFE) || a.sorte != b.sorte) { m_bus = 1; premier = (int)j; break; }
      }
      for (int j = 0; j < NREG; j++) empreinte = mel(empreinte, r[j]);
      empreinte = mel(empreinte, (uint64_t)duree);
      for (const Bus &a : vus) empreinte = mel(empreinte, (uint64_t)a.debut << 40 | (uint64_t)a.sorte << 32 | a.adr);
      if (ae) c[5]++;
      if (ae && getenv("BANC_AE_LISTE")) {   // mise au point : une ligne par erreur d'adresse
        printf("AE %s %s SR %04X pre %04X %04X", m_etat || m_duree || m_bus ? "KO" : "ok", t.nom, t.dep[R_SR] & 0xFFFF, t.pre[0], t.pre[1]);
        for (int j = 8; j < 15; j++) printf(" A%d=%08X", j - 8, t.dep[j]);
        printf(" SSP=%08X\n", t.dep[R_SSP]);
      }
      if (!m_etat && !m_duree && !m_bus) c[0]++;
      else if (m_etat) c[1]++;
      else if (m_duree) c[2]++;
      else c[3]++;
      if ((m_etat || m_duree || m_bus) && montres < detail) {
        montres++;
        printf("  %s (SR %04X)%s :%s%s%s duree %ld (FX %u)\n", t.nom, t.dep[R_SR] & 0xFFFF, ae ? " [erreur d'adresse]" : "", m_etat ? " ETAT" : "", m_duree ? " DUREE" : "", m_bus ? " BUS" : "", duree, x.duree);
        if (m_etat) {
          for (int j = 0; j < NREG; j++) if (r[j] != x.r[j]) printf("    r%d %08X (FX %08X, depart %08X)\n", j, r[j], x.r[j], t.dep[j]);
          for (const Octet &o : x.m) if (ram[o.adr & 0xFFFFFF] != o.val) printf("    [%06X] %02X (FX %02X)\n", o.adr, ram[o.adr & 0xFFFFFF], o.val);
        }
        if (m_bus || m_duree) {
          for (size_t j = 0; j < std::max(vus.size(), attendu.size()); j++) {
            printf("    %c ", (int)j == premier ? '>' : ' ');
            if (j < vus.size()) printf("coeur %3d-%3d %c%c%c fc%d %06X", vus[j].debut, vus[j].fin, vus[j].sorte & 1 ? 'w' : 'r', vus[j].sorte & 2 ? 'U' : '-', vus[j].sorte & 4 ? 'L' : '-', vus[j].sorte >> 3, vus[j].adr); else printf("%34s", "");
            if (j < attendu.size()) printf("   FX %3d-%3d %c%c%c fc%d %06X", attendu[j].debut, attendu[j].fin, attendu[j].sorte & 1 ? 'w' : 'r', attendu[j].sorte & 2 ? 'U' : '-', attendu[j].sorte & 4 ? 'L' : '-', attendu[j].sorte >> 3, attendu[j].adr);
            printf("\n");
          }
        }
      }
      for (uint32_t a : touche) ram[a] = 0;
      touche.clear();
    }
    printf("%-12s %7u %8lu %8lu %8lu %8lu %8lu\n", nom.c_str(), n, c[0], c[1], c[2], c[3], c[5]);
    fflush(stdout);
    tot[6] += n; for (int j = 0; j < 6; j++) tot[j] += c[j];
  }
  printf("%-12s %7lu %8lu %8lu %8lu %8lu %8lu\n", "TOTAL", tot[6], tot[0], tot[1], tot[2], tot[3], tot[5]);
  printf("dont %lu erreurs d'adresse jugees d'apres la suite (faute apres le decodage de l'instruction suivante : etat et duree).\n", tot[4]);
  printf("conforme : etat, duree et chaque cycle de bus (date, sens, UDS/LDS, FC, adresse) identiques a FX68K.\n");
  printf("\n%016llX\n", (unsigned long long)empreinte);
  return 0;
}
