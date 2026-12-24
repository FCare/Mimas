// Sortie son AAudio : le fil d'émulation remplit un anneau, le rappel d'AAudio le vide.
#pragma once
#include <aaudio/AAudio.h>
#include <atomic>
#include <cstdint>

namespace mimas {
class Son {
 public:
  ~Son() { fermer(); }
  void ouvrir(int frequence);        // rouvre aussi après un débranchement (casque)
  void fermer();
  void pause(bool oui);
  void ecrire(const int16_t* stereo, size_t n);
  bool a_rouvrir() const { return perdu_; }
  bool ouvert() const { return flux_ != nullptr; }
  // Échantillons en attente moins le niveau visé, en secondes : sert à caler le rythme sur la carte son.
  double avance() const;

 private:
  static aaudio_data_callback_result_t rappel(AAudioStream*, void* moi, void* sortie, int32_t n);
  static void erreur(AAudioStream*, void* moi, aaudio_result_t);
  static constexpr uint32_t kAnneau = 16384;   // 0,37 s ; puissance de 2
  AAudioStream* flux_ = nullptr;
  int frequence_ = 44100;
  uint32_t vise_ = 2205;                       // 50 ms
  int16_t anneau_[kAnneau][2] = {};
  std::atomic<uint32_t> ecrit_{0}, lu_{0};
  std::atomic<bool> perdu_{false};
  bool amorce_ = false;                        // rappel seulement : attend le niveau visé après un manque
};
}  // namespace mimas
