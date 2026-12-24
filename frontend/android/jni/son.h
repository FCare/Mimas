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
  // Trous entendus depuis le dernier appel (réserve vide) et leur durée en ms : pour le journal.
  int trous(int* ms);
  void relever();                    // réserve plus longue d'une image, jusqu'à 400 ms
  int reserve_ms() const { return static_cast<int>(vise_.load() * 1000LL / frequence_); }

 private:
  static aaudio_data_callback_result_t rappel(AAudioStream*, void* moi, void* sortie, int32_t n);
  static void erreur(AAudioStream*, void* moi, aaudio_result_t);
  static constexpr uint32_t kAnneau = 32768;   // 0,74 s ; puissance de 2
  AAudioStream* flux_ = nullptr;
  int frequence_ = 44100;
  std::atomic<uint32_t> vise_{5292};           // réserve visée : 120 ms au départ, relevée après un trou
  int16_t anneau_[kAnneau][2] = {};
  std::atomic<uint32_t> ecrit_{0}, lu_{0};
  std::atomic<bool> perdu_{false};
  std::atomic<int> trous_{0}, manque_{0};      // manque_ : échantillons
  bool amorce_ = false;                        // rappel seulement : attend le niveau visé après un manque
};
}  // namespace mimas
