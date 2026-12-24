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
#include <sys/time.h>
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

/* módulo testado: o Pure.exe ou, com DT_BASE=<hex>, a DLL daquele endereço (faixas lidas do cabeçalho PE) */
static uint32_t g_base = 0x400000, g_code[2][2] = { { 0x401000, 0x401000 + 0x3e4e04 }, { 0x9d3000, 0x9d3000 + 0x46990 } }, g_data[4][2] = { { 0x8aa000, 0x9a2000 } };
static int g_ncode = 2, g_ndata = 1;
static uint32_t g_flim(uint32_t a, uint32_t lim) {      /* até onde a função pode ir */
    uint32_t e = g_base == 0x400000 ? 0x7e5000 : g_code[0][1];
    return a + lim > e ? e - a : lim;
}
static void read_pe(void) {
    uint32_t pe = g_base + RD32(g_base + 0x3c), n = RD16(pe + 6), s = pe + 24 + RD16(pe + 20); g_ncode = g_ndata = 0;
    for (; n--; s += 40) {
        uint32_t lo = g_base + RD32(s + 12), hi = lo + RD32(s + 8), fl = RD32(s + 36);
        if ((fl & 0x20000000u) && g_ncode < 2) { g_code[g_ncode][0] = lo; g_code[g_ncode++][1] = hi; }
        if ((fl & 0x80000000u) && g_ndata < 4) { g_data[g_ndata][0] = lo; g_data[g_ndata++][1] = hi & ~3u; }
    }
}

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

/* as três entradas do _ftol2, em qualquer módulo (mesma assinatura de is_ftol2 em xl.c) */
static int is_ftol(uint32_t t) {
    static const uint8_t SIG[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x83, 0xE4, 0xF0, 0xD9, 0xC0, 0xD9, 0x54, 0x24, 0x18 };
    if (t < g_code[0][0] || t + 64 > g_code[0][1]) return 0;
    const uint8_t *p = M + t;
    if (p[0] == 0x83 && p[1] == 0x3D && !p[6] && p[7] == 0x74) p += 9 + (int8_t)p[8];
    return !memcmp(p, SIG, sizeof SIG);
}

static void rec(CPU *c, uint32_t t) {
    if (is_ftol(t)) {      /* _ftol2: o tradutor embute; a versão em C faz a conta aqui */
        double v = c->st[c->top++];
        uint64_t q = v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (uint64_t)(int64_t)v : 1ull << 63;
        c->eax = (uint32_t)q; c->edx = (uint32_t)(q >> 32); c->esp += 4; return;
    }
    if (getenv("DT_V")) fprintf(stderr, "[%d] rec %x esp %x\n", use_a64, t, c->esp);
    if (out->ncall < 64) { out->calls[out->ncall][0] = t; out->calls[out->ncall][1] = c->esp; }
    if (++out->ncall > 3000) { out->crashed = 3; siglongjmp(jb, 1); }   /* laço que não acaba com estado aleatório */
    c->esp += 4;
    /* função de fora: devolve eax e a pilha x87 com valores fixos (eax de
       entrada não é argumento; valor já tirado da pilha x87 não é lido) */
    c->eax = t * 2654435761u ^ out->ncall;
    for (uint32_t i = 0; i < 8; i++) if (c->top + i < 128) c->st[c->top + i] = (double)(int)(t * 31u + (unsigned)i * 7919u + out->ncall) * 0.001;
    for (uint32_t i = 0; i < c->top && i < 128; i++) c->st[i] = 0.5 * i;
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
/* modo sem queda (tentativas ímpares): página que falta entra zerada e o
   conteúdo dela também é conferido no fim */
static int soft, npg; static uint32_t pg[512];
static void seg(int s, siginfo_t *si, void *uc) {
    (void)s;
    uint64_t ga = (uint64_t)((uint8_t *)si->si_addr - M);
    /* passou da borda dos 4 GB (ponteiro inválido + deslocamento): no jogo as
       bordas são espelhadas (guest_map em rt.c); aqui a tentativa não vale */
    if (ga + 65536 < 65536 || ga - (1ull << 32) < 65536) { out->crashed = 114; siglongjmp(jb, 1); }
    if (soft && ga < 1ull << 32 && npg < 512) {
        mprotect(M + (ga & ~4095ull), 4096, PROT_READ | PROT_WRITE); pg[npg++] = (uint32_t)(ga & ~4095ull); return;
    }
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
    for (int i = 0; i < g_ndata; i++) for (uint32_t a = g_data[i][0]; a < g_data[i][1]; a += 4) h = (h ^ RD32(a)) * 16777619u;
    for (int i = 0; i < npg; i++) {      /* a ordem das páginas não importa */
        uint32_t g = pg[i] * 2654435761u, nz = 0; for (uint32_t k = 0; k < 4096; k += 4) { nz |= RD32(pg[i] + k); g = (g ^ RD32(pg[i] + k)) * 16777619u; }
        if (nz) h += g;                  /* só lida: uma das versões pode nem ter lido */
    }
    return h;
}
static uint32_t rnd_state = 12345;
/* sem NaN na memória: cópia direta de float mantém o conteúdo dele (como o x87); o C passa por double e troca pelo padrão */
static uint32_t nn(uint32_t v) { return (v & 0x7F800000u) == 0x7F800000u ? v ^ 0x40000000u : v; }
static uint32_t rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }

static __attribute__((noinline)) void dbg_ready(uint32_t m) { __asm__ volatile("" :: "r"(m)); }   /* ponto de parada */
static void run(GuestFn f, const CPU *c0) {
    dbg_ready(0);
    static struct { CPU c; double folga[4096]; } big; CPU *cp = &big.c; *cp = *c0;   /* funções soltas podem tirar demais da pilha x87 */
#define c (*cp)
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = seg; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); { struct itimerval it = { { 0, 0 }, { 0, 120000 } }; setitimer(ITIMER_REAL, &it, 0); }
    /* NaN sempre no formato padrão (FPCR.DN): o sinal e o conteúdo de um NaN
       dependem da ordem dos operandos que o compilador do C escolheu */
    __asm__ volatile("msr fpcr, %0" :: "r"(1ull << 25));
    if (!sigsetjmp(jb, 1)) f(&c);
    { struct itimerval it = { { 0, 0 }, { 0, 0 } }; setitimer(ITIMER_REAL, &it, 0); }
    memcpy(out->regs, &c, 32);
    out->sum = sum_mem();
    if (getenv("DT_DUMP")) {    /* com DT_ONLY: memória final de cada versão em <DT_DUMP>.0/.1 (a última tentativa rodada) */
        char p[256]; snprintf(p, sizeof p, "%s.%d", getenv("DT_DUMP"), use_a64); FILE *f = fopen(p, "w");
        for (uint32_t a = SCR; a < SCR + SCRN; a += 4) fprintf(f, "%x %x\n", a, RD32(a));
        for (uint32_t a = STK; a < STK + STKN; a += 4) fprintf(f, "%x %x\n", a, RD32(a));
        for (int i = 0; i < g_ndata; i++) for (uint32_t a = g_data[i][0]; a < g_data[i][1]; a += 4) if (RD32(a)) fprintf(f, "%x %x\n", a, RD32(a));
        for (int i = 0; i < npg; i++) for (uint32_t k = 0; k < 4096; k += 4) if (RD32(pg[i] + k)) fprintf(f, "%x %x\n", pg[i] + k, RD32(pg[i] + k));
        fprintf(f, "top %u\n", c.top); for (int i = -4; i < 4; i++) fprintf(f, "st%d %a\n", i, c.st[c.top + i]);
        fclose(f);
    }
    /* o x87 também entra na soma: topo e os valores que a função deixou na
       pilha (os já tirados não contam; fsw_cc é conferido pelo fnstsw) */
    if (!out->crashed) { uint32_t h = out->sum, n = c0->top - c.top; if (n > 4) n = 0;
        for (uint32_t i = 0; i < n; i++) { uint32_t w[2]; memcpy(w, &c.st[c.top + i], 8); h = (h ^ w[0]) * 16777619u; h = (h ^ w[1]) * 16777619u; }
        out->sum = (h ^ c.top) * 16777619u; }
#undef c
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    int trials = argc > 4 ? atoi(argv[4]) : 8;
    setvbuf(stdout, NULL, _IONBF, 0);
    M = (uint8_t *)(((uintptr_t)mmap(NULL, (2ull << 32) + 131072, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0) + 65536 + 0xFFFFFFFFull) & ~0xFFFFFFFFull);   /* múltiplo de 4 GB, como no jogo */
    FILE *fi = fopen(argv[1], "rb"); fseek(fi, 0, SEEK_END); long n = ftell(fi); fseek(fi, 0, SEEK_SET);
    if (getenv("DT_BASE")) g_base = (uint32_t)strtoul(getenv("DT_BASE"), 0, 16);
    mprotect(M + g_base, (n + 4095) & ~4095, PROT_READ | PROT_WRITE);
    if (fread(M + g_base, 1, n, fi) != (size_t)n) return 3;
    fclose(fi); if (g_base != 0x400000) read_pe();
    mprotect(M + SCR, SCRN, PROT_READ | PROT_WRITE);
    mprotect(M + STK, STKN, PROT_READ | PROT_WRITE);
    isf = calloc(1u << 29, 1);
    FILE *ff = fopen(argv[2], "r"); unsigned a;
    while (fscanf(ff, "%x", &a) == 1) isf[a >> 3] |= 1 << (a & 7);
    fclose(ff);
    out = mmap(NULL, 2 * sizeof(Out), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);

    xl_init(&X, M); X.is_func = is_func; X.tso = getenv("XL_TSO") != NULL; X.keep_ra = 1;
    for (int i = 0; i < g_ncode; i++) { X.code_lo[i] = g_code[i][0]; X.code_hi[i] = g_code[i][1]; }
    X.ncode = g_ncode; X.img_lo = g_base; X.img_hi = g_base + (uint32_t)n;
    X.jt = jt_lookup; load_jt(argv[3]);
    /* traduz as funções da parte */
    int ok = 0, bad = 0;
    static int nerr[64]; static const char *errs[64]; int ne = 0;
    for (unsigned i = 0; i < g_npart; i++) {
        uint32_t fa = g_part[i].addr;
        uint32_t lim = g_flim(fa, 0x2000);
        int r = xl_func(&X, fa, lim);
        if (r && X.err && !strcmp(X.err, "função longa demais")) { X.err = NULL; lim = g_flim(fa, 0x20000); r = xl_func(&X, fa, lim); }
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
            for (int k = 0; k < 8; k++) r[k] = (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd());
            c0.esp = STK + STKN / 2 + (rnd() & 0xFF0); c0.fcw = 0x27f; c0.top = FPU_TOP0; for (int k = 0; k < 128; k++) c0.st[k] = (int)rnd() * 1e-4;
            for (uint32_t q = SCR; q < SCR + SCRN; q += 4) WR32(q, (rnd() & 3) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd()));
            for (uint32_t q = STK; q < STK + STKN; q += 4) WR32(q, (rnd() & 1) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd()));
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
            /* tentativas ímpares: quase só ponteiros válidos (menos quedas, mais código percorrido) */
            uint32_t pm = t & 1 ? 63 : 3, sm = t & 1 ? 63 : 1;
            for (int k = 0; k < 8; k++) r[k] = (rnd() & pm) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd());
            c0.esp = STK + STKN / 2 + (rnd() & 0xFF0);
            c0.fcw = 0x27f; c0.top = FPU_TOP0; for (int k = 0; k < 128; k++) c0.st[k] = (int)rnd() * 1e-4;
            for (uint32_t q = SCR; q < SCR + SCRN; q += 4) WR32(q, (rnd() & pm) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd()));
            for (uint32_t q = STK; q < STK + STKN; q += 4) WR32(q, (rnd() & sm) ? SCR + (rnd() % (SCRN - 64)) : nn(rnd()));
            Out res[2];
            for (int v = 0; v < 2; v++) {
                memset(out, 0, sizeof *out);
                pid_t p = getenv("DT_NOFORK") ? (v == atoi(getenv("DT_NOFORK")) && t == trials - 1 ? 0 : 1) : fork();   /* DT_NOFORK=0/1: só essa versão, para o gdb */
                if (!p) { use_a64 = v; soft = t & 1; run(v ? fx : fc, &c0); _exit(0); }
                int st; waitpid(p, &st, 0);
                if (!WIFEXITED(st)) out->crashed = 100 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
                res[v] = *out;
            }
            if ((res[0].crashed && res[1].crashed) || res[0].crashed == 114 || res[1].crashed == 114) { both_crash++; continue; }   /* 114 = tempo esgotado */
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
