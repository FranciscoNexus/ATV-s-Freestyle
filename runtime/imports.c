/* Implementações das funções do Windows e do CRT usadas pelo Pure.exe.
   Cada função lê os argumentos da pilha do convidado e devolve em eax. */
#define _GNU_SOURCE
#include <stdatomic.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "voz.h"
#include "gemeos.h"
#include "rt.h"
#include "diag.h"
#include "net.h"
#include "x86ops.h"

typedef struct { const char *dll, *name; ImpFn fn; uint32_t data; } Import;

static Import imps[MAX_IMPORTS];
static uint32_t nimps;
static int trace_imports, impstat_from = -1;
int g_trace;

/* ---------- utilidades ---------- */

/* tempo em que o jogo ficou congelado pelo Start (d3d9_dxvk.cpp): o relógio do
   jogo não anda enquanto a tela está congelada */
volatile uint64_t g_pause_ns;
/* Redesenho com o menu lateral aberto (d3d9_dxvk.cpp, start_freeze): o jogo é
   solto por dois quadros para mostrar a opção trocada. Nesse tempo o relógio
   dele anda a 1/8 da velocidade, para a corrida quase não sair do lugar.
   g_slow_t0 = início do trecho lento (0 = velocidade normal); g_clk_seq fica
   ímpar enquanto os dois valores mudam, para ninguém ler um par misturado. */
static volatile uint64_t g_slow_t0;
static volatile uint32_t g_clk_seq;
static uint64_t slow_extra(uint64_t real, uint64_t t0) { return t0 && real > t0 ? (real - t0) / 8 * 7 : 0; }
/* tempo a descontar do relógio real no instante "real" */
static uint64_t pause_at(uint64_t real) {
    for (;;) {
        uint32_t a = __atomic_load_n(&g_clk_seq, __ATOMIC_ACQUIRE);
        uint64_t p = __atomic_load_n(&g_pause_ns, __ATOMIC_ACQUIRE), t0 = __atomic_load_n(&g_slow_t0, __ATOMIC_ACQUIRE);
        if (!(a & 1) && a == __atomic_load_n(&g_clk_seq, __ATOMIC_ACQUIRE)) return p + slow_extra(real, t0);
    }
}
/* fim do congelamento: desconta "add" ns e, com slow=1, começa o trecho lento;
   slow=0 encerra o trecho lento que houver. Só a thread que desenha chama. */
void rt_clock_resume(uint64_t add, int slow) {
    uint64_t t = rt_mono_ns();
    __atomic_add_fetch(&g_clk_seq, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_pause_ns, g_pause_ns + add + slow_extra(t, g_slow_t0), __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_slow_t0, slow ? t : 0, __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&g_clk_seq, 1, __ATOMIC_SEQ_CST);
}
static uint64_t now_ns(void) { uint64_t r = rt_mono_ns(); return r - pause_at(r); }
uint64_t rt_game_ns(void) { return now_ns(); }
static uint32_t guest_strdup(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1, p = rt_malloc(n);
    memcpy(M + p, s, n);
    return p;
}
static uint32_t last_error;
static __thread CPU *cur_cpu;
CPU *rt_cur_cpu(void) { return cur_cpu; }

/* ---------- caminhos ---------- */

static char game_dir[4096], user_dir[4096];
void rt_set_game_dir(const char *dir) {
    snprintf(game_dir, sizeof game_dir, "%s", dir);
    const char *u = getenv("ATV_USER_DIR");
    snprintf(user_dir, sizeof user_dir, "%s", u ? u : "./userdata");
    mkdir(user_dir, 0755);
    trace_imports = getenv("ATV_TRACE") ? atoi(getenv("ATV_TRACE")) : 0;
    if (getenv("ATV_IMPSTAT_FROM")) impstat_from = atoi(getenv("ATV_IMPSTAT_FROM"));
    g_trace = trace_imports;
}

/* Resolve um componente sem diferenciar maiúsculas (NTFS não diferencia). */
static void ci_join(char *out, size_t n, const char *comp) {
    char trial[4096];
    snprintf(trial, sizeof trial, "%s/%s", out, comp);
    struct stat st;
    if (stat(trial, &st) == 0) { snprintf(out, n, "%s", trial); return; }
    DIR *d = opendir(*out ? out : ".");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (strcasecmp(e->d_name, comp) == 0) {
                snprintf(trial, sizeof trial, "%s/%s", out, e->d_name);
                closedir(d);
                snprintf(out, n, "%s", trial);
                return;
            }
        }
        closedir(d);
    }
    snprintf(out, n, "%s", trial);
}

/* Converte um caminho do Windows para o host. C:\Pure -> pasta do jogo,
   C:\Users\Player -> pasta de dados do usuário (saves e configurações). */
int rt_pad_style(void);
int rt_gfx_patch(const char *src, const char *cache_dir, int style, char *out, size_t n);
int rt_tex_patch(const char *src, const char *cache_dir, int style, char *out, size_t n);
static void map_path_ex(const char *win, char *out, size_t n, int reading) {
    char p[4096];
    snprintf(p, sizeof p, "%s", win);
    for (char *q = p; *q; q++) if (*q == '\\') *q = '/';
    const char *rest = p;
    const char *root = game_dir;
    if (strncasecmp(rest, "C:/Users/Player", 15) == 0) { root = user_dir; rest += 15; }
    else if (strncasecmp(rest, "C:/Pure", 7) == 0) rest += 7;
    else if (rest[0] && rest[1] == ':') rest += 2;
    snprintf(out, n, "%s", root);
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", rest);
    for (char *tok = strtok(buf, "/"); tok; tok = strtok(NULL, "/")) {
        if (!strcmp(tok, ".")) continue;
        ci_join(out, n, tok);
    }
    /* só para ler: gravar ou apagar nunca pode cair em outro arquivo do jogo */
    if (reading && root == game_dir && *rest && access(out, F_OK) != 0) {
        char alt[4096];
        if (rt_twin(game_dir, rest, alt, sizeof alt) || rt_empty_template(rest, user_dir, alt, sizeof alt)) snprintf(out, n, "%s", alt);
    }
    /* estilo de botões (ATV_PAD_STYLE): as telas Flash do PC "X_PC.gfx" têm
       irmãs "X_XBOX.gfx" / "X_PS.gfx" com a arte dos controles */
    size_t L = strlen(out);
    int style = rt_pad_style();
    if (style && L > 7 && !strcasecmp(out + L - 7, "_PC.gfx")) {
        char alt[4096];
        snprintf(alt, sizeof alt, "%.*s_%s.gfx", (int)(L - 7), out, style == 1 ? "XBOX" : "PS");
        if (access(alt, R_OK) == 0) snprintf(out, n, "%s", alt);
    }
    if (L > 9 && !strcasecmp(out + L - 9, ".textures")) {
        char alt[4096];
        if (rt_tex_patch(out, user_dir, style, alt, sizeof alt)) snprintf(out, n, "%s", alt);
    }
    if (L > 4 && (!strcasecmp(out + L - 4, ".gfx") || !strcasecmp(out + L - 4, ".dct"))) {
        char alt[4096];
        if (rt_gfx_patch(out, user_dir, style, alt, sizeof alt)) snprintf(out, n, "%s", alt);
    }
}
static void map_path(const char *win, char *out, size_t n) { map_path_ex(win, out, n, 1); }
static void map_path_w(const char *win, char *out, size_t n) { map_path_ex(win, out, n, 0); }

/* 0 = PC (teclas), 1 = Xbox, 2 = PlayStation */
int rt_pad_style(void) {
    /* lido a cada vez: o menu lateral do APK pode trocar durante o jogo */
    const char *e = getenv("ATV_PAD_STYLE");
    if (e && (!strcasecmp(e, "xbox") || !strcmp(e, "1"))) return 1;
    if (e && (!strncasecmp(e, "ps", 2) || !strcmp(e, "2"))) return 2;
    return 0;
}

/* ---------- handles ---------- */

enum { H_FREE, H_FILE, H_EVENT, H_MUTEX, H_SEM, H_THREAD, H_FIND, H_MAP };
typedef struct {
    int type;
    FILE *f;
    int voz; int64_t vpos;   /* arquivo das falas, lido por voz.c */
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int signaled, manual, count, max;
    int waiters; /* threads dormindo em cv (com mu): sem ninguém, quem libera não chama o sistema */
    pthread_t th;
    uint32_t exit_code;
    DIR *dir; char pattern[256], dirpath[4096];
    int owner_tid, recursion;
    int closed; /* thread: CloseHandle já chamado */
} Handle;

#define MAX_HANDLES 4096
static Handle handles[MAX_HANDLES];
static pthread_mutex_t hmu = PTHREAD_MUTEX_INITIALIZER;

static uint32_t h_new(int type) {
    pthread_mutex_lock(&hmu);
    for (uint32_t i = 1; i < MAX_HANDLES; i++) {
        if (handles[i].type == H_FREE) {
            memset(&handles[i], 0, sizeof handles[i]);
            handles[i].type = type;
            pthread_mutex_init(&handles[i].mu, NULL);
            pthread_cond_init(&handles[i].cv, NULL);
            pthread_mutex_unlock(&hmu);
            return i * 4 + 0x100;
        }
    }
    pthread_mutex_unlock(&hmu);
    fprintf(stderr, "[rt] handles esgotados\n");
    exit(6);
}
static Handle *h_get(uint32_t h) {
    if (h < 0x100 || (h - 0x100) % 4) return NULL;
    uint32_t i = (h - 0x100) / 4;
    if (i >= MAX_HANDLES || handles[i].type == H_FREE) return NULL;
    return &handles[i];
}

/* espera um objeto; timeout em ms (0xFFFFFFFF = infinito). 0 = ok, 0x102 = timeout */
static inline void h_wake(Handle *h) { if (h->waiters) pthread_cond_broadcast(&h->cv); }   /* com h->mu */
/* A thread que desenha espera pedaços curtos de trabalho das auxiliares; dormir
   e acordar custa mais que o próprio pedaço. Antes de dormir, ela olha o
   objeto por até 60 us sem pegar a trava. Só ela: as outras dormem direto. */
static void h_spin(const Handle *h, int tid) {
    int t = h->type;
    const int *w = t == H_EVENT || t == H_THREAD ? &h->signaled : t == H_SEM ? &h->count : t == H_MUTEX ? &h->owner_tid : NULL;
    if (!w) return;
    uint64_t end = 0;
    for (unsigned i = 0;; i++) {
#ifdef __aarch64__
        /* O núcleo fica parado (wfe) até alguém escrever nesse endereço, em vez
           de girar gastando energia. Se ninguém escrever, o relógio do sistema
           o acorda a cada 0,1 ms e o prazo abaixo é conferido. */
        int v; __asm__ volatile("ldxr %w0, %1" : "=r"(v) : "Q"(*w));
#else
        int v = __atomic_load_n(w, __ATOMIC_RELAXED);
#endif
        if (t == H_MUTEX ? v == 0 || v == tid : v > 0) return;
        uint64_t n = rt_mono_ns();
        if (!end) end = n + 60000; else if (n >= end) return;
#ifdef __aarch64__
        __asm__ volatile("wfe");
#endif
    }
}
static uint32_t h_wait(Handle *h, uint32_t ms, int tid) {
    struct timespec dl; int have_dl = 0;
    pthread_mutex_lock(&h->mu);
    uint32_t r = 0;
    for (;;) {
        int ready = 0;
        if (h->type == H_EVENT || h->type == H_THREAD) ready = h->signaled;
        else if (h->type == H_SEM) ready = h->count > 0;
        else if (h->type == H_MUTEX) ready = h->owner_tid == 0 || h->owner_tid == tid;
        else ready = 1;
        if (ready) {
            if (h->type == H_EVENT && !h->manual) h->signaled = 0;
            if (h->type == H_SEM) h->count--;
            if (h->type == H_MUTEX) { h->owner_tid = tid; h->recursion++; }
            break;
        }
        if (ms == 0) { r = 0x102; break; }
        if (ms != 0xFFFFFFFFu && !have_dl) {   /* o prazo só é calculado se for mesmo dormir */
            have_dl = 1;
            clock_gettime(CLOCK_REALTIME, &dl);
            uint64_t ns = (uint64_t)dl.tv_nsec + (uint64_t)(ms % 1000) * 1000000ull;
            dl.tv_sec += ms / 1000 + (time_t)(ns / 1000000000ull);
            dl.tv_nsec = (long)(ns % 1000000000ull);
        }
        h->waiters++;
        int e = ms == 0xFFFFFFFFu ? pthread_cond_wait(&h->cv, &h->mu) : pthread_cond_timedwait(&h->cv, &h->mu, &dl);
        h->waiters--;
        if (e == ETIMEDOUT) ms = 0;   /* confere uma última vez: pode ter sido liberado junto com o fim do prazo */
    }
    pthread_mutex_unlock(&h->mu);
    return r;
}

/* ---------- formatação estilo printf com argumentos do convidado ---------- */

static int guest_vformat(char *out, size_t n, const char *fmt, uint32_t ap) {
    size_t o = 0;
    char spec[64], tmp[1024];
#define PUT(s) do { const char *_s = (s); size_t _l = strlen(_s); \
        if (o + _l >= n) _l = n > o + 1 ? n - o - 1 : 0; memcpy(out + o, _s, _l); o += _l; } while (0)
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { if (o + 1 < n) out[o++] = *p; continue; }
        const char *s = p++;
        if (*p == '%') { if (o + 1 < n) out[o++] = '%'; continue; }
        int k = 0;
        spec[k++] = '%';
        while (strchr("-+ #0", *p)) spec[k++] = *p++;
        if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int32_t)RD32(ap)); ap += 4; p++; }
        while (isdigit((unsigned char)*p)) spec[k++] = *p++;
        if (*p == '.') {
            spec[k++] = *p++;
            if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int32_t)RD32(ap)); ap += 4; p++; }
            while (isdigit((unsigned char)*p)) spec[k++] = *p++;
        }
        int is64 = 0, wide = 0;
        for (;;) {
            if (*p == 'l') { p++; if (*p == 'l') { is64 = 1; p++; } else wide = 1; }
            else if (*p == 'h') p++;
            else if (!strncmp(p, "I64", 3)) { is64 = 1; p += 3; }
            else if (*p == 'I') p++;
            else break;
        }
        char conv = *p;
        if (!conv) { (void)s; break; }
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'c':
            if (is64) {
                spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0;
                snprintf(tmp, sizeof tmp, spec, (long long)RD64(ap)); ap += 8;
            } else {
                spec[k++] = conv; spec[k] = 0;
                if (conv == 'd' || conv == 'i') snprintf(tmp, sizeof tmp, spec, (int32_t)RD32(ap));
                else snprintf(tmp, sizeof tmp, spec, RD32(ap));
                ap += 4;
            }
            PUT(tmp); break;
        case 'p':
            snprintf(tmp, sizeof tmp, "%08X", RD32(ap)); ap += 4; PUT(tmp); break;
        case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': {
            double d; memcpy(&d, M + ap, 8); ap += 8;
            spec[k++] = conv; spec[k] = 0;
            snprintf(tmp, sizeof tmp, spec, d); PUT(tmp); break;
        }
        case 's': case 'S': {
            uint32_t a = RD32(ap); ap += 4;
            char sbuf[1024];
            if (!a) snprintf(sbuf, sizeof sbuf, "(null)");
            else if (wide || conv == 'S') {
                size_t i = 0; for (; i + 1 < sizeof sbuf && RD16(a + 2 * i); i++) sbuf[i] = (char)RD16(a + 2 * i);
                sbuf[i] = 0;
            } else snprintf(sbuf, sizeof sbuf, "%s", STR(a));
            spec[k++] = 's'; spec[k] = 0;
            snprintf(tmp, sizeof tmp, spec, sbuf); PUT(tmp); break;
        }
        default:
            fprintf(stderr, "[rt] formato não suportado %%%c\n", conv);
        }
    }
    if (n) out[o < n ? o : n - 1] = 0;
    return (int)o;
#undef PUT
}

/* ---------- KERNEL32 ---------- */

static void k_GetLastError(CPU *c) { RET_STD(0, last_error); }
static void k_GetCurrentProcessId(CPU *c) { RET_STD(0, 1000); }
static void k_GetCurrentThreadId(CPU *c) { RET_STD(0, (uint32_t)c->thread_id * 4); }
static void k_GetCurrentProcess(CPU *c) { RET_STD(0, 0xFFFFFFFFu); }
static void k_GetCurrentThread(CPU *c) { RET_STD(0, 0xFFFFFFFEu); }
static void k_GetTickCount(CPU *c) { RET_STD(0, (uint32_t)(now_ns() / 1000000ull)); }
static void w_timeGetTime(CPU *c) { RET_STD(0, (uint32_t)(now_ns() / 1000000ull)); }
/* o jogo lê o relógio de alta precisão muitas vezes por quadro (cronômetros
   internos): no ARM64 lê direto o contador do processador (cntvct_el0, sem
   chamar o sistema), que é monotônico e tem frequência fixa (cntfrq_el0) */
#if defined(__aarch64__)
static uint64_t cnt_freq(void) { static uint64_t f; if (!f) __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f; }
static void k_QueryPerformanceCounter(CPU *c) {
    uint64_t v; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    /* tempo congelado pelo menu não conta */
    uint64_t p = g_slow_t0 ? pause_at(rt_mono_ns()) : g_pause_ns;
    if (p) v -= (uint64_t)((unsigned __int128)p * cnt_freq() / 1000000000u);
    WR64(ARG(0), v); RET_STD(1, 1);
}
static void k_QueryPerformanceFrequency(CPU *c) { WR64(ARG(0), cnt_freq()); RET_STD(1, 1); }
#else
static void k_QueryPerformanceCounter(CPU *c) { WR64(ARG(0), now_ns() / 100ull); RET_STD(1, 1); }
static void k_QueryPerformanceFrequency(CPU *c) { WR64(ARG(0), 10000000ull); RET_STD(1, 1); }
#endif
static void k_GetSystemTimeAsFileTime(CPU *c) {
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    uint64_t ft = ((uint64_t)ts.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)ts.tv_nsec / 100;
    WR64(ARG(0), ft); RET_STD(1, 0);
}
static void k_GetLocalTime(CPU *c) {
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    uint32_t a = ARG(0);
    WR16(a, tm.tm_year + 1900); WR16(a + 2, tm.tm_mon + 1); WR16(a + 4, tm.tm_wday);
    WR16(a + 6, tm.tm_mday); WR16(a + 8, tm.tm_hour); WR16(a + 10, tm.tm_min);
    WR16(a + 12, tm.tm_sec); WR16(a + 14, 0);
    RET_STD(1, 0);
}
static void k_GetTimeZoneInformation(CPU *c) { memset(M + ARG(0), 0, 172); RET_STD(1, 0); }
static void k_GetStartupInfoA(CPU *c) { memset(M + ARG(0), 0, 68); WR32(ARG(0), 68); RET_STD(1, 0); }
static void k_GetVersionExA(CPU *c) {
    uint32_t a = ARG(0);
    WR32(a + 4, 5); WR32(a + 8, 1); WR32(a + 12, 2600); WR32(a + 16, 2);
    strcpy(STR(a + 20), "Service Pack 3");
    RET_STD(1, 1);
}
static void k_GetSystemInfo(CPU *c) {
    uint32_t a = ARG(0); memset(M + a, 0, 36);
    WR32(a + 4, 0x1000); WR32(a + 8, 0x10000); WR32(a + 12, 0x7FFEFFFF);
    WR32(a + 16, 0xF); WR32(a + 20, 4); WR32(a + 24, 586); WR32(a + 28, 0x10000);
    RET_STD(1, 0);
}
static void k_IsDebuggerPresent(CPU *c) { RET_STD(0, 0); }
static void k_SetErrorMode(CPU *c) { RET_STD(1, 0); }
static void k_SetUnhandledExceptionFilter(CPU *c) { RET_STD(1, 0); }
static void k_OutputDebugStringA(CPU *c) {
    if (trace_imports) fprintf(stderr, "[debug] %s", STR(ARG(0)));
    static int n; char m[300]; snprintf(m, sizeof m, "%s", STR(ARG(0)));
    size_t l = strlen(m); while (l && (m[l - 1] == '\n' || m[l - 1] == '\r')) m[--l] = 0;
    if (n < 6000 && l) { n++; diag("debug", "%s", m); }
    RET_STD(1, 0);
}
static void k_Sleep(CPU *c) { uint32_t ms = ARG(0); uint64_t t0 = c->wait_main ? rt_mono_ns() : 0; if (ms) usleep(ms * 1000u); else sched_yield(); if (t0) RT_WAIT_ADD(RT_W_SLEEP, rt_mono_ns() - t0); RET_STD(1, 0); }
static void k_InterlockedIncrement(CPU *c) { RET_STD(1, __atomic_add_fetch(APTR(uint32_t, ARG(0)), 1, __ATOMIC_SEQ_CST)); }
static void k_InterlockedDecrement(CPU *c) { RET_STD(1, __atomic_sub_fetch(APTR(uint32_t, ARG(0)), 1, __ATOMIC_SEQ_CST)); }
static void k_InterlockedExchange(CPU *c) { RET_STD(2, __atomic_exchange_n(APTR(uint32_t, ARG(0)), ARG(1), __ATOMIC_SEQ_CST)); }
static void k_InterlockedExchangeAdd(CPU *c) { RET_STD(2, __atomic_fetch_add(APTR(uint32_t, ARG(0)), ARG(1), __ATOMIC_SEQ_CST)); }
static void k_InterlockedCompareExchange(CPU *c) {
    uint32_t exp = ARG(2);
    __atomic_compare_exchange_n(APTR(uint32_t, ARG(0)), &exp, ARG(1), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    RET_STD(3, exp);
}
static void k_VirtualAlloc(CPU *c) {
    uint32_t addr = ARG(0), size = ARG(1);
    if (addr) { RET_STD(4, addr); return; } /* reserva já é comprometida */
    RET_STD(4, rt_valloc(size));
}
void rt_vfree(uint32_t a);
/* VirtualFree(addr, size, tipo): MEM_RELEASE (0x8000) devolve a região */
static void k_VirtualFree(CPU *c) { if (ARG(2) & 0x8000u) rt_vfree(ARG(0)); RET_STD(3, 1); }
static void k_LocalFree(CPU *c) { rt_free_note(c, ARG(0)); rt_free(ARG(0)); RET_STD(1, 0); }

/* seções críticas: o índice do mutex do host fica guardado no próprio CRITICAL_SECTION */
#define MAX_CS 65536
static pthread_mutex_t cs_mu[MAX_CS];
static uint32_t ncs = 1, cs_free[MAX_CS], ncs_free, cs_free_h;   /* fila: a vaga mais antiga volta primeiro */
static pthread_mutex_t cs_alloc = PTHREAD_MUTEX_INITIALIZER;
/* reserva: se as vagas acabarem, todos os CS restantes dividem este mutex
   (mais lento, mas a exclusão continua valendo) */
static pthread_mutex_t cs_spare = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
uint32_t rt_cs_count(void) { return ncs - 1 - ncs_free; }
static pthread_mutex_t *cs_get(uint32_t a) {
    uint32_t id = RD32(a + 20);
    if (id == 0 || id >= MAX_CS || RD32(a) != 0xC5C5C5C5u) {
        pthread_mutex_lock(&cs_alloc);
        id = RD32(a + 20);
        if (id == 0 || id >= MAX_CS || RD32(a) != 0xC5C5C5C5u) {
            /* reusa só depois de 256 outras liberações: uma thread que acabou de ler
               a vaga antiga não cai na trava de outro objeto */
            if (ncs_free > 256) { id = cs_free[cs_free_h]; cs_free_h = (cs_free_h + 1) % MAX_CS; ncs_free--; }
            else if (ncs < MAX_CS) {
                id = ncs++;
                pthread_mutexattr_t at; pthread_mutexattr_init(&at);
                pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
                pthread_mutex_init(&cs_mu[id], &at);
            } else {
                id = MAX_CS; /* sem vaga: usa o mutex reserva */
                if (diag_once("cs_cheio")) diag("sync", "seções críticas esgotadas (%u); usando mutex compartilhado", MAX_CS);
            }
            WR32(a, 0xC5C5C5C5u); WR32(a + 20, id);
        }
        pthread_mutex_unlock(&cs_alloc);
    }
    return id < MAX_CS ? &cs_mu[id] : &cs_spare;
}
static void k_InitializeCriticalSection(CPU *c) { WR32(ARG(0), 0); WR32(ARG(0) + 20, 0); cs_get(ARG(0)); RET_STD(1, 0); }
/* Trava ocupada por outra thread: na thread que desenha, mede a espera e
   guarda as 4 travas que mais seguraram (endereço -> tempo) para o diag */
static uint32_t cs_top_a[4]; static uint64_t cs_top_ns[4];
void rt_cs_top(char *out, size_t n) {
    size_t k = 0; out[0] = 0;
    for (int i = 0; i < 4 && k < n; i++) if (cs_top_a[i])
        k += (size_t)snprintf(out + k, n - k, "%s%08x %.1f ms", k ? ", " : "", cs_top_a[i], cs_top_ns[i] / 1e6);
    memset(cs_top_a, 0, sizeof cs_top_a); memset(cs_top_ns, 0, sizeof cs_top_ns);
}
static void k_EnterCriticalSection(CPU *c) {
    pthread_mutex_t *m = cs_get(ARG(0));
    if (c->wait_main && pthread_mutex_trylock(m) != 0) {
        uint64_t t0 = rt_mono_ns(); pthread_mutex_lock(m); uint64_t d = rt_mono_ns() - t0;
        RT_WAIT_ADD(RT_W_CS, d);
        uint32_t a = ARG(0); int j = -1, lo = 0;
        for (int i = 0; i < 4; i++) { if (cs_top_a[i] == a) { j = i; break; } if (cs_top_ns[i] < cs_top_ns[lo]) lo = i; }
        if (j < 0) { j = lo; cs_top_a[j] = a; cs_top_ns[j] = 0; }
        cs_top_ns[j] += d;
    } else if (!c->wait_main) pthread_mutex_lock(m);
    RET_STD(1, 0);
}
static void k_LeaveCriticalSection(CPU *c) { pthread_mutex_unlock(cs_get(ARG(0))); RET_STD(1, 0); }
/* DeleteCriticalSection devolve a vaga (antes vazava: depois de 8192 seções
   o índice passava do fim da tabela e cada Enter criava um mutex novo) */
static void k_DeleteCriticalSection(CPU *c) {
    uint32_t a = ARG(0), id = RD32(a + 20);
    if (RD32(a) == 0xC5C5C5C5u && id > 0 && id < MAX_CS) {
        pthread_mutex_lock(&cs_alloc);
        if (RD32(a) == 0xC5C5C5C5u && RD32(a + 20) == id && ncs_free < MAX_CS) {
            /* trava ainda presa por outra thread: não devolve a vaga (fica perdida) */
            if (pthread_mutex_trylock(&cs_mu[id]) == 0) {
                pthread_mutex_unlock(&cs_mu[id]);
                cs_free[(cs_free_h + ncs_free) % MAX_CS] = id; ncs_free++;
            }
            WR32(a, 0); WR32(a + 20, 0);
        }
        pthread_mutex_unlock(&cs_alloc);
    }
    RET_STD(1, 0);
}

/* mapeamento de memória anônimo (o FMOD monta seus semáforos com isso):
   CreateFileMappingA(INVALID_HANDLE_VALUE, sa, prot, tamAlto, tamBaixo, nome) */
static void k_CreateFileMappingA(CPU *c) {
    if (ARG(0) != 0xFFFFFFFFu || ARG(3) != 0 || ARG(4) == 0 || ARG(4) > (64u << 20)) {
        fprintf(stderr, "[rt] CreateFileMappingA sem suporte (arquivo=%08x tam=%u)\n", ARG(0), ARG(4));
        last_error = 5; RET_STD(6, 0); return;
    }
    uint32_t h = h_new(H_MAP), mem = rt_malloc(ARG(4));
    memset(M + mem, 0, ARG(4));
    h_get(h)->exit_code = mem; h_get(h)->max = (int)ARG(4);
    last_error = 0;
    RET_STD(6, h);
}
static void k_MapViewOfFile(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (!h || h->type != H_MAP || ARG(3) >= (uint32_t)h->max) { last_error = 6; RET_STD(5, 0); return; }
    RET_STD(5, h->exit_code + ARG(3));
}
static void k_UnmapViewOfFile(CPU *c) { RET_STD(1, 1); }

static void k_CreateEventA(CPU *c) {
    uint32_t h = h_new(H_EVENT); Handle *e = h_get(h);
    e->manual = ARG(1) != 0; e->signaled = ARG(2) != 0;
    RET_STD(4, h);
}
static void k_SetEvent(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) { pthread_mutex_lock(&h->mu); h->signaled = 1; h_wake(h); pthread_mutex_unlock(&h->mu); }
    RET_STD(1, h != NULL);
}
void rt_set_event(uint32_t hv) {
    Handle *h = h_get(hv);
    if (h) { pthread_mutex_lock(&h->mu); h->signaled = 1; h_wake(h); pthread_mutex_unlock(&h->mu); }
}
static void k_ResetEvent(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) { pthread_mutex_lock(&h->mu); h->signaled = 0; pthread_mutex_unlock(&h->mu); }
    RET_STD(1, h != NULL);
}
/* rede (net.c): o evento está aceso? Consome o aviso se ele for do tipo automático */
int rt_event_ready(uint32_t hv, int tid) { Handle *h = h_get(hv); return h && h_wait(h, 0, tid) == 0; }
static void n_WSACreateEvent(CPU *c) { uint32_t h = h_new(H_EVENT); h_get(h)->manual = 1; RET_STD(0, h); }
static void k_CreateMutexA(CPU *c) {
    uint32_t h = h_new(H_MUTEX); Handle *m = h_get(h);
    if (ARG(1)) { m->owner_tid = c->thread_id; m->recursion = 1; }
    RET_STD(3, h);
}
static void k_ReleaseMutex(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) {
        pthread_mutex_lock(&h->mu);
        uint32_t ra = RD32(c->esp);
        if (h->owner_tid == c->thread_id && --h->recursion == 0) { h->owner_tid = 0; h_wake(h); }
        else if (h->owner_tid && h->owner_tid != c->thread_id && ra >= 0x03300000u && ra < 0x03400000u) {
            /* 0.43: o Bink pausa a thread de leitura pegando o mutex numa thread
               do jogo e o BinkClose solta em outra (o jogo roda os vídeos em
               threads de trabalho que se revezam). No Windows as duas costumam
               ser a mesma; aqui a soltura era ignorada e a thread do Bink ficava
               presa: o BinkClose esperava por ela para sempre (congelou antes do
               vídeo do World Tour na 0.42). Para o Bink, quem solta libera. */
            diag("sync", "Bink soltou mutex de outra thread (dona %d, soltou %d, de %08x)", h->owner_tid, c->thread_id, ra);
            h->owner_tid = 0; h->recursion = 0; h_wake(h);
        }
        pthread_mutex_unlock(&h->mu);
    }
    RET_STD(1, h != NULL);
}
static void k_CreateSemaphoreA(CPU *c) {
    uint32_t h = h_new(H_SEM); Handle *s = h_get(h);
    s->count = (int)ARG(1); s->max = (int)ARG(2);
    RET_STD(4, h);
}
static void k_ReleaseSemaphore(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) {
        pthread_mutex_lock(&h->mu);
        int add = (int)ARG(1);
        if (add <= 0 || (int64_t)h->count + add > (int64_t)h->max) {
            /* como no Windows: passar do máximo falha e não muda a contagem */
            pthread_mutex_unlock(&h->mu);
            if (diag_once("sem_max")) diag("sync", "ReleaseSemaphore passaria do máximo (%d+%d > %d), recusado como no Windows", h->count, add, h->max);
            last_error = 298; RET_STD(3, 0); return;
        }
        if (ARG(2)) WR32(ARG(2), (uint32_t)h->count);
        h->count += add;
        h_wake(h);
        pthread_mutex_unlock(&h->mu);
    }
    RET_STD(3, h != NULL);
}
/* Esperas da thread que desenha por quem chamou (endereço de retorno no
   jogo): as 4 que mais seguraram vão para o diag junto com as travas */
static uint32_t wt_top_a[6], wt_top_c[6], wt_top_n[6]; static uint64_t wt_top_ns[6];
void rt_wait_top(char *out, size_t n) {
    size_t k = 0; out[0] = 0;
    for (int i = 0; i < 6 && k < n; i++) if (wt_top_a[i] && wt_top_ns[i] >= 50000) {
        if (wt_top_c[i]) k += (size_t)snprintf(out + k, n - k, "%s%08x<%08x %.1f ms em %u", k ? ", " : "", wt_top_a[i], wt_top_c[i], wt_top_ns[i] / 1e6, wt_top_n[i]);
        else k += (size_t)snprintf(out + k, n - k, "%s%08x %.1f ms em %u", k ? ", " : "", wt_top_a[i], wt_top_ns[i] / 1e6, wt_top_n[i]);
    }
    memset(wt_top_a, 0, sizeof wt_top_a); memset(wt_top_c, 0, sizeof wt_top_c); memset(wt_top_n, 0, sizeof wt_top_n); memset(wt_top_ns, 0, sizeof wt_top_ns);
}
/* As travas do jogo (0x641b10 leitura/escrita, 0x641bd0 mutex, 0x641c30
   evento) são funções pequenas; o que interessa é quem as chamou. */
static uint32_t wait_caller(CPU *c, uint32_t ra) {
    if (ra == 0x00641b24u || ra == 0x00641b2cu) {
        uint32_t r1 = RD32(c->esp + 28);
        /* 0x6418b0 = espera de condição (avisa, solta o mutex, espera, pega de novo) */
        return r1 == 0x006418cfu ? RD32(c->esp + 40) : r1;
    }
    if (ra == 0x00641c3cu || ra == 0x00641bdbu) return RD32(c->esp + 12);
    if (ra == 0x00641aeeu) return RD32(c->esp + 16);
    return 0;
}
static void wait_add2(uint32_t a, uint32_t cl, uint64_t d) {
    RT_WAIT_ADD(RT_W_WAIT, d);
    int j = -1, lo = 0;
    for (int i = 0; i < 6; i++) { if (wt_top_a[i] == a && wt_top_c[i] == cl) { j = i; break; } if (wt_top_ns[i] < wt_top_ns[lo]) lo = i; }
    if (j < 0) { j = lo; wt_top_a[j] = a; wt_top_c[j] = cl; wt_top_ns[j] = 0; wt_top_n[j] = 0; }
    wt_top_ns[j] += d; wt_top_n[j]++;
}
static void wait_add(uint32_t a, uint64_t d) { wait_add2(a, 0, d); }
static void k_WaitForSingleObject(CPU *c) {
    Handle *h = h_get(ARG(0));
    uint32_t ra = RD32(c->esp);
    uint64_t t0 = c->wait_main && ARG(1) ? rt_mono_ns() : 0;
    uint32_t cl = t0 ? wait_caller(c, ra) : 0;
    if (t0 && h) h_spin(h, c->thread_id);
    uint32_t r = h ? h_wait(h, ARG(1), c->thread_id) : 0xFFFFFFFFu;
    if (t0) wait_add2(ra, cl, rt_mono_ns() - t0);
    RET_STD(2, r);
}
static void k_WaitForMultipleObjects_(CPU *c);
static void k_WaitForMultipleObjects(CPU *c) {
    uint32_t ra = RD32(c->esp);
    uint64_t t0 = c->wait_main && ARG(3) ? rt_mono_ns() : 0;
    k_WaitForMultipleObjects_(c);
    if (t0) wait_add(ra, rt_mono_ns() - t0);
}
static void k_WaitForMultipleObjects_(CPU *c) {
    uint32_t n = ARG(0), arr = ARG(1), all = ARG(2), ms = ARG(3);
    uint64_t end = now_ns() + (uint64_t)ms * 1000000ull;
    for (;;) {
        uint32_t ready = 0, first = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < n; i++) {
            Handle *h = h_get(RD32(arr + 4 * i));
            if (h && h_wait(h, 0, c->thread_id) == 0) { ready++; if (first == 0xFFFFFFFFu) first = i; if (!all) break; }
        }
        if ((!all && ready) || (all && ready == n)) { RET_STD(4, all ? 0 : first); return; }
        if (ms != 0xFFFFFFFFu && now_ns() >= end) { RET_STD(4, 0x102); return; }
        usleep(500);
    }
}
static void k_CloseHandle(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) {
        if (h->type == H_FILE && h->f) fclose(h->f);
        if (h->type == H_FIND && h->dir) closedir(h->dir);
        if (h->type != H_THREAD) h->type = H_FREE;
        else {
            pthread_mutex_lock(&h->mu);
            int done = h->signaled; h->closed = 1;
            pthread_mutex_unlock(&h->mu);
            if (done) h->type = H_FREE; /* a thread já terminou: libera a vaga */
        }
    }
    RET_STD(1, 1);
}

/* threads */
typedef struct { CPU *c; uint32_t fn, arg; Handle *h; } ThreadStart;
static __thread Handle *cur_thread_h;
static __thread ThreadStart *cur_ts;
static __thread uint32_t wd_fn;
static void wd_leave(CPU *c);
/* mutexes que a thread ainda segurava ficam "abandonados": no Windows a próxima
   espera recebe o mutex; aqui soltamos para ninguém travar */
static void release_abandoned(int tid) {
    for (uint32_t i = 1; i < MAX_HANDLES; i++) {
        Handle *m = &handles[i];
        if (m->type != H_MUTEX || m->owner_tid != tid) continue;
        pthread_mutex_lock(&m->mu);
        if (m->type == H_MUTEX && m->owner_tid == tid) {
            m->owner_tid = 0; m->recursion = 0; h_wake(m);
            diag("sync", "thread %d terminou segurando um mutex; liberado", tid);
        }
        pthread_mutex_unlock(&m->mu);
    }
}
/* última coisa que uma thread do jogo faz, depois de avisar que terminou */
static void thread_release(void) {
    ThreadStart *ts = cur_ts;
    if (!ts) return;
    cur_ts = NULL; cur_cpu = NULL;
    rt_cpu_done(ts->c); free(ts->c); free(ts);
}
extern void perf_game_thread(int on) __attribute__((weak));
static void thread_finish(Handle *h, uint32_t code) {
    if (perf_game_thread) perf_game_thread(0);
    wd_leave(cur_cpu);
    if (cur_cpu) release_abandoned(cur_cpu->thread_id);
    if (!h) return;
    pthread_mutex_lock(&h->mu);
    h->exit_code = code; h->signaled = 1;
    int closed = h->closed;
    h_wake(h);
    pthread_mutex_unlock(&h->mu);
    if (closed) h->type = H_FREE; /* o jogo já fechou o handle: libera a vaga */
}
/* ExitThread/_endthreadex: marca a thread como terminada e sai dela */
static void k_ExitThread(CPU *c) {
    if (!cur_thread_h) { fprintf(stderr, "[rt] ExitThread na thread principal\n"); exit((int)ARG(0)); }
    thread_finish(cur_thread_h, ARG(0));
    thread_release();
    pthread_exit(NULL);
}
static void *thread_main(void *p) {
    ThreadStart *ts = p;
    cur_cpu = ts->c;
    cur_thread_h = ts->h; cur_ts = ts;
    wd_fn = ts->fn;
    if (perf_game_thread && ts->fn < 0x03000000u) perf_game_thread(1);   /* auxiliar do jogo (não do FMOD) */
    uint32_t args[1] = { ts->arg };
    uint32_t r = rt_guest_call(ts->c, ts->fn, 1, args);
    thread_finish(ts->h, r);
    thread_release();
    return NULL;
}
static uint32_t spawn(uint32_t fn, uint32_t arg, uint32_t stack, uint32_t tid_out) {
    uint32_t h = h_new(H_THREAD);
    ThreadStart *ts = calloc(1, sizeof *ts);
    ts->c = calloc(1, sizeof(CPU));
    rt_cpu_init(ts->c, stack ? (stack < (1u << 20) ? 1u << 20 : stack) : (1u << 20));
    ts->fn = fn; ts->arg = arg; ts->h = h_get(h);
    if (tid_out) WR32(tid_out, (uint32_t)ts->c->thread_id * 4);
    if (trace_imports) fprintf(stderr, "[rt] nova thread fn=0x%08x\n", fn);
    pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); /* ninguém faz join: libera a pilha do host ao sair */
    pthread_attr_setstacksize(&at, 8u << 20);
    int e = pthread_create(&ts->h->th, &at, thread_main, ts);
    pthread_attr_destroy(&at);
    if (e) {
        diag("falha", "não consegui criar a thread fn=0x%08x (erro %d)", fn, e);
        ts->h->signaled = 1; rt_cpu_done(ts->c); free(ts->c); free(ts); /* a espera por ela não trava */
        last_error = 8; return 0;
    }
    return h;
}
static void k_CreateThread(CPU *c) { RET_STD(6, spawn(ARG(2), ARG(3), ARG(1), ARG(5))); }
static void c__beginthreadex(CPU *c) { RET_C(spawn(ARG(2), ARG(3), ARG(1), ARG(5))); }
static void k_GetExitCodeThread(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (h) WR32(ARG(1), h->signaled ? h->exit_code : 259);
    RET_STD(2, h != NULL);
}
static void k_ResumeThread(CPU *c) { RET_STD(1, 1); }
static void k_SuspendThread(CPU *c) { RET_STD(1, 0); }
static void k_SetThreadPriority(CPU *c) { RET_STD(2, 1); }
static void k_SetThreadAffinityMask(CPU *c) { RET_STD(2, 1); }
static void k_TerminateProcess(CPU *c) { fprintf(stderr, "[rt] TerminateProcess(%u)\n", ARG(1)); fflush(NULL); _exit((int)ARG(1)); }

/* arquivos */
/* anota a primeira vez que o jogo abre cada arquivo, com o tamanho (arquivo trocado ou incompleto) */
static void log_opened(const char *path, FILE *f, const char *mode) {
    static uint32_t seen[8192]; static unsigned n;   /* só os hashes; 0 = vazio */
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    uint32_t h = 2166136261u;
    for (const char *p = path; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    if (!h) h = 1;
    pthread_mutex_lock(&mu);
    uint32_t i = h & 8191;
    while (seen[i] && seen[i] != h) i = (i + 1) & 8191;
    int novo = !seen[i] && n < 6000;
    if (novo) { seen[i] = h; n++; }
    pthread_mutex_unlock(&mu);
    if (!novo) return;
    struct stat st;
    long long sz = fstat(fileno(f), &st) ? -1 : (long long)st.st_size;
    diag("arquivo", "abriu: %s (%lld bytes%s)", path, sz, mode[0] == 'r' && mode[1] == 'b' ? "" : ", para gravar");
}
static void k_CreateFileA(CPU *c) {
    uint32_t access = ARG(1), disp = ARG(4);
    char path[4096]; map_path_ex(STR(ARG(0)), path, sizeof path, !(access & 0x40000000u));
    const char *mode = "rb";
    if (access & 0x40000000u) mode = (disp == 2 || disp == 1) ? "w+b" : (disp == 4 ? "a+b" : "r+b");
    FILE *f = fopen(path, mode);
    if (!f && (access & 0x40000000u) && (disp == 4 || disp == 3)) f = fopen(path, "w+b");
    if (trace_imports) fprintf(stderr, "[rt] CreateFileA %s -> %s\n", STR(ARG(0)), f ? "ok" : "falhou");
    if (!f) {
        if (diag_once(STR(ARG(0)))) diag("arquivo", "CreateFile não achou: %s (%s)", STR(ARG(0)), path);
        last_error = 2; RET_STD(7, 0xFFFFFFFFu); return;
    }
    log_opened(path, f, mode);
    uint32_t h = h_new(H_FILE); h_get(h)->f = f; h_get(h)->vpos = 0;
    h_get(h)->voz = !(access & 0x40000000u) && voz_open(path, f);
    RET_STD(7, h);
}
/* ReadFile/WriteFile: com OVERLAPPED, a posição vem de Offset/OffsetHigh da
   estrutura (o jogo avança ela sozinho, sem SetFilePointer) e o hEvent é
   sinalizado ao terminar. O mutex do handle protege busca+leitura entre threads. */
static size_t file_io(CPU *c, int wr) {
    Handle *h = h_get(ARG(0));
    if (!h) return (size_t)-1;
    uint32_t ov = ARG(4);
    if (!h->f) { if (ARG(3)) WR32(ARG(3), 0); return 0; }
    uint64_t dt0 = c->wait_main ? rt_mono_ns() : 0;
    pthread_mutex_lock(&h->mu);
    int64_t vat = ov ? (int64_t)(((uint64_t)RD32(ov + 12) << 32) | RD32(ov + 8)) : h->vpos;
    if (h->voz) { }
    else if (ov) fseeko(h->f, (off_t)(((uint64_t)RD32(ov + 12) << 32) | RD32(ov + 8)), SEEK_SET);
    else if (wr) fseeko(h->f, 0, SEEK_CUR); /* troca leitura->escrita no mesmo FILE */
    if (!wr) rt_page_open(ARG(1), ARG(2));
    size_t n = h->voz ? (wr ? 0 : voz_read(h->f, vat, M + ARG(1), ARG(2))) : wr ? fwrite(M + ARG(1), 1, ARG(2), h->f) : fread(M + ARG(1), 1, ARG(2), h->f);
    if (h->voz) h->vpos = vat + (int64_t)n;
    if (!wr && n < ARG(2)) clearerr(h->f);
    if (wr && ov) fflush(h->f);
    pthread_mutex_unlock(&h->mu);
    if (dt0) RT_WAIT_ADD(RT_W_DISK, rt_mono_ns() - dt0);
    if (ARG(3)) WR32(ARG(3), (uint32_t)n);
    if (ov) {
        WR32(ov, 0); WR32(ov + 4, (uint32_t)n);
        uint32_t ev = RD32(ov + 16) & ~1u;
        if (ev) rt_set_event(ev);
    }
    return n;
}
static void k_ReadFile(CPU *c) { size_t n = file_io(c, 0); if (n == (size_t)-1) { last_error = 6; RET_STD(5, 0); } else RET_STD(5, 1); }
static void k_WriteFile(CPU *c) { size_t n = file_io(c, 1); if (n == (size_t)-1) { last_error = 6; RET_STD(5, 0); } else RET_STD(5, 1); }
static void k_GetOverlappedResult(CPU *c) {
    if (ARG(2)) WR32(ARG(2), RD32(ARG(1) + 4));
    RET_STD(4, 1);
}
static void k_SetFilePointer(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (!h || !h->f) { RET_STD(4, 0xFFFFFFFFu); return; }
    int64_t off = (int32_t)ARG(1);
    if (ARG(2)) off = (int64_t)(((uint64_t)RD32(ARG(2)) << 32) | ARG(1));
    off_t p;
    if (h->voz) {
        int64_t to = off + (ARG(3) == 0 ? 0 : ARG(3) == 1 ? h->vpos : voz_size());
        if (to < 0) { last_error = 131; RET_STD(4, 0xFFFFFFFFu); return; }
        p = (off_t)(h->vpos = to);
    } else {
        fseeko(h->f, off, ARG(3) == 0 ? SEEK_SET : ARG(3) == 1 ? SEEK_CUR : SEEK_END);
        p = ftello(h->f);
    }
    if (ARG(2)) WR32(ARG(2), (uint32_t)((uint64_t)p >> 32));
    RET_STD(4, (uint32_t)p);
}
static void k_GetFileSize(CPU *c) {
    Handle *h = h_get(ARG(0));
    if (!h || !h->f) { RET_STD(2, 0xFFFFFFFFu); return; }
    struct stat st; fstat(fileno(h->f), &st);
    if (h->voz) st.st_size = (off_t)voz_size();
    if (ARG(1)) WR32(ARG(1), (uint32_t)((uint64_t)st.st_size >> 32));
    RET_STD(2, (uint32_t)st.st_size);
}
static void k_DeleteFileA(CPU *c) { char p[4096]; map_path_w(STR(ARG(0)), p, sizeof p); RET_STD(1, unlink(p) == 0); }
static void k_CreateDirectoryA(CPU *c) { char p[4096]; map_path_w(STR(ARG(0)), p, sizeof p); RET_STD(2, mkdir(p, 0755) == 0); }
static void k_RemoveDirectoryA(CPU *c) { char p[4096]; map_path_w(STR(ARG(0)), p, sizeof p); RET_STD(1, rmdir(p) == 0); }
static void s_SHCreateDirectoryExA(CPU *c) {
    char p[4096]; map_path_w(STR(ARG(1)), p, sizeof p);
    for (char *q = p + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    mkdir(p, 0755);
    RET_STD(3, 0);
}
static void s_SHGetFolderPathA(CPU *c) { strcpy(STR(ARG(4)), "C:\\Users\\Player\\Documents"); RET_STD(5, 0); }
static void sh_PathAppendA(CPU *c) {
    char *p = STR(ARG(0)); size_t l = strlen(p);
    if (l && p[l - 1] != '\\') strcat(p, "\\");
    strcat(p, STR(ARG(1)));
    RET_STD(2, 1);
}
static void k_GetCurrentDirectoryA(CPU *c) {
    const char *d = "C:\\Pure";
    if (ARG(0) > strlen(d)) strcpy(STR(ARG(1)), d);
    RET_STD(2, strlen(d));
}
static void k_SetCurrentDirectoryA(CPU *c) { RET_STD(1, 1); }
static void k_GetDriveTypeA(CPU *c) { RET_STD(1, 3); }
static void k_GetLogicalDrives(CPU *c) { RET_STD(0, 4); }
static void k_GetVolumeInformationA(CPU *c) {
    if (ARG(1)) strcpy(STR(ARG(1)), "PURE");
    if (ARG(3)) WR32(ARG(3), 0x12345678);
    if (ARG(4)) WR32(ARG(4), 255);
    if (ARG(5)) WR32(ARG(5), 0);
    if (ARG(6)) strcpy(STR(ARG(6)), "NTFS");
    RET_STD(8, 1);
}
static void k_GetPrivateProfileIntA(CPU *c) {
    char p[4096]; map_path(STR(ARG(3)), p, sizeof p);
    uint32_t r = ARG(2);
    FILE *f = fopen(p, "r");
    if (f) {
        char line[512], sect[256] = "";
        while (fgets(line, sizeof line, f)) {
            if (line[0] == '[') { sscanf(line, "[%255[^]]", sect); continue; }
            char k[256]; int v;
            if (!strcasecmp(sect, STR(ARG(0))) && sscanf(line, "%255[^=]=%d", k, &v) == 2 && !strcasecmp(k, STR(ARG(1)))) r = (uint32_t)v;
        }
        fclose(f);
    }
    if (getenv("ATV_INILOG")) fprintf(stderr, "[ini] %s [%s] %s = %u (padrão %u)\n", p, STR(ARG(0)), STR(ARG(1)), r, ARG(2));
    RET_STD(4, r);
}
static int glob_match(const char *pat, const char *s) {
    if (!*pat) return !*s;
    if (*pat == '*') return glob_match(pat + 1, s) || (*s && glob_match(pat, s + 1));
    if (*s && (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*s))) return glob_match(pat + 1, s + 1);
    return 0;
}
static int find_next(Handle *h, uint32_t out) {
    struct dirent *e;
    while ((e = readdir(h->dir))) {
        if (!glob_match(h->pattern, e->d_name)) continue;
        char full[8192]; snprintf(full, sizeof full, "%s/%s", h->dirpath, e->d_name);
        struct stat st; stat(full, &st);
        memset(M + out, 0, 320);
        WR32(out, S_ISDIR(st.st_mode) ? 0x10 : 0x80);
        WR32(out + 32, (uint32_t)st.st_size);
        snprintf(STR(out + 44), 260, "%s", e->d_name);
        return 1;
    }
    return 0;
}
/* arquivo aberto no lugar de outro (gemeos.c, gfxpatch.c): o jogo recebe o nome que pediu */
static void find_asked_name(const Handle *f, const char *win, uint32_t name) {
    const char *b = win;
    for (const char *q = win; *q; q++) if (*q == '\\' || *q == '/') b = q + 1;
    if (!strpbrk(b, "*?") && strcasecmp(b, f->pattern)) snprintf(STR(name), 260, "%s", b);
}
static void k_FindFirstFileA(CPU *c) {
    char p[4096]; map_path(STR(ARG(0)), p, sizeof p);
    char *slash = strrchr(p, '/');
    uint32_t h = h_new(H_FIND); Handle *f = h_get(h);
    if (slash) { *slash = 0; snprintf(f->dirpath, sizeof f->dirpath, "%s", p); snprintf(f->pattern, sizeof f->pattern, "%s", slash + 1); }
    f->dir = opendir(f->dirpath);
    if (!f->dir || !find_next(f, ARG(1))) {
        if (diag_once(STR(ARG(0)))) diag("arquivo", "FindFirstFile sem resultado: %s", STR(ARG(0)));
        f->type = H_FREE; last_error = 2; RET_STD(2, 0xFFFFFFFFu); return;
    }
    find_asked_name(f, STR(ARG(0)), ARG(1) + 44);
    RET_STD(2, h);
}
static void k_FindNextFileA(CPU *c) { Handle *h = h_get(ARG(0)); RET_STD(2, h && h->dir && find_next(h, ARG(1))); }
static void k_FindClose(CPU *c) { Handle *h = h_get(ARG(0)); if (h) { if (h->dir) closedir(h->dir); h->type = H_FREE; } RET_STD(1, 1); }

/* bibliotecas dinâmicas */
uint32_t rt_module_handle(const char *dll);
const char *rt_module_name(uint32_t base);
void ds_DirectSoundCreate8(CPU *c) __attribute__((weak));
static void k_LoadLibraryA(CPU *c) {
    const char *n = STR(ARG(0)), *b = strrchr(n, '\\');
    b = b ? b + 1 : n;
    if (trace_imports) fprintf(stderr, "[rt] LoadLibraryA(%s)\n", n);
    uint32_t h = rt_module_handle(b);
    if (h) { RET_STD(1, h); return; }
    /* saídas de áudio que não existem aqui: o FMOD tenta a próxima */
    static const char *absent[] = { "dsound3d", "openal32", "wmvcore", "avrt", "wnaspi32", NULL };
    if ((!ds_DirectSoundCreate8 || getenv("ATV_NO_DSOUND")) && !strncasecmp(b, "dsound.", 7)) { /* ATV_NO_DSOUND=1 desliga o som */ last_error = 126; RET_STD(1, 0); return; }
    for (int i = 0; absent[i]; i++)
        if (!strncasecmp(b, absent[i], strlen(absent[i])) && (b[strlen(absent[i])] == '.' || !b[strlen(absent[i])])) {
            last_error = 126; RET_STD(1, 0); return;
        }
    RET_STD(1, guest_strdup(n));
}
static void k_FreeLibrary(CPU *c) { RET_STD(1, 1); }
static void k_GetProcAddress(CPU *c) {
    if (!ARG(0)) { last_error = 126; RET_STD(2, 0); return; }
    char name[256];
    if (ARG(1) < 0x10000) snprintf(name, sizeof name, "#%u", ARG(1)); else snprintf(name, sizeof name, "%s", STR(ARG(1)));
    const char *mod = rt_module_name(ARG(0));
    RET_STD(2, imp_register(mod ? mod : ARG(0) ? STR(ARG(0)) : "?", name));
}
static void k_FormatMessageA(CPU *c) { RET_STD(7, 0); }

/* ---------- USER32 / outros: só o necessário até a janela ---------- */
static void u_MessageBoxA(CPU *c) { fprintf(stderr, "[MessageBox] %s: %s\n", ARG(2) ? STR(ARG(2)) : "", STR(ARG(1))); RET_STD(4, 1); }
static void u_ShowCursor(CPU *c) { RET_STD(1, 0); }
/* rede local ligada (0x02) e suporte instalado (0x10): é o que o jogo confere antes de abrir o modo em rede */
static void wi_InternetGetConnectedState(CPU *c) { if (ARG(0)) WR32(ARG(0), 0x12); RET_STD(2, 1); }
static void o_CoInitialize(CPU *c) { RET_STD(1, 0); }
static void o_CoCreateInstance(CPU *c) { if (ARG(4)) WR32(ARG(4), 0); RET_STD(5, 0x80040154u); }
static void o_CoSetProxyBlanket(CPU *c) { RET_STD(8, 0); }
static void o_SysAllocString(CPU *c) { RET_STD(1, 0); }
static void o_SysFreeString(CPU *c) { RET_STD(1, 0); }

/* ---------- janela (provisório: sem SDL ainda) ---------- */
#define HWND_MAIN 0x00010010u
static uint32_t g_wndproc;
static int g_win_w = 1280, g_win_h = 720;
static void u_LoadIconA(CPU *c) { RET_STD(2, 0x20001); }
static void u_LoadCursorA(CPU *c) { RET_STD(2, 0x20002); }
static void g_GetStockObject(CPU *c) { RET_STD(1, 0x20003); }
static void u_RegisterClassA(CPU *c) { g_wndproc = RD32(ARG(0) + 4); RET_STD(1, 0xC001); }
static void u_UnregisterClassA(CPU *c) { RET_STD(2, 1); }
static void u_CreateWindowExA(CPU *c) {
    if (trace_imports) fprintf(stderr, "[rt] CreateWindowExA '%s' %dx%d\n", ARG(2) ? STR(ARG(2)) : "", (int)ARG(6), (int)ARG(7));
    RET_STD(12, HWND_MAIN);
}
static void u_DestroyWindow(CPU *c) { RET_STD(1, 1); }
static void u_ShowWindow(CPU *c) { RET_STD(2, 0); }
static void u_RedrawWindow(CPU *c) { RET_STD(4, 1); }
static void u_MoveWindow(CPU *c) { RET_STD(6, 1); }
static void u_SetWindowLongA(CPU *c) { RET_STD(3, 0); }
static void u_GetMenu(CPU *c) { RET_STD(1, 0); }
static void u_AdjustWindowRectEx(CPU *c) { RET_STD(4, 1); }
static void u_GetClientRect(CPU *c) {
    uint32_t r = ARG(1); WR32(r, 0); WR32(r + 4, 0); WR32(r + 8, (uint32_t)g_win_w); WR32(r + 12, (uint32_t)g_win_h);
    RET_STD(2, 1);
}
static void u_ClientToScreen(CPU *c) { RET_STD(2, 1); }
static void u_GetCursorPos(CPU *c) { WR32(ARG(0), 0); WR32(ARG(0) + 4, 0); RET_STD(1, 1); }
static void u_SetCursorPos(CPU *c) { RET_STD(2, 1); }
static void u_SetCapture(CPU *c) { RET_STD(1, 0); }
static void u_GetCapture(CPU *c) { RET_STD(0, 0); }
static void u_ReleaseCapture(CPU *c) { RET_STD(0, 1); }
static void u_GetForegroundWindow(CPU *c) { RET_STD(0, HWND_MAIN); }
static void u_GetDesktopWindow(CPU *c) { RET_STD(0, 0x00010001u); }
/* fila de mensagens da janela: hoje só leva o texto digitado no teclado do
   celular (WM_CHAR) até o WndProc do jogo, que o repassa à caixa de texto
   ativa (nome do ATV). Produtor: thread da interface (JNI); consumidor: o
   laço PeekMessage/DispatchMessage do jogo. */
static uint32_t g_mq[256][3];
static _Atomic int g_mq_h, g_mq_t;
void rt_post_message(uint32_t msg, uint32_t wp, uint32_t lp) {
    int t = atomic_load(&g_mq_t);
    if (((t + 1) & 255) == atomic_load(&g_mq_h)) return;
    g_mq[t][0] = msg; g_mq[t][1] = wp; g_mq[t][2] = lp;
    atomic_store(&g_mq_t, (t + 1) & 255);
}
int rt_message_pending(void) { return atomic_load(&g_mq_h) != atomic_load(&g_mq_t); }
int rt_text_active(void);
static uint32_t text_recv(void) { uint32_t o = RD32(0x8f70b4u); return o ? RD32(o + 0x158cu) : 0; }
/* ---------- nome no jogo em rede ----------
   A tela do nome (cLANLogin) não tem caixa de texto como a do quadriciclo: só guarda
   a última letra em 0x91ead0 e a lê uma vez por quadro. O nome fica nos dados da rede
   (0x96fe30, texto em +0x10) e volta a "Login" a cada abertura do app; por isso ele é
   guardado em nome-rede.txt, na pasta do save. Letras e números, até 14. */
#define LAN_KEY 0x91ead0u
static int text_is_lan(uint32_t r) { return r >= 0x10000 && RD32(r) == 0x8163a8u; }
static const char *lan_name(void) {
    uint32_t p = RD32(0x96fe30u), s = p ? RD32(p + 0x10) : 0;
    return s >= 0x10000 ? (const char *)M + s : "";
}
static int lan_open;   /* tela do nome aberta, com o nome guardado já pedido */
static int lan_named(void) { const char *s = lan_name(); return *s && strcmp(s, "Login") != 0; }
static void lan_name_io(int save) {
    char path[4200], b[16] = "";
    snprintf(path, sizeof path, "%s/nome-rede.txt", user_dir);
    if (save) {
        if (!lan_named()) return;
        FILE *f = fopen(path, "w"); if (!f) return;
        fprintf(f, "%.14s\n", lan_name()); fclose(f);
        diag("texto", "nome do jogo em rede guardado (%d letras)", (int)strlen(lan_name()));
        return;
    }
    FILE *f = fopen(path, "r"); if (!f) return;
    int ok = fscanf(f, "%14[A-Za-z0-9]", b) == 1; fclose(f);
    if (!ok) return;
    for (size_t i = strlen(lan_name()); i; i--) rt_post_message(0x102, 8, 1);
    for (const char *q = b; *q; q++) rt_post_message(0x102, (uint8_t)*q, 1);
}
static void u_PeekMessageA(CPU *c) {
    static int last_txt = -1;
    int txt = rt_text_active();
    if (txt != last_txt) { if (last_txt >= 0) diag("texto", "caixa de texto do jogo %s", txt ? "aberta" : "fechada"); last_txt = txt; }
    static int lan_was, held;
    int lan = text_is_lan(text_recv());
    if (lan != lan_was) {
        lan_was = lan; lan_open = 0;
        if (lan) { net_prepare(); if (!lan_named()) lan_name_io(0); lan_open = 1; }
        else lan_name_io(1);
    }
    int h = atomic_load(&g_mq_h);
    if (h == atomic_load(&g_mq_t) || !g_wndproc) { RET_STD(5, 0); return; }
    /* uma letra por quadro: a próxima espera o jogo ler a anterior */
    if (lan && RD32(LAN_KEY) && held++ < 60) { RET_STD(5, 0); return; }
    held = 0;
    uint32_t m = ARG(0);
    WR32(m, HWND_MAIN); WR32(m + 4, g_mq[h][0]); WR32(m + 8, g_mq[h][1]); WR32(m + 12, g_mq[h][2]);
    WR32(m + 16, 0); WR32(m + 20, 0); WR32(m + 24, 0);
    if (ARG(4) & 1) atomic_store(&g_mq_h, (h + 1) & 255);
    RET_STD(5, 1);
}
static void u_TranslateMessage(CPU *c) { RET_STD(1, 0); }
static void u_DispatchMessageA(CPU *c) {
    uint32_t m = ARG(0), r = 0;
    if (g_wndproc && RD32(m + 4) >= 0x100 && RD32(m + 4) <= 0x108) {
        uint32_t a[4] = { RD32(m), RD32(m + 4), RD32(m + 8), RD32(m + 12) };
        r = rt_guest_call(c, g_wndproc, 4, a);
        if (a[1] == 0x102) diag("texto", "WM_CHAR %u entregue (caixa %s)", a[2], rt_text_active() ? "aberta" : "fechada");
    }
    RET_STD(1, r);
}
/* diferente de 0 = o jogo está com uma caixa de texto aberta esperando digitação
   (2 = nome do jogo em rede, já escolhido; 3 = o mesmo, ainda por escolher): o
   objeto da janela (0x8f70b4) guarda em +0x158c quem recebe os WM_CHAR
   (zero = ninguém). Na caixa de texto (0x641610): 13 confirma,
   27 cancela, 8 apaga. */
int rt_text_active(void) {
    uint32_t r = text_recv();
    return !r ? 0 : !text_is_lan(r) ? 1 : !lan_open || lan_named() || rt_message_pending() ? 2 : 3;
}
/* texto que já está na caixa: +0xc = quantas letras, +0x1b4 = as letras
   (0x641610 escreve ali). Devolve o tamanho; 0 se algo não bater. */
int rt_text_get(char *out, int n) {
    out[0] = 0;
    uint32_t r = text_recv();
    if (r < 0x10000) return 0;
    if (text_is_lan(r)) return snprintf(out, (size_t)n, "%.*s", n - 1, lan_name()) < n ? (int)strlen(out) : n - 1;
    int len = (int)RD32(r + 0xc);
    if (len <= 0 || len > 0x40 || len >= n) return 0;
    for (int i = 0; i < len; i++) { uint8_t ch = RD8(r + 0x1b4 + (uint32_t)i); if (ch < 0x20) { out[0] = 0; return 0; } out[i] = (char)ch; }
    out[len] = 0;
    return len;
}
static void u_DefWindowProcA(CPU *c) { RET_STD(4, 0); }
static void u_PostQuitMessage(CPU *c) { RET_STD(1, 0); }
void pad_vk_keyboard(uint8_t *keys) __attribute__((weak)); /* input_pad.c */
static void u_GetKeyboardState(CPU *c) {
    memset(M + ARG(0), 0, 256);
    if (pad_vk_keyboard) pad_vk_keyboard(M + ARG(0));
    RET_STD(1, 1);
}
static void u_SetKeyboardState(CPU *c) { RET_STD(1, 1); }
static void u_GetKeyboardLayout(CPU *c) { RET_STD(1, 0x04090409u); }
/* MapVirtualKeyA com layout US: 0 VK->scan, 1 scan->VK, 2 VK->caractere, 3 scan->VK (L/R) */
static const struct { uint8_t sc, vk; } MVK[] = {
    { 0x01, 0x1B }, { 0x0E, 0x08 }, { 0x0F, 0x09 }, { 0x1C, 0x0D }, { 0x39, 0x20 }, { 0x1D, 0x11 }, { 0x2A, 0x10 },
    { 0x36, 0x10 }, { 0x38, 0x12 }, { 0x4B, 0x25 }, { 0x48, 0x26 }, { 0x4D, 0x27 }, { 0x50, 0x28 }, { 0x47, 0x24 },
    { 0x4F, 0x23 }, { 0x53, 0x2E }, { 0x52, 0x2D }, { 0x49, 0x21 }, { 0x51, 0x22 }, { 0x3A, 0x14 },
    { 0x3B, 0x70 }, { 0x3C, 0x71 }, { 0x3D, 0x72 }, { 0x3E, 0x73 }, { 0x3F, 0x74 }, { 0x40, 0x75 }, { 0x41, 0x76 },
    { 0x42, 0x77 }, { 0x43, 0x78 }, { 0x44, 0x79 }, { 0x57, 0x7A }, { 0x58, 0x7B },
    { 0x02, '1' }, { 0x03, '2' }, { 0x04, '3' }, { 0x05, '4' }, { 0x06, '5' }, { 0x07, '6' }, { 0x08, '7' },
    { 0x09, '8' }, { 0x0A, '9' }, { 0x0B, '0' }, { 0x0C, 0xBD }, { 0x0D, 0xBB },
    { 0x10, 'Q' }, { 0x11, 'W' }, { 0x12, 'E' }, { 0x13, 'R' }, { 0x14, 'T' }, { 0x15, 'Y' }, { 0x16, 'U' },
    { 0x17, 'I' }, { 0x18, 'O' }, { 0x19, 'P' }, { 0x1A, 0xDB }, { 0x1B, 0xDD }, { 0x1E, 'A' }, { 0x1F, 'S' },
    { 0x20, 'D' }, { 0x21, 'F' }, { 0x22, 'G' }, { 0x23, 'H' }, { 0x24, 'J' }, { 0x25, 'K' }, { 0x26, 'L' },
    { 0x27, 0xBA }, { 0x28, 0xDE }, { 0x29, 0xC0 }, { 0x2B, 0xDC }, { 0x2C, 'Z' }, { 0x2D, 'X' }, { 0x2E, 'C' },
    { 0x2F, 'V' }, { 0x30, 'B' }, { 0x31, 'N' }, { 0x32, 'M' }, { 0x33, 0xBC }, { 0x34, 0xBE }, { 0x35, 0xBF },
    { 0x37, 0x6A }, { 0x4A, 0x6D }, { 0x4E, 0x6B } };
static void u_MapVirtualKeyA(CPU *c) {
    uint32_t code = ARG(0), mode = ARG(1), r = 0;
    size_t n = sizeof MVK / sizeof MVK[0];
    if (mode == 0) {
        if (code == 0xA0) code = 0x10; else if (code == 0xA2) code = 0x11; else if (code == 0xA4) code = 0x12;
        if (code == 0xA1) r = 0x36; else if (code == 0xA3) r = 0x1D; else if (code == 0xA5) r = 0x38;
        else for (size_t i = 0; i < n; i++) if (MVK[i].vk == code) { r = MVK[i].sc; break; }
    } else if (mode == 1 || mode == 3) {
        code &= 0xFF; if (code >= 0x80) code &= 0x7F; /* scan estendido (0xE0xx ou DIK 0x80|x) */
        for (size_t i = 0; i < n; i++) if (MVK[i].sc == code) { r = MVK[i].vk; break; }
        if (mode == 3) { if (code == 0x2A) r = 0xA0; else if (code == 0x36) r = 0xA1; else if (code == 0x1D) r = 0xA2; else if (code == 0x38) r = 0xA4; }
    } else if (mode == 2) {
        if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z')) r = code;
        else if (code == 0x20 || code == 0x0D || code == 0x08 || code == 0x09 || code == 0x1B) r = code;
    }
    { static int k; if (getenv("ATV_PAD_DEBUG") && k++ < 40) fprintf(stderr, "[pad] MapVirtualKey(%x, %u) = %x\n", ARG(0), mode, r); }
    RET_STD(2, r);
}
static void u_MessageBoxW(CPU *c) { fprintf(stderr, "[MessageBoxW]\n"); RET_STD(4, 1); }

/* ---------- MSVCR80 ---------- */

static pthread_mutex_t crt_lock;
static uint32_t g_argv, g_argc_var, g_acmdln, g_iob, g_errno_var, g_fmode, g_commode;
static uint32_t rand_seed = 1;

static void c___set_app_type(CPU *c) { RET_C(0); }
static void c___p__fmode(CPU *c) { RET_C(g_fmode); }
static void c___p__commode(CPU *c) { RET_C(g_commode); }
static void c___setusermatherr(CPU *c) { RET_C(0); }
static void c__configthreadlocale(CPU *c) { RET_C(0); }
static void c__crt_debugger_hook(CPU *c) { RET_C(0); }
static void c___getmainargs(CPU *c) {
    WR32(ARG(0), 1); WR32(ARG(1), g_argv); WR32(ARG(2), rt_malloc(4) );
    RET_C(0);
}
static void c__initterm(CPU *c) {
    uint32_t a = ARG(0), b = ARG(1);
    uint32_t sp = c->esp;
    for (; a < b; a += 4) {
        uint32_t fn = RD32(a);
        if (fn) { if (trace_imports) fprintf(stderr, "[rt] _initterm -> 0x%08x\n", fn); rt_guest_call(c, fn, 0, NULL); }
        c->esp = sp;
    }
    RET_C(0);
}
static void c__initterm_e(CPU *c) {
    uint32_t a = ARG(0), b = ARG(1), r = 0;
    uint32_t sp = c->esp;
    for (; a < b && !r; a += 4) {
        uint32_t fn = RD32(a);
        if (fn) r = rt_guest_call(c, fn, 0, NULL);
        c->esp = sp;
    }
    RET_C(r);
}
static void c__onexit(CPU *c) { RET_C(ARG(0)); }
static void c___dllonexit(CPU *c) { RET_C(ARG(0)); }
static void c__encode_pointer(CPU *c) { RET_C(ARG(0)); }
static void c__decode_pointer(CPU *c) { RET_C(ARG(0)); }
static void c__lock(CPU *c) { pthread_mutex_lock(&crt_lock); RET_C(0); }
static void c__unlock(CPU *c) { pthread_mutex_unlock(&crt_lock); RET_C(0); }
static void c__amsg_exit(CPU *c) { fprintf(stderr, "[rt] _amsg_exit(%u)\n", ARG(0)); exit(255); }
/* sai sem rodar destrutores do host: no Android, o som do sistema ainda roda
   e o exit() normal abortava (sinal 6) ao fechar */
static void c_exit(CPU *c) { fprintf(stderr, "[rt] exit(%d)\n", (int)ARG(0)); fflush(NULL); _exit((int)ARG(0)); }
static void c__cexit(CPU *c) { RET_C(0); }
static void c_abort(CPU *c) { fprintf(stderr, "[rt] abort()\n"); exit(3); }
static void c__errno(CPU *c) { RET_C(g_errno_var); }
static void c___iob_func(CPU *c) { RET_C(g_iob); }
static void c__controlfp_s(CPU *c) { if (ARG(0)) WR32(ARG(0), 0x9001F); RET_C(0); }
static void c__clearfp(CPU *c) { RET_C(0); }
static void c__invalid_parameter_noinfo(CPU *c) { fprintf(stderr, "[rt] _invalid_parameter\n"); RET_C(0); }
static void c__purecall(CPU *c) { fprintf(stderr, "[rt] _purecall\n"); exit(7); }
static void c_terminate(CPU *c) { fprintf(stderr, "[rt] terminate()\n"); exit(7); }
static void c__CxxThrowException(CPU *c) {
    fprintf(stderr, "[rt] exceção C++ lançada (obj=0x%08x info=0x%08x) - ainda não suportado\n", ARG(0), ARG(1));
    exit(8);
}

static void c_malloc(CPU *c) { RET_C(rt_malloc(ARG(0))); }
static void c_free(CPU *c) { rt_free_note(c, ARG(0)); rt_free(ARG(0)); RET_C(0); }
static void c_realloc(CPU *c) { rt_free_note(c, ARG(0)); RET_C(rt_realloc(ARG(0), ARG(1))); }
static void c__aligned_malloc(CPU *c) {
    uint32_t al = ARG(1) < 8 ? 8 : ARG(1);
    uint32_t raw = rt_malloc(ARG(0) + al + 4);
    uint32_t p = (raw + 4 + al - 1) & ~(al - 1);
    WR32(p - 4, raw);
    RET_C(p);
}
static void c__aligned_free(CPU *c) { if (ARG(0)) { uint32_t raw = RD32(ARG(0) - 4); rt_free_note(c, raw); rt_free(raw); } RET_C(0); }
static void c_memset(CPU *c) { memset(M + ARG(0), (int)ARG(1), ARG(2)); RET_C(ARG(0)); }
static void c_memcpy(CPU *c) { memmove(M + ARG(0), M + ARG(1), ARG(2)); RET_C(ARG(0)); }
static void c_memmove(CPU *c) { memmove(M + ARG(0), M + ARG(1), ARG(2)); RET_C(ARG(0)); }
static void c_memmove_s(CPU *c) { memmove(M + ARG(0), M + ARG(2), ARG(3)); RET_C(0); }
static void c_strlen(CPU *c) { RET_C(strlen(STR(ARG(0)))); }
static void c_strcmp(CPU *c) { RET_C(strcmp(STR(ARG(0)), STR(ARG(1)))); }
static void c_strncmp(CPU *c) { RET_C(strncmp(STR(ARG(0)), STR(ARG(1)), ARG(2))); }
static void c__stricmp(CPU *c) { RET_C(strcasecmp(STR(ARG(0)), STR(ARG(1)))); }
static void c_strchr(CPU *c) { char *r = strchr(STR(ARG(0)), (int)ARG(1)); RET_C(r ? (uint32_t)(r - (char *)M) : 0); }
static void c_strrchr(CPU *c) { char *r = strrchr(STR(ARG(0)), (int)ARG(1)); RET_C(r ? (uint32_t)(r - (char *)M) : 0); }
static void c_strstr(CPU *c) { char *r = strstr(STR(ARG(0)), STR(ARG(1))); RET_C(r ? (uint32_t)(r - (char *)M) : 0); }
static void c_strcspn(CPU *c) { RET_C(strcspn(STR(ARG(0)), STR(ARG(1)))); }
static void c_strspn(CPU *c) { RET_C(strspn(STR(ARG(0)), STR(ARG(1)))); }
static void c_strncpy(CPU *c) { strncpy(STR(ARG(0)), STR(ARG(1)), ARG(2)); RET_C(ARG(0)); }
static void c_strcpy_s(CPU *c) { snprintf(STR(ARG(0)), ARG(1), "%s", STR(ARG(2))); RET_C(0); }
static void c_strncpy_s(CPU *c) {
    uint32_t n = ARG(3); size_t l = strnlen(STR(ARG(2)), n == 0xFFFFFFFFu ? ARG(1) - 1 : n);
    if (l >= ARG(1)) l = ARG(1) - 1;
    memcpy(STR(ARG(0)), STR(ARG(2)), l); STR(ARG(0))[l] = 0;
    RET_C(0);
}
static void c_strcat_s(CPU *c) { size_t l = strlen(STR(ARG(0))); snprintf(STR(ARG(0)) + l, ARG(1) - l, "%s", STR(ARG(2))); RET_C(0); }
static void c_toupper(CPU *c) { RET_C(toupper((int)ARG(0))); }
static void c_tolower(CPU *c) { RET_C(tolower((int)ARG(0))); }
static void c_isdigit(CPU *c) { RET_C(isdigit((int)ARG(0)) ? 4 : 0); }
static void c_isxdigit(CPU *c) { RET_C(isxdigit((int)ARG(0)) ? 0x80 : 0); }
static void c__ismbblead(CPU *c) { RET_C(0); }
static void c_iswspace(CPU *c) { uint32_t ch = ARG(0) & 0xFFFF; RET_C(ch == ' ' || (ch >= 9 && ch <= 13)); }
static void c_iswalnum(CPU *c) { uint32_t ch = ARG(0) & 0xFFFF; RET_C(ch < 128 ? isalnum((int)ch) != 0 : 1); }
static void c_towupper(CPU *c) { uint32_t ch = ARG(0) & 0xFFFF; RET_C(ch < 128 ? (uint32_t)toupper((int)ch) : ch); }
static void c_towlower(CPU *c) { uint32_t ch = ARG(0) & 0xFFFF; RET_C(ch < 128 ? (uint32_t)tolower((int)ch) : ch); }
static void c_wcsncpy(CPU *c) {
    uint32_t d = ARG(0), s = ARG(1), n = ARG(2), i = 0;
    for (; i < n && RD16(s + 2 * i); i++) WR16(d + 2 * i, RD16(s + 2 * i));
    for (; i < n; i++) WR16(d + 2 * i, 0);
    RET_C(d);
}
static void c_wcsstr(CPU *c) {
    uint32_t h = ARG(0), n = ARG(1);
    if (!RD16(n)) { RET_C(h); return; }
    for (; RD16(h); h += 2) {
        uint32_t i = 0;
        while (RD16(n + 2 * i) && RD16(h + 2 * i) == RD16(n + 2 * i)) i++;
        if (!RD16(n + 2 * i)) { RET_C(h); return; }
    }
    RET_C(0);
}
static void c_mbstowcs_s(CPU *c) {
    uint32_t out = ARG(1), size = ARG(2), src = ARG(3), cnt = ARG(4), i = 0;
    for (; RD8(src + i) && i < cnt && i + 1 < size; i++) WR16(out + 2 * i, RD8(src + i));
    if (out) WR16(out + 2 * i, 0);
    if (ARG(0)) WR32(ARG(0), i + 1);
    RET_C(0);
}
static void c_wcstombs_s(CPU *c) {
    uint32_t out = ARG(1), size = ARG(2), src = ARG(3), cnt = ARG(4), i = 0;
    for (; RD16(src + 2 * i) && i < cnt && i + 1 < size; i++) WR8(out + i, RD16(src + 2 * i) & 0xFF);
    if (out) WR8(out + i, 0);
    if (ARG(0)) WR32(ARG(0), i + 1);
    RET_C(0);
}
static void c_atoi(CPU *c) { RET_C(atoi(STR(ARG(0)))); }
static void c_atol(CPU *c) { RET_C(atol(STR(ARG(0)))); }
static void c__atoi64(CPU *c) { long long v = atoll(STR(ARG(0))); c->edx = (uint32_t)((uint64_t)v >> 32); RET_C((uint32_t)v); }
static void c_strtol(CPU *c) {
    char *end; long v = strtol(STR(ARG(0)), &end, (int)ARG(2));
    if (ARG(1)) WR32(ARG(1), (uint32_t)(end - (char *)M));
    RET_C((uint32_t)(int32_t)v);
}
static void c_atof(CPU *c) { FPUSH(c, atof(STR(ARG(0)))); RET_C(0); }
static void c_strtod(CPU *c) {
    char *end; double v = strtod(STR(ARG(0)), &end);
    if (ARG(1)) WR32(ARG(1), (uint32_t)(end - (char *)M));
    FPUSH(c, v); RET_C(0);
}
static void c__itoa(CPU *c) {
    int32_t v = (int32_t)ARG(0); int radix = (int)ARG(2);
    char buf[40]; int i = 0; uint32_t u = (radix == 10 && v < 0) ? (uint32_t)-v : (uint32_t)v;
    do { int d = (int)(u % (uint32_t)radix); buf[i++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); u /= (uint32_t)radix; } while (u);
    if (radix == 10 && v < 0) buf[i++] = '-';
    char *o = STR(ARG(1)); for (int k = 0; k < i; k++) o[k] = buf[i - 1 - k]; o[i] = 0;
    RET_C(ARG(1));
}
static void c_rand(CPU *c) { rand_seed = rand_seed * 214013u + 2531011u; RET_C((rand_seed >> 16) & 0x7FFF); }
static void c__isnan(CPU *c) { double d; memcpy(&d, M + c->esp + 4, 8); RET_C(isnan(d) != 0); }
static void c__finite(CPU *c) { double d; memcpy(&d, M + c->esp + 4, 8); RET_C(isfinite(d) != 0); }
static void c_floor(CPU *c) { double d; memcpy(&d, M + c->esp + 4, 8); FPUSH(c, floor(d)); RET_C(0); }
static void c_ceil(CPU *c) { double d; memcpy(&d, M + c->esp + 4, 8); FPUSH(c, ceil(d)); RET_C(0); }
/* funções _CI*: argumento(s) na pilha x87, resultado em ST(0) */
#define CI1(name, expr) static void c_##name(CPU *c) { double x = ST(0); ST(0) = (expr); RET_C(0); }
#define CI2(name, expr) static void c_##name(CPU *c) { double y = ST(0), x = ST(1); FPOP(c); ST(0) = (expr); RET_C(0); }
CI1(_CIsin, sin(x)) CI1(_CIcos, cos(x)) CI1(_CItan, tan(x)) CI1(_CIsqrt, sqrt(x))
CI1(_CIexp, exp(x)) CI1(_CIlog, log(x)) CI1(_CIatan, atan(x)) CI1(_CIasin, asin(x)) CI1(_CIacos, acos(x))
CI2(_CIatan2, atan2(x, y)) CI2(_CIpow, pow(x, y)) CI2(_CIfmod, fmod(x, y))

static void c_qsort(CPU *c) {
    uint32_t base = ARG(0), n = ARG(1), w = ARG(2), cmp = ARG(3);
    uint8_t *tmp = malloc(w);
    for (uint32_t i = 1; i < n; i++) {
        memcpy(tmp, M + base + i * w, w);
        uint32_t tmpg = rt_malloc(w); memcpy(M + tmpg, tmp, w);
        uint32_t j = i;
        while (j > 0) {
            uint32_t args[2] = { base + (j - 1) * w, tmpg };
            if ((int32_t)rt_guest_call(c, cmp, 2, args) <= 0) break;
            memcpy(M + base + j * w, M + base + (j - 1) * w, w);
            j--;
        }
        memcpy(M + base + j * w, M + tmpg, w);
        rt_free(tmpg);
    }
    free(tmp);
    RET_C(0);
}

static void c_sprintf(CPU *c) { RET_C(guest_vformat(STR(ARG(0)), 1u << 20, STR(ARG(1)), c->esp + 12)); }
static void c__snprintf(CPU *c) { RET_C(guest_vformat(STR(ARG(0)), ARG(1), STR(ARG(2)), c->esp + 16)); }
static void c__vsnprintf(CPU *c) { RET_C(guest_vformat(STR(ARG(0)), ARG(1), STR(ARG(2)), ARG(3))); }
static void c__vsnprintf_s(CPU *c) {
    uint32_t n = ARG(2) == 0xFFFFFFFFu ? ARG(1) : (ARG(2) + 1 < ARG(1) ? ARG(2) + 1 : ARG(1));
    RET_C(guest_vformat(STR(ARG(0)), n, STR(ARG(3)), ARG(4)));
}
static void c_printf(CPU *c) { char b[4096]; int n = guest_vformat(b, sizeof b, STR(ARG(0)), c->esp + 8); fputs(b, stdout); RET_C(n); }

/* FILE*: a estrutura do convidado guarda o índice do arquivo do host */
#define MAX_FILES 256
static FILE *gfiles[MAX_FILES];
static FILE *gfile(uint32_t g) {
    if (!g) return NULL;
    uint32_t idx = RD32(g + 8);
    if (g >= g_iob && g < g_iob + 3 * 32) idx = (g - g_iob) / 32;
    return idx < MAX_FILES ? gfiles[idx] : NULL;
}
static uint32_t open_gfile(const char *wpath, const char *mode) {
    char p[4096]; map_path_ex(wpath, p, sizeof p, !strpbrk(mode, "wa+"));
    if (strchr(mode, 'w') || strchr(mode, 'a')) {
        char d[4096]; snprintf(d, sizeof d, "%s", p);
        char *s = strrchr(d, '/'); if (s) { *s = 0; mkdir(d, 0755); }
    }
    FILE *f = fopen(p, mode);
    if (trace_imports) fprintf(stderr, "[rt] fopen %s (%s) -> %s\n", wpath, mode, f ? "ok" : "falhou");
    if (!f && diag_once(wpath)) diag("arquivo", "fopen não achou: %s (%s)", wpath, mode);
    if (!f) return 0;
    for (uint32_t i = 3; i < MAX_FILES; i++) if (!gfiles[i]) {
        gfiles[i] = f;
        uint32_t g = rt_malloc(32); memset(M + g, 0, 32); WR32(g + 8, i);
        return g;
    }
    fclose(f);
    return 0;
}
static void c_fopen(CPU *c) { RET_C(open_gfile(STR(ARG(0)), STR(ARG(1)))); }
static void c_fopen_s(CPU *c) { uint32_t g = open_gfile(STR(ARG(1)), STR(ARG(2))); WR32(ARG(0), g); RET_C(g ? 0 : 2); }
static void c_fclose(CPU *c) {
    uint32_t g = ARG(0); FILE *f = gfile(g);
    if (f && g >= HEAP_BASE) { fclose(f); gfiles[RD32(g + 8)] = NULL; rt_free(g); }
    RET_C(0);
}
static void c_fread(CPU *c) { FILE *f = gfile(ARG(3)); if (f) rt_page_open(ARG(0), ARG(1) * ARG(2)); RET_C(f ? fread(M + ARG(0), ARG(1), ARG(2), f) : 0); }
static void c_fwrite(CPU *c) { FILE *f = gfile(ARG(3)); RET_C(f ? fwrite(M + ARG(0), ARG(1), ARG(2), f) : 0); }
static void c_fseek(CPU *c) { FILE *f = gfile(ARG(0)); RET_C(f ? (uint32_t)fseek(f, (int32_t)ARG(1), (int)ARG(2)) : 0xFFFFFFFFu); }
static void c_ftell(CPU *c) { FILE *f = gfile(ARG(0)); RET_C(f ? (uint32_t)ftell(f) : 0xFFFFFFFFu); }
static void c_rewind(CPU *c) { FILE *f = gfile(ARG(0)); if (f) rewind(f); RET_C(0); }
static void c_feof(CPU *c) { FILE *f = gfile(ARG(0)); RET_C(f ? feof(f) != 0 : 1); }
static void c_fflush(CPU *c) { FILE *f = gfile(ARG(0)); if (f) fflush(f); RET_C(0); }
static void c_fgets(CPU *c) { FILE *f = gfile(ARG(2)); RET_C(f && fgets(STR(ARG(0)), (int)ARG(1), f) ? ARG(0) : 0); }
static void c_fprintf(CPU *c) {
    char b[8192]; int n = guest_vformat(b, sizeof b, STR(ARG(1)), c->esp + 12);
    FILE *f = gfile(ARG(0)); if (f) fputs(b, f);
    RET_C(n);
}
static void c__stat64(CPU *c) {
    char p[4096]; map_path(STR(ARG(0)), p, sizeof p);
    struct stat st;
    if (stat(p, &st)) { RET_C(0xFFFFFFFFu); return; }
    uint32_t b = ARG(1); memset(M + b, 0, 56);
    WR16(b + 6, S_ISDIR(st.st_mode) ? 0x41FF : 0x81FF); WR16(b + 8, 1);
    WR64(b + 24, (uint64_t)st.st_size);
    WR64(b + 32, (uint64_t)st.st_atime); WR64(b + 40, (uint64_t)st.st_mtime); WR64(b + 48, (uint64_t)st.st_ctime);
    RET_C(0);
}
static void c__ftime64(CPU *c) {
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    WR64(ARG(0), (uint64_t)ts.tv_sec); WR16(ARG(0) + 8, (uint32_t)(ts.tv_nsec / 1000000)); WR16(ARG(0) + 10, 0); WR16(ARG(0) + 12, 0);
    RET_C(0);
}
static void c__splitpath_s(CPU *c) {
    const char *p = STR(ARG(0));
    const char *slash = strrchr(p, '\\'); const char *s2 = strrchr(p, '/'); if (s2 > slash) slash = s2;
    const char *dot = strrchr(p, '.'); if (dot && slash && dot < slash) dot = NULL;
    const char *start = p;
    if (ARG(1)) { if (p[0] && p[1] == ':') { snprintf(STR(ARG(1)), ARG(2), "%.2s", p); start = p + 2; } else STR(ARG(1))[0] = 0; }
    else if (p[0] && p[1] == ':') start = p + 2;
    const char *fname = slash ? slash + 1 : start;
    if (ARG(3)) snprintf(STR(ARG(3)), ARG(4), "%.*s", (int)(fname - start), start);
    if (ARG(5)) snprintf(STR(ARG(5)), ARG(6), "%.*s", (int)((dot ? dot : fname + strlen(fname)) - fname), fname);
    if (ARG(7)) snprintf(STR(ARG(7)), ARG(8), "%s", dot ? dot : "");
    RET_C(0);
}
static void c__makepath_s(CPU *c) {
    char b[1024] = "";
    if (ARG(2)) strcat(b, STR(ARG(2)));
    if (ARG(3)) { strcat(b, STR(ARG(3))); size_t l = strlen(b); if (l && b[l - 1] != '\\' && b[l - 1] != '/') strcat(b, "\\"); }
    if (ARG(4)) strcat(b, STR(ARG(4)));
    if (ARG(5) && STR(ARG(5))[0]) { if (STR(ARG(5))[0] != '.') strcat(b, "."); strcat(b, STR(ARG(5))); }
    snprintf(STR(ARG(0)), ARG(1), "%s", b);
    RET_C(0);
}
static void c_except_handler4_common(CPU *c) { fprintf(stderr, "[rt] _except_handler4_common chamado\n"); RET_C(1); }
static void c_type_info_dtor(CPU *c) { RET_C(0); }

/* std::exception (thiscall: this em ecx) */
static void c_exc_ctor_default(CPU *c) { WR32(c->ecx + 4, 0); WR32(c->ecx + 8, 0); c->eax = c->ecx; c->esp += 4; }
static void c_exc_ctor_str(CPU *c) { WR32(c->ecx + 4, RD32(ARG(0))); WR32(c->ecx + 8, 0); c->eax = c->ecx; c->esp += 8; }
static void c_exc_ctor_copy(CPU *c) { WR32(c->ecx + 4, RD32(ARG(0) + 4)); WR32(c->ecx + 8, 0); c->eax = c->ecx; c->esp += 8; }
static void c_exc_dtor(CPU *c) { c->esp += 4; }
static void c_exc_what(CPU *c) { c->eax = RD32(c->ecx + 4); c->esp += 4; }

/* std::string do MSVC 2005 (28 bytes): [0] alocador, [4..19] buffer/ponteiro,
   [20] tamanho, [24] capacidade. Buffer interno se capacidade < 16. */
static uint32_t s_ptr(uint32_t s) { return RD32(s + 24) < 16 ? s + 4 : RD32(s + 4); }
static void s_assign(uint32_t s, const char *src, uint32_t n) {
    if (n < 16) { memmove(M + s + 4, src, n); WR8(s + 4 + n, 0); WR32(s + 24, 15); }
    else { uint32_t p = rt_malloc(n + 1); memcpy(M + p, src, n); WR8(p + n, 0); WR32(s + 4, p); WR32(s + 24, n); }
    WR32(s + 20, n);
}
static void p_str_ctor_cstr(CPU *c) { const char *s = STR(ARG(0)); WR32(c->ecx + 24, 15); s_assign(c->ecx, s, (uint32_t)strlen(s)); c->eax = c->ecx; c->esp += 8; }
static void p_str_ctor_copy(CPU *c) {
    uint32_t o = ARG(0); uint32_t n = RD32(o + 20);
    char *tmp = malloc(n + 1); memcpy(tmp, M + s_ptr(o), n);
    WR32(c->ecx + 24, 15); s_assign(c->ecx, tmp, n); free(tmp);
    c->eax = c->ecx; c->esp += 8;
}
static void p_str_assign(CPU *c) {
    uint32_t o = ARG(0);
    if (o != c->ecx) {
        uint32_t n = RD32(o + 20); char *tmp = malloc(n + 1); memcpy(tmp, M + s_ptr(o), n);
        if (RD32(c->ecx + 24) >= 16) rt_free(RD32(c->ecx + 4));
        WR32(c->ecx + 24, 15); s_assign(c->ecx, tmp, n); free(tmp);
    }
    c->eax = c->ecx; c->esp += 8;
}
static void p_str_dtor(CPU *c) { if (RD32(c->ecx + 24) >= 16) rt_free(RD32(c->ecx + 4)); WR32(c->ecx + 24, 15); WR32(c->ecx + 20, 0); c->esp += 4; }
static void p_str_less(CPU *c) { RET_C(strcmp(STR(s_ptr(ARG(0))), STR(s_ptr(ARG(1)))) < 0); }
static void p_str_eq(CPU *c) { RET_C(strcmp(STR(s_ptr(ARG(0))), STR(s_ptr(ARG(1)))) == 0); }

/* ---------- tabela ---------- */

typedef struct { const char *name; ImpFn fn; } Impl;
static const Impl impls[] = {
#define K(n) { #n, k_##n }
    K(GetLastError), K(GetCurrentProcessId), K(GetCurrentThreadId), K(GetCurrentProcess), K(GetCurrentThread),
    K(GetTickCount), K(QueryPerformanceCounter), K(QueryPerformanceFrequency), K(GetSystemTimeAsFileTime),
    K(GetLocalTime), K(GetTimeZoneInformation), K(GetStartupInfoA), K(GetVersionExA), K(GetSystemInfo),
    K(IsDebuggerPresent), K(SetErrorMode), K(SetUnhandledExceptionFilter), K(OutputDebugStringA), K(Sleep),
    K(InterlockedIncrement), K(InterlockedDecrement), K(InterlockedExchange), K(InterlockedExchangeAdd),
    K(InterlockedCompareExchange), K(VirtualAlloc), K(VirtualFree), K(LocalFree),
    K(InitializeCriticalSection), K(EnterCriticalSection), K(LeaveCriticalSection), K(DeleteCriticalSection),
    K(CreateEventA), K(CreateFileMappingA), K(MapViewOfFile), K(UnmapViewOfFile), K(SetEvent), K(ResetEvent), K(CreateMutexA), K(ReleaseMutex), K(CreateSemaphoreA),
    K(ReleaseSemaphore), K(WaitForSingleObject), K(WaitForMultipleObjects), K(CloseHandle), K(CreateThread), K(ExitThread),
    K(GetExitCodeThread), K(ResumeThread), K(SuspendThread), K(SetThreadPriority), K(SetThreadAffinityMask),
    K(TerminateProcess), K(CreateFileA), K(ReadFile), K(WriteFile), K(GetOverlappedResult), K(SetFilePointer),
    K(GetFileSize), K(DeleteFileA), K(CreateDirectoryA), K(RemoveDirectoryA), K(GetCurrentDirectoryA),
    K(SetCurrentDirectoryA), K(GetDriveTypeA), K(GetLogicalDrives), K(GetVolumeInformationA),
    K(GetPrivateProfileIntA), K(FindFirstFileA), K(FindNextFileA), K(FindClose), K(LoadLibraryA),
    K(FreeLibrary), K(GetProcAddress), K(FormatMessageA),
#undef K
    { "timeGetTime", w_timeGetTime }, { "SHCreateDirectoryExA", s_SHCreateDirectoryExA },
    { "SHGetFolderPathA", s_SHGetFolderPathA }, { "PathAppendA", sh_PathAppendA },
    { "MessageBoxA", u_MessageBoxA }, { "ShowCursor", u_ShowCursor },
#define U(n) { #n, u_##n }
    U(LoadIconA), U(LoadCursorA), U(RegisterClassA), U(UnregisterClassA), U(CreateWindowExA), U(DestroyWindow),
    U(ShowWindow), U(RedrawWindow), U(MoveWindow), U(SetWindowLongA), U(GetMenu), U(AdjustWindowRectEx),
    U(GetClientRect), U(ClientToScreen), U(GetCursorPos), U(SetCursorPos), U(SetCapture), U(GetCapture),
    U(ReleaseCapture), U(GetForegroundWindow), U(GetDesktopWindow), U(PeekMessageA), U(TranslateMessage),
    U(DispatchMessageA), U(DefWindowProcA), U(PostQuitMessage), U(GetKeyboardState), U(SetKeyboardState),
    U(GetKeyboardLayout), U(MapVirtualKeyA), U(MessageBoxW),
#undef U
    { "GetStockObject", g_GetStockObject },
    { "InternetGetConnectedState", wi_InternetGetConnectedState },
#define N(n) { #n, n_##n },
    NET_FUNCS(N)
#undef N
    { "ntohs", n_htons }, { "ntohl", n_htonl },   /* a troca de bytes é a mesma nos dois sentidos */
    { "WSACreateEvent", n_WSACreateEvent }, { "WSAResetEvent", k_ResetEvent }, { "WSACloseEvent", k_CloseHandle },
    { "CoInitialize", o_CoInitialize },
    { "CoCreateInstance", o_CoCreateInstance }, { "CoSetProxyBlanket", o_CoSetProxyBlanket },
    { "SysAllocString", o_SysAllocString }, { "SysFreeString", o_SysFreeString },
#define C(n) { #n, c_##n }
    C(__set_app_type), C(__p__fmode), C(__p__commode), C(__setusermatherr), C(_configthreadlocale),
    C(_crt_debugger_hook), C(__getmainargs), C(_initterm), C(_initterm_e), C(_onexit), C(__dllonexit),
    C(_encode_pointer), C(_decode_pointer), C(_lock), C(_unlock), C(_amsg_exit), C(exit), C(_cexit), C(abort),
    C(_errno), C(__iob_func), C(_controlfp_s), C(_clearfp), C(_invalid_parameter_noinfo), C(_purecall),
    C(_CxxThrowException), C(malloc), C(free), C(realloc), C(_aligned_malloc), C(_aligned_free), C(memset),
    C(memcpy), C(memmove), C(memmove_s), C(strlen), C(strcmp), C(strncmp), C(_stricmp), C(strchr), C(strrchr),
    C(strstr), C(strcspn), C(strspn), C(strncpy), C(strcpy_s), C(strncpy_s), C(strcat_s), C(toupper),
    C(tolower), C(isdigit), C(isxdigit), C(_ismbblead), C(iswspace), C(iswalnum), C(towupper), C(towlower),
    C(wcsncpy), C(wcsstr), C(mbstowcs_s), C(wcstombs_s), C(atoi), C(atol), C(_atoi64), C(strtol), C(atof),
    C(strtod), C(_itoa), C(rand), C(_isnan), C(_finite), C(floor), C(ceil), C(_CIsin), C(_CIcos), C(_CItan),
    C(_CIsqrt), C(_CIexp), C(_CIlog), C(_CIatan), C(_CIasin), C(_CIacos), C(_CIatan2), C(_CIpow), C(_CIfmod),
    C(qsort), C(sprintf), C(_snprintf), C(_vsnprintf), C(_vsnprintf_s), C(printf), C(fopen), C(fopen_s),
    C(fclose), C(fread), C(fwrite), C(fseek), C(ftell), C(rewind), C(feof), C(fflush), C(fgets), C(fprintf),
    C(_stat64), C(_ftime64), C(_splitpath_s), C(_makepath_s), C(_beginthreadex), { "_endthreadex", k_ExitThread },
#undef C
    { "_except_handler4_common", c_except_handler4_common },
    { "?terminate@@YAXXZ", c_terminate },
    { "?_type_info_dtor_internal_method@type_info@@QAEXXZ", c_type_info_dtor },
    { "??0exception@std@@QAE@XZ", c_exc_ctor_default },
    { "??0exception@std@@QAE@ABQBD@Z", c_exc_ctor_str },
    { "??0exception@std@@QAE@ABV01@@Z", c_exc_ctor_copy },
    { "??1exception@std@@UAE@XZ", c_exc_dtor },
    { "?what@exception@std@@UBEPBDXZ", c_exc_what },
    { "??0?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@PBD@Z", p_str_ctor_cstr },
    { "??0?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@ABV01@@Z", p_str_ctor_copy },
    { "??4?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAEAAV01@ABV01@@Z", p_str_assign },
    { "??1?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@XZ", p_str_dtor },
    { "??$?MDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@0@0@Z", p_str_less },
    { "??$?8DU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@0@0@Z", p_str_eq },
    { NULL, NULL }
};

/* ---------- DLLs do jogo (FMOD, Bink): o que elas pedem ao sistema ---------- */
uint32_t rt_module_handle(const char *dll);
const char *rt_module_name(uint32_t base);
uint32_t rt_find_export(const char *dll, const char *name);

/* funções que só precisam devolver um valor fixo (stdcall com n args) */
typedef struct { const char *name; int nargs; uint32_t ret; } Stub;
static const Stub stubs[] = {
    /* KERNEL32 */
    {"UnhandledExceptionFilter",1,0}, {"DisableThreadLibraryCalls",1,1}, {"OpenFile",3,0xFFFFFFFFu},
    {"OpenFileMappingA",3,0}, {"OpenEventA",3,0},
    {"DeviceIoControl",8,0}, {"HeapCreate",3,1}, {"HeapDestroy",1,1},
    /* USER32 (janela única, sem GDI) */
    {"GetWindow",2,0}, {"GetTopWindow",1,0}, {"GetWindowLongA",2,0}, {"ChangeDisplaySettingsA",2,0},
    {"GetClassLongA",2,0}, {"SetCursor",1,0}, {"ScreenToClient",2,1}, {"IsWindowVisible",1,1},
    {"IsIconic",1,0}, {"EndPaint",2,1},
    /* GDI32 */
    {"GetDIBits",7,0}, {"GetPixel",3,0}, {"SetPixel",4,0}, {"DeleteObject",1,1}, {"SelectObject",2,0},
    {"CreateCompatibleDC",1,0}, {"CreateCompatibleBitmap",3,0}, {"SetStretchBltMode",2,1}, {"DeleteDC",1,1},
    {"CreateDIBSection",6,0}, {"StretchBlt",11,0},
    /* ADVAPI32: registro vazio */
    {"RegOpenKeyExA",5,2}, {"RegQueryValueExA",6,2}, {"RegEnumKeyA",4,259}, {"RegOpenKeyA",3,2}, {"RegCloseKey",1,0},
    /* ole32 */
    {"PropVariantClear",1,0}, {"CoTaskMemFree",1,0}, {"CoUninitialize",0,0}, {"CLSIDFromString",2,0x800401F3u},
    /* WINMM: por enquanto nenhum dispositivo de áudio (FMOD cai no modo mudo) */
    {"waveOutGetNumDevs",0,0}, {"waveInGetNumDevs",0,0}, {"waveOutOpen",6,6}, {"waveInOpen",6,6},
    {"waveOutGetDevCapsA",3,6}, {"waveInGetDevCapsA",3,6}, {"waveOutClose",1,0}, {"waveInClose",1,0},
    {"waveOutReset",1,0}, {"waveInReset",1,0}, {"waveInStart",1,0}, {"waveOutWrite",3,6},
    {"waveOutPrepareHeader",3,6}, {"waveOutUnprepareHeader",3,0}, {"waveInPrepareHeader",3,6},
    {"waveInUnprepareHeader",3,0}, {"waveInAddBuffer",3,6}, {"waveOutGetPosition",3,6}, {"waveOutRestart",1,0},
    {"waveOutPause",1,0}, {"waveOutSetVolume",2,0}, {"timeBeginPeriod",1,0}, {"timeEndPeriod",1,0},
    {"timeSetEvent",5,0}, {"timeKillEvent",1,0}, {"mciSendCommandA",4,1},
    /* WSOCK32: rede desligada */
    {"listen",2,0xFFFFFFFFu}, {"WSACancelAsyncRequest",1,0xFFFFFFFFu}, {"WSAAsyncGetHostByName",5,0},
    /* MSACM32: sem codecs ACM */
    {"acmStreamPrepareHeader",3,1}, {"acmStreamConvert",3,1}, {"acmStreamUnprepareHeader",3,1},
    {"acmFormatSuggest",5,1}, {"acmStreamOpen",8,1}, {"acmStreamSize",4,1},
    {NULL,0,0}
};
static void stub_fn(CPU *c) {
    const Stub *s = &stubs[imp_cur_data(c)];
    static unsigned char seen[256]; uint32_t i = imp_cur_data(c);
    if (i < 256 && !seen[i]) { seen[i] = 1; diag("stub", "%s (simulada, devolve %u; chamada de 0x%08x)", s->name, s->ret, RD32(c->esp)); }
    RET_STD(s->nargs, s->ret);
}

static void k_SetLastError(CPU *c) { last_error = ARG(0); RET_STD(1, 0); }
static void k_MultiByteToWideChar(CPU *c) {
    uint32_t src = ARG(2), dst = ARG(4); int n = (int)ARG(3), cap = (int)ARG(5);
    if (n < 0) n = (int)strlen(STR(src)) + 1;
    if (!cap) { RET_STD(6, n); return; }
    int k = n < cap ? n : cap;
    for (int i = 0; i < k; i++) WR16(dst + 2 * i, RD8(src + i));
    RET_STD(6, k);
}
static void k_CreateFileW(CPU *c) {
    char tmp[1024]; int i = 0;
    for (; i < 1023 && RD16(ARG(0) + 2 * i); i++) tmp[i] = (char)RD16(ARG(0) + 2 * i);
    tmp[i] = 0;
    uint32_t g = guest_strdup(tmp);
    WR32(c->esp + 4, g);
    k_CreateFileA(c);
    rt_free(g);
}
static void put_str(uint32_t buf, uint32_t n, const char *s) {
    if (n) { snprintf(STR(buf), n, "%s", s); }
}
static void k_GetSystemDirectoryA(CPU *c) { put_str(ARG(0), ARG(1), "C:\\Windows\\system32"); RET_STD(2, 19); }
static void k_GetWindowsDirectoryA(CPU *c) { put_str(ARG(0), ARG(1), "C:\\Windows"); RET_STD(2, 10); }
static void k_GetTempPathA(CPU *c) { put_str(ARG(1), ARG(0), "C:\\Users\\Player\\Temp\\"); RET_STD(2, 21); }
static void k_HeapAlloc(CPU *c) {
    uint32_t p = rt_malloc(ARG(2));
    if (ARG(1) & 8) memset(M + p, 0, ARG(2));
    RET_STD(3, p);
}
static void k_HeapFree(CPU *c) { rt_free_note(c, ARG(2)); rt_free(ARG(2)); RET_STD(3, 1); }
static void k_LocalAlloc(CPU *c) { uint32_t p = rt_malloc(ARG(1)); memset(M + p, 0, ARG(1)); RET_STD(2, p); }
static void k_GetModuleHandleA(CPU *c) {
    if (!ARG(0)) { RET_STD(1, g_image_base); return; }
    uint32_t h = rt_module_handle(STR(ARG(0)));
    if (!h && !strncasecmp(STR(ARG(0)), "pure", 4)) h = g_image_base;
    RET_STD(1, h);
}
static void k_GetModuleFileNameA(CPU *c) {
    const char *m = rt_module_name(ARG(0));
    char p[300];
    snprintf(p, sizeof p, "C:\\Pure\\%s", m ? m : "Pure.exe");
    put_str(ARG(1), ARG(2), p);
    uint32_t n = (uint32_t)strlen(p);
    RET_STD(3, n < ARG(2) ? n : ARG(2));
}
static void k_RaiseException(CPU *c) {
    fprintf(stderr, "[rt] RaiseException(0x%08x) retorno 0x%08x\n", ARG(0), RD32(c->esp));
    exit(8);
}
static void u_GetActiveWindow(CPU *c) { RET_STD(0, HWND_MAIN); }
static void u_GetWindowThreadProcessId(CPU *c) { if (ARG(1)) WR32(ARG(1), 1); RET_STD(2, 4); }
static void u_BeginPaint(CPU *c) { memset(M + ARG(1), 0, 64); RET_STD(2, 0); }
static void u_GetSystemMetrics(CPU *c) { uint32_t i = ARG(0); RET_STD(1, i == 0 ? 1280 : i == 1 ? 720 : 0); }
static void u_GetWindowRect(CPU *c) { WR32(ARG(1), 0); WR32(ARG(1) + 4, 0); WR32(ARG(1) + 8, 1280); WR32(ARG(1) + 12, 720); RET_STD(2, 1); }
static void u_CharLowerBuffA(CPU *c) { for (uint32_t i = 0; i < ARG(1); i++) WR8(ARG(0) + i, (uint8_t)tolower(RD8(ARG(0) + i))); RET_STD(2, ARG(1)); }

/* MSVCR80 */
static double darg(CPU *c, int off) { double d; memcpy(&d, M + c->esp + 4 + off, 8); return d; }
#define D1(name, expr) static void c_##name(CPU *c) { double x = darg(c, 0); FPUSH(c, (expr)); RET_C(0); }
D1(fabs, fabs(x)) D1(acos, acos(x)) D1(cos, cos(x)) D1(sin, sin(x)) D1(sqrt, sqrt(x)) D1(exp, exp(x))
D1(log, log(x)) D1(log10, log10(x)) D1(atan, atan(x)) D1(tan, tan(x))
static void c_pow(CPU *c) { FPUSH(c, pow(darg(c, 0), darg(c, 8))); RET_C(0); }
static void c_atan2(CPU *c) { FPUSH(c, atan2(darg(c, 0), darg(c, 8))); RET_C(0); }
static void c_frexp(CPU *c) { int e; double r = frexp(darg(c, 0), &e); WR32(ARG(2), (uint32_t)e); FPUSH(c, r); RET_C(0); }
static void c_ldexp(CPU *c) { FPUSH(c, ldexp(darg(c, 0), (int)ARG(2))); RET_C(0); }
CI1(_CIlog10, log10(x))
static void c_abs(CPU *c) { int32_t v = (int32_t)ARG(0); RET_C(v < 0 ? -v : v); }
static void c_memcmp(CPU *c) { RET_C(memcmp(M + ARG(0), M + ARG(1), ARG(2))); }
static void c_memchr(CPU *c) { uint8_t *p = memchr(M + ARG(0), (int)ARG(1) & 0xFF, ARG(2)); RET_C(p ? (uint32_t)(p - M) : 0); }
static void c_strcat(CPU *c) { strcat(STR(ARG(0)), STR(ARG(1))); RET_C(ARG(0)); }
static void c_strcpy(CPU *c) { strcpy(STR(ARG(0)), STR(ARG(1))); RET_C(ARG(0)); }
static void c_getenv(CPU *c) { RET_C(0); }
static void c_calloc(CPU *c) { uint32_t n = ARG(0) * ARG(1), p = rt_malloc(n); memset(M + p, 0, n); RET_C(p); }
static void c_srand(CPU *c) { srand(ARG(0)); RET_C(0); }
static void c__mkdir(CPU *c) { char p[4096]; map_path_w(STR(ARG(0)), p, sizeof p); RET_C(mkdir(p, 0755) ? 0xFFFFFFFFu : 0); }
static void c__fullpath(CPU *c) {
    uint32_t b = ARG(0) ? ARG(0) : rt_malloc(260);
    put_str(b, ARG(0) ? ARG(2) : 260, STR(ARG(1)));
    RET_C(b);
}
static void c_wcstombs(CPU *c) {
    uint32_t d = ARG(0), s = ARG(1), n = ARG(2), i = 0;
    for (; RD16(s + 2 * i) && (!d || i < n); i++) if (d) WR8(d + i, (uint8_t)RD16(s + 2 * i));
    if (d && i < n) WR8(d + i, 0);
    RET_C(i);
}
static void c_wcstoul(CPU *c) {
    char tmp[64]; int i = 0;
    for (; i < 63 && RD16(ARG(0) + 2 * i); i++) tmp[i] = (char)RD16(ARG(0) + 2 * i);
    tmp[i] = 0; char *e; unsigned long v = strtoul(tmp, &e, (int)ARG(2));
    if (ARG(1)) WR32(ARG(1), ARG(0) + 2 * (uint32_t)(e - tmp));
    RET_C((uint32_t)v);
}
static void c__stat64i32(CPU *c) {
    char p[4096]; map_path(STR(ARG(0)), p, sizeof p);
    struct stat st;
    if (stat(p, &st)) { RET_C(0xFFFFFFFFu); return; }
    uint32_t b = ARG(1); memset(M + b, 0, 48);
    WR16(b + 6, S_ISDIR(st.st_mode) ? 0x41FF : 0x81FF); WR16(b + 8, 1);
    WR32(b + 20, (uint32_t)st.st_size);
    WR64(b + 24, (uint64_t)st.st_atime); WR64(b + 32, (uint64_t)st.st_mtime); WR64(b + 40, (uint64_t)st.st_ctime);
    RET_C(0);
}
/* sscanf: cada conversão é feita pelo sscanf do host, uma por vez */
static void c_sscanf(CPU *c) {
    const char *in = STR(ARG(0)), *f = STR(ARG(1));
    uint32_t ap = c->esp + 12; int count = 0;
    while (*f) {
        if (*f != '%') {
            if (isspace((unsigned char)*f)) { while (isspace((unsigned char)*in)) in++; f++; continue; }
            if (*in != *f) break;
            in++; f++; continue;
        }
        if (f[1] == '%') { if (*in != '%') break; in++; f += 2; continue; }
        char spec[32]; int k = 0; spec[k++] = *f++;
        int skip = 0; if (*f == '*') { skip = 1; spec[k++] = *f++; }
        while (*f && strchr("0123456789hlL", *f) && k < 20) spec[k++] = *f++;
        char conv = *f++; spec[k++] = conv;
        int is_long = strstr(spec, "l") != NULL;
        strcpy(spec + k, "%n"); int used = 0;
        if (conv == 'n') { if (!skip) WR32(RD32(ap), (uint32_t)(in - STR(ARG(0)))); ap += 4; continue; }
        if (skip) { if (sscanf(in, spec, &used) < 0) break; in += used; continue; }
        uint32_t dst = RD32(ap); ap += 4;
        if (conv == 'f' || conv == 'e' || conv == 'g') {
            double d; char sp2[32]; snprintf(sp2, sizeof sp2, "%%lf%%n");
            if (sscanf(in, sp2, &d, &used) != 1) break;
            if (is_long) memcpy(M + dst, &d, 8); else { float fl = (float)d; memcpy(M + dst, &fl, 4); }
        } else if (conv == 's' || conv == '[' || conv == 'c') {
            if (sscanf(in, spec, STR(dst), &used) != 1) break;
        } else {
            long long v; char sp2[32]; snprintf(sp2, sizeof sp2, "%%ll%c%%n", conv == 'i' ? 'i' : conv);
            if (sscanf(in, sp2, &v, &used) != 1) break;
            if (strstr(spec, "hh")) WR8(dst, (uint8_t)v); else if (strchr(spec, 'h')) WR16(dst, (uint16_t)v);
            else if (strstr(spec, "ll")) WR64(dst, (uint64_t)v); else WR32(dst, (uint32_t)v);
        }
        in += used; count++;
    }
    RET_C(count);
}
/* _findfirst64i32: struct { attrib; pad; time_create, access, write (64 bits); size; name[260] } */
static int find_next_crt(Handle *h, uint32_t out) {
    struct dirent *e;
    while (h->dir && (e = readdir(h->dir))) {
        if (!glob_match(h->pattern, e->d_name)) continue;
        char full[8192]; snprintf(full, sizeof full, "%s/%s", h->dirpath, e->d_name);
        struct stat st; stat(full, &st);
        memset(M + out, 0, 296);
        WR32(out, S_ISDIR(st.st_mode) ? 0x10 : 0x20);
        WR64(out + 24, (uint64_t)st.st_mtime);
        WR32(out + 32, (uint32_t)st.st_size);
        snprintf(STR(out + 36), 260, "%s", e->d_name);
        return 1;
    }
    return 0;
}
static void c__findfirst64i32(CPU *c) {
    char p[4096]; map_path(STR(ARG(0)), p, sizeof p);
    char *slash = strrchr(p, '/');
    uint32_t h = h_new(H_FIND); Handle *f = h_get(h);
    if (slash) { *slash = 0; snprintf(f->dirpath, sizeof f->dirpath, "%s", p); snprintf(f->pattern, sizeof f->pattern, "%s", slash + 1); }
    f->dir = opendir(f->dirpath);
    if (!f->dir || !find_next_crt(f, ARG(1))) { if (f->dir) closedir(f->dir); f->type = H_FREE; RET_C(0xFFFFFFFFu); return; }
    find_asked_name(f, STR(ARG(0)), ARG(1) + 36);
    RET_C(h);
}
static void c__findnext64i32(CPU *c) { Handle *h = h_get(ARG(0)); RET_C(h && find_next_crt(h, ARG(1)) ? 0 : 0xFFFFFFFFu); }
static void c__findclose(CPU *c) { Handle *h = h_get(ARG(0)); if (h) { if (h->dir) closedir(h->dir); h->type = H_FREE; } RET_C(0); }
static void c_zero(CPU *c) { RET_C(0); }
static void c___CxxFrameHandler3(CPU *c) { fprintf(stderr, "[rt] __CxxFrameHandler3 chamado (exceção C++)\n"); exit(8); }

#define WO(n) void wo_##n(CPU *c) __attribute__((weak));
WO(waveOutGetNumDevs) WO(waveOutGetDevCapsA) WO(waveOutOpen) WO(waveOutClose) WO(waveOutPrepareHeader)
WO(waveOutUnprepareHeader) WO(waveOutWrite) WO(waveOutReset) WO(waveOutGetPosition) WO(waveOutPause) WO(waveOutRestart)
void ds_DirectSoundCreate8(CPU *c) __attribute__((weak)); void ds_DirectSoundEnumerateA(CPU *c) __attribute__((weak));
void ds_DirectSoundCaptureEnumerateA(CPU *c) __attribute__((weak));
#undef WO
static const Impl impls2[] = {
#define K(n) { #n, k_##n }
    K(SetLastError), K(MultiByteToWideChar), K(CreateFileW), K(GetSystemDirectoryA), K(GetWindowsDirectoryA),
    K(GetTempPathA), K(HeapAlloc), K(HeapFree), K(LocalAlloc), K(GetModuleHandleA), K(GetModuleFileNameA),
    K(RaiseException),
#undef K
#define U(n) { #n, u_##n }
    U(GetActiveWindow), U(GetWindowThreadProcessId), U(BeginPaint), U(GetSystemMetrics), U(GetWindowRect),
    U(CharLowerBuffA),
#undef U
#define C(n) { #n, c_##n }
    C(fabs), C(acos), C(cos), C(sin), C(sqrt), C(exp), C(log), C(log10), C(atan), C(tan), C(pow), C(atan2),
    C(frexp), C(ldexp), C(_CIlog10), C(abs), C(memcmp), C(memchr), C(strcat), C(strcpy), C(getenv), C(calloc),
    C(srand), C(_mkdir), C(_fullpath), C(wcstombs), C(wcstoul), C(_stat64i32), C(sscanf), C(_findfirst64i32),
    C(_findnext64i32), C(_findclose), C(__CxxFrameHandler3),
#undef C
    /* WINMM waveOut real (audio_winmm.c, só nos builds com SDL); sem ele, os stubs */
    { "waveOutGetNumDevs", wo_waveOutGetNumDevs }, { "waveOutGetDevCapsA", wo_waveOutGetDevCapsA },
    { "waveOutOpen", wo_waveOutOpen }, { "waveOutClose", wo_waveOutClose },
    { "waveOutPrepareHeader", wo_waveOutPrepareHeader }, { "waveOutUnprepareHeader", wo_waveOutUnprepareHeader },
    { "waveOutWrite", wo_waveOutWrite }, { "waveOutReset", wo_waveOutReset },
    { "waveOutGetPosition", wo_waveOutGetPosition }, { "waveOutPause", wo_waveOutPause },
    { "waveOutRestart", wo_waveOutRestart },
    { "DirectSoundCreate8", ds_DirectSoundCreate8 }, { "DirectSoundCreate", ds_DirectSoundCreate8 },
    { "DirectSoundEnumerateA", ds_DirectSoundEnumerateA }, { "DirectSoundCaptureEnumerateA", ds_DirectSoundCaptureEnumerateA },
    { "_malloc_crt", c_malloc }, { "??3@YAXPAX@Z", c_free }, { "__clean_type_info_names_internal", c_zero },
    { "__CppXcptFilter", c_zero },
    { NULL, NULL }
};

/* imports que são variáveis, não funções */
static uint32_t data_import(const char *name) {
    if (!strcmp(name, "__argv")) return g_argv;
    if (!strcmp(name, "__argc")) return g_argc_var;
    if (!strcmp(name, "_acmdln")) return g_acmdln;
    if (!strcmp(name, "_encoded_null")) { static uint32_t z; if (!z) { z = rt_malloc(4); WR32(z, 0); } return z; }
    if (!strcmp(name, "_adjust_fdiv")) { uint32_t p = rt_malloc(4); WR32(p, 0); return p; }
    return 0;
}

void imp_init(void) {
    pthread_mutexattr_t at; pthread_mutexattr_init(&at);
    pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&crt_lock, &at);
    g_argv = rt_malloc(8); WR32(g_argv, guest_strdup("C:\\Pure\\Pure.exe")); WR32(g_argv + 4, 0);
    g_argc_var = rt_malloc(4); WR32(g_argc_var, 1);
    g_acmdln = rt_malloc(4); WR32(g_acmdln, guest_strdup("\"C:\\Pure\\Pure.exe\""));
    g_iob = rt_malloc(3 * 32); memset(M + g_iob, 0, 96);
    gfiles[0] = stdin; gfiles[1] = stdout; gfiles[2] = stderr;
    g_errno_var = rt_malloc(4); g_fmode = rt_malloc(4); g_commode = rt_malloc(4);
}

/* WS2_32 importado por ordinal */
static const char *ws2_ordinal(const char *dll, const char *name) {
    static const struct { int o; const char *n; } t[] = {
        {1,"accept"},{2,"bind"},{3,"closesocket"},{4,"connect"},{6,"getsockname"},{8,"htonl"},{9,"htons"},
        {10,"ioctlsocket"},{11,"inet_addr"},{12,"inet_ntoa"},{14,"ntohl"},{15,"ntohs"},{16,"recv"},
        {17,"recvfrom"},{18,"select"},{19,"send"},{20,"sendto"},{21,"setsockopt"},{23,"socket"},
        {52,"gethostbyname"},{111,"WSAGetLastError"},{115,"WSAStartup"},{116,"WSACleanup"},{151,"__WSAFDIsSet"} };
    if (name[0] != '#' || strncasecmp(dll, "ws2_32", 6)) return name;
    int o = atoi(name + 1);
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (t[i].o == o) return t[i].n;
    return name;
}

/* Vídeos Bink: o jogo abre e fecha cada vídeo pelo binkw32 recompilado.
   Contamos os vídeos abertos (o aviso "Press ESC to skip" só aparece com um
   vídeo na tela) e anotamos o nome no diag.log. */
/* vídeos com narração (Movies/Tutorial4.bik...): faixa de som própria e pasta
   principal; os de pista (01004400) são reconhecidos pelo estado da corrida */
static _Atomic uint32_t bink_story;
void voz_video_open(const char *nome, uint32_t bink); void voz_video_close(uint32_t bink);
int rt_bink_open(void);
int rt_bink_story(void) { return bink_story && rt_bink_open(); }
static uint32_t bink_open_ex, bink_close_ex, bink_frame_ex, bink_track_ex, bink_mix_ex;
static _Atomic int bink_open_n;
static _Atomic uint64_t bink_last_frame;
/* 1 enquanto um vídeo está sendo decodificado (último quadro há menos de 0,4 s) */
int rt_bink_open(void) { uint64_t t = bink_last_frame; return t && rt_mono_ns() - t < 400000000ull; }
/* vídeos de tela inteira (abertura, logotipos, tutoriais): abertos com a opção
   0x4000 (faixas de som escolhidas); os fundos dos menus não têm. */
static _Atomic uint32_t bink_full[8];
static _Atomic uint64_t bink_full_frame;
int rt_bink_full(void) { uint64_t t = bink_full_frame; return t && rt_mono_ns() - t < 400000000ull; }
static void bink_frame_hook(CPU *c) {
    uint32_t h = ARG(0);
    bink_last_frame = rt_mono_ns();
    for (int i = 0; i < 8; i++) if (h && bink_full[i] == h) bink_full_frame = bink_last_frame;
    rt_call(c, bink_frame_ex);
}
static void bink_open_hook(CPU *c) {
    uint32_t p = ARG(0), fl = ARG(1);
    char nm[96] = "?";
    if (!(fl & 0x00800000u) && p >= 0x10000u) {   /* BINKFILEHANDLE: p é um handle */
        const char *s = STR(p), *b = s;
        for (const char *q = s; *q && q - s < 260; q++) if (*q == '\\' || *q == '/') b = q + 1;
        snprintf(nm, sizeof nm, "%s", b);
    }
    rt_call(c, bink_open_ex);
    if (c->eax) voz_video_open(nm, c->eax);
    if (c->eax && fl & 0x4000u) for (int i = 0; i < 8; i++) if (!bink_full[i]) { bink_full[i] = c->eax; break; }
    if (c->eax && (fl & 0x01ffffffu) == 0x4400u && strcasecmp(nm, "attract.bik")) bink_story = c->eax;
    if (c->eax) { int k = ++bink_open_n; diag("vídeo", "abriu %s (%d aberto%s, flags %08x)", nm, k, k > 1 ? "s" : "", fl); }
    else diag("vídeo", "não abriu %s", nm);
}
static void bink_close_hook(CPU *c) {
    uint32_t h = ARG(0);
    rt_call(c, bink_close_ex);
    voz_video_close(h);
    for (int i = 0; i < 8; i++) if (h && bink_full[i] == h) { bink_full[i] = 0; bink_full_frame = 0; }
    if (h && bink_open_n > 0) bink_open_n--;
    if (h == bink_story) bink_story = 0;
    bink_last_frame = 0;
    diag("vídeo", "fechou (%d aberto%s)", (int)bink_open_n, bink_open_n == 1 ? "" : "s");
}
/* faixas de som pedidas ao Bink (vídeos com narração têm uma faixa por
   idioma): anota no diag.log para achar o narrador que some */
static void bink_track_hook(CPU *c) {
    uint32_t n = ARG(0), p = ARG(1);
    char b[160] = ""; size_t o = 0;
    for (uint32_t i = 0; i < n && i < 16 && p; i++) o += snprintf(b + o, sizeof b - o, " %u", RD32(p + 4 * i));
    diag("vídeo", "faixas de som pedidas: %u [%s ]", n, b);
    rt_call(c, bink_track_ex);
}
static void bink_mix_hook(CPU *c) {
    uint32_t tr = ARG(1), bins = ARG(2), vols = ARG(3), n = ARG(4);
    char b[200] = ""; size_t o = 0;
    for (uint32_t i = 0; i < n && i < 8; i++)
        o += snprintf(b + o, sizeof b - o, " %u:%d", bins ? RD32(bins + 4 * i) : 0, vols ? (int)RD32(vols + 4 * i) : -1);
    diag("vídeo", "mistura da faixa %u: %u saídas [%s ]", tr, n, b);
    rt_call(c, bink_mix_ex);
}
uint32_t imp_register_host(const char *dll, const char *name, ImpFn fn, uint32_t data);

uint32_t imp_register(const char *dll, const char *name) {
    uint32_t ex = rt_find_export(dll, name);  /* DLL do jogo recompilada */
    if (ex && !getenv("ATV_NO_BINKHOOK") && !strncasecmp(dll, "binkw32", 7)) {
        if (!strcmp(name, "_BinkOpen@8")) { bink_open_ex = ex; return imp_register_host(dll, name, bink_open_hook, 0); }
        if (!strcmp(name, "_BinkDoFrame@4")) { bink_frame_ex = ex; return imp_register_host(dll, name, bink_frame_hook, 0); }
        if (!strcmp(name, "_BinkClose@4")) { bink_close_ex = ex; return imp_register_host(dll, name, bink_close_hook, 0); }
        if (!strcmp(name, "_BinkSetSoundTrack@8")) { bink_track_ex = ex; return imp_register_host(dll, name, bink_track_hook, 0); }
        if (!strcmp(name, "_BinkSetMixBinVolumes@20")) { bink_mix_ex = ex; return imp_register_host(dll, name, bink_mix_hook, 0); }
    }
    if (ex) return ex;
    name = ws2_ordinal(dll, name);
    uint32_t d = data_import(name);
    if (d) return d;
    for (uint32_t i = 0; i < nimps; i++)
        if (!strcasecmp(imps[i].dll, dll) && !strcmp(imps[i].name, name)) return THUNK_BASE + 4 * i;
    if (nimps >= MAX_IMPORTS) { fprintf(stderr, "[rt] imports demais\n"); exit(6); }
    Import *im = &imps[nimps];
    im->dll = strdup(dll); im->name = strdup(name);
    for (const Impl *p = impls; p->name; p++) if (!strcmp(p->name, name)) { im->fn = p->fn; break; }
    if (!im->fn) for (const Impl *p = impls2; p->name; p++) if (!strcmp(p->name, name)) { im->fn = p->fn; break; }
    if (!im->fn) for (const Stub *p = stubs; p->name; p++) if (!strcmp(p->name, name)) { im->fn = stub_fn; im->data = (uint32_t)(p - stubs); break; }
    if (!im->fn) im->fn = d3d_lookup(name);
    return THUNK_BASE + 4 * nimps++;
}

uint32_t imp_register_host(const char *dll, const char *name, ImpFn fn, uint32_t data) {
    if (nimps >= MAX_IMPORTS) { fprintf(stderr, "[rt] imports demais\n"); exit(6); }
    Import *im = &imps[nimps];
    im->dll = strdup(dll); im->name = strdup(name); im->fn = fn; im->data = data;
    return THUNK_BASE + 4 * nimps++;
}

/* ATV_IMPSTAT_FROM=N: conta as chamadas de import (com o endereço de retorno)
   entre os quadros N e N+100 e imprime um resumo; serve para ver em que o jogo
   está parado. */
extern unsigned g_frame __attribute__((weak));
static void impstat(CPU *c, uint32_t idx) {
    static int done; const int from = impstat_from; static struct { uint32_t idx, ret, n; } tab[4096]; static int nt;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    if (from < 0 || done || !&g_frame || g_frame < (unsigned)from) return;
    pthread_mutex_lock(&mu);
    if (g_frame >= (unsigned)from + 100 && !done) {
        done = 1;
        fprintf(stderr, "[impstat] quadros %d..%d\n", from, from + 100);
        for (int i = 0; i < nt; i++) if (tab[i].n >= 20)
            fprintf(stderr, "[impstat] %7u %s!%s ret=%08x\n", tab[i].n, imps[tab[i].idx].dll, imps[tab[i].idx].name, tab[i].ret);
    } else if (!done) {
        uint32_t ret = RD32(c->esp); int i;
        { static int shown; if (shown < 6 && ret == 0x030258edu && (rand() & 1023) == 0) {
            shown++; fprintf(stderr, "[impstat] pilha CS tid=%lx:", (unsigned long)pthread_self());
            for (int k = 0; k < 24; k++) { uint32_t v = RD32(c->esp + 4u * k); if (v >= 0x00400000u && v < 0x03400000u) fprintf(stderr, " %08x", v); }
            fprintf(stderr, " ebp=%08x\n", c->ebp); } }
        for (i = 0; i < nt; i++) if (tab[i].idx == idx && tab[i].ret == ret) break;
        if (i == nt && nt < 4096) { tab[nt].idx = idx; tab[nt].ret = ret; tab[nt].n = 0; nt++; }
        if (i < 4096) tab[i].n++;
    }
    pthread_mutex_unlock(&mu);
}

/* ---------- vigia de travamento ----------
   Cada thread do jogo anota a última função do Windows que chamou. Se nenhum
   quadro for apresentado por 6 s (fora do Start), o vigia escreve no diag.log
   o que cada thread estava fazendo. */
#define WD_MAX 256
static struct WdThread { CPU *c; uint32_t fn; volatile int last; volatile uint32_t ret; volatile int in; volatile uint32_t ncalls; } __attribute__((aligned(64))) wd[WD_MAX];   /* uma linha de cache por thread */
static int wd_n;
static pthread_mutex_t wd_mu = PTHREAD_MUTEX_INITIALIZER;
extern volatile int g_frozen __attribute__((weak));
static void wd_dump(const char *why) {
    diag("trava", "%s; threads:", why);
    pthread_mutex_lock(&wd_mu);      /* quem termina espera o retrato: a memória da thread some depois de wd_leave */
    for (int i = 0; i < wd_n; i++) {
        struct WdThread *t = &wd[i];
        if (!t->c) continue; /* vaga de thread que já terminou */
        int l = t->last;
        char st[200]; int k = 0;
        CPU *c = t->c;
        for (int j = 0; j < 64 && k < 180; j++) {
            uint32_t v = RD32(c->esp + 4u * (uint32_t)j);
            if (v >= 0x00401000u && v < 0x03400000u) k += snprintf(st + k, sizeof st - (size_t)k, " %08x", v);
        }
        st[k] = 0;
        diag("trava", "  thread %d (início 0x%08x): %s %s!%s (volta para 0x%08x), %u chamadas; pilha:%s", i, t->fn,
             t->in ? "DENTRO de" : "depois de", l >= 0 ? imps[l].dll : "-", l >= 0 ? imps[l].name : "-", t->ret, t->ncalls, st);
        if (t->in && l >= 0 && !strcmp(imps[l].name, "WaitForSingleObject")) {
            /* 0.43: em que objeto a thread espera e, se for mutex, quem é o dono */
            uint32_t hv = RD32(c->esp + 4); Handle *h = h_get(hv);
            static const char *tn[] = { "livre", "arquivo", "evento", "mutex", "semáforo", "thread", "busca", "mapa" };
            if (h) diag("trava", "    espera no objeto %08x (%s, id da thread %d): sinalizado %d, dono %d, contagem %d",
                        hv, h->type < 8 ? tn[h->type] : "?", c->thread_id, h->signaled, h->owner_tid, h->recursion);
        }
        if (!t->in) /* rodando código do jogo: registradores ajudam a achar laços */
            diag("trava", "    registradores: eax=%08x ebx=%08x ecx=%08x edx=%08x esi=%08x edi=%08x ebp=%08x esp=%08x",
                 c->eax, c->ebx, c->ecx, c->edx, c->esi, c->edi, c->ebp, c->esp);
    }
    pthread_mutex_unlock(&wd_mu);
}
/* ---- socorro: a thread que desenha espera outra que ninguém acordou ----
   Só quando a thread do Present está parada há segundos dentro de uma espera.
   Repete, para cada thread que dorme numa condição do jogo (0x6418b0), o aviso
   que o próprio jogo daria (0x641a40, com a trava da condição). Quem acorda
   confere de novo o que esperava e, se não era a hora, volta a dormir; as três
   esperas do jogo que não conferem ficam de fora. */
typedef struct { uint32_t cond, mutex, ra; } Sleeper;
typedef struct { int n; Sleeper s[64]; } Rescue;
static int find_sleepers(Rescue *r) {
    int stuck = 0; r->n = 0;
    pthread_mutex_lock(&wd_mu);
    for (int i = 0; i < wd_n; i++) {
        CPU *c = wd[i].c;
        if (!c || !wd[i].in || wd[i].last < 0 || strcmp(imps[wd[i].last].name, "WaitForSingleObject")) continue;
        if (c->wait_main) stuck = 1;
        /* pilha: retorno, objeto, prazo, edi (a condição), esi, ebp, ebx, retorno em 0x6418b0, edi, esi, retorno, trava */
        const uint32_t *w = (const uint32_t *)(M + c->esp), cond = w[3], lk = w[11];
        if (wd[i].ret != 0x641b24u || w[7] != 0x6418cfu || cond < 0x10000u || lk < 0x10000u || RD32(cond + 4) != w[1]) continue;
        if (w[10] == 0x44907du || w[10] == 0x449286u || w[10] == 0x449765u) continue;
        int k = 0;
        while (k < r->n && r->s[k].cond != cond) k++;
        if (k == r->n && k < 64) r->s[r->n++] = (Sleeper){ cond, RD32(lk), w[10] };
    }
    pthread_mutex_unlock(&wd_mu);
    return stuck;
}
static void *rescue_main(void *u) {
    Rescue *r = u;
    CPU *c = calloc(1, sizeof *c);
    rt_cpu_init(c, 1u << 20);
    cur_cpu = c;
    for (int i = 0; i < r->n; i++) {
        Handle *m = h_get(r->s[i].mutex);
        int held = m && m->type == H_MUTEX && h_wait(m, 500, c->thread_id) == 0;
        c->ecx = r->s[i].cond; rt_guest_call(c, 0x641a40, 0, NULL);
        if (held) {
            pthread_mutex_lock(&m->mu);
            if (m->owner_tid == c->thread_id && --m->recursion == 0) { m->owner_tid = 0; h_wake(m); }
            pthread_mutex_unlock(&m->mu);
        }
        diag("trava", "socorro: aviso repetido na condição %08x (espera em %08x, trava %s)", r->s[i].cond, r->s[i].ra, held ? "ok" : "ocupada");
    }
    wd_leave(c); cur_cpu = NULL;
    rt_cpu_done(c); free(c); free(r);
    return NULL;
}
static void rescue(void) {
    Rescue *r = malloc(sizeof *r);
    if (!find_sleepers(r) || !r->n) { free(r); return; }
    pthread_t t; pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 8u << 20);
    if (pthread_create(&t, &at, rescue_main, r)) free(r);
    pthread_attr_destroy(&at);
}
/* uma vez, com o jogo já em andamento: quanto da memória está em páginas de 2 MB */
static void huge_report(void) {
    FILE *f = fopen("/proc/self/smaps_rollup", "r"); char l[128]; unsigned kb, rss = 0, huge = 0;
    if (!f) return;
    while (fgets(l, sizeof l, f)) { if (sscanf(l, "Rss: %u", &kb) == 1) rss = kb; else if (sscanf(l, "AnonHugePages: %u", &kb) == 1) huge = kb; }
    fclose(f);
    diag("memória", "páginas de 2 MB: %u de %u MB%s", huge >> 10, rss >> 10, huge ? "" : " (o sistema não deu nenhuma)");
}
static void *wd_main(void *u) {
    (void)u;
    unsigned lastf = 0; int still = 0, reported = 0;
    uint32_t lastcalls[WD_MAX] = {0};
    for (;;) {
        /* dorme 1 s de verdade (sinais como o SIGPROF interrompem o sleep) */
        { struct timespec r = { 1, 0 }; while (nanosleep(&r, &r) != 0 && errno == EINTR) {} }
        { static int secs, test = -1; secs++; if (test < 0) test = getenv("ATV_WD_TEST") ? atoi(getenv("ATV_WD_TEST")) : 0;
          if (test && secs == test) wd_dump("teste do vigia");
          if (secs == 120) huge_report(); }
        if (!&g_frame) continue;
        unsigned f = g_frame;
        if (f != lastf || (&g_frozen && g_frozen) || !f) {
            if (still >= 8 && f != lastf) diag("trava", "o jogo voltou a desenhar depois de %d s", still);
            lastf = f; still = 0; reported = 0; continue;
        }
        still++;
        if (still == 8 || still == 12 || still == 20) rescue();
        if (still == 6 || still == 30) {
            char why[96]; snprintf(why, sizeof why, "nenhum quadro há %d s (quadro %u)", still, f);
            wd_dump(why);
            /* quem ainda chama funções do Windows (laço) e quem parou */
            for (int i = 0; i < wd_n; i++) {
                if (still == 30 && wd[i].c) diag("trava", "  thread %d fez %u chamadas nos últimos 24 s", i, wd[i].ncalls - lastcalls[i]);
                lastcalls[i] = wd[i].ncalls;
            }
            reported = 1;
        }
        (void)reported;
    }
    return NULL;
}
static __attribute__((noinline, cold)) void wd_join(CPU *c) {
    {
        pthread_mutex_lock(&wd_mu);
        static int started;
        if (!started) { started = 1; pthread_t t; pthread_create(&t, NULL, wd_main, NULL); }
        int s = -1;
        for (int i = 0; i < wd_n; i++) if (!wd[i].c) { s = i; break; } /* reaproveita vaga de thread encerrada */
        if (s < 0 && wd_n < WD_MAX) s = wd_n++;
        if (s >= 0) { c->wd_slot = s + 1; memset(&wd[s], 0, sizeof wd[s]); wd[s].c = c; wd[s].fn = wd_fn; wd[s].last = -1; }
        else c->wd_slot = WD_MAX + 1;
        pthread_mutex_unlock(&wd_mu);
    }
}

static void wd_leave(CPU *c) {
    if (!c) return;
    if (c->wd_slot > 0 && c->wd_slot <= WD_MAX) { pthread_mutex_lock(&wd_mu); wd[c->wd_slot - 1].c = NULL; pthread_mutex_unlock(&wd_mu); }
    c->wd_slot = WD_MAX + 1;
}

void imp_dispatch(CPU *c, uint32_t idx) {
    const Import *im = &imps[idx];
    if (__builtin_expect(impstat_from >= 0 || trace_imports > 0, 0)) {
        impstat(c, idx);
        if (trace_imports > 0 && !(trace_imports == 1 && strchr(im->dll, ':'))) fprintf(stderr, "[imp] %s!%s\n", im->dll, im->name);
    }
    if (__builtin_expect(!im->fn, 0)) {
        fprintf(stderr, "[rt] import não implementado: %s!%s (retorno 0x%08x)\n", im->dll, im->name, RD32(c->esp));
        diag("falha", "função do Windows não implementada: %s!%s", im->dll, im->name);
        exit(10);
    }
    if (__builtin_expect(!c->wd_slot, 0)) wd_join(c);
    c->imp_data = im->data;
    struct WdThread *t = c->wd_slot <= WD_MAX ? &wd[c->wd_slot - 1] : NULL;
    if (t) { t->last = (int)idx; t->ret = RD32(c->esp); t->in = 1; t->ncalls++; }
    im->fn(c);   /* a própria thread só sai do vigia por aqui; "t" continua valendo */
    if (t) t->in = 0;
}

/* caminho Windows do jogo -> caminho no host (usado pela ponte gráfica) */
void rt_map_path(const char *win, char *out, size_t n) { map_path(win, out, n); }
