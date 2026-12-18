/* Fase 3: código do Pure.exe traduzido no próprio aparelho (recomp/a64).
   Na primeira execução traduz o exe do usuário e grava o bloco num cache;
   nas seguintes só carrega o cache. Compilado só com -DATV_XL. */
#ifdef ATV_XL
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include "rt.h"
#include "diag.h"
#include "../recomp/a64/xl.h"

/* funções trocadas pelo runtime (mesma lista do OVERRIDES do gen.py, só as do exe) */
#define OVR_LIST(X) X(6950c0) X(698960) X(494520) X(4ca5a0) X(646750) X(6476a0) X(42a790)
#define DECL(a) void F_##a(CPU *c);
OVR_LIST(DECL)
#define ENT(a) { 0x##a##u, F_##a },
static const FuncEntry OVR[] = { OVR_LIST(ENT) };
#define NOVR (sizeof OVR / sizeof OVR[0])

static XlOut X;
static uint8_t *code;
GuestFn rt_xl_fn(uint32_t a) {
    int lo = 0, hi = X.nfuncs;
    while (lo < hi) { int m = (lo + hi) / 2; if (X.funcs[m].addr < a) lo = m + 1; else hi = m; }
    return lo < X.nfuncs && X.funcs[lo].addr == a ? (GuestFn)(code + X.funcs[lo].off * 4) : NULL;
}
/* a versão original (traduzida) que cada troca chama por dentro */
#define GEN(a) void F_##a##_gen(CPU *c) { static GuestFn f; if (!f) f = rt_xl_fn(0x##a##u); f(c); }
OVR_LIST(GEN)

/* instrução que o tradutor não soube traduzir (o código gerado passa só o endereço) */
static void xl_unimpl(CPU *c, uint32_t a) { rt_unimpl(c, a, "instrução sem tradução A64"); }

static void *alloc_rw(size_t n) {
    void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void prog(int d, int n) {
    static int last = -1; int pc = n ? d * 100 / n : 100;
    if (pc / 10 != last) { last = pc / 10; fprintf(stderr, "[xl] traduzindo: %d%%\n", pc); }
}

int rt_xl_init(const char *exe, FuncEntry **out, unsigned *nout) {
    const char *an = getenv("ATV_XL_ANALYSIS"); if (!an || !*an) an = "pure_an.txt";
    const char *cdir = getenv("ATV_XL_CACHE"); if (!cdir || !*cdir) cdir = ".";
    char cpath[4096]; snprintf(cpath, sizeof cpath, "%s/pure_a64.bin", cdir);
    double t0 = now();
    uint32_t id = xl_cache_id(exe, an);
    int r = getenv("ATV_XL_REBUILD") ? -1 : xl_load(cpath, &X, id, alloc_rw);
    if (r == 0) {
        fprintf(stderr, "[xl] cache carregado: %s (%d funções, %zu KB)\n", cpath, X.nfuncs, X.size >> 10);
    } else {
        XlOut b;
        mkdir(cdir, 0755);
        int e = xl_make_cache(exe, an, cpath, prog, &b);
        if (e) { diag("falha", "tradutor: erro %d (exe %s, análise %s)", e, exe, an); return -1; }
        fprintf(stderr, "[xl] tradução: %d funções, %u recusadas, %u avisos, %zu KB, %.1f s\n", b.nfuncs, b.nfail, b.nunimpl, b.size >> 10, now() - t0);
        diag("tradutor", "Pure.exe traduzido: %d funções, %u recusadas, %.1f s", b.nfuncs, b.nfail, now() - t0);
        X = b; X.blob = alloc_rw(b.size); memcpy(X.blob, b.blob, b.size); free(b.blob);
    }
    uint64_t got[XL_GOT_N]; xl_fill_got(got, M, (void *)rt_call, (void *)xl_unimpl);
    memcpy(X.blob, got, sizeof got);
    if (mprotect(X.blob, X.size, PROT_READ | PROT_EXEC)) { perror("mprotect"); diag("falha", "tradutor: sem permissão de execução"); return -1; }
    __builtin___clear_cache((char *)X.blob, (char *)X.blob + X.size);
    code = X.blob + xl_code_offset();
    FuncEntry *e = malloc(sizeof *e * X.nfuncs);
    for (int i = 0; i < X.nfuncs; i++) {
        e[i].addr = X.funcs[i].addr; e[i].fn = (GuestFn)(code + X.funcs[i].off * 4);
        for (size_t k = 0; k < NOVR; k++) if (OVR[k].addr == e[i].addr) e[i].fn = OVR[k].fn;
    }
    *out = e; *nout = X.nfuncs;
    fprintf(stderr, "[xl] pronto em %.2f s\n", now() - t0);
    return 0;
}

/* diagnóstico: endereço do host dentro do código traduzido -> função x86 */
int rt_xl_describe(uintptr_t pc, char *out, size_t n) {
    if (!code || pc < (uintptr_t)code || pc >= (uintptr_t)X.blob + X.size) return 0;
    uint32_t off = (uint32_t)((pc - (uintptr_t)code) / 4);
    int best = -1;   /* funcs está ordenado por endereço x86, não por posição: busca linear */
    for (int i = 0; i < X.nfuncs; i++) if (X.funcs[i].off <= off && (best < 0 || X.funcs[i].off > X.funcs[best].off)) best = i;
    if (best < 0) return 0;
    snprintf(out, n, "(código traduzido: função x86 0x%08x + instrução A64 %u, posição 0x%x)", X.funcs[best].addr, off - X.funcs[best].off, off * 4);
    return 1;
}
#endif
