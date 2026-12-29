/* Fase 3: código do jogo traduzido no próprio aparelho (recomp/a64).
   Na primeira execução traduz o exe e as DLLs do usuário e grava os blocos
   num cache; nas seguintes só carrega o cache. Compilado só com -DATV_XL. */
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

/* módulos que o tradutor cobre: o exe e as DLLs do próprio jogo */
typedef struct { const char *file, *tag; uint32_t base; XlOut x; uint8_t *code; } Mod;
static Mod mods[] = {
    { "Pure.exe", "pure", 0, { 0 }, 0 },
    { "fmodex.dll", "fmodex", 0x03000000u, { 0 }, 0 },
    { "fmod_event.dll", "fmod_event", 0x03200000u, { 0 }, 0 },
    { "binkw32.dll", "binkw32", 0x03300000u, { 0 }, 0 },
};
#define NMOD (sizeof mods / sizeof mods[0])

GuestFn rt_xl_fn(uint32_t a) {
    for (size_t m = 0; m < NMOD; m++) {
        XlOut *X = &mods[m].x;
        int lo = 0, hi = X->nfuncs;
        while (lo < hi) { int k = (lo + hi) / 2; if (X->funcs[k].addr < a) lo = k + 1; else hi = k; }
        if (lo < X->nfuncs && X->funcs[lo].addr == a) return (GuestFn)(mods[m].code + X->funcs[lo].off * 4);
    }
    return NULL;
}
/* funções trocadas pelo runtime (mesma lista do OVERRIDES do gen.py) */
#define OVR_LIST(X) X(5397f0) X(4f4260) X(4f0180) X(4f7da0) X(4f8360) X(7228d0) X(722ae0) X(411ff0) X(540270) X(4c9310) X(4f9600) X(4cd220) X(4dfbc0) X(4dfbf0) X(4f23c0) X(423790) X(422800) X(55a6c0) X(4eae40) X(40b300) X(4d8220) X(4d9530) X(4d96a0) X(4d4de0) X(4d5040) X(52df70) X(4e9d20) X(4e95c0) X(454f60) X(4f5500) X(44f010) X(45e890) X(44e0c0) X(41ce10) X(6450b0) X(467640) X(330ee20) X(3313790) X(6950c0) X(698960) X(494520) X(4ca5a0) X(646750) X(6476a0) X(42a790) X(3008fdb) X(3009083) X(4e17b0) X(42af80) X(427e10) X(42c060) X(3210d00) X(3209e60) X(3219c30) X(3210e40) X(32144d0) X(3206b40) X(3205eb0) X(41f350) X(420790) X(41ff60) X(629740) X(59f880) X(497a40) X(497df0) X(46ab10) X(4f7b40) X(5f9930) X(423060) X(496ef0) X(624d30) X(624dc0) X(624e50) X(624ed0) X(5a29b0) X(6435f0) X(641a40) X(305288f) X(307c7b0) X(305c2c0) X(304049d) X(303f3a5) X(303f371) X(61c7c0) X(63ed90) X(72cd90) X(725230) X(721cd0) X(4b6420) X(4aa260) X(4ca730) X(4f9f30) X(4e7a80) X(4e51e0) X(411970) X(422460) X(41faf0) X(7485b0)
#define DECL(a) void F_##a(CPU *c);
OVR_LIST(DECL)
#define ENT(a) { 0x##a##u, F_##a },
static const FuncEntry OVR[] = { OVR_LIST(ENT) };
#define NOVR (sizeof OVR / sizeof OVR[0])
/* a versão original (traduzida) que cada troca chama por dentro, e funções
   do jogo que o runtime chama direto pelo nome */
#define GEN(a) void F_##a##_gen(CPU *c) { static GuestFn f; if (!f) f = rt_xl_fn(0x##a##u); f(c); }
OVR_LIST(GEN)
#define BYNAME(a) void F_##a(CPU *c) { static GuestFn f; if (!f) f = rt_xl_fn(0x##a##u); f(c); }
/* só quando a DLL vem do tradutor (sem o C gerado dela) */
#ifdef ATV_XL_DLLS
BYNAME(300a970) BYNAME(300aa45) BYNAME(300aa69) BYNAME(300c217)
#endif

/* instrução que o tradutor não soube traduzir (o código gerado passa só o endereço) */
static void xl_unimpl(CPU *c, uint32_t a) { rt_unimpl(c, a, "instrução sem tradução A64"); }

static void *alloc_rw(size_t n) {
    const size_t al = (size_t)1 << 21;    /* começa num múltiplo de 2 MB, para caber em páginas grandes */
    uint8_t *p = mmap(NULL, n + al, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
    p = (uint8_t *)(((uintptr_t)p + al - 1) & ~(uintptr_t)(al - 1));
    rt_huge(p, n);
    return p;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void prog(int d, int n) {
    static int last = -1; int pc = n ? d * 100 / n : 100;
    if (pc / 10 != last) { last = pc / 10; fprintf(stderr, "[xl] traduzindo: %d%%\n", pc); }
}

/* traduz (ou carrega do cache) o módulo de índice m; devolve as entradas da tabela de funções */
int rt_xl_module(int m, const char *gamedir, FuncEntry **out, unsigned *nout) {
    Mod *md = &mods[m];
    char exe[4096], an[4096], cpath[4096];
    snprintf(exe, sizeof exe, "%s/%s", gamedir, md->file);
    const char *ad = getenv("ATV_XL_ANALYSIS"); if (!ad || !*ad) ad = ".";
    snprintf(an, sizeof an, "%s/%s_an.txt", ad, md->tag);
    const char *cdir = getenv("ATV_XL_CACHE"); if (!cdir || !*cdir) cdir = ".";
    snprintf(cpath, sizeof cpath, "%s/%s_a64.bin", cdir, md->tag);
    double t0 = now();
    XlOut *X = &md->x;
    int r = getenv("ATV_XL_REBUILD") ? -1 : xl_load(cpath, X, xl_cache_id(exe, md->base, an), alloc_rw);
    if (r == 0) {
        fprintf(stderr, "[xl] %s: cache carregado (%d funções, %zu KB)\n", md->file, X->nfuncs, X->size >> 10);
    } else {
        XlOut b;
        mkdir(cdir, 0755);
        int e = xl_make_cache(exe, md->base, an, cpath, prog, &b);
        if (e) { diag("falha", "tradutor: erro %d (%s, análise %s)", e, exe, an); return -1; }
        fprintf(stderr, "[xl] %s: %d funções, %u recusadas, %u avisos, %zu KB, %.1f s\n", md->file, b.nfuncs, b.nfail, b.nunimpl, b.size >> 10, now() - t0);
        diag("tradutor", "%s traduzido: %d funções, %u recusadas, %.1f s", md->file, b.nfuncs, b.nfail, now() - t0);
        *X = b; X->blob = alloc_rw(b.size); memcpy(X->blob, b.blob, b.size); free(b.blob);
    }
    uint64_t got[XL_GOT_N]; xl_fill_got(got, M, (void *)rt_call, (void *)xl_unimpl);
    memcpy(X->blob, got, sizeof got);
    if (mprotect(X->blob, X->size, PROT_READ | PROT_EXEC)) { perror("mprotect"); diag("falha", "tradutor: sem permissão de execução"); return -1; }
    __builtin___clear_cache((char *)X->blob, (char *)X->blob + X->size);
    md->code = X->blob + xl_code_offset();
    fprintf(stderr, "[xl] %s: código em %p\n", md->file, (void *)md->code);   /* para o perfil (ATV_PROF) */
    FuncEntry *e = malloc(sizeof *e * (X->nfuncs ? X->nfuncs : 1));
    for (int i = 0; i < X->nfuncs; i++) {
        e[i].addr = X->funcs[i].addr; e[i].fn = (GuestFn)(md->code + X->funcs[i].off * 4);
        for (size_t k = 0; k < NOVR; k++) if (OVR[k].addr == e[i].addr) e[i].fn = OVR[k].fn;
    }
    *out = e; *nout = X->nfuncs;
    return 0;
}

/* Tela de preparação do APK: traduz o que faltar antes de abrir o jogo.
   Progresso em milésimos, lido pela Java a cada instante. */
static volatile int g_prog, g_mod_w0, g_mod_w;
static void prep_prog(int d, int n) { g_prog = g_mod_w0 + (n ? (int)((long long)g_mod_w * d / n) : g_mod_w); }
int rt_xl_prepare(const char *gamedir, const char *andir, const char *cdir) {
    static const int W[NMOD] = { 860, 90, 35, 15 };   /* peso aproximado de cada módulo */
    int acc = 0;
    mkdir(cdir, 0755);
    for (size_t m = 0; m < NMOD; m++) {
        char exe[4096], an[4096], cpath[4096];
        snprintf(exe, sizeof exe, "%s/%s", gamedir, mods[m].file);
        snprintf(an, sizeof an, "%s/%s_an.txt", andir, mods[m].tag);
        snprintf(cpath, sizeof cpath, "%s/%s_a64.bin", cdir, mods[m].tag);
        g_mod_w0 = acc; g_mod_w = W[m];
        if (!xl_cache_ok(cpath, xl_cache_id(exe, mods[m].base, an))) {
            XlOut b;
            int e = xl_make_cache(exe, mods[m].base, an, cpath, prep_prog, &b);
            if (e) return (int)(m + 1) * 10 - e;   /* dezena = módulo, unidade = etapa */
            free(b.blob); free(b.funcs);
        }
        acc += W[m]; g_prog = acc;
    }
    g_prog = 1000;
    return 0;
}
#ifdef __ANDROID__
#include <jni.h>
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_Recomp_nativePrepare(JNIEnv *env, jclass cls, jstring gd, jstring ad, jstring cd) {
    (void)cls;
    const char *g = (*env)->GetStringUTFChars(env, gd, 0), *a = (*env)->GetStringUTFChars(env, ad, 0), *c = (*env)->GetStringUTFChars(env, cd, 0);
    int r = rt_xl_prepare(g, a, c);
    (*env)->ReleaseStringUTFChars(env, gd, g); (*env)->ReleaseStringUTFChars(env, ad, a); (*env)->ReleaseStringUTFChars(env, cd, c);
    return r;
}
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_Recomp_nativeProgress(JNIEnv *env, jclass cls) { (void)env; (void)cls; return g_prog; }
#endif

/* medição (ATV_PROF): onde ficou o código traduzido de cada módulo, para
   dar nome aos endereços com o mesmo cache gerado no PC (atvrecomp) */
void rt_xl_ranges(FILE *out) {
    for (size_t m = 0; m < NMOD; m++) {
        XlOut *X = &mods[m].x;
        if (mods[m].code) fprintf(out, "xl %s %p %p\n", mods[m].tag, (void *)mods[m].code, (void *)((uint8_t *)X->blob + X->size));
    }
}
/* diagnóstico: endereço do host dentro do código traduzido -> função x86 */
int rt_xl_describe(uintptr_t pc, char *out, size_t n) {
    for (size_t m = 0; m < NMOD; m++) {
        XlOut *X = &mods[m].x; uint8_t *code = mods[m].code;
        if (!code || pc < (uintptr_t)code || pc >= (uintptr_t)X->blob + X->size) continue;
        uint32_t off = (uint32_t)((pc - (uintptr_t)code) / 4);
        int best = -1;   /* funcs está ordenado por endereço x86, não por posição: busca linear */
        for (int i = 0; i < X->nfuncs; i++) if (X->funcs[i].off <= off && (best < 0 || X->funcs[i].off > X->funcs[best].off)) best = i;
        if (best < 0) return 0;
        snprintf(out, n, "(código traduzido de %s: função x86 0x%08x + instrução A64 %u)", mods[m].file, X->funcs[best].addr, off - X->funcs[best].off);
        return 1;
    }
    return 0;
}
#endif
