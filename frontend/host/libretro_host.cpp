#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "libretro_host.h"

#include <libretro_vulkan.h>

#include <dlfcn.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace kronos {

namespace {
LibretroHost* g_host = nullptr;

// Fonctions OpenGL nécessaires à l'hôte (chargées par le get_proc du frontal).
using GLuint = unsigned int;
using GLenum = unsigned int;
using GLint = int;
using GLsizei = int;
constexpr GLenum GL_FRAMEBUFFER = 0x8D40, GL_RENDERBUFFER = 0x8D41, GL_COLOR_ATTACHMENT0 = 0x8CE0,
                 GL_DEPTH_STENCIL_ATTACHMENT = 0x821A, GL_RGBA8 = 0x8058, GL_DEPTH24_STENCIL8 = 0x88F0,
                 GL_RGBA = 0x1908, GL_UNSIGNED_BYTE = 0x1401, GL_TEXTURE_2D = 0x0DE1,
                 GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_MAG_FILTER = 0x2800, GL_NEAREST = 0x2600;
struct Gl {
  void (*GenFramebuffers)(GLsizei, GLuint*);
  void (*DeleteFramebuffers)(GLsizei, const GLuint*);
  void (*BindFramebuffer)(GLenum, GLuint);
  void (*GenRenderbuffers)(GLsizei, GLuint*);
  void (*DeleteRenderbuffers)(GLsizei, const GLuint*);
  void (*BindRenderbuffer)(GLenum, GLuint);
  void (*RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
  void (*FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
  void (*FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
  void (*GenTextures)(GLsizei, GLuint*);
  void (*DeleteTextures)(GLsizei, const GLuint*);
  void (*BindTexture)(GLenum, GLuint);
  void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
  void (*TexParameteri)(GLenum, GLenum, GLint);
  void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
  void (*Finish)();
};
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
  Gl gl;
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

bool LibretroHost::load_game(const std::string& path, GetProc get_proc, std::string* error) {
  get_proc_ = get_proc;
  Gl& gl = api_->gl;
  if (renderer_ == Renderer::Vulkan) {
    retro_game_info game{};
    game.path = path.c_str();
    if (!api_->load_game(&game)) {
      if (error) *error = "le cœur refuse ce disque";
      return false;
    }
    api_->get_system_av_info(&av_);
    if (hw_.context_type == RETRO_HW_CONTEXT_VULKAN) {
      using_vulkan_ = true;
      if (!create_vulkan_device(error)) return false;
    } else {
      if (error) *error = "le cœur n'a pas demandé de contexte Vulkan";
      return false;
    }
    api_->set_controller_port_device(0, port_device_[0]);
    api_->set_controller_port_device(1, port_device_[1]);
    if (hw_.context_reset) hw_.context_reset();
    game_loaded_ = true;
    return true;
  }
  auto load = [&](auto& fn, const char* name) {
    fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(get_proc(name));
    return fn != nullptr;
  };
  bool ok = load(gl.GenFramebuffers, "glGenFramebuffers") && load(gl.DeleteFramebuffers, "glDeleteFramebuffers") &&
            load(gl.BindFramebuffer, "glBindFramebuffer") && load(gl.GenRenderbuffers, "glGenRenderbuffers") &&
            load(gl.DeleteRenderbuffers, "glDeleteRenderbuffers") && load(gl.BindRenderbuffer, "glBindRenderbuffer") &&
            load(gl.RenderbufferStorage, "glRenderbufferStorage") &&
            load(gl.FramebufferRenderbuffer, "glFramebufferRenderbuffer") &&
            load(gl.FramebufferTexture2D, "glFramebufferTexture2D") && load(gl.GenTextures, "glGenTextures") &&
            load(gl.DeleteTextures, "glDeleteTextures") && load(gl.BindTexture, "glBindTexture") &&
            load(gl.TexImage2D, "glTexImage2D") && load(gl.TexParameteri, "glTexParameteri") &&
            load(gl.ReadPixels, "glReadPixels") && load(gl.Finish, "glFinish");
  if (!ok) {
    if (error) *error = "fonctions OpenGL introuvables";
    return false;
  }
  retro_game_info game{};
  game.path = path.c_str();
  if (!api_->load_game(&game)) {
    if (error) *error = "le cœur refuse ce disque";
    return false;
  }
  api_->get_system_av_info(&av_);
  create_framebuffer();
  // Manette numérique standard sur les deux ports (sans quoi le cœur ignore les boutons).
  api_->set_controller_port_device(0, port_device_[0]);
  api_->set_controller_port_device(1, port_device_[1]);
  if (hw_.context_reset) hw_.context_reset();
  game_loaded_ = true;
  return true;
}

void LibretroHost::unload_game() {
  if (!game_loaded_) return;
  if (using_vulkan_ && vk_device_) vkDeviceWaitIdle(vk_device_);
  if (hw_.context_destroy) hw_.context_destroy();
  api_->unload_game();
  if (using_vulkan_) destroy_vulkan_device();
  else destroy_framebuffer();
  game_loaded_ = false;
  frame_valid_ = false;
}

void LibretroHost::create_framebuffer() {
  Gl& gl = api_->gl;
  fb_w_ = av_.geometry.max_width;
  fb_h_ = av_.geometry.max_height;
  gl.GenTextures(1, &color_tex_);
  gl.BindTexture(GL_TEXTURE_2D, color_tex_);
  gl.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA8), static_cast<GLsizei>(fb_w_), static_cast<GLsizei>(fb_h_), 0,
                GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_NEAREST));
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
  gl.BindTexture(GL_TEXTURE_2D, 0);
  gl.GenRenderbuffers(1, &depth_rb_);
  gl.BindRenderbuffer(GL_RENDERBUFFER, depth_rb_);
  gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, static_cast<GLsizei>(fb_w_), static_cast<GLsizei>(fb_h_));
  gl.GenFramebuffers(1, &fbo_);
  gl.BindFramebuffer(GL_FRAMEBUFFER, fbo_);
  gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_tex_, 0);
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth_rb_);
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

void LibretroHost::destroy_framebuffer() {
  Gl& gl = api_->gl;
  if (fbo_) gl.DeleteFramebuffers(1, &fbo_);
  if (depth_rb_) gl.DeleteRenderbuffers(1, &depth_rb_);
  if (color_tex_) gl.DeleteTextures(1, &color_tex_);
  fbo_ = depth_rb_ = color_tex_ = 0;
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
  // Mesure (KRONOS_TIMING=1) : temps dans retro_run et dans la soumission Vulkan de l'hôte.
  static const bool timing = std::getenv("KRONOS_TIMING") != nullptr;
  static double t_run = 0, t_submit = 0;
  static unsigned frames = 0;
  const auto t0 = std::chrono::steady_clock::now();
  api_->run();
  const auto t1 = std::chrono::steady_clock::now();
  if (using_vulkan_) submit_vulkan_frame();
  if (timing) {
    const auto t2 = std::chrono::steady_clock::now();
    t_run += std::chrono::duration<double>(t1 - t0).count();
    t_submit += std::chrono::duration<double>(t2 - t1).count();
    if (++frames % 1000 == 0) std::fprintf(stderr, "[hôte] %u images : retro_run %.2f s, soumission %.2f s\n", frames, t_run, t_submit);
  }
}

void LibretroHost::reset() { api_->reset(); }

bool LibretroHost::load_state(const std::vector<uint8_t>& state) {
  return game_loaded_ && !state.empty() && api_->unserialize(state.data(), state.size());
}

std::vector<uint8_t> LibretroHost::save_state() {
  std::vector<uint8_t> out;
  if (!game_loaded_) return out;
  out.resize(api_->serialize_size());
  if (out.empty() || !api_->serialize(out.data(), out.size())) out.clear();
  return out;
}

std::vector<uint8_t> LibretroHost::read_rgb() const {
  if (using_vulkan_) return read_rgb_vulkan();
  const unsigned w = frame_w_, h = frame_h_;
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4), rgb(static_cast<size_t>(w) * h * 3);
  if (!w || !h) return rgb;
  const Gl& gl = api_->gl;
  gl.Finish();
  gl.BindFramebuffer(GL_FRAMEBUFFER, fbo_);
  gl.ReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
  for (unsigned y = 0; y < h; ++y)
    for (unsigned x = 0; x < w; ++x)
      for (unsigned c = 0; c < 3; ++c) rgb[(y * w + x) * 3 + c] = rgba[((h - 1 - y) * w + x) * 4 + c];
  return rgb;
}

// ---------------------------------------------------------------------------
// Rappels du cœur
// ---------------------------------------------------------------------------

void LibretroHost::log_cb(enum retro_log_level level, const char* fmt, ...) {
  if (g_host && g_host->quiet && level < RETRO_LOG_WARN) return;
  static const char* names[] = {"debug", "info", "warn", "erreur"};
  std::fprintf(stderr, "[kronos %s] ", names[level < 4 ? level : 3]);
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(stderr, fmt, ap);
  va_end(ap);
}

uintptr_t LibretroHost::get_framebuffer_cb() { return g_host->fbo_; }

retro_proc_address_t LibretroHost::get_proc_cb(const char* sym) {
  return reinterpret_cast<retro_proc_address_t>(g_host->get_proc_(sym));
}

bool LibretroHost::environ_cb(unsigned cmd, void* data) {
  LibretroHost& h = *g_host;
  switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      static_cast<retro_log_callback*>(data)->log = log_cb;
      return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      *static_cast<const char**>(data) = h.system_dir_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *static_cast<const char**>(data) = h.save_dir_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
      *static_cast<unsigned*>(data) = h.renderer_ == Renderer::Vulkan ? RETRO_HW_CONTEXT_VULKAN : RETRO_HW_CONTEXT_OPENGL_CORE;
      return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
      auto* hw = static_cast<retro_hw_render_callback*>(data);
      if (hw->context_type == RETRO_HW_CONTEXT_VULKAN) {
        if (h.renderer_ != Renderer::Vulkan) return false;
        h.hw_ = *hw;
        return true;
      }
      if (h.renderer_ != Renderer::OpenGL) return false;
      if (hw->context_type != RETRO_HW_CONTEXT_OPENGL_CORE && hw->context_type != RETRO_HW_CONTEXT_OPENGL) return false;
      hw->get_current_framebuffer = get_framebuffer_cb;
      hw->get_proc_address = get_proc_cb;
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
      if (!h.using_vulkan_ || !h.vk_interface_) return false;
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
      if (std::getenv("KRONOS_TRACE")) std::fprintf(stderr, "[hôte] cadence du cœur : %.2f images par seconde\n", info->timing.fps);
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
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
      return true;
    default:
      return false;
  }
}

void LibretroHost::video_cb(const void* data, unsigned w, unsigned h, size_t) {
  if (data == RETRO_HW_FRAME_BUFFER_VALID || (g_host->using_vulkan_ && data && g_host->vk_has_image_)) {
    g_host->frame_w_ = w;
    g_host->frame_h_ = h;
    g_host->frame_valid_ = true;
  }
}

void LibretroHost::audio_sample_cb(int16_t l, int16_t r) {
  const int16_t s[2] = {l, r};
  if (g_host->audio_) g_host->audio_(s, 1);
}

size_t LibretroHost::audio_batch_cb(const int16_t* data, size_t frames) {
  if (g_host->audio_) g_host->audio_(data, frames);
  return frames;
}

void LibretroHost::input_poll_cb() {}

int16_t LibretroHost::input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
  if (port > 1) return 0;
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
  if (port > 1 || port_device_[port] == device) return;
  port_device_[port] = device;
  if (game_loaded_) api_->set_controller_port_device(port, device);
}

}  // namespace kronos
