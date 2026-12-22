/* Voir vfs_fopen.h. Le FILE* rendu s'emploie comme celui de fopen (fread, fseek, setvbuf, fclose...). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* fopencookie */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <compat/fopen_utf8.h>
#include "libretro.h"
#include "vfs_fopen.h"

static const struct retro_vfs_interface *vfs = NULL;

void mimas_vfs_interface(const struct retro_vfs_interface *iface) { vfs = iface; }

#if defined(__linux__)   /* Linux et Android ; ailleurs, le frontal ne donne que de vrais chemins */

static ssize_t vfs_lit(void *c, char *tampon, size_t n)
{
   /* Une lecture courte est permise : stdio redemande la suite. */
   int64_t r = vfs->read((struct retro_vfs_file_handle *)c, tampon, n);
   return r < 0 ? -1 : (ssize_t)r;
}

static ssize_t vfs_ecrit(void *c, const char *tampon, size_t n)
{
   int64_t r = vfs->write((struct retro_vfs_file_handle *)c, tampon, n);
   return r < 0 ? 0 : (ssize_t)r;   /* fopencookie : 0 signale l'erreur */
}

/* RetroArch rend 0 et non la nouvelle position : on la relit avec tell. */
static int64_t vfs_va(void *c, int64_t pos, int origine)
{
   struct retro_vfs_file_handle *h = (struct retro_vfs_file_handle *)c;
   int o = origine == SEEK_SET ? RETRO_VFS_SEEK_POSITION_START
         : origine == SEEK_CUR ? RETRO_VFS_SEEK_POSITION_CURRENT : RETRO_VFS_SEEK_POSITION_END;
   if (vfs->seek(h, pos, o) < 0) return -1;
   return vfs->tell(h);
}

static int vfs_ferme(void *c) { return vfs->close((struct retro_vfs_file_handle *)c); }

#ifdef __ANDROID__
static int bsd_lit(void *c, char *t, int n) { return (int)vfs_lit(c, t, (size_t)n); }
static int bsd_ecrit(void *c, const char *t, int n) { return n > 0 && vfs_ecrit(c, t, (size_t)n) == 0 ? -1 : n; }
static fpos64_t bsd_va(void *c, fpos64_t pos, int origine) { return (fpos64_t)vfs_va(c, (int64_t)pos, origine); }
#else
static int gnu_va(void *c, off64_t *pos, int origine)
{
   int64_t r = vfs_va(c, (int64_t)*pos, origine);
   if (r < 0) return -1;
   *pos = r;
   return 0;
}
#endif

static FILE *vfs_ouvre(const char *chemin, const char *mode)
{
   struct retro_vfs_file_handle *h;
   FILE *f;
   unsigned acces;
   /* Seulement les chemins à schéma : un fichier absent reste absent, sans second essai. */
   if (!vfs || !strstr(chemin, "://")) return NULL;
   if (mode[0] == 'r') acces = strchr(mode, '+') ? RETRO_VFS_FILE_ACCESS_READ_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING
                                                 : RETRO_VFS_FILE_ACCESS_READ;
   else if (mode[0] == 'w') acces = strchr(mode, '+') ? RETRO_VFS_FILE_ACCESS_READ_WRITE : RETRO_VFS_FILE_ACCESS_WRITE;
   else return NULL;
   h = vfs->open(chemin, acces, RETRO_VFS_FILE_ACCESS_HINT_NONE);
   if (!h) return NULL;
#ifdef __ANDROID__
   f = funopen64(h, bsd_lit, acces == RETRO_VFS_FILE_ACCESS_READ ? NULL : bsd_ecrit, bsd_va, vfs_ferme);
#else
   {
      cookie_io_functions_t io = { vfs_lit, vfs_ecrit, gnu_va, vfs_ferme };
      f = fopencookie(h, mode, io);
   }
#endif
   if (!f) vfs->close(h);
   return f;
}

#else
static FILE *vfs_ouvre(const char *chemin, const char *mode) { (void)chemin; (void)mode; return NULL; }
#endif

FILE *mimas_fopen(const char *chemin, const char *mode)
{
   FILE *f = (FILE *)fopen_utf8(chemin, mode);
   return f ? f : vfs_ouvre(chemin, mode);
}
