/* Ritmo dos quadros no Android.
   1) Performance Hint (Android 13+): a cada quadro o sistema recebe quanto
      tempo de CPU o quadro levou e qual é a meta (um período da tela).  Com
      isso o escalonador sobe o clock antes de um quadro atrasar, em vez de
      reagir tarde (o que faz o frametime oscilar).
   2) Afinidade: a thread do jogo e a thread de comandos da DXVK ficam só nos
      núcleos grandes; nos pequenos um quadro pode levar o dobro.
   Só com ATV_PACING=1 (menu "Ritmo estável"); ATV_NOHINT=1 desliga. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/syscall.h>
#include "diag.h"

typedef void *(*getManager_t)(void);
typedef void *(*createSession_t)(void *, const int32_t *, size_t, int64_t);
typedef int (*report_t)(void *, int64_t);
typedef int (*update_t)(void *, int64_t);
typedef void (*close_t)(void *);

static getManager_t ph_get;
static createSession_t ph_create;
static report_t ph_report;
static update_t ph_update;
static close_t ph_close;
static void *g_sess;
static int g_state;            /* 0 = não iniciado, 1 = esperando, 2 = ativo, -1 = desligado */
static int64_t g_target, g_t0, g_work0;
static int g_scans;

static int64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000ll + t.tv_nsec; }

static int big_mask(cpu_set_t *set) {
    int cap[32], n = 0, mx = 0;
    for (int i = 0; i < 32; i++) {
        char p[96]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *f = fopen(p, "r"); cap[i] = 0;
        if (!f) continue;
        if (fscanf(f, "%d", &cap[i]) != 1) cap[i] = 0;
        fclose(f); n = i + 1;
        if (cap[i] > mx) mx = cap[i];
    }
    CPU_ZERO(set);
    int cnt = 0;
    for (int i = 0; i < n; i++) if (mx && cap[i] * 2 >= mx) { CPU_SET(i, set); cnt++; }
    return cnt;
}

/* threads a acompanhar: a do Present e as da DXVK */
static int collect(int32_t *tids, int max, int32_t self, int32_t *cs) {
    int n = 0; *cs = 0;
    tids[n++] = self;
    DIR *d = opendir("/proc/self/task");
    if (!d) return n;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        int32_t t = atoi(e->d_name);
        if (t <= 0 || t == self) continue;
        char p[64], comm[32] = {0};
        snprintf(p, sizeof p, "/proc/self/task/%d/comm", t);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (!fgets(comm, sizeof comm, f)) comm[0] = 0;
        fclose(f);
        comm[strcspn(comm, "\n")] = 0;
        if (!strncmp(comm, "dxvk-", 5)) {
            tids[n++] = t;
            if (!strcmp(comm, "dxvk-cs")) *cs = t;
        }
    }
    closedir(d);
    return n;
}

static void start(double hz) {
    int32_t self = (int32_t)syscall(SYS_gettid), cs, tids[24];
    int n = collect(tids, 24, self, &cs);
    cpu_set_t set;
    int nb = big_mask(&set);
    if (nb > 0 && nb < CPU_SETSIZE) {
        int ok1 = sched_setaffinity(self, sizeof set, &set) == 0;
        int ok2 = cs ? sched_setaffinity(cs, sizeof set, &set) == 0 : 0;
        diag("ritmo", "núcleos grandes: %d (jogo %s, dxvk-cs %s)", nb, ok1 ? "ok" : "recusado", ok2 ? "ok" : cs ? "recusado" : "não achada");
    }
    if (g_sess && ph_close) { ph_close(g_sess); g_sess = NULL; }
    void *mgr = ph_get ? ph_get() : NULL;
    g_target = (int64_t)(1e9 / (hz > 20 ? hz : 60));
    if (mgr && ph_create) g_sess = ph_create(mgr, tids, (size_t)n, g_target);
    diag("ritmo", "dica de desempenho: %s (%d threads, meta %.2f ms)", g_sess ? "ativa" : "indisponível", n, g_target / 1e6);
}

/* chamado logo antes do Present (fim do trabalho do quadro) */
void perf_frame_end(double hz) {
    if (g_state < 0) return;
    int64_t t = now_ns();
    if (g_state == 0) {
        const char *pc = getenv("ATV_PACING");
        if (getenv("ATV_NOHINT") || !(pc && *pc == '1')) { g_state = -1; return; }
        void *h = dlopen("libandroid.so", RTLD_NOW);
        if (h) {
            ph_get = (getManager_t)dlsym(h, "APerformanceHint_getManager");
            ph_create = (createSession_t)dlsym(h, "APerformanceHint_createSession");
            ph_report = (report_t)dlsym(h, "APerformanceHint_reportActualWorkDuration");
            ph_update = (update_t)dlsym(h, "APerformanceHint_updateTargetWorkDuration");
            ph_close = (close_t)dlsym(h, "APerformanceHint_closeSession");
        }
        g_t0 = t; g_state = 1; return;
    }
    /* espera as threads da DXVK existirem; refaz aos 3 s e aos 30 s */
    if ((g_scans == 0 && t - g_t0 > 3000000000ll) || (g_scans == 1 && t - g_t0 > 30000000000ll)) {
        g_scans++; start(hz); g_state = 2;
    }
    if (g_state == 2 && g_sess && g_work0) {
        int64_t w = t - g_work0;
        if (w > 0 && w < 1000000000ll) ph_report(g_sess, w);
        int64_t tg = (int64_t)(1e9 / (hz > 20 ? hz : 60));
        if (tg != g_target && ph_update) { g_target = tg; ph_update(g_sess, tg); }
    }
}

/* chamado logo depois do Present (começo do próximo quadro) */
void perf_frame_begin(void) { if (g_state > 0) g_work0 = now_ns(); }
