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
#include <sys/wait.h>
#include <signal.h>
#include <stdatomic.h>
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

/* capacidade de cada núcleo e a maior delas; devolve quantos há */
static int cpu_caps(int cap[32], int *max) {
    int n = 0, mx = 0;
    for (int i = 0; i < 32; i++) {
        char p[96]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *f = fopen(p, "r"); cap[i] = 0;
        if (!f) continue;
        if (fscanf(f, "%d", &cap[i]) != 1) cap[i] = 0;
        fclose(f); n = i + 1;
        if (cap[i] > mx) mx = cap[i];
    }
    *max = mx;
    return n;
}
static int big_mask(cpu_set_t *set) {
    int cap[32], mx, n = cpu_caps(cap, &mx);
    CPU_ZERO(set);
    int cnt = 0;
    for (int i = 0; i < n; i++) if (mx && cap[i] * 2 >= mx) { CPU_SET(i, set); cnt++; }
    return cnt;
}

/* Duas sessões, para o sistema só subir o clock de quem segura o quadro:
   - caminho do quadro: a thread do Present e as auxiliares do jogo (física),
     que ela espera várias vezes por quadro; tempo = trabalho do quadro;
   - dxvk-cs: tempo = o que ela trabalhou de verdade no quadro. Com folga, o
     sistema pode baixar o clock dela.
   Até a 0.52 era uma sessão só, com som, fila e envio juntos: 14 threads com o
   clock empurrado para cima pelo tempo da principal, e o celular esquentava. */
static _Atomic int32_t g_aux[32];
static void *g_sess_cs;
static int32_t find_thread(const char *name) {
    DIR *d = opendir("/proc/self/task");
    if (!d) return 0;
    struct dirent *e; int32_t r = 0;
    while (!r && (e = readdir(d))) {
        int32_t t = atoi(e->d_name);
        if (t <= 0) continue;
        char p[64], comm[32] = {0};
        snprintf(p, sizeof p, "/proc/self/task/%d/comm", t);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (!fgets(comm, sizeof comm, f)) comm[0] = 0;
        fclose(f);
        comm[strcspn(comm, "\n")] = 0;
        if (!strcmp(comm, name)) r = t;
    }
    closedir(d);
    return r;
}
static void hint_close(void) {
    if (g_sess && ph_close) ph_close(g_sess);
    if (g_sess_cs && ph_close) ph_close(g_sess_cs);
    g_sess = g_sess_cs = NULL;
}

/* ---- Medição de economia (só nas versões de teste) ----
   O que gasta menos bateria com o mesmo FPS só o celular responde. Durante a
   corrida, a cada ECO_BLOCK s, troca entre quatro jeitos de pedir desempenho ao
   sistema; o consumo de cada trecho sai do hud.csv. Intercalados, o celular
   esquentar aos poucos pesa igual em todos. Imagem e som não mudam.
   ATV_NOECO=1 desliga. */
enum { ECO_BASE, ECO_MAIN_HINT, ECO_NO_HINT, ECO_BIG, ECO_N };
enum { ECO_BLOCK = 20 };
static const char *const ECO_NAME[ECO_N] = {
    "0 normal", "1 dica só na principal", "2 sem dica", "3 principal nos núcleos médios" };
static int g_eco;

static void start(double hz) {
    int32_t self = (int32_t)syscall(SYS_gettid), cs = find_thread("dxvk-cs"), tids[33];
    int n = 0;
    tids[n++] = self;
    if (g_eco == ECO_MAIN_HINT) cs = 0;
    else for (int i = 0; i < 32; i++) { int32_t t = g_aux[i]; if (t && t != self) tids[n++] = t; }
    cpu_set_t set;
    int nb = big_mask(&set);
    if (nb > 0 && nb < CPU_SETSIZE) {
        int ok1 = g_aff >= 0 ? 1 : sched_setaffinity(self, sizeof set, &set) == 0;
        int ok2 = g_aff >= 0 ? 1 : cs ? sched_setaffinity(cs, sizeof set, &set) == 0 : 0;   /* quem cuida é aff_tick */
        diag("ritmo", "núcleos grandes: %d (jogo %s, dxvk-cs %s)", nb, ok1 ? "ok" : "recusado", ok2 ? "ok" : cs ? "recusado" : "não achada");
    }
    hint_close();
    if (g_eco == ECO_NO_HINT) return;
    void *mgr = ph_get ? ph_get() : NULL;
    g_target = (int64_t)(1e9 / (hz > 20 ? hz : 60));
    if (mgr && ph_create) {
        g_sess = ph_create(mgr, tids, (size_t)n, g_target);
        if (g_sess && cs) g_sess_cs = ph_create(mgr, &cs, 1, g_target);
    }
    diag("ritmo", "dica de desempenho: %s (quadro: %d threads; dxvk-cs %s; meta %.2f ms)", g_sess ? "ativa" : "indisponível", n, g_sess_cs ? "à parte" : "sem dica", g_target / 1e6);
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
static const cpu_set_t *main_set(void) { return g_eco == ECO_BIG ? &g_bigs : &g_prime; }   /* onde a principal fica */
static int64_t g_aff_last, g_aff_diag;

static void aff_init(void) {
    const char *e = getenv("ATV_AFFINITY");
    if (e && *e == '0') { g_aff = -1; return; }
    int cap[32], mx, n = cpu_caps(cap, &mx);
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
/* threads auxiliares do jogo (física, carga): a principal para e espera por
   elas várias vezes por quadro. Usam pouco processador, então o sistema as
   deixava nos núcleos pequenos ou com clock baixo; ficam sempre nos grandes. */
static int is_aux(int32_t t) { for (int i = 0; i < 32; i++) if (g_aux[i] == t) return 1; return 0; }
void perf_game_thread(int on) {
    int32_t me = (int32_t)syscall(SYS_gettid);
    if (!on) { for (int i = 0; i < 32; i++) { int32_t e = me; if (atomic_compare_exchange_strong(&g_aux[i], &e, 0)) break; } return; }
    for (int i = 0; i < 32; i++) { int32_t e = 0; if (atomic_compare_exchange_strong(&g_aux[i], &e, me)) break; }
    if (g_aff == 0) sched_setaffinity(0, sizeof g_bigs, &g_bigs);
}
static int g_main_cpu = -1;
static int g_aff_undone, g_aff_undone_main;
/* refeitas no próprio quadro, pelo trecho em que o sistema desfez */
enum { AF_SET, AF_PRESENT, AF_GAME, AF_HINT, AF_N };
static volatile int g_aff_where[AF_N];
static volatile int g_fr_n, g_fr_prime;   /* quadros medidos e quadros que terminaram no núcleo mais forte */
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
        else if (tid == getpid() || !strcmp(x->comm, "RenderThread")) continue;   /* interface do app: o sistema escolhe, os pequenos gastam menos */
        else if (x->pct >= 8 || is_aux(tid)) want = 2;
        else continue;
        const cpu_set_t *set = want == 1 ? main_set() : &g_bigs;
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
        char s[640]; int k = 0;
        k += snprintf(s + k, sizeof s - k, "principal na cpu%d | o sistema desfez a afinidade %d vez(es) em 10 s (%d da principal, mais %d corrigidas no próprio quadro), refeita | desfeita: logo após pedir %d, na entrega à tela %d, no quadro do jogo %d, na dica %d | quadros no núcleo mais forte %d%% de %d | pesadas:", g_main_cpu, g_aff_undone, g_aff_undone_main,
            g_aff_where[AF_SET] + g_aff_where[AF_PRESENT] + g_aff_where[AF_GAME] + g_aff_where[AF_HINT],
            g_aff_where[AF_SET], g_aff_where[AF_PRESENT], g_aff_where[AF_GAME], g_aff_where[AF_HINT], g_fr_n ? g_fr_prime * 100 / g_fr_n : 0, g_fr_n);
        g_aff_undone = g_aff_undone_main = 0; g_fr_n = g_fr_prime = 0;
        for (int i = 0; i < AF_N; i++) g_aff_where[i] = 0;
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

/* O sistema devolve à thread principal todos os núcleos quase a cada quadro.
   Ela confere a própria máscara em quatro pontos do quadro (uma chamada curta em
   cada), volta para o núcleo mais forte e conta em que trecho a perdeu. */
static int g_undo_total;
static void aff_main_check(int where) {
    if (g_aff < 0) return;
    cpu_set_t cur; CPU_ZERO(&cur);
    if (sched_getaffinity(0, sizeof cur, &cur) != 0 || CPU_EQUAL(&cur, main_set())) return;
    g_aff_where[where]++; g_undo_total++;
    /* que núcleos o sistema impôs (cada conjunto diferente uma vez) */
    unsigned m = 0;
    for (int i = 0; i < 32; i++) if (CPU_ISSET(i, &cur)) m |= 1u << i;
    static unsigned seen[8]; static int ns;
    int known = 0;
    for (int i = 0; i < ns; i++) if (seen[i] == m) known = 1;
    if (!known && ns < 8) { seen[ns++] = m; diag("núcleos", "o sistema impôs à thread principal os núcleos 0x%02x", m); }
    if (sched_setaffinity(0, sizeof g_prime, main_set()) != 0) {
        static int once; if (!once) { once = 1; diag("núcleos", "o sistema recusou devolver a thread principal ao núcleo mais forte"); }
        return;
    }
    if (sched_getaffinity(0, sizeof cur, &cur) == 0 && !CPU_EQUAL(&cur, main_set())) g_aff_where[AF_SET]++;
}

/* ---- Piso de desempenho da thread principal (uclamp) ----
   Outro jeito de pedir o núcleo forte e o clock alto, que não depende da máscara
   de núcleos: diz ao escalonador que a thread precisa de capacidade máxima. Vale
   só durante a corrida, para não esquentar nos menus. ATV_NOUCLAMP=1 desliga. */
struct sattr { uint32_t size, policy; uint64_t flags; int32_t nice; uint32_t prio; uint64_t runtime, deadline, period; uint32_t umin, umax; };
#ifndef SYS_sched_setattr
#define SYS_sched_setattr 274
#endif
static int uclamp_set(uint32_t mn) {
    struct sattr a; memset(&a, 0, sizeof a);
    a.size = sizeof a; a.umin = mn;
    a.flags = 0x08 | 0x10 | 0x20;   /* KEEP_POLICY | KEEP_PARAMS | UTIL_CLAMP_MIN */
    return (int)syscall(SYS_sched_setattr, 0, &a, 0);
}
int rt_race_state_raw(void);
/* da contagem da largada até o fim da corrida; saindo pela pausa, volta a 0 em 1,5 s */
static int racing(void) { int st = rt_race_state_raw(); return st >= 3 && st <= 6; }
static void uclamp_tick(void) {
    static int st, cur;             /* st: 0 = não testado, 1 = funciona, -1 = desligado */
    int want = racing();
    if (st < 0 || cur == want) return;
    if (st == 0) {
        if (getenv("ATV_NOUCLAMP")) { st = -1; return; }
        /* o filtro de chamadas do Android pode matar o processo que usa uma
           chamada proibida: quem experimenta é um processo filho */
        pid_t pid = fork();
        if (pid == 0) {
            signal(SIGSYS, SIG_DFL);
            _exit(uclamp_set(1024) == 0 ? 0 : 1);
        }
        int w = -1;
        if (pid < 0 || waitpid(pid, &w, 0) != pid || !WIFEXITED(w) || WEXITSTATUS(w) != 0) {
            st = -1;
            diag("ritmo", "piso de desempenho da thread principal: indisponível (%s)", pid > 0 && WIFSIGNALED(w) ? "bloqueado pelo Android" : "recusado");
            return;
        }
        st = 1;
    }
    cur = want;
    int r = uclamp_set(cur ? 1024 : 0);
    static unsigned n;
    if (n++ < 20) diag("ritmo", "piso de desempenho da thread principal: %s%s", cur ? "máximo (corrida)" : "normal", r ? " (recusado)" : "");
    if (r) st = -1;
}

/* ---- A dica de desempenho é quem desfaz os núcleos? ----
   Na 0.47 a dica ficou sempre ligada, e quem devolve todos os núcleos à thread
   principal não foi identificado. Uma vez por abertura, se numa corrida a máscara
   se perde em mais da metade dos quadros, a dica é fechada por 10 s: se as perdas
   caem a menos de um quinto, a culpa é dela e ela fica fechada; senão volta. */
static int g_hint_off, g_trial_done;
static void hint_trial(int64_t t, double hz) {
    static int st, n0, u0; static int64_t t0; static double before;
    static int frames; frames++;
    g_trial_done = st == 3;
    if (st == 3 || g_aff < 0 || (st == 0 && !g_sess)) return;
    if (!racing()) {              /* saiu da corrida no meio: recomeça na próxima */
        if (st == 2) { g_hint_off = 0; start(hz); }
        st = 0; return;
    }
    if (st == 0) { st = 1; t0 = t; n0 = frames; u0 = g_undo_total; return; }
    if (t - t0 < 10000000000ll) return;
    double rate = (double)(g_undo_total - u0) / (frames - n0 > 0 ? frames - n0 : 1);
    if (st == 1) {
        if (rate < 0.5) { st = 3; diag("núcleos", "núcleos desfeitos em %.0f%% dos quadros da corrida; teste da dica dispensado", rate * 100); return; }
        before = rate;
        hint_close(); g_hint_off = 1;
        st = 2; t0 = t; n0 = frames; u0 = g_undo_total;
        return;
    }
    int guilty = rate < before / 5;
    diag("núcleos", "teste da dica de desempenho: núcleos desfeitos em %.0f%% dos quadros com ela e %.0f%% sem ela; %s", before * 100, rate * 100,
         guilty ? "é ela que desfaz, fica desligada" : "não é ela, volta a ficar ligada");
    st = 3;
    if (!guilty) { g_hint_off = 0; start(hz); }
}

/* A dxvk-cs trabalha em paralelo com a principal: só segura o quadro se o
   trabalho dela chega perto do intervalo entre dois quadros. A meta é 70% do
   maior entre o intervalo real (média) e a meta geral: acima disso o sistema
   sobe o clock dela, abaixo pode baixar. */
void atv_dxvk_totals(uint64_t *out) __attribute__((weak));
static int64_t g_cs_target;
int64_t perf_cs_target(int64_t interval, int64_t goal) { return (interval > goal ? interval : goal) * 7 / 10; }
static void cs_report(int64_t t) {
    static int64_t last, avg; static uint64_t idle0;
    if (!g_sess_cs || !atv_dxvk_totals) { last = 0; return; }
    uint64_t v[6]; atv_dxvk_totals(v);
    int64_t dt = t - last, busy = dt - (int64_t)(v[5] - idle0) * 1000;
    int ok = last && dt > 0 && dt < 200000000ll;
    last = t; idle0 = v[5];
    if (!ok) return;
    avg = avg ? avg + (dt - avg) / 16 : dt;
    int64_t tg = perf_cs_target(avg, g_target), d = tg - g_cs_target;
    if (ph_update && (d > tg / 10 || d < -tg / 10)) { g_cs_target = tg; ph_update(g_sess_cs, tg); }
    ph_report(g_sess_cs, busy > 100000 ? busy : 100000);   /* zero ou negativo é recusado */
}

/* troca de trecho; fora da corrida vale o normal e a sequência continua na próxima */
static void eco_set(int m, double hz) {
    if (m == g_eco) return;
    g_eco = m;
    if (g_aff >= 0) sched_setaffinity(0, sizeof g_prime, main_set());
    start(hz);
}
static void eco_tick(int64_t t, double hz) {
    static int off = -1, next, frames; static int64_t t0;
    if (off < 0) off = getenv("ATV_NOECO") != NULL;
    if (off || !g_trial_done || g_hint_off || g_aff < 0) return;
    frames++;
    const int in = racing();
    if (t0 && (!in || t - t0 >= ECO_BLOCK * 1000000000ll)) {
        double s = (t - t0) / 1e9;
        diag("economia", "fim do modo %s: %.1f s, %.1f fps", ECO_NAME[g_eco], s, frames / s);
        t0 = 0;
        if (!in) eco_set(ECO_BASE, hz);
    }
    if (in && !t0) {
        eco_set(next, hz); next = (next + 1) % ECO_N;
        t0 = t; frames = 0;
        diag("economia", "começo do modo %s", ECO_NAME[g_eco]);
    }
}

/* chamado logo antes do Present (fim do trabalho do quadro) */
void perf_frame_end(double hz) {
    aff_start();
    if (g_aff >= 0) {   /* antes de conferir a máscara: onde o quadro terminou de verdade */
        int cpu = sched_getcpu();
        g_fr_n++;
        if (cpu >= 0 && CPU_ISSET(cpu, &g_prime)) g_fr_prime++;
    }
    aff_main_check(AF_GAME);
    uclamp_tick();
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
        g_scans++; if (!g_hint_off) start(hz); g_state = 2;
    }
    /* as auxiliares nascem no carregamento da fase: na largada a dica é refeita com elas */
    if (g_state == 2) {
        static int was; int r = racing();
        if (r && !was && !g_hint_off && g_sess) start(hz);   /* aqui o modo é sempre o normal */
        was = r;
    }
    if (g_state == 2) hint_trial(t, hz);
    if (g_state == 2) eco_tick(t, hz);
    if (g_state == 2 && g_sess && g_work0) {
        int64_t w = t - g_work0;
        if (w > 0 && w < 1000000000ll) ph_report(g_sess, w);
        int64_t tg = (int64_t)(1e9 / (hz > 20 ? hz : 60));
        if (tg != g_target && ph_update) { g_target = tg; ph_update(g_sess, tg); g_cs_target = 0; }
        cs_report(t);
        aff_main_check(AF_HINT);
    }
}

/* chamado logo depois do Present (começo do próximo quadro) */
void perf_frame_begin(void) {
    aff_main_check(AF_PRESENT);
    if (g_state > 0) g_work0 = now_ns();
}
