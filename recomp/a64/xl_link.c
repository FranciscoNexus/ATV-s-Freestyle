#include <stdlib.h>
#include <string.h>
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
void xl_add_got_fix(Xl *x, uint32_t at, uint32_t kind) {
    if (x->ngfix == x->capgfix) { x->capgfix = x->capgfix ? x->capgfix * 2 : 1024; x->gfix = realloc(x->gfix, x->capgfix * sizeof *x->gfix); }
    x->gfix[x->ngfix].at = at; x->gfix[x->ngfix].kind = kind; x->ngfix++;
}
size_t xl_size(const Xl *x) { return GOT_BYTES + x->code.n * 4; }
size_t xl_link(Xl *x, uint8_t *out, size_t cap, const uint64_t *got) {
    size_t n = xl_size(x);
    if (cap < n) return 0;
    memset(out, 0, GOT_BYTES);
    memcpy(out, got, XL_GOT_N * 8);
    uint32_t *code = (uint32_t *)(out + GOT_BYTES);
    memcpy(code, x->code.p, x->code.n * 4);
    for (int i = 0; i < x->ngfix; i++) {
        if (x->gfix[i].kind != 0) continue;          /* add lo12: GOT começa na página */
        uint32_t at = x->gfix[i].at;
        int64_t pages = 0 - (int64_t)((GOT_BYTES + (size_t)at * 4) >> 12);
        code[at] = enc_adrp((int)(code[at] & 31), pages);
    }
    return n;
}
