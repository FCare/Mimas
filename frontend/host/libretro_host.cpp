#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "libretro_host.h"

#ifdef _WIN32
// Windows (mimas-run pour essayer mimas_libretro.dll, outils/windows/construire.sh)
#include <windows.h>
#define RTLD_NOW 0
#define RTLD_LOCAL 0
static void* dlopen(const char* p, int) { return reinterpret_cast<void*>(LoadLibraryA(p)); }
static void* dlsym(void* h, const char* n) {
  return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(h), n));
}
static int dlclose(void* h) { return FreeLibrary(static_cast<HMODULE>(h)) ? 0 : 1; }
static const char* dlerror() {
  static char m[64];
  snprintf(m, sizeof(m), "LoadLibrary : erreur %lu", GetLastError());
  return m;
}
#else
#include <dlfcn.h>
#endif

#include <cstdarg>
#include <cstring>
#include <filesystem>
#include <string>
#include <sys/stat.h>

namespace mimas {

namespace {
LibretroHost* g_host = nullptr;

// Fichiers « saf:// » d'essai (tests/retroarch/saf.sh) : MIMAS_SAF_ESSAI=<dossier> fait lire au cœur les
// chemins saf://<n'importe quoi>/<fichier> dans ce dossier, avec les façons de RetroArch pour Android :
// lectures courtes permises et seek qui rend 0. Le système, lui, ne sait pas ouvrir ces chemins.
struct SafFile { FILE* f; };
std::string saf_real(const char* p) {
  const char* d = std::getenv("MIMAS_SAF_ESSAI");
  if (std::strncmp(p, "saf://", 6) != 0) return p;
  const char* r = std::strchr(p + 6, '/');
  return std::string(d ? d : "/nonexistant") + (r ? r : "");
}
retro_vfs_file_handle* saf_h(SafFile* s) { return reinterpret_cast<retro_vfs_file_handle*>(s); }
FILE* saf_f(retro_vfs_file_handle* h) { return reinterpret_cast<SafFile*>(h)->f; }
const char* saf_path(retro_vfs_file_handle*) { return ""; }
retro_vfs_file_handle* saf_open(const char* p, unsigned mode, unsigned) {
  const char* m = mode == RETRO_VFS_FILE_ACCESS_READ ? "rb" : mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING ? "r+b"
                : mode == RETRO_VFS_FILE_ACCESS_WRITE ? "wb" : "w+b";
  FILE* f = std::fopen(saf_real(p).c_str(), m);
  return f ? saf_h(new SafFile{f}) : nullptr;
}
int saf_close(retro_vfs_file_handle* h) {
  int r = std::fclose(saf_f(h));
  delete reinterpret_cast<SafFile*>(h);
  return r;
}
int64_t saf_tell(retro_vfs_file_handle* h) { return std::ftell(saf_f(h)); }
int64_t saf_seek(retro_vfs_file_handle* h, int64_t pos, int o) {
  return std::fseek(saf_f(h), long(pos), o == RETRO_VFS_SEEK_POSITION_START ? SEEK_SET : o == RETRO_VFS_SEEK_POSITION_CURRENT ? SEEK_CUR : SEEK_END);
}
int64_t saf_size(retro_vfs_file_handle* h) {
  long p = std::ftell(saf_f(h)); std::fseek(saf_f(h), 0, SEEK_END);
  long n = std::ftell(saf_f(h)); std::fseek(saf_f(h), p, SEEK_SET);
  return n;
}
int64_t saf_read(retro_vfs_file_handle* h, void* t, uint64_t n) { return int64_t(std::fread(t, 1, n > 1000 ? 1000 : n, saf_f(h))); }
int64_t saf_write(retro_vfs_file_handle* h, const void* t, uint64_t n) { return int64_t(std::fwrite(t, 1, n, saf_f(h))); }
int saf_flush(retro_vfs_file_handle* h) { return std::fflush(saf_f(h)); }
int saf_stat(const char* p, int32_t* size) {
  struct stat st;
  if (stat(saf_real(p).c_str(), &st) != 0) return 0;
  if (size) *size = int32_t(st.st_size);
  return RETRO_VFS_STAT_IS_VALID | ((st.st_mode & S_IFMT) == S_IFDIR ? RETRO_VFS_STAT_IS_DIRECTORY : 0);
}
int saf_mkdir(const char* p) {
  std::error_code e;
  const std::string d = saf_real(p);
  if (std::filesystem::is_directory(d, e)) return -2;
  return std::filesystem::create_directory(d, e) ? 0 : -1;
}

}  // namespace

struct LibretroHost::Api {
  void (*set_environment)(retro_environment_t);
  void (*set_video_refresh)(retro_video_refresh_t);
  void (*set_audio_sample)(retro_audio_sample_t);
  void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
  void (*set_input_poll)(retro_input_poll_t);
  void (*set_input_state)(retro_input_state_t);
  void (*init)();
  void (*deinit)();
  void (*get_system_info)(retro_system_info*);
  void (*get_system_av_info)(retro_system_av_info*);
  void (*set_controller_port_device)(unsigned, unsigned);
  bool (*load_game)(const retro_game_info*);
  void (*unload_game)();
  void* (*get_memory_data)(unsigned);
  size_t (*get_memory_size)(unsigned);
  void (*run)();
  void (*reset)();
  size_t (*serialize_size)();
  bool (*serialize)(void*, size_t);
  bool (*unserialize)(const void*, size_t);
  int (*state_fingerprint)(char*, size_t);   // facultatif
};

LibretroHost::LibretroHost() : api_(new Api{}) { g_host = this; }

LibretroHost::~LibretroHost() {
  if (game_loaded_) unload_game();
  if (lib_) {
    api_->deinit();
    dlclose(lib_);
  }
  delete api_;
  g_host = nullptr;
}

bool LibretroHost::load_core(const std::string& path, std::string* error) {
  lib_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib_) {
    if (error) *error = dlerror();
    return false;
  }
  bool ok = true;
  auto get = [&](auto& fn, const char* name) {
    fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib_, name));
    if (!fn) {
      ok = false;
      if (error) *error = std::string("symbole absent : ") + name;
    }
  };
  get(api_->set_environment, "retro_set_environment");
  get(api_->set_video_refresh, "retro_set_video_refresh");
  get(api_->set_audio_sample, "retro_set_audio_sample");
  get(api_->set_audio_sample_batch, "retro_set_audio_sample_batch");
  get(api_->set_input_poll, "retro_set_input_poll");
  get(api_->set_input_state, "retro_set_input_state");
  get(api_->init, "retro_init");
  get(api_->deinit, "retro_deinit");
  get(api_->get_system_info, "retro_get_system_info");
  get(api_->get_system_av_info, "retro_get_system_av_info");
  get(api_->set_controller_port_device, "retro_set_controller_port_device");
  get(api_->load_game, "retro_load_game");
  get(api_->unload_game, "retro_unload_game");
  get(api_->get_memory_data, "retro_get_memory_data");
  get(api_->get_memory_size, "retro_get_memory_size");
  get(api_->run, "retro_run");
  get(api_->reset, "retro_reset");
  get(api_->serialize_size, "retro_serialize_size");
  get(api_->serialize, "retro_serialize");
  get(api_->unserialize, "retro_unserialize");
  api_->state_fingerprint = reinterpret_cast<int (*)(char*, size_t)>(dlsym(lib_, "mimas_state_fingerprint"));
  if (!ok) return false;
  retro_system_info info{};
  api_->get_system_info(&info);
  core_name_ = std::string(info.library_name ? info.library_name : "?") + " " + (info.library_version ? info.library_version : "");
  api_->set_environment(environ_cb);
  api_->set_video_refresh(video_cb);
  api_->set_audio_sample(audio_sample_cb);
  api_->set_audio_sample_batch(audio_batch_cb);
  api_->set_input_poll(input_poll_cb);
  api_->set_input_state(input_state_cb);
  api_->init();
  return true;
}

void LibretroHost::set_directories(const std::string& system_dir, const std::string& save_dir) {
  system_dir_ = system_dir;
  save_dir_ = save_dir;
}

void LibretroHost::set_option(const std::string& key, const std::string& value) {
  options_[key] = value;
  options_changed_ = true;
}

bool LibretroHost::load_game(const std::string& path, std::string* error) {
  retro_game_info game{};
  game.path = path.c_str();
  if (!api_->load_game(&game)) {
    if (error) *error = "le cœur refuse ce disque";
    return false;
  }
  api_->get_system_av_info(&av_);
  // MIMAS_WAV=fichier.wav : enregistre toute la sortie son du cœur (un fichier par
  // exécution ; un deuxième disque chargé dans la même exécution s'ajoute au même fichier).
  if (const char* wav = std::getenv("MIMAS_WAV"); wav && *wav && !wav_.is_open()) {
    if (!wav_.open(wav, static_cast<unsigned>(av_.timing.sample_rate + 0.5)))
      std::fprintf(stderr, "mimas : impossible d'écrire %s\n", wav);
  }
  if (hw_.context_type != RETRO_HW_CONTEXT_VULKAN) {
    if (error) *error = "le cœur n'a pas demandé de contexte Vulkan";
    return false;
  }
  if (!create_vulkan_device(error)) return false;
  // Manette numérique standard sur les deux ports (sans quoi le cœur ignore les boutons).
  api_->set_controller_port_device(0, port_device_[0]);
  api_->set_controller_port_device(1, port_device_[1]);
  for (unsigned p = 2; p < 12; ++p)
    if (port_device_[p] != ~0u) api_->set_controller_port_device(p, port_device_[p]);
  if (hw_.context_reset) hw_.context_reset();
  game_loaded_ = true;
  return true;
}

void LibretroHost::unload_game() {
  if (!game_loaded_) return;
  if (vk_device_) vkDeviceWaitIdle(vk_device_);
  if (hw_.context_destroy) hw_.context_destroy();
  api_->unload_game();
  destroy_vulkan_device();
  game_loaded_ = false;
  frame_valid_ = false;
}

std::vector<uint8_t> LibretroHost::read_work_ram(uint32_t offset, size_t size, bool low) const {
  std::vector<uint8_t> out;
  if (!game_loaded_) return out;
  const auto* ram = static_cast<const uint8_t*>(api_->get_memory_data(RETRO_MEMORY_SYSTEM_RAM | (low ? 0x100 : 0)));
  const size_t total = api_->get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
  if (!ram || offset >= total) return out;
  if (size > total - offset) size = total - offset;
  out.resize(size);
  // Le cœur range chaque mot de 16 bits dans l'ordre de l'hôte (petit-boutiste ici).
  for (size_t i = 0; i < size; ++i) out[i] = ram[(offset + i) ^ 1];
  return out;
}

void LibretroHost::run_frame() {
  frame_valid_ = false;
  // Mesure (MIMAS_TIMING=1) : temps dans retro_run et dans la soumission Vulkan de l'hôte.
  static const bool timing = std::getenv("MIMAS_TIMING") != nullptr;
  static double t_run = 0, t_submit = 0;
  static unsigned frames = 0;
  const auto t0 = std::chrono::steady_clock::now();
  api_->run();
  const auto t1 = std::chrono::steady_clock::now();
  submit_vulkan_frame();
  if (timing) {
    const auto t2 = std::chrono::steady_clock::now();
    t_run += std::chrono::duration<double>(t1 - t0).count();
    t_submit += std::chrono::duration<double>(t2 - t1).count();
    if (++frames % 1000 == 0) std::fprintf(stderr, "[hôte] %u images : retro_run %.2f s, soumission %.2f s\n", frames, t_run, t_submit);
  }
}

void LibretroHost::reset() { api_->reset(); }

bool LibretroHost::set_tray_open(bool open) {
  if (!game_loaded_ || !disk_.set_eject_state) return false;
  return disk_.set_eject_state(open);
}

bool LibretroHost::change_disc(const std::string& path) {
  if (!game_loaded_ || !disk_.set_eject_state || !disk_.add_image_index || !disk_.replace_image_index ||
      !disk_.set_image_index || !disk_.get_num_images)
    return false;
  if (!disk_.get_eject_state() && !disk_.set_eject_state(true)) return false;
  retro_game_info info{};
  info.path = path.c_str();
  // un nouvel emplacement à la fin, choisi puis inséré (le cœur garde les disques déjà vus)
  if (!disk_.add_image_index()) return false;
  const unsigned index = disk_.get_num_images() - 1;
  if (!disk_.replace_image_index(index, &info) || !disk_.set_image_index(index)) return false;
  return disk_.set_eject_state(false);
}

std::vector<uint8_t> LibretroHost::save_state() {
  std::vector<uint8_t> out;
  if (!game_loaded_) return out;
  out.resize(api_->serialize_size());
  if (out.empty() || !api_->serialize(out.data(), out.size())) out.clear();
  return out;
}

bool LibretroHost::load_state(const std::vector<uint8_t>& data) {
  return game_loaded_ && !data.empty() && api_->unserialize(data.data(), data.size());
}

std::string LibretroHost::state_fingerprint() {
  char text[1024] = "";
  if (!game_loaded_ || !api_->state_fingerprint || api_->state_fingerprint(text, sizeof text) != 0) return {};
  return text;
}

std::vector<uint8_t> LibretroHost::read_rgb() const { return read_rgb_vulkan(); }

// ---------------------------------------------------------------------------
// Rappels du cœur
// ---------------------------------------------------------------------------

void LibretroHost::log_cb(enum retro_log_level level, const char* fmt, ...) {
  if (g_host && g_host->quiet && level < RETRO_LOG_WARN) return;
  static const char* names[] = {"debug", "info", "warn", "erreur"};
  std::fprintf(stderr, "[mimas %s] ", names[level < 4 ? level : 3]);
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(stderr, fmt, ap);
  va_end(ap);
}

bool LibretroHost::environ_cb(unsigned cmd, void* data) {
  LibretroHost& h = *g_host;
  switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      static_cast<retro_log_callback*>(data)->log = log_cb;
      return true;
    case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
      static retro_vfs_interface vfs = [] {
        retro_vfs_interface v{};
        v.get_path = saf_path; v.open = saf_open; v.close = saf_close; v.size = saf_size; v.tell = saf_tell;
        v.seek = saf_seek; v.read = saf_read; v.write = saf_write; v.flush = saf_flush; v.stat = saf_stat; v.mkdir = saf_mkdir;
        return v;
      }();
      auto* i = static_cast<retro_vfs_interface_info*>(data);
      if ((!h.vfs_ && !std::getenv("MIMAS_SAF_ESSAI")) || i->required_interface_version > 3) return false;
      i->required_interface_version = 3;
      i->iface = h.vfs_ ? h.vfs_ : &vfs;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE:
      h.message_ = static_cast<const retro_message*>(data)->msg;
      return true;
    case RETRO_ENVIRONMENT_SHUTDOWN:   // le cœur demande l'arrêt (MIMAS_ARRET_OPCODE, libretro.c)
      h.shutdown_ = true;
      return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      *static_cast<const char**>(data) = h.system_dir_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *static_cast<const char**>(data) = h.save_dir_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
      *static_cast<unsigned*>(data) = RETRO_HW_CONTEXT_VULKAN;
      return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
      auto* hw = static_cast<retro_hw_render_callback*>(data);
      if (hw->context_type != RETRO_HW_CONTEXT_VULKAN) return false;
      h.hw_ = *hw;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE: {
      auto* ni = static_cast<const retro_hw_render_context_negotiation_interface*>(data);
      if (ni->interface_type != RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN) return false;
      h.vk_negotiation_ = data;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
      if (!h.vk_interface_) return false;
      *static_cast<const retro_hw_render_interface**>(data) = static_cast<const retro_hw_render_interface*>(h.vk_interface_);
      return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
      auto* var = static_cast<retro_variable*>(data);
      auto it = h.options_.find(var->key ? var->key : "");
      if (it == h.options_.end()) return false;
      var->value = it->second.c_str();
      return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
      *static_cast<bool*>(data) = h.options_changed_;
      h.options_changed_ = false;
      return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
      h.av_.geometry = *static_cast<const retro_game_geometry*>(data);
      return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
      // Le cœur annonce sa cadence une fois la machine démarrée (il ne lit la zone du disque
      // qu'à ce moment : 50 images par seconde pour un disque PAL), puis à chaque changement
      // (disque d'une autre zone, redémarrage, norme forcée).
      // La taille maximale reste celle retenue au chargement : l'image de rendu ne bouge pas.
      const auto* info = static_cast<const retro_system_av_info*>(data);
      h.av_.timing = info->timing;
      if (std::getenv("MIMAS_TRACE")) std::fprintf(stderr, "[hôte] cadence du cœur : %.2f images par seconde\n", info->timing.fps);
      h.av_.geometry.base_width = info->geometry.base_width;
      h.av_.geometry.base_height = info->geometry.base_height;
      h.av_.geometry.aspect_ratio = info->geometry.aspect_ratio;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_ROTATION:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
      return true;
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
      // version courte : les premiers membres sont les mêmes que ceux de la version étendue
      std::memset(&h.disk_, 0, sizeof h.disk_);
      std::memcpy(&h.disk_, data, sizeof(retro_disk_control_callback));
      return true;
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
      h.disk_ = *static_cast<const retro_disk_control_ext_callback*>(data);
      return true;
    case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION:
      *static_cast<unsigned*>(data) = 1;
      return true;
    default:
      return false;
  }
}

void LibretroHost::video_cb(const void* data, unsigned w, unsigned h, size_t) {
  if (hook_video) hook_video();
  if (data && g_host->vk_has_image_) {
    g_host->frame_w_ = w;
    g_host->frame_h_ = h;
    g_host->frame_valid_ = true;
  }
}

void LibretroHost::audio_sample_cb(int16_t l, int16_t r) {
  const int16_t s[2] = {l, r};
  g_host->wav_.write(s, 1);
  if (g_host->audio_) g_host->audio_(s, 1);
}

size_t LibretroHost::audio_batch_cb(const int16_t* data, size_t frames) {
  g_host->wav_.write(data, frames);
  if (g_host->audio_) g_host->audio_(data, frames);
  return frames;
}

void LibretroHost::input_poll_cb() {
  if (g_host && g_host->input_poll_) g_host->input_poll_();
}

int16_t LibretroHost::input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
  if (port > 1) return 0;
  if (hook_input_read && port == 0) hook_input_read(g_host->buttons_[0] | g_host->buttons_[1]);
  if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG) {
    const int16_t* a = g_host->analog_[port];
    if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) return id == RETRO_DEVICE_ID_ANALOG_X ? a[0] : id == RETRO_DEVICE_ID_ANALOG_Y ? a[1] : 0;
    if (index == RETRO_DEVICE_INDEX_ANALOG_BUTTON) return id == RETRO_DEVICE_ID_JOYPAD_L2 ? a[2] : id == RETRO_DEVICE_ID_JOYPAD_R2 ? a[3] : 0;
    return 0;
  }
  if ((device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
  const uint16_t b = g_host->buttons_[port];
  if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(b);
  return (b >> id) & 1;
}

void LibretroHost::set_port_device(unsigned port, unsigned device) {
  if (port > 11 || port_device_[port] == device) return;
  port_device_[port] = device;
  if (game_loaded_) api_->set_controller_port_device(port, device);
}

}  // namespace mimas
