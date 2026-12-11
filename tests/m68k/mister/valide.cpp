// Fait passer la suite SingleStepTests/680x0 au 68000 du cœur MiSTer (FX68K, tiré du
// microcode du vrai 68000), simulé par Verilator.
//
// Aucun état n'est forcé dans le processeur : chaque test part d'une remise à zéro, un petit
// programme charge les registres (MOVEM, MOVE USP), puis un RTE installe SR et PC et
// précharge les deux premiers mots, comme l'attend la suite. Le début et la fin de
// l'instruction testée sont repérés par le passage de IR dans IRD (début du décodage).
//
//   valide <dossier des .bin> <dossier des résultats> [--fichier NOM] [--detail N]
//
// Écrit <résultats>/<NOM>.fx : par test, un octet d'état (0 non passé, 1 passé), les 19
// registres d'arrivée, la durée, puis les octets écrits en mémoire (nombre, adresse, valeur).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <dirent.h>
#include <vector>
#include <string>
#include "Vfx68k.h"
#include "Vfx68k___024root.h"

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

// La suite attend-elle une erreur d'adresse (pile de 14 octets, ou PC final = vecteur 3) ?
static int erreur_adresse(const Test *t) {
  uint32_t vec = 0; int trouve = 0;
  if (t->dep[R_SSP] - t->arr[R_SSP] == 14) return 1;
  for (int i = 0; i < t->ndep; i++) if (t->mdep[i].adr >= 12 && t->mdep[i].adr < 16) { vec |= (uint32_t)t->mdep[i].val << ((15 - t->mdep[i].adr) * 8); trouve++; }
  return trouve == 4 && t->arr[R_PC] == vec;
}

static Vfx68k *top;
#define R (top->rootp)
static uint8_t *ram, *ombre;          // mémoire du test ; mémoire du programme de chargement
static std::vector<uint32_t> sale_ram, sale_ombre, ecrits;
static uint8_t *mem;                  // celle que le bus voit
static int phase;                     // demi-cycle d'horloge (0 : phi1, 1 : phi2)
static long cycles;                   // cycles d'horloge du 68000 depuis la remise à zéro

static void pose(uint8_t *m, std::vector<uint32_t> &sale, uint32_t a, uint8_t v) { a &= 0xFFFFFF; m[a] = v; sale.push_back(a); }
static void pose16(uint8_t *m, std::vector<uint32_t> &sale, uint32_t a, uint16_t v) { pose(m, sale, a, v >> 8); pose(m, sale, a + 1, (uint8_t)v); }
static void pose32(uint8_t *m, std::vector<uint32_t> &sale, uint32_t a, uint32_t v) { pose16(m, sale, a, v >> 16); pose16(m, sale, a + 2, (uint16_t)v); }

// Un demi-cycle d'horloge. Le bus répond tout de suite (DTACK dès AS).
static int trace;
static int as_avant = 1;
static uint32_t derniere_lecture; static int nouvelle_lecture, ir_vers_ird, debut_micro, front_t3, bus_demande;
static int as_fin;
static long as_debut = -1;   // début (chute de AS) du dernier cycle de bus
static int point = 1;   // où relever l'état après le passage à l'instruction suivante
// Trace des cycles de bus de l'instruction testée (fichier .bus) et attentes (FX_ATTENTE=N :
// DTACK retardé de 0 à N cycles, tiré de (numéro du test, rang de l'accès) par attente_de).
struct Acces { long debut, fin; uint32_t adr; uint8_t sorte; };
static std::vector<Acces> acces;
static int dans_test, attente_max, attente_cour;
static long attente_k, demi_debut;
static long demis;   // demi-cycles depuis la remise à zéro
int attente_de(long k, int j, int nmax) {   // la même formule dans banc.c
  uint64_t h = (uint64_t)k * 0x9E3779B97F4A7C15ull + (uint64_t)j * 0xBF58476D1CE4E5B9ull;
  h ^= h >> 31; h *= 0x94D049BB133111EBull; h ^= h >> 29;
  return (int)(h % (uint64_t)(nmax + 1));
}
static void demi(void) {
  top->enPhi1 = phase == 0; top->enPhi2 = phase == 1;
  top->clk = 0; top->eval();
  {
    const uint32_t a = ((uint32_t)top->eab << 1) & 0xFFFFFF;
    if (as_avant && !top->ASn) {   // début d'un cycle de bus
      demi_debut = demis;
      attente_cour = 0;
      if (dans_test) {
        // rang de l'accès : les cycles précédents qui ont vraiment accédé (UDS ou LDS) ; le cycle
        // d'une erreur d'adresse (AS sans UDS ni LDS) ne compte pas : le cœur ne le voit pas.
        if (attente_max) { int j = 0; for (const Acces &y : acces) if (y.sorte & 6) j++; attente_cour = attente_de(attente_k, j, attente_max); }
        Acces x; x.debut = cycles; x.fin = -1; x.adr = a;
        x.sorte = (uint8_t)((top->eRWn ? 0 : 1) | (top->FC0 | top->FC1 << 1 | top->FC2 << 2) << 3);
        acces.push_back(x);
      }
    }
    if (dans_test && !top->ASn && !acces.empty()) { if (!top->UDSn) acces.back().sorte |= 2; if (!top->LDSn) acces.back().sorte |= 4; }
    top->DTACKn = top->ASn ? 1 : (demis >= demi_debut + 2 * attente_cour ? 0 : 1);
    top->iEdb = (uint16_t)(mem[a] << 8 | mem[(a + 1) & 0xFFFFFF]);
    if (!top->ASn && !top->eRWn) {
      if (!top->UDSn) { if (mem == ram) { ecrits.push_back(a); sale_ram.push_back(a); } else sale_ombre.push_back(a); mem[a] = top->oEdb >> 8; }
      if (!top->LDSn) { const uint32_t b = (a + 1) & 0xFFFFFF; if (mem == ram) { ecrits.push_back(b); sale_ram.push_back(b); } else sale_ombre.push_back(b); mem[b] = (uint8_t)top->oEdb; }
    }
    nouvelle_lecture = 0;
    if (as_avant && !top->ASn && top->eRWn) { derniere_lecture = a; nouvelle_lecture = 1; }
    if (trace && as_avant && !top->ASn) fprintf(stderr, "  cycle %ld : %s %06X %04X (%s)\n", cycles, top->eRWn ? "lit" : "ecrit", a, top->eRWn ? top->iEdb : top->oEdb, mem == ram ? "test" : "chargement");
    as_fin = !as_avant && top->ASn;
    if (as_fin && dans_test && !acces.empty() && acces.back().fin < 0) acces.back().fin = cycles;
    if (as_avant && !top->ASn) as_debut = cycles;
    as_avant = top->ASn;
  }
  top->eval();
  debut_micro = R->fx68k__DOT__enT1;                                       // un micro-cycle commence à ce front
  front_t3 = R->fx68k__DOT__enT3;                                          // le micro-mot suivant est chargé à ce front
  bus_demande = R->fx68k__DOT__Nanod.__PVT__permStart;                     // le micro-mot en cours lance un cycle de bus
  // Le micro-mot en cours choisit l'adresse suivante par le décodage de l'instruction (type A1) :
  // à ce front, le microprogramme passe à l'instruction suivante.
  ir_vers_ird = debut_micro && !(R->fx68k__DOT__microLatch & 2) && ((R->fx68k__DOT__microLatch >> 2) & 3) == 1;
  top->clk = 1; top->eval();
  if (trace && ir_vers_ird) fprintf(stderr, "  cycle %ld phase %d : passage a l'instruction suivante (IRD %04X, IR %04X)\n", cycles, phase, R->fx68k__DOT__Ird, R->fx68k__DOT__Ir);
  if (trace && as_fin) fprintf(stderr, "  cycle %ld phase %d : fin du cycle de bus\n", cycles, phase);
  if (phase == 1) cycles++;
  phase ^= 1;
  demis++;
}

static int decalage_pc = 2;   // à la frontière, le PC du 68000 est en avance d'un mot sur l'adresse de l'instruction suivante

int main(int argc, char **argv) {
  const char *dossier = nullptr, *sortie = nullptr, *seul = nullptr;
  int detail = 3;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--fichier")) seul = argv[++i];
    else if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
    else if (!dossier) dossier = argv[i];
    else sortie = argv[i];
  }
  if (!dossier || !sortie) { fprintf(stderr, "usage : valide <tests> <resultats> [--fichier NOM]\n"); return 2; }
  if (getenv("FX_PC")) decalage_pc = atoi(getenv("FX_PC"));
  trace = getenv("FX_TRACE") != nullptr;
  if (getenv("FX_POINT")) point = atoi(getenv("FX_POINT"));
  if (getenv("FX_ATTENTE")) attente_max = atoi(getenv("FX_ATTENTE"));
  Verilated::commandArgs(argc, argv);
  top = new Vfx68k;
  ram = (uint8_t *)calloc(1, 0x1000000); ombre = (uint8_t *)calloc(1, 0x1000000);
  top->HALTn = 1; top->VPAn = 1; top->BERRn = 1; top->BRn = 1; top->BGACKn = 1;
  top->IPL0n = top->IPL1n = top->IPL2n = 1; top->DTACKn = 1;
  struct dirent **liste;
  const int nf = scandir(dossier, &liste, nullptr, alphasort);
  unsigned long tot[5] = { 0 };
  printf("%-12s %7s %8s %8s %8s %8s\n", "instruction", "tests", "conforme", "duree", "ecart", "non passe");
  for (int fi = 0; fi < nf; fi++) {
    const char *nomf = liste[fi]->d_name; const size_t l = strlen(nomf);
    if (l < 5 || strcmp(nomf + l - 4, ".bin")) continue;
    const std::string nom(nomf, l - 4);
    if (seul && nom != seul) continue;
    FILE *f = fopen((std::string(dossier) + "/" + nomf).c_str(), "rb"); if (!f) continue;
    fseek(f, 0, SEEK_END); const long taille = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> buf((size_t)taille); if (fread(buf.data(), 1, (size_t)taille, f) != (size_t)taille) { fclose(f); continue; } fclose(f);
    FILE *res = trace ? nullptr : fopen((std::string(sortie) + "/" + nom + ".fx").c_str(), "wb");   // pas de résultats partiels en mode trace
    FILE *dernier = trace ? nullptr : fopen((std::string(sortie) + "/" + nom + ".dernier").c_str(), "wb");
    // .bus : par test, le nombre d'accès (octet), puis pour chacun début et fin (cycles depuis le
    // début de l'instruction, int16), sorte (bit 0 écriture, 1 UDS, 2 LDS, 3-5 FC), adresse (u32).
    FILE *fbus = trace ? nullptr : fopen((std::string(sortie) + "/" + nom + ".bus").c_str(), "wb");
    uint32_t n; memcpy(&n, buf.data(), 4);
    const uint8_t *p = buf.data() + 4;
    unsigned long c[4] = { 0 }; int montres = 0;
    static Test t;
    for (uint32_t k = 0; k < n; k++) {
      p = lire(p, &t);
      if (trace && getenv("FX_TEST") && (int)k != atoi(getenv("FX_TEST"))) continue;
      if (trace && !getenv("FX_TEST") && k >= 2) break;
      uint32_t fin[NREG] = { 0 }; long duree = -1, debut_dernier = -1; int ok = 0;
      const uint32_t ssp = t.dep[R_SSP], cadre = (ssp - 6) & 0xFFFFFF;
      // La pile superviseur doit être paire et le cadre du RTE hors des vecteurs de départ.
      if (!(ssp & 1) && cadre >= 8 && cadre <= 0xFFFFF0) {
        const uint32_t L = (ssp & 0x800000) ? 0x001000 : 0x801000;   // programme de chargement, loin de la pile
        uint32_t a = L;
        for (uint32_t x : sale_ombre) ombre[x] = 0; sale_ombre.clear();
        for (uint32_t x : sale_ram) ram[x] = 0; sale_ram.clear();
        ecrits.clear();
        pose32(ombre, sale_ombre, 0, L + 0x400); pose32(ombre, sale_ombre, 4, L);
        pose16(ombre, sale_ombre, a, 0x207C); pose32(ombre, sale_ombre, a + 2, t.dep[R_USP]); a += 6;   // MOVEA.L #usp,A0
        pose16(ombre, sale_ombre, a, 0x4E60); a += 2;                                                    // MOVE A0,USP
        pose16(ombre, sale_ombre, a, 0x4CF9); pose16(ombre, sale_ombre, a + 2, 0x7FFF); pose32(ombre, sale_ombre, a + 4, L + 0x100); a += 8;   // MOVEM.L table,D0-D7/A0-A6
        pose16(ombre, sale_ombre, a, 0x2E7C); pose32(ombre, sale_ombre, a + 2, ssp - 6); a += 6;         // MOVEA.L #ssp-6,A7
        pose16(ombre, sale_ombre, a, 0x4E73); a += 2;                                                    // RTE
        pose16(ombre, sale_ombre, a, 0x4E71); pose16(ombre, sale_ombre, a + 2, 0x4E71);
        for (int j = 0; j < 15; j++) pose32(ombre, sale_ombre, L + 0x100 + 4 * j, t.dep[j]);
        pose16(ombre, sale_ombre, cadre, (uint16_t)t.dep[R_SR]); pose32(ombre, sale_ombre, cadre + 2, t.dep[R_PC]);
        for (int j = 0; j < t.ndep; j++) pose(ram, sale_ram, t.mdep[j].adr, t.mdep[j].val);
        pose16(ram, sale_ram, t.dep[R_PC], t.pre[0]); pose16(ram, sale_ram, t.dep[R_PC] + 2, t.pre[1]);
        // remise à zéro
        mem = ombre; phase = 0; cycles = 0; as_avant = 1; demis = 0;
        dans_test = 0; acces.clear(); attente_k = k;
        top->extReset = 1; top->pwrUp = 1;
        for (int j = 0; j < 8; j++) demi();
        top->extReset = 0; top->pwrUp = 0;
        // Chargement, jusqu'à ce que le RTE ait lu son cadre ; puis l'instruction testée.
        //
        // Le 68000 enchaîne les instructions en se recouvrant : son microprogramme passe à la
        // suivante (D) alors que le dernier cycle de bus de la courante n'est pas toujours fini,
        // ni même commencé. La suite compte une instruction de la fin du dernier cycle de bus
        // de la précédente à la fin de son propre dernier cycle de bus. On fait de même :
        //   début S : fin du cycle de bus qui précharge le deuxième mot (PC + 2) ;
        //   fin E : si un cycle de bus est en cours à D, sa fin ; sinon, si le dernier micro-mot
        //           de l'instruction demande un cycle de bus, la fin du cycle qui suit ; sinon
        //           deux cycles après D.
        // Les registres sont relevés au chargement du micro-mot qui suit D : le dernier micro-mot
        // de l'instruction a alors tout écrit, et la suivante n'a encore rien fait.
        const int suite_ae = erreur_adresse(&t);
        const uint32_t trame = t.arr[R_SSP] & 0xFFFFFF;
        auto trame_ecrite = [&]() { int nb = 0; for (const Acces &x : acces) if ((x.sorte & 1) && x.adr >= trame && x.adr < trame + 14) nb++; return nb; };
        int lus = 0, etape = 0, releve = 0, attend_bus = 0; long t0 = -1, td = -1, tfin = -1, dernier_bus = -1;
        const uint32_t pc2 = (t.dep[R_PC] + 2) & 0xFFFFFF;
        uint32_t adr_bus = 0xFFFFFFFF;
        for (long garde = 0; garde < 4000 && etape < 4; garde++) {
          demi();
          if (nouvelle_lecture) adr_bus = derniere_lecture;
          if (etape == 0) {
            if (nouvelle_lecture && derniere_lecture >= cadre && derniere_lecture < cadre + 6) lus |= 1 << ((derniere_lecture - cadre) >> 1);
            // Les trois mots du cadre sont lus : le prochain accès se fait dans la mémoire du test.
            if (lus == 7 && top->ASn) { mem = ram; etape = 1; }
            continue;
          }
          if (etape == 1) {          // attend S
            if (as_fin && adr_bus == pc2) { t0 = cycles; etape = 2; dans_test = 1; }
            continue;
          }
          // Erreur d'adresse sur la dernière écriture (MOVE vers -(An)...) : le microprogramme
          // passe déjà à l'instruction suivante avant la faute. Quand la suite attend une erreur
          // d'adresse, on attend que la trame de 14 octets soit écrite (7 mots sous la pile
          // d'arrivée) : la fin est alors le passage à la première instruction du gestionnaire.
          if (etape == 2 && ir_vers_ird && suite_ae && trame_ecrite() < 7) continue;
          if (etape == 2 && ir_vers_ird) {
            td = cycles; etape = 3;
            if (!top->ASn && !as_fin) attend_bus = 1;                 // cycle de bus en cours : il appartient à l'instruction
            else if (bus_demande) attend_bus = 1;                     // son dernier micro-mot en lance un
            else { tfin = td + 2; dernier_bus = as_debut; }
          } else if (etape == 3 && attend_bus && as_fin) { attend_bus = 0; tfin = cycles; dernier_bus = as_debut; }
          if (etape == 3 && !releve && front_t3 && cycles > td) releve = 2;
          if (releve == 2) {
            releve = 1;
            for (int j = 0; j < 15; j++) fin[j] = (uint32_t)R->fx68k__DOT__excUnit__DOT__regs68H[j] << 16 | R->fx68k__DOT__excUnit__DOT__regs68L[j];
            fin[R_USP] = (uint32_t)R->fx68k__DOT__excUnit__DOT__regs68H[15] << 16 | R->fx68k__DOT__excUnit__DOT__regs68L[15];
            fin[R_SSP] = (uint32_t)R->fx68k__DOT__excUnit__DOT__regs68H[16] << 16 | R->fx68k__DOT__excUnit__DOT__regs68L[16];
            fin[R_SR] = (uint32_t)R->fx68k__DOT__pswT << 15 | (uint32_t)R->fx68k__DOT__pswS << 13 | (uint32_t)R->fx68k__DOT__pswI << 8 | (R->fx68k__DOT__ccr & 0x1F);
            fin[R_PC] = ((uint32_t)R->fx68k__DOT__excUnit__DOT__PcH << 16 | R->fx68k__DOT__excUnit__DOT__PcL) - (uint32_t)decalage_pc;
          }
          if (etape == 3 && releve == 1 && tfin >= 0 && cycles >= tfin) { duree = tfin - t0; etape = 4; }
        }
        if (etape == 4) { ok = 1; debut_dernier = dernier_bus >= t0 ? dernier_bus - t0 : -1; }
        dans_test = 0;
        if (fbus) {
          uint8_t nb = 0;
          for (const Acces &x : acces) if (ok && x.fin >= 0 && x.fin <= tfin) nb++;
          fwrite(&nb, 1, 1, fbus);
          for (const Acces &x : acces) if (ok && x.fin >= 0 && x.fin <= tfin) {
            const int16_t d = (int16_t)(x.debut - t0), e = (int16_t)(x.fin - t0);
            fwrite(&d, 2, 1, fbus); fwrite(&e, 2, 1, fbus); fwrite(&x.sorte, 1, 1, fbus); fwrite(&x.adr, 4, 1, fbus);
          }
        }
      } else if (fbus) { const uint8_t nb = 0; fwrite(&nb, 1, 1, fbus); }
      // comparaison à la suite
      unsigned m = 0;
      if (ok) {
        for (int j = 0; j < NREG; j++) if (j != R_SR && fin[j] != t.arr[j]) m |= 1;
        if ((fin[R_SR] ^ t.arr[R_SR]) & 0xA71F) m |= 2;
        for (int j = 0; j < t.narr; j++) if (ram[t.marr[j].adr & 0xFFFFFF] != t.marr[j].val) m |= 4;
        if (!m) { if ((uint32_t)duree == t.duree) c[0]++; else c[1]++; }
        else c[2]++;
        if (m && montres < detail) {
          montres++;
          printf("  %s : SR %04X->%04X (suite %04X) PC %06X (suite %06X) cycles %ld (suite %u)", t.nom, t.dep[R_SR], fin[R_SR], t.arr[R_SR], fin[R_PC], t.arr[R_PC], duree, t.duree);
          for (int j = 0; j < 17; j++) if (fin[j] != t.arr[j]) printf(" r%d %08X/%08X", j, fin[j], t.arr[j]);
          for (int j = 0; j < t.narr; j++) if (ram[t.marr[j].adr & 0xFFFFFF] != t.marr[j].val) { printf(" [%06X] %02X/%02X", t.marr[j].adr, ram[t.marr[j].adr & 0xFFFFFF], t.marr[j].val); break; }
          printf("\n");
        }
      } else c[3]++;
      if (res) {
        const uint8_t etat = (uint8_t)ok; const uint32_t d = (uint32_t)duree; uint16_t ne = 0;
        // octets écrits, dans leur valeur finale, sans doublon
        std::vector<uint32_t> uniques;
        if (ok) for (uint32_t x : ecrits) { bool vu = false; for (uint32_t y : uniques) if (y == x) vu = true; if (!vu) uniques.push_back(x); }
        ne = (uint16_t)uniques.size();
        fwrite(&etat, 1, 1, res); fwrite(fin, 4, NREG, res); fwrite(&d, 4, 1, res); fwrite(&ne, 2, 1, res);
        // À part (.dernier) : date du début du dernier cycle de bus de l'instruction, depuis son
        // début (-1 : aucun) ; c'est là que le 68000 décide de prendre une interruption.
        if (dernier) { const int16_t v = (int16_t)debut_dernier; fwrite(&v, 2, 1, dernier); }
        for (uint32_t x : uniques) { fwrite(&x, 4, 1, res); fwrite(&ram[x], 1, 1, res); }
      }
    }
    if (res) fclose(res);
    if (dernier) fclose(dernier);
    if (fbus) fclose(fbus);
    printf("%-12s %7u %8lu %8lu %8lu %8lu\n", nom.c_str(), n, c[0], c[1], c[2], c[3]);
    fflush(stdout);
    tot[4] += n; for (int j = 0; j < 4; j++) tot[j] += c[j];
  }
  printf("%-12s %7lu %8lu %8lu %8lu %8lu\n", "TOTAL", tot[4], tot[0], tot[1], tot[2], tot[3]);
  return 0;
}
