// Mesure de la latence d'entrée (voir latence.h).
#include "app/latence.h"

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <time.h>

namespace kronos::latence {
namespace {

struct Image {
  uint64_t boucle = 0;       // numéro de tour de la boucle principale
  uint64_t t_sondage = 0;    // fin de SDL_PollEvent du tour
  uint64_t t_debut = 0;      // état des manettes remis au cœur, appel de retro_run
  uint64_t t_lecture1 = 0;   // première lecture d'un port par le cœur
  uint64_t t_lecture_n = 0;  // dernière lecture (INTBACK de l'image, s'il y en a un)
  unsigned lectures = 0;
  uint64_t t_lecture_appui = 0;  // première lecture qui voit un bouton enfoncé
  uint64_t t_video = 0;      // video_cb (composition faite au VBLANK-IN)
  uint64_t t_fin = 0;        // retour de retro_run
  uint16_t boutons = 0;
};

struct Present {
  uint64_t id = 0, boucle = 0, t_avant = 0, t_apres = 0, t_affiche = 0;
  const char* mode = "?";
};

struct Appui {
  uint64_t t_appui = 0, t_relache = 0;
};

bool g_actif = false, g_appui = false;
std::string g_dossier;
uint64_t g_boucle = 0, g_t_sondage = 0;
std::vector<Image> g_images;
std::mutex g_present_mutex;  // present_affiche vient du fil de vkWaitForPresentKHR
std::vector<Present> g_presents;
std::mutex g_appui_mutex;
std::vector<Appui> g_appuis;
std::atomic<bool> g_stop{false};
std::thread g_fil;
SDL_JoystickID g_manette = 0;
SDL_Joystick* g_joystick = nullptr;  // ouvert ici : SDL_GetJoystickFromID ne rend qu'une manette ouverte

void fil_appuis() {
  std::mt19937 rng(12345);
  std::uniform_int_distribution<int> attente(250, 650), duree(80, 140);
  SDL_Joystick* j = g_joystick;
  // Laisser le jeu démarrer : les appuis commencent après 1 s.
  std::this_thread::sleep_for(std::chrono::milliseconds(1000));
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(attente(rng)));
    if (g_stop) break;
    Appui a;
    a.t_appui = maintenant();
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_SOUTH, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(duree(rng)));
    a.t_relache = maintenant();
    SDL_SetJoystickVirtualButton(j, SDL_GAMEPAD_BUTTON_SOUTH, false);
    std::lock_guard l(g_appui_mutex);
    g_appuis.push_back(a);
  }
}

}  // namespace

bool actif() { return g_actif; }

uint64_t maintenant() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<uint64_t>(ts.tv_nsec);
}

int mode_impose() {
  const char* m = std::getenv("KRONOS_LATENCE_MODE");
  if (!m) return -1;
  if (!std::strcmp(m, "fifo")) return VK_PRESENT_MODE_FIFO_KHR;
  if (!std::strcmp(m, "immediate")) return VK_PRESENT_MODE_IMMEDIATE_KHR;
  if (!std::strcmp(m, "mailbox")) return VK_PRESENT_MODE_MAILBOX_KHR;
  if (!std::strcmp(m, "fifo_latest_ready")) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
  return -1;
}

void demarrer() {
  const char* d = std::getenv("KRONOS_LATENCE");
  if (!d || !*d) return;
  g_actif = true;
  g_dossier = d;
  g_images.reserve(1 << 16);
  g_presents.reserve(1 << 16);
  const char* a = std::getenv("KRONOS_LATENCE_APPUI");
  g_appui = a && *a == '1';
  if (g_appui) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = 0x1209;
    desc.product_id = 0x1a7e;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "Manette de mesure de latence";
    g_manette = SDL_AttachVirtualJoystick(&desc);
    if (g_manette) g_joystick = SDL_OpenJoystick(g_manette);
    if (g_joystick) g_fil = std::thread(fil_appuis);
    else std::fprintf(stderr, "latence : manette virtuelle impossible : %s\n", SDL_GetError());
  }
}

void arreter() {
  if (!g_actif) return;
  g_stop = true;
  if (g_fil.joinable()) g_fil.join();
  if (FILE* f = std::fopen((g_dossier + "/images.csv").c_str(), "w")) {
    std::fprintf(f, "boucle,t_sondage,t_debut,t_lecture1,t_lecture_n,lectures,t_video,t_fin,boutons,t_lecture_appui\n");
    for (const Image& i : g_images)
      std::fprintf(f, "%llu,%llu,%llu,%llu,%llu,%u,%llu,%llu,%u,%llu\n", (unsigned long long)i.boucle, (unsigned long long)i.t_sondage,
                   (unsigned long long)i.t_debut, (unsigned long long)i.t_lecture1, (unsigned long long)i.t_lecture_n, i.lectures,
                   (unsigned long long)i.t_video, (unsigned long long)i.t_fin, i.boutons,
                   (unsigned long long)i.t_lecture_appui);
    std::fclose(f);
  }
  {
    std::lock_guard l(g_present_mutex);
    if (FILE* f = std::fopen((g_dossier + "/presentations.csv").c_str(), "w")) {
      std::fprintf(f, "id,boucle,t_avant,t_apres,t_affiche,mode\n");
      for (const Present& p : g_presents)
        std::fprintf(f, "%llu,%llu,%llu,%llu,%llu,%s\n", (unsigned long long)p.id, (unsigned long long)p.boucle,
                     (unsigned long long)p.t_avant, (unsigned long long)p.t_apres, (unsigned long long)p.t_affiche, p.mode);
      std::fclose(f);
    }
  }
  std::lock_guard l(g_appui_mutex);
  if (FILE* f = std::fopen((g_dossier + "/appuis.csv").c_str(), "w")) {
    std::fprintf(f, "t_appui,t_relache\n");
    for (const Appui& a : g_appuis) std::fprintf(f, "%llu,%llu\n", (unsigned long long)a.t_appui, (unsigned long long)a.t_relache);
    std::fclose(f);
  }
}

void debut_boucle(uint64_t) {
  ++g_boucle;
  g_t_sondage = maintenant();
}

void debut_image(uint16_t boutons) {
  Image i;
  i.boucle = g_boucle;
  i.t_sondage = g_t_sondage;
  i.boutons = boutons;
  i.t_debut = maintenant();
  g_images.push_back(i);
}

void fin_image() {
  if (!g_images.empty()) g_images.back().t_fin = maintenant();
}

void lecture_entree(uint16_t boutons) {
  if (!g_actif || g_images.empty() || g_images.back().t_fin) return;
  Image& i = g_images.back();
  const uint64_t t = maintenant();
  if (!i.lectures++) i.t_lecture1 = t;
  i.t_lecture_n = t;
  if (boutons && !i.t_lecture_appui) i.t_lecture_appui = t;
}

void image_rendue() {
  if (!g_actif || g_images.empty() || g_images.back().t_fin) return;
  g_images.back().t_video = maintenant();
}

void present_soumis(uint64_t id, uint64_t t_avant, uint64_t t_apres, const char* mode) {
  std::lock_guard l(g_present_mutex);
  Present p;
  p.id = id;
  p.boucle = g_boucle;
  p.t_avant = t_avant;
  p.t_apres = t_apres;
  p.mode = mode;
  g_presents.push_back(p);
}

void present_affiche(uint64_t id, uint64_t t) {
  std::lock_guard l(g_present_mutex);
  for (auto it = g_presents.rbegin(); it != g_presents.rend(); ++it)
    if (it->id == id) {
      it->t_affiche = t;
      break;
    }
}

}  // namespace kronos::latence
