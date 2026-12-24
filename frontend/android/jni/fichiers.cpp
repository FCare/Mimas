#include "fichiers.h"

#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <vector>

namespace mimas {
namespace {

constexpr char kRacine[] = "saf://jeu";
struct Fichier { std::string nom; int fd; int64_t taille; };
std::vector<Fichier> g_fichiers;   // rempli avant le démarrage du cœur, puis lu seulement

// Un fichier peut être ouvert plusieurs fois : chaque ouverture a sa position et lit par pread.
struct Ouvert { std::string nom; int fd; int64_t pos; bool a_fermer; };

const Fichier* trouver(const char* chemin) {
  const size_t n = sizeof(kRacine) - 1;
  if (std::strncmp(chemin, kRacine, n) != 0 || chemin[n] != '/') return nullptr;
  const char* nom = chemin + n + 1;
  for (const Fichier& f : g_fichiers) if (f.nom == nom) return &f;
  // un .cue écrit sous Windows ne respecte pas toujours la casse du nom de ses .bin
  for (const Fichier& f : g_fichiers) if (!strcasecmp(f.nom.c_str(), nom)) return &f;
  return nullptr;
}

Ouvert* o(retro_vfs_file_handle* h) { return reinterpret_cast<Ouvert*>(h); }
const char* v_path(retro_vfs_file_handle* h) { return o(h)->nom.c_str(); }
retro_vfs_file_handle* v_open(const char* p, unsigned mode, unsigned) {
  Ouvert* r = nullptr;
  if (!std::strncmp(p, kRacine, sizeof(kRacine) - 1)) {
    const Fichier* f = mode == RETRO_VFS_FILE_ACCESS_READ ? trouver(p) : nullptr;   // les disques ne s'écrivent pas
    if (f) r = new Ouvert{f->nom, f->fd, 0, false};
  } else {   // BIOS, sauvegardes : dossier privé de l'application
    int o = mode & RETRO_VFS_FILE_ACCESS_WRITE ? (mode & RETRO_VFS_FILE_ACCESS_READ ? O_RDWR : O_WRONLY) | O_CREAT : O_RDONLY;
    if ((mode & RETRO_VFS_FILE_ACCESS_WRITE) && !(mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING)) o |= O_TRUNC;
    const int fd = open(p, o | O_CLOEXEC, 0600);
    if (fd >= 0) r = new Ouvert{p, fd, 0, true};
  }
  return reinterpret_cast<retro_vfs_file_handle*>(r);
}
int v_close(retro_vfs_file_handle* h) { if (o(h)->a_fermer) close(o(h)->fd); delete o(h); return 0; }
int64_t v_size(retro_vfs_file_handle* h) { struct stat64 st; return fstat64(o(h)->fd, &st) == 0 ? st.st_size : -1; }
int64_t v_tell(retro_vfs_file_handle* h) { return o(h)->pos; }
int64_t v_seek(retro_vfs_file_handle* h, int64_t d, int origine) {
  const int64_t base = origine == RETRO_VFS_SEEK_POSITION_START ? 0 : origine == RETRO_VFS_SEEK_POSITION_CURRENT ? o(h)->pos : v_size(h);
  if (base + d < 0) return -1;
  return o(h)->pos = base + d;
}
int64_t v_read(retro_vfs_file_handle* h, void* t, uint64_t n) {
  ssize_t r;
  do r = pread64(o(h)->fd, t, n, o(h)->pos); while (r < 0 && errno == EINTR);
  if (r > 0) o(h)->pos += r;
  return r;
}
int64_t v_write(retro_vfs_file_handle* h, const void* t, uint64_t n) {
  ssize_t r;
  do r = pwrite64(o(h)->fd, t, n, o(h)->pos); while (r < 0 && errno == EINTR);
  if (r > 0) o(h)->pos += r;
  return r;
}
int v_flush(retro_vfs_file_handle*) { return 0; }

// stat et mkdir servent aussi aux vrais chemins (BIOS, sauvegardes : dossier privé de l'application).
int v_stat(const char* p, int32_t* taille) {
  if (!std::strcmp(p, kRacine)) return RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_DIRECTORY;
  if (const Fichier* f = trouver(p)) {
    if (taille) *taille = static_cast<int32_t>(std::min<int64_t>(f->taille, INT32_MAX));
    return RETRO_VFS_STAT_IS_VALID;
  }
  struct stat st;
  if (stat(p, &st) != 0) return 0;
  if (taille) *taille = static_cast<int32_t>(std::min<int64_t>(st.st_size, INT32_MAX));
  return RETRO_VFS_STAT_IS_VALID | (S_ISDIR(st.st_mode) ? RETRO_VFS_STAT_IS_DIRECTORY : 0);
}
int v_mkdir(const char* p) { return mkdir(p, 0700) == 0 ? 0 : errno == EEXIST ? -2 : -1; }

}  // namespace

void fichiers_ajouter(const std::string& nom, int fd) {
  g_fichiers.push_back({nom, fd, lseek64(fd, 0, SEEK_END)});
}

retro_vfs_interface* fichiers_vfs() {
  static retro_vfs_interface v = [] {
    retro_vfs_interface i{};
    i.get_path = v_path; i.open = v_open; i.close = v_close; i.size = v_size; i.tell = v_tell; i.seek = v_seek;
    i.read = v_read; i.write = v_write; i.flush = v_flush; i.stat = v_stat; i.mkdir = v_mkdir;
    return i;
  }();
  return &v;
}

}  // namespace mimas
