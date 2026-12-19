/* Semântica das instruções x86 usada pelo código gerado. */
#pragma once
#include <math.h>
#include <time.h>
#include "cpu.h"

#define CALL_IND(c, t) rt_call((c), (t))
#define CALL_ADDR(c, t) rt_call((c), (t))
#define UNIMPL(c, a, s) rt_unimpl((c), (a), (s))

static inline int PF(CPU *c) { return !__builtin_parity(c->pfres & 0xFFu); }

#define SZP(c, r, W) do { uint32_t _r = (uint32_t)(r) & MASK##W; \
    (c)->zf = (_r == 0); (c)->sf = (_r >> ((W) - 1)) & 1u; (c)->pfres = _r & 0xFFu; } while (0)
#define MASK8 0xFFu
#define MASK16 0xFFFFu
#define MASK32 0xFFFFFFFFu

#define DEF_ARITH(W, ST)                                                        \
static inline uint32_t ADD##W(CPU *c, uint32_t a, uint32_t b) {                 \
    a &= MASK##W; b &= MASK##W; uint32_t r = (a + b) & MASK##W;                 \
    c->cf = r < a; c->of = (((a ^ r) & (b ^ r)) >> ((W) - 1)) & 1u;             \
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t SUB##W(CPU *c, uint32_t a, uint32_t b) {                 \
    a &= MASK##W; b &= MASK##W; uint32_t r = (a - b) & MASK##W;                 \
    c->cf = a < b; c->of = (((a ^ b) & (a ^ r)) >> ((W) - 1)) & 1u;             \
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t ADC##W(CPU *c, uint32_t a, uint32_t b) {                 \
    a &= MASK##W; b &= MASK##W; uint64_t w = (uint64_t)a + b + c->cf;           \
    uint32_t r = (uint32_t)w & MASK##W;                                         \
    c->cf = w > MASK##W; c->of = (((a ^ r) & (b ^ r)) >> ((W) - 1)) & 1u;       \
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t SBB##W(CPU *c, uint32_t a, uint32_t b) {                 \
    a &= MASK##W; b &= MASK##W; uint32_t r = (a - b - c->cf) & MASK##W;         \
    c->cf = (uint64_t)a < (uint64_t)b + c->cf;                                  \
    c->of = (((a ^ b) & (a ^ r)) >> ((W) - 1)) & 1u;                            \
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t AND##W(CPU *c, uint32_t a, uint32_t b) {                 \
    uint32_t r = a & b & MASK##W; c->cf = c->of = 0; SZP(c, r, W); return r; }  \
static inline uint32_t OR##W(CPU *c, uint32_t a, uint32_t b) {                  \
    uint32_t r = (a | b) & MASK##W; c->cf = c->of = 0; SZP(c, r, W); return r; }\
static inline uint32_t XOR##W(CPU *c, uint32_t a, uint32_t b) {                 \
    uint32_t r = (a ^ b) & MASK##W; c->cf = c->of = 0; SZP(c, r, W); return r; }\
static inline uint32_t INC##W(CPU *c, uint32_t a) {                             \
    uint32_t r = (a + 1) & MASK##W; c->of = r == (1u << ((W) - 1));             \
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t DEC##W(CPU *c, uint32_t a) {                             \
    a &= MASK##W; uint32_t r = (a - 1) & MASK##W; c->of = a == (1u << ((W) - 1));\
    SZP(c, r, W); return r; }                                                   \
static inline uint32_t NEG##W(CPU *c, uint32_t a) {                             \
    a &= MASK##W; uint32_t r = (0u - a) & MASK##W; c->cf = a != 0;              \
    c->of = a == (1u << ((W) - 1)); SZP(c, r, W); return r; }                   \
static inline uint32_t SHL##W(CPU *c, uint32_t a, uint32_t n) {                 \
    n &= 31; if (!n) return a & MASK##W; a &= MASK##W;                          \
    uint32_t r = (uint32_t)(((uint64_t)a << n) & MASK##W);                      \
    c->cf = n <= (W) ? (uint32_t)(((uint64_t)a >> ((W) - n)) & 1u) : 0;          \
    c->of = ((r >> ((W) - 1)) & 1u) ^ c->cf; SZP(c, r, W); return r; }          \
static inline uint32_t SHR##W(CPU *c, uint32_t a, uint32_t n) {                 \
    n &= 31; if (!n) return a & MASK##W; a &= MASK##W;                          \
    uint32_t r = (uint32_t)((uint64_t)a >> n);                                  \
    c->cf = (uint32_t)(((uint64_t)a >> (n - 1)) & 1u);                          \
    c->of = (a >> ((W) - 1)) & 1u; SZP(c, r, W); return r; }                    \
static inline uint32_t SAR##W(CPU *c, uint32_t a, uint32_t n) {                 \
    n &= 31; if (!n) return a & MASK##W; int32_t s = (ST)a;                     \
    uint32_t k = n > (W) - 1 ? (W) - 1 : n;                                     \
    c->cf = n >= (W) ? ((uint32_t)s >> 31) : (uint32_t)((s >> (n - 1)) & 1);    \
    uint32_t r = (uint32_t)(s >> k) & MASK##W; c->of = 0; SZP(c, r, W); return r; }\
static inline uint32_t ROL##W(CPU *c, uint32_t a, uint32_t n) {                 \
    a &= MASK##W; if (!(n & 31)) return a; n = (n & 31) % (W);                  \
    uint32_t r = n ? ((a << n) | (a >> ((W) - n))) & MASK##W : a;               \
    c->cf = r & 1u; c->of = ((r >> ((W) - 1)) & 1u) ^ c->cf; return r; }         \
static inline uint32_t ROR##W(CPU *c, uint32_t a, uint32_t n) {                 \
    a &= MASK##W; if (!(n & 31)) return a; n = (n & 31) % (W);                  \
    uint32_t r = n ? ((a >> n) | (a << ((W) - n))) & MASK##W : a;               \
    c->cf = (r >> ((W) - 1)) & 1u;                                              \
    c->of = c->cf ^ ((r >> ((W) - 2)) & 1u); return r; }                         \
static inline uint32_t RCL##W(CPU *c, uint32_t a, uint32_t n) {                 \
    a &= MASK##W; n = (n & 31) % ((W) + 1);                                     \
    while (n--) { uint32_t hi = (a >> ((W) - 1)) & 1u;                          \
        a = ((a << 1) | c->cf) & MASK##W; c->cf = hi; }                         \
    return a; }                                                                 \
static inline uint32_t RCR##W(CPU *c, uint32_t a, uint32_t n) {                 \
    a &= MASK##W; n = (n & 31) % ((W) + 1);                                     \
    while (n--) { uint32_t lo = a & 1u;                                         \
        a = (a >> 1) | (c->cf << ((W) - 1)); c->cf = lo; }                      \
    return a; }                                                                 \
static inline uint32_t IMUL##W(CPU *c, uint32_t a, uint32_t b) {                \
    int64_t p = (int64_t)(ST)a * (int64_t)(ST)b; uint32_t r = (uint32_t)p & MASK##W;\
    c->cf = c->of = (p != (int64_t)(ST)r); SZP(c, r, W); return r; }

DEF_ARITH(8, int8_t)
DEF_ARITH(16, int16_t)
DEF_ARITH(32, int32_t)

static inline uint32_t SHLD32(CPU *c, uint32_t d, uint32_t s, uint32_t n) {
    n &= 31; if (!n) return d;
    uint32_t r = (d << n) | (s >> (32 - n));
    c->cf = (d >> (32 - n)) & 1u; c->of = ((r ^ d) >> 31) & 1u; SZP(c, r, 32); return r;
}
static inline uint32_t SHRD32(CPU *c, uint32_t d, uint32_t s, uint32_t n) {
    n &= 31; if (!n) return d;
    uint32_t r = (d >> n) | (s << (32 - n));
    c->cf = (d >> (n - 1)) & 1u; c->of = ((r ^ d) >> 31) & 1u; SZP(c, r, 32); return r;
}

static inline void IMUL1_8(CPU *c, uint32_t b) {
    int16_t p = (int16_t)(int8_t)c->eax * (int8_t)b;
    c->eax = (c->eax & 0xFFFF0000u) | (uint16_t)p;
    c->cf = c->of = p != (int8_t)p;
}
static inline void IMUL1_16(CPU *c, uint32_t b) {
    int32_t p = (int32_t)(int16_t)c->eax * (int16_t)b;
    c->eax = (c->eax & 0xFFFF0000u) | ((uint32_t)p & 0xFFFFu);
    c->edx = (c->edx & 0xFFFF0000u) | (((uint32_t)p >> 16) & 0xFFFFu);
    c->cf = c->of = p != (int16_t)p;
}
static inline void IMUL1_32(CPU *c, uint32_t b) {
    int64_t p = (int64_t)(int32_t)c->eax * (int32_t)b;
    c->eax = (uint32_t)p; c->edx = (uint32_t)((uint64_t)p >> 32);
    c->cf = c->of = p != (int32_t)p;
}
static inline void MUL1_8(CPU *c, uint32_t b) {
    uint32_t p = (c->eax & 0xFFu) * (b & 0xFFu);
    c->eax = (c->eax & 0xFFFF0000u) | p; c->cf = c->of = (p >> 8) != 0;
}
static inline void MUL1_16(CPU *c, uint32_t b) {
    uint32_t p = (c->eax & 0xFFFFu) * (b & 0xFFFFu);
    c->eax = (c->eax & 0xFFFF0000u) | (p & 0xFFFFu);
    c->edx = (c->edx & 0xFFFF0000u) | (p >> 16); c->cf = c->of = (p >> 16) != 0;
}
static inline void MUL1_32(CPU *c, uint32_t b) {
    uint64_t p = (uint64_t)c->eax * b;
    c->eax = (uint32_t)p; c->edx = (uint32_t)(p >> 32); c->cf = c->of = c->edx != 0;
}
#define DIVZ(c) rt_unimpl((c), 0, "divisão por zero")
static inline void DIV_8(CPU *c, uint32_t d) {
    d &= 0xFFu; if (!d) DIVZ(c); uint32_t n = c->eax & 0xFFFFu;
    c->eax = (c->eax & 0xFFFF0000u) | ((n % d) << 8) | ((n / d) & 0xFFu);
}
static inline void DIV_16(CPU *c, uint32_t d) {
    d &= 0xFFFFu; if (!d) DIVZ(c); uint32_t n = ((c->edx & 0xFFFFu) << 16) | (c->eax & 0xFFFFu);
    c->eax = (c->eax & 0xFFFF0000u) | ((n / d) & 0xFFFFu);
    c->edx = (c->edx & 0xFFFF0000u) | (n % d);
}
static inline void DIV_32(CPU *c, uint32_t d) {
    if (!d) DIVZ(c); uint64_t n = ((uint64_t)c->edx << 32) | c->eax;
    c->eax = (uint32_t)(n / d); c->edx = (uint32_t)(n % d);
}
static inline void IDIV_8(CPU *c, uint32_t d) {
    int32_t dv = (int8_t)d; if (!dv) DIVZ(c); int32_t n = (int16_t)c->eax;
    c->eax = (c->eax & 0xFFFF0000u) | (((uint32_t)(n % dv) & 0xFFu) << 8) | ((uint32_t)(n / dv) & 0xFFu);
}
static inline void IDIV_16(CPU *c, uint32_t d) {
    int32_t dv = (int16_t)d; if (!dv) DIVZ(c);
    int32_t n = (int32_t)(((c->edx & 0xFFFFu) << 16) | (c->eax & 0xFFFFu));
    c->eax = (c->eax & 0xFFFF0000u) | ((uint32_t)(n / dv) & 0xFFFFu);
    c->edx = (c->edx & 0xFFFF0000u) | ((uint32_t)(n % dv) & 0xFFFFu);
}
static inline void IDIV_32(CPU *c, uint32_t d) {
    int64_t dv = (int32_t)d; if (!dv) DIVZ(c);
    int64_t n = (int64_t)(((uint64_t)c->edx << 32) | c->eax);
    c->eax = (uint32_t)(n / dv); c->edx = (uint32_t)(n % dv);
}

static inline uint32_t GETFLAGS(CPU *c) {
    return c->cf | 2u | ((uint32_t)PF(c) << 2) | (c->zf << 6) | (c->sf << 7) |
           (c->df << 10) | (c->of << 11) | 0x200u;
}
static inline void SETFLAGS(CPU *c, uint32_t f) {
    c->cf = f & 1u; c->pfres = (f & 4u) ? 0 : 1; c->zf = (f >> 6) & 1u;
    c->sf = (f >> 7) & 1u; c->df = (f >> 10) & 1u; c->of = (f >> 11) & 1u;
}
static inline void SAHF(CPU *c) {
    uint32_t ah = (c->eax >> 8) & 0xFFu;
    c->cf = ah & 1u; c->pfres = (ah & 4u) ? 0 : 1; c->zf = (ah >> 6) & 1u; c->sf = (ah >> 7) & 1u;
}
static inline void LAHF(CPU *c) {
    uint32_t ah = c->cf | 2u | ((uint32_t)PF(c) << 2) | (c->zf << 6) | (c->sf << 7);
    c->eax = (c->eax & 0xFFFF00FFu) | (ah << 8);
}
static inline void PUSHAD(CPU *c) {
    uint32_t sp = c->esp;
    PUSH(c, c->eax); PUSH(c, c->ecx); PUSH(c, c->edx); PUSH(c, c->ebx);
    PUSH(c, sp); PUSH(c, c->ebp); PUSH(c, c->esi); PUSH(c, c->edi);
}
static inline void POPAD(CPU *c) {
    c->edi = POP(c); c->esi = POP(c); c->ebp = POP(c); c->esp += 4;
    c->ebx = POP(c); c->edx = POP(c); c->ecx = POP(c); c->eax = POP(c);
}
static inline void CPUID(CPU *c) {
    /* CPU genérica só com FPU/TSC/CMOV: o jogo escolhe os caminhos x87 */
    switch (c->eax) {
    case 0: c->eax = 1; c->ebx = 0x756e6547; c->edx = 0x49656e69; c->ecx = 0x6c65746e; break;
    default: c->eax = 0x6f0; c->ebx = 0; c->ecx = 0; c->edx = 0x00008011; break;
    }
}
static inline void RDTSC(CPU *c) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t t = (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
    c->eax = (uint32_t)t; c->edx = (uint32_t)(t >> 32);
}

/* ---------- instruções de string ---------- */
static inline uint32_t RDn(uint32_t a, int sz) { return sz == 1 ? RD8(a) : sz == 2 ? RD16(a) : RD32(a); }
static inline void WRn(uint32_t a, uint32_t v, int sz) { if (sz == 1) WR8(a, v); else if (sz == 2) WR16(a, v); else WR32(a, v); }
static inline uint32_t SUBn(CPU *c, uint32_t a, uint32_t b, int sz) {
    return sz == 1 ? SUB8(c, a, b) : sz == 2 ? SUB16(c, a, b) : SUB32(c, a, b);
}
static inline uint32_t ACCn(CPU *c, int sz) { return sz == 1 ? (c->eax & 0xFFu) : sz == 2 ? (c->eax & 0xFFFFu) : c->eax; }
#define STEP(c, sz) ((c)->df ? (uint32_t)-(sz) : (uint32_t)(sz))
static inline void STR_MOVS(CPU *c, int sz, int rep) {
    if (rep && !c->df && c->ecx) {
        /* cópia em bloco; com sobreposição para a frente (destino logo depois da
           origem) o x86 replica o padrão: aí segue elemento a elemento */
        uint32_t n = c->ecx * (uint32_t)sz;
        if (sz == 4 || c->edi - c->esi >= n) {
            memmove(M + c->edi, M + c->esi, n);
            c->esi += n; c->edi += n; c->ecx = 0; return;
        }
    }
    do {
        if (rep && !c->ecx) break;
        WRn(c->edi, RDn(c->esi, sz), sz); c->esi += STEP(c, sz); c->edi += STEP(c, sz);
        if (rep) c->ecx--;
    } while (rep);
}
static inline void STR_STOS(CPU *c, int sz, int rep) {
    if (rep && !c->df && sz == 1 && c->ecx) {
        memset(M + c->edi, (int)(c->eax & 0xFF), c->ecx); c->edi += c->ecx; c->ecx = 0; return;
    }
    if (rep && !c->df && sz == 4 && c->ecx) {
        uint32_t v = c->eax, d = c->edi, n = c->ecx;
        if (v == 0) memset(M + d, 0, (size_t)n * 4);
        else for (uint32_t i = 0; i < n; i++) WR32(d + 4 * i, v);
        c->edi = d + 4 * n; c->ecx = 0; return;
    }
    do {
        if (rep && !c->ecx) break;
        WRn(c->edi, ACCn(c, sz), sz); c->edi += STEP(c, sz);
        if (rep) c->ecx--;
    } while (rep);
}
static inline void STR_LODS(CPU *c, int sz, int rep) {
    do {
        if (rep && !c->ecx) break;
        uint32_t v = RDn(c->esi, sz); c->esi += STEP(c, sz);
        if (sz == 4) c->eax = v; else if (sz == 2) c->eax = (c->eax & 0xFFFF0000u) | v;
        else c->eax = (c->eax & 0xFFFFFF00u) | v;
        if (rep) c->ecx--;
    } while (rep);
}
static inline void STR_CMPS(CPU *c, int sz, int rep) {
    do {
        if (rep && !c->ecx) break;
        SUBn(c, RDn(c->esi, sz), RDn(c->edi, sz), sz);
        c->esi += STEP(c, sz); c->edi += STEP(c, sz);
        if (rep) { c->ecx--; if (rep == 2 && !c->zf) break; if (rep == 3 && c->zf) break; }
    } while (rep);
}
static inline void STR_SCAS(CPU *c, int sz, int rep) {
    do {
        if (rep && !c->ecx) break;
        SUBn(c, ACCn(c, sz), RDn(c->edi, sz), sz); c->edi += STEP(c, sz);
        if (rep) { c->ecx--; if (rep == 2 && !c->zf) break; if (rep == 3 && c->zf) break; }
    } while (rep);
}

/* ---------- atômicos ---------- */
#define APTR(T, a) ((T *)(M + (a)))
static inline uint32_t XCHG8(uint32_t a, uint32_t v) { return __atomic_exchange_n(APTR(uint8_t, a), (uint8_t)v, __ATOMIC_SEQ_CST); }
static inline uint32_t XCHG16(uint32_t a, uint32_t v) { return __atomic_exchange_n(APTR(uint16_t, a), (uint16_t)v, __ATOMIC_SEQ_CST); }
static inline uint32_t XCHG32(uint32_t a, uint32_t v) { return __atomic_exchange_n(APTR(uint32_t, a), v, __ATOMIC_SEQ_CST); }
static inline uint32_t XADD32(uint32_t a, uint32_t v) { return __atomic_fetch_add(APTR(uint32_t, a), v, __ATOMIC_SEQ_CST); }
static inline uint32_t XADD16(uint32_t a, uint32_t v) { return __atomic_fetch_add(APTR(uint16_t, a), (uint16_t)v, __ATOMIC_SEQ_CST); }
static inline uint32_t XADD8(uint32_t a, uint32_t v) { return __atomic_fetch_add(APTR(uint8_t, a), (uint8_t)v, __ATOMIC_SEQ_CST); }
#define DEF_CMPXCHG(W, T, MSK)                                                   \
static inline void CMPXCHG##W(CPU *c, uint32_t a, uint32_t src) {               \
    T exp = (T)(c->eax & MSK);                                                  \
    T old = exp;                                                                \
    int ok = __atomic_compare_exchange_n(APTR(T, a), &old, (T)src, 0,           \
                                         __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);   \
    SUB##W(c, exp, ok ? exp : old);                                             \
    if (!ok) c->eax = (c->eax & ~(uint32_t)MSK) | old; }
DEF_CMPXCHG(8, uint8_t, 0xFFu)
DEF_CMPXCHG(16, uint16_t, 0xFFFFu)
DEF_CMPXCHG(32, uint32_t, 0xFFFFFFFFu)
#define ATOMIC_RMW32(c, a, OP, b) do { uint32_t *_p = APTR(uint32_t, a); uint32_t _o, _n; \
    do { _o = __atomic_load_n(_p, __ATOMIC_SEQ_CST); _n = OP##32(c, _o, b); }            \
    while (!__atomic_compare_exchange_n(_p, &_o, _n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)); } while (0)
#define ATOMIC_RMW16(c, a, OP, b) do { uint16_t *_p = APTR(uint16_t, a); uint16_t _o, _n; \
    do { _o = __atomic_load_n(_p, __ATOMIC_SEQ_CST); _n = (uint16_t)OP##16(c, _o, b); }  \
    while (!__atomic_compare_exchange_n(_p, &_o, _n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)); } while (0)
#define ATOMIC_RMW8(c, a, OP, b) do { uint8_t *_p = APTR(uint8_t, a); uint8_t _o, _n;     \
    do { _o = __atomic_load_n(_p, __ATOMIC_SEQ_CST); _n = (uint8_t)OP##8(c, _o, b); }    \
    while (!__atomic_compare_exchange_n(_p, &_o, _n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)); } while (0)

/* ---------- FPU x87 ---------- */
#define ST(i) (c->st[(c->top + (i)) & 7u])
static inline void FPUSH(CPU *c, double v) { c->top = (c->top - 1) & 7u; c->st[c->top] = v; }
static inline void FPOP(CPU *c) { c->top = (c->top + 1) & 7u; }
#ifdef ATV_TSO
static inline double LDF32(uint32_t a) { uint32_t u = RD32(a); float f; memcpy(&f, &u, 4); return f; }
static inline double LDF64(uint32_t a) { uint64_t u = RD64(a); double d; memcpy(&d, &u, 8); return d; }
static inline void STF32(uint32_t a, double v) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); WR32(a, u); }
static inline void STF64(uint32_t a, double v) { uint64_t u; memcpy(&u, &v, 8); WR64(a, u); }
#else
static inline double LDF32(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static inline double LDF64(uint32_t a) { double d; memcpy(&d, M + a, 8); return d; }
static inline void STF32(uint32_t a, double v) { float f = (float)v; memcpy(M + a, &f, 4); }
static inline void STF64(uint32_t a, double v) { memcpy(M + a, &v, 8); }
#endif
static inline double LDFS32(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static inline double LDFS64(uint32_t a) { double d; memcpy(&d, M + a, 8); return d; }
static inline void STFS32(uint32_t a, double v) { float f = (float)v; memcpy(M + a, &f, 4); }
static inline void STFS64(uint32_t a, double v) { memcpy(M + a, &v, 8); }
static inline double LDF80(uint32_t a) {
    uint64_t mant = RD64(a); uint16_t se = RD16(a + 8);
    int sign = se >> 15, exp = se & 0x7FFF;
    if (exp == 0 && mant == 0) return sign ? -0.0 : 0.0;
    if (exp == 0x7FFF) return (mant << 1) ? NAN : (sign ? -INFINITY : INFINITY);
    double v = ldexp((double)mant, exp - 16383 - 63);
    return sign ? -v : v;
}
static inline void STF80(uint32_t a, double v) {
    uint64_t mant = 0; uint16_t se = 0;
    if (signbit(v)) { se = 0x8000; v = -v; }
    if (isnan(v)) { se |= 0x7FFF; mant = 0xC000000000000000ull; }
    else if (isinf(v)) { se |= 0x7FFF; mant = 0x8000000000000000ull; }
    else if (v != 0) {
        int e; double f = frexp(v, &e); /* v = f * 2^e, 0.5 <= f < 1 */
        mant = (uint64_t)ldexp(f, 64); se |= (uint16_t)(e - 1 + 16383);
    }
    WR64(a, mant); WR16(a + 8, se);
}
#define FC0 0x100u
#define FC2 0x400u
#define FC3 0x4000u
static inline void FCOM(CPU *c, double a, double b) {
    if (isnan(a) || isnan(b)) c->fsw_cc = FC0 | FC2 | FC3;
    else if (a > b) c->fsw_cc = 0;
    else if (a < b) c->fsw_cc = FC0;
    else c->fsw_cc = FC3;
}
static inline void FCOMI(CPU *c, double a, double b) {
    if (isnan(a) || isnan(b)) { c->zf = 1; c->cf = 1; c->pfres = 0; }
    else { c->zf = a == b; c->cf = a < b; c->pfres = 1; }
    c->of = 0; c->sf = 0;
}
static inline uint16_t FSW(CPU *c) { return (uint16_t)(c->fsw_cc | ((c->top & 7u) << 11)); }
static inline void FLDCW(CPU *c, uint16_t v) { c->fcw = v; }
static inline void FNINIT(CPU *c) { c->fcw = 0x37F; c->fsw_cc = 0; c->top = 0; }
static inline double FRND(CPU *c, double v) {
    switch ((c->fcw >> 10) & 3) {
    case 0: return nearbyint(v);
    case 1: return floor(v);
    case 2: return ceil(v);
    default: return trunc(v);
    }
}
static inline uint32_t FIST32(CPU *c, double v) {
    double r = FRND(c, v);
    if (!(r >= -2147483648.0 && r <= 2147483647.0)) return 0x80000000u;
    return (uint32_t)(int32_t)r;
}
static inline uint32_t FIST16(CPU *c, double v) {
    double r = FRND(c, v);
    if (!(r >= -32768.0 && r <= 32767.0)) return 0x8000u;
    return (uint32_t)(uint16_t)(int16_t)r;
}
static inline uint64_t FIST64(CPU *c, double v) {
    double r = FRND(c, v);
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return 0x8000000000000000ull;
    return (uint64_t)(int64_t)r;
}
static inline void FXAM(CPU *c) {
    double v = ST(0); uint16_t s = signbit(v) ? 0x200u : 0;
    if (isnan(v)) c->fsw_cc = s | FC0;
    else if (isinf(v)) c->fsw_cc = s | FC0 | FC2;
    else if (v == 0) c->fsw_cc = s | FC3;
    else c->fsw_cc = s | FC2;
}
static inline void FPREM(CPU *c) { ST(0) = fmod(ST(0), ST(1)); c->fsw_cc &= (uint16_t)~FC2; }
static inline void FSTENV(CPU *c, uint32_t a) {
    memset(M + a, 0, 28); WR16(a, c->fcw); WR16(a + 4, FSW(c)); WR16(a + 8, 0xFFFF);
}
#define FARITH_ADD(c, v) (ST(0) = ST(0) + (v))
#define FARITH_MUL(c, v) (ST(0) = ST(0) * (v))
#define FARITH_SUB(c, v) (ST(0) = ST(0) - (v))
#define FARITH_SUBR(c, v) (ST(0) = (v) - ST(0))
#define FARITH_DIV(c, v) (ST(0) = ST(0) / (v))
#define FARITH_DIVR(c, v) (ST(0) = (v) / ST(0))
#define FARITH_COM(c, v) FCOM(c, ST(0), (v))
#define FARITH_COMP(c, v) do { FCOM(c, ST(0), (v)); FPOP(c); } while (0)
#define FSTI_ADD(c, i) (ST(i) = ST(i) + ST(0))
#define FSTI_MUL(c, i) (ST(i) = ST(i) * ST(0))
#define FSTI_SUB(c, i) (ST(i) = ST(i) - ST(0))
#define FSTI_SUBR(c, i) (ST(i) = ST(0) - ST(i))
#define FSTI_DIV(c, i) (ST(i) = ST(i) / ST(0))
#define FSTI_DIVR(c, i) (ST(i) = ST(0) / ST(i))
