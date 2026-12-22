/* Ritmo dos quadros no Android.
   1) Performance Hint (Android 13+): a cada quadro o sistema recebe quanto
      tempo de CPU o quadro levou e qual é a meta (um período da tela).  Com
      isso o escalonador sobe o clock antes de um quadro atrasar, em vez de
      reagir tarde (o que faz o frametime oscilar).
   2) Afinidade: a thread do jogo e a thread de comandos da DXVK ficam só nos
      núcleos grandes; nos pequenos um quadro pode levar o dobro.
   A dica de desempenho fica sempre ligada (ATV_NOHINT=1 desliga). Até a 0.46 ela
   só valia com "Ritmo estável", junto da espera da DXVK que derrubava o FPS. */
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
static int g_aff = -2;   /* afinidade fixa: -2 não iniciada, -1 desligada, 0 ligada */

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

/* threads a acompanhar: a do Present, as da DXVK e as auxiliares do próprio
   jogo (mesmo nome da principal). Nas pistas pesadas a principal passa até 20%
   do quadro esperando as auxiliares, que rodam com clock baixo porque ficam
   pouco ocupadas; na mesma sessão o sistema sobe o clock delas junto. */
static int collect(int32_t *tids, int max, int32_t self, int32_t *cs) {
    int n = 0; *cs = 0;
    tids[n++] = self;
    char mine[32] = {0};
    {
        char p[64]; snprintf(p, sizeof p, "/proc/self/task/%d/comm", self);
        FILE *f = fopen(p, "r");
        if (f) { if (!fgets(mine, sizeof mine, f)) mine[0] = 0; fclose(f); }
        mine[strcspn(mine, "\n")] = 0;
    }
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
        } else if (mine[0] && !strcmp(comm, mine) && n < 12) tids[n++] = t;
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
        int ok1 = g_aff >= 0 ? 1 : sched_setaffinity(self, sizeof set, &set) == 0;
        int ok2 = g_aff >= 0 ? 1 : cs ? sched_setaffinity(cs, sizeof set, &set) == 0 : 0;   /* quem cuida é aff_tick */
        diag("ritmo", "núcleos grandes: %d (jogo %s, dxvk-cs %s)", nb, ok1 ? "ok" : "recusado", ok2 ? "ok" : cs ? "recusado" : "não achada");
    }
    if (g_sess && ph_close) { ph_close(g_sess); g_sess = NULL; }
    void *mgr = ph_get ? ph_get() : NULL;
    g_target = (int64_t)(1e9 / (hz > 20 ? hz : 60));
    if (mgr && ph_create) g_sess = ph_create(mgr, tids, (size_t)n, g_target);
    diag("ritmo", "dica de desempenho: %s (%d threads, meta %.2f ms)", g_sess ? "ativa" : "indisponível", n, g_target / 1e6);
}


/* ---- Núcleos fixos (sempre ligado; ATV_AFFINITY=0 desliga) ----
   A cada 1 s, a partir da thread que desenha (a principal do jogo):
   - a thread principal fica só no(s) núcleo(s) mais forte(s) (no Poco F6, o X4);
   - toda thread do processo que usou mais de 8% de um núcleo no último segundo
     (som, física, driver da GPU, DXVK) fica nos núcleos grandes, sem o mais forte,
     para não disputar com a principal;
   - os núcleos pequenos ficam para o Android. Threads leves não são mexidas. */
typedef struct { int32_t tid; uint64_t ticks; int where; char comm[16]; int pct; } TInfo;
static TInfo g_ti[96];
static int g_nti, g_ncpu;
static cpu_set_t g_prime, g_bigs;
static int64_t g_aff_last, g_aff_diag;

static void aff_init(void) {
    const char *e = getenv("ATV_AFFINITY");
    if (e && *e == '0') { g_aff = -1; return; }
    int cap[32], n = 0, mx = 0;
    for (int i = 0; i < 32; i++) {
        char p[96]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *f = fopen(p, "r"); cap[i] = 0;
        if (!f) continue;
        if (fscanf(f, "%d", &cap[i]) != 1) cap[i] = 0;
        fclose(f); n = i + 1;
        if (cap[i] > mx) mx = cap[i];
    }
    g_ncpu = n;
    CPU_ZERO(&g_prime); CPU_ZERO(&g_bigs);
    int np = 0, nb = 0;
    for (int i = 0; i < n; i++) {
        if (!mx) break;
        if (cap[i] == mx) { CPU_SET(i, &g_prime); np++; }
        else if (cap[i] * 2 >= mx) { CPU_SET(i, &g_bigs); nb++; }
    }
    /* sem núcleo "mais forte" separado (todos iguais): principal e resto nos grandes */
    if (np == 0 || nb == 0) {
        if (np + nb < 2) { g_aff = -1; diag("núcleos", "capacidade dos núcleos não informada; afinidade desligada"); return; }
        CPU_OR(&g_bigs, &g_bigs, &g_prime); g_prime = g_bigs;
    }
    char s[160]; int k = 0;
    k += snprintf(s + k, sizeof s - k, "capacidades:");
    for (int i = 0; i < n && k < (int)sizeof s - 8; i++) k += snprintf(s + k, sizeof s - k, " %d", cap[i]);
    diag("núcleos", "%s | principal em %d núcleo(s) mais forte(s), threads pesadas em %d grandes", s, np, nb);
    g_aff = 0;
}

static TInfo *ti_get(int32_t t) {
    for (int i = 0; i < g_nti; i++) if (g_ti[i].tid == t) return &g_ti[i];
    if (g_nti < (int)(sizeof g_ti / sizeof g_ti[0])) { TInfo *x = &g_ti[g_nti++]; memset(x, 0, sizeof *x); x->tid = t; x->where = -1; return x; }
    return NULL;
}

static int32_t g_main_tid;
static int g_main_cpu = -1;
static int g_aff_undone, g_aff_undone_main;
static volatile int g_aff_undone_frame;   /* refeitas no próprio quadro */
static void aff_tick(int64_t t) {
    double dt = g_aff_last ? (t - g_aff_last) / 1e9 : 0;
    g_aff_last = t;
    long hz = sysconf(_SC_CLK_TCK); if (hz <= 0) hz = 100;
    int32_t self = g_main_tid;
    for (int i = 0; i < g_nti; i++) g_ti[i].pct = -1;   /* -1 = sumiu */
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        int32_t tid = atoi(e->d_name);
        if (tid <= 0) continue;
        char p[64], buf[512];
        snprintf(p, sizeof p, "/proc/self/task/%d/stat", tid);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        size_t r = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[r] = 0;
        char *a = strchr(buf, '('), *b = strrchr(buf, ')');
        if (!a || !b) continue;
        unsigned long ut = 0, st = 0;
        /* depois do ")": estado(3) ... utime(14) stime(15) */
        if (sscanf(b + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) != 2) continue;
        if (tid == self) {   /* campo 39: núcleo onde rodou por último */
            char *q = b + 2; int fld = 3;
            while (*q && fld < 39) { if (*q == ' ') fld++; q++; }
            if (fld == 39) g_main_cpu = atoi(q);
        }
        TInfo *x = ti_get(tid);
        if (!x) continue;
        size_t cl = (size_t)(b - a - 1); if (cl > 15) cl = 15;
        memcpy(x->comm, a + 1, cl); x->comm[cl] = 0;
        uint64_t tk = (uint64_t)ut + st;
        x->pct = (dt > 0 && x->ticks) ? (int)((tk - x->ticks) * 100.0 / hz / dt) : 0;
        x->ticks = tk;
        int want;
        if (tid == self) want = 1;
        else if (x->pct >= 8) want = 2;
        else continue;
        cpu_set_t *set = want == 1 ? &g_prime : &g_bigs;
        /* confere de verdade a cada segundo: o HyperOS troca o cpuset do app
           (primeiro/segundo plano, economia, temperatura) e isso apaga a
           afinidade que demos; guardar "já fiz" não basta */
        if (x->where == want) {
            cpu_set_t cur; CPU_ZERO(&cur);
            if (sched_getaffinity(tid, sizeof cur, &cur) == 0 && CPU_EQUAL(&cur, set)) continue;
            g_aff_undone++;
            if (tid == self) g_aff_undone_main++;
        }
        if (sched_setaffinity(tid, sizeof *set, set) == 0) x->where = want;
        else { if (x->where != want) diag("núcleos", "afinidade recusada para %s (%d)", x->comm, tid); x->where = want; }
    }
    closedir(d);
    /* tira da tabela quem sumiu */
    for (int i = 0; i < g_nti; ) if (g_ti[i].pct < 0) g_ti[i] = g_ti[--g_nti]; else i++;
    if (t - g_aff_diag >= 10000000000ll) {
        g_aff_diag = t;
        char s[400]; int k = 0;
        k += snprintf(s + k, sizeof s - k, "principal na cpu%d | o sistema desfez a afinidade %d vez(es) em 10 s (%d da principal, mais %d corrigidas no próprio quadro), refeita | pesadas:", g_main_cpu, g_aff_undone, g_aff_undone_main, g_aff_undone_frame);
        g_aff_undone = g_aff_undone_main = 0; g_aff_undone_frame = 0;
        /* as 6 que mais usaram CPU */
        int used[96] = {0};
        for (int j = 0; j < 6; j++) {
            int bi = -1;
            for (int i = 0; i < g_nti; i++) if (!used[i] && g_ti[i].pct >= 3 && (bi < 0 || g_ti[i].pct > g_ti[bi].pct)) bi = i;
            if (bi < 0) break;
            used[bi] = 1;
            k += snprintf(s + k, sizeof s - k, " %s%s %d%%", g_ti[bi].tid == self ? "*" : "", g_ti[bi].comm, g_ti[bi].pct);
            if (k >= (int)sizeof s - 40) break;
        }
        diag("núcleos", "%s", s);
    }
}

/* roda numa thread própria e leve, para a leitura do /proc não atrasar quadros */
#include <pthread.h>
static void *aff_thread(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "atv-nucleos");
    for (;;) { aff_tick(now_ns()); sleep(1); }
    return NULL;
}
static void aff_start(void) {
    static int started;
    if (started) return;
    started = 1;
    aff_init();
    if (g_aff < 0) return;
    g_main_tid = (int32_t)syscall(SYS_gettid);
    pthread_t th;
    if (pthread_create(&th, NULL, aff_thread, NULL) == 0) pthread_detach(th);
}

/* O HyperOS troca os núcleos permitidos do app a cada segundo e a thread
   principal ia parar nos núcleos pequenos até a conferência seguinte. Ela mesma
   confere a cada quadro (uma chamada curta) e volta para o núcleo mais forte. */
static void aff_main_check(void) {
    if (g_aff < 0) return;
    cpu_set_t cur; CPU_ZERO(&cur);
    if (sched_getaffinity(0, sizeof cur, &cur) != 0 || CPU_EQUAL(&cur, &g_prime)) return;
    g_aff_undone_frame++;
    /* que núcleos o sistema impôs (cada conjunto diferente uma vez) */
    unsigned m = 0;
    for (int i = 0; i < 32; i++) if (CPU_ISSET(i, &cur)) m |= 1u << i;
    static unsigned seen[8]; static int ns;
    int known = 0;
    for (int i = 0; i < ns; i++) if (seen[i] == m) known = 1;
    if (!known && ns < 8) { seen[ns++] = m; diag("núcleos", "o sistema impôs à thread principal os núcleos 0x%02x", m); }
    if (sched_setaffinity(0, sizeof g_prime, &g_prime) != 0) {
        static int once; if (!once) { once = 1; diag("núcleos", "o sistema recusou devolver a thread principal ao núcleo mais forte"); }
    }
}

/* chamado logo antes do Present (fim do trabalho do quadro) */
void perf_frame_end(double hz) {
    aff_start();
    aff_main_check();
    if (g_state < 0) return;
    int64_t t = now_ns();
    if (g_state == 0) {
        if (getenv("ATV_NOHINT")) { g_state = -1; return; }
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
