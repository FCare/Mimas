// mimas-run : frontal libretro sans fenêtre, pour les tests.
//
// Crée une instance Vulkan sans fenêtre, fait tourner le jeu
// N images, appuie sur Start à intervalles réguliers si demandé, et écrit des
// captures PPM et une empreinte de la dernière image.
//
// Le BIOS est donné par chemin : le dossier système passé au cœur est un
// dossier temporaire qui contient un lien vers lui (rien n'est copié).
#include <cstring>
#ifdef _WIN32
#include <process.h>
#include <stdlib.h>
#define getpid _getpid
static int setenv(const char* n, const char* v, int remplacer) {
  if (!remplacer && getenv(n)) return 0;
  return _putenv_s(n, v);
}
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "host/libretro_host.h"
#include "host/partie.h"
#include "host/wav_writer.h"
#include "savestate.h"

namespace fs = std::filesystem;

namespace {

void write_ppm(const std::string& path, const std::vector<uint8_t>& rgb, unsigned w, unsigned h) {
  if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    std::fwrite(rgb.data(), 1, rgb.size(), f);
    std::fclose(f);
  }
}

std::vector<uint8_t> read_file(const std::string& path) {
  std::vector<uint8_t> v;
  if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0) {
      v.resize(static_cast<size_t>(n));
      if (std::fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
    }
    std::fclose(f);
  }
  return v;
}

bool write_file(const std::string& path, const std::vector<uint8_t>& v) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(v.data(), 1, v.size(), f) == v.size();
  std::fclose(f);
  return ok;
}

uint64_t fnv(const std::vector<uint8_t>& v) {
  uint64_t h = 1469598103934665603ull;
  for (uint8_t b : v) h = (h ^ b) * 1099511628211ull;
  return h;
}

// Instance Vulkan sans fenêtre et premier GPU (discret de préférence).
bool make_vulkan(mimas::LibretroHost::VulkanSetup* out, bool quiet) {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "mimas-run";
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
               "usage : %s --core <mimas_libretro.so> --bios <bios> --disc <image> [--frames N]\n"
               "          [--stv-bios <stvbios.zip>]   ST-V : --disc est le zip du jeu (romset MAME)\n"
               "          [--screenshot <préfixe>] [--screenshot-every N] [--tap-start N] [--quiet] [--pace] [--reset-at N]\n"
               "          [--reset-option clé=valeur]  option changée juste avant --reset-at (cartouche reprise au reset)\n"
               "          [--couvercle ouvrir|fermer:N]   ouvre ou referme le lecteur de CD avant l'image N (le BIOS\n"
               "                               reprend la main : menu, gestionnaire de mémoire)\n"
               "          [--changer-disque <image>:N]   met un autre disque dans le lecteur avant l'image N\n"
               "          [--sortie-brutale]   fin comme un plantage : rien n'est écrit à l'arrêt (sauvegardes :\n"
               "                               seule l'écriture automatique du cœur compte)\n"
               "          [--save-dir D]       dossier des sauvegardes (défaut : dossier temporaire effacé à la fin)\n"
               "          [--fps-from N]       mesure : images par seconde de l'image N à la fin (moyenne, pire et\n"
               "                               meilleure fenêtre d'une seconde), sur la sortie d'erreur\n"
               "          [--readback]         mesure : relit l'image (read_rgb) après chaque image valide\n"
               "          [--son]              ajoute l'empreinte du son à la ligne de résultat\n"
               "          [--state-save <fichier> --state-save-at N]   sauvegarde d'état après l'image N\n"
               "          [--state-load <fichier> [--frame-base N]]    charge une sauvegarde avant la première image ;\n"
               "                               les images sont alors numérotées à partir de N + 1\n"
               "          [--state-resave <fichier>]   réécrit l'état juste après le chargement (aller-retour)\n"
               "          [--state-trace <fichier> [--state-trace-from N]]   une ligne par image : empreinte de l'état\n"
               "                               par section, de l'image et du son\n"
               "       %s --state-info <fichier>   affiche l'en-tête d'une sauvegarde (commit, arbre sale, jeu...)\n"
               "          [--state <fichier.mss>] [--state-at N]   charge une sauvegarde d'état à l'image N (120 par défaut)\n"
               "          [--state-out <préfixe>] [--state-every N]   écrit une sauvegarde d'état toutes les N images\n"
               "          [--tap <bouton>:<début>:<période>]   appuie 4 images sur a, b, c, x, y, z, l, r, start, select (pièce du ST-V), haut, bas, gauche, droite\n"
               "          [--partie <fichier>]  rejoue une partie enregistrée (frontend/host/partie.h) : appuis, état de\n"
               "                               départ, options, longueur ; captures <--screenshot>.<image>.ppm\n"
               "          [--empreintes <fichier>]   une ligne par image clé : enchaînement des empreintes d'image et\n"
               "                               de son depuis la clé précédente, état par section\n"
               "          [--attendus <fichier>]     compare chaque image clé aux attendus et s'arrête à la première\n"
               "                               qui diverge (garde-fou d'une partie désynchronisée), code de sortie 3\n"
               "          [--fenetre A B <dossier>]  images A à B : capture, empreintes et état à chaque image\n"
               "                               (<dossier>/trace.txt, <image>.ppm) et son (<dossier>/son.wav) ; arrêt à B\n"
               "          [--banc <préfixe>]   banc matériel (tests/materiel) : s'arrête quand le programme de test\n"
               "                               a fini, écrit <préfixe>.bin (bloc de résultats) et les captures de scènes\n",
               argv0, argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::string core, bios, stv_bios, disc, shot, banc, state_in, state_out, sauvegardes;
  unsigned manette[12] = {1u, 1u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};   // manette sur les ports 0 et 1
  unsigned state_at = 120, state_every = 0;
  struct Tap { unsigned mask, debut, periode; };
  std::vector<Tap> taps;
  unsigned frames = 600, shot_every = 0, tap_start = 0;
  bool quiet = false, son = false;
  bool sortie_brutale = false;   // --sortie-brutale : fin sans décharger le jeu (écriture automatique seule)
  unsigned reset_at = 0;  // --reset-at N : redémarre la machine à l'image N
  // --couvercle / --changer-disque : actions sur le lecteur de CD, par image (chemin vide : couvercle seul)
  struct ActionLecteur { unsigned image; int ouvrir; std::string disque; };
  std::vector<ActionLecteur> actions_cd;
  std::vector<std::pair<std::string, std::string>> reset_options;   // --reset-option : posées juste avant
  std::string save_dir;   // --save-dir : sauvegardes gardées hors du dossier temporaire
  unsigned fps_from = 0;  // --fps-from N : chronométrage de l'image N à la fin
  bool readback = false;  // --readback : relecture de chaque image (coût de la synchronisation GPU)
  bool pace = false;  // --pace : 60 images par seconde (comme un frontal), pour mesurer le processeur consommé au rythme réel
  std::string state_save, state_load, state_resave, state_trace, state_info;
  unsigned state_save_at = 0, frame_base = 0, state_trace_from = 0;
  std::vector<std::pair<std::string, std::string>> options;
  // Partie rejouée (campagne de non-régression, tests/parties/LISEZMOI.md)
  std::string partie_chemin, empreintes_chemin, attendus_chemin, fen_dossier;
  unsigned fen_a = 0, fen_b = 0;
  int code_rejeu = 0;   // 3 : écart aux attendus
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--core") core = next();
    else if (a == "--bios") bios = next();
    else if (a == "--stv-bios") stv_bios = next();
    else if (a == "--disc") disc = next();
    else if (a == "--frames") frames = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--screenshot") shot = next();
    else if (a == "--screenshot-every") shot_every = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--tap-start") tap_start = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--banc") banc = next();
    // --sauvegardes <dossier> : fichiers de sauvegarde du cœur repris de ce dossier au départ et rangés à la fin
    // (persistance de la mémoire sauvegardée d'un lancement à l'autre ; banc matériel)
    else if (a == "--sauvegardes") sauvegardes = next();
    // --manette1 / --manette2 <pad|3d|volant|souris|aucune> : périphérique branché (libretro.c, périphériques)
    else if (a == "--manette1" || a == "--manette2" || a == "--manettes") {
      // --manettes a,b,... : ports 0 à 11 dans l'ordre (adaptateurs 6 joueurs)
      auto code = [](const std::string& t) {
        return t == "3d" ? 5u : t == "volant" ? ((1u << 8) | 5u) : t == "souris" ? 2u : t == "aucune" ? 0u : 1u;
      };
      const std::string t = next();
      if (a == "--manettes") {
        size_t debut = 0;
        for (unsigned p = 0; p < 12 && debut <= t.size(); ++p) {
          const size_t fin = t.find(',', debut);
          manette[p] = code(t.substr(debut, fin == std::string::npos ? std::string::npos : fin - debut));
          if (fin == std::string::npos) break;
          debut = fin + 1;
        }
      } else manette[a == "--manette2" ? 1 : 0] = code(t);
    }
    else if (a == "--state") state_in = next();
    else if (a == "--state-at") state_at = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--state-out") state_out = next();
    else if (a == "--state-every") state_every = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--tap") {
      // Manette numérique Saturn vue par le cœur (libretro.c) : A = B libretro, B = A, C = R, X = Y, Y = X, Z = L.
      static const std::pair<const char*, unsigned> noms[] = {
          {"a", RETRO_DEVICE_ID_JOYPAD_B}, {"b", RETRO_DEVICE_ID_JOYPAD_A}, {"c", RETRO_DEVICE_ID_JOYPAD_R},
          {"x", RETRO_DEVICE_ID_JOYPAD_Y}, {"y", RETRO_DEVICE_ID_JOYPAD_X}, {"z", RETRO_DEVICE_ID_JOYPAD_L},
          {"l", RETRO_DEVICE_ID_JOYPAD_L2}, {"r", RETRO_DEVICE_ID_JOYPAD_R2}, {"start", RETRO_DEVICE_ID_JOYPAD_START}, {"select", RETRO_DEVICE_ID_JOYPAD_SELECT},
          {"haut", RETRO_DEVICE_ID_JOYPAD_UP}, {"bas", RETRO_DEVICE_ID_JOYPAD_DOWN},
          {"gauche", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"droite", RETRO_DEVICE_ID_JOYPAD_RIGHT}};
      const std::string v = next();
      const auto p1 = v.find(':'), p2 = v.find(':', p1 + 1);
      if (p1 != std::string::npos && p2 != std::string::npos)
        for (const auto& [nom, id] : noms)
          if (v.substr(0, p1) == nom)
            taps.push_back({1u << id, static_cast<unsigned>(std::atoi(v.c_str() + p1 + 1)), static_cast<unsigned>(std::atoi(v.c_str() + p2 + 1))});
    }
    else if (a == "--partie") partie_chemin = next();
    else if (a == "--empreintes") empreintes_chemin = next();
    else if (a == "--attendus") attendus_chemin = next();
    else if (a == "--fenetre") {
      fen_a = static_cast<unsigned>(std::atoi(next()));
      fen_b = static_cast<unsigned>(std::atoi(next()));
      fen_dossier = next();
    }
    else if (a == "--quiet") quiet = true;
    else if (a == "--son") son = true;
    else if (a == "--vulkan") {}  // ancien choix du rendu : Vulkan est le seul
    else if (a == "--pace") pace = true;
    else if (a == "--sortie-brutale") sortie_brutale = true;
    else if (a == "--fps-from") fps_from = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--readback") readback = true;
    else if (a == "--state-save") state_save = next();
    else if (a == "--state-save-at") state_save_at = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--state-load") state_load = next();
    else if (a == "--frame-base") frame_base = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--state-resave") state_resave = next();
    else if (a == "--state-trace") state_trace = next();
    else if (a == "--state-trace-from") state_trace_from = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--state-info") state_info = next();
    else if (a == "--reset-at") reset_at = static_cast<unsigned>(std::atoi(next()));
    else if (a == "--couvercle" || a == "--changer-disque") {
      const std::string v = next();
      const size_t p = v.rfind(':');
      if (p == std::string::npos) { usage(argv[0]); return 2; }
      ActionLecteur act{static_cast<unsigned>(std::atoi(v.c_str() + p + 1)), 0, ""};
      if (a == "--changer-disque") act.disque = v.substr(0, p);
      else if (v.substr(0, p) == "ouvrir") act.ouvrir = 1;
      else if (v.substr(0, p) != "fermer") { usage(argv[0]); return 2; }
      actions_cd.push_back(act);
    }
    else if (a == "--reset-option") {
      const std::string kv = next();
      const auto eq = kv.find('=');
      if (eq != std::string::npos) reset_options.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
    }
    else if (a == "--save-dir") save_dir = next();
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
  if (!state_info.empty()) {
    // Sans cœur : l'en-tête se lit avec n'importe quelle version de mimas-run du même format.
    const std::vector<uint8_t> data = read_file(state_info);
    static char text[8192];
    const int err = MssDescribe(data.data(), data.size(), text, sizeof text);
    std::fputs(text, stdout);
    if (err) std::fprintf(stderr, "erreur : %s\n", MssErrorText(err));
    return err ? 1 : 0;
  }
  if (core.empty() || bios.empty() || disc.empty()) {
    usage(argv[0]);
    return 2;
  }
  mimas::Partie partie;
  const bool rejeu = !partie_chemin.empty();
  if (rejeu) {
    std::string err;
    if (!partie.lire(partie_chemin, &err)) {
      std::fprintf(stderr, "erreur : %s\n", err.c_str());
      return 2;
    }
    frames = partie.images;
    if (!partie.depart.empty()) state_load = (fs::path(partie_chemin).parent_path() / partie.depart).string();
    // L'horloge de la console est lue par le cœur au chargement du jeu (libretro.c).
    if (partie.rtc) setenv("MIMAS_RTC", std::to_string(partie.rtc).c_str(), 1);
    for (const auto& o : partie.options) options.push_back(o);
    for (unsigned p = 0; p < 2; ++p) manette[p] = mimas::Partie::peripherique(partie.port[p]);
    if (fen_b) frames = std::min(frames, fen_b);
  }
  // Attendus : ligne « <image> <empreintes> » par image clé.
  std::map<unsigned, std::string> attendus;
  if (!attendus_chemin.empty()) {
    std::ifstream in(attendus_chemin);
    for (std::string l; std::getline(in, l);) {
      if (l.empty() || l[0] == '#') continue;
      const size_t sp = l.find(' ');
      if (sp != std::string::npos) attendus[static_cast<unsigned>(std::atoi(l.c_str()))] = l.substr(sp + 1);
    }
  }

  const fs::path tmp = fs::temp_directory_path() / ("mimas-run-" + std::to_string(getpid()));
  fs::create_directories(tmp / "mimas");
  // Les cœurs d'avant le renommage (kronos_libretro.so, encore utilisés par d'autres projets via le
  // lien kronos-run) cherchent <système>/kronos : même dossier.
  // Windows : liens refusés sans droits d'administrateur, on recopie (le dossier est temporaire)
  auto lier = [](const fs::path& cible, const fs::path& lien) {
    std::error_code e;
    fs::create_symlink(cible, lien, e);
    if (e) fs::copy_file(cible, lien, fs::copy_options::overwrite_existing);
  };
  {
    std::error_code e;
    fs::create_directory_symlink("mimas", tmp / "kronos", e);   // sans lien : cœurs récents seulement
  }
  // --bios aucun : rien dans le dossier système (le cœur cherche aussi à côté du jeu)
  if (bios != "aucun") lier(fs::absolute(bios), tmp / "mimas" / "saturn_bios.bin");
  // ST-V : le cœur cherche stvbios.zip dans <système>/mimas (libretro.c) ; --disc est alors le zip du jeu.
  if (!stv_bios.empty()) lier(fs::absolute(stv_bios), tmp / "mimas" / "stvbios.zip");
  // le cœur range ses sauvegardes dans <dossier de sauvegarde>/mimas/saturn (libretro.c)
  if (!sauvegardes.empty() && fs::is_directory(sauvegardes)) {
    std::error_code e;
    fs::create_directories(tmp / "mimas" / "saturn", e);
    for (const auto& f : fs::directory_iterator(sauvegardes, e))
      if (f.is_regular_file()) fs::copy_file(f.path(), tmp / "mimas" / "saturn" / f.path().filename(), fs::copy_options::overwrite_existing, e);
  }

  mimas::LibretroHost::VulkanSetup vk;
  if (!make_vulkan(&vk, quiet)) {
    std::fprintf(stderr, "erreur : instance Vulkan indisponible\n");
    return 1;
  }

  uint64_t audio_frames = 0, audio_hash = 14695981039346656037ull;
  uint64_t son_image = 14695981039346656037ull;   // son de l'image en cours (rejeu)
  uint64_t son_n = 0;                               // échantillons de l'image en cours
  mimas::WavWriter fen_wav;                        // son de la fenêtre (--fenetre)
  bool fen_wav_actif = false;
  std::string error;
  {
    mimas::LibretroHost host;
    host.quiet = quiet;
    host.set_audio_sink([&](const int16_t* s, size_t n) {
      audio_frames += n;
      son_n += n;
      for (size_t k = 0; k < n * 2; ++k) {   // deux voies par échantillon
        audio_hash = (audio_hash ^ static_cast<uint16_t>(s[k])) * 1099511628211ull;
        son_image = (son_image ^ static_cast<uint16_t>(s[k])) * 1099511628211ull;
      }
      if (fen_wav_actif) fen_wav.write(s, n);
    });
    // MIMAS_SAF_SYSTEME : dossier système saf:// (MIMAS_SAF_ESSAI, libretro_host.cpp)
    const char* systeme_saf = std::getenv("MIMAS_SAF_SYSTEME");
    host.set_directories(systeme_saf ? systeme_saf : tmp.string(), save_dir.empty() ? tmp.string() : save_dir);
    for (unsigned p = 0; p < 12; ++p)
      if (manette[p] != ~0u) host.set_port_device(p, manette[p]);
    for (const auto& [k, v] : options) host.set_option(k, v);
    host.set_vulkan(vk);
    // arrêt après 64 opcodes invalides, sauf réglage contraire (MIMAS_ARRET_OPCODE=0 : jamais)
    setenv("MIMAS_ARRET_OPCODE", "64", 0);
    if (!host.load_core(core, &error) || !host.load_game(disc.rfind("saf://", 0) == 0 ? disc : fs::absolute(disc).string(), &error)) {
      std::fprintf(stderr, "erreur : %s\n", error.c_str());
      return 1;
    }
    std::vector<uint8_t> last;
    std::chrono::steady_clock::time_point fps_t0, fps_win_t0;
    unsigned fps_win_f0 = 0;
    double fps_min = 1e9, fps_max = 0, readback_s = 0;
    unsigned readbacks = 0;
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
    std::FILE* trace = state_trace.empty() ? nullptr : std::fopen(state_trace.c_str(), "w");
    if (!state_load.empty()) {
      // Le cœur n'accepte un état qu'une fois le rendu démarré : une image d'abord.
      const std::vector<uint8_t> data = read_file(state_load);
      bool ok = false;
      for (int k = 0; k < 5 && !ok; ++k) {
        host.run_frame();
        ok = host.load_state(data);
      }
      if (!ok) {
        std::fprintf(stderr, "erreur : chargement de %s refusé\n", state_load.c_str());
        return 1;
      }
      audio_frames = 0;
      audio_hash = 14695981039346656037ull;
      if (!state_resave.empty() && !write_file(state_resave, host.save_state())) {
        std::fprintf(stderr, "erreur : écriture de %s\n", state_resave.c_str());
        return 1;
      }
    }
    mimas::LecteurPartie lecteur(partie);
    std::FILE* fen_trace = nullptr;
    std::FILE* empreintes = empreintes_chemin.empty() ? nullptr : std::fopen(empreintes_chemin.c_str(), "w");
    uint64_t chaine_image = 14695981039346656037ull, chaine_son = 14695981039346656037ull;
    auto chainer = [](uint64_t& c, uint64_t v) {
      for (int k = 0; k < 8; ++k) c = (c ^ ((v >> (8 * k)) & 0xFF)) * 1099511628211ull;
    };
    if (rejeu && empreintes) std::fprintf(empreintes, "# %s\n", fs::path(partie_chemin).filename().string().c_str());
    for (unsigned f = frame_base + 1; f <= frame_base + frames && !banc_fini; ++f) {
      if (pace) std::this_thread::sleep_until(pace_start + std::chrono::microseconds(16683ll * (f - frame_base - 1)));
      // Start enfoncé pendant 4 images toutes les `tap_start` images.
      unsigned boutons = (tap_start && f >= tap_start && (f % tap_start) < 4) ? (1u << RETRO_DEVICE_ID_JOYPAD_START) : 0;
      for (const Tap& t : taps)
        if (f >= t.debut && t.periode && ((f - t.debut) % t.periode) < 4) boutons |= t.mask;
      host.set_buttons(0, static_cast<uint16_t>(boutons));
      if (rejeu) {
        mimas::Partie::Appui ports[2];
        lecteur.etat(f - frame_base, ports);
        for (unsigned p = 0; p < 2; ++p) {
          host.set_buttons(p, ports[p].boutons);
          host.set_analog(p, ports[p].x, ports[p].y, ports[p].l, ports[p].r);
        }
        son_image = 14695981039346656037ull;
        son_n = 0;
        const unsigned rf = f - frame_base;
        if (fen_b && rf == fen_a) {
          std::error_code ec;
          fs::create_directories(fen_dossier, ec);
          fen_trace = std::fopen((fs::path(fen_dossier) / "trace.txt").string().c_str(), "w");
          fen_wav_actif = fen_wav.open((fs::path(fen_dossier) / "son.wav").string(), static_cast<unsigned>(host.av_info().timing.sample_rate + 0.5));
        }
      }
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
      if (reset_at && f == reset_at) {
        for (const auto& [k, v] : reset_options) host.set_option(k, v);
        host.reset();
      }
      for (const ActionLecteur& act : actions_cd) {
        if (act.image != f) continue;
        const bool ok = act.disque.empty() ? host.set_tray_open(act.ouvrir) : host.change_disc(act.disque);
        std::fprintf(stderr, "image %u : %s %s\n", f,
                     act.disque.empty() ? (act.ouvrir ? "couvercle ouvert" : "couvercle fermé") : "disque changé",
                     ok ? "" : "(REFUSÉ)");
      }
      host.run_frame();
      if (host.shutdown_requested()) {   // le cœur demande l'arrêt (opcodes invalides répétés)
        std::fprintf(stderr, "erreur : le cœur a demandé l'arrêt à l'image %u (opcodes invalides, MIMAS_ARRET_OPCODE)\n", f);
        return 5;
      }
      if (rejeu) {
        const unsigned rf = f - frame_base;
        const std::vector<uint8_t> rgb = host.frame_valid() ? host.read_rgb() : std::vector<uint8_t>();
        const uint64_t h_image = fnv(rgb);
        chainer(chaine_image, h_image);
        chainer(chaine_son, son_image);
        const bool capture = std::find(partie.captures.begin(), partie.captures.end(), rf) != partie.captures.end();
        if (capture && !shot.empty() && !rgb.empty()) write_ppm(shot + "." + std::to_string(rf) + ".ppm", rgb, host.frame_width(), host.frame_height());
        if (fen_trace) {
          std::fprintf(fen_trace, "%u image=%016llX son=%016llX n=%llu %s\n", rf, static_cast<unsigned long long>(h_image),
                       static_cast<unsigned long long>(son_image), static_cast<unsigned long long>(son_n), host.state_fingerprint().c_str());
          if (!rgb.empty()) write_ppm((fs::path(fen_dossier) / (std::to_string(rf) + ".ppm")).string(), rgb, host.frame_width(), host.frame_height());
          if (rf == fen_b) {
            std::fclose(fen_trace);
            fen_trace = nullptr;
            fen_wav.close();
            fen_wav_actif = false;
          }
        }
        if (rf % partie.cle == 0 || rf == partie.images) {
          char ligne[1024];
          std::snprintf(ligne, sizeof ligne, "image=%016llX son=%016llX %s", static_cast<unsigned long long>(chaine_image),
                        static_cast<unsigned long long>(chaine_son), host.state_fingerprint().c_str());
          chaine_image = chaine_son = 14695981039346656037ull;
          if (empreintes) std::fprintf(empreintes, "%u %s\n", rf, ligne), std::fflush(empreintes);
          const auto it = attendus.find(rf);
          if (it != attendus.end() && it->second != ligne) {
            // Garde-fou : la partie a divergé, la suite n'a plus de sens (gel, boucle) ; arrêt en images.
            std::printf("écart à l'image clé %u\n", rf);
            code_rejeu = 3;
            break;
          }
        }
      }
      if (readback && host.frame_valid()) {
        const auto r0 = std::chrono::steady_clock::now();
        (void)host.read_rgb();
        if (fps_from && f >= fps_from) readback_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - r0).count(), ++readbacks;
      }
      if (fps_from && f >= fps_from) {
        // Chronométrage : temps total et fenêtres d'une seconde.
        const auto t = std::chrono::steady_clock::now();
        if (f == fps_from) fps_t0 = fps_win_t0 = t, fps_win_f0 = f;
        const double win = std::chrono::duration<double>(t - fps_win_t0).count();
        if (win >= 1.0) {
          const double v = (f - fps_win_f0) / win;
          fps_min = std::min(fps_min, v);
          fps_max = std::max(fps_max, v);
          fps_win_t0 = t;
          fps_win_f0 = f;
        }
        if (f == frame_base + frames && f > fps_from)
          std::fprintf(stderr, "fps : images %u à %u : %.1f im/s en moyenne (fenêtres d'1 s : %.1f à %.1f)\n", fps_from, f,
                       (f - fps_from) / std::chrono::duration<double>(t - fps_t0).count(), fps_min, fps_max);
        if (f == frame_base + frames && readbacks)
          std::fprintf(stderr, "fps : %u relectures, %.2f ms en moyenne\n", readbacks, readback_s * 1e3 / readbacks);
      }
      if (!state_out.empty() && state_every && f > state_at && (f - state_at) % state_every == 0) {
        const std::vector<uint8_t> etat = host.save_state();
        // Un cœur d'avant le renommage écrit l'ancien format (KRONOSST) : on garde alors l'extension .kss.
        const bool ancien = etat.size() >= 8 && std::memcmp(etat.data(), "KRONOSST", 8) == 0;
        if (std::FILE* out = std::fopen((state_out + "." + std::to_string(f) + (ancien ? ".kss" : ".mss")).c_str(), "wb")) {
          std::fwrite(etat.data(), 1, etat.size(), out);
          std::fclose(out);
        }
      }
      // MIMAS_TRACE : cadence annoncée par le cœur, à chaque changement (50 pour un disque PAL).
      if (cadence != host.av_info().timing.fps) {
        cadence = host.av_info().timing.fps;
        if (std::getenv("MIMAS_TRACE")) std::fprintf(stderr, "[mimas-run] image %u : cadence du cœur %.2f images par seconde\n", f, cadence);
      }
      if (trace && f >= state_trace_from) {
        const std::vector<uint8_t> rgb = host.frame_valid() ? host.read_rgb() : std::vector<uint8_t>();
        std::fprintf(trace, "%u %s image=%016llX son=%016llX\n", f, host.state_fingerprint().c_str(),
                     static_cast<unsigned long long>(fnv(rgb)), static_cast<unsigned long long>(audio_hash));
      }
      if (!state_save.empty() && f == state_save_at) {
        const std::vector<uint8_t> data = host.save_state();
        if (data.empty() || !write_file(state_save, data)) {
          std::fprintf(stderr, "erreur : sauvegarde d'état refusée ou non écrite (%s)\n", state_save.c_str());
          return 1;
        }
        if (!quiet) std::fprintf(stderr, "état sauvé à l'image %u : %s (%zu octets)\n", f, state_save.c_str(), data.size());
        audio_frames = 0;   // le son se compare à partir de la sauvegarde
        audio_hash = 14695981039346656037ull;
      }
      const unsigned last_frame = frame_base + frames;
      if (!shot.empty() && ((shot_every && f % shot_every == 0) || f == last_frame)) pending_shot = f;
      if ((pending_shot || f == last_frame) && host.frame_valid()) {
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
          // Le cœur saute parfois une image : on attend la première image valide. Écran éteint, le cœur ne
          // rend plus d'image (le frontal garde la dernière) : après 6 images sans image valide, on prend
          // la dernière image rendue.
          static unsigned sans_image = 0;
          if (banc_capture && banc_attente == 1 && !host.frame_valid()) ++sans_image; else sans_image = 0;
          if (banc_capture && banc_attente == 1 && (host.frame_valid() || sans_image > 6)) {
            sans_image = 0;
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
    if (trace) std::fclose(trace);
    if (fen_trace) std::fclose(fen_trace);
    fen_wav.close();
    if (empreintes) std::fclose(empreintes);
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
  if (sortie_brutale) {   // comme un plantage : ni déchargement du jeu ni écriture des sauvegardes
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(0);
  }
  std::error_code ec;
  if (!sauvegardes.empty()) {
    fs::create_directories(sauvegardes, ec);
    for (const auto& f : fs::directory_iterator(tmp / "mimas" / "saturn", ec))
      if (f.is_regular_file()) fs::copy_file(f.path(), fs::path(sauvegardes) / f.path().filename(), fs::copy_options::overwrite_existing, ec);
  }
  fs::remove_all(tmp, ec);
  return code_rejeu;
}
