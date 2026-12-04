// Hôte libretro commun aux frontaux de Kronos (test sans fenêtre, interface autonome).
//
// Charge un cœur libretro, lui fournit ses services (dossiers, journal, contexte
// OpenGL, manettes, son) et lui donne un tampon d'image hors écran. Le contexte
// OpenGL appartient au frontal : il le rend courant avant d'appeler l'hôte et
// fournit `get_proc` pour charger les fonctions.
//
// L'API libretro est en C, avec des fonctions de rappel sans contexte : un seul
// hôte peut exister à la fois dans un processus.
#pragma once

#include <libretro.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace kronos {

class LibretroHost {
 public:
  using GetProc = void* (*)(const char*);
  using AudioSink = std::function<void(const int16_t* stereo, size_t frames)>;

  LibretroHost();
  ~LibretroHost();
  LibretroHost(const LibretroHost&) = delete;
  LibretroHost& operator=(const LibretroHost&) = delete;

  // Charge le cœur. Renvoie false et remplit `error` en cas d'échec.
  bool load_core(const std::string& path, std::string* error);
  void set_directories(const std::string& system_dir, const std::string& save_dir);
  // Le frontal doit avoir rendu son contexte OpenGL courant.
  bool load_game(const std::string& path, GetProc get_proc, std::string* error);
  void unload_game();
  bool game_loaded() const { return game_loaded_; }

  void run_frame();
  void reset();

  // Image produite par la dernière image (si `frame_valid`) : tampon OpenGL et taille utile.
  // L'origine est en bas à gauche, comme toujours en OpenGL.
  bool frame_valid() const { return frame_valid_; }
  unsigned frame_width() const { return frame_w_; }
  unsigned frame_height() const { return frame_h_; }
  unsigned framebuffer() const { return fbo_; }
  unsigned color_texture() const { return color_tex_; }
  unsigned texture_width() const { return fb_w_; }
  unsigned texture_height() const { return fb_h_; }
  // Lit l'image courante en RVB, de haut en bas.
  std::vector<uint8_t> read_rgb() const;

  const retro_system_av_info& av_info() const { return av_; }
  const std::string& core_name() const { return core_name_; }

  // Manette numérique du port `port` : masque des RETRO_DEVICE_ID_JOYPAD_*.
  void set_buttons(unsigned port, uint16_t mask) { buttons_[port & 1] = mask; }
  void set_audio_sink(AudioSink sink) { audio_ = std::move(sink); }
  // Options du cœur (clé -> valeur), lues par le cœur au chargement et sur changement.
  void set_option(const std::string& key, const std::string& value);
  bool quiet = false;

 private:
  static bool environ_cb(unsigned cmd, void* data);
  static void video_cb(const void* data, unsigned w, unsigned h, size_t pitch);
  static void audio_sample_cb(int16_t l, int16_t r);
  static size_t audio_batch_cb(const int16_t* data, size_t frames);
  static void input_poll_cb();
  static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
  static void log_cb(enum retro_log_level level, const char* fmt, ...);
  static uintptr_t get_framebuffer_cb();
  static retro_proc_address_t get_proc_cb(const char* sym);
  void create_framebuffer();
  void destroy_framebuffer();

  void* lib_ = nullptr;
  std::string core_name_, system_dir_, save_dir_;
  GetProc get_proc_ = nullptr;
  retro_hw_render_callback hw_{};
  retro_system_av_info av_{};
  bool game_loaded_ = false, frame_valid_ = false, options_changed_ = false;
  unsigned fbo_ = 0, color_tex_ = 0, depth_rb_ = 0, fb_w_ = 0, fb_h_ = 0, frame_w_ = 0, frame_h_ = 0;
  uint16_t buttons_[2] = {0, 0};
  AudioSink audio_;
  std::map<std::string, std::string> options_;

  struct Api;
  Api* api_;
};

}  // namespace kronos
