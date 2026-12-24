#include "son.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mimas {

void Son::ouvrir(int frequence) {
  fermer();
  frequence_ = frequence;
  AAudioStreamBuilder* b = nullptr;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setChannelCount(b, 2);
  AAudioStreamBuilder_setSampleRate(b, frequence);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setDataCallback(b, rappel, this);
  AAudioStreamBuilder_setErrorCallback(b, erreur, this);
  const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &flux_);
  AAudioStreamBuilder_delete(b);
  if (r != AAUDIO_OK) {
    std::fprintf(stderr, "[app] son indisponible : %s\n", AAudio_convertResultToText(r));
    flux_ = nullptr;
    return;
  }
  AAudioStream_requestStart(flux_);
}

void Son::fermer() {
  if (flux_) AAudioStream_close(flux_);
  flux_ = nullptr;
  perdu_ = false;
  ecrit_ = 0; lu_ = 0; amorce_ = false;
}

void Son::pause(bool oui) {
  if (!flux_) return;
  if (oui) AAudioStream_requestPause(flux_); else AAudioStream_requestStart(flux_);
}

void Son::ecrire(const int16_t* s, size_t n) {
  if (!flux_) return;
  uint32_t e = ecrit_.load(std::memory_order_relaxed);
  const uint32_t libre = kAnneau - (e - lu_.load(std::memory_order_acquire));
  if (n > libre) n = libre;
  for (size_t i = 0; i < n; ++i, ++e) {
    anneau_[e % kAnneau][0] = s[i * 2];
    anneau_[e % kAnneau][1] = s[i * 2 + 1];
  }
  ecrit_.store(e, std::memory_order_release);
}

double Son::avance() const {
  if (!flux_) return 0;
  return (static_cast<double>(ecrit_.load() - lu_.load()) - vise_.load()) / frequence_;
}

void Son::relever() { vise_ = std::min<uint32_t>(vise_ + frequence_ / 60, frequence_ * 2 / 5); }

int Son::trous(int* ms) {
  *ms = static_cast<int>(manque_.exchange(0) * 1000LL / frequence_);
  return trous_.exchange(0);
}

aaudio_data_callback_result_t Son::rappel(AAudioStream*, void* moi, void* sortie, int32_t n) {
  Son& s = *static_cast<Son*>(moi);
  auto* d = static_cast<int16_t(*)[2]>(sortie);
  uint32_t l = s.lu_.load(std::memory_order_relaxed);
  const uint32_t dispo = s.ecrit_.load(std::memory_order_acquire) - l;
  const uint32_t vise = s.vise_.load(std::memory_order_relaxed);
  // Démarrage : attendre la réserve entière. Après un trou : 60 ms seulement, le reste se refait en jouant,
  // sinon une réserve longue ferait un silence aussi long.
  if (dispo >= (l ? std::min<uint32_t>(vise, s.frequence_ * 6 / 100) : vise)) s.amorce_ = true;
  int32_t k = s.amorce_ ? static_cast<int32_t>(std::min<uint32_t>(dispo, static_cast<uint32_t>(n))) : 0;
  for (int32_t i = 0; i < k; ++i, ++l) { d[i][0] = s.anneau_[l % kAnneau][0]; d[i][1] = s.anneau_[l % kAnneau][1]; }
  if (k < n) {
    std::memset(d + k, 0, static_cast<size_t>(n - k) * 4);
    if (s.amorce_) ++s.trous_;
    if (l) s.manque_ += n - k;                 // pas le silence du démarrage
    s.amorce_ = false;
  }
  s.lu_.store(l, std::memory_order_release);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

// Appelé quand la sortie disparaît : le flux ne peut pas être fermé d'ici, le fil d'émulation le rouvre.
void Son::erreur(AAudioStream*, void* moi, aaudio_result_t) { static_cast<Son*>(moi)->perdu_ = true; }

}  // namespace mimas
