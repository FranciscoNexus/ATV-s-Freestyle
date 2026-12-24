#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "../../runtime/cpu.h"
#include "xl.h"

const char *const XL_HELPER_NAMES[16] = { "add", "sub", "adc", "sbb", "and", "or", "xor", "inc", "dec", "neg",
                                          "shl", "shr", "sar", "rol", "ror", "imul" };
#define GOT_BYTES ((size_t)((XL_GOT_N * 8 + 4095) & ~4095))

int xl_init(Xl *x, const uint8_t *mem) {
    memset(x, 0, sizeof *x);
    x->mem = mem;
    if (cs_open(CS_ARCH_X86, CS_MODE_32, &x->cs) != CS_ERR_OK) return -1;
    cs_option(x->cs, CS_OPT_DETAIL, CS_OPT_ON);
    return 0;
}
void xl_add_func(Xl *x, uint32_t addr, uint32_t off) {
    if (x->nfuncs == x->capfuncs) { x->capfuncs = x->capfuncs ? x->capfuncs * 2 : 1024; x->funcs = realloc(x->funcs, x->capfuncs * sizeof *x->funcs); }
    x->funcs[x->nfuncs].addr = addr; x->funcs[x->nfuncs].off = off; x->nfuncs++;
}
size_t xl_code_offset(void) { return GOT_BYTES; }
void xl_add_call_fix(Xl *x, uint32_t at, uint32_t target) {
    if (x->ncfix == x->capcfix) { x->capcfix = x->capcfix ? x->capcfix * 2 : 4096; x->cfix = realloc(x->cfix, x->capcfix * sizeof *x->cfix); }
    x->cfix[x->ncfix].at = at; x->cfix[x->ncfix].target = target; x->ncfix++;
}
static int fcmp(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }

/* mesma ordem do HR de xl.c */
static const uint8_t HR[8] = { 23, 24, 25, 26, 27, 28, 21, 29 };
static void regs_out(Code *c) { for (int r = 0; r < 8; r += 2) a_stpw(c, HR[r], HR[r + 1], 19, (uint32_t)r * 4); xl_top_out(c); }
static void regs_in(Code *c) {
    for (int r = 0; r < 8; r += 2) a_ldpw(c, HR[r], HR[r + 1], 19, (uint32_t)r * 4);
    a64(c, 0x8B204000u | (uint32_t)HR[4] << 16 | 20u << 5 | HR[4]);     /* x27 = M + esp */
    xl_top_in(c);
}
static int find(const Xl *x, uint32_t t) {
    int lo = 0, hi = x->nfuncs;
    while (lo < hi) { int m = (lo + hi) / 2; if (x->funcs[m].addr < t) lo = m + 1; else hi = m; }
    return lo < x->nfuncs && x->funcs[lo].addr == t ? lo : -1;
}
static uint32_t page_adrp(uint32_t at, int rd, uint32_t dst) {   /* dst = posição em bytes no bloco (alinhado a página) */
    return enc_adrp(rd, (int64_t)(dst >> 12) - (int64_t)((GOT_BYTES + (size_t)at * 4) >> 12));
}
/* rotinas comuns, chamadas resolvidas e lugar da tabela de chamadas indiretas */
static void finish(Xl *x) {
    if (x->done) return;
    x->done = 1;
    Code *c = &x->code;
    qsort(x->funcs, x->nfuncs, sizeof *x->funcs, fcmp);
    /* enter: C chama uma função traduzida (x0 = CPU*, x17 = corpo) */
    x->l_enter = (uint32_t)c->n;
    a_stp_pre(c, 29, 30, SP, -96);
    for (int r = 19; r < 29; r += 2) a_stp(c, r, r + 1, SP, 16 + 8 * (r - 19));
    a_movrx(c, 19, 0);
    a64(c, page_adrp((uint32_t)c->n, 20, 0));
    a_ldrx_i(c, 20, 20, XL_GOT_M * 8);
    regs_in(c); a_blr(c, 17); regs_out(c);
    for (int r = 27; r >= 19; r -= 2) a_ldp(c, r, r + 1, SP, 16 + 8 * (r - 19));
    a_ldp_post(c, 29, 30, SP, 96);
    a_ret(c);
    /* tr: código traduzido chama o que está fora do bloco (w1 = alvo) pelo rt_call */
    x->l_tr = (uint32_t)c->n;
    a64(c, 0xF81F0FFEu);                                        /* str x30, [sp, #-16]! */
    regs_out(c); a_movrx(c, 0, 19); a64(c, page_adrp((uint32_t)c->n, 16, 0)); a_ldrx_i(c, 16, 16, XL_GOT_CALL * 8); a_blr(c, 16); regs_in(c);
    a64(c, 0xF84107FEu); a_ret(c);                              /* ldr x30, [sp], #16 */
    /* disp: chamada indireta (w1 = alvo): tabela por endereço / 16; não achou, tr */
    int k = 8;
    if (x->nfuncs) while (k < 18 && (1u << k) * 16u < x->funcs[x->nfuncs - 1].addr - x->funcs[0].addr) k++;
    x->tab_n = 1u << k;
    x->l_disp = (uint32_t)c->n;
    /* no módulo grande, antes, a tabelinha da thread (CPU.icall): cabe no L1 */
    int ic = k >= 16; uint32_t j_miss = 0;
    if (ic) {
        a64(c, 0x4A402800u | 1u << 16 | 1u << 5 | 2);           /* eor w2, w1, w1, lsr #10 */
        a_ubfmw(c, 2, 2, 4, 4 + XL_IC_BITS - 1);
        a64(c, 0x8B000C00u | 2u << 16 | 19u << 5 | 2);          /* add x2, x19, x2, lsl #3 */
        a_ldrx_i(c, 16, 2, (uint32_t)offsetof(CPU, icall));
        a_cmpw(c, 16, 1);
        j_miss = (uint32_t)c->n; a64(c, 0);
        a64(c, 0xD360FC00u | 16u << 5 | 16);
        a64(c, page_adrp((uint32_t)c->n, 17, 0));
        a64(c, 0x8B000000u | 16u << 16 | 17u << 5 | 16); a_br(c, 16);
        c->p[j_miss] = enc_bcond((int32_t)((uint32_t)c->n - j_miss), CC_NE);
    }
    a_ubfmw(c, 16, 1, 4, 4 + k - 1);
    uint32_t p_adrp = (uint32_t)c->n; a64(c, 0);
    a64(c, 0xF8607800u | 16u << 16 | 17u << 5 | 16);            /* ldr x16, [x17, x16, lsl #3] */
    a_cmpw(c, 16, 1);
    a64(c, enc_bcond((int32_t)x->l_tr - (int32_t)c->n, CC_NE));
    if (ic) a_strx_i(c, 16, 2, (uint32_t)offsetof(CPU, icall));
    a64(c, 0xD360FC00u | 16u << 5 | 16);                        /* lsr x16, x16, #32 */
    a64(c, page_adrp((uint32_t)c->n, 17, 0));
    a64(c, 0x8B000000u | 16u << 16 | 17u << 5 | 16); a_br(c, 16);
    /* chamadas diretas; alvo fora do bloco (ou trocado pelo runtime): um toco por alvo */
    uint32_t nv = 1; while (nv < (uint32_t)x->ncfix + 16) nv <<= 1;
    struct { uint32_t t, at; } *v = calloc(nv, sizeof *v);
    for (int i = 0; i < x->ncfix; i++) {
        uint32_t t = x->cfix[i].target, at = x->cfix[i].at, dst; int j;
        if (t == XL_T_DISP) dst = x->l_disp;
        else if (t == XL_T_ENTER) dst = x->l_enter;
        else if ((j = find(x, t)) >= 0 && !(x->is_override && x->is_override(x, t))) dst = x->funcs[j].off + 2;   /* entrada de dentro */
        else {
            uint32_t h = (t * 2654435761u) & (nv - 1);
            while (v[h].t && v[h].t != t) h = (h + 1) & (nv - 1);
            if (!v[h].t) { v[h].t = t; v[h].at = (uint32_t)c->n; a_movw(c, 1, t); a64(c, enc_b((int32_t)x->l_tr - (int32_t)c->n)); }
            dst = v[h].at;
        }
        int32_t d = (int32_t)dst - (int32_t)at;
        c->p[at] = c->p[at] >> 31 ? enc_bl(d) : enc_b(d);
    }
    free(v);
    while ((GOT_BYTES + c->n * 4) & 4095) a64(c, 0xD503201Fu);  /* tabela no começo de uma página */
    x->tab_at = (uint32_t)(GOT_BYTES + c->n * 4);
    c->p[p_adrp] = page_adrp(p_adrp, 17, x->tab_at);
}
size_t xl_size(Xl *x) { finish(x); return x->tab_at + (size_t)x->tab_n * 8; }

size_t xl_link(Xl *x, uint8_t *out, size_t cap, const uint64_t *got) {
    size_t n = xl_size(x);
    if (cap < n) return 0;
    memset(out, 0, GOT_BYTES);
    memcpy(out, got, XL_GOT_N * 8);
    memcpy(out + GOT_BYTES, x->code.p, x->code.n * 4);
    uint64_t *tab = (uint64_t *)(out + x->tab_at);
    memset(tab, 0, (size_t)x->tab_n * 8);
    tab[0] = 0x10;                       /* vazio: um endereço que nunca cai nesta posição */
    for (int i = 0; i < x->nfuncs; i++) {
        uint32_t a = x->funcs[i].addr, h = (a >> 4) & (x->tab_n - 1);
        if (!(tab[h] >> 32) && !(x->is_override && x->is_override(x, a)))
            tab[h] = (uint64_t)(GOT_BYTES + (x->funcs[i].off + 2) * 4) << 32 | a;
    }
    return n;
}
