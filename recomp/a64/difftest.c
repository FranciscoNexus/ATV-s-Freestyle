/* Fase 3: teste diferencial. Roda cada função de uma parte gerada em C
   (compilada para ARM64) e a tradução A64 a partir dos mesmos estados
   aleatórios, cada uma num processo filho (fork = memória copiada), e
   compara registradores, chamadas feitas e um resumo da memória.
   Uso (via qemu-aarch64): difftest image.bin funcs.txt partfuncs.txt [tentativas] */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <signal.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include "../../runtime/cpu.h"
#include "xl.h"

uint8_t *M;
void xl_fill_got(uint64_t *got, void *mem, void *call, void *unimpl);

/* tabela das funções C da parte (gerada pelo script de teste) */
extern const FuncEntry g_part[];
extern const unsigned g_npart;

static uint8_t *isf;   /* bitmap de inícios de função */
static int is_func(Xl *x, uint32_t a) { (void)x; return (isf[a >> 3] >> (a & 7)) & 1; }

/* ---------- chamadas: as da parte rodam de verdade, as outras viram registro ---------- */
#define SCR 0x20000000u
#define SCRN 0x10000u
#define STK 0x30000000u
#define STKN 0x10000u
typedef struct { uint32_t regs[8], ncall, calls[64][2], crashed, sum; } Out;
static Out *out;
static sigjmp_buf jb;
static int use_a64;
static uint8_t *blob;

static void rec(CPU *c, uint32_t t) {
    if (getenv("DT_V")) fprintf(stderr, "[%d] rec %x esp %x\n", use_a64, t, c->esp);
    if (out->ncall < 64) { out->calls[out->ncall][0] = t; out->calls[out->ncall][1] = c->esp; }
    out->ncall++;
    c->esp += 4;
    c->eax = c->eax * 2654435761u ^ t;
}
static GuestFn part_fn(uint32_t t) {
    unsigned lo = 0, hi = g_npart;
    while (lo < hi) { unsigned m = (lo + hi) / 2; if (g_part[m].addr < t) lo = m + 1; else hi = m; }
    return lo < g_npart && g_part[lo].addr == t ? g_part[lo].fn : NULL;
}

static Xl X;
static GuestFn a64_fn(uint32_t t) {
    int lo = 0, hi = X.nfuncs;
    while (lo < hi) { int m = (lo + hi) / 2; if (X.funcs[m].addr < t) lo = m + 1; else hi = m; }
    if (lo < X.nfuncs && X.funcs[lo].addr == t) return (GuestFn)(blob + xl_code_offset() + X.funcs[lo].off * 4);
    return NULL;
}
void rt_call(CPU *c, uint32_t t) {
    if (getenv("DT_V")) fprintf(stderr, "rt_call %x (a64=%d)\n", t, use_a64);
    GuestFn f = use_a64 ? a64_fn(t) : NULL;
    if (!f) f = part_fn(t);
    if (f) f(c); else rec(c, t);
}
void rt_unimpl(CPU *c, uint32_t a, const char *w) { (void)c; (void)a; (void)w; out->crashed = 2; siglongjmp(jb, 1); }
uint32_t rt_host_to_guest(void *p) { return (uint32_t)((uint8_t *)p - M); }
#include <ucontext.h>
static void seg(int s, siginfo_t *si, void *uc) {
    (void)s;
    if (getenv("DT_V")) { ucontext_t *u = uc; fprintf(stderr, "SEGV addr %p pc %llx (blob %p)\n", si->si_addr,
        (unsigned long long)u->uc_mcontext.pc, (void *)blob); }
    out->crashed = 1; siglongjmp(jb, 1);
}

/* tabelas de salto da análise: arquivo "jmp n t1 t2 ..." */
static struct { uint32_t a; int n; uint32_t *t; } *JT; static int nJT;
static void load_jt(const char *p) {
    FILE *f = fopen(p, "r"); if (!f) return;
    unsigned a; int n;
    while (fscanf(f, "%x %d", &a, &n) == 2) {
        JT = realloc(JT, (nJT + 1) * sizeof *JT); JT[nJT].a = a; JT[nJT].n = n; JT[nJT].t = malloc(n * 4 + 4);
        for (int i = 0; i < n; i++) { unsigned v; if (fscanf(f, "%x", &v) != 1) v = 0; JT[nJT].t[i] = v; }
        nJT++;
    }
    fclose(f);
}
static int jt_lookup(Xl *x, uint32_t a, const uint32_t **t) {
    (void)x; for (int i = 0; i < nJT; i++) if (JT[i].a == a) { *t = JT[i].t; return JT[i].n; }
    return 0;
}
/* stubs fracos para F_ de outras partes: gerados no stubs.c */

static uint32_t sum_mem(void) {
    uint32_t h = 2166136261u;
    for (uint32_t a = SCR; a < SCR + SCRN; a += 4) h = (h ^ RD32(a)) * 16777619u;
    for (uint32_t a = STK; a < STK + STKN; a += 4) h = (h ^ RD32(a)) * 16777619u;
    for (uint32_t a = 0x8aa000; a < 0x9a2000; a += 4) h = (h ^ RD32(a)) * 16777619u; /* .data */
    return h;
}
static uint32_t rnd_state = 12345;
static uint32_t rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }

static void run(GuestFn f, const CPU *c0) {
    CPU c = *c0;
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = seg; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); alarm(2);
    if (!sigsetjmp(jb, 1)) f(&c);
    memcpy(out->regs, &c, 32);
    out->sum = sum_mem();
    /* estado do x87 também entra na soma (pilha em registradores no XL) */
    if (!out->crashed) { uint32_t h = out->sum; const uint32_t *w = (const uint32_t *)c.st;
        for (int i = 0; i < 16; i++) h = (h ^ w[i]) * 16777619u;
        h = (h ^ (c.top & 7)) * 16777619u; h = (h ^ c.fsw_cc) * 16777619u; out->sum = h; }
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    int trials = argc > 4 ? atoi(argv[4]) : 8;
    setvbuf(stdout, NULL, _IONBF, 0);
    M = mmap(NULL, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    FILE *fi = fopen(argv[1], "rb"); fseek(fi, 0, SEEK_END); long n = ftell(fi); fseek(fi, 0, SEEK_SET);
    mprotect(M + 0x400000, (n + 4095) & ~4095, PROT_READ | PROT_WRITE);
    if (fread(M + 0x400000, 1, n, fi) != (size_t)n) return 3;
    fclose(fi);
    mprotect(M + SCR, SCRN, PROT_READ | PROT_WRITE);
    mprotect(M + STK, STKN, PROT_READ | PROT_WRITE);
    isf = calloc(1u << 29, 1);
    FILE *ff = fopen(argv[2], "r"); unsigned a;
    while (fscanf(ff, "%x", &a) == 1) isf[a >> 3] |= 1 << (a & 7);
    fclose(ff);
    out = mmap(NULL, 2 * sizeof(Out), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);

    xl_init(&X, M); X.is_func = is_func; X.tso = getenv("XL_TSO") != NULL;
    X.code_lo[0] = 0x401000; X.code_hi[0] = 0x401000 + 0x3e4e04; X.code_lo[1] = 0x9d3000; X.code_hi[1] = 0x9d3000 + 0x46990; X.ncode = 2; X.img_lo = 0x400000; X.img_hi = 0x400000 + (uint32_t)n;
    X.jt = jt_lookup; load_jt(argv[3]);
    /* traduz as funções da parte */
    int ok = 0, bad = 0;
    static int nerr[64]; static const char *errs[64]; int ne = 0;
    for (unsigned i = 0; i < g_npart; i++) {
        uint32_t fa = g_part[i].addr;
        uint32_t lim = 0x2000; if (fa + lim > 0x7e5000) lim = 0x7e5000 - fa;
        int r = xl_func(&X, fa, lim);
        if (r && X.err && !strcmp(X.err, "função longa demais")) { X.err = NULL; lim = 0x20000; if (fa + lim > 0x7e5000) lim = 0x7e5000 - fa; r = xl_func(&X, fa, lim); }
        if (r == 0) ok++;
        else {
            bad++; int k; for (k = 0; k < ne; k++) if (errs[k] == X.err) break;
            if (k == ne && ne < 64) errs[ne++] = X.err;
            if (k < 64) nerr[k]++;
            if (getenv("DT_MN") && X.err && !strcmp(X.err, "instrução")) {
                cs_insn *in; size_t c = cs_disasm(X.cs, M + X.err_addr, 15, X.err_addr, 1, &in);
                if (c) { fprintf(stderr, "MN %s\n", in->mnemonic); cs_free(in, c); }
            }
            X.err = NULL;
        }
    }
    printf("traduzidas %d de %u funções (%d recusadas, %u instruções viraram aviso)\n", ok, g_npart, bad, X.n_unimpl);
    for (int k = 0; k < ne; k++) printf("  recusa: %-24s %d\n", errs[k], nerr[k]);
    size_t sz = xl_size(&X);
    blob = mmap(NULL, sz, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    uint64_t got[XL_GOT_N]; xl_fill_got(got, M, (void *)rt_call, (void *)rt_unimpl);
    xl_link(&X, blob, sz, got);
    __builtin___clear_cache((char *)blob, (char *)blob + sz);
    printf("código A64: %zu KB\n", sz / 1024);
    if (getenv("DT_DBG")) { extern void dbg_one(void); out->crashed = 0; dbg_one(); }

    /* DT_BENCH=N: tempo de N execuções de cada função, C x A64 (no qemu o
       tempo acompanha o número de instruções executadas) */
    if (getenv("DT_BENCH")) {
        int N = atoi(getenv("DT_BENCH")); if (N < 1) N = 20;
        double tc = 0, tx = 0; int nb = 0;
        double *bt = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        for (int i = 0; i < X.nfuncs; i++) {
            uint32_t fa = X.funcs[i].addr;
            GuestFn fv[2] = { part_fn(fa), a64_fn(fa) };
            if (!fv[0] || !fv[1]) continue;
            rnd_state = fa * 2654435761u + 1;
            CPU c0; memset(&c0, 0, sizeof c0);
            uint32_t *r = &c0.eax;
            for (int k = 0; k < 8; k++) r[k] = (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : rnd();
            c0.esp = STK + STKN / 2 + (rnd() & 0xFF0); c0.fcw = 0x27f;
            for (uint32_t q = SCR; q < SCR + SCRN; q += 4) WR32(q, (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : rnd());
            for (uint32_t q = STK; q < STK + STKN; q += 4) WR32(q, (rnd() & 1) ? SCR + (rnd() % (SCRN - 64)) : rnd());
            int okb = 1;
            for (int v = 0; v < 2 && okb; v++) {
                bt[v] = -1;
                pid_t p = fork();
                if (!p) {
                    use_a64 = v; memset(out, 0, sizeof *out);
                    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = seg; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
                    sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); alarm(5);
                    struct timespec a0, a1; double best = 1e30;
                    for (int k = 0; k < N; k++) {
                        CPU c = c0; out->ncall = 0;
                        clock_gettime(CLOCK_MONOTONIC, &a0);
                        if (sigsetjmp(jb, 1)) _exit(0);
                        fv[v](&c);
                        clock_gettime(CLOCK_MONOTONIC, &a1);
                        double d = (a1.tv_sec - a0.tv_sec) * 1e9 + (a1.tv_nsec - a0.tv_nsec);
                        if (d < best) best = d;
                    }
                    bt[v] = best; _exit(0);
                }
                int st; waitpid(p, &st, 0);
                if (bt[v] < 0) okb = 0;
            }
            if (!okb) continue;
            nb++; tc += bt[0]; tx += bt[1];
            printf("BENCH %x %.0f %.0f %.2f\n", fa, bt[0], bt[1], bt[1] / (bt[0] > 1 ? bt[0] : 1));
        }
        printf("BENCH total: %d funções, C %.0f ns, A64 %.0f ns, razão %.2f\n", nb, tc, tx, tx / (tc > 1 ? tc : 1));
        return 0;
    }
    /* compara */
    int same = 0, diff = 0, both_crash = 0;
    const char *only = getenv("DT_ONLY");
    for (int i = 0; i < X.nfuncs; i++) {
        uint32_t fa = X.funcs[i].addr;
        if (only && fa != (uint32_t)strtoul(only, 0, 16)) continue;
        GuestFn fc = part_fn(fa), fx = a64_fn(fa);
        int fdiff = 0;
        for (int t = 0; t < trials && !fdiff; t++) {
            rnd_state = fa * 2654435761u + t + 1;
            CPU c0; memset(&c0, 0, sizeof c0);
            uint32_t *r = &c0.eax;
            for (int k = 0; k < 8; k++) r[k] = (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : rnd();
            c0.esp = STK + STKN / 2 + (rnd() & 0xFF0);
            c0.fcw = 0x27f;
            for (uint32_t q = SCR; q < SCR + SCRN; q += 4) WR32(q, (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : rnd());
            for (uint32_t q = STK; q < STK + STKN; q += 4) WR32(q, (rnd() & 1) ? SCR + (rnd() % (SCRN - 64)) : rnd());
            Out res[2];
            for (int v = 0; v < 2; v++) {
                memset(out, 0, sizeof *out);
                pid_t p = fork();
                if (!p) { use_a64 = v; run(v ? fx : fc, &c0); _exit(0); }
                int st; waitpid(p, &st, 0);
                if (!WIFEXITED(st)) out->crashed = 100 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
                res[v] = *out;
            }
            if (res[0].crashed && res[1].crashed) { both_crash++; continue; }
            if (res[0].crashed != res[1].crashed || memcmp(res[0].regs, res[1].regs, 32) || res[0].sum != res[1].sum ||
                res[0].ncall != res[1].ncall || memcmp(res[0].calls, res[1].calls, sizeof res[0].calls)) {
                fdiff = 1;
                printf("DIFERENTE %x (tentativa %d): crash %u/%u eax %x/%x esp %x/%x chamadas %u/%u mem %s\n", fa, t,
                       res[0].crashed, res[1].crashed, res[0].regs[0], res[1].regs[0], res[0].regs[4], res[1].regs[4],
                       res[0].ncall, res[1].ncall, res[0].sum == res[1].sum ? "igual" : "diferente");
            }
        }
        if (fdiff) diff++; else same++;
    }
    printf("iguais %d, diferentes %d (casos em que as duas caíram: %d)\n", same, diff, both_crash);
    return 0;
}
