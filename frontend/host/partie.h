// Partie enregistrée : appuis manette image par image, pour rejouer une partie à l'identique
// (campagne de non-régression, tests/parties/LISEZMOI.md).
//
// Fichier texte, fait pour git (une ligne par changement d'appui) :
//
//   # partie Kronos 1
//   disque /chemin/complet/du/disque.cue          chemin absolu de l'image (noté par F9), ou nom du
//                                                fichier de l'archive redump sans .zip (NiGHTS into Dreams. (USA, Brazil))
//   depart allumage                              ou : depart <fichier.kss> (à côté du fichier de partie)
//   rtc 915148800                                horloge de la console au démarrage (allumage seulement)
//   option kronos_videoformattype=auto           options du cœur, dans l'ordre (facultatif)
//   port 0 pad                                   périphérique : pad, 3d, aucun
//   images 6000                                  longueur de la partie
//   cle 60                                       empreintes toutes les N images (défaut 60)
//   capture 1000 3000 6000                       images capturées pour le rapport
//   appuis
//   300 0 start                                  <image> <port> <boutons séparés par +, ou -> [x y l r]
//   304 0 -
//
// Les images sont comptées à partir de 1 : la première image après l'allumage, ou la première
// image après le chargement de l'état de départ. Un appui reste tenu jusqu'à la ligne suivante
// du même port. Ce format est lu et écrit ici et par tests/parties/partie.py.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kronos {

struct Partie {
  struct Appui {
    unsigned image = 0, port = 0;
    uint16_t boutons = 0;          // masque des RETRO_DEVICE_ID_JOYPAD_*
    int16_t x = 0, y = 0, l = 0, r = 0;   // manette 3D
  };
  std::string disque;
  std::string depart;              // vide = allumage ; sinon chemin du KSS (relatif au fichier)
  uint32_t rtc = 0;                // 0 : non précisé
  std::vector<std::pair<std::string, std::string>> options;
  std::string port[2] = {"pad", "pad"};
  unsigned images = 0, cle = 60;
  std::vector<unsigned> captures;
  std::vector<Appui> appuis;       // triés par image

  // Lit un fichier ; renvoie false et remplit `erreur` (ligne fautive) en cas de problème.
  bool lire(const std::string& chemin, std::string* erreur);
  bool ecrire(const std::string& chemin) const;

  // Noms des boutons (a, b, c, x, y, z, l, r, start, haut, bas, gauche, droite) <-> masque libretro.
  static std::string noms_boutons(uint16_t masque);
  static bool masque_boutons(const std::string& noms, uint16_t* masque);
  // Périphérique libretro d'un nom de port (pad, 3d, aucun).
  static unsigned peripherique(const std::string& nom);
};

// Lecture au fil des images : état des deux ports pour l'image `image` (appelée dans l'ordre).
class LecteurPartie {
 public:
  explicit LecteurPartie(const Partie& p) : p_(p) {}
  void etat(unsigned image, Partie::Appui out[2]);

 private:
  const Partie& p_;
  size_t suivant_ = 0;
  Partie::Appui courant_[2] = {{0, 0}, {0, 1}};
};

}  // namespace kronos
