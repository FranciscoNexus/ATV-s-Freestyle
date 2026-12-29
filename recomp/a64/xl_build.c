/* Fase 3: tradução de um módulo inteiro (todas as raízes) num bloco único,
   e o arquivo de cache desse bloco. Usado pelo runtime no aparelho. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xl.h"

typedef struct { const XlImage *im; uint8_t *isf; const XlJt *jt; int njt; int (*ovr)(uint32_t); } Ctx;

static int b_is_func(Xl *x, uint32_t a) {
    Ctx *c = x->user;
    if (a < c->im->base || a >= c->im->base + c->im->size) return 0;
    a -= c->im->base;
    return (c->isf[a >> 3] >> (a & 7)) & 1;
}
static int b_jt(Xl *x, uint32_t a, const uint32_t **t) {
    Ctx *c = x->user; int lo = 0, hi = c->njt;
    while (lo < hi) { int m = (lo + hi) / 2; if (c->jt[m].addr < a) lo = m + 1; else hi = m; }
    if (lo < c->njt && c->jt[lo].addr == a) { *t = c->jt[lo].t; return c->jt[lo].n; }
    return 0;
}
static int b_ovr(Xl *x, uint32_t a) { Ctx *c = x->user; return c->ovr && c->ovr(a); }
static int jtcmp(const void *a, const void *b) { uint32_t x = ((const XlJt *)a)->addr, y = ((const XlJt *)b)->addr; return x < y ? -1 : x > y; }

int xl_build(const XlImage *im, const XlSet *roots, const XlSet *fset, XlJt *jt, int njt,
             int (*is_override)(uint32_t), void (*progress)(int, int), XlOut *o) {
    memset(o, 0, sizeof *o);
    Ctx c = { im, calloc((im->size + 7) / 8, 1), jt, njt, is_override };
    qsort(jt, njt, sizeof *jt, jtcmp);
    for (int i = 0; i < fset->n; i++) {
        uint32_t a = fset->v[i] - im->base;
        if (a < im->size) c.isf[a >> 3] |= 1 << (a & 7);
    }
    Xl *x = calloc(1, sizeof *x);
    if (xl_init(x, im->mem)) { free(c.isf); free(x); return -1; }
    x->no_flagopt = getenv("XL_NO_FLAGOPT") != NULL;     /* diagnóstico */
    x->no_x87inline = getenv("XL_NO_X87INLINE") != NULL;
    /* FMOD (fmodex em 0x03000000, fmod_event em 0x03200000) tem threads que
       dependem da ordem de memória do x86 */
    x->tso = im->base >= 0x03000000u && im->base < 0x03300000u && !getenv("XL_NO_TSO");
    x->user = &c; x->is_func = b_is_func; x->jt = b_jt; x->is_override = b_ovr;
    for (int i = 0; i < im->nsec && x->ncode < 16; i++)
        if (im->sec[i].flags & 0x20000000u) { x->code_lo[x->ncode] = im->sec[i].va; x->code_hi[x->ncode] = im->sec[i].va + im->sec[i].vsize; x->ncode++; }
    x->img_lo = im->base; x->img_hi = im->base + im->size;
    for (int i = 0; i < roots->n; i++) {
        uint32_t fa = roots->v[i], end = 0;
        for (int k = 0; k < x->ncode; k++) if (fa >= x->code_lo[k] && fa < x->code_hi[k]) end = x->code_hi[k];
        if (!end) { o->nfail++; continue; }
        uint32_t lim = 0x2000; if (fa + lim > end) lim = end - fa;
        int r = xl_func(x, fa, lim);
        if (r && x->err && !strcmp(x->err, "função longa demais")) {
            x->err = NULL; lim = 0x20000; if (fa + lim > end) lim = end - fa; r = xl_func(x, fa, lim);
        }
        if (r) {
            if (o->nfail < 8) fprintf(stderr, "[xl] não traduzi 0x%08x: %s em 0x%08x\n", fa, x->err ? x->err : "?", x->err_addr);
            o->nfail++; x->err = NULL;
        }
        if (progress && (i & 255) == 0) progress(i, roots->n);
    }
    o->nunimpl = x->n_unimpl;
    o->size = xl_size(x);
    o->blob = calloc(1, o->size);
    uint64_t got[XL_GOT_N]; memset(got, 0, sizeof got);
    xl_link(x, o->blob, o->size, got);      /* funcs fica ordenado aqui */
    o->nfuncs = x->nfuncs;
    o->funcs = malloc(sizeof *o->funcs * (x->nfuncs ? x->nfuncs : 1));
    for (int i = 0; i < x->nfuncs; i++) { o->funcs[i].addr = x->funcs[i].addr; o->funcs[i].off = x->funcs[i].off; }
    if (progress) progress(roots->n, roots->n);
    cs_close(&x->cs);
    free(x->code.p); free(x->funcs); free(x->eaxm); free(x->cfix); free(x); free(c.isf);
    return 0;
}

/* arquivo de cache: cabeçalho, tabela de funções, bloco (GOT zerada) */
typedef struct { char magic[4]; uint32_t ver, id, nfuncs, size, code_off; } Hdr;
int xl_save(const char *path, const XlOut *o, uint32_t id) {
    char tmp[4096]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    Hdr h = { { 'A', 'T', 'V', 'X' }, XL_CACHE_VER, id, (uint32_t)o->nfuncs, (uint32_t)o->size, (uint32_t)xl_code_offset() };
    int ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(o->funcs, sizeof *o->funcs, o->nfuncs, f) == (size_t)o->nfuncs &&
             fwrite(o->blob, 1, o->size, f) == o->size;
    if (fclose(f) || !ok) { remove(tmp); return -1; }
    return rename(tmp, path);
}
int xl_load(const char *path, XlOut *o, uint32_t id, void *(*alloc_exec)(size_t)) {
    memset(o, 0, sizeof *o);
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    Hdr h;
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, "ATVX", 4) || h.ver != XL_CACHE_VER || h.id != id ||
        h.code_off != xl_code_offset()) { fclose(f); return -2; }
    o->nfuncs = h.nfuncs; o->size = h.size;
    o->funcs = malloc(sizeof *o->funcs * (h.nfuncs ? h.nfuncs : 1));
    o->blob = alloc_exec ? alloc_exec(h.size) : malloc(h.size);
    if (!o->blob || fread(o->funcs, sizeof *o->funcs, h.nfuncs, f) != h.nfuncs || fread(o->blob, 1, h.size, f) != h.size) {
        fclose(f); free(o->funcs); o->funcs = NULL; return -3;
    }
    fclose(f);
    return 0;
}

/* identificação do arquivo de entrada (FNV-1a de 32 bits) */
uint32_t xl_hash(const uint8_t *p, size_t n, uint32_t h) {
    if (!h) h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

/* análise que vem no APK (só endereços): "f <addr>" e "j <addr> <n> <alvos...>" */
int xl_read_analysis(const char *path, XlSet *angr, XlJt **jt, int *njt) {
    FILE *f = fopen(path, "r"); if (!f) return -1;
    memset(angr, 0, sizeof *angr); *jt = NULL; *njt = 0; int cap = 0;
    char k[4]; unsigned a;
    while (fscanf(f, "%3s %x", k, &a) == 2) {
        if (k[0] == 'f') {
            if (angr->n == angr->cap) { angr->cap = angr->cap ? angr->cap * 2 : 4096; angr->v = realloc(angr->v, angr->cap * 4); }
            angr->v[angr->n++] = a;
        } else if (k[0] == 'j') {
            int n; if (fscanf(f, "%d", &n) != 1 || n < 0 || n > 65536) break;
            if (*njt == cap) { cap = cap ? cap * 2 : 256; *jt = realloc(*jt, cap * sizeof **jt); }
            XlJt *j = &(*jt)[(*njt)++]; j->addr = a; j->n = n; j->t = malloc(4 * (n + 1));
            for (int i = 0; i < n; i++) { unsigned v; if (fscanf(f, "%x", &v) != 1) v = 0; j->t[i] = v; }
        }
    }
    fclose(f);
    xl_set_sort(angr);
    return 0;
}

/* id do cache: versão do tradutor + exe + análise */
static uint32_t file_hash(const char *p, uint32_t h) {
    FILE *f = fopen(p, "rb"); if (!f) return h ^ 0xdead;
    static uint8_t buf[1 << 16]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) h = xl_hash(buf, n, h);
    fclose(f); return h;
}
uint32_t xl_cache_id(const char *exe, uint32_t base, const char *an) {
    uint32_t h = file_hash(an, file_hash(exe, xl_hash((const uint8_t *)XL_REV, strlen(XL_REV), 0)));
    return xl_hash((const uint8_t *)&base, 4, h);
}

/* funções trocadas pelo runtime (OVERRIDES do gen.py):
   chamadas para elas sempre passam pelo rt_call */
const uint32_t XL_OVR[] = { 0x5397f0, 0x4f4260, 0x4f0180, 0x4f7da0, 0x4f8360, 0x7228d0, 0x722ae0, 0x411ff0, 0x540270, 0x4c9310, 0x4f9600, 0x4cd220, 0x4dfbc0, 0x4dfbf0, 0x4f23c0, 0x423790, 0x422800, 0x55a6c0, 0x4eae40, 0x40b300, 0x4d8220, 0x4d9530, 0x4d96a0, 0x4d4de0, 0x4d5040, 0x52df70, 0x4e9d20, 0x4e95c0, 0x454f60, 0x4f5500, 0x44f010, 0x45e890, 0x44e0c0, 0x41ce10, 0x6450b0, 0x467640, 0x330ee20, 0x3313790, 0x6950c0, 0x698960, 0x494520, 0x4ca5a0, 0x646750, 0x6476a0, 0x42a790, 0x3008fdb, 0x3009083, 0x4e17b0, 0x42af80, 0x427e10, 0x42c060, 0x3210d00, 0x3209e60, 0x3219c30, 0x3210e40, 0x32144d0, 0x3206b40, 0x3205eb0, 0x41f350, 0x420790, 0x41ff60, 0x629740, 0x59f880, 0x497a40, 0x497df0, 0x46ab10, 0x4f7b40, 0x5f9930, 0x423060, 0x496ef0, 0x624d30, 0x624dc0, 0x624e50, 0x624ed0, 0x5a29b0, 0x6435f0, 0x641a40, 0x305288f, 0x307c7b0, 0x305c2c0, 0x304049d, 0x303f3a5, 0x303f371, 0x61c7c0, 0x63ed90, 0x4ca730, 0x4f9f30, 0x4e7a80, 0x4e51e0, 0x72cd90, 0x725230, 0x721cd0, 0x4b6420, 0x4aa260, 0x411970, 0x422460, 0x41faf0, 0x7485b0, 0 };
int xl_is_ovr(uint32_t a) { for (int i = 0; XL_OVR[i]; i++) if (XL_OVR[i] == a) return 1; return 0; }

/* tudo de uma vez: lê o exe e a análise, descobre, traduz e grava o cache */
int xl_make_cache(const char *exe, uint32_t base, const char *an, const char *out, void (*progress)(int, int), XlOut *res) {
    XlImage im; uint8_t *al;
    if (xl_pe_load_at(exe, base, &im, &al)) return -1;
    XlSet angr, fset, roots; XlJt *jt; int njt;
    if (xl_read_analysis(an, &angr, &jt, &njt)) { free(al); return -2; }
    xl_scan(&im, &angr, &fset, &roots);
    int r = xl_build(&im, &roots, &fset, jt, njt, xl_is_ovr, progress, res);
    if (!r && out && xl_save(out, res, xl_cache_id(exe, base, an))) r = -3;
    free(al); free(im.exp); free(angr.v); free(fset.v); free(roots.v);
    for (int i = 0; i < njt; i++) free(jt[i].t);
    free(jt);
    return r;
}

/* o cache existe e serve para estes arquivos? (só lê o cabeçalho) */
int xl_cache_ok(const char *path, uint32_t id) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    Hdr h; int ok = fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, "ATVX", 4) && h.ver == XL_CACHE_VER && h.id == id &&
                    h.code_off == xl_code_offset();
    if (ok) { fseek(f, 0, SEEK_END); ok = (size_t)ftell(f) == sizeof h + (size_t)h.nfuncs * 8 + h.size; }
    fclose(f); return ok;
}
