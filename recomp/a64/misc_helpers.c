/* Fase 3: demais instruções com semântica do runtime/x86ops.h, chamadas pelo
   código A64 como h(c, a, b, d) -> resultado. A ordem segue enum XlMisc (xl.h). */
#include "../../runtime/x86ops.h"
#include "xl.h"

#define W3(N, F8, F16, F32) \
    static uint32_t N##8(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)b; (void)d; F8(c, a); return 0; } \
    static uint32_t N##16(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)b; (void)d; F16(c, a); return 0; } \
    static uint32_t N##32(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)b; (void)d; F32(c, a); return 0; }
W3(m_mul, MUL1_8, MUL1_16, MUL1_32)
W3(m_imul1, IMUL1_8, IMUL1_16, IMUL1_32)
W3(m_div, DIV_8, DIV_16, DIV_32)
W3(m_idiv, IDIV_8, IDIV_16, IDIV_32)
#define R3(N, F) \
    static uint32_t N##8(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)d; return F##8(c, a, b); } \
    static uint32_t N##16(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)d; return F##16(c, a, b); } \
    static uint32_t N##32(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)d; return F##32(c, a, b); }
R3(m_rcl, RCL)
R3(m_rcr, RCR)
static uint32_t m_shld(CPU *c, uint32_t a, uint32_t b, uint32_t d) { return SHLD32(c, a, b, d); }
static uint32_t m_shrd(CPU *c, uint32_t a, uint32_t b, uint32_t d) { return SHRD32(c, a, b, d); }
static uint32_t m_getflags(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)a; (void)b; (void)d; return GETFLAGS(c); }
static uint32_t m_setflags(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)b; (void)d; SETFLAGS(c, a); return 0; }
static uint32_t m_sahf(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)a; (void)b; (void)d; SAHF(c); return 0; }
static uint32_t m_lahf(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)a; (void)b; (void)d; LAHF(c); return 0; }
static uint32_t m_cpuid(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)a; (void)b; (void)d; CPUID(c); return 0; }
static uint32_t m_rdtsc(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)a; (void)b; (void)d; RDTSC(c); return 0; }
/* a = tipo (0 movs, 1 stos, 2 lods, 3 cmps, 4 scas), b = tamanho, d = rep (0, 1 rep, 2 repe, 3 repne) */
static uint32_t m_str(CPU *c, uint32_t a, uint32_t b, uint32_t d) {
    switch (a) {
    case 0: STR_MOVS(c, (int)b, (int)d); break; case 1: STR_STOS(c, (int)b, (int)d); break;
    case 2: STR_LODS(c, (int)b, (int)d); break; case 3: STR_CMPS(c, (int)b, (int)d); break;
    default: STR_SCAS(c, (int)b, (int)d); break;
    }
    return 0;
}
/* a = endereço, b = valor, d = tamanho */
static uint32_t m_xchg(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)c; return d == 1 ? XCHG8(a, b) : d == 2 ? XCHG16(a, b) : XCHG32(a, b); }
static uint32_t m_xadd(CPU *c, uint32_t a, uint32_t b, uint32_t d) {
    uint32_t old = d == 1 ? XADD8(a, b) : d == 2 ? XADD16(a, b) : XADD32(a, b);
    if (d == 1) ADD8(c, old, b); else if (d == 2) ADD16(c, old, b); else ADD32(c, old, b);
    return old;
}
static uint32_t m_cmpxchg(CPU *c, uint32_t a, uint32_t b, uint32_t d) {
    if (d == 1) CMPXCHG8(c, a, b); else if (d == 2) CMPXCHG16(c, a, b); else CMPXCHG32(c, a, b);
    return 0;
}
/* lock add/sub/or/and/xor/inc/dec em memória: a = endereço, b = valor, d = op*4 + log2(tamanho) */
static uint32_t m_lockrmw(CPU *c, uint32_t a, uint32_t b, uint32_t d) {
    int op = (int)(d >> 2), lg = (int)(d & 3); uint32_t cf = c->cf;
#define RMW(W) switch (op) { case 0: ATOMIC_RMW##W(c, a, ADD, b); break; case 1: ATOMIC_RMW##W(c, a, SUB, b); break; \
    case 2: ATOMIC_RMW##W(c, a, OR, b); break; case 3: ATOMIC_RMW##W(c, a, AND, b); break; case 4: ATOMIC_RMW##W(c, a, XOR, b); break; \
    case 5: ATOMIC_RMW##W(c, a, ADD, 1u); c->cf = cf; break; default: ATOMIC_RMW##W(c, a, SUB, 1u); c->cf = cf; break; }
    if (lg == 0) { RMW(8) } else if (lg == 1) { RMW(16) } else { RMW(32) }
    return 0;
}
static uint32_t m_bsf(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)d; c->zf = (a == 0); return a ? (uint32_t)__builtin_ctz(a) : b; }
static uint32_t m_bsr(CPU *c, uint32_t a, uint32_t b, uint32_t d) { (void)d; c->zf = (a == 0); return a ? 31u - (uint32_t)__builtin_clz(a) : b; }

void *const XL_MISC[XM_N] = {
    [XM_MUL] = (void *)m_mul8, (void *)m_mul16, (void *)m_mul32,
    [XM_IMUL1] = (void *)m_imul18, (void *)m_imul116, (void *)m_imul132,
    [XM_DIV] = (void *)m_div8, (void *)m_div16, (void *)m_div32,
    [XM_IDIV] = (void *)m_idiv8, (void *)m_idiv16, (void *)m_idiv32,
    [XM_RCL] = (void *)m_rcl8, (void *)m_rcl16, (void *)m_rcl32,
    [XM_RCR] = (void *)m_rcr8, (void *)m_rcr16, (void *)m_rcr32,
    [XM_SHLD] = (void *)m_shld, [XM_SHRD] = (void *)m_shrd, [XM_GETFLAGS] = (void *)m_getflags,
    [XM_SETFLAGS] = (void *)m_setflags, [XM_SAHF] = (void *)m_sahf, [XM_LAHF] = (void *)m_lahf,
    [XM_CPUID] = (void *)m_cpuid, [XM_RDTSC] = (void *)m_rdtsc, [XM_STR] = (void *)m_str,
    [XM_XCHG] = (void *)m_xchg, [XM_XADD] = (void *)m_xadd, [XM_CMPXCHG] = (void *)m_cmpxchg,
    [XM_LOCKRMW] = (void *)m_lockrmw, [XM_BSF] = (void *)m_bsf, [XM_BSR] = (void *)m_bsr,
};
