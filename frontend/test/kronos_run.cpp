// kronos-run : frontal libretro sans fenêtre, pour les tests.
//
// Crée un contexte OpenGL 4.3 hors écran (EGL sans surface) ou, avec --vulkan, une
// instance Vulkan sans fenêtre, fait tourner le jeu
// N images, appuie sur Start à intervalles réguliers si demandé, et écrit des
// captures PPM et une empreinte de la dernière image.
//
// Le BIOS est donné par chemin : le dossier système passé au cœur est un
// dossier temporaire qui contient un lien vers lui (rien n'est copié).
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "host/libretro_host.h"

namespace fs = std::filesystem;

namespace {

void* egl_proc(const char* name) { return reinterpret_cast<void*>(eglGetProcAddress(name)); }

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

bool make_gl_context(bool quiet) {
  auto get_platform_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay dpy = get_platform_display ? get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                        : eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLint major = 0, minor = 0;
  if (!eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_API)) return false;
  const EGLint cfg_attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig cfg;
  EGLint ncfg = 0;
  eglChooseConfig(dpy, cfg_attr, &cfg, 1, &ncfg);
  const EGLint ctx_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                             EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, ncfg ? cfg : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attr);
  if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) return false;
  auto get_string = reinterpret_cast<const char* (*)(unsigned)>(eglGetProcAddress("glGetString"));
  if (!quiet && get_string) std::fprintf(stderr, "OpenGL %s sur %s\n", get_string(0x1F02), get_string(0x1F01));
  return true;
}

// Instance Vulkan sans fenêtre et premier GPU (discret de préférence).
bool make_vulkan(kronos::LibretroHost::VulkanSetup* out, bool quiet) {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "kronos-run";
  app.apiVersion = VK_API_VERSION_1_2;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  VkInstance inst;
  if (vkCreateInstance(&ici, nullptr, &inst) != VK_SUCCESS) return false;
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(inst, &n, nullptr);
  std::vector<VkPhysicalDevice> gpus(n);
  vkEnumeratePhysicalDevices(inst, &n, gpus.data());
  if (gpus.empty()) return false;
  VkPhysicalDevice pick = gpus[0];
  for (VkPhysicalDevice g : gpus) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(g, &p);
    if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
      pick = g;
      break;
    }
  }
  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(pick, &p);
  if (!quiet) std::fprintf(stderr, "Vulkan %u.%u sur %s\n", VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), p.deviceName);
  out->instance = inst;
  out->gpu = pick;
  out->get_instance_proc_addr = vkGetInstanceProcAddr;
  return true;
}

void usage(const char* argv0) {
  std::fprintf(stderr,
               "usage : %s --core <kronos_libretro.so> --bios <bios> --disc <image> [--frames N]\n"
               "          [--screenshot <préfixe>] [--screenshot-every N] [--tap-start N] [--vulkan] [--quiet] [--pace]\n",
               argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::string core, bios, disc, shot;
  unsigned frames = 600, shot_every = 0, tap_start = 0;
  bool quiet = false, vulkan = false;
  bool pace = false;  // --pace : 60 images par seconde (comme un frontal), pour mesurer le processeur consommé au rythme réel
  std::vector<std::pair<std::string, std::string>> options;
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
    else if (a == "--quiet") quiet = true;
    else if (a == "--vulkan") vulkan = true;
    else if (a == "--pace") pace = true;
    else if (a == "--option") {
      const std::string kv = next();
      const auto eq = kv.find('=');
      if (eq != std::string::npos) options.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
    }
    else {
      usage(argv[0]);
      return 2;
    }
  }
  if (core.empty() || bios.empty() || disc.empty()) {
    usage(argv[0]);
    return 2;
  }

  const fs::path tmp = fs::temp_directory_path() / ("kronos-run-" + std::to_string(getpid()));
  fs::create_directories(tmp / "kronos");
  fs::create_symlink(fs::absolute(bios), tmp / "kronos" / "saturn_bios.bin");

  kronos::LibretroHost::VulkanSetup vk;
  if (vulkan) {
    if (!make_vulkan(&vk, quiet)) {
      std::fprintf(stderr, "erreur : instance Vulkan indisponible\n");
      return 1;
    }
  } else if (!make_gl_context(quiet)) {
    std::fprintf(stderr, "erreur : contexte OpenGL 4.3 hors écran indisponible\n");
    return 1;
  }

  uint64_t audio_frames = 0;
  std::string error;
  {
    kronos::LibretroHost host;
    host.quiet = quiet;
    host.set_audio_sink([&audio_frames](const int16_t*, size_t n) { audio_frames += n; });
    host.set_directories(tmp.string(), tmp.string());
    for (const auto& [k, v] : options) host.set_option(k, v);
    if (vulkan) {
      host.set_renderer(kronos::LibretroHost::Renderer::Vulkan);
      host.set_vulkan(vk);
    }
    if (!host.load_core(core, &error) || !host.load_game(fs::absolute(disc).string(), vulkan ? nullptr : egl_proc, &error)) {
      std::fprintf(stderr, "erreur : %s\n", error.c_str());
      return 1;
    }
    std::vector<uint8_t> last;
    unsigned pending_shot = 0;  // capture en attente d'une image valide (le cœur saute parfois des images)
    const auto pace_start = std::chrono::steady_clock::now();
    for (unsigned f = 1; f <= frames; ++f) {
      if (pace) std::this_thread::sleep_until(pace_start + std::chrono::microseconds(16683ll * (f - 1)));
      // Start enfoncé pendant 4 images toutes les `tap_start` images.
      host.set_buttons(0, (tap_start && f >= tap_start && (f % tap_start) < 4) ? (1u << RETRO_DEVICE_ID_JOYPAD_START) : 0);
      host.run_frame();
      if (!shot.empty() && ((shot_every && f % shot_every == 0) || f == frames)) pending_shot = f;
      if ((pending_shot || f == frames) && host.frame_valid()) {
        last = host.read_rgb();
        if (pending_shot) write_ppm(shot + "." + std::to_string(pending_shot) + ".ppm", last, host.frame_width(), host.frame_height());
        pending_shot = 0;
      }
    }
    std::printf("%u images ; dernière image %ux%u ; son %llu échantillons ; empreinte %016llX\n", frames, host.frame_width(),
                host.frame_height(), static_cast<unsigned long long>(audio_frames), static_cast<unsigned long long>(fnv(last)));
  }
  std::error_code ec;
  fs::remove_all(tmp, ec);
  return 0;
}
