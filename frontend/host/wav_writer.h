// Enregistrement de la sortie son dans un fichier WAV (PCM 16 bits stéréo).
//
// Sert à écouter le son produit par le cœur hors de l'émulateur, par exemple pour
// comparer deux modes du SCSP. L'en-tête est remis à jour à chaque seconde de son
// enregistrée, si bien qu'un fichier reste lisible même si le programme est tué.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace kronos {

class WavWriter {
 public:
  WavWriter() = default;
  ~WavWriter() { close(); }
  WavWriter(const WavWriter&) = delete;
  WavWriter& operator=(const WavWriter&) = delete;

  bool open(const std::string& path, unsigned sample_rate) {
    close();
    f_ = std::fopen(path.c_str(), "wb");
    if (!f_) return false;
    rate_ = sample_rate ? sample_rate : 44100;
    frames_ = 0;
    since_header_ = 0;
    write_header();
    return true;
  }
  bool is_open() const { return f_ != nullptr; }

  // `stereo` : `frames` paires gauche/droite dans l'ordre de l'hôte.
  void write(const int16_t* stereo, size_t frames) {
    if (!f_ || frames == 0) return;
    for (size_t i = 0; i < frames * 2; ++i) {   // WAV : petit-boutiste quel que soit l'hôte
      const uint16_t v = static_cast<uint16_t>(stereo[i]);
      const unsigned char b[2] = {static_cast<unsigned char>(v & 0xFF), static_cast<unsigned char>(v >> 8)};
      std::fwrite(b, 1, 2, f_);
    }
    frames_ += frames;
    since_header_ += frames;
    if (since_header_ >= rate_) {
      since_header_ = 0;
      write_header();
      std::fseek(f_, 0, SEEK_END);
    }
  }

  void close() {
    if (!f_) return;
    write_header();
    std::fclose(f_);
    f_ = nullptr;
  }

 private:
  void put32(uint32_t v) {
    const unsigned char b[4] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8),
                                static_cast<unsigned char>(v >> 16), static_cast<unsigned char>(v >> 24)};
    std::fwrite(b, 1, 4, f_);
  }
  void put16(uint16_t v) {
    const unsigned char b[2] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8)};
    std::fwrite(b, 1, 2, f_);
  }
  void write_header() {
    const uint64_t data64 = frames_ * 4;
    const uint32_t data = data64 > 0xFFFFFFF0u - 36 ? 0xFFFFFFF0u - 36 : static_cast<uint32_t>(data64);
    std::fseek(f_, 0, SEEK_SET);
    std::fwrite("RIFF", 1, 4, f_);
    put32(36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f_);
    put32(16);           // taille du bloc fmt
    put16(1);            // PCM
    put16(2);            // stéréo
    put32(rate_);
    put32(rate_ * 4);    // octets par seconde
    put16(4);            // octets par échantillon stéréo
    put16(16);           // bits par voie
    std::fwrite("data", 1, 4, f_);
    put32(data);
    std::fflush(f_);
  }

  std::FILE* f_ = nullptr;
  unsigned rate_ = 44100;
  uint64_t frames_ = 0, since_header_ = 0;
};

}  // namespace kronos
