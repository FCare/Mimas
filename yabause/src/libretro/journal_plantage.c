/* Voir journal_plantage.h. Actif sur Android ; ailleurs seulement avec MIMAS_JOURNAL=<fichier> (essais). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "journal_plantage.h"

#if defined(__linux__)

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <unwind.h>
#include "vfs_fopen.h"

#define IMAGES_DEMARRAGE 300

static char chemin[1024];
static int fd = -1;
static unsigned long images;
static const int signaux[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
#define NSIG_J ((int)(sizeof(signaux) / sizeof(signaux[0])))
static struct sigaction anciens[NSIG_J];
static int poses;

/* Dossier du cœur : toujours à nous, même sans accès aux fichiers du téléphone. */
static int trouver_chemin(void)
{
   const char *e = getenv("MIMAS_JOURNAL");
   if (chemin[0]) return 1;
   if (e && *e) snprintf(chemin, sizeof(chemin), "%s", e);
#ifdef __ANDROID__
   else
   {
      Dl_info info;
      const char *fin;
      if (!dladdr((void *)journal_ouvrir, &info) || !info.dli_fname || !(fin = strrchr(info.dli_fname, '/'))) return 0;
      snprintf(chemin, sizeof(chemin), "%.*s/mimas_journal.txt", (int)(fin - info.dli_fname), info.dli_fname);
   }
#endif
   return chemin[0] != 0;
}

static void ecrire(const char *s, int n)
{
   while (n > 0)
   {
      ssize_t k = write(fd, s, (size_t)n);
      if (k <= 0) return;
      s += k; n -= (int)k;
   }
}

void journal_etape(const char *fmt, ...)
{
   char t[512];
   struct timespec ts;
   va_list ap;
   int n;
   if (fd < 0) return;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   n = snprintf(t, sizeof(t), "%ld.%03ld ", (long)ts.tv_sec, ts.tv_nsec / 1000000);
   va_start(ap, fmt);
   n += vsnprintf(t + n, sizeof(t) - (size_t)n - 1, fmt, ap);
   va_end(ap);
   if (n > (int)sizeof(t) - 2) n = (int)sizeof(t) - 2;
   t[n++] = '\n';
   ecrire(t, n);
}

/* « bibliothèque+0xdécalage (fonction) » */
static int nommer(char *t, size_t taille, uintptr_t pc)
{
   Dl_info i;
   if (pc && dladdr((void *)pc, &i) && i.dli_fname)
   {
      const char *b = strrchr(i.dli_fname, '/');
      return snprintf(t, taille, "%s+0x%lx%s%s", b ? b + 1 : i.dli_fname, (unsigned long)(pc - (uintptr_t)i.dli_fbase),
                      i.dli_sname ? " " : "", i.dli_sname ? i.dli_sname : "");
   }
   return snprintf(t, taille, "0x%lx (unknown code)", (unsigned long)pc);
}

typedef struct { int n; } Pile;
static _Unwind_Reason_Code cadre(struct _Unwind_Context *c, void *a)
{
   Pile *p = (Pile *)a;
   uintptr_t pc = _Unwind_GetIP(c);
   char t[400];
   int n = snprintf(t, sizeof(t), "  #%02d ", p->n);
   n += nommer(t + n, sizeof(t) - (size_t)n - 1, pc);
   if (n > (int)sizeof(t) - 2) n = (int)sizeof(t) - 2;
   t[n++] = '\n';
   ecrire(t, n);
   return ++p->n >= 40 ? _URC_END_OF_STACK : _URC_NO_REASON;
}

static void plantage(int sig, siginfo_t *si, void *uc)
{
   static volatile int deja;
   int i;
   if (!__atomic_exchange_n(&deja, 1, __ATOMIC_SEQ_CST) && fd >= 0)
   {
      char fil[20] = "", ou[300], t[500];
      uintptr_t pc = 0, lr = 0;
      const char *nom = sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL" :
                        sig == SIGFPE ? "SIGFPE" : sig == SIGABRT ? "SIGABRT" : "SIGTRAP";
      Pile p = { 0 };
      int n;
#if defined(__aarch64__)
      pc = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.pc;
      lr = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.regs[30];
#elif defined(__x86_64__)
      pc = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.gregs[REG_RIP];
#endif
      prctl(PR_GET_NAME, fil);
      nommer(ou, sizeof(ou), pc);
      n = snprintf(t, sizeof(t), "CRASH %s in %s\n", nom, ou);
      ecrire(t, n < (int)sizeof(t) ? n : (int)sizeof(t) - 1);
      nommer(ou, sizeof(ou), lr);
      n = snprintf(t, sizeof(t), "thread %s, code %d, address %p, lr %s, frame %lu\n", fil, si->si_code, si->si_addr, ou, images);
      ecrire(t, n < (int)sizeof(t) ? n : (int)sizeof(t) - 1);
      fsync(fd);                       /* la pile peut elle-même mal tourner : l'essentiel est déjà écrit */
      _Unwind_Backtrace(cadre, &p);
      fsync(fd);
   }
   /* le gestionnaire du système (rapport Android) prend la suite : l'instruction fautive est rejouée */
   for (i = 0; i < NSIG_J; i++)
      if (signaux[i] == sig) sigaction(sig, &anciens[i], NULL);
   if (si->si_code <= 0) raise(sig);
}

static void poser(void)
{
   struct sigaction sa;
   int i;
   if (poses) return;
   memset(&sa, 0, sizeof(sa));
   sa.sa_sigaction = plantage;
   sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
   sigemptyset(&sa.sa_mask);
   for (i = 0; i < NSIG_J; i++) sigaction(signaux[i], &sa, &anciens[i]);
   poses = 1;
}

/* Le cœur va être déchargé : le gestionnaire ne doit pas lui survivre. */
static void retirer(void)
{
   int i;
   if (!poses) return;
   for (i = 0; i < NSIG_J; i++)
   {
      struct sigaction cur;
      if (sigaction(signaux[i], NULL, &cur) == 0 && cur.sa_sigaction == plantage) sigaction(signaux[i], &anciens[i], NULL);
   }
   poses = 0;
}

void journal_ouvrir(void)
{
   if (!trouver_chemin()) return;
   if (fd >= 0) close(fd);
   fd = open(chemin, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
   images = 0;
   if (fd >= 0) poser();
}

void journal_image(void)
{
   if (fd < 0) return;
   images++;
   if (images <= 3 || images == 60) journal_etape("frame %lu", images);
   if (images == IMAGES_DEMARRAGE) journal_etape("STARTED");
}

void journal_fermer(void)
{
   if (fd >= 0) { close(fd); fd = -1; unlink(chemin); }
   retirer();
}

int journal_precedent(char *resume, size_t taille, const char *copie)
{
   static char texte[65536];
   char ligne[512], etape[512] = "", crash[512] = "";
   size_t n;
   int demarre = 0;
   char *p;
   FILE *f;
   if (fd >= 0 || !trouver_chemin() || !(f = fopen(chemin, "rb"))) return 0;
   n = fread(texte, 1, sizeof(texte) - 1, f);
   fclose(f);
   unlink(chemin);
   texte[n] = 0;
   if (n == 0) return 0;
   for (p = texte; *p; )
   {
      size_t l = strcspn(p, "\n");
      snprintf(ligne, sizeof(ligne), "%.*s", (int)l, p);
      if (!crash[0])
      {
         const char *corps = strchr(ligne, ' ');
         if (!strncmp(ligne, "CRASH ", 6)) snprintf(crash, sizeof(crash), "%s", ligne + 6);
         else if (corps) { snprintf(etape, sizeof(etape), "%s", corps + 1); if (!strcmp(etape, "STARTED")) demarre = 1; }
      }
      p += l; if (*p) p++;
   }
   if (!crash[0] && demarre) return 0;   /* application fermée en cours de partie : rien d'anormal */
   snprintf(resume, taille, "%s (last step: %s)", crash[0] ? crash : "stopped or frozen during startup", etape);
   if (copie && (f = mimas_fopen(copie, "wb")) != NULL) { fwrite(texte, 1, n, f); fclose(f); }
   return 1;
}

#else

int journal_precedent(char *resume, size_t taille, const char *copie) { (void)resume; (void)taille; (void)copie; return 0; }
void journal_ouvrir(void) {}
void journal_etape(const char *fmt, ...) { (void)fmt; }
void journal_image(void) {}
void journal_fermer(void) {}

#endif
