// Échantillonneur minimal (sans privilèges) : SIGPROF toutes les 1 ms de CPU du processus,
// on note le compteur ordinal du fil interrompu ; à la sortie, fichier + décalage par
// /proc/self/maps (rapport.py symbolise). dlclose est neutralisé pour garder le cœur projeté.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/syscall.h>
#define MAXS 2000000
static void* pcs[MAXS]; static int tids[MAXS]; static volatile int n;
static int main_tid;
static void on_prof(int sig, siginfo_t* si, void* ctx) {
  (void)sig; (void)si;
  ucontext_t* uc = (ucontext_t*)ctx;
  int i = __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED);
  if (i < MAXS) { pcs[i] = (void*)uc->uc_mcontext.gregs[REG_RIP]; tids[i] = (int)syscall(SYS_gettid); }
}
static void dump(void) {
  int total = n < MAXS ? n : MAXS;
  if (total == 0) return;
  const char* out = getenv("PROF_OUT");
  FILE* f = fopen(out ? out : "/tmp/prof.raw", "w");
  /* table des projections : adresse -> fichier et décalage (dladdr ne voit pas tout) */
  FILE* m = fopen("/proc/self/maps", "r");
  static unsigned long lo[8192], hi[8192], off[8192]; static char path[8192][256]; int nm = 0;
  char line[1024];
  while (m && fgets(line, sizeof line, m) && nm < 8192) {
    unsigned long a, b, o; char perms[8], p2[512] = "";
    if (sscanf(line, "%lx-%lx %7s %lx %*s %*s %511s", &a, &b, perms, &o, p2) >= 4 && perms[2] == 'x') {
      lo[nm] = a; hi[nm] = b; off[nm] = o; snprintf(path[nm], 256, "%s", p2[0] ? p2 : "?"); nm++;
    }
  }
  if (m) fclose(m);
  for (int i = 0; i < total; ++i) {
    unsigned long pc = (unsigned long)pcs[i]; int k;
    for (k = 0; k < nm; ++k) if (pc >= lo[k] && pc < hi[k]) break;
    if (k < nm) fprintf(f, "%d %s %lx\n", tids[i] == main_tid, path[k], pc - lo[k] + off[k]);
    else fprintf(f, "%d ? 0\n", tids[i] == main_tid);
  }
  fclose(f);
}
__attribute__((constructor)) static void start(void) {

  main_tid = (int)syscall(SYS_gettid);
  struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigaction(SIGPROF, &sa, NULL);
  /* minuteur POSIX sur le temps CPU du processus (setitimer semble remis à zéro ailleurs) */
  timer_t t; struct sigevent sev; memset(&sev, 0, sizeof sev);
  sev.sigev_notify = SIGEV_SIGNAL; sev.sigev_signo = SIGPROF;
  if (timer_create(CLOCK_PROCESS_CPUTIME_ID, &sev, &t) == 0) {
    struct itimerspec its = {{0, 1000000}, {0, 1000000}}; timer_settime(t, 0, &its, NULL);
  }
  atexit(dump);
}
/* le cœur doit rester projeté jusqu'à la fin pour résoudre ses adresses */
int dlclose(void* h) { (void)h; return 0; }
