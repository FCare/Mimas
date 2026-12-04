// kronos-run : frontal libretro sans fenêtre, pour les tests.
//
// Charge kronos_libretro.so, crée un contexte OpenGL 4.3 hors écran (EGL sans
// surface), fait tourner le jeu N images, appuie sur Start à intervalles
// réguliers si demandé, et écrit des captures PPM et une empreinte de l'image.
//
// Le BIOS est donné par chemin : le dossier système passé au cœur est un
// dossier temporaire qui contient un lien vers lui (rien n'est copié).
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <libretro.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

// --- fonctions OpenGL utiles, chargées par eglGetProcAddress ---
using GLuint = unsigned int;
using GLenum = unsigned int;
using GLint = int;
using GLsizei = int;
constexpr GLenum GL_FRAMEBUFFER = 0x8D40, GL_RENDERBUFFER = 0x8D41, GL_COLOR_ATTACHMENT0 = 0x8CE0,
                 GL_DEPTH_STENCIL_ATTACHMENT = 0x821A, GL_RGBA8 = 0x8058, GL_DEPTH24_STENCIL8 = 0x88F0,
                 GL_RGBA = 0x1908, GL_UNSIGNED_BYTE = 0x1401, GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
                 GL_VERSION = 0x1F02, GL_RENDERER = 0x1F01;
struct Gl {
  void (*GenFramebuffers)(GLsizei, GLuint*);
  void (*BindFramebuffer)(GLenum, GLuint);
  void (*GenRenderbuffers)(GLsizei, GLuint*);
  void (*BindRenderbuffer)(GLenum, GLuint);
  void (*RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
  void (*FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
  GLenum (*CheckFramebufferStatus)(GLenum);
  void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
  void (*Finish)();
  const unsigned char* (*GetString)(GLenum);
} gl;

template <typename T>
void load(T& fn, const char* name) {
  fn = reinterpret_cast<T>(eglGetProcAddress(name));
  if (!fn) {
    std::fprintf(stderr, "erreur : fonction OpenGL %s introuvable\n", name);
    std::exit(1);
  }
}

// --- état du frontal ---
struct State {
  std::string system_dir, save_dir;
  retro_hw_render_callback hw{};
  GLuint fbo = 0;
  unsigned fb_w = 0, fb_h = 0;
  unsigned last_w = 0, last_h = 0;
  bool frame_valid = false;
  unsigned pressed = 0;  // masque de boutons du joueur 1
  uint64_t audio_frames = 0;
  bool quiet = false;
} st;

void log_cb(enum retro_log_level level, const char* fmt, ...) {
  if (st.quiet && level < RETRO_LOG_WARN) return;
  static const char* names[] = {"debug", "info", "warn", "erreur"};
  std::fprintf(stderr, "[kronos %s] ", names[level < 4 ? level : 3]);
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(stderr, fmt, ap);
  va_end(ap);
}

uintptr_t get_fb() { return st.fbo; }
retro_proc_address_t get_proc(const char* sym) { return reinterpret_cast<retro_proc_address_t>(eglGetProcAddress(sym)); }

bool environ_cb(unsigned cmd, void* data) {
  switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      static_cast<retro_log_callback*>(data)->log = log_cb;
      return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      *static_cast<const char**>(data) = st.system_dir.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *static_cast<const char**>(data) = st.save_dir.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
      *static_cast<unsigned*>(data) = RETRO_HW_CONTEXT_OPENGL_CORE;
      return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
      auto* hw = static_cast<retro_hw_render_callback*>(data);
      if (hw->context_type != RETRO_HW_CONTEXT_OPENGL_CORE && hw->context_type != RETRO_HW_CONTEXT_OPENGL) return false;
      hw->get_current_framebuffer = get_fb;
      hw->get_proc_address = get_proc;
      st.hw = *hw;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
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
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
      return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
      *static_cast<bool*>(data) = false;
      return true;
    default:
      return false;  // options : valeurs par défaut du cœur
  }
}

void video_cb(const void* data, unsigned w, unsigned h, size_t) {
  if (data == RETRO_HW_FRAME_BUFFER_VALID) {
    st.last_w = w;
    st.last_h = h;
    st.frame_valid = true;
  }
}
void audio_cb(int16_t, int16_t) { ++st.audio_frames; }
size_t audio_batch_cb(const int16_t*, size_t frames) {
  st.audio_frames += frames;
  return frames;
}
void input_poll_cb() {}
int16_t input_state_cb(unsigned port, unsigned device, unsigned, unsigned id) {
  if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
  if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(st.pressed);
  return (st.pressed >> id) & 1;
}

// Lit l'image courante (origine en bas à gauche en OpenGL) en RVB, de haut en bas.
std::vector<uint8_t> read_frame(unsigned w, unsigned h) {
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4), rgb(static_cast<size_t>(w) * h * 3);
  gl.BindFramebuffer(GL_FRAMEBUFFER, st.fbo);
  gl.ReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  for (unsigned y = 0; y < h; ++y)
    for (unsigned x = 0; x < w; ++x)
      for (unsigned c = 0; c < 3; ++c) rgb[(y * w + x) * 3 + c] = rgba[((h - 1 - y) * w + x) * 4 + c];
  return rgb;
}

void write_ppm(const std::string& path, const std::vector<uint8_t>& rgb, unsigned w, unsigned h) {
  if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    std::fwrite(rgb.data(), 1, rgb.size(), f);
    std::fclose(f);
  }
}

uint64_t fnv(const std::vector<uint8_t>& v) {
  uint64_t h = 1469598103934665603ull;
  for (uint8_t b : v) h = (h ^ b) * 1099511628211ull;
  return h;
}

template <typename T>
T sym(void* lib, const char* name) {
  void* p = dlsym(lib, name);
  if (!p) {
    std::fprintf(stderr, "erreur : symbole %s absent du cœur\n", name);
    std::exit(1);
  }
  return reinterpret_cast<T>(p);
}

void usage(const char* argv0) {
  std::fprintf(stderr,
               "usage : %s --core <kronos_libretro.so> --bios <bios> --disc <image> [--frames N]\n"
               "          [--screenshot <préfixe>] [--screenshot-every N] [--tap-start N] [--quiet]\n",
               argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::string core, bios, disc, shot;
  unsigned frames = 600, shot_every = 0, tap_start = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--core") core = next();
    else if (a == "--bios") bios = next();
    else if (a == "--disc") disc = next();
    else if (a == "--frames") frames = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--screenshot") shot = next();
    else if (a == "--screenshot-every") shot_every = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--tap-start") tap_start = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--quiet") st.quiet = true;
    else {
      usage(argv[0]);
      return 2;
    }
  }
  if (core.empty() || bios.empty() || disc.empty()) {
    usage(argv[0]);
    return 2;
  }

  // Dossier système temporaire avec un lien vers le BIOS.
  const fs::path tmp = fs::temp_directory_path() / ("kronos-run-" + std::to_string(getpid()));
  fs::create_directories(tmp / "kronos");
  fs::create_symlink(fs::absolute(bios), tmp / "kronos" / "saturn_bios.bin");
  st.system_dir = tmp.string();
  st.save_dir = tmp.string();

  // Contexte OpenGL 4.3 cœur, sans surface.
  auto get_platform_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay dpy = get_platform_display ? get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                        : eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLint major = 0, minor = 0;
  if (!eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_API)) {
    std::fprintf(stderr, "erreur : initialisation EGL\n");
    return 1;
  }
  const EGLint cfg_attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig cfg;
  EGLint ncfg = 0;
  eglChooseConfig(dpy, cfg_attr, &cfg, 1, &ncfg);
  const EGLint ctx_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                             EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, ncfg ? cfg : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attr);
  if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
    std::fprintf(stderr, "erreur : contexte OpenGL 4.3 indisponible\n");
    return 1;
  }
  load(gl.GenFramebuffers, "glGenFramebuffers");
  load(gl.BindFramebuffer, "glBindFramebuffer");
  load(gl.GenRenderbuffers, "glGenRenderbuffers");
  load(gl.BindRenderbuffer, "glBindRenderbuffer");
  load(gl.RenderbufferStorage, "glRenderbufferStorage");
  load(gl.FramebufferRenderbuffer, "glFramebufferRenderbuffer");
  load(gl.CheckFramebufferStatus, "glCheckFramebufferStatus");
  load(gl.ReadPixels, "glReadPixels");
  load(gl.Finish, "glFinish");
  load(gl.GetString, "glGetString");
  if (!st.quiet) std::fprintf(stderr, "OpenGL %s sur %s\n", gl.GetString(GL_VERSION), gl.GetString(GL_RENDERER));

  // Cœur libretro.
  void* lib = dlopen(core.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    std::fprintf(stderr, "erreur : %s\n", dlerror());
    return 1;
  }
  sym<void (*)(retro_environment_t)>(lib, "retro_set_environment")(environ_cb);
  sym<void (*)(retro_video_refresh_t)>(lib, "retro_set_video_refresh")(video_cb);
  sym<void (*)(retro_audio_sample_t)>(lib, "retro_set_audio_sample")(audio_cb);
  sym<void (*)(retro_audio_sample_batch_t)>(lib, "retro_set_audio_sample_batch")(audio_batch_cb);
  sym<void (*)(retro_input_poll_t)>(lib, "retro_set_input_poll")(input_poll_cb);
  sym<void (*)(retro_input_state_t)>(lib, "retro_set_input_state")(input_state_cb);
  sym<void (*)()>(lib, "retro_init")();

  retro_game_info game{};
  const std::string disc_abs = fs::absolute(disc).string();
  game.path = disc_abs.c_str();
  if (!sym<bool (*)(const retro_game_info*)>(lib, "retro_load_game")(&game)) {
    std::fprintf(stderr, "erreur : le cœur refuse le jeu\n");
    return 1;
  }
  retro_system_av_info av{};
  sym<void (*)(retro_system_av_info*)>(lib, "retro_get_system_av_info")(&av);
  st.fb_w = av.geometry.max_width;
  st.fb_h = av.geometry.max_height;

  // Tampon d'image donné au cœur.
  GLuint color = 0, depth = 0;
  gl.GenFramebuffers(1, &st.fbo);
  gl.BindFramebuffer(GL_FRAMEBUFFER, st.fbo);
  gl.GenRenderbuffers(1, &color);
  gl.BindRenderbuffer(GL_RENDERBUFFER, color);
  gl.RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, static_cast<GLsizei>(st.fb_w), static_cast<GLsizei>(st.fb_h));
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
  gl.GenRenderbuffers(1, &depth);
  gl.BindRenderbuffer(GL_RENDERBUFFER, depth);
  gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, static_cast<GLsizei>(st.fb_w), static_cast<GLsizei>(st.fb_h));
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
  if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    std::fprintf(stderr, "erreur : tampon d'image incomplet\n");
    return 1;
  }
  if (st.hw.context_reset) st.hw.context_reset();

  auto run = sym<void (*)()>(lib, "retro_run");
  std::vector<uint8_t> last;
  unsigned pending_shot = 0;  // numéro d'image de la capture en attente d'une image valide
  for (unsigned f = 1; f <= frames; ++f) {
    // Start enfoncé pendant 4 images toutes les `tap_start` images.
    st.pressed = (tap_start && f >= tap_start && (f % tap_start) < 4) ? (1u << RETRO_DEVICE_ID_JOYPAD_START) : 0;
    st.frame_valid = false;
    run();
    // Le cœur ne rend pas toujours une image (image sautée) : une capture demandée
    // est faite à la première image valide qui suit.
    if (!shot.empty() && ((shot_every && f % shot_every == 0) || f == frames)) pending_shot = f;
    if ((pending_shot || f == frames) && st.frame_valid && st.last_w && st.last_h) {
      gl.Finish();
      last = read_frame(st.last_w, st.last_h);
      if (pending_shot) write_ppm(shot + "." + std::to_string(pending_shot) + ".ppm", last, st.last_w, st.last_h);
      pending_shot = 0;
    }
  }
  std::printf("%u images ; dernière image %ux%u ; son %llu échantillons ; empreinte %016llX\n", frames, st.last_w, st.last_h,
              static_cast<unsigned long long>(st.audio_frames), static_cast<unsigned long long>(fnv(last)));

  sym<void (*)()>(lib, "retro_unload_game")();
  sym<void (*)()>(lib, "retro_deinit")();
  std::error_code ec;
  fs::remove_all(tmp, ec);
  return 0;
}
