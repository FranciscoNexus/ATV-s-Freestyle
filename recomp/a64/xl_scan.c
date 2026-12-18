/* Fase 3: descoberta dos inícios de função no aparelho, igual ao gen.py
   (pointer_seeds + exports + entrada + collect_call_targets). A análise que
   vem no APK (análise do angr, só endereços) entra como raízes extras. */
#include <stdlib.h>
#include <string.h>
#include <capstone/capstone.h>
#include "xl.h"

static int in_code(const XlImage *im, uint32_t v) {
    for (int i = 0; i < im->nsec; i++)
        if ((im->sec[i].flags & 0x20000000u) && v >= im->sec[i].va && v < im->sec[i].va + im->sec[i].vsize) return 1;
    return 0;
}
static uint8_t at(const XlImage *im, uint32_t a) { return im->mem[a]; }
static void push(XlSet *s, uint32_t v) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 4096; s->v = realloc(s->v, s->cap * 4); }
    s->v[s->n++] = v;
}
static int ucmp(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
void xl_set_sort(XlSet *s) {
    qsort(s->v, s->n, 4, ucmp);
    int k = 0; for (int i = 0; i < s->n; i++) if (!k || s->v[k - 1] != s->v[i]) s->v[k++] = s->v[i];
    s->n = k;
}
int xl_set_has(const XlSet *s, uint32_t v) {
    int lo = 0, hi = s->n;
    while (lo < hi) { int m = (lo + hi) / 2; if (s->v[m] < v) lo = m + 1; else hi = m; }
    return lo < s->n && s->v[lo] == v;
}

static void pointer_seeds(const XlImage *im, XlSet *out) {
    for (int i = 0; i < im->nsec; i++) {
        const XlSec *s = &im->sec[i];
        uint32_t len = s->rawsize;
        if (!strcmp(s->name, ".rdata") || !strcmp(s->name, ".data")) {
            for (uint32_t k = 0; k + 3 < len; k += 4) {
                uint32_t v; memcpy(&v, im->mem + s->va + k, 4);
                if (in_code(im, v)) {
                    uint8_t prev = at(im, v - 1);
                    if (v % 16 == 0 || prev == 0xCC || prev == 0xC3 || prev == 0xC2 || prev == 0x90) push(out, v);
                }
            }
        } else if (s->flags & 0x20000000u) {
            for (uint32_t k = 0; k + 4 < len; k++) {
                uint8_t op = at(im, s->va + k);
                if (op == 0x68 || (op >= 0xB8 && op <= 0xBF)) {
                    if (k + 5 > len) continue;
                    uint32_t v; memcpy(&v, im->mem + s->va + k + 1, 4);
                    if (in_code(im, v)) {
                        uint8_t prev = at(im, v - 1);
                        if (v % 16 == 0 || prev == 0xCC || prev == 0xC3 || prev == 0xC2 || prev == 0x90) push(out, v);
                    }
                }
            }
        }
    }
}

static int is_term(const char *m) {
    return !strcmp(m, "ret") || !strcmp(m, "jmp") || !strcmp(m, "hlt") || !strcmp(m, "int3") || !strcmp(m, "iretd") ||
           !strcmp(m, "ljmp") || !strcmp(m, "ud2");
}
static void call_targets(const XlImage *im, const XlSet *roots, XlSet *out) {
    csh h; cs_open(CS_ARCH_X86, CS_MODE_32, &h);   /* sem detalhes, como o disasm_lite */
    uint32_t lo = im->base, hi = im->base + im->size;
    uint8_t *seen = calloc((hi - lo + 7) / 8, 1);
    uint32_t *work = malloc(1 << 20); int cap = (1 << 20) / 4;
    cs_insn *in = cs_malloc(h);
    for (int r = 0; r < roots->n; r++) {
        int nw = 0; work[nw++] = roots->v[r];
        while (nw) {
            uint32_t a = work[--nw];
            while (in_code(im, a) && !((seen[(a - lo) >> 3] >> ((a - lo) & 7)) & 1)) {
                seen[(a - lo) >> 3] |= 1 << ((a - lo) & 7);
                const uint8_t *p = im->mem + a; size_t n = 16; uint64_t ad = a;
                if (!cs_disasm_iter(h, &p, &n, &ad, in)) break;
                const char *m = in->mnemonic;
                uint32_t nxt = a + in->size;
                if (!strncmp(in->op_str, "0x", 2) && (!strcmp(m, "call") || m[0] == 'j' || !strncmp(m, "loop", 4))) {
                    char *e; unsigned long t = strtoul(in->op_str, &e, 16);
                    if (*e == 0) {
                        if (!strcmp(m, "call")) { if (in_code(im, (uint32_t)t)) push(out, (uint32_t)t); }
                        else if (nw < cap) work[nw++] = (uint32_t)t;
                    }
                }
                size_t ml = strlen(m);
                if (!strcmp(m, "jmp") || (ml >= 3 && !strcmp(m + ml - 3, "ret")) || is_term(m)) break;
                a = nxt;
            }
        }
    }
    cs_free(in, 1); cs_close(&h); free(seen); free(work);
}

void xl_scan(const XlImage *im, const XlSet *angr, XlSet *fset, XlSet *roots) {
    memset(fset, 0, sizeof *fset); memset(roots, 0, sizeof *roots);
    XlSet seeds = { 0 };
    pointer_seeds(im, &seeds);
    for (int i = 0; i < seeds.n; i++) push(fset, seeds.v[i]);
    for (int i = 0; i < im->nexp; i++) if (in_code(im, im->exp[i])) push(fset, im->exp[i]);
    push(fset, im->entry);
    /* raízes = angr | sementes | entrada */
    for (int i = 0; i < angr->n; i++) push(roots, angr->v[i]);
    for (int i = 0; i < seeds.n; i++) push(roots, seeds.v[i]);
    push(roots, im->entry);
    xl_set_sort(roots);
    XlSet ct = { 0 };
    call_targets(im, roots, &ct);
    for (int i = 0; i < ct.n; i++) push(fset, ct.v[i]);
    xl_set_sort(fset);
    for (int i = 0; i < fset->n; i++) push(roots, fset->v[i]);
    xl_set_sort(roots);
    free(seeds.v); free(ct.v);
}
