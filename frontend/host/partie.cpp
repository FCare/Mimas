// Partie enregistrée (voir partie.h).
#include "host/partie.h"

#include <libretro.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace kronos {

namespace {

// Manette numérique Saturn vue par le cœur (libretro.c) : A = B libretro, B = A, C = R, X = Y, Y = X, Z = L.
// Même table que kronos-run --tap.
const std::pair<const char*, unsigned> kNoms[] = {
    {"a", RETRO_DEVICE_ID_JOYPAD_B},      {"b", RETRO_DEVICE_ID_JOYPAD_A},    {"c", RETRO_DEVICE_ID_JOYPAD_R},
    {"x", RETRO_DEVICE_ID_JOYPAD_Y},      {"y", RETRO_DEVICE_ID_JOYPAD_X},    {"z", RETRO_DEVICE_ID_JOYPAD_L},
    {"l", RETRO_DEVICE_ID_JOYPAD_L2},     {"r", RETRO_DEVICE_ID_JOYPAD_R2},   {"start", RETRO_DEVICE_ID_JOYPAD_START},
    {"haut", RETRO_DEVICE_ID_JOYPAD_UP},  {"bas", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"gauche", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"droite", RETRO_DEVICE_ID_JOYPAD_RIGHT}};

}  // namespace

std::string Partie::noms_boutons(uint16_t masque) {
  std::string s;
  for (const auto& [nom, id] : kNoms)
    if (masque & (1u << id)) s += (s.empty() ? "" : "+") + std::string(nom);
  return s.empty() ? "-" : s;
}

bool Partie::masque_boutons(const std::string& noms, uint16_t* masque) {
  *masque = 0;
  if (noms == "-") return true;
  size_t debut = 0;
  while (debut <= noms.size()) {
    const size_t fin = std::min(noms.find('+', debut), noms.size());
    const std::string n = noms.substr(debut, fin - debut);
    bool trouve = false;
    for (const auto& [nom, id] : kNoms)
      if (n == nom) *masque |= static_cast<uint16_t>(1u << id), trouve = true;
    if (!trouve) return false;
    debut = fin + 1;
  }
  return true;
}

unsigned Partie::peripherique(const std::string& nom) {
  return nom == "3d" ? RETRO_DEVICE_ANALOG : nom == "aucun" ? RETRO_DEVICE_NONE : RETRO_DEVICE_JOYPAD;
}

bool Partie::lire(const std::string& chemin, std::string* erreur) {
  std::ifstream in(chemin);
  if (!in) {
    *erreur = "fichier illisible : " + chemin;
    return false;
  }
  *this = Partie();
  std::string ligne;
  unsigned numero = 0;
  bool dans_appuis = false;
  auto faute = [&](const std::string& quoi) {
    *erreur = chemin + ":" + std::to_string(numero) + " : " + quoi;
    return false;
  };
  try {
  while (std::getline(in, ligne)) {
    ++numero;
    if (!ligne.empty() && ligne.back() == '\r') ligne.pop_back();
    if (ligne.empty() || ligne[0] == '#') continue;
    std::istringstream l(ligne);
    if (dans_appuis) {
      Appui a;
      std::string b;
      if (!(l >> a.image >> a.port >> b) || a.port > 1) return faute("appui mal formé");
      if (!masque_boutons(b, &a.boutons)) return faute("bouton inconnu : " + b);
      int v[4] = {0, 0, 0, 0};
      for (int k = 0; k < 4 && (l >> v[k]); ++k) {}
      a.x = static_cast<int16_t>(v[0]), a.y = static_cast<int16_t>(v[1]), a.l = static_cast<int16_t>(v[2]), a.r = static_cast<int16_t>(v[3]);
      if (!appuis.empty() && a.image < appuis.back().image) return faute("appuis dans le désordre");
      appuis.push_back(a);
      continue;
    }
    std::string cle;
    l >> cle;
    std::string reste;
    std::getline(l, reste);
    reste.erase(0, reste.find_first_not_of(' '));
    if (cle == "disque") disque = reste;
    else if (cle == "depart") depart = reste == "allumage" ? "" : reste;
    else if (cle == "rtc") rtc = static_cast<uint32_t>(std::stoul(reste));
    else if (cle == "option") {
      const size_t eq = reste.find('=');
      if (eq == std::string::npos) return faute("option sans =");
      options.emplace_back(reste.substr(0, eq), reste.substr(eq + 1));
    } else if (cle == "port") {
      unsigned p = 9;
      std::string nom;
      std::istringstream r(reste);
      if (!(r >> p >> nom) || p > 1) return faute("port mal formé");
      port[p] = nom;
    } else if (cle == "images") images = static_cast<unsigned>(std::stoul(reste));
    else if (cle == "cle") this->cle = std::max(1u, static_cast<unsigned>(std::stoul(reste)));
    else if (cle == "capture") {
      std::istringstream r(reste);
      for (unsigned c; r >> c;) captures.push_back(c);
    } else if (cle == "appuis") dans_appuis = true;
    else return faute("ligne inconnue : " + cle);
  }
  } catch (const std::exception&) {
    return faute("nombre illisible");
  }
  if (disque.empty()) return faute("pas de disque");
  if (!images) return faute("pas de nombre d'images");
  return true;
}

bool Partie::ecrire(const std::string& chemin) const {
  std::FILE* f = std::fopen(chemin.c_str(), "w");
  if (!f) return false;
  std::fprintf(f, "# partie Kronos 1 (format : frontend/host/partie.h)\n");
  std::fprintf(f, "disque %s\n", disque.c_str());
  std::fprintf(f, "depart %s\n", depart.empty() ? "allumage" : depart.c_str());
  if (rtc) std::fprintf(f, "rtc %u\n", rtc);
  for (const auto& [k, v] : options) std::fprintf(f, "option %s=%s\n", k.c_str(), v.c_str());
  for (unsigned p = 0; p < 2; ++p) std::fprintf(f, "port %u %s\n", p, port[p].c_str());
  std::fprintf(f, "images %u\ncle %u\n", images, cle);
  if (!captures.empty()) {
    std::fprintf(f, "capture");
    for (unsigned c : captures) std::fprintf(f, " %u", c);
    std::fprintf(f, "\n");
  }
  std::fprintf(f, "appuis\n");
  for (const Appui& a : appuis) {
    std::fprintf(f, "%u %u %s", a.image, a.port, noms_boutons(a.boutons).c_str());
    if (a.x || a.y || a.l || a.r) std::fprintf(f, " %d %d %d %d", a.x, a.y, a.l, a.r);
    std::fprintf(f, "\n");
  }
  const bool ok = std::ferror(f) == 0;
  return std::fclose(f) == 0 && ok;
}

void LecteurPartie::etat(unsigned image, Partie::Appui out[2]) {
  while (suivant_ < p_.appuis.size() && p_.appuis[suivant_].image <= image) {
    const Partie::Appui& a = p_.appuis[suivant_++];
    courant_[a.port] = a;
  }
  out[0] = courant_[0];
  out[1] = courant_[1];
}

}  // namespace kronos
