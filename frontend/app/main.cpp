// Kronos : interface autonome.
//
// Petit frontal libretro : une fenêtre SDL3 avec un contexte OpenGL 4.3, Dear ImGui
// pour les menus, le cœur kronos_libretro.so pour l'émulation. Le son passe par un
// flux audio SDL, les manettes par l'API gamepad de SDL et le clavier.
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "app/settings.h"
#include "app/vk_display.h"
#include "host/libretro_host.h"

namespace fs = std::filesystem;

namespace {

void trace(const char* what) {
  if (std::getenv("KRONOS_TRACE")) std::fprintf(stderr, "[interface] %s\n", what);
}

void* gl_proc(const char* name) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name)); }

// glBindFramebuffer n'est pas dans l'en-tête OpenGL 1.x : chargé au démarrage.
void (*bind_framebuffer)(GLenum, GLuint) = nullptr;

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
  kronos::VkDisplay* vk = nullptr;  // affichage Vulkan, ou nul en OpenGL
  kronos::LibretroHost* host = nullptr;
  SDL_Window* window = nullptr;
  SDL_AudioStream* audio = nullptr;
  std::string game_path, status, system_dir;
  bool paused = false, quit = false, show_settings = false, show_about = false, fullscreen = false;
  double accumulator = 0.0;
  uint64_t last_ticks = 0;
  uint16_t keyboard_buttons = 0;
  std::vector<SDL_Gamepad*> pads;
  // Mesure de vitesse
  unsigned frames_counted = 0, total_frames = 0;
  uint64_t fps_ticks = 0;
  double fps = 0.0;
  // Dialogue de fichier : le résultat arrive sur un autre fil, il est repris ici.
  SDL_Mutex* dialog_mutex = nullptr;
  std::string dialog_result;
  int dialog_kind = 0;  // 1 disque, 2 BIOS, 3 cœur

  void stop_game() {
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
    if (vk) {
      host->set_renderer(kronos::LibretroHost::Renderer::Vulkan);
      host->set_vulkan(vk->setup());
    }
    host->set_directories(system_dir, kronos::Settings::config_dir());
    apply_video_options();
    host->set_audio_sink([this](const int16_t* data, size_t frames) {
      // Au-delà de 0,15 s en attente, on jette : la latence ne doit pas grandir.
      if (SDL_GetAudioStreamQueued(audio) < static_cast<int>(44100 * 4 * 0.15))
        SDL_PutAudioStreamData(audio, data, static_cast<int>(frames * 4));
    });
    std::string error;
    if (!host->load_core(core, &error) || !host->load_game(path, vk ? nullptr : gl_proc, &error)) {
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
    SDL_SetWindowTitle(window, ("Kronos – " + fs::path(path).stem().string()).c_str());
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
    if (kind == 1) SDL_ShowOpenFileDialog(dialog_cb, this, window, disc_filters, 2, start, false);
    else if (kind == 2) SDL_ShowOpenFileDialog(dialog_cb, this, window, bios_filters, 2, start, false);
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
  }

  // Manette numérique : clavier et manettes réunis (masque RETRO_DEVICE_ID_JOYPAD_*).
  uint16_t pad_buttons(unsigned player) const {
    uint16_t b = player == 0 ? keyboard_buttons : 0;
    if (player < pads.size() && pads[player]) {
      SDL_Gamepad* g = pads[player];
      struct Map { SDL_GamepadButton sdl; unsigned id; };
      static const Map maps[] = {
          {SDL_GAMEPAD_BUTTON_DPAD_UP, RETRO_DEVICE_ID_JOYPAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN},
          {SDL_GAMEPAD_BUTTON_DPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT},
          {SDL_GAMEPAD_BUTTON_SOUTH, RETRO_DEVICE_ID_JOYPAD_B}, {SDL_GAMEPAD_BUTTON_EAST, RETRO_DEVICE_ID_JOYPAD_A},
          {SDL_GAMEPAD_BUTTON_WEST, RETRO_DEVICE_ID_JOYPAD_Y}, {SDL_GAMEPAD_BUTTON_NORTH, RETRO_DEVICE_ID_JOYPAD_X},
          {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, RETRO_DEVICE_ID_JOYPAD_L}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, RETRO_DEVICE_ID_JOYPAD_R},
          {SDL_GAMEPAD_BUTTON_START, RETRO_DEVICE_ID_JOYPAD_START}, {SDL_GAMEPAD_BUTTON_BACK, RETRO_DEVICE_ID_JOYPAD_SELECT},
      };
      for (const Map& m : maps)
        if (SDL_GetGamepadButton(g, m.sdl)) b |= static_cast<uint16_t>(1u << m.id);
      if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_L2;
      if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_R2;
      const int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
      if (lx < -16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
      if (lx > 16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
      if (ly < -16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
      if (ly > 16000) b |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
    }
    return b;
  }

  // Clavier : flèches, Entrée = Start ; Z X C = A B C ; A S D = X Y Z ; Q E = L R.
  void update_keyboard() {
    const bool* k = SDL_GetKeyboardState(nullptr);
    struct Map { SDL_Scancode sc; unsigned id; };
    static const Map maps[] = {
        {SDL_SCANCODE_UP, RETRO_DEVICE_ID_JOYPAD_UP}, {SDL_SCANCODE_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN},
        {SDL_SCANCODE_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT}, {SDL_SCANCODE_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT},
        {SDL_SCANCODE_RETURN, RETRO_DEVICE_ID_JOYPAD_START},
        {SDL_SCANCODE_Z, RETRO_DEVICE_ID_JOYPAD_B}, {SDL_SCANCODE_X, RETRO_DEVICE_ID_JOYPAD_A},
        {SDL_SCANCODE_C, RETRO_DEVICE_ID_JOYPAD_R}, {SDL_SCANCODE_A, RETRO_DEVICE_ID_JOYPAD_Y},
        {SDL_SCANCODE_S, RETRO_DEVICE_ID_JOYPAD_X}, {SDL_SCANCODE_D, RETRO_DEVICE_ID_JOYPAD_L},
        {SDL_SCANCODE_Q, RETRO_DEVICE_ID_JOYPAD_L2}, {SDL_SCANCODE_E, RETRO_DEVICE_ID_JOYPAD_R2},
    };
    keyboard_buttons = 0;
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    for (const Map& m : maps)
      if (k[m.sc]) keyboard_buttons |= static_cast<uint16_t>(1u << m.id);
  }

  // Fait avancer l'émulation au rythme du cœur (59,94 ou 50 images par seconde),
  // indépendamment de la fréquence de l'écran.
  void step_emulation() {
    const uint64_t now = SDL_GetTicksNS();
    const double dt = static_cast<double>(now - last_ticks) / 1e9;
    last_ticks = now;
    if (!host || !host->game_loaded() || paused) return;
    const double frame = 1.0 / (host->av_info().timing.fps > 1 ? host->av_info().timing.fps : 60.0);
    accumulator = std::min(accumulator + dt, frame * 4);
    unsigned run = 0;
    while (accumulator >= frame && run < 3) {
      host->set_buttons(0, pad_buttons(0));
      host->set_buttons(1, pad_buttons(1));
      host->run_frame();
      accumulator -= frame;
      ++run;
      ++frames_counted;
      ++total_frames;
      if (std::getenv("KRONOS_TRACE") && total_frames % 300 == 0) std::fprintf(stderr, "[interface] %u images\n", total_frames);
    }
    if (now - fps_ticks >= 1000000000ull) {
      fps = frames_counted * 1e9 / static_cast<double>(now - fps_ticks);
      frames_counted = 0;
      fps_ticks = now;
    }
  }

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
    if (vk) {
      // Vulkan : le cœur présente une image à la taille exacte, origine en haut à gauche.
      const ImTextureID tex = vk->texture_for(host->vk_image(), host->frame_width(), host->frame_height());
      if (tex) ImGui::GetBackgroundDrawList()->AddImage(tex, p0, ImVec2(p0.x + w, p0.y + h));
      return;
    }
    const float u = static_cast<float>(host->frame_width()) / static_cast<float>(host->texture_width());
    const float v = static_cast<float>(host->frame_height()) / static_cast<float>(host->texture_height());
    // Origine OpenGL en bas à gauche : l'image est retournée.
    ImGui::GetBackgroundDrawList()->AddImage(static_cast<ImTextureID>(host->color_texture()), p0, ImVec2(p0.x + w, p0.y + h),
                                             ImVec2(0, v), ImVec2(u, 0));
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
        {"0", "Aucun"}, {"6", "Lignes de balayage"}, {"3", "Désentrelacement adaptatif"}, {"5", "Désentrelacement bob"}};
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
        for (const auto& r : settings.recent)
          if (ImGui::MenuItem(fs::path(r).filename().string().c_str())) {
            const std::string path = r;  // start_game modifie la liste
            start_game(path);
            break;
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
      if (ImGui::MenuItem("Réinitialiser", "Ctrl+R", false, running)) host->reset();
      if (ImGui::MenuItem("Arrêter", nullptr, false, running)) {
        stop_game();
        SDL_SetWindowTitle(window, "Kronos");
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Affichage")) {
      if (ImGui::MenuItem("Plein écran", "F11", fullscreen)) toggle_fullscreen();
      if (ImGui::MenuItem("Échelle entière", nullptr, &settings.integer_scale)) settings.save();
      if (ImGui::MenuItem("Images par seconde", nullptr, &settings.show_fps)) settings.save();
      ImGui::Separator();
      filter_menu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Réglages")) {
      if (ImGui::MenuItem("BIOS et cœur...")) show_settings = true;
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Aide")) {
      if (ImGui::MenuItem("Commandes et à propos...")) show_about = true;
      ImGui::EndMenu();
    }
    if (settings.show_fps && running) ImGui::Text("   %.1f im/s", fps);
    if (!status.empty()) ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "   %s", status.c_str());
    ImGui::EndMainMenuBar();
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
        ImGui::TextDisabled("Fichier de réglages : %s/kronos.ini", kronos::Settings::config_dir().c_str());
      }
      ImGui::End();
    }
    if (show_about) {
      ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
      if (ImGui::Begin("Kronos", &show_about)) {
        if (host) ImGui::Text("Cœur : %s", host->core_name().c_str());
        ImGui::Separator();
        ImGui::TextUnformatted("Clavier : flèches ; Entrée = Start\nZ X C = A B C ; A S D = X Y Z ; Q E = L R\n"
                               "Espace = pause ; F11 = plein écran ; Ctrl+O = ouvrir ; Ctrl+R = réinitialiser\n"
                               "Les manettes sont reconnues automatiquement (joueurs 1 et 2).");
      }
      ImGui::End();
    }
    if (!host) {
      const ImGuiViewport* vp = ImGui::GetMainViewport();
      ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                              ImGuiCond_Always, ImVec2(0.5f, 0.5f));
      ImGui::Begin("##accueil", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
      ImGui::TextUnformatted("Kronos – émulateur Sega Saturn");
      ImGui::Spacing();
      if (ImGui::Button("Ouvrir un disque...", ImVec2(260, 0))) open_dialog(1);
      for (size_t i = 0; i < std::min<size_t>(5, settings.recent.size()); ++i) {
        const std::string label = fs::path(settings.recent[i]).stem().string();
        if (ImGui::Selectable(label.c_str())) {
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
    ImGui_ImplSDL3_ProcessEvent(&e);
    switch (e.type) {
      case SDL_EVENT_QUIT: quit = true; break;
      case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_Gamepad* g = SDL_OpenGamepad(e.gdevice.which)) pads.push_back(g);
        break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        for (auto& g : pads)
          if (g && SDL_GetGamepadID(g) == e.gdevice.which) {
            SDL_CloseGamepad(g);
            g = nullptr;
          }
        pads.erase(std::remove(pads.begin(), pads.end(), nullptr), pads.end());
        break;
      case SDL_EVENT_DROP_FILE:
        if (e.drop.data) start_game(e.drop.data);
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
        else if (ctrl && e.key.key == SDLK_R && host) host->reset();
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
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--bios" && i + 1 < argc) app.settings.bios_path = argv[++i];
    else if (a == "--core" && i + 1 < argc) app.settings.core_path = argv[++i];
    else if (a == "--vulkan") app.settings.renderer = "vulkan";
    else if (a == "--gl") app.settings.renderer = "opengl";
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
  const bool use_vulkan = app.settings.renderer == "vulkan";
  if (!use_vulkan) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
  }
  app.window = SDL_CreateWindow("Kronos", app.settings.window_w, app.settings.window_h,
                                (use_vulkan ? SDL_WINDOW_VULKAN : SDL_WINDOW_OPENGL) | SDL_WINDOW_RESIZABLE |
                                    SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!app.window) {
    std::fprintf(stderr, "erreur : fenêtre : %s\n", SDL_GetError());
    return 1;
  }
  trace("fenêtre créée");
  SDL_GLContext gl = nullptr;
  kronos::VkDisplay vk_display;
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  if (use_vulkan) {
    std::string error;
    if (!vk_display.init(app.window, &error)) {
      std::fprintf(stderr, "erreur : Vulkan : %s\n", error.c_str());
      return 1;
    }
    app.vk = &vk_display;
  } else {
    gl = SDL_GL_CreateContext(app.window);
    if (!gl) {
      std::fprintf(stderr, "erreur : contexte OpenGL 4.3 : %s\n", SDL_GetError());
      return 1;
    }
    SDL_GL_MakeCurrent(app.window, gl);
    // Pas de synchronisation verticale : sur certains bureaux, une fenêtre cachée ou
    // sur un autre espace de travail bloque l'échange d'images pendant des secondes.
    // Le rythme est donné par l'horloge (voir la fin de la boucle).
    SDL_GL_SetSwapInterval(0);
    bind_framebuffer = reinterpret_cast<void (*)(GLenum, GLuint)>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    ImGui_ImplSDL3_InitForOpenGL(app.window, gl);
    ImGui_ImplOpenGL3_Init("#version 430");
  }
  trace("contexte OpenGL prêt");
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
  app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
  app.dialog_mutex = SDL_CreateMutex();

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
  app.last_ticks = app.fps_ticks = SDL_GetTicksNS();

  unsigned loops = 0;
  uint64_t next_present = SDL_GetTicksNS();
  while (!app.quit) {
    ++loops;
  if (std::getenv("KRONOS_TRACE") && loops % 120 == 0) std::fprintf(stderr, "[interface] boucle %u, images %u\n", loops, app.total_frames);
    SDL_Event e;
    while (SDL_PollEvent(&e)) app.handle_event(e);
    app.poll_dialog();

    if (app.vk) app.vk->new_frame();
    else ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    app.update_keyboard();
    app.step_emulation();
    app.draw_game();
    app.draw_menu();
    app.draw_windows();
    ImGui::Render();

    const bool want_capture = capture_after && app.total_frames >= capture_after;
    std::vector<unsigned char> px;
    int w = 0, h = 0;
    if (app.vk) {
      app.vk->render(ImGui::GetDrawData());
      if (want_capture) app.vk->capture(&px, &w, &h);
    } else {
      // Le cœur laisse ses propres liaisons OpenGL : on revient à la fenêtre.
      SDL_GetWindowSizeInPixels(app.window, &w, &h);
      bind_framebuffer(0x8D40 /* GL_FRAMEBUFFER */, 0);
      glViewport(0, 0, w, h);
      glDisable(GL_SCISSOR_TEST);
      glClearColor(0.f, 0.f, 0.f, 1.f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      if (want_capture) {
        std::vector<unsigned char> flipped(static_cast<size_t>(w) * h * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, flipped.data());
        px.resize(flipped.size());
        for (int y = 0; y < h; ++y)
          std::copy_n(&flipped[static_cast<size_t>(h - 1 - y) * w * 3], static_cast<size_t>(w) * 3, &px[static_cast<size_t>(y) * w * 3]);
      }
      SDL_GL_SwapWindow(app.window);
    }
    if (want_capture) {
      if (std::FILE* f = std::fopen(capture_path.c_str(), "wb")) {
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::fwrite(px.data(), 1, px.size(), f);
        std::fclose(f);
      }
      app.quit = true;
    }

    // Rythme : une image affichée par image émulée (ou 60 par seconde sans jeu).
    const double fps = app.host && app.host->game_loaded() && app.host->av_info().timing.fps > 1 ? app.host->av_info().timing.fps : 60.0;
    const uint64_t period = static_cast<uint64_t>(1e9 / fps);
    const uint64_t now = SDL_GetTicksNS();
    next_present = next_present + period > now ? next_present + period : now;
    if (next_present > now) SDL_DelayPrecise(next_present - now);
  }

  app.stop_game();
  app.settings.save();
  if (app.vk) {
    ImGui_ImplSDL3_Shutdown();
    vk_display.shutdown();
  } else {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    SDL_GL_DestroyContext(gl);
  }
  ImGui::DestroyContext();
  SDL_DestroyWindow(app.window);
  SDL_Quit();
  return 0;
}
