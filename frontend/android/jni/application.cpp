// Fil d'émulation de l'application Android et ses entrées JNI (org.mimas.saturn.Natif).
//
// Le jeu tourne dans son propre processus (« :jeu ») : un plantage du cœur ou du pilote graphique ramène à
// l'écran d'accueil, qui montre le rapport. Tout ce que le cœur écrit (stderr) va dans mimas_sortie.txt ; les
// étapes du démarrage et le signal fatal, dans mimas_journal.txt (journal_plantage.c).
#include <android/native_window_jni.h>
#include <fcntl.h>
#include <jni.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "affichage.h"
#include "fichiers.h"
#include "host/libretro_host.h"
#include "rythme.h"
#include "son.h"

using namespace mimas;
using Horloge = std::chrono::steady_clock;

namespace {

enum Mode { kNormal = 0, kVulkanPrudent = 1, kToutPrudent = 2 };
enum Commande { kRien = 0, kSauver = 1, kCharger = 2, kRedemarrer = 3 };

struct Jeu {
  std::string dossier, chemin, nom;
  int mode = 0;
  Affichage affichage;
  Son son;
  std::thread fil;
  std::mutex m;
  std::condition_variable cv;
  bool pause = false, arret = false, fini = false, redessiner = false;
  int commande = kRien;
  std::string message;                     // à montrer une fois
  std::string erreur;                      // le jeu ne peut pas tourner
  std::atomic<uint16_t> boutons{0};
  std::atomic<int> images{0};              // images du jeu affichées
  std::atomic<float> vitesse{0}, cadence{0};
  std::atomic<float> duree{0}, calcul{0};   // ms par image : en tout (sans l'attente du rythme), dont processeur du fil d'émulation
};
Jeu* g = nullptr;
// Options.java : posées avant demarrer() ou pendant le jeu, prises par le fil d'émulation.
std::mutex g_options_m;
std::map<std::string, std::string> g_options_neuves, g_options;

int64_t processeur_ns() {   // temps processeur du fil courant
  timespec t{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}

void rediriger_sortie(const std::string& chemin) {
  const int fd = open(chemin.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
  if (fd < 0) return;
  dup2(fd, 1);
  dup2(fd, 2);
  close(fd);
  setvbuf(stdout, nullptr, _IOLBF, 0);
}

void dire(const std::string& t) { std::lock_guard l(g->m); g->message = t; }

std::string chemin_etat() { return g->dossier + "/etats/" + g->nom + ".etat"; }

void sauver_etat(LibretroHost& h) {
  const std::vector<uint8_t> d = h.save_state();
  const std::string c = chemin_etat(), t = c + ".tmp";
  FILE* f = d.empty() ? nullptr : std::fopen(t.c_str(), "wb");
  bool ok = f && std::fwrite(d.data(), 1, d.size(), f) == d.size();
  if (f) ok = std::fclose(f) == 0 && ok;
  ok = ok && std::rename(t.c_str(), c.c_str()) == 0;
  dire(ok ? "Partie sauvegardée" : "Sauvegarde impossible");
}

void charger_etat(LibretroHost& h) {
  FILE* f = std::fopen(chemin_etat().c_str(), "rb");
  if (!f) return dire("Aucune sauvegarde rapide pour ce jeu");
  std::vector<uint8_t> d;
  struct stat st{};
  if (fstat(fileno(f), &st) == 0) d.resize(size_t(st.st_size));
  const bool lu = std::fread(d.data(), 1, d.size(), f) == d.size();
  std::fclose(f);
  dire(lu && h.load_state(d) ? "Partie chargée" : "Cette sauvegarde ne peut pas être chargée");
}

// Options reçues depuis le dernier appel : cadrage pour l'application, le reste pour le cœur.
void appliquer_options(LibretroHost& h) {
  std::lock_guard l(g_options_m);
  for (const auto& [cle, valeur] : g_options_neuves) {
    std::string& v = g_options[cle];
    if (v == valeur) continue;
    v = valeur;
    if (cle.rfind("mimas_", 0) == 0) h.set_option(cle, valeur);
  }
  g_options_neuves.clear();
  g->affichage.cadrer(g_options["cadre"] == "etire"    ? Affichage::Cadre::kEtire
                      : g_options["cadre"] == "entier" ? Affichage::Cadre::kEntier
                                                       : Affichage::Cadre::kQuatreTiers,
                      g_options["lissage"] != "0");
}

// Rend un texte vide si le jeu s'est arrêté normalement.
std::string jouer() {
  std::string e;
  {
    LibretroHost h;
    h.set_vfs(fichiers_vfs());
    h.set_directories(g->dossier + "/system", g->dossier + "/saves");   // lus dès retro_init
    std::fprintf(stderr, "[app] chargement du cœur\n");
    appliquer_options(h);
    if (!h.load_core("libmimas_libretro.so", &e)) return "Cœur Mimas illisible : " + e;
    std::fprintf(stderr, "[app] cœur %s, réglages %d\n", h.core_name().c_str(), g->mode);
    if (!g->affichage.init(g->mode >= kVulkanPrudent, &e)) return e;
    g->cv.notify_all();
    h.set_vulkan(g->affichage.setup());
    h.set_audio_sink([](const int16_t* s, size_t n) { g->son.ecrire(s, n); });
    h.set_input_poll([&h] { h.set_buttons(0, g->boutons.load(std::memory_order_relaxed)); });
    std::fprintf(stderr, "[app] chargement du jeu %s\n", g->chemin.c_str());
    if (!h.load_game(g->chemin, &e)) return h.last_message().empty() ? e : h.last_message();
    std::fprintf(stderr, "[app] jeu chargé\n");
    const int frequence = int(h.av_info().timing.sample_rate + 0.5);
    g->son.ouvrir(frequence);

    auto prochaine = Horloge::now(), mesure = prochaine;
    int depuis = 0, total = 0;
    double longue = 0;                       // image la plus longue depuis la dernière mesure, en ms
    double somme = 0;                        // ms passées dans les images depuis la dernière mesure
    int64_t processeur = processeur_ns();
    Rythme rythme;
    bool en_pause = false;
    for (;;) {
      int commande;
      {
        std::unique_lock l(g->m);
        if (g->pause && !g->arret && !g->commande) {
          if (!en_pause) { g->son.pause(true); en_pause = true; }
          g->cv.wait(l, [] { return !g->pause || g->arret || g->commande || g->redessiner; });
          if (g->redessiner) {   // fenêtre revenue pendant la pause : y remettre la dernière image
            g->redessiner = false;
            l.unlock();
            appliquer_options(h);
            if (h.frame_valid()) g->affichage.presenter(h.vk_image(), h.frame_width(), h.frame_height());
            continue;
          }
        }
        if (g->arret) break;
        commande = g->commande;
        g->commande = kRien;
        if (en_pause && !g->pause) {
          g->son.pause(false);
          en_pause = false;
          prochaine = mesure = Horloge::now();
          depuis = 0;
          somme = 0;
          processeur = processeur_ns();
        }
      }
      appliquer_options(h);
      if (commande == kSauver) sauver_etat(h);
      if (commande == kCharger) charger_etat(h);
      if (commande == kRedemarrer) h.reset();
      if (en_pause) continue;

      const auto debut = Horloge::now();
      h.run_frame();
      if (h.frame_valid()) {
        g->affichage.presenter(h.vk_image(), h.frame_width(), h.frame_height());
        ++g->images;
      }
      const double ms_image = std::chrono::duration<double, std::milli>(Horloge::now() - debut).count();
      longue = std::max(longue, ms_image);
      somme += ms_image;
      if (h.shutdown_requested()) return "Le cœur a demandé l'arrêt";
      if (g->son.a_rouvrir()) g->son.ouvrir(frequence);
      ++total;
      ++depuis;
      // 300 images : même seuil que journal_plantage.c ; l'accueil sait que le démarrage a réussi.
      if (total == 300) {
        const int fd = open((g->dossier + "/demarre").c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) close(fd);
      }
      if (total % 600 == 0) {                // un cœur bavard ne remplit pas le téléphone
        struct stat st;
        if (fstat(2, &st) == 0 && st.st_size > 2000000) { ftruncate(2, 0); std::fprintf(stderr, "[app] journal vidé\n"); }
      }

      // Rythme : l'horloge, corrigée d'au plus 1 % pour garder la réserve de son (son.h). Après une image
      // très longue, les suivantes s'enchaînent deux fois plus vite pour la refaire avant qu'elle se vide.
      const double fps = h.av_info().timing.fps > 1 ? h.av_info().timing.fps : 60;
      rythme.image(int64_t(1e9 / fps), int64_t(ms_image * 1e6));
      double periode = 1.0 / fps, a = g->son.avance() * 0.2;
      periode *= a < -0.004 ? 0.5 : 1.0 + (a > 0.01 ? 0.01 : a);   // -0,004 : 20 ms sous le niveau visé
      prochaine += std::chrono::nanoseconds(int64_t(periode * 1e9));
      const auto t = Horloge::now();
      if (prochaine > t) std::this_thread::sleep_until(prochaine);
      else if (t - prochaine > std::chrono::milliseconds(50)) prochaine = t;   // en retard : ne pas rattraper
      const double ecoule = std::chrono::duration<double>(Horloge::now() - mesure).count();
      if (ecoule >= 1) {
        g->vitesse = float(depuis / ecoule);
        g->cadence = float(fps);
        const int64_t p = processeur_ns();
        const double calcul = double(p - processeur) / 1e6 / depuis;
        g->duree = float(somme / depuis);
        g->calcul = float(calcul);
        int ms = 0;
        const int trous = g->son.trous(&ms);
        // Trou dû à une image longue : relever la réserve. Si la vitesse ne suit pas, elle n'y peut rien.
        if (trous && depuis / ecoule > fps * 0.92) g->son.relever();
        if (total < 6000 || total % 3600 < 70 || trous)
          std::fprintf(stderr, "[app] %d images, %.1f par seconde sur %.1f, %.1f ms par image dont %.1f de processeur, la plus longue %.0f ms, son : %d trous (%d ms), réserve %d ms\n",
                       total, depuis / ecoule, fps, somme / depuis, calcul, longue, trous, ms, g->son.reserve_ms());
        longue = somme = 0;
        processeur = p;
        depuis = 0;
        mesure = Horloge::now();
      }
    }
    g->son.fermer();
    std::fprintf(stderr, "[app] fermeture du jeu\n");
    h.unload_game();
  }
  return "";
}

void fil_emulation() {
  prctl(PR_SET_NAME, "mimas-emu");
  setpriority(PRIO_PROCESS, 0, -8);
  std::string e = jouer();
  g->son.fermer();
  if (!e.empty()) std::fprintf(stderr, "[app] arrêt : %s\n", e.c_str());
  std::lock_guard l(g->m);
  g->erreur = e;
  g->fini = true;
  g->cv.notify_all();
}

void demander_dessin() {
  { std::lock_guard l(g->m); g->redessiner = true; }
  g->cv.notify_all();
}

std::string texte(JNIEnv* env, jstring s) {
  const char* c = env->GetStringUTFChars(s, nullptr);
  std::string r = c;
  env->ReleaseStringUTFChars(s, c);
  return r;
}

}  // namespace

#define NATIF(type, nom) extern "C" JNIEXPORT type JNICALL Java_org_mimas_saturn_Natif_##nom

NATIF(void, demarrer)(JNIEnv* env, jclass, jstring dossier, jstring principal, jobjectArray noms, jintArray fds, jint mode) {
  if (g) return;
  g = new Jeu;
  g->dossier = texte(env, dossier);
  rediriger_sortie(g->dossier + "/mimas_sortie.txt");
  g->nom = texte(env, principal);
  g->chemin = "saf://jeu/" + g->nom;
  g->mode = mode;
  const jsize n = env->GetArrayLength(noms);
  jint* d = env->GetIntArrayElements(fds, nullptr);
  for (jsize i = 0; i < n; ++i) {
    auto s = static_cast<jstring>(env->GetObjectArrayElement(noms, i));
    fichiers_ajouter(texte(env, s), d[i]);
    env->DeleteLocalRef(s);
  }
  env->ReleaseIntArrayElements(fds, d, JNI_ABORT);
  for (const char* s : {"/system", "/saves", "/etats"}) mkdir((g->dossier + s).c_str(), 0700);
  // Lues par le cœur à son chargement.
  setenv("MIMAS_JOURNAL", (g->dossier + "/mimas_journal.txt").c_str(), 1);
  if (mode >= kVulkanPrudent) {
    setenv("MIMAS_VDP1_FIL", "0", 1);
    setenv("MIMAS_VDP2_SYNC", "1", 1);
    setenv("MIMAS_VK_CACHE", "0", 1);
  }
  if (mode >= kToutPrudent) setenv("MIMAS_SH2", "interp", 1);
  g->fil = std::thread(fil_emulation);
}

NATIF(void, fenetre)(JNIEnv* env, jclass, jobject surface) {
  if (!g) return;
  g->affichage.fenetre(surface ? ANativeWindow_fromSurface(env, surface) : nullptr);
  if (surface) demander_dessin();
}

NATIF(void, option)(JNIEnv* env, jclass, jstring cle, jstring valeur) {
  { std::lock_guard l(g_options_m); g_options_neuves[texte(env, cle)] = texte(env, valeur); }
  if (g) demander_dessin();
}

NATIF(void, tailleChangee)(JNIEnv*, jclass) {
  if (!g) return;
  g->affichage.taille_changee();
  demander_dessin();
}
NATIF(void, boutons)(JNIEnv*, jclass, jint masque) { if (g) g->boutons.store(uint16_t(masque), std::memory_order_relaxed); }

NATIF(void, pause)(JNIEnv*, jclass, jboolean oui) {
  if (!g) return;
  { std::lock_guard l(g->m); g->pause = oui; }
  g->cv.notify_all();
}

NATIF(void, commande)(JNIEnv*, jclass, jint c) {
  if (!g) return;
  { std::lock_guard l(g->m); g->commande = c; }
  g->cv.notify_all();
}

// Vrai si le jeu s'est fermé proprement (sauvegardes écrites) avant le délai.
NATIF(jboolean, arreter)(JNIEnv*, jclass, jint delai_ms) {
  if (!g) return JNI_TRUE;
  std::unique_lock l(g->m);
  g->arret = true;
  g->cv.notify_all();
  return g->cv.wait_for(l, std::chrono::milliseconds(delai_ms), [] { return g->fini; });
}

// Raison de l'arrêt si le jeu ne peut pas tourner, sinon null.
NATIF(jstring, erreur)(JNIEnv* env, jclass) {
  if (!g) return nullptr;
  std::lock_guard l(g->m);
  return g->fini && !g->arret ? env->NewStringUTF(g->erreur.empty() ? "Arrêt inattendu" : g->erreur.c_str()) : nullptr;
}

NATIF(jstring, message)(JNIEnv* env, jclass) {
  if (!g) return nullptr;
  std::lock_guard l(g->m);
  if (g->message.empty()) return nullptr;
  jstring s = env->NewStringUTF(g->message.c_str());
  g->message.clear();
  return s;
}

NATIF(jint, images)(JNIEnv*, jclass) { return g ? g->images.load() : 0; }
NATIF(jfloat, vitesse)(JNIEnv*, jclass) { return g ? g->vitesse.load() : 0; }
NATIF(jfloat, cadence)(JNIEnv*, jclass) { return g ? g->cadence.load() : 0; }
NATIF(jfloat, duree)(JNIEnv*, jclass) { return g ? g->duree.load() : 0; }
NATIF(jfloat, calcul)(JNIEnv*, jclass) { return g ? g->calcul.load() : 0; }
