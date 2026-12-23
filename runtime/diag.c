/* Log de diagnóstico (diag.log): tudo o que pode explicar um bug que não
   derruba o jogo. Fica ao lado do atv.log (ATVsFreestyle/logs no celular;
   no PC em ATV_LOG_DIR ou na pasta atual). ATV_NO_DIAG=1 desliga.

   Categorias:
     [arquivo]  arquivo que o jogo tentou abrir e não existe
     [stub]     função do Windows só simulada (primeira chamada de cada)
     [d3d]      falhas do Direct3D/D3DX (criação de texturas, formatos, shaders)
     [som]      buffers de som (criar/tocar/parar/posição) e quantos tocam
     [debug]    mensagens que o próprio jogo escreve (OutputDebugString)
     [estado]   a cada 5 s: quadro, fps, sons tocando
     [falha]    sinal fatal com a pilha do host (funções recompiladas) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <dlfcn.h>
#include <unwind.h>
#include "diag.h"

static FILE *df;
static int dlines, dinit;
static pthread_mutex_t dmu = PTHREAD_MUTEX_INITIALIZER;
static struct timespec t0;
#define DIAG_MAX_LINES 40000

extern unsigned g_frame __attribute__((weak));

static double now_s(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)(t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
}

static void on_fatal(int sig, siginfo_t *si, void *uc);
/* segundos desde a abertura, no mesmo relógio do diag.log (gravador de quadros e do painel) */
double diag_now(void) { return dinit ? now_s() : 0.0; }

/* ATV_PROF=1: perfil por amostragem (SIGPROF a cada 1 ms de CPU). Grava trios
   (thread, endereço do host, endereço de retorno) em prof.bin a cada 20 s; analisar com nm. */
#include <sys/time.h>
#include <errno.h>
#include <sys/syscall.h>
#include <ucontext.h>
#define PROF_MAX (1u << 22)
static uint64_t *prof_buf; static volatile uint32_t prof_n;
/* marca das amostras (bits 32+ da thread): 1 = corrida em andamento */
volatile int rt_prof_tag;
static char prof_path[1200];
static void on_prof(int sig, siginfo_t *si, void *ucv) {
    (void)sig; (void)si;
    ucontext_t *uc = ucv; uint64_t pc, lr = 0;
#if defined(__x86_64__)
    pc = (uint64_t)uc->uc_mcontext.gregs[REG_RIP];
#elif defined(__aarch64__)
    pc = (uint64_t)uc->uc_mcontext.pc;
    lr = (uint64_t)uc->uc_mcontext.regs[30];   /* quem chamou (para memcpy, trava etc.) */
#else
    pc = 0;
#endif
    static __thread uint64_t tid;
    if (!tid) { int e = errno; tid = (uint64_t)syscall(SYS_gettid); errno = e; }
    if (!prof_buf) return;
    uint32_t i = __atomic_fetch_add(&prof_n, 1, __ATOMIC_RELAXED);
    if (i < PROF_MAX / 3) { prof_buf[3 * i] = tid | ((uint64_t)rt_prof_tag << 32); prof_buf[3 * i + 1] = pc; prof_buf[3 * i + 2] = lr; }
}
static void prof_start(const char *dir);
void rt_xl_ranges(FILE *out) __attribute__((weak));
static void *prof_writer(void *u) {
    (void)u;
    for (;;) {
        sleep(20);
        uint32_t n = prof_n; if (n > PROF_MAX / 3) n = PROF_MAX / 3;
        FILE *f = fopen(prof_path, "wb");
        if (f) {
            /* cabeçalho: marca do formato (~1 = registros de 3 palavras: thread,
               endereço, quem chamou) e endereço onde a libmain.so foi carregada */
            Dl_info di; uint64_t hdr[2] = { ~1ull, 0 };
            if (dladdr((void *)prof_start, &di)) hdr[1] = (uint64_t)(uintptr_t)di.dli_fbase;
            fwrite(hdr, 8, 2, f);
            fwrite(prof_buf, 24, n, f); fclose(f);
        }
        /* mapa de bibliotecas carregadas, para dar nome aos endereços fora do programa */
        char mp[1300]; snprintf(mp, sizeof mp, "%s.maps", prof_path);
        FILE *in = fopen("/proc/self/maps", "r"), *out = fopen(mp, "w");
        if (in && out) { char line[512]; while (fgets(line, sizeof line, in)) if (strstr(line, " r-xp ")) fputs(line, out); }
        if (in) fclose(in);
        if (out && rt_xl_ranges) rt_xl_ranges(out);
        if (out) fclose(out);
    }
    return NULL;
}
static char diag_dir[1024] = ".";
static void prof_start(const char *dir) {
    if (!prof_buf) prof_buf = calloc(PROF_MAX, 8);
    snprintf(prof_path, sizeof prof_path, "%s/prof.bin", dir);
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    const char *ev = getenv("ATV_PROF");
    int us = ev ? atoi(ev) : 2000; if (us < 250 || us > 100000) us = 1000;
    struct itimerval it = { { 0, us }, { 0, us } };
    setitimer(ITIMER_PROF, &it, NULL);
    static int writer;
    if (!writer) { writer = 1; pthread_t t; pthread_create(&t, NULL, prof_writer, NULL); }
}
/* "Medir uso do processador" trocado com o jogo aberto */
void diag_prof(int on) {
    static int cur = -1;
    if (cur < 0) cur = getenv("ATV_PROF") != NULL;
    if (on == cur) return;
    cur = on;
    if (on) prof_start(diag_dir);
    else { struct itimerval it = { { 0, 0 }, { 0, 0 } }; setitimer(ITIMER_PROF, &it, NULL); }
    diag("estado", "medição do processador %s", on ? "ligada" : "desligada");
}

void diag_open(const char *dir) {
    if (dinit) return;
    dinit = 1;
    if (getenv("ATV_NO_DIAG")) return;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    char p[1200];
    if (!dir || !*dir) dir = getenv("ATV_LOG_DIR");
    snprintf(p, sizeof p, "%s/diag.log", dir && *dir ? dir : ".");
    snprintf(diag_dir, sizeof diag_dir, "%s", dir && *dir ? dir : ".");
    df = fopen(p, "w");
    if (!df) return;
    setvbuf(df, NULL, _IOLBF, 0);
    time_t now = time(NULL); char ts[64]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(df, "ATV's Freestyle - log de diagnóstico - %s\n", ts);
    fprintf(df, "(tempo em segundos desde a abertura; q = quadro)\n");
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fatal; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static char altstack[65536];
    stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack, .ss_flags = 0 };
    sigaltstack(&ss, NULL);
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
    if (getenv("ATV_PROF")) prof_start(dir && *dir ? dir : ".");
}

void diag(const char *cat, const char *fmt, ...) {
    if (!dinit) diag_open(NULL);
    if (!df) return;
    pthread_mutex_lock(&dmu);
    if (dlines < DIAG_MAX_LINES) {
        fprintf(df, "%8.2f q%-6u [%s] ", now_s(), &g_frame ? g_frame : 0, cat);
        va_list ap; va_start(ap, fmt); vfprintf(df, fmt, ap); va_end(ap);
        fputc('\n', df);
        if (++dlines == DIAG_MAX_LINES) fprintf(df, "(limite de linhas atingido)\n");
    }
    pthread_mutex_unlock(&dmu);
}

/* registra só a primeira ocorrência de cada chave (até 4096 chaves) */
int diag_once(const char *key) {
    static char *seen[4096]; static int n;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    int r = 1;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n; i++) if (!strcmp(seen[i], key)) { r = 0; break; }
    if (r) { if (n < 4096) seen[n++] = strdup(key); else r = 0; }
    pthread_mutex_unlock(&mu);
    return r;
}

/* ---------- falha fatal: pilha do host ---------- */
struct bt { void **v; int n, max; };
static _Unwind_Reason_Code bt_cb(struct _Unwind_Context *ctx, void *arg) {
    struct bt *b = arg;
    uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc && b->n < b->max) b->v[b->n++] = (void *)pc;
    return b->n < b->max ? _URC_NO_REASON : _URC_END_OF_STACK;
}
int rt_xl_describe(uintptr_t pc, char *out, size_t n) __attribute__((weak));
void rt_stack_brief(uint32_t esp, char *out, size_t n) __attribute__((weak));
int rt_page_trap(void *addr, uint64_t pc, uint64_t lr, const uint64_t *x) __attribute__((weak));
static void on_fatal(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    if (sig == SIGSEGV && rt_page_trap && si) {      /* escrita em memória já devolvida: anota e segue (rt.c) */
        int e = errno;
#if defined(__aarch64__)
        const mcontext_t *mc = &((ucontext_t *)uc)->uc_mcontext;
        int ok = rt_page_trap(si->si_addr, mc->pc, mc->regs[30], (const uint64_t *)mc->regs);
#else
        int ok = rt_page_trap(si->si_addr, 0, 0, NULL);
#endif
        errno = e;
        if (ok) return;
    }
    signal(sig, SIG_DFL);
    if (df) {
        fprintf(df, "%8.2f q%-6u [falha] sinal %d em %p\n", now_s(), &g_frame ? g_frame : 0, sig, si ? si->si_addr : 0);
#if defined(__aarch64__)
        if (uc) {
            uintptr_t pc = ((ucontext_t *)uc)->uc_mcontext.pc;
            char w[160] = "";
            if (rt_xl_describe) rt_xl_describe(pc, w, sizeof w);
            fprintf(df, "    pc %p %s\n", (void *)pc, w);
            if (w[0]) {   /* registradores x86 dentro do código traduzido (HR em xl.c) e a pilha do jogo */
                const unsigned long long *r = ((ucontext_t *)uc)->uc_mcontext.regs;
                fprintf(df, "    x86: eax=%x ecx=%x edx=%x ebx=%x esp=%x ebp=%x esi=%x edi=%x\n", (unsigned)r[23], (unsigned)r[24], (unsigned)r[25],
                        (unsigned)r[26], (unsigned)r[27], (unsigned)r[28], (unsigned)r[21], (unsigned)r[29]);
                char st[160] = ""; if (rt_stack_brief) rt_stack_brief((unsigned)r[27], st, sizeof st);
                fprintf(df, "    pilha:%s\n", st);
            }
            if (w[0] && getenv("ATV_XL_REGS")) {
                const unsigned long long *r = ((ucontext_t *)uc)->uc_mcontext.regs;
                for (int i = 0; i < 31; i++) fprintf(df, "    x%d=%llx%s", i, r[i], i % 4 == 3 ? "\n" : "");
                fprintf(df, "\n");
            }
        }
#endif
        void *v[48]; struct bt b = { v, 0, 48 };
        _Unwind_Backtrace(bt_cb, &b);
        for (int i = 0; i < b.n; i++) {
            Dl_info inf;
            if (dladdr(v[i], &inf) && inf.dli_sname)
                fprintf(df, "    %s+0x%lx\n", inf.dli_sname, (unsigned long)((char *)v[i] - (char *)inf.dli_saddr));
            else if (dladdr(v[i], &inf) && inf.dli_fname)
                fprintf(df, "    %s+0x%lx\n", strrchr(inf.dli_fname, '/') ? strrchr(inf.dli_fname, '/') + 1 : inf.dli_fname,
                        (unsigned long)((char *)v[i] - (char *)inf.dli_fbase));
            else fprintf(df, "    %p\n", v[i]);
        }
        fflush(df);
    }
    raise(sig);
}
