#include "rythme.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace mimas {
namespace {

// libandroid.so, Android 13 : cherchées à l'exécution, l'application s'installe dès Android 10.
struct Fonctions {
  void* (*gestionnaire)() = nullptr;
  void* (*creer)(void*, const int32_t*, size_t, int64_t) = nullptr;
  int (*viser)(void*, int64_t) = nullptr;
  int (*rapporter)(void*, int64_t) = nullptr;
  void (*fermer)(void*) = nullptr;
  bool ok = false;
};

const Fonctions& fonctions() {
  static const Fonctions f = [] {
    Fonctions r;
    void* l = dlopen("libandroid.so", RTLD_NOW);
    if (!l) return r;
    r.gestionnaire = reinterpret_cast<decltype(r.gestionnaire)>(dlsym(l, "APerformanceHint_getManager"));
    r.creer = reinterpret_cast<decltype(r.creer)>(dlsym(l, "APerformanceHint_createSession"));
    r.viser = reinterpret_cast<decltype(r.viser)>(dlsym(l, "APerformanceHint_updateTargetWorkDuration"));
    r.rapporter = reinterpret_cast<decltype(r.rapporter)>(dlsym(l, "APerformanceHint_reportActualWorkDuration"));
    r.fermer = reinterpret_cast<decltype(r.fermer)>(dlsym(l, "APerformanceHint_closeSession"));
    r.ok = r.gestionnaire && r.creer && r.viser && r.rapporter && r.fermer;
    return r;
  }();
  return f;
}

// Fil d'émulation et fils du cœur (son, VDP1, VDP2) : ils héritent du nom du fil d'émulation.
std::vector<int32_t> fils_du_jeu() {
  std::vector<int32_t> r;
  DIR* d = opendir("/proc/self/task");
  if (!d) return r;
  while (const dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    const std::string c = std::string("/proc/self/task/") + e->d_name + "/comm";
    char nom[32] = "";
    const int fd = open(c.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) continue;
    const ssize_t n = read(fd, nom, sizeof(nom) - 1);
    close(fd);
    if (n > 0 && std::strcmp(nom, "mimas-emu\n") == 0) r.push_back(std::atoi(e->d_name));
  }
  closedir(d);
  return r;
}

}  // namespace

void Rythme::ouvrir(int64_t visee_ns) {
  const std::vector<int32_t> fils = fils_du_jeu();
  if (session_ && fils.size() == fils_) return;
  fermer();
  if (!fonctions().ok || fils.empty()) { absent_ = true; return; }
  void* m = fonctions().gestionnaire();
  if (m) session_ = fonctions().creer(m, fils.data(), fils.size(), visee_ns);
  visee_ = visee_ns;
  fils_ = fils.size();
  std::fprintf(stderr, "[app] demande de puissance : %s, %zu fils, %.1f ms par image\n", session_ ? "acceptée" : "refusée", fils_, visee_ns / 1e6);
  if (!session_) absent_ = true;
}

void Rythme::image(int64_t visee_ns, int64_t reelle_ns) {
  if (absent_ || visee_ns <= 0 || reelle_ns <= 0) return;
  // Les fils du cœur démarrent avec le jeu, pas tous à la première image : liste revue une fois.
  ++images_;
  if (images_ == 60 || images_ == 600) ouvrir(visee_ns);
  if (!session_) return;
  if (visee_ns != visee_) { fonctions().viser(session_, visee_ns); visee_ = visee_ns; }
  fonctions().rapporter(session_, reelle_ns);
}

void Rythme::fermer() {
  if (session_) fonctions().fermer(session_);
  session_ = nullptr;
}

}  // namespace mimas
