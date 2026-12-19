// Kronos : interface autonome.
//
// Petit frontal libretro : une fenêtre SDL3 en Vulkan, Dear ImGui
// pour les menus, le cœur kronos_libretro.so pour l'émulation. Le son passe par un
// flux audio SDL, les manettes par l'API gamepad de SDL et le clavier.
#include <imgui.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "app/input.h"
#include "app/input_ui.h"
#include "app/latence.h"
#include "app/settings.h"
#include "app/vk_display.h"
#include "host/libretro_host.h"
#include "host/partie.h"

namespace fs = std::filesystem;

namespace {

void trace(const char* what) {
  if (std::getenv("KRONOS_TRACE")) std::fprintf(stderr, "[interface] %s\n", what);
}

// Cherche le cœur : réglage, puis à côté de l'exécutable, puis dans l'arbre des sources.
std::string find_core(const kronos::Settings& s) {
  if (!s.core_path.empty() && fs::exists(s.core_path)) return s.core_path;
  const fs::path exe_dir = SDL_GetBasePath() ? fs::path(SDL_GetBasePath()) : fs::current_path();
  for (const fs::path& p : {exe_dir / "kronos_libretro.so", exe_dir / "../yabause/src/libretro/kronos_libretro.so"})
    if (fs::exists(p)) return fs::canonical(p).string();
  return {};
}

struct App {
  kronos::Settings settings;
  kronos::InputManager input{settings.input};
  kronos::VkDisplay* vk = nullptr;  // affichage Vulkan
  kronos::LibretroHost* host = nullptr;
  SDL_Window* window = nullptr;
  SDL_AudioStream* audio = nullptr;
  std::string game_path, status, system_dir;
  bool paused = false, quit = false, show_settings = false, show_about = false, show_input = false, fullscreen = false;
  std::string notice;  // message passager (manette branchée ou débranchée, sauvegarde d'état)
  uint64_t notice_until = 0;
  int state_slot = 1;  // emplacement de sauvegarde d'état choisi (1 à 9), F6 pour changer
  double accumulator = 0.0;
  uint64_t last_ticks = 0;
  // Mesure de vitesse
  unsigned frames_counted = 0, total_frames = 0;
  uint64_t fps_ticks = 0;
  double fps = 0.0;
  // Sans synchro : réglage (kronos.ini, menu Affichage) ou --no-vsync pour cette session.
  bool no_vsync_cli = false;
  bool no_vsync() const { return settings.no_vsync || no_vsync_cli; }
  // Mesure : --fps-log (une ligne par seconde), --quit-after N (sortie après N images,
  // moyenne depuis l'image --fps-from).
  bool fps_log = false;
  unsigned quit_after = 0, fps_from = 0;
  uint64_t fps_from_ticks = 0;
  double fps_win_min = 1e9, fps_win_max = 0;
  // Dialogue de fichier : le résultat arrive sur un autre fil, il est repris ici.
  SDL_Mutex* dialog_mutex = nullptr;
  std::string dialog_result;
  int dialog_kind = 0;  // 1 disque, 2 BIOS, 3 cœur, 4 ROM MPEG, 5 disque suivant (changement)

  // Enregistrement d'une partie (F9) pour la campagne de non-régression (tests/parties/LISEZMOI.md) :
  // état de départ (KSS) au début, puis appuis des deux ports image par image.
  bool enregistre = false;
  kronos::Partie partie;
  std::string partie_dossier;
  unsigned partie_image = 0;
  kronos::PortState dernier_etat[2];   // état des ports donné au cœur pour l'image en cours
  kronos::Partie::Appui partie_dernier[2];

  void debut_enregistrement() {
    if (!host || !host->game_loaded() || enregistre) return;
    char date[32];
    const std::time_t t = std::time(nullptr);
    std::strftime(date, sizeof date, "%Y%m%d-%H%M%S", std::localtime(&t));
    partie_dossier = (fs::path(kronos::Settings::config_dir()) / "parties" / (fs::path(game_path).stem().string() + "-" + date)).string();
    std::error_code ec;
    fs::create_directories(partie_dossier, ec);
    const std::vector<uint8_t> data = host->save_state();
    std::FILE* f = data.empty() ? nullptr : std::fopen((fs::path(partie_dossier) / "depart.kss").string().c_str(), "wb");
    const bool ok = f && std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (f) std::fclose(f);
    if (!ok) {
      show_notice("Enregistrement impossible : état de départ refusé ou non écrit (" + partie_dossier + ")");
      return;
    }
    partie = kronos::Partie();
    partie.disque = fs::absolute(game_path).string();   // un disque de test peut être n'importe où
    partie.depart = "depart.kss";
    for (const auto& [k, v] : host->options()) partie.options.emplace_back(k, v);
    for (unsigned p = 0; p < 2; ++p) {
      const unsigned d = host->port_device(p);
      partie.port[p] = d == RETRO_DEVICE_ANALOG ? "3d" : d == RETRO_DEVICE_NONE ? "aucun" : "pad";
      partie_dernier[p] = kronos::Partie::Appui();
      partie_dernier[p].boutons = 0xFFFF;   // force la première ligne
    }
    partie_image = 0;
    enregistre = true;
    show_notice("Enregistrement de la partie commencé (F9 pour l'arrêter)");
  }

  void fin_enregistrement() {
    if (!enregistre) return;
    enregistre = false;
    partie.images = partie_image;
    for (unsigned k = 1; k <= 4; ++k) partie.captures.push_back(std::max(1u, partie_image * k / 4));
    const std::string chemin = (fs::path(partie_dossier) / "partie.txt").string();
    show_notice(partie.images && partie.ecrire(chemin) ? "Partie enregistrée (" + std::to_string(partie.images) + " images) : " + partie_dossier
                                                     : "Échec de l'enregistrement de la partie : " + chemin);
  }

  // Appelé juste avant chaque image émulée : note les changements d'appui de l'image.
  void noter_appuis() {
    if (!enregistre) return;
    ++partie_image;
    for (unsigned p = 0; p < 2; ++p) {
      const kronos::PortState& st = dernier_etat[p];
      kronos::Partie::Appui a;
      a.image = partie_image, a.port = p, a.boutons = st.buttons;
      if (partie.port[p] == "3d") a.x = st.x, a.y = st.y, a.l = st.l, a.r = st.r;
      const kronos::Partie::Appui& d = partie_dernier[p];
      if (a.boutons != d.boutons || a.x != d.x || a.y != d.y || a.l != d.l || a.r != d.r) {
        partie.appuis.push_back(a);
        partie_dernier[p] = a;
      }
    }
  }

  // Cartouche du port d'extension : options lues par le cœur au lancement d'un disque.
  std::vector<std::pair<std::string, std::string>> cartridge_options() const {
    return {{"kronos_addon_cartridge", settings.cartridge},
            {"kronos_addon_cartridge_shared", settings.shared_cartridge ? "enabled" : "disabled"}};
  }

  // Vrai quand le jeu en cours a été lancé avec une autre cartouche que celle des réglages.
  bool cartridge_changed() const {
    if (!host || !host->game_loaded()) return false;
    for (const auto& [k, v] : cartridge_options()) {
      const auto it = host->options().find(k);
      if (it == host->options().end() || it->second != v) return true;
    }
    return false;
  }

  // Réinitialiser : le cœur rebranche la cartouche des réglages et relit les sauvegardes.
  void reset_game() {
    if (!host || !host->game_loaded()) return;
    fin_enregistrement();
    for (const auto& [k, v] : cartridge_options()) host->set_option(k, v);
    host->reset();
  }

  void stop_game() {
    fin_enregistrement();
    if (host && host->game_loaded()) host->unload_game();
    delete host;
    host = nullptr;
    game_path.clear();
    if (audio) SDL_ClearAudioStream(audio);
  }

  // Le cœur cherche son BIOS dans <système>/kronos/saturn_bios.bin : on y place un
  // lien vers le fichier choisi (rien n'est copié).
  bool prepare_system_dir() {
    system_dir = kronos::Settings::config_dir() + "/system";
    std::error_code ec;
    fs::create_directories(fs::path(system_dir) / "kronos", ec);
    const fs::path link = fs::path(system_dir) / "kronos" / "saturn_bios.bin";
    fs::remove(link, ec);
    // ROM de la carte MPEG : le cœur la cherche dans <système>/mpeg_card.bin (lien aussi)
    const fs::path rom = fs::path(system_dir) / "mpeg_card.bin";
    fs::remove(rom, ec);
    if (!settings.mpeg_rom_path.empty() && fs::exists(settings.mpeg_rom_path)) fs::create_symlink(settings.mpeg_rom_path, rom, ec);
    ec.clear();
    if (settings.bios_path.empty() || !fs::exists(settings.bios_path)) return false;
    fs::create_symlink(settings.bios_path, link, ec);
    return !ec;
  }

  void start_game(const std::string& path) {
    stop_game();
    if (!prepare_system_dir()) {
      status = "Choisissez d'abord le BIOS (Réglages).";
      show_settings = true;
      return;
    }
    const std::string core = find_core(settings);
    if (core.empty()) {
      status = "Cœur kronos_libretro.so introuvable (Réglages).";
      show_settings = true;
      return;
    }
    host = new kronos::LibretroHost();
    host->set_vulkan(vk->setup());
    host->set_directories(system_dir, kronos::Settings::config_dir());
    apply_video_options();
    host->set_option("kronos_mpeg_card", settings.mpeg_card == 2 ? "mk80310" : settings.mpeg_card == 1 ? "enabled" : "disabled");
    for (const auto& [k, v] : cartridge_options()) host->set_option(k, v);
    apply_peripherals();
    host->set_input_poll([this] { late_poll(); });
    host->set_audio_sink([this](const int16_t* data, size_t frames) {
      // Au-delà de 0,15 s en attente, on jette : la latence ne doit pas grandir.
      if (SDL_GetAudioStreamQueued(audio) < static_cast<int>(44100 * 4 * 0.15))
        SDL_PutAudioStreamData(audio, data, static_cast<int>(frames * 4));
    });
    std::string error;
    if (!host->load_core(core, &error) || !host->load_game(path, &error)) {
      status = "Échec : " + error;
      delete host;
      host = nullptr;
      return;
    }
    game_path = path;
    settings.add_recent(path);
    settings.last_dir = fs::path(path).parent_path().string();
    settings.save();
    status.clear();
    paused = false;
    accumulator = 0.0;
    last_ticks = SDL_GetTicksNS();
    update_title();
  }

  // Taille de la fenêtre bornée par la partie utilisable de son écran. Sans borne, un
  // redimensionnement (ou une taille enregistrée) plus grand que l'écran donnait une fenêtre que le
  // compositeur ne montrait qu'en partie : ImGui cadrait le jeu sur la taille demandée et l'image
  // sortait de l'écran. Rappelée quand la fenêtre change d'écran.
  void limit_window_to_display() {
    SDL_Rect r{};
    const SDL_DisplayID id = SDL_GetDisplayForWindow(window);
    if (!id || !SDL_GetDisplayUsableBounds(id, &r) || r.w <= 0 || r.h <= 0) return;
    // La bordure et la barre de titre du gestionnaire de fenêtres ne comptent pas dans la taille.
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    const int max_w = std::max(320, r.w - left - right), max_h = std::max(240, r.h - top - bottom);
    SDL_SetWindowMaximumSize(window, max_w, max_h);
    int w = 0, h = 0;
    SDL_GetWindowSize(window, &w, &h);
    if (!fullscreen && (w > max_w || h > max_h)) SDL_SetWindowSize(window, std::min(w, max_w), std::min(h, max_h));
  }

  // Volume de sortie : gain du flux SDL (après la copie KRONOS_WAV, le son émulé n'est pas touché).
  void apply_volume() {
    if (audio) SDL_SetAudioStreamGain(audio, settings.mute ? 0.0f : settings.volume / 100.0f);
  }

  void toggle_mute() {
    settings.mute = !settings.mute;
    apply_volume();
    settings.save();
    show_notice(settings.mute ? "Son coupé (Ctrl+M pour le rétablir)" : "Son rétabli");
  }

  void show_notice(const std::string& message) {
    notice = message;
    notice_until = SDL_GetTicksNS() + 4000000000ull;
  }

  // Sauvegardes d'état (format KSS, docs/SAVESTATE.md) : <dossier de config>/etats/<jeu>.<n>.kss,
  // un fichier par emplacement (1 à 9). Le fichier se lit aussi avec kronos-run --state-load et
  // outils/kss.py.
  std::string state_path(int slot) const {
    return (fs::path(kronos::Settings::config_dir()) / "etats" /
            (fs::path(game_path).stem().string() + "." + std::to_string(slot) + ".kss")).string();
  }

  void save_state(int slot) {
    if (!host || !host->game_loaded()) return;
    const std::vector<uint8_t> data = host->save_state();
    const std::string path = state_path(slot);
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::FILE* f = data.empty() ? nullptr : std::fopen(path.c_str(), "wb");
    const bool ok = f && std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (f) std::fclose(f);
    show_notice(ok ? "État sauvegardé (emplacement " + std::to_string(slot) + ") : " + path
                   : "Échec de la sauvegarde d'état : " + path);
  }

  void load_state(int slot) {
    if (!host || !host->game_loaded()) return;
    const std::string path = state_path(slot);
    std::vector<uint8_t> data;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
      std::fseek(f, 0, SEEK_END);
      data.resize(static_cast<size_t>(std::ftell(f)));
      std::fseek(f, 0, SEEK_SET);
      if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
      std::fclose(f);
    }
    if (data.empty()) {
      show_notice("Emplacement " + std::to_string(slot) + " vide");
      return;
    }
    fin_enregistrement();   // un chargement d'état casse la partie en cours d'enregistrement
    const bool ok = host->load_state(data);
    if (ok && audio) SDL_ClearAudioStream(audio);
    accumulator = 0.0;
    last_ticks = SDL_GetTicksNS();
    show_notice(ok ? "État chargé (emplacement " + std::to_string(slot) + ")"
                   : "Sauvegarde refusée par le cœur : " + path);
  }

  // Titre de la fenêtre ; sans synchro, il porte les images par seconde réelles.
  void update_title() {
    std::string t = "Kronos";
    if (!game_path.empty()) t += " – " + fs::path(game_path).stem().string();
    if (no_vsync() && host && host->game_loaded()) {
      char buf[96];
      std::snprintf(buf, sizeof buf, " – %.1f im/s (sans synchro, %s)", fps, vk->present_mode_name());
      t += buf;
    }
    SDL_SetWindowTitle(window, t.c_str());
  }

  static void dialog_cb(void* user, const char* const* files, int) {
    App* app = static_cast<App*>(user);
    SDL_LockMutex(app->dialog_mutex);
    app->dialog_result = files && files[0] ? files[0] : "";
    SDL_UnlockMutex(app->dialog_mutex);
  }

  void open_dialog(int kind) {
    static const SDL_DialogFileFilter disc_filters[] = {{"Disques Saturn", "cue;chd;zip;iso;mds;ccd;m3u"}, {"Tous", "*"}};
    static const SDL_DialogFileFilter bios_filters[] = {{"BIOS", "bin;rom"}, {"Tous", "*"}};
    static const SDL_DialogFileFilter core_filters[] = {{"Cœur libretro", "so"}};
    dialog_kind = kind;
    const char* start = settings.last_dir.empty() ? nullptr : settings.last_dir.c_str();
    if (kind == 1 || kind == 5) SDL_ShowOpenFileDialog(dialog_cb, this, window, disc_filters, 2, start, false);
    else if (kind == 2) SDL_ShowOpenFileDialog(dialog_cb, this, window, bios_filters, 2, start, false);
    else if (kind == 4) SDL_ShowOpenFileDialog(dialog_cb, this, window, bios_filters, 2, start, false);
    else SDL_ShowOpenFileDialog(dialog_cb, this, window, core_filters, 1, nullptr, false);
  }

  void poll_dialog() {
    SDL_LockMutex(dialog_mutex);
    std::string r;
    r.swap(dialog_result);
    SDL_UnlockMutex(dialog_mutex);
    if (r.empty()) return;
    if (dialog_kind == 1) start_game(r);
    else if (dialog_kind == 2) settings.bios_path = r, settings.save();
    else if (dialog_kind == 3) settings.core_path = r, settings.save();
    else if (dialog_kind == 4) settings.mpeg_rom_path = r, settings.save();
    else if (dialog_kind == 5) change_disc(r);
  }

  // Lecteur de CD. Couvercle ouvert, le BIOS reprend la main (lecteur de CD, gestionnaire de mémoire :
  // copier une sauvegarde vers la cartouche, en supprimer). Changer de disque garde la mémoire de
  // sauvegarde du jeu lancé : c'est ainsi qu'un jeu sur plusieurs disques retrouve sa sauvegarde.
  // Une partie enregistrée (F9) ne note pas le lecteur : l'enregistrement s'arrête.
  void toggle_tray() {
    if (!host || !host->game_loaded() || !host->disc_control()) return;
    fin_enregistrement();
    const bool open = !host->tray_open();
    if (!host->set_tray_open(open)) show_notice("Le cœur refuse d'ouvrir ou de fermer le lecteur");
    else show_notice(open ? "Couvercle ouvert : menu du BIOS (gestionnaire de mémoire)" : "Couvercle fermé");
  }

  void change_disc(const std::string& path) {
    if (!host || !host->game_loaded()) return;
    fin_enregistrement();
    if (!host->change_disc(path)) {
      show_notice("Changement de disque refusé par le cœur : " + path);
      return;
    }
    settings.last_dir = fs::path(path).parent_path().string();
    settings.save();
    show_notice("Disque changé : " + fs::path(path).stem().string());
  }

  // Périphériques Saturn des deux ports, d'après les réglages (peut changer en cours de jeu).
  void apply_peripherals() {
    if (!host) return;
    for (unsigned p = 0; p < 2; ++p) {
      const kronos::Peripheral k = settings.input.player[p].peripheral;
      host->set_port_device(p, k == kronos::Peripheral::None ? RETRO_DEVICE_NONE
                               : k == kronos::Peripheral::Pad3D ? RETRO_DEVICE_ANALOG : RETRO_DEVICE_JOYPAD);
    }
  }

  // État des deux ports, lu juste avant chaque image émulée. Le clavier ne joue pas
  // pendant qu'une fenêtre de l'interface a la saisie.
  uint16_t feed_input() {
    const bool keyboard = !ImGui::GetIO().WantCaptureKeyboard;
    uint16_t any = 0;  // boutons des deux ports (mesure de latence)
    for (unsigned p = 0; p < 2; ++p) {
      const kronos::PortState st = input.state(p, keyboard);
      host->set_buttons(p, st.buttons);
      host->set_analog(p, st.x, st.y, st.l, st.r);
      dernier_etat[p] = st;
      any |= st.buttons;
    }
    return any;
  }

  // Sondage tardif : le cœur demande l'état des manettes au début de retro_run, puis à chaque
  // INTBACK du SMPC ou lecture directe d'un port. On relit alors SDL (événements gardés pour le
  // prochain tour de boucle) pour que le jeu voie l'appui du moment et non celui du début de
  // l'image : jusqu'à ~6 ms de gagnés selon l'endroit de l'INTBACK (docs/modernisation/LATENCE.md).
  // Lectures directes en rafale : SDL n'est repompé qu'une fois par demi-milliseconde.
  uint64_t last_poll_ns = 0;
  void late_poll() {
    // Pendant l'enregistrement d'une partie, l'état reste celui du début de l'image : le rejeu
    // (kronos-run --partie) le donne une fois par image, il faut donc que le jeu ait vu la même chose.
    if (!host || !SDL_IsMainThread() || enregistre) return;
    const uint64_t now = SDL_GetTicksNS();
    if (now - last_poll_ns < 500000) return;
    last_poll_ns = now;
    SDL_PumpEvents();
    feed_input();
  }

  // Fait avancer l'émulation au rythme du cœur (59,94 ou 50 images par seconde),
  // indépendamment de la fréquence de l'écran. Sans synchro : une image émulée par image
  // affichée, aussi vite que possible.
  void step_emulation() {
    const uint64_t now = SDL_GetTicksNS();
    const double dt = static_cast<double>(now - last_ticks) / 1e9;
    last_ticks = now;
    if (!host || !host->game_loaded() || paused) return;
    const double frame = 1.0 / (host->av_info().timing.fps > 1 ? host->av_info().timing.fps : 60.0);
    accumulator = no_vsync() ? frame : std::min(accumulator + dt, frame * 4);
    unsigned run = 0;
    while (accumulator >= frame && run < 3) {
      const uint16_t buttons = feed_input();
      noter_appuis();
      if (kronos::latence::actif()) kronos::latence::debut_image(buttons);
      host->run_frame();
      if (kronos::latence::actif()) kronos::latence::fin_image();
      accumulator -= frame;
      ++run;
      ++frames_counted;
      ++total_frames;
      if (std::getenv("KRONOS_TRACE") && total_frames % 300 == 0) std::fprintf(stderr, "[interface] %u images\n", total_frames);
      if (fps_from && total_frames == fps_from) fps_from_ticks = SDL_GetTicksNS();
      if (quit_after && total_frames >= quit_after) {
        const uint64_t t1 = SDL_GetTicksNS();
        const unsigned from = fps_from_ticks ? fps_from : 0;
        const uint64_t t0 = fps_from_ticks ? fps_from_ticks : first_frame_ticks;
        std::printf("fps : images %u à %u : %.1f im/s en moyenne (fenêtres d'1 s : %.1f à %.1f), présentation %s, %s\n", from,
                    total_frames, (total_frames - from) * 1e9 / static_cast<double>(t1 - t0), fps_win_min, fps_win_max,
                    vk->present_mode_name(), no_vsync() ? "sans synchro" : "avec synchro");
        std::fflush(stdout);
        quit = true;
        break;
      }
    }
    if (now - fps_ticks >= 1000000000ull) {
      fps = frames_counted * 1e9 / static_cast<double>(now - fps_ticks);
      frames_counted = 0;
      fps_ticks = now;
      if (total_frames > fps_from && fps_from_ticks) fps_win_min = std::min(fps_win_min, fps), fps_win_max = std::max(fps_win_max, fps);
      if (fps_log) {
        std::printf("[fps] %.1f im/s (image %u)\n", fps, total_frames);
        std::fflush(stdout);
      }
      if (no_vsync()) update_title();
    }
  }
  uint64_t first_frame_ticks = 0;

  void draw_game() {
    if (!host || !host->game_loaded() || !host->frame_width()) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 area_pos(vp->WorkPos.x, vp->WorkPos.y);
    const ImVec2 area(vp->WorkSize.x, vp->WorkSize.y);
    // Rapport 4:3 ; échelle entière en option.
    float w = area.x, h = area.x * 3.0f / 4.0f;
    if (h > area.y) h = area.y, w = area.y * 4.0f / 3.0f;
    if (settings.integer_scale) {
      const float base_h = static_cast<float>(host->frame_height() >= 400 ? host->frame_height() / 2 : host->frame_height());
      const float n = std::max(1.0f, std::floor(h / base_h));
      h = base_h * n;
      w = h * 4.0f / 3.0f;
    }
    const ImVec2 p0(area_pos.x + (area.x - w) * 0.5f, area_pos.y + (area.y - h) * 0.5f);
    // Le cœur présente une image à la taille exacte, origine en haut à gauche.
    const ImTextureID tex = vk->texture_for(host->vk_image(), host->frame_width(), host->frame_height());
    if (tex) ImGui::GetBackgroundDrawList()->AddImage(tex, p0, ImVec2(p0.x + w, p0.y + h));
  }

  // Filtres d'image : options du cœur, appliquées au chargement et à chaque changement.
  void apply_video_options() {
    if (!host) return;
    host->set_option("kronos_upscale_filter", settings.upscale_filter);
    host->set_option("kronos_video_filter_type", settings.output_filter);
  }

  void filter_menu() {
    static const char* const kUp[][2] = {{"none", "Aucun"}, {"hq4x", "hq4x"}, {"4xbrz", "4xBRZ"}, {"6xbrz", "6xBRZ"}};
    static const char* const kOut[][2] = {
        {"0", "Aucun"}, {"1", "Bilinéaire"}, {"2", "Bicubique"}, {"6", "Lignes de balayage"},
        {"3", "Désentrelacement adaptatif"}, {"5", "Désentrelacement bob"}};
    if (ImGui::BeginMenu("Agrandissement")) {
      for (const auto& e : kUp)
        if (ImGui::MenuItem(e[1], nullptr, settings.upscale_filter == e[0])) {
          settings.upscale_filter = e[0];
          settings.save();
          apply_video_options();
        }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Filtre de sortie")) {
      for (const auto& e : kOut)
        if (ImGui::MenuItem(e[1], nullptr, settings.output_filter == e[0])) {
          settings.output_filter = e[0];
          settings.save();
          apply_video_options();
        }
      ImGui::EndMenu();
    }
  }

  void draw_menu() {
    if (fullscreen && !ImGui::IsMousePosValid()) return;
    if (!ImGui::BeginMainMenuBar()) return;
    if (ImGui::BeginMenu("Fichier")) {
      if (ImGui::MenuItem("Ouvrir un disque...", "Ctrl+O")) open_dialog(1);
      if (ImGui::BeginMenu("Récents", !settings.recent.empty())) {
        const auto labels = settings.recent_labels(settings.recent.size());
        for (size_t i = 0; i < labels.size(); ++i) {
          ImGui::PushID(static_cast<int>(i));  // deux noms identiques ne doivent pas partager d'ID
          const bool clicked = ImGui::MenuItem(labels[i].c_str());
          ImGui::PopID();
          if (clicked) {
            const std::string path = settings.recent[i];  // start_game modifie la liste
            start_game(path);
            break;
          }
        }
        ImGui::EndMenu();
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Quitter", "Ctrl+Q")) quit = true;
      ImGui::EndMenu();
    }
    const bool running = host && host->game_loaded();
    if (ImGui::BeginMenu("Émulation")) {
      if (ImGui::MenuItem("Pause", "Espace", &paused, running)) {}
      if (ImGui::MenuItem("Réinitialiser", "Ctrl+R", false, running)) reset_game();
      const bool lecteur = running && host->disc_control();
      if (ImGui::MenuItem("Couvercle ouvert (menu du BIOS, sauvegardes)", nullptr, lecteur && host->tray_open(), lecteur))
        toggle_tray();
      if (ImGui::MenuItem("Changer de disque...", nullptr, false, lecteur)) open_dialog(5);
      if (ImGui::MenuItem("Arrêter", nullptr, false, running)) {
        stop_game();
        update_title();
      }
      ImGui::Separator();
      if (ImGui::MenuItem(enregistre ? "Arrêter l'enregistrement de la partie" : "Enregistrer une partie (test)", "F9", enregistre, running))
        enregistre ? fin_enregistrement() : debut_enregistrement();
      if (ImGui::MenuItem("Sauvegarder l'état", "F5", false, running)) save_state(state_slot);
      if (ImGui::MenuItem("Charger l'état", "F7", false, running)) load_state(state_slot);
      if (ImGui::BeginMenu("Emplacement")) {
        for (int i = 1; i <= 9; ++i) {
          const bool exists = running && fs::exists(state_path(i));
          const std::string label = std::to_string(i) + (exists ? "" : " (vide)");
          if (ImGui::MenuItem(label.c_str(), i == state_slot ? "F6" : nullptr, i == state_slot)) state_slot = i;
        }
        ImGui::EndMenu();
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Affichage")) {
      if (ImGui::MenuItem("Plein écran", "F11", fullscreen)) toggle_fullscreen();
      if (ImGui::MenuItem("Échelle entière", nullptr, &settings.integer_scale)) settings.save();
      if (ImGui::MenuItem("Images par seconde", nullptr, &settings.show_fps)) settings.save();
      // Mesure : émulation non bornée, présentation sans attente de la synchronisation verticale.
      if (ImGui::MenuItem("Sans synchro (vitesse maximale)", nullptr, no_vsync())) {
        settings.no_vsync = !no_vsync();
        no_vsync_cli = false;
        settings.save();
        accumulator = 0.0;
        last_ticks = SDL_GetTicksNS();
        update_title();
      }
      if (ImGui::BeginMenu("Présentation", !no_vsync())) {
        static const char* const modes[][2] = {{"auto", "Automatique (FIFO sur écran rapide)"},
                                               {"fifo", "FIFO"},
                                               {"mailbox", "MAILBOX"},
                                               {"immediate", "IMMEDIATE"}};
        for (const auto& m : modes)
          if (ImGui::MenuItem(m[1], nullptr, settings.presentation == m[0])) settings.presentation = m[0], settings.save();
        ImGui::Separator();
        ImGui::TextDisabled("En service : %s", vk->present_mode_name());
        ImGui::EndMenu();
      }
      ImGui::Separator();
      filter_menu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Son")) {
      if (ImGui::MenuItem("Couper le son", "Ctrl+M", settings.mute)) toggle_mute();
      volume_slider(160);
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Réglages")) {
      if (ImGui::MenuItem("BIOS, cœur, cartouche et son...")) show_settings = true;
      if (ImGui::MenuItem("Manettes et clavier...")) show_input = true;
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Aide")) {
      if (ImGui::MenuItem("Commandes et à propos...")) show_about = true;
      ImGui::EndMenu();
    }
    if ((settings.show_fps || no_vsync()) && running) ImGui::Text("   %.1f im/s%s", fps, no_vsync() ? " (sans synchro)" : "");
    if (!notice.empty() && SDL_GetTicksNS() < notice_until) ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.5f, 1), "   %s", notice.c_str());
    if (!status.empty()) ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "   %s", status.c_str());
    ImGui::EndMainMenuBar();
  }

  // Curseur du volume (menu Son et fenêtre des réglages) : gain appliqué pendant le glissement,
  // réglage enregistré au lâcher.
  void volume_slider(float width) {
    ImGui::SetNextItemWidth(width);
    if (ImGui::SliderInt("Volume", &settings.volume, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp)) apply_volume();
    if (ImGui::IsItemDeactivatedAfterEdit()) settings.save();
  }

  // Réglages > cartouche et sauvegardes.
  void cartridge_settings() {
    static const char* const carts[][2] = {{"none", "Aucune"},
                                           {"512K_backup_ram", "Sauvegarde 512 Ko (4 Mbit, Sega)"},
                                           {"1M_backup_ram", "Sauvegarde 1 Mo (8 Mbit)"},
                                           {"2M_backup_ram", "Sauvegarde 2 Mo (16 Mbit)"},
                                           {"4M_backup_ram", "Sauvegarde 4 Mo (32 Mbit)"},
                                           {"1M_extended_ram", "Extension RAM 1 Mo"},
                                           {"4M_extended_ram", "Extension RAM 4 Mo"},
                                           {"16M_extended_ram", "Extension RAM 16 Mo (prototypes)"}};
    const char* current = carts[0][1];
    for (const auto& c : carts)
      if (settings.cartridge == c[0]) current = c[1];
    if (ImGui::BeginCombo("Cartouche", current)) {
      for (const auto& c : carts)
        if (ImGui::Selectable(c[1], settings.cartridge == c[0])) settings.cartridge = c[0], settings.save();
      ImGui::EndCombo();
    }
    if (settings.cartridge.find("backup") != std::string::npos &&
        ImGui::Checkbox("Une seule cartouche pour tous les jeux (sinon, une par jeu)", &settings.shared_cartridge))
      settings.save();
    ImGui::TextDisabled("Prise en compte à la prochaine réinitialisation (Ctrl+R) ou au prochain lancement.\n"
                        "Les jeux qui exigent une extension RAM ou une cartouche ROM la reçoivent d'office.");
    if (cartridge_changed() && ImGui::Button("Réinitialiser avec cette cartouche")) reset_game();
    const std::string saves = (fs::path(kronos::Settings::config_dir()) / "kronos" / "saturn").string();
    ImGui::TextWrapped("Sauvegardes (mémoire interne et cartouches, écrites dès que le jeu sauvegarde) : %s", saves.c_str());
    if (ImGui::Button("Ouvrir le dossier des sauvegardes")) {
      std::error_code ec;
      fs::create_directories(saves, ec);
      if (!SDL_OpenURL(("file://" + saves).c_str())) show_notice(std::string("Ouverture impossible : ") + SDL_GetError());
    }
  }

  void draw_windows() {
    if (show_settings) {
      ImGui::SetNextWindowSize(ImVec2(620, 0), ImGuiCond_Appearing);
      if (ImGui::Begin("Réglages", &show_settings)) {
        ImGui::TextWrapped("BIOS Saturn : %s", settings.bios_path.empty() ? "(aucun)" : settings.bios_path.c_str());
        if (ImGui::Button("Choisir le BIOS...")) open_dialog(2);
        ImGui::Separator();
        const std::string core = find_core(settings);
        ImGui::TextWrapped("Cœur : %s", core.empty() ? "(introuvable)" : core.c_str());
        if (ImGui::Button("Choisir le cœur...")) open_dialog(3);
        ImGui::Separator();
        {
          static const char* const cartes[] = {"Aucune", "NTSC (version 1)", "PAL MK-80310 (version 2)"};
          if (ImGui::Combo("Carte Video CD (MPEG)", &settings.mpeg_card, cartes, 3)) settings.save();
        }
        ImGui::TextDisabled("Pris en compte au prochain lancement d'un disque.");
        ImGui::TextWrapped("ROM de la carte (lecteur Video CD intégré, facultative) : %s",
                           settings.mpeg_rom_path.empty() ? "(aucune)" : settings.mpeg_rom_path.c_str());
        if (ImGui::Button("Choisir la ROM de la carte...")) open_dialog(4);
        if (!settings.mpeg_rom_path.empty()) {
          ImGui::SameLine();
          if (ImGui::Button("Retirer la ROM")) settings.mpeg_rom_path.clear(), settings.save();
        }
        ImGui::Separator();
        cartridge_settings();
        ImGui::Separator();
        volume_slider(240);
        bool mute = settings.mute;
        if (ImGui::Checkbox("Couper le son (Ctrl+M)", &mute)) toggle_mute();
        ImGui::Separator();
        ImGui::TextDisabled("Fichier de réglages : %s/kronos.ini", kronos::Settings::config_dir().c_str());
      }
      ImGui::End();
    }
    if (show_input) kronos::draw_input_window(input, &show_input);
    else if (input.capturing()) input.cancel_capture();
    if (input.take_dirty()) {
      settings.save();
      apply_peripherals();
    }
    if (show_about) {
      ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
      if (ImGui::Begin("Kronos", &show_about)) {
        if (host) ImGui::Text("Cœur : %s", host->core_name().c_str());
        ImGui::Separator();
        ImGui::TextUnformatted("Espace = pause ; F11 = plein écran ; Ctrl+O = ouvrir ; Ctrl+R = réinitialiser\n"
                               "Ctrl+M = couper ou rétablir le son (volume : menu Son)\n"
                               "F5 = sauvegarder l'état ; F7 = le charger ; F6 = emplacement suivant (1 à 9)\n"
                               "F9 = enregistrer une partie pour les tests (tests/parties/LISEZMOI.md)\n"
                               "Les manettes sont reconnues dès qu'elles sont branchées (joueurs 1 et 2).\n"
                               "Boutons et touches : Réglages > Manettes et clavier.");
      }
      ImGui::End();
    }
    if (!host) {
      const ImGuiViewport* vp = ImGui::GetMainViewport();
      ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                              ImGuiCond_Always, ImVec2(0.5f, 0.5f));
      ImGui::Begin("##accueil", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
      ImGui::TextUnformatted("Kronos - émulateur Sega Saturn");
      ImGui::Spacing();
      if (ImGui::Button("Ouvrir un disque...", ImVec2(260, 0))) open_dialog(1);
      const auto labels = settings.recent_labels(5);
      for (size_t i = 0; i < labels.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));  // deux noms identiques ne doivent pas partager d'ID
        const bool clicked = ImGui::Selectable(labels[i].c_str());
        ImGui::PopID();
        if (clicked) {
          const std::string path = settings.recent[i];
          start_game(path);
          break;
        }
      }
      ImGui::End();
    }
  }

  void toggle_fullscreen() {
    fullscreen = !fullscreen;
    SDL_SetWindowFullscreen(window, fullscreen);
  }

  void handle_event(const SDL_Event& e) {
    // Branchements de manettes ; pendant la saisie d'une commande, l'événement s'arrête là.
    const bool consumed = input.handle_event(e);
    const std::string message = input.take_message();
    if (!message.empty()) show_notice(message);
    if (consumed) return;
    ImGui_ImplSDL3_ProcessEvent(&e);
    switch (e.type) {
      case SDL_EVENT_QUIT: quit = true; break;
      case SDL_EVENT_DROP_FILE:
        if (e.drop.data) start_game(e.drop.data);
        break;
      case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        limit_window_to_display();
        break;
      case SDL_EVENT_WINDOW_RESIZED:
        if (!fullscreen) settings.window_w = e.window.data1, settings.window_h = e.window.data2;
        break;
      case SDL_EVENT_KEY_DOWN: {
        if (ImGui::GetIO().WantCaptureKeyboard) break;
        const bool ctrl = e.key.mod & SDL_KMOD_CTRL;
        if (e.key.key == SDLK_F11) toggle_fullscreen();
        else if (e.key.key == SDLK_SPACE && host) paused = !paused;
        else if (ctrl && e.key.key == SDLK_O) open_dialog(1);
        else if (ctrl && e.key.key == SDLK_Q) quit = true;
        else if (ctrl && e.key.key == SDLK_R && host) reset_game();
        else if (ctrl && e.key.key == SDLK_M) toggle_mute();
        else if (e.key.key == SDLK_F9) enregistre ? fin_enregistrement() : debut_enregistrement();
        else if (e.key.key == SDLK_F5) save_state(state_slot);
        else if (e.key.key == SDLK_F7) load_state(state_slot);
        else if (e.key.key == SDLK_F6) {
          state_slot = state_slot % 9 + 1;
          show_notice("Emplacement de sauvegarde : " + std::to_string(state_slot));
        }
        break;
      }
      default: break;
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  App app;
  app.settings.load();
  // Test : capture de la fenêtre après N images d'émulation, puis sortie.
  unsigned capture_after = 0;
  std::string capture_path;
  // Test : la fenêtre passe à la taille LxH à l'image N (--resize-at N LxH), comme un redimensionnement à la souris.
  unsigned resize_at = 0;
  int resize_w = 0, resize_h = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--bios" && i + 1 < argc) app.settings.bios_path = argv[++i];
    else if (a == "--core" && i + 1 < argc) app.settings.core_path = argv[++i];
    else if (a == "--vulkan") {}  // ancien choix du rendu : Vulkan est le seul
    else if (a == "--no-vsync") app.no_vsync_cli = true;  // sans synchro pour cette session (non enregistré)
    else if (a == "--fps-log") app.fps_log = true;
    else if (a == "--quit-after" && i + 1 < argc) app.quit_after = static_cast<unsigned>(std::atoi(argv[++i]));
    else if (a == "--fps-from" && i + 1 < argc) app.fps_from = static_cast<unsigned>(std::atoi(argv[++i]));
    else if (a == "--manettes") app.show_input = true;  // ouvre le réglage des manettes au démarrage
    else if (a == "--resize-at" && i + 2 < argc) {
      resize_at = static_cast<unsigned>(std::atoi(argv[++i]));
      std::sscanf(argv[++i], "%dx%d", &resize_w, &resize_h);
    }
    else if (a == "--capture" && i + 2 < argc) capture_after = static_cast<unsigned>(std::atoi(argv[++i])), capture_path = argv[++i];
    else if (a[0] != '-') app.game_path = a;
  }

  bool sdl_ok = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD);
  if (!sdl_ok && !std::getenv("SDL_VIDEO_DRIVER")) {
    // Certaines sessions Wayland n'annoncent aucun écran à SDL : on repasse par X11.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    sdl_ok = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD);
  }
  if (!sdl_ok) {
    std::fprintf(stderr, "erreur : SDL_Init : %s\n", SDL_GetError());
    return 1;
  }
  trace("SDL initialisée");
  kronos::latence::demarrer();
  if (kronos::latence::actif()) {
    kronos::LibretroHost::hook_input_read = kronos::latence::lecture_entree;
    kronos::LibretroHost::hook_video = kronos::latence::image_rendue;
  }
  app.window = SDL_CreateWindow("Kronos", app.settings.window_w, app.settings.window_h,
                                SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE |
                                    SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!app.window) {
    std::fprintf(stderr, "erreur : fenêtre : %s\n", SDL_GetError());
    return 1;
  }
  app.limit_window_to_display();
  trace("fenêtre créée");
  kronos::VkDisplay vk_display;
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  {
    std::string error;
    if (!vk_display.init(app.window, &error)) {
      std::fprintf(stderr, "erreur : Vulkan : %s\n", error.c_str());
      return 1;
    }
    app.vk = &vk_display;
  }
  trace("affichage Vulkan prêt");
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
  app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
  app.apply_volume();
  app.dialog_mutex = SDL_CreateMutex();
  app.input.init(kronos::Settings::config_dir());

  trace("son prêt");
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::StyleColorsDark();
  ImGui::GetStyle().WindowRounding = 6.0f;
  ImGui::GetStyle().FrameRounding = 4.0f;
  trace("ImGui prêt");
  if (!app.game_path.empty()) {
    const std::string path = app.game_path;
    app.start_game(path);
  }
  app.last_ticks = app.fps_ticks = app.first_frame_ticks = SDL_GetTicksNS();

  unsigned loops = 0;
  uint64_t next_present = SDL_GetTicksNS();
  while (!app.quit) {
    ++loops;
  if (std::getenv("KRONOS_TRACE") && loops % 120 == 0) std::fprintf(stderr, "[interface] boucle %u, images %u\n", loops, app.total_frames);
    SDL_Event e;
    while (SDL_PollEvent(&e)) app.handle_event(e);
    if (kronos::latence::actif()) kronos::latence::debut_boucle(0);
    app.poll_dialog();

    if (resize_at && app.total_frames >= resize_at && resize_w > 0 && resize_h > 0) {
      SDL_SetWindowSize(app.window, resize_w, resize_h);
      SDL_SyncWindow(app.window);
      resize_at = 0;
    }
    app.vk->set_no_vsync(app.no_vsync());
    {
      const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(app.window));
      const double emu_fps = app.host && app.host->game_loaded() && app.host->av_info().timing.fps > 1 ? app.host->av_info().timing.fps : 60.0;
      app.vk->set_presentation(app.settings.presentation, mode ? mode->refresh_rate : 0.0, emu_fps);
    }
    app.vk->new_frame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    app.step_emulation();
    app.draw_game();
    app.draw_menu();
    app.draw_windows();
    ImGui::Render();

    const bool want_capture = capture_after && app.total_frames >= capture_after;
    std::vector<unsigned char> px;
    int w = 0, h = 0;
    app.vk->render(ImGui::GetDrawData());
    if (want_capture) app.vk->capture(&px, &w, &h);
    if (want_capture) {
      if (std::FILE* f = std::fopen(capture_path.c_str(), "wb")) {
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::fwrite(px.data(), 1, px.size(), f);
        std::fclose(f);
      }
      app.quit = true;
    }

    // Rythme : une image affichée par image émulée (ou 60 par seconde sans jeu). Sans synchro,
    // pas d'attente : la boucle repart aussitôt (ni cadence, ni synchronisation verticale).
    if (app.no_vsync() && app.host && app.host->game_loaded() && !app.paused) {
      next_present = SDL_GetTicksNS();
      continue;
    }
    const double fps = app.host && app.host->game_loaded() && app.host->av_info().timing.fps > 1 ? app.host->av_info().timing.fps : 60.0;
    const uint64_t period = static_cast<uint64_t>(1e9 / fps);
    const uint64_t now = SDL_GetTicksNS();
    next_present = next_present + period > now ? next_present + period : now;
    if (next_present > now) SDL_DelayPrecise(next_present - now);
  }

  app.stop_game();
  kronos::latence::arreter();
  app.settings.save();
  app.input.shutdown();
  ImGui_ImplSDL3_Shutdown();
  vk_display.shutdown();
  ImGui::DestroyContext();
  SDL_DestroyWindow(app.window);
  SDL_Quit();
  return 0;
}
