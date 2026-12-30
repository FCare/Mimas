// Demande de puissance au téléphone (Performance Hint API d'Android, ADPF) : on lui dit la durée visée d'une
// image et la durée réelle, il choisit les cœurs et leur fréquence en conséquence. Android 13 et plus ; ailleurs,
// rien. Aucun effet sur l'émulation. https://developer.android.com/games/optimize/adpf/performance-hint-api
#pragma once
#include <cstddef>
#include <cstdint>

namespace mimas {

class Rythme {
 public:
  ~Rythme() { fermer(); }
  // Après chaque image, par le fil d'émulation : durée visée et temps passé à la calculer (sans l'attente du rythme).
  void image(int64_t visee_ns, int64_t reelle_ns);
  void fermer();

 private:
  void ouvrir(int64_t visee_ns);
  void* session_ = nullptr;
  int64_t visee_ = 0;
  size_t fils_ = 0;
  int images_ = 0;
  bool absent_ = false;
};

}  // namespace mimas
