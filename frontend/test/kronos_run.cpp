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
               "          [--screenshot <préfixe>] [--screenshot-every N] [--tap-start N] [--vulkan] [--quiet] [--pace] [--reset-at N]\n"
               "          [--son]              ajoute l'empreinte du son à la ligne de résultat\n"
               "          [--state <fichier.yss>] [--state-at N]   charge une sauvegarde d'état à l'image N (120 par défaut)\n"
               "          [--state-out <préfixe>] [--state-every N]   écrit une sauvegarde d'état toutes les N images\n"
               "          [--tap <bouton>:<début>:<période>]   appuie 4 images sur a, b, c, x, y, z, l, r, start, haut, bas, gauche, droite\n"
               "          [--banc <préfixe>]   banc matériel (tests/materiel) : s'arrête quand le programme de test\n"
               "                               a fini, écrit <préfixe>.bin (bloc de résultats) et les captures de scènes\n",
               argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::string core, bios, disc, shot, banc, state_in, state_out;
  unsigned state_at = 120, state_every = 0;
  struct Tap { unsigned mask, debut, periode; };
  std::vector<Tap> taps;
  unsigned frames = 600, shot_every = 0, tap_start = 0;
  bool quiet = false, vulkan = false, son = false;
  unsigned reset_at = 0;  // --reset-at N : redémarre la machine à l'image N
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
    else if (a == "--banc") banc = next();
    else if (a == "--state") state_in = next();
    else if (a == "--state-at") state_at = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--state-out") state_out = next();
    else if (a == "--state-every") state_every = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--tap") {
      // Manette numérique Saturn vue par le cœur (libretro.c) : A = B libretro, B = A, C = R, X = Y, Y = X, Z = L.
      static const std::pair<const char*, unsigned> noms[] = {
          {"a", RETRO_DEVICE_ID_JOYPAD_B}, {"b", RETRO_DEVICE_ID_JOYPAD_A}, {"c", RETRO_DEVICE_ID_JOYPAD_R},
          {"x", RETRO_DEVICE_ID_JOYPAD_Y}, {"y", RETRO_DEVICE_ID_JOYPAD_X}, {"z", RETRO_DEVICE_ID_JOYPAD_L},
          {"l", RETRO_DEVICE_ID_JOYPAD_L2}, {"r", RETRO_DEVICE_ID_JOYPAD_R2}, {"start", RETRO_DEVICE_ID_JOYPAD_START},
          {"haut", RETRO_DEVICE_ID_JOYPAD_UP}, {"bas", RETRO_DEVICE_ID_JOYPAD_DOWN},
          {"gauche", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"droite", RETRO_DEVICE_ID_JOYPAD_RIGHT}};
      const std::string v = next();
      const auto p1 = v.find(':'), p2 = v.find(':', p1 + 1);
      if (p1 != std::string::npos && p2 != std::string::npos)
        for (const auto& [nom, id] : noms)
          if (v.substr(0, p1) == nom)
            taps.push_back({1u << id, static_cast<unsigned>(std::atoi(v.c_str() + p1 + 1)), static_cast<unsigned>(std::atoi(v.c_str() + p2 + 1))});
    }
    else if (a == "--quiet") quiet = true;
    else if (a == "--son") son = true;
    else if (a == "--vulkan") vulkan = true;
    else if (a == "--pace") pace = true;
    else if (a == "--reset-at") reset_at = static_cast<unsigned>(std::atoi(next()));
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

  uint64_t audio_frames = 0, audio_hash = 14695981039346656037ull;
  std::string error;
  {
    kronos::LibretroHost host;
    host.quiet = quiet;
    host.set_audio_sink([&audio_frames, &audio_hash](const int16_t* s, size_t n) {
      audio_frames += n;
      for (size_t k = 0; k < n * 2; ++k) audio_hash = (audio_hash ^ static_cast<uint16_t>(s[k])) * 1099511628211ull;   // deux voies par échantillon
    });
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
    // Banc matériel : le programme de test tient un bloc de résultats en 0x06080000
    // (tests/materiel/rom/banc.h). Mot 1 : terminé ; mot 3 : scène à capturer.
    const uint32_t banc_offset = 0x80000;
    auto mot = [](const std::vector<uint8_t>& v, size_t i) {
      return i * 4 + 3 < v.size() ? (uint32_t(v[i * 4]) << 24) | (uint32_t(v[i * 4 + 1]) << 16) | (uint32_t(v[i * 4 + 2]) << 8) | v[i * 4 + 3] : 0u;
    };
    uint32_t banc_scene = 0, banc_capture = 0;
    unsigned banc_attente = 0;
    bool banc_fini = false;
    double cadence = 0;
    for (unsigned f = 1; f <= frames && !banc_fini; ++f) {
      if (pace) std::this_thread::sleep_until(pace_start + std::chrono::microseconds(16683ll * (f - 1)));
      // Start enfoncé pendant 4 images toutes les `tap_start` images.
      unsigned boutons = (tap_start && f >= tap_start && (f % tap_start) < 4) ? (1u << RETRO_DEVICE_ID_JOYPAD_START) : 0;
      for (const Tap& t : taps)
        if (f >= t.debut && t.periode && ((f - t.debut) % t.periode) < 4) boutons |= t.mask;
      host.set_buttons(0, static_cast<uint16_t>(boutons));
      if (!state_in.empty() && f == state_at) {
        std::vector<uint8_t> etat;
        if (std::FILE* in = std::fopen(state_in.c_str(), "rb")) {
          std::fseek(in, 0, SEEK_END);
          etat.resize(static_cast<size_t>(std::ftell(in)));
          std::fseek(in, 0, SEEK_SET);
          if (std::fread(etat.data(), 1, etat.size(), in) != etat.size()) etat.clear();
          std::fclose(in);
        }
        const bool ok = host.load_state(etat);
        std::printf("sauvegarde d'état %s à l'image %u\n", ok ? "chargée" : "REFUSÉE", f);
        if (!ok) return 4;
      }
      if (reset_at && f == reset_at) host.reset();
      host.run_frame();
      if (!state_out.empty() && state_every && f > state_at && (f - state_at) % state_every == 0) {
        const std::vector<uint8_t> etat = host.save_state();
        if (std::FILE* out = std::fopen((state_out + "." + std::to_string(f) + ".yss").c_str(), "wb")) {
          std::fwrite(etat.data(), 1, etat.size(), out);
          std::fclose(out);
        }
      }
      // KRONOS_TRACE : cadence annoncée par le cœur, à chaque changement (50 pour un disque PAL).
      if (cadence != host.av_info().timing.fps) {
        cadence = host.av_info().timing.fps;
        if (std::getenv("KRONOS_TRACE")) std::fprintf(stderr, "[kronos-run] image %u : cadence du cœur %.2f images par seconde\n", f, cadence);
      }
      if (!shot.empty() && ((shot_every && f % shot_every == 0) || f == frames)) pending_shot = f;
      if ((pending_shot || f == frames) && host.frame_valid()) {
        last = host.read_rgb();
        if (pending_shot) write_ppm(shot + "." + std::to_string(pending_shot) + ".ppm", last, host.frame_width(), host.frame_height());
        pending_shot = 0;
      }
      if (!banc.empty()) {
        const std::vector<uint8_t> tete = host.read_work_ram(banc_offset, 0x40);
        if (mot(tete, 0) == 0x4B424D31) {
          const uint32_t scene = mot(tete, 3);
          if (scene != banc_scene) {  // nouvelle scène : capture trois images plus tard
            banc_scene = banc_capture = scene;
            banc_attente = 3;
          }
          if (banc_attente > 1) --banc_attente;
          // Le cœur saute parfois une image : on attend la première image valide.
          if (banc_capture && banc_attente == 1 && host.frame_valid()) {
            banc_attente = 0;
            write_ppm(banc + ".scene-" + std::to_string(banc_capture) + ".ppm", host.read_rgb(), host.frame_width(), host.frame_height());
            // Image attendue de la scène, calculée par le programme de test (en-tête de 60 octets, puis plages).
            const std::vector<uint8_t> tete_scene = host.read_work_ram(banc_offset + 0x24000, 60);
            const std::vector<uint8_t> att = host.read_work_ram(banc_offset + 0x24000, 60 + size_t(mot(tete_scene, 10)) * 4);
            if (std::FILE* out = std::fopen((banc + ".scene-" + std::to_string(banc_capture) + ".att").c_str(), "wb")) {
              std::fwrite(att.data(), 1, att.size(), out);
              std::fclose(out);
            }
            // Scène à modèle : état complet (registres écrits, CRAM, tampon de sprites, VRAM : « KBE1 ») ou
            // état d'un tracé du VDP1 (« KBV1 », tests/materiel/rom/trace.c) en mémoire basse.
            const std::vector<uint8_t> etat = host.read_work_ram(0, 0xC2000, true);
            if (etat.size() == 0xC2000 && etat[0] == 'K' && etat[1] == 'B' && (etat[2] == 'E' || etat[2] == 'V') && etat[3] == '1')
              if (std::FILE* out = std::fopen((banc + ".scene-" + std::to_string(banc_capture) + ".etat").c_str(), "wb")) {
                std::fwrite(etat.data(), 1, etat.size(), out);
                std::fclose(out);
              }
            banc_capture = 0;
          }
          if (mot(tete, 1) == 1) {
            const std::vector<uint8_t> bloc = host.read_work_ram(banc_offset, 0x24000);
            if (std::FILE* out = std::fopen((banc + ".bin").c_str(), "wb")) {
              std::fwrite(bloc.data(), 1, bloc.size(), out);
              std::fclose(out);
            }
            for (int k = 0; k < 10 && !host.frame_valid(); ++k) host.run_frame();  // le cœur saute parfois des images
            if (host.frame_valid()) {
              last = host.read_rgb();
              write_ppm(banc + ".fin.ppm", last, host.frame_width(), host.frame_height());
            }
            std::printf("banc terminé à l'image %u\n", f);
            banc_fini = true;
          }
        }
      }
    }
    if (!banc.empty() && !banc_fini) {
      std::fprintf(stderr, "erreur : le programme de test n'a pas terminé en %u images\n", frames);
      const std::vector<uint8_t> bloc = host.read_work_ram(banc_offset, 0x24000);
      if (std::FILE* out = std::fopen((banc + ".bin").c_str(), "wb")) {
        std::fwrite(bloc.data(), 1, bloc.size(), out);
        std::fclose(out);
      }
    }
    // --son : l'empreinte de tout le son produit s'ajoute en fin de ligne (la ligne par défaut ne change pas).
    std::printf("%u images ; dernière image %ux%u ; son %llu échantillons ; empreinte %016llX", frames, host.frame_width(),
                host.frame_height(), static_cast<unsigned long long>(audio_frames), static_cast<unsigned long long>(fnv(last)));
    if (son) std::printf(" ; empreinte du son %016llX", static_cast<unsigned long long>(audio_hash));
    std::printf("\n");
  }
  std::error_code ec;
  fs::remove_all(tmp, ec);
  return 0;
}
