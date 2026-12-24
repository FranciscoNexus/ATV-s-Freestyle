/* Fase 3: tradutor x86-32 -> A64, feito para rodar no próprio aparelho.
   Mesma semântica do recomp/gen.py. Desde a 0.50 os 8 registradores x86
   moram sempre nos mesmos registradores do host (HR), inclusive de uma função
   traduzida para outra: o struct CPU (x19) só recebe os valores quando o
   código sai para C (rt_call e os helpers que leem os registradores).
   Cada função tem duas entradas: a de fora (toco que passa por "enter", em
   xl_link.c, e carrega os registradores) e a de dentro (bl direto). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <capstone/capstone.h>
#include "a64.h"
#include "xl.h"
#include "../../runtime/cpu.h"

/* registradores do host */
enum { RC = 19, RM = 20, RA = 15, XB = 22 };   /* CPU*, M, endereço temporário, topo da pilha x87 */
/* x22 = CPU* + 8 * topo da x87, sempre certo dentro do código traduzido; o topo
   no struct só é gravado quando alguém de fora vai ler (xl_top_out).
   x27 (esp) guarda o ponteiro inteiro M + esp: a memória do jogo começa num
   múltiplo de 4 GB, então w27 continua sendo o esp e [esp + n] não precisa de soma. */
static const uint8_t HR[8] = { 23, 24, 25, 26, 27, 28, 21, 29 };   /* eax ecx edx ebx esp ebp esi edi (xl_link.c usa a mesma ordem) */


/* ---------- ordem de memória do x86 (TSO) para o FMOD ----------
   Igual ao ATV_TSO do código em C: no FMOD (threads que dependem da ordem
   do x86), leitura de inteiro vira "acquire" (ldapr/ldar) e escrita vira
   "release" (stlr). Endereço desalinhado não pode usar essas instruções:
   cópia comum com barreira. Acesso à pilha pelo esp (memória da própria
   thread) fica comum. O ebp NÃO conta como pilha: no FMOD ele é usado como
   registrador comum (foi a causa do crash da 0.32 no código em C).
   g_stk = registrador do host que guarda um endereço da pilha nesta
   instrução (-1 = nenhum). */
static __thread int g_tso, g_stk = -1, g_rcpc = -1;
/* acessos desalinhados (raros): o código deles fica no fim da função */
static __thread struct { uint32_t at, back; uint8_t st, size, t, m; } *g_far; static __thread int g_nfar, g_capfar;
static void far_add(Code *c, int st, int size, int t, int m) {
    if (g_nfar == g_capfar) { g_capfar = g_capfar ? g_capfar * 2 : 256; g_far = realloc(g_far, (size_t)g_capfar * sizeof *g_far); }
    g_far[g_nfar].at = (uint32_t)c->n; g_far[g_nfar].back = (uint32_t)c->n + 3;
    g_far[g_nfar].st = (uint8_t)st; g_far[g_nfar].size = (uint8_t)size; g_far[g_nfar].t = (uint8_t)t; g_far[g_nfar++].m = (uint8_t)m;
    a64(c, 0);
}
static void far_emit(Code *c) {
    for (int i = 0; i < g_nfar; i++) {
        c->p[g_far[i].at] = 0x35000000u | ((c->n - g_far[i].at) & 0x7FFFF) << 5 | 17;      /* cbnz w17 */
        if (g_far[i].st) { a64(c, 0xD5033BBFu); a_str_g(c, g_far[i].size, g_far[i].t, 20, g_far[i].m); }   /* dmb ish; str */
        else { a_ldr_g(c, g_far[i].size, g_far[i].t, 20, g_far[i].m); a64(c, 0xD50339BFu); }                /* ldr; dmb ishld */
        a64(c, enc_b((int32_t)g_far[i].back - (int32_t)c->n));
    }
    g_nfar = 0;
}
static int have_rcpc(void) {
#if defined(__aarch64__) && defined(__linux__)
    extern unsigned long getauxval(unsigned long);
    if (g_rcpc < 0) g_rcpc = (getauxval(16 /* AT_HWCAP */) >> 15) & 1;   /* HWCAP_LRCPC */
    return g_rcpc;
#else
    return 0;
#endif
}
static void ldr_g_(Code *c, int size, int t, int base, int m) {
    if (!g_tso || base != RM || m == g_stk) { a_ldr_g(c, size, t, base, m); if (t == g_stk) g_stk = -1; return; }
    uint32_t acq = have_rcpc() ? (size == 1 ? 0x38BFC000u : size == 2 ? 0x78BFC000u : 0xB8BFC000u)
                               : (size == 1 ? 0x08DFFC00u : size == 2 ? 0x48DFFC00u : 0x88DFFC00u);
    if (size == 1) {
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);   /* add x17, M, w(m), uxtw */
        a64(c, acq | 17u << 5 | (uint32_t)t);
    } else {
        /* and/cbnz em vez de tst/b.ne: não pode mexer nos flags (NZCV), que
           podem estar guardando o resultado de um sub/and para o jcc seguinte */
        a64(c, (size == 2 ? 0x12000011u : 0x12000411u) | (uint32_t)m << 5);  /* and w17, w(m), #(size-1) */
        far_add(c, 0, size, t, m);                                           /* cbnz w17, desalinhado */
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);
        a64(c, acq | 17u << 5 | (uint32_t)t);
    }
    if (t == g_stk) g_stk = -1;
}
static void str_g_(Code *c, int size, int t, int base, int m) {
    if (!g_tso || base != RM || m == g_stk) { a_str_g(c, size, t, base, m); return; }
    uint32_t rel = size == 1 ? 0x089FFC00u : size == 2 ? 0x489FFC00u : 0x889FFC00u;
    if (size == 1) {
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);
        a64(c, rel | 17u << 5 | (uint32_t)t);
    } else {
        a64(c, (size == 2 ? 0x12000011u : 0x12000411u) | (uint32_t)m << 5);
        far_add(c, 1, size, t, m);
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);
        a64(c, rel | 17u << 5 | (uint32_t)t);
    }
}
#define a_ldr_g ldr_g_
#define a_str_g str_g_

#define OFF(f) ((uint32_t)offsetof(CPU, f))
/* topo da x87: x22 -> struct e de volta (w14) */
void xl_top_out(Code *c) { a64(c, 0xCB000000u | RC << 16 | XB << 5 | 14); a64(c, 0xD343FC00u | 14u << 5 | 14); a_strw_i(c, 14, RC, OFF(top)); }
void xl_top_in(Code *c) { a_ldrw_i(c, 14, RC, OFF(top)); a_add_uxtw3(c, XB, RC, 14); }

typedef struct { uint32_t at; int kind; uint32_t target, aux; } Fix;
enum { FX_BLOCK, FX_TAB };   /* desvio; palavra de tabela de salto (relativa à base em aux) */

typedef struct { uint32_t addr; uint8_t start, tgt, used; uint32_t lab; cs_insn *in; } Ent;
enum { NBC = 5 };
static const uint8_t BX[NBC] = { 6, 7, 8, 10, 12 };
typedef struct {
    Xl *x;
    Code *c;
    uint32_t faddr;
    Ent *map; uint32_t mask, n;   /* instruções por endereço (hash aberto) */
    Fix *fx; int nfx, capfx;
    const char *err;
    uint32_t sw11;                     /* na instrução deste endereço, w11 ainda tem o fsw_cc recém-gravado */
    uint32_t nxt;                      /* endereço da instrução seguinte */
    const char *mn;                    /* instrução atual (estatística XL_STATS) */
    int32_t ed;                        /* esp do jogo = HR[4] + ed (soma adiada: vários push/pop seguidos) */
    /* bases já somadas: x(BX[i]) = M + v, onde registrador x86 r = v + k
       (r = 8: endereço fixo, v = -k) */
    struct { int8_t r; int32_t k; } bc[NBC]; int bcn;
    /* NZCV do A64 guardando o resultado de uma comparação até nz_end
       (tipo: 1 sub, 2 and, 3 inc/dec, 4 fcmp+test ah, 5 fcmp+sahf, 6 add, 7 shl/shr/sar) */
    int nzk, nzp; uint32_t nz_end, skip[2]; int fc_only;
    uint32_t cf_at; int cf_k;          /* na instrução cf_at o C do A64 ainda vale: CF (0) ou !CF (1), para adc/sbb */
    int leaf, ebpf;                    /* ebpf: ebp é a base da pilha desta função, do começo ao fim */
    int xkeep;                         /* função usa fincstp/ffree...: não descarta valores tirados da pilha */
    /* pilha x87 em registradores: posição relativa ao topo do começo do
       trecho; xd = topo atual; xtop = topo em que x22 está. xr = registrador (d16 + n) de cada posição,
       que pode ser o mesmo para várias (fld st(i) só aponta); xref = quantas */
    int xon, xd, xtop; int xpos[8]; uint8_t xval[8], xdirty[8], xr[8], xref[16];
    uint8_t xs[16];                    /* valor em float (s16 + n), ainda não convertido: 1 = só o s vale, 2 = zero (s e d valem) */
} F;

static Ent *ent(F *f, uint32_t a, int make) {
    uint32_t h = (a * 2654435761u) & f->mask;
    while (f->map[h].used) { if (f->map[h].addr == a) return &f->map[h]; h = (h + 1) & f->mask; }
    if (!make) return NULL;
    if (f->n * 2 >= f->mask) return NULL;
    f->map[h].used = 1; f->map[h].addr = a; f->n++;
    return &f->map[h];
}
static int is_start(F *f, uint32_t a) { Ent *e = ent(f, a, 0); return e && e->start; }

static void fix(F *f, int kind, uint32_t target) {
    if (f->nfx == f->capfx) { f->capfx = f->capfx ? f->capfx * 2 : 64; f->fx = realloc(f->fx, f->capfx * sizeof(Fix)); }
    f->fx[f->nfx++] = (Fix){ (uint32_t)f->c->n, kind, target, 0 };
}

static int is_tgt(F *f, uint32_t a) { Ent *e = ent(f, a, 0); return !e || e->tgt; }

/* x86 reg (capstone) -> índice 0..7 e tipo */
static int reg32(x86_reg r, int *part) {
    *part = 0;
    switch (r) {
    case X86_REG_EAX: return 0; case X86_REG_ECX: return 1; case X86_REG_EDX: return 2; case X86_REG_EBX: return 3;
    case X86_REG_ESP: return 4; case X86_REG_EBP: return 5; case X86_REG_ESI: return 6; case X86_REG_EDI: return 7;
    case X86_REG_AX: *part = 16; return 0; case X86_REG_CX: *part = 16; return 1; case X86_REG_DX: *part = 16; return 2;
    case X86_REG_BX: *part = 16; return 3; case X86_REG_SP: *part = 16; return 4; case X86_REG_BP: *part = 16; return 5;
    case X86_REG_SI: *part = 16; return 6; case X86_REG_DI: *part = 16; return 7;
    case X86_REG_AL: *part = 8; return 0; case X86_REG_CL: *part = 8; return 1; case X86_REG_DL: *part = 8; return 2;
    case X86_REG_BL: *part = 8; return 3;
    case X86_REG_AH: *part = 9; return 0; case X86_REG_CH: *part = 9; return 1; case X86_REG_DH: *part = 9; return 2;
    case X86_REG_BH: *part = 9; return 3;
    default: return -1;
    }
}

/* ---------- tabela de ponteiros (GOT) ---------- */
static void got_load(F *f, int rd, int slot) {
    a64(f->c, enc_adrp(rd, -(int64_t)((xl_code_offset() + (size_t)f->c->n * 4) >> 12)));   /* começo do bloco */
    a_ldrx_i(f->c, rd, rd, (uint32_t)slot * 8);
}
/* XL_STATS: quantas chamadas a helpers cada mnemônico gerou (no código todo) */
static struct { char m[16]; long n; } g_st[256]; static int g_nst;
static void stat_call(F *f) {
    if (!f->mn || !getenv("XL_STATS")) return;
    for (int i = 0; i < g_nst; i++) if (!strcmp(g_st[i].m, f->mn)) { g_st[i].n++; return; }
    if (g_nst < 256) { snprintf(g_st[g_nst].m, 16, "%s", f->mn); g_st[g_nst++].n = 1; }
}
void xl_stats_dump(void) {
    for (int i = 0; i < g_nst; i++) for (int j = i + 1; j < g_nst; j++)
        if (g_st[j].n > g_st[i].n) { __typeof__(g_st[0]) t = g_st[i]; g_st[i] = g_st[j]; g_st[j] = t; }
    for (int i = 0; i < g_nst && i < 60; i++) fprintf(stderr, "[stats] %8ld %s\n", g_st[i].n, g_st[i].m);
}
/* ---------- somas adiadas e bases em cache ---------- */
static void movr(F *f, int d, int n) { if (d != n) a_movrw(f->c, d, n); }
/* wd = wn + v (sem mexer nos flags) */
static void addi(F *f, int d, int n, uint32_t v) {
    Code *c = f->c; uint32_t g = 0u - v;
    if (!v) movr(f, d, n);
    else if (v < 4096) a_addwi(c, d, n, v);
    else if (g < 4096) a_subwi(c, d, n, g);
    else if (!(v & 0xFFF) && v < (1u << 24)) a64(c, 0x11400000u | (v >> 12) << 10 | (uint32_t)n << 5 | (uint32_t)d);
    else if (!(g & 0xFFF) && g < (1u << 24)) a64(c, 0x51400000u | (g >> 12) << 10 | (uint32_t)n << 5 | (uint32_t)d);
    else { a_movw(c, 11, v); a_addw(c, d, n, 11); }
}
static void bc_clear(F *f) { for (int i = 0; i < NBC; i++) f->bc[i].r = -1; }
static void touch(F *f, int r) { for (int i = 0; i < NBC; i++) if (f->bc[i].r == r) f->bc[i].r = -1; }
static void esp_sync(F *f) {
    if (!f->ed) return;
    int32_t d = f->ed; f->ed = 0;
    {   /* soma em 64 bits: x27 continua sendo o ponteiro */
        uint32_t q = d < 0 ? 0u - (uint32_t)d : (uint32_t)d;
        if (q < 4096) a64(f->c, (d < 0 ? 0xD1000000u : 0x91000000u) | q << 10 | (uint32_t)HR[4] << 5 | HR[4]);
        else { a_movw(f->c, 11, (uint32_t)d); a64(f->c, 0x8B20C000u | 11u << 16 | (uint32_t)HR[4] << 5 | HR[4]); }   /* add x27, x27, w11, sxtw */
    }
    for (int i = 0; i < NBC; i++) if (f->bc[i].r == 4) f->bc[i].k += d;
}
/* w27 acabou de receber um esp novo: refaz o ponteiro */
static void esp_ptr(F *f) { a64(f->c, 0x8B204000u | (uint32_t)HR[4] << 16 | RM << 5 | HR[4]); }
static int gr(F *f, int r) { if (r == 4) esp_sync(f); return HR[r]; }           /* registrador para ler */
static int gw(F *f, int r) { if (r == 4) f->ed = 0; touch(f, r); return HR[r]; }  /* vai ser sobrescrito (valor antigo já usado) */

static void xv_flush(F *f, int keep);
static void call_slot(F *f, int slot) { xv_flush(f, 0); bc_clear(f); stat_call(f); got_load(f, 16, slot); a_blr(f->c, 16); }
/* registradores x86 <-> struct CPU, dois a dois */
static void sync_out(F *f) { esp_sync(f); for (int r = 0; r < 8; r += 2) a_stpw(f->c, HR[r], HR[r + 1], RC, (uint32_t)r * 4); }
static void sync_in(F *f) { bc_clear(f); for (int r = 0; r < 8; r += 2) a_ldpw(f->c, HR[r], HR[r + 1], RC, (uint32_t)r * 4); esp_ptr(f); }
/* chamada que pode ler/escrever os registradores x86 no struct */
static void call_sync(F *f, int slot) { sync_out(f); call_slot(f, slot); sync_in(f); }

/* ---------- memória do jogo ----------
   Adr: k = 0: [M + w(reg)]; k = 1: [x(reg) + off] com a base já somada. */
typedef struct { int k, reg, off, stk; } Adr;
static int encodable(int sz, int32_t o) { return (o >= 0 && o % sz == 0 && o / sz < 4096) || (o >= -256 && o < 256); }
/* base/índice de um operando; 0 se não dá */
static int memregs(F *f, const x86_op_mem *m, int *b, int *i, int *sh) {
    int p; *b = *i = -1; *sh = 0;
    if (m->segment == X86_REG_GS) { f->err = "gs"; return 0; }
    if (m->base != X86_REG_INVALID) { *b = reg32(m->base, &p); if (*b < 0 || p) { f->err = "base"; return 0; } }
    if (m->index != X86_REG_INVALID) {
        *i = reg32(m->index, &p); if (*i < 0 || p) { f->err = "index"; return 0; }
        *sh = m->scale == 1 ? 0 : m->scale == 2 ? 1 : m->scale == 4 ? 2 : 3;
    }
    return 1;
}
/* endereço efetivo; devolve o registrador com ele (tmp ou o próprio registrador x86) */
static int ea(F *f, const cs_x86_op *op, int tmp) {
    const x86_op_mem *m = &op->mem; Code *c = f->c;
    int b, i, sh, cur = -1; uint32_t d = (uint32_t)m->disp;
    if (!memregs(f, m, &b, &i, &sh)) return tmp;
    if (m->segment == X86_REG_FS && b < 0 && i < 0) { a_ldrw_i(c, tmp, RC, OFF(fs_base)); if (d) addi(f, tmp, tmp, d); return tmp; }
    if (b == 4 && i < 0) { d += (uint32_t)f->ed; cur = HR[4]; }
    else if (b >= 0) cur = gr(f, b);
    if (i >= 0) {
        int wi = gr(f, i);
        if (cur >= 0) { a_addw_lsl(c, tmp, cur, wi, sh); cur = tmp; }
        else if (d) { a_movw(c, 11, d); a_addw_lsl(c, tmp, 11, wi, sh); cur = tmp; d = 0; }
        else if (sh) { a_lslwi(c, tmp, wi, sh); cur = tmp; }
        else cur = wi;
    }
    if (cur < 0) { a_movw(c, tmp, d); cur = tmp; }
    else if (d) { addi(f, tmp, cur, d); cur = tmp; }
    if (m->segment == X86_REG_FS) { a_ldrw_i(c, 11, RC, OFF(fs_base)); a_addw(c, tmp, cur, 11); cur = tmp; }
    return cur;
}
static int bc_new(F *f, int r, int32_t kk) {
    int k; for (k = 0; k < NBC && f->bc[k].r >= 0; k++) ;
    if (k == NBC) { k = f->bcn; f->bcn = (f->bcn + 1) % NBC; }
    f->bc[k].r = (int8_t)r; f->bc[k].k = kk; return k;
}
/* endereço para um acesso de sz bytes. fp = acesso de ponto flutuante (sem
   barreira do FMOD, como sempre foi). Somar o deslocamento em 64 bits dá o
   mesmo endereço: a base é um ponteiro válido e o deslocamento é menor que 64 KB. */
static Adr memop(F *f, const cs_x86_op *op, int sz, int tmp, int fp) {
    const x86_op_mem *m = &op->mem; Adr A = { 0, tmp, 0, 0 }; int b, i, sh;
    if (sz != 1 && sz != 2 && sz != 4 && sz != 8) { f->err = "mem size"; return A; }
    if (!memregs(f, m, &b, &i, &sh)) return A;
    int fs = m->segment == X86_REG_FS;
    A.stk = (b == 4 || (b == 5 && f->ebpf)) && !fs;
    if (!fs && i < 0 && b >= 0 && !(g_tso && !fp && !A.stk)) {
        int64_t d = (int64_t)(int32_t)m->disp + (b == 4 ? f->ed : 0);
        if (b == 4 && d > -65536 && d < 65536 && encodable(sz, (int32_t)d)) { A.k = 1; A.reg = HR[4]; A.off = (int)d; return A; }
        for (int k = 0; k < NBC; k++) if (f->bc[k].r == b) {
            int64_t o = d + f->bc[k].k;
            if (o > -256 && o < 65536 && encodable(sz, (int32_t)o)) { A.k = 1; A.reg = BX[k]; A.off = (int)o; return A; }
        }
        if (d == 0) { A.reg = HR[b]; return A; }
        int64_t adj = 0;          /* parte do deslocamento somada na base */
        if (!encodable(sz, (int32_t)d)) adj = d < 0 && d > -4096 ? d : d & ~(int64_t)0xFFF;
        if (d > -65536 && d < 65536 && encodable(sz, (int32_t)(d - adj))) {
            int k = bc_new(f, b, (int32_t)-adj), xb = BX[k];
            a64(f->c, 0x8B204000u | (uint32_t)HR[b] << 16 | RM << 5 | (uint32_t)xb);        /* add x, M, w, uxtw */
            if (adj) { uint32_t q = (uint32_t)(adj < 0 ? -adj : adj), hi = q >= 4096;
                       a64(f->c, (adj < 0 ? 0xD1000000u : 0x91000000u) | hi << 22 | (hi ? q >> 12 : q) << 10 | (uint32_t)xb << 5 | (uint32_t)xb); }
            A.k = 1; A.reg = xb; A.off = (int)(d - adj); return A;
        }
    }
    if (!fs && i < 0 && b < 0 && !(g_tso && !fp) && (uint32_t)m->disp < (1u << 24)) {     /* endereço fixo: a página fica na base */
        uint32_t d = (uint32_t)m->disp, pg = d & ~0xFFFu;
        for (int k = 0; k < NBC; k++) if (f->bc[k].r == 8) {
            int64_t o = (int64_t)d + f->bc[k].k;
            if (o > -256 && o < 65536 && encodable(sz, (int32_t)o)) { A.k = 1; A.reg = BX[k]; A.off = (int)o; return A; }
        }
        if (encodable(sz, (int32_t)(d - pg))) {
            int k = bc_new(f, 8, -(int32_t)pg);
            a64(f->c, 0x91400000u | (pg >> 12) << 10 | RM << 5 | BX[k]);                    /* add x, M, #página, lsl #12 */
            A.k = 1; A.reg = BX[k]; A.off = (int)(d - pg); return A;
        }
    }
    A.reg = ea(f, op, tmp);
    return A;
}
/* acesso com deslocamento: forma escalada ou "unscaled"; op = código da forma escalada */
static void mem_i(F *f, uint32_t op, int sz, int t, int n, int32_t o) {
    if (o >= 0 && o % sz == 0) a64(f->c, op | (uint32_t)(o / sz) << 10 | (uint32_t)n << 5 | (uint32_t)t);
    else a64(f->c, (op & ~0x01000000u) | ((uint32_t)o & 0x1FF) << 12 | (uint32_t)n << 5 | (uint32_t)t);
}
static void ld(F *f, int sz, int t, Adr A) {
    if (A.k) mem_i(f, sz == 1 ? 0x39400000u : sz == 2 ? 0x79400000u : 0xB9400000u, sz, t, A.reg, A.off);
    else { g_stk = A.stk ? A.reg : -1; a_ldr_g(f->c, sz, t, RM, A.reg); g_stk = -1; }
}
static void st(F *f, int sz, int t, Adr A) {
    if (A.k) mem_i(f, sz == 1 ? 0x39000000u : sz == 2 ? 0x79000000u : 0xB9000000u, sz, t, A.reg, A.off);
    else { g_stk = A.stk ? A.reg : -1; a_str_g(f->c, sz, t, RM, A.reg); g_stk = -1; }
}
static void ldf(F *f, int sz, int t, Adr A) {
    if (A.k) mem_i(f, sz == 4 ? 0xBD400000u : 0xFD400000u, sz, t, A.reg, A.off);
    else if (sz == 4) a_ldrs_r(f->c, t, RM, A.reg); else a_ldrd_r(f->c, t, RM, A.reg);
}
static void stf(F *f, int sz, int t, Adr A) {
    if (A.k) mem_i(f, sz == 4 ? 0xBD000000u : 0xFD000000u, sz, t, A.reg, A.off);
    else if (sz == 4) a_strs_r(f->c, t, RM, A.reg); else a_strd_r(f->c, t, RM, A.reg);
}
/* [reg32 + disp] como operando */
static cs_x86_op mk_mem(x86_reg b, int32_t disp) {
    cs_x86_op o; memset(&o, 0, sizeof o); o.type = X86_OP_MEM; o.size = 4; o.mem.base = b; o.mem.scale = 1; o.mem.disp = disp; return o;
}
static void push_w(F *f, int w, int sz) {
    f->ed -= sz; cs_x86_op t = mk_mem(X86_REG_ESP, 0); st(f, sz, w, memop(f, &t, sz, 9, 0));
}
static void pop_w(F *f, int w, int sz) {
    cs_x86_op t = mk_mem(X86_REG_ESP, 0); ld(f, sz, w, memop(f, &t, sz, 9, 0)); f->ed += sz;
}

/* lê o operando (s bytes) e devolve o registrador: o próprio registrador
   x86, sem cópia, ou tmp. ext = 1: bits acima de s zerados. */
static int rs(F *f, const cs_x86_op *op, int s, int tmp, int ext) {
    Code *c = f->c; int p;
    if (op->type == X86_OP_IMM) { a_movw(c, tmp, (uint32_t)op->imm & (s == 4 ? 0xFFFFFFFFu : (1u << (8 * s)) - 1)); return tmp; }
    if (op->type == X86_OP_REG) {
        int r = reg32(op->reg, &p);
        if (r < 0) {
            uint32_t sv; switch (op->reg) {   /* gen.py SEGREGS */
            case X86_REG_CS: sv = 0x1B; break; case X86_REG_SS: case X86_REG_DS: case X86_REG_ES: sv = 0x23; break;
            case X86_REG_FS: sv = 0x3B; break; case X86_REG_GS: sv = 0; break; default: f->err = "reg"; return tmp; }
            a_movw(c, tmp, sv); return tmp;
        }
        int h = gr(f, r);
        if (p == 9) { a_ubfmw(c, tmp, h, 8, 15); return tmp; }
        if (!p || !ext) return h;
        if (p == 16) a_uxth(c, tmp, h); else a_uxtb(c, tmp, h);
        return tmp;
    }
    if (op->type == X86_OP_MEM) {
        if (s > 4) { f->err = "mem size"; return tmp; }
        Adr A = memop(f, op, s, 9, 0); if (!f->err) ld(f, s, tmp, A);
        return tmp;
    }
    f->err = "op"; return tmp;
}
static void rd(F *f, const cs_x86_op *op, int s, int dst) { int r = rs(f, op, s, dst, 1); movr(f, dst, r); }
/* onde calcular o resultado: direto no registrador x86 se for de 32 bits */
static int dst(const cs_x86_op *op, int tmp) {
    int p, r = op->type == X86_OP_REG ? reg32(op->reg, &p) : -1;
    return r >= 0 && !p ? HR[r] : tmp;
}
/* escreve w(val); memória: A já calculado, ou NULL para calcular aqui */
static void wr(F *f, const cs_x86_op *op, int s, int val, const Adr *A) {
    int p;
    if (op->type == X86_OP_REG) {
        int r = reg32(op->reg, &p);
        if (r < 0) { f->err = "reg"; return; }
        if (!p) { movr(f, gw(f, r), val); if (r == 4) esp_ptr(f); return; }
        int h = gr(f, r);
        a_bfiw(f->c, h, val, p == 9 ? 8 : 0, p == 16 ? 16 : 8);
        if (r == 4) esp_ptr(f);
        touch(f, r);
        return;
    }
    if (op->type == X86_OP_MEM) {
        if (s > 4) { f->err = "mem size"; return; }
        Adr B = A ? *A : memop(f, op, s, 9, 0);
        if (!f->err) st(f, s, val, B);
        return;
    }
    f->err = "wr";
}

/* ---------- operações com imediato ---------- */
/* imediato lógico do A64 (N:immr:imms já na posição) ou 0 */
static uint32_t lgimm(uint32_t v) {
    if (!v || v == 0xFFFFFFFFu) return 0;
    for (int e = 32; e >= 2; e >>= 1) {
        uint32_t mk = e == 32 ? 0xFFFFFFFFu : (1u << e) - 1, x = v & mk;
        int rep = 1; for (int i = e; i < 32; i += e) if (((v >> i) & mk) != x) rep = 0;
        if (!rep) return 0;
        for (int r = 0; r < e; r++) {      /* gira até virar 0..01..1 */
            uint32_t y = r ? ((x << r) | (x >> (e - r))) & mk : x;
            if (!(y & (y + 1)) && y != mk) {
                int n = __builtin_popcount(y);
                uint32_t imms = (~(uint32_t)(e * 2 - 1) & 0x3F) | (uint32_t)(n - 1);
                return (uint32_t)r << 16 | imms << 10;
            }
        }
    }
    return 0;
}
enum { A_ADD, A_SUB, A_AND, A_OR, A_XOR };
/* d = a op (imediato ou registrador b); S grava NZCV; w2 pode ser usado */
static void alu(F *f, int op, int S, int d, int a, int isimm, uint32_t iv, int b) {
    static const uint32_t R[5] = { 0x0B000000u, 0x4B000000u, 0x0A000000u, 0x2A000000u, 0x4A000000u };
    Code *c = f->c;
    if (isimm) {
        if (op <= A_SUB) {
            uint32_t v = iv, g = 0u - iv; int o = op;
            if (v >= 4096 && g < 4096) { v = g; o ^= 1; }          /* somar -k = subtrair k (NZCV iguais, k != 0) */
            else if (v >= 4096 && (v & 0xFFF || v >= (1u << 24)) && !(g & 0xFFF) && g < (1u << 24)) { v = g; o ^= 1; }
            uint32_t base = (o ? 0x51000000u : 0x11000000u) | (S ? 0x20000000u : 0);
            if (!S && !v) { movr(f, d, a); return; }
            if (v < 4096) { a64(c, base | v << 10 | (uint32_t)a << 5 | (uint32_t)d); return; }
            if (!(v & 0xFFF) && v < (1u << 24)) { a64(c, base | 0x400000u | (v >> 12) << 10 | (uint32_t)a << 5 | (uint32_t)d); return; }
        } else {
            uint32_t e = lgimm(iv);
            if (e || iv == 1) { a64(c, (op == A_AND ? (S ? 0x72000000u : 0x12000000u) : op == A_OR ? 0x32000000u : 0x52000000u) | e | (uint32_t)a << 5 | (uint32_t)d); return; }
        }
        a_movw(c, 2, iv); b = 2;
    }
    uint32_t o = R[op]; if (S) o |= op <= A_SUB ? 0x20000000u : 0x60000000u;
    a64(c, o | (uint32_t)b << 16 | (uint32_t)a << 5 | (uint32_t)d);
}

/* ---------- condições ---------- */
enum { FCF = 1, FZF = 2, FSF = 4, FOF = 8, FPF = 16, FALL = 31 };
static int cc_reads(int cc) { static const uint8_t R[8] = { FOF, FCF, FZF, FCF | FZF, FSF, FPF, FSF | FOF, FSF | FOF | FZF }; return R[cc >> 1]; }
static void mov_x0(F *f) { a_movrx(f->c, 0, RC); }
static void flag(F *f, int w, uint32_t off) { a_ldrw_i(f->c, w, RC, off); }
/* cc no formato do x86 (0 = o, 1 = no, 2 = b, 3 = ae, ... 15 = g), lido dos
   flags gravados: w0 = 0/1 da condição par; devolve 1 se é a negada */
static int cond(F *f, int cc) {
    Code *c = f->c;
    switch (cc >> 1) {
    case 0: flag(f, 0, OFF(of)); break;
    case 1: flag(f, 0, OFF(cf)); break;
    case 2: flag(f, 0, OFF(zf)); break;
    case 3: flag(f, 0, OFF(cf)); flag(f, 1, OFF(zf)); a_orrw(c, 0, 0, 1); break;
    case 4: flag(f, 0, OFF(sf)); break;
    case 5:   /* PF = paridade par do byte baixo de pfres, sem chamar helper */
        flag(f, 0, OFF(pfres)); a_uxtb(c, 0, 0);
        a64(c, 0x4A400000u | 4u << 10);   /* eor w0, w0, w0, lsr #4 */
        a64(c, 0x4A400000u | 2u << 10);
        a64(c, 0x4A400000u | 1u << 10);
        a64(c, 0x12000000u);   /* and w0, w0, #1 */
        return !(cc & 1);
    case 6: flag(f, 0, OFF(sf)); flag(f, 1, OFF(of)); a_eorw(c, 0, 0, 1); break;
    case 7: flag(f, 0, OFF(sf)); flag(f, 1, OFF(of)); a_eorw(c, 0, 0, 1); flag(f, 1, OFF(zf)); a_orrw(c, 0, 0, 1); break;
    }
    return cc & 1;
}
static int cc_of(const char *m, const char *pfx) {
    static const char *N[] = { "o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l", "ge", "le", "g" };
    const char *s = m + strlen(pfx);
    if (!strcmp(s, "c") || !strcmp(s, "nae")) return 2;
    if (!strcmp(s, "nc") || !strcmp(s, "nb")) return 3;
    if (!strcmp(s, "z")) return 4;
    if (!strcmp(s, "nz")) return 5;
    if (!strcmp(s, "na")) return 6;
    if (!strcmp(s, "nbe")) return 7;
    if (!strcmp(s, "pe")) return 10;
    if (!strcmp(s, "po")) return 11;
    if (!strcmp(s, "nge")) return 12;
    if (!strcmp(s, "nl")) return 13;
    if (!strcmp(s, "ng")) return 14;
    if (!strcmp(s, "nle")) return 15;
    for (int i = 0; i < 16; i++) if (!strcmp(s, N[i])) return i;
    return -1;
}

/* ---------- tabelas de salto (gen.py: jt, guess_table, follow_jmp) ---------- */
static int in_code(Xl *x, uint32_t a) {
    for (int i = 0; i < x->ncode; i++) if (a >= x->code_lo[i] && a < x->code_hi[i]) return 1;
    return 0;
}
static uint32_t follow(Xl *x, uint32_t t) {
    for (int i = 0; i < 4; i++) {
        if (!in_code(x, t)) break;
        if (x->mem[t] == 0xE9 && !x->is_func(x, t)) { int32_t r; memcpy(&r, x->mem + t + 1, 4); t = t + 5 + (uint32_t)r; }
        else break;
    }
    return t;
}
static uint32_t g_tbuf[1024];
static int table(Xl *x, cs_insn *in, const uint32_t **tb) {
    int n = x->jt ? x->jt(x, (uint32_t)in->address, tb) : 0;
    if (n) return n;
    cs_x86 *d = &in->detail->x86;
    if (!d->op_count || d->operands[0].type != X86_OP_MEM) return 0;
    const x86_op_mem *m = &d->operands[0].mem;
    if (m->base != X86_REG_INVALID || m->index == X86_REG_INVALID || m->scale != 4) return 0;
    uint32_t tab = (uint32_t)m->disp;
    for (n = 0; n < 1024; n++) {
        uint32_t a = tab + 4 * (uint32_t)n;
        if (a < x->img_lo || a + 4 > x->img_hi) break;
        uint32_t v; memcpy(&v, x->mem + a, 4);
        int64_t dist = (int64_t)follow(x, v) - (int64_t)in->address;
        if (!in_code(x, v) || dist > 0x20000 || dist < -0x20000) break;
        g_tbuf[n] = v;
    }
    *tb = g_tbuf;
    return n;
}

/* ---------- saltos ---------- */
/* Função que não chama ninguém (leaf) não guarda o x30 */
static void lr_back(F *f) { if (!f->leaf) a64(f->c, 0xF84107FEu); }     /* ldr x30, [sp], #16 */
static void epilogue(F *f) { lr_back(f); a_ret(f->c); }
static void jump_to(F *f, uint32_t t) {
    xv_flush(f, 0); esp_sync(f);
    if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(f->c, enc_b(0)); return; }
    /* fora da função: chamada de cauda de verdade */
    lr_back(f); xl_add_call_fix(f->x, (uint32_t)f->c->n, t); a64(f->c, enc_b(0));
}
/* desvio condicional (instrução já codificada, com a condição) para t */
static void branch_to(F *f, uint32_t ins, uint32_t t) {
    Code *c = f->c;
    if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(c, ins); return; }
    /* invertida, por cima da cauda; o estado já foi gravado e segue valendo no outro caminho */
    ins ^= (ins & 0xFF000000u) == 0x54000000u ? 1u : 0x01000000u;
    size_t at = c->n; a64(c, ins);
    F sv = *f; int nf = f->nfx; jump_to(f, t);
    f->xon = sv.xon; f->xd = sv.xd; f->xtop = sv.xtop; memcpy(f->xval, sv.xval, 8); memcpy(f->xref, sv.xref, 16); memcpy(f->bc, sv.bc, sizeof sv.bc); (void)nf;
    c->p[at] = ins | (uint32_t)(c->n - at) << 5;
}
static void misc(F *f, int idx) { mov_x0(f); call_sync(f, XL_GOT_MISC + idx); }
/* misc que não lê nem escreve os registradores x86 (só flags e argumentos) */
static void misc0(F *f, int idx) { mov_x0(f); call_slot(f, XL_GOT_MISC + idx); }
/* chama helper h(c, w1, w2) -> w0 */
static void helper(F *f, int slot) { mov_x0(f); call_slot(f, slot); }

static int helper_slot(const char *fn, int s) {
    static const char *N[] = { "add", "sub", "adc", "sbb", "and", "or", "xor", "inc", "dec", "neg",
                               "shl", "shr", "sar", "rol", "ror", "imul" };
    for (int i = 0; i < 16; i++) if (!strcmp(fn, N[i]))
        return XL_GOT_HELPERS + i * 3 + (s == 1 ? 0 : s == 2 ? 1 : 2);
    return -1;
}

/* ---------- vivacidade dos flags (gen.py: flags_dead/_flags_live) ----------
   Devolve quais dos flags em need ainda podem ser lidos a partir de a. */
static int in_list(const char *m, const char *const *l) { for (; *l; l++) if (!strcmp(m, *l)) return 1; return 0; }
static const char *const FLAG_KILL[] = { "add", "sub", "and", "or", "xor", "cmp", "test", "neg", "imul", "mul", NULL };
static const char *const FLAG_NEUTRAL[] = { "mov", "movzx", "movsx", "lea", "push", "pop", "nop", "not", "xchg", "bswap",
    "cdq", "cwde", "cbw", "cwd", "cld", "std", "leave", NULL };
static int is_ret(const char *m) { return !strcmp(m, "ret") || !strcmp(m, "repz ret") || !strcmp(m, "rep ret") || !strcmp(m, "bnd ret"); }
typedef struct { uint32_t a[512]; uint8_t need[512]; int n; int budget; } Seen;
static int flags_live(F *f, uint32_t a, int need, Seen *sn) {
    int live = 0;
    while (need) {
        for (int i = 0; i < sn->n; i++) if (sn->a[i] == a && !(need & ~sn->need[i])) return live;
        if (sn->n < 512) { sn->a[sn->n] = a; sn->need[sn->n] = (uint8_t)need; sn->n++; }
        if (--sn->budget < 0) return live | need;
        Ent *e = ent(f, a, 0);
        if (!e || !e->in) return live | need;
        cs_insn *n = e->in; cs_x86 *d = &n->detail->x86; const cs_x86_op *ops = d->operands;
        const char *m = n->mnemonic; int r = 0;
        if (!strcmp(m, "call") || is_ret(m) || !strcmp(m, "hlt") || !strcmp(m, "int3") || !strcmp(m, "ud2")) return live;
        if ((m[0] == 'j' && strcmp(m, "jmp")) || !strncmp(m, "loop", 4)) {
            int cc = m[0] == 'j' ? cc_of(m, "j") : -1;
            r = !strcmp(m, "jecxz") || !strcmp(m, "jcxz") || !strcmp(m, "loop") ? 0 : m[0] == 'l' ? FZF : cc < 0 ? FALL : cc_reads(cc);
            live |= r & need; need &= ~r;
            if (!d->op_count || ops[0].type != X86_OP_IMM) return live | need;
            uint32_t t = (uint32_t)ops[0].imm;
            if (!(f->x->is_func(f->x, t) && t != f->faddr)) { r = flags_live(f, t, need, sn); live |= r; need &= ~r; }
            a += n->size; continue;
        }
        if (!strcmp(m, "jmp")) {
            if (!d->op_count || ops[0].type != X86_OP_IMM) return live | need;
            uint32_t t = (uint32_t)ops[0].imm;
            if (f->x->is_func(f->x, t) && t != f->faddr) return live;
            a = t; continue;
        }
        if (!strncmp(m, "set", 3) || !strncmp(m, "cmov", 4)) {
            int cc = cc_of(m, m[0] == 's' ? "set" : "cmov");
            r = cc < 0 ? FALL : cc_reads(cc);
        } else if (!strcmp(m, "adc") || !strcmp(m, "sbb")) return live | (need & FCF);
        else if (!strcmp(m, "rcl") || !strcmp(m, "rcr") || !strcmp(m, "cmc")) r = FCF;
        else if (in_list(m, FLAG_KILL)) return live;
        else if ((!strcmp(m, "shl") || !strcmp(m, "sal") || !strcmp(m, "shr") || !strcmp(m, "sar")) && d->op_count > 1 && ops[1].type == X86_OP_IMM) {
            if (ops[1].imm & 0x1F) return live;
        } else if ((!strcmp(m, "shl") || !strcmp(m, "sal") || !strcmp(m, "shr") || !strcmp(m, "sar")) && d->op_count > 1) {
            /* por cl: com contagem 0 os flags ficam como estavam; não lê nenhum */
        } else if (!strcmp(m, "inc") || !strcmp(m, "dec")) need &= FCF;
        else if (!strcmp(m, "bt") || !strcmp(m, "bts") || !strcmp(m, "btr") || !strcmp(m, "btc") || !strcmp(m, "rol") || !strcmp(m, "ror")) {
            if (!strncmp(m, "bt", 2) || (d->op_count > 1 && ops[1].type == X86_OP_IMM && (ops[1].imm & 0x1F))) need &= ~FCF;
        } else if (!strcmp(m, "sahf")) need &= FOF;
        else if (in_list(m, FLAG_NEUTRAL) || (m[0] == 'f' && strcmp(m, "fcomi") && strcmp(m, "fcomip") && strcmp(m, "fcompi") && strcmp(m, "fucomi") && strcmp(m, "fucomip") && strcmp(m, "fucompi") && strncmp(m, "fcmov", 5))) ;
        else {
            const char *last = strrchr(m, ' '); last = last ? last + 1 : m;
            if (strncmp(last, "stos", 4) && strncmp(last, "movs", 4) && strncmp(last, "lods", 4)) return live | need;
        }
        live |= r & need; need &= ~r;
        a += n->size;
    }
    return live;
}
static int flags_at(F *f, uint32_t a, int need) {
    if (f->x->no_flagopt) return need;
    Seen sn; sn.n = 0; sn.budget = 512;
    return flags_live(f, a, need, &sn);
}
static int flags_after(F *f, cs_insn *in, int need) { return flags_at(f, (uint32_t)in->address + in->size, need); }

/* ---------- eax ainda é lido a partir de a? ----------
   Usado só para saber se o "fnstsw ax" de uma comparação de floats precisa
   mesmo montar o ax. Segue as chamadas diretas (com memória por função);
   chamada indireta usa a convenção normal, em que eax não é argumento. */
static int eax_reads(Xl *x, cs_insn *in, int *kill) {
    cs_x86 *d = &in->detail->x86; const char *m = in->mnemonic; int p, rdx = 0;
    cs_regs rr, wrr; uint8_t nr = 0, nw = 0;
    *kill = 0;
    if (d->opcode[0] == 0xDF && d->modrm == 0xE0) { *kill = 1; return 0; }      /* fnstsw ax */
    if ((!strcmp(m, "xor") || !strcmp(m, "sub")) && d->op_count == 2 && d->operands[0].type == X86_OP_REG && d->operands[1].type == X86_OP_REG &&
        d->operands[0].reg == d->operands[1].reg && reg32(d->operands[0].reg, &p) == 0) { *kill = !p || p == 16; return 0; }
    if (cs_regs_access(x->cs, in, rr, &nr, wrr, &nw) != CS_ERR_OK) return 1;
    for (int i = 0; i < nr; i++) if (reg32((x86_reg)rr[i], &p) == 0) rdx = 1;
    if (rdx) return 1;
    for (int i = 0; i < nw; i++) if (reg32((x86_reg)wrr[i], &p) == 0 && (!p || p == 16)) *kill = 1;   /* só os 16 bits do ax interessam */
    return 0;
}
static int eax_in(Xl *x, uint32_t fa, int depth);
/* fim = função atual (0 = dentro de uma função chamada) */
static int eax_live(Xl *x, uint32_t a, uint32_t faddr, int depth, int *budget) {
    cs_insn *in = cs_malloc(x->cs); int res = 1;
    for (;;) {
        if (--*budget < 0 || !in_code(x, a)) break;
        const uint8_t *p = x->mem + a; size_t n = 15; uint64_t addr = a; int kill;
        if (!cs_disasm_iter(x->cs, &p, &n, &addr, in)) break;
        const char *m = in->mnemonic; cs_x86 *d = &in->detail->x86;
        int im = d->op_count && d->operands[0].type == X86_OP_IMM; uint32_t t = im ? (uint32_t)d->operands[0].imm : 0;
        if (is_ret(m)) { res = x->keep_ra; break; }     /* resto de comparação não é valor de retorno (o teste compara o eax: lá conta como lido) */
        if (!strcmp(m, "int3")) break;
        if (!strcmp(m, "call")) {
            if (!im) { res = eax_reads(x, in, &kill); break; }
            res = eax_in(x, t, depth + 1); break;
        }
        if (!strcmp(m, "jmp")) {
            if (!im) break;
            if (x->is_func(x, t) && t != faddr) { res = eax_in(x, t, depth + 1); break; }
            a = t; continue;
        }
        if (m[0] == 'j') {
            if (!im || (x->is_func(x, t) && t != faddr)) break;
            if (eax_live(x, t, faddr, depth, budget)) break;
            a += in->size; continue;
        }
        if (eax_reads(x, in, &kill)) break;
        if (kill) { res = 0; break; }
        a += in->size;
    }
    cs_free(in, 1);
    return res;
}
static int eax_in(Xl *x, uint32_t fa, int depth) {
    if (depth > 5 || !x->is_func(x, fa)) return 1;       /* trocada pelo runtime: vale a leitura do original */
    if (!x->eaxm) x->eaxm = calloc(1u << 16, 8);
    uint32_t h = (fa * 2654435761u) >> 16;
    if ((uint32_t)(x->eaxm[h] >> 32) == fa) return (int)(x->eaxm[h] & 1);
    int budget = 64, r = eax_live(x, fa, fa, depth, &budget);
    if (depth <= 1) x->eaxm[h] = (uint64_t)fa << 32 | (uint32_t)r;
    return r;
}

/* ---------- comparação seguida de jcc/setcc/cmov: usa os NZCV do A64 ---------- */
static int eval_cc(int cc, int cf, int zf, int sf, int of, int pf) {
    int v; switch (cc >> 1) { case 0: v = of; break; case 1: v = cf; break; case 2: v = zf; break; case 3: v = cf | zf; break;
        case 4: v = sf; break; case 5: v = pf; break; case 6: v = sf ^ of; break; default: v = (sf ^ of) | zf; }
    return v ^ (cc & 1);
}
/* condição do A64 equivalente a cc depois da comparação do tipo kind; -1 = não dá */
static int a64_cc(int kind, int imm, int cc) {
    static const int8_t SUB[16] = { CC_VS, CC_VC, CC_LO, CC_HS, CC_EQ, CC_NE, CC_LS, CC_HI, CC_MI, CC_PL, -1, -1, CC_LT, CC_GE, CC_LE, CC_GT };
    static const int8_t AND[16] = { -1, -1, -1, -1, CC_EQ, CC_NE, CC_EQ, CC_NE, CC_MI, CC_PL, -1, -1, CC_LT, CC_GE, CC_LE, CC_GT };
    if (kind == 1) return SUB[cc];
    if (kind == 2) return AND[cc];
    if (kind == 3) return cc_reads(cc) & FCF ? -1 : SUB[cc];    /* inc/dec não mexem no CF */
    if (kind == 6) return (cc >> 1) == 1 ? CC_HS + (cc & 1) : (cc >> 1) == 3 ? -1 : SUB[cc];   /* add: C = CF */
    if (kind == 7) return cc == 4 || cc == 5 || cc == 8 || cc == 9 ? SUB[cc] : -1;             /* deslocamento: só ZF e SF */
    /* depois de um fcmp: menor, igual, maior, sem ordem -> ah (C0, C3, 0, todos) -> flags do test/sahf */
    static const uint8_t AH[4] = { 0x01, 0x40, 0x00, 0x45 };
    static const int8_t SET[16] = { -1, CC_MI, CC_EQ, CC_LS, CC_GT, -1, CC_GE, CC_VC, CC_VS, CC_LT, -1, CC_LE, CC_HI, CC_NE, CC_PL, -1 };
    int s = 0;
    if (kind == 5 && (cc_reads(cc) & FOF)) return -1;
    for (int o = 0; o < 4; o++) {
        int ah = AH[o], t;
        if (kind == 4) { int v = ah & imm; t = eval_cc(cc, 0, !v, 0, 0, !(__builtin_popcount((unsigned)v) & 1)); }
        else t = eval_cc(cc, ah & 1, ah >> 6 & 1, 0, 0, ah >> 2 & 1);
        s |= t << o;
    }
    return SET[s];
}
/* instruções cujo código gerado não mexe nos NZCV */
static int nz_safe(cs_insn *in) {
    static const char *const OK[] = { "mov", "movzx", "movsx", "lea", "push", "pop", "nop", "cdq", "cwde", "not", "leave", NULL };
    cs_x86 *d = &in->detail->x86; int op = d->opcode[0], mr = d->modrm, r = (mr >> 3) & 7;
    if (in->mnemonic[0] != 'f') return in_list(in->mnemonic, OK);
    if (mr < 0xC0) return ((op == 0xD9 || op == 0xDD) && (r == 0 || r == 2 || r == 3)) || ((op == 0xD8 || op == 0xDC) && r != 2 && r != 3) || (op == 0xDB && r == 0);
    if (op == 0xD9) return mr < 0xD0 || mr == 0xE0 || mr == 0xE1 || mr == 0xE8 || mr == 0xEE;
    if (op == 0xD8 || op == 0xDC || op == 0xDE) return r != 2 && r != 3;
    return op == 0xDD && mr >= 0xD8 && mr < 0xE0;
}
/* A partir de a, os flags da comparação só são lidos por jcc/setcc/cmov que
   sabem usar os NZCV? *sgn = alguma condição com sinal; *eax = eax lido. */
static int chain(F *f, uint32_t a, int kind, int imm, int *sgn, int *eax) {
    int used = 0, ek = 0, bud;
    if (f->x->no_flagopt) return 0;
    for (int n = 0; n < 60; n++) {
        if (used && !flags_at(f, a, FALL)) {
            if (eax && !ek && !*eax) { bud = 160; *eax = eax_live(f->x, a, f->faddr, 0, &bud); }
            f->nzk = kind; f->nzp = imm; f->nz_end = a;
            return 1;
        }
        if (is_tgt(f, a)) return 0;
        Ent *e = ent(f, a, 0); if (!e || !e->in) return 0;
        cs_insn *in = e->in; const char *m = in->mnemonic; int cc = -1, k;
        if (m[0] == 'j') cc = strcmp(m, "jmp") ? cc_of(m, "j") : -1;
        else if (!strncmp(m, "set", 3)) cc = cc_of(m, "set");
        else if (!strncmp(m, "cmov", 4)) cc = cc_of(m, "cmov");
        if (cc >= 0) {
            if (a64_cc(kind, imm, cc) < 0) return 0;
            if ((cc >> 1) == 0 || (cc >> 1) > 3) *sgn = 1;
            if (m[0] == 'j') {
                cs_x86 *d = &in->detail->x86;
                if (!d->op_count || d->operands[0].type != X86_OP_IMM) return 0;
                uint32_t t = (uint32_t)d->operands[0].imm;
                if (!is_start(f, t) || flags_at(f, t, FALL)) return 0;
                if (eax && !ek && !*eax) { bud = 160; *eax = eax_live(f->x, t, f->faddr, 0, &bud); }
            }
            used = 1;
        } else if (!nz_safe(in)) return 0;
        if (eax && !ek && m[0] != 'j') { if (eax_reads(f->x, in, &k)) *eax = 1; if (k) ek = 1; }
        a += in->size;
    }
    return 0;
}
/* fcom com o "fnstsw ax; test ah, k; jcc" (ou sahf) logo adiante: compara e
   desvia direto. Devolve 1 se o ax nem precisa ser montado. */
static int fcom_plan(F *f, cs_insn *in) {
    uint32_t a = (uint32_t)in->address + in->size, sw = 0;
    if (f->x->no_flagopt) return 0;
    for (int n = 0; n < 12; n++) {
        if (is_tgt(f, a)) return 0;
        Ent *e = ent(f, a, 0); if (!e || !e->in) return 0;
        cs_insn *i = e->in; cs_x86 *d = &i->detail->x86; int k;
        if (!sw) {
            if (d->opcode[0] == 0xDF && d->modrm == 0xE0) sw = a;
            else if (!nz_safe(i)) return 0;
        } else {
            int kind = 0, imm = 0;
            if (!strcmp(i->mnemonic, "sahf")) kind = 5;
            else if (!strcmp(i->mnemonic, "test") && d->op_count == 2 && d->operands[0].type == X86_OP_REG && d->operands[0].reg == X86_REG_AH &&
                     d->operands[1].type == X86_OP_IMM && !(d->operands[1].imm & 0xB8)) { kind = 4; imm = (int)(d->operands[1].imm & 0x45); }
            if (kind) {
                int sgn, eax = 0;
                if (!chain(f, a + i->size, kind, imm, &sgn, &eax)) return 0;
                f->skip[1] = a; f->skip[0] = eax ? 0 : sw;
                return !eax;
            }
            if (!nz_safe(i) || eax_reads(f->x, i, &k) || k) return 0;
            for (int q = 0; q < d->op_count; q++) if (d->operands[q].type == X86_OP_REG && reg32(d->operands[q].reg, &k) == 0) return 0;
        }
        a += i->size;
    }
    return 0;
}

/* add/sub/and/or/xor com flags vivos: d = a op b; grava só os flags em live
   (cf/zf/sf/of/pfres iguais aos do x86ops.h; operandos já com s bytes) */
static void store_nz(F *f, int live, int res) {
    Code *c = f->c;
    if (live & FZF) { a_csetw(c, 3, CC_EQ); a_strw_i(c, 3, RC, OFF(zf)); }
    if (live & FSF) { a_csetw(c, 3, CC_MI); a_strw_i(c, 3, RC, OFF(sf)); }
    if (live & FPF) { a_uxtb(c, 3, res); a_strw_i(c, 3, RC, OFF(pfres)); }
}
static void inline_flags(F *f, int op, int s, int d, int a, int isimm, uint32_t iv, int b, int live) {
    Code *c = f->c;
    int k = 32 - 8 * s;
    if (op <= A_SUB) {
        if (s < 4) {
            a_lslwi(c, 3, a, k);
            if (isimm) a_movw(c, 4, iv << k); else a_lslwi(c, 4, b, k);
            alu(f, op, 1, 5, 3, 0, 0, 4);
            a_lsrwi(c, d == XZR ? 0 : d, 5, k); if (d == XZR) d = 0;
        } else { if (d == XZR && (live & FPF)) d = 0; alu(f, op, 1, d, a, isimm, iv, b); }
        if (live & FCF) { a_csetw(c, 3, op == A_ADD ? CC_HS : CC_LO); a_strw_i(c, 3, RC, OFF(cf)); }
        if (live & FOF) { a_csetw(c, 3, CC_VS); a_strw_i(c, 3, RC, OFF(of)); }
    } else {
        if (d == XZR) d = 0;
        int nz = live & (FZF | FSF), S = s == 4 && op == A_AND && nz;
        alu(f, op, S, d, a, isimm, iv, b);
        if (nz && !S) { if (s < 4) { a_lslwi(c, 3, d, k); a_andsw(c, XZR, 3, 3); } else a_andsw(c, XZR, d, d); }
        if (live & FCF) a_strw_i(c, XZR, RC, OFF(cf));
        if (live & FOF) a_strw_i(c, XZR, RC, OFF(of));
    }
    store_nz(f, live, d);
}

/* ---------- pilha x87 em registradores ----------
   Num trecho de instruções x87 dentro de um bloco, os valores de ST(i) ficam
   em d16..d31 e o topo só é gravado no fim. Tudo volta ao struct CPU (st[],
   top) antes de qualquer chamada, desvio ou fim de bloco, então o resto do
   código vê o mesmo estado de antes. Valores já tirados da pilha (pop) não são
   gravados: ninguém mais os lê (menos em função com fincstp/ffree, xkeep). */
/* Um float lido da memória fica em s até alguém precisar dele em double: copiar
   (fld/fstp), comparar e trocar o sinal não precisam da conversão. */
static void xv_dbl(F *f, int p) { if (f->xs[p] == 1) { a_fcvt_ds(f->c, 16 + p, 16 + p); f->xs[p] = 0; } }
static void xv_drop(F *f, int k) { if (f->xval[k]) { f->xref[f->xr[k]]--; f->xval[k] = 0; } f->xdirty[k] = 0; }
static void xv_wb(F *f, int k) {
    if (!f->xval[k] || !f->xdirty[k]) return;
    if (f->xpos[k] >= f->xd || f->xkeep) xv_dbl(f, f->xr[k]), mem_i(f, 0xFD000000u, 8, 16 + f->xr[k], XB, (int32_t)OFF(st) + 8 * (f->xpos[k] - f->xtop));
    f->xdirty[k] = 0;
}
/* grava a pilha no struct; keep = os registradores continuam valendo depois */
static void xv_flush(F *f, int keep) {
    if (!f->xon) return;
    for (int k = 0; k < 8; k++) { xv_wb(f, k); if (f->xval[k] && f->xpos[k] < f->xd) xv_drop(f, k); }
    if (f->xd != f->xtop) {
        int d = f->xd - f->xtop;
        if (d > 0) a_addxi(f->c, XB, XB, (uint32_t)d * 8); else a_subxi(f->c, XB, XB, (uint32_t)-d * 8);
        f->xtop = f->xd;
    }
    if (!keep) f->xon = 0;
}
static void xv_begin(F *f) {
    if (f->xon && f->xd > -20 && f->xd < 100) return;
    xv_flush(f, 0);
    f->xon = 1; f->xd = f->xtop = 0;
    memset(f->xval, 0, sizeof f->xval); memset(f->xdirty, 0, sizeof f->xdirty); memset(f->xref, 0, sizeof f->xref); memset(f->xs, 0, sizeof f->xs);
}
static int xv_reg(F *f) { int p = 0; while (f->xref[p]) p++; return p; }     /* 8 posições, 16 registradores: sempre há um livre */
static int xv_claim(F *f, int pos) {
    int k = pos & 7;
    if (f->xval[k] && f->xpos[k] != pos) { xv_wb(f, k); xv_drop(f, k); }
    f->xpos[k] = pos;
    return k;
}
static void xv_set(F *f, int k, int p) { f->xref[p]++; xv_drop(f, k); f->xr[k] = (uint8_t)p; f->xval[k] = 1; }
static int XL(F *f, int i) {           /* registrador com ST(i), em s ou d (xs) */
    int pos = f->xd + i, k = xv_claim(f, pos);
    if (!f->xval[k]) { xv_set(f, k, xv_reg(f)); f->xs[f->xr[k]] = 0; mem_i(f, 0xFD400000u, 8, 16 + f->xr[k], XB, (int32_t)OFF(st) + 8 * (pos - f->xtop)); }
    return 16 + f->xr[k];
}
static int XS(F *f, int i) { return f->xs[XL(f, i) - 16]; }              /* ST(i) está em float? */
static int XR(F *f, int i) { int r = XL(f, i); xv_dbl(f, r - 16); return r; }     /* ST(i) em double, só para ler */
static int XW(F *f, int i) {           /* registrador onde escrever ST(i) */
    int k = xv_claim(f, f->xd + i);
    if (!f->xval[k] || f->xref[f->xr[k]] > 1) xv_set(f, k, xv_reg(f));
    f->xdirty[k] = 1; f->xs[f->xr[k]] = 0;
    return 16 + f->xr[k];
}
static void xv_copy(F *f, int from, int to) {     /* ST(to) = ST(from): aponta para o mesmo registrador */
    int p = XL(f, from) - 16, k;
    f->xref[p]++; k = xv_claim(f, f->xd + to); f->xref[p]--;
    xv_set(f, k, p); f->xdirty[k] = 1;
}
static void xv_swap(F *f, int i) {
    XL(f, 0); XL(f, i);
    int a = f->xd & 7, b = (f->xd + i) & 7; uint8_t t = f->xr[a];
    f->xr[a] = f->xr[b]; f->xr[b] = t; f->xdirty[a] = f->xdirty[b] = 1;
}
static void XPUSH(F *f) { f->xd--; }
static void XPOP(F *f) { int k = f->xd & 7; if (!f->xkeep && f->xval[k] && f->xpos[k] == f->xd) xv_drop(f, k); f->xd++; }

/* fsw_cc como o FCOM do runtime: > 0, < C0, = C3, sem ordem C0|C2|C3 */
static void fcom_dd(F *f, int a, int b, int sgl) {
    Code *c = f->c;
    a64(c, (sgl ? 0x1E202000u : 0x1E602000u) | (uint32_t)b << 16 | (uint32_t)a << 5);
    if (f->fc_only) return;               /* o jcc usa o resultado direto (fcom_plan) */
    a_movw(c, 11, 0);
    a_movw(c, 2, 0x100); a_cselw(c, 11, 2, 11, 4);
    a_movw(c, 2, 0x4000); a_cselw(c, 11, 2, 11, 0);
    a_movw(c, 2, 0x4500); a_cselw(c, 11, 2, 11, 6);
    a_strhw_i(c, 11, RC, OFF(fsw_cc)); f->sw11 = f->nxt;
}
static void fcom_st(F *f, int i) {
    if (XS(f, 0) && XS(f, i)) fcom_dd(f, XL(f, 0), XL(f, i), 1); else { int a = XR(f, 0); fcom_dd(f, a, XR(f, i), 0); }
}
/* A próxima instrução x87 é "fstp m32", sem desvio nem chamada no caminho?
   Então uma conta de dois floats cujo resultado só vai para lá pode ser feita
   em precisão simples: em double e arredondada depois dá sempre o mesmo valor
   (53 bits >= 2 x 24 + 2). */
static int to_f32(F *f) {
    uint32_t a = f->nxt;
    for (int n = 0; n < 12; n++) {
        Ent *e = ent(f, a, 0);
        if (!e || !e->in || e->start || e->tgt) return 0;
        const char *m = e->in->mnemonic; const cs_x86 *d = &e->in->detail->x86;
        if (!strcmp(m, "fstp")) return d->operands[0].type == X86_OP_MEM && d->operands[0].size == 4;
        if (m[0] == 'f' || m[0] == 'j' || !strcmp(m, "call") || !strncmp(m, "loop", 4) || !strcmp(m, "wait") || strstr(m, "ret") || strchr(m, ' ')) return 0;
        a += e->in->size;
    }
    return 0;
}
/* w = a op b; sgl: os dois em float e o resultado também */
static void fop(F *f, uint32_t op, int w, int a, int b, int sgl) {
    a_fop_d(f->c, sgl ? op & ~0x400000u : op, w, a, b);
    if (sgl) f->xs[w - 16] = 1;
}
/* x87 mais comum direto em A64 (mesma conta em double do x86ops.h).
   mo = operando de memória. Devolve 0 se não cobre. */
static int x87_inline(F *f, int op0, int modrm, int slot, const cs_x86_op *mo) {
    Code *c = f->c;
    if (slot < 8) {
        int r = slot;
        if (op0 == 0xD9 && r == 5) {                                /* fldcw */
            ld(f, 2, 11, memop(f, mo, 2, 9, 0)); a_strhw_i(c, 11, RC, OFF(fcw)); return 1;
        }
        if (op0 == 0xD9 && r == 7) {                                /* fnstcw */
            Adr A = memop(f, mo, 2, 9, 0); a_ldrhw_i(c, 11, RC, OFF(fcw)); st(f, 2, 11, A); return 1;
        }
        int d64 = op0 == 0xDD || op0 == 0xDC;
        static const uint32_t OPS[8] = { F_ADD, F_MUL, 0, 0, F_SUB, F_SUB, F_DIV, F_DIV };
        int ok = ((op0 == 0xD8 || op0 == 0xDC) && (r == 2 || r == 3 || OPS[r])) ||
                 (op0 == 0xDB && (r == 0 || r == 2 || r == 3)) || (op0 == 0xDF && (r == 0 || ((r == 5 || r == 7) && !g_tso))) ||
                 ((op0 == 0xD9 || op0 == 0xDD) && (r == 0 || r == 2 || r == 3));
        if (!ok) return 0;
        int ms = d64 || (op0 == 0xDF && r) ? 8 : op0 == 0xDF ? 2 : 4, isint = op0 == 0xDB || op0 == 0xDF;
        Adr A = memop(f, mo, ms, 9, !isint);
        if (f->err) return 1;
        xv_begin(f);
        if ((op0 == 0xD8 || op0 == 0xDC) && (r == 2 || r == 3)) {   /* fcom/fcomp m32/m64 */
            ldf(f, ms, 1, A);
            int sg = !d64 && XS(f, 0); if (!d64 && !sg) a_fcvt_ds(c, 1, 1);
            fcom_dd(f, sg ? XL(f, 0) : XR(f, 0), 1, sg);
            if (r == 3) XPOP(f);
            return 1;
        }
        if ((op0 == 0xDB && (r == 2 || r == 3)) || (op0 == 0xDF && r == 7)) {   /* fist/fistp m32, fistp m64: FIST32/FIST64 do runtime */
            int v = XR(f, 0);
            a_ldrhw_i(c, 11, RC, OFF(fcw)); a_ubfmw(c, 11, 11, 10, 11);   /* RC = (fcw >> 10) & 3 */
            a_frint_d(c, FR_N, 2, v);
            size_t j = c->n; a64(c, 0);                                   /* RC = 0 (o normal): já está */
            a_frint_d(c, FR_M, 3, v); a_frint_d(c, FR_P, 4, v); a_frint_d(c, FR_Z, 5, v);
            a_cmpwi(c, 11, 2); a_fcsel_d(c, 2, 4, 5, CC_EQ); a_fcsel_d(c, 2, 3, 2, CC_LO);
            c->p[j] = enc_cbz((int32_t)(c->n - j), 11);
            a_fcvtzs_xd(c, 0, 2);
            if (ms == 8) {
                a64(c, 0xD2F00002u);                                      /* x2 = 1 << 63 */
                a_subxi(c, 3, 2, 1); a64(c, 0xEB00001Fu | 3u << 16);      /* cmp x0, x3: passou do limite (saturou) */
                a64(c, 0x9A800000u | 2u << 5 | CC_EQ << 12);              /* csel x0, x2, x0, eq */
                a_fcmp_d(c, 2, 2); a64(c, 0x9A800000u | 2u << 5 | CC_VS << 12);
                if (A.k) mem_i(f, 0xF9000000u, 8, 0, A.reg, A.off); else a_str_g(c, 8, 0, RM, A.reg);
            } else {
                a_movw(c, 2, 0x80000000u);
                a_cmp_x_wsxtw(c, 0, 0); a_cselw(c, 0, 0, 2, 0);           /* fora do int32 -> 0x80000000 */
                a_fcmp_d(c, 2, 2); a_cselw(c, 0, 2, 0, 6);                /* NaN -> 0x80000000 */
                st(f, 4, 0, A);
            }
            if (r != 2) XPOP(f);
            return 1;
        }
        if (op0 == 0xDF && r == 5) {                                /* fild m64 */
            if (A.k) mem_i(f, 0xF9400000u, 8, 0, A.reg, A.off); else a_ldr_g(c, 8, 0, RM, A.reg);
            XPUSH(f); a64(c, 0x9E620000u | (uint32_t)XW(f, 0));     /* scvtf d, x0 */
            return 1;
        }
        if ((op0 == 0xDB || op0 == 0xDF) && r == 0) {               /* fild m32/m16 */
            ld(f, ms, 11, A); if (ms == 2) a_sxth(c, 11, 11);
            XPUSH(f); a_scvtf_dw(c, XW(f, 0), 11);
            return 1;
        }
        if ((op0 == 0xD9 || op0 == 0xDD) && r == 0) {               /* fld m32/m64 */
            XPUSH(f); int w = XW(f, 0);
            ldf(f, ms, w, A); f->xs[w - 16] = !d64;
            return 1;
        }
        if ((op0 == 0xD9 || op0 == 0xDD) && (r == 2 || r == 3)) {   /* fst/fstp m32/m64 */
            if (d64) stf(f, 8, XR(f, 0), A);
            else if (XS(f, 0)) stf(f, 4, XL(f, 0), A);
            else { a_fcvt_sd(c, 0, XR(f, 0)); stf(f, 4, 0, A); }
            if (r == 3) XPOP(f);
            return 1;
        }
        /* st0 = st0 op m32/m64 */
        ldf(f, ms, 1, A);
        int sg = !d64 && XS(f, 0) && to_f32(f); if (!d64 && !sg) a_fcvt_ds(c, 1, 1);
        int v = sg ? XL(f, 0) : XR(f, 0), w = XW(f, 0);
        if (r == 5 || r == 7) fop(f, OPS[r], w, 1, v, sg); else fop(f, OPS[r], w, v, 1, sg);
        return 1;
    }
    int rm = modrm & 63, reg = rm >> 3, i = rm & 7;
    static const uint32_t AOP[8] = { F_ADD, F_MUL, 0, 0, F_SUB, F_SUB, F_DIV, F_DIV };
    if (op0 == 0xDF && rm == 0x20) {                                    /* fnstsw ax */
        if (f->sw11 + 2 != f->nxt || is_start(f, f->sw11)) a_ldrhw_i(c, 11, RC, OFF(fsw_cc));
        a_subw(c, 9, XB, RC); a_lsrwi(c, 9, 9, 3);             /* o topo só importa em módulo 8 */
        if (f->xon && f->xd != f->xtop) { int d = f->xd - f->xtop; if (d > 0) a_addwi(c, 9, 9, (uint32_t)d); else a_subwi(c, 9, 9, (uint32_t)-d); }
        a_and7w(c, 9, 9);
        a_addw_lsl(c, 11, 11, 9, 11);
        a_bfiw(c, HR[0], 11, 0, 16); touch(f, 0);
        return 1;
    }
    int ok = (op0 == 0xD8 && AOP[reg]) || ((op0 == 0xDC || op0 == 0xDE) && AOP[reg]) ||
             ((op0 == 0xD8 || op0 == 0xDC) && (reg == 2 || reg == 3)) || (op0 == 0xDD && (reg == 4 || reg == 5)) ||
             (op0 == 0xDE && rm == 0x19) || (op0 == 0xDA && rm == 0x29) ||
             (op0 == 0xD9 && (rm == 0x20 || rm == 0x21 || rm == 0x3A || rm == 0x24 || rm == 0x28 || rm == 0x2E)) ||
             (op0 == 0xD9 && rm < 8) || (op0 == 0xDD && rm >= 0x18 && rm < 0x20) || (op0 == 0xD9 && rm > 8 && rm < 0x10);
    if (!ok) return 0;
    xv_begin(f);
    if (op0 == 0xD8 && AOP[reg]) {                 /* st0 = st0 op st(i) (4/6 normal, 5/7 invertido) */
        int sg = XS(f, 0) && XS(f, i) && to_f32(f), a0 = sg ? XL(f, 0) : XR(f, 0), ai = sg ? XL(f, i) : XR(f, i), w = XW(f, 0);
        if (reg == 5 || reg == 7) fop(f, AOP[reg], w, ai, a0, sg); else fop(f, AOP[reg], w, a0, ai, sg);
        return 1;
    }
    if ((op0 == 0xDC || op0 == 0xDE) && AOP[reg]) {  /* st(i) = st(i) op st0 (4 e 6 invertidos); DE tira da pilha */
        int sg = op0 == 0xDE && i == 1 && XS(f, 0) && XS(f, 1) && to_f32(f);
        int a0 = sg ? XL(f, 0) : XR(f, 0), ai = sg ? XL(f, i) : XR(f, i), w = XW(f, i);
        if (reg == 4 || reg == 6) fop(f, AOP[reg], w, a0, ai, sg); else fop(f, AOP[reg], w, ai, a0, sg);
        if (op0 == 0xDE) XPOP(f);
        return 1;
    }
    if (((op0 == 0xD8 || op0 == 0xDC) && (reg == 2 || reg == 3)) || (op0 == 0xDD && (reg == 4 || reg == 5))) {
        fcom_st(f, i);
        if (reg == 3 || reg == 5) XPOP(f);
        return 1;
    }
    if ((op0 == 0xDE && rm == 0x19) || (op0 == 0xDA && rm == 0x29)) {   /* fcompp / fucompp */
        fcom_st(f, 1);
        XPOP(f); XPOP(f);
        return 1;
    }
    if (op0 == 0xD9 && (rm == 0x20 || rm == 0x21 || rm == 0x3A)) {      /* fchs, fabs, fsqrt */
        int sg = XS(f, 0) && (rm != 0x3A || to_f32(f)), v = sg ? XL(f, 0) : XR(f, 0), w = XW(f, 0);
        a64(c, (rm == 0x20 ? 0x1E614000u : rm == 0x21 ? 0x1E60C000u : 0x1E61C000u) - (sg ? 0x400000u : 0) + ((uint32_t)v << 5 | (uint32_t)w));
        if (sg) f->xs[w - 16] = 1;
        return 1;
    }
    if (op0 == 0xD9 && rm == 0x24) {                                    /* ftst */
        a_fmov_d0(c, 1); { int sg = XS(f, 0); fcom_dd(f, sg ? XL(f, 0) : XR(f, 0), 1, sg); } return 1;
    }
    if (op0 == 0xD9 && (rm == 0x28 || rm == 0x2E)) {                    /* fld1, fldz */
        XPUSH(f); int w = XW(f, 0);
        if (rm == 0x28) a_fmov_d1(c, w); else { a_fmov_d0(c, w); f->xs[w - 16] = 2; }
        return 1;
    }
    if (op0 == 0xD9 && rm < 8) {                                        /* fld st(i) */
        XL(f, rm); XPUSH(f); xv_copy(f, rm + 1, 0);
        return 1;
    }
    if (op0 == 0xDD && rm >= 0x18 && rm < 0x20) {                       /* fstp st(i) */
        int k = rm - 0x18;
        if (k) xv_copy(f, 0, k);
        XPOP(f);
        return 1;
    }
    /* fxch st(i) */
    xv_swap(f, rm - 8);
    return 1;
}

/* _ftol2 do compilador da Microsoft (converte ST0 para inteiro de 64 bits em
   edx:eax, cortando a fração), chamado a cada (int)float do jogo: vira uma
   instrução. As entradas "_sse" testam antes uma variável que aqui é sempre 0.
   Fora do alcance ou NaN: 0x8000000000000000, como o fistp. */
static int is_ftol2(F *f, const cs_insn *in) {
    static const uint8_t SIG[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x83, 0xE4, 0xF0, 0xD9, 0xC0, 0xD9, 0x54, 0x24, 0x18, 0xDF, 0x7C, 0x24, 0x10,
                                   0xDF, 0x6C, 0x24, 0x10, 0x8B, 0x54, 0x24, 0x18, 0x8B, 0x44, 0x24, 0x10, 0x85, 0xC0, 0x74, 0x3C, 0xDE, 0xE9 };
    const cs_x86 *d = &in->detail->x86;
    if (f->x->no_flagopt || strcmp(in->mnemonic, "call") || d->operands[0].type != X86_OP_IMM) return 0;
    uint32_t t = (uint32_t)d->operands[0].imm;
    if (!in_code(f->x, t) || !in_code(f->x, t + 64)) return 0;
    const uint8_t *p = f->x->mem + t;
    if (p[0] == 0x83 && p[1] == 0x3D && !p[6] && p[7] == 0x74) { t += 9 + (uint32_t)(int32_t)(int8_t)p[8]; if (!in_code(f->x, t) || !in_code(f->x, t + 64)) return 0; p = f->x->mem + t; }
    return !memcmp(p, SIG, sizeof SIG);
}
static void ftol2(F *f) {
    Code *c = f->c;
    xv_begin(f);
    int v = XR(f, 0);
    a_fcvtzs_xd(c, 0, v);
    a64(c, 0xD2F00002u);                                      /* x2 = 1 << 63 */
    a_subxi(c, 3, 2, 1); a64(c, 0xEB00001Fu | 3u << 16);      /* cmp x0, x3: passou do limite (saturou) */
    a64(c, 0x9A800000u | 2u << 5 | CC_EQ << 12);              /* csel x0, x2, x0, eq */
    a_fcmp_d(c, v, v); a64(c, 0x9A800000u | 2u << 5 | CC_VS << 12);
    XPOP(f);
    movr(f, HR[0], 0); a64(c, 0xD360FC00u | (uint32_t)HR[2]); /* edx = x0 >> 32 */
    touch(f, 0); touch(f, 2); f->nzk = 0;
}

/* ---------- uma instrução; devolve 1 se encerra o bloco ---------- */
static int insn(F *f, cs_insn *in) {
    Code *c = f->c;
    g_stk = -1;
    cs_x86 *x = &in->detail->x86;
    const cs_x86_op *o = x->operands;
    const char *m = in->mnemonic;
    uint32_t at = (uint32_t)in->address, nxt = at + in->size;
    int s = x->op_count ? o[0].size : 4;
    if (at >= f->nz_end) f->nzk = 0;
    if (at == f->skip[0] || at == f->skip[1]) return 0;      /* comparação de floats já resolvida no fcom */
    f->fc_only = 0;

    if (m[0] == 'f' && x->opcode[0] >= 0xD8 && x->opcode[0] <= 0xDF) {
        int op0 = x->opcode[0], modrm = x->modrm, slot, r = (modrm >> 3) & 7;
        const cs_x86_op *mo = NULL;
        if ((modrm >> 6) != 3) {
            int k; for (k = 0; k < x->op_count && o[k].type != X86_OP_MEM; k++) ;
            if (k == x->op_count) { f->err = "x87 mem"; return 1; }
            mo = &o[k];
            slot = r;
        } else slot = 8 + (modrm & 63);
        int g = (op0 - 0xD8) * 72 + slot;
        if (!XL_X87[g]) { f->err = "x87"; return 1; }
        if (!f->x->no_x87inline) {
            if (((op0 == 0xD8 || op0 == 0xDC) && (r == 2 || r == 3)) || (op0 == 0xDD && slot >= 8 && (r == 4 || r == 5)) ||
                (op0 == 0xDE && modrm == 0xD9) || (op0 == 0xDA && modrm == 0xE9) || (op0 == 0xD9 && modrm == 0xE4)) f->fc_only = fcom_plan(f, in);
            if (x87_inline(f, op0, modrm, slot, mo)) return f->err != NULL;
        }
        if (mo) movr(f, 1, ea(f, mo, 1));
        mov_x0(f);
        xv_flush(f, 0); xl_top_out(c);
        if (op0 == 0xDF && modrm == 0xE0) call_sync(f, XL_GOT_X87 + g);   /* fnstsw ax escreve eax */
        else call_slot(f, XL_GOT_X87 + g);
        xl_top_in(c);
        return 0;
    }
    if (!strcmp(m, "nop") || !strcmp(m, "pause") || !strcmp(m, "wait") || !strcmp(m, "fwait")) return 0;
    {   /* o gen.py também não traduz estas (código que nunca roda): fica o aviso de não implementado */
        static const char *const J[] = { "int3", "hlt", "in", "out", "cli", "sti", "aam", "aas", "aaa", "daa", "das",
            "iretd", "ljmp", "int1", "les", "insb", "insd", "outsb", "outsd", "salc", "into", "bound", "retf",
            "xlatb", "arpl", "verw", "sldt", "lcall", "int", "lds", "enter", NULL };
        for (int i = 0; J[i]; i++) if (!strcmp(m, J[i])) {
            sync_out(f); mov_x0(f); a_movw(c, 1, at); call_slot(f, XL_GOT_UNIMPL); return 1;
        }
    }
    if (!strcmp(m, "mov") || !strcmp(m, "movzx") || !strcmp(m, "movsx")) {
        int ss = o[1].size, d = dst(&o[0], 1), sx = m[3] == 's', p;
        if (o[0].type == X86_OP_MEM) {
            int v = o[1].type == X86_OP_IMM && !((uint32_t)o[1].imm & (s == 4 ? 0xFFFFFFFFu : (1u << (8 * s)) - 1)) ? XZR : rs(f, &o[1], s, 1, 0);
            wr(f, &o[0], s, v, NULL); return 0;
        }
        if (o[1].type == X86_OP_REG && ss < 4 && m[3]) {        /* extensão de registrador */
            int r = reg32(o[1].reg, &p), h;
            if (r < 0) { f->err = "reg"; return 1; }
            h = gr(f, r);
            int lsb = p == 9 ? 8 : 0, msb = p == 16 ? 15 : lsb + 7;
            if (sx) a_sbfmw(c, d, h, lsb, msb); else a_ubfmw(c, d, h, lsb, msb);
        } else {
            int v = rs(f, &o[1], ss, d, 0);
            if (sx) { if (ss == 1) a_sxtb(c, d, v); else a_sxth(c, d, v); }
            else d = v;
        }
        wr(f, &o[0], s, d, NULL); return 0;
    }
    if (!strcmp(m, "lea")) {
        cs_x86_op t = o[1]; t.mem.segment = X86_REG_INVALID;
        if (o[0].reg == X86_REG_ESP && t.mem.base == X86_REG_ESP && t.mem.index == X86_REG_INVALID) { f->ed += (int32_t)t.mem.disp; return 0; }
        int d = ea(f, &t, dst(&o[0], 1));
        if (f->err) return 1;
        wr(f, &o[0], s, d, NULL); return 0;
    }
    if (!strcmp(m, "push") && s == 4) {
        int v = o[0].type == X86_OP_IMM && !(uint32_t)o[0].imm ? XZR : rs(f, &o[0], 4, 1, 1);
        if (f->err) return 1;
        push_w(f, v, 4); return 0;
    }
    if (!strcmp(m, "pop") && s == 4) {
        int d = dst(&o[0], 1);
        if (d == HR[4]) d = 1;
        pop_w(f, d, 4); wr(f, &o[0], 4, d, NULL); return 0;
    }
    if (!strcmp(m, "leave")) {
        cs_x86_op t = mk_mem(X86_REG_EBP, 0); Adr A = memop(f, &t, 4, 9, 0);
        f->ed = 0; addi(f, HR[4], HR[5], 4); esp_ptr(f);
        ld(f, 4, HR[5], A);
        touch(f, 4);
        for (int i = 0; i < NBC; i++) if (f->bc[i].r == 5) { f->bc[i].r = 4; f->bc[i].k += 4; }
        return 0;
    }
    if (!strcmp(m, "cdq")) { a_asrwi(c, HR[2], HR[0], 31); touch(f, 2); return 0; }
    if (!strcmp(m, "cwde")) { a_sxth(c, HR[0], HR[0]); touch(f, 0); return 0; }
    if (!strcmp(m, "xchg") && o[0].type == X86_OP_REG && o[1].type == X86_OP_REG) {
        rd(f, &o[0], s, 1); rd(f, &o[1], s, 2); wr(f, &o[0], s, 2, NULL); wr(f, &o[1], s, 1, NULL); return 0;
    }
    if (!strncmp(m, "lock ", 5) || ((!strcmp(m, "xadd") || !strcmp(m, "cmpxchg")) && o[0].type == X86_OP_MEM)) {
        const char *mm = strncmp(m, "lock ", 5) ? m : m + 5;
        if (o[0].type != X86_OP_MEM) { f->err = "lock reg"; return 1; }
        int lg = s == 1 ? 0 : s == 2 ? 1 : 2;
        movr(f, 1, ea(f, &o[0], 1));
        if (f->err) return 1;
        if (!strcmp(mm, "xadd") || !strcmp(mm, "xchg") || !strcmp(mm, "cmpxchg")) {
            rd(f, &o[1], s, 2); a_movw(c, 3, (uint32_t)s);
            if (!strcmp(mm, "cmpxchg")) { misc(f, XM_CMPXCHG); return 0; }
            misc0(f, !strcmp(mm, "xadd") ? XM_XADD : XM_XCHG);
            wr(f, &o[1], s, 0, NULL);
            return 0;
        }
        static const char *const OPS[] = { "add", "sub", "or", "and", "xor", "inc", "dec", NULL };
        int k; for (k = 0; OPS[k] && strcmp(OPS[k], mm); k++) ;
        if (!OPS[k]) { f->err = "lock op"; return 1; }
        if (k < 5) rd(f, &o[1], s, 2); else a_movw(c, 2, 1);
        a_movw(c, 3, (uint32_t)(k * 4 + lg));
        misc0(f, XM_LOCKRMW);
        return 0;
    }
    if (!strcmp(m, "xchg")) {   /* com memória (atômico, como o C) */
        const cs_x86_op *mo = o[0].type == X86_OP_MEM ? &o[0] : &o[1], *ro = mo == &o[0] ? &o[1] : &o[0];
        movr(f, 1, ea(f, mo, 1));
        rd(f, ro, s, 2); a_movw(c, 3, (uint32_t)s);
        misc0(f, XM_XCHG); wr(f, ro, s, 0, NULL);
        return 0;
    }
    if (x->op_count == 1 && (!strcmp(m, "mul") || !strcmp(m, "div") || !strcmp(m, "idiv") || !strcmp(m, "imul"))) {
        int b = !strcmp(m, "mul") ? XM_MUL : !strcmp(m, "div") ? XM_DIV : !strcmp(m, "idiv") ? XM_IDIV : XM_IMUL1;
        rd(f, &o[0], s, 1);
        if (f->err) return 1;
        if (s == 4 && (b == XM_MUL || b == XM_IMUL1)) {
            int live = flags_after(f, in, FCF | FOF);
            a64(c, (b == XM_MUL ? 0x9BA07C00u : 0x9B207C00u) | 1u << 16 | (uint32_t)HR[0] << 5);   /* umull/smull x0, eax, w1 */
            if (live) {
                if (b == XM_MUL) { a64(c, 0xD360FC00u | 2); a_cmpwi(c, 2, 0); } else a_cmp_x_wsxtw(c, 0, 0);
                a_csetw(c, 3, CC_NE); a_strw_i(c, 3, RC, OFF(cf)); a_strw_i(c, 3, RC, OFF(of));
            }
            a64(c, 0xD360FC00u | (uint32_t)HR[2]);         /* lsr edx, x0, #32 */
            movr(f, HR[0], 0); touch(f, 0); touch(f, 2);
            return 0;
        }
        if (s == 4) {
            int sg = b == XM_IDIV;
            esp_sync(f); xv_flush(f, 0); bc_clear(f);
            size_t j = c->n; a64(c, 0);
            misc(f, b + 2);                                 /* divisor 0: o aviso de sempre */
            c->p[j] = enc_cbnz((int32_t)(c->n - j), 1);
            movr(f, 0, HR[0]); a64(c, 0xB3607C00u | (uint32_t)HR[2] << 5);      /* bfi x0, edx, #32, #32 */
            if (sg) a64(c, 0x93407C00u | 1u << 5 | 1);                          /* sxtw x1, w1 */
            a64(c, (sg ? 0x9AC00C00u : 0x9AC00800u) | 1u << 16 | 2);            /* div x2, x0, x1 */
            a64(c, 0x9B008000u | 1u << 16 | 2u << 5 | 3);                       /* msub x3, x2, x1, x0 */
            movr(f, HR[0], 2); movr(f, HR[2], 3);
            return 0;
        }
        misc(f, b + (s == 1 ? 0 : 1));
        return 0;
    }
    if (!strcmp(m, "rcl") || !strcmp(m, "rcr") || !strcmp(m, "shld") || !strcmp(m, "shrd")) {
        int sh = m[0] == 's';
        if (sh && s != 4) { f->err = "shxd16"; return 1; }
        rd(f, &o[0], s, 1);
        if (sh) { rd(f, &o[1], 4, 2); rd(f, &o[2], 1, 3); }
        else if (x->op_count > 1) rd(f, &o[1], 1, 2); else a_movw(c, 2, 1);
        if (f->err) return 1;
        misc0(f, sh ? (!strcmp(m, "shld") ? XM_SHLD : XM_SHRD) : (!strcmp(m, "rcl") ? XM_RCL : XM_RCR) + (s == 1 ? 0 : s == 2 ? 1 : 2));
        wr(f, &o[0], s, 0, NULL);
        return 0;
    }
    if (!strcmp(m, "pushfd")) { misc0(f, XM_GETFLAGS); push_w(f, 0, 4); return 0; }
    if (!strcmp(m, "popfd")) { pop_w(f, 1, 4); misc0(f, XM_SETFLAGS); return 0; }
    if (!strcmp(m, "sahf")) { misc(f, XM_SAHF); return 0; }
    if (!strcmp(m, "lahf")) { misc(f, XM_LAHF); return 0; }
    if (!strcmp(m, "cpuid")) { misc(f, XM_CPUID); return 0; }
    if (!strcmp(m, "rdtsc")) { misc(f, XM_RDTSC); return 0; }
    if (!strcmp(m, "clc") || !strcmp(m, "stc")) { a_movw(c, 1, m[0] == 's'); a_strw_i(c, 1, RC, OFF(cf)); return 0; }
    if (!strcmp(m, "cld") || !strcmp(m, "std")) { a_movw(c, 1, m[0] == 's'); a_strw_i(c, 1, RC, OFF(df)); return 0; }
    if (!strcmp(m, "cmc")) { a_ldrw_i(c, 1, RC, OFF(cf)); a64(c, 0x52000021u); a_strw_i(c, 1, RC, OFF(cf)); return 0; }
    {   /* instruções de string */
        const char *mm = m; int rep = 0;
        if (!strncmp(mm, "rep ", 4)) { rep = 1; mm += 4; }
        else if (!strncmp(mm, "repe ", 5) || !strncmp(mm, "repz ", 5)) { rep = 2; mm += 5; }
        else if (!strncmp(mm, "repne ", 6) || !strncmp(mm, "repnz ", 6)) { rep = 3; mm += 6; }
        static const char *const K[] = { "movs", "stos", "lods", "cmps", "scas" };
        size_t L = strlen(mm);
        if (x->opcode[0] != 0x0F && L == 5 && strchr("bwd", mm[4])) {
            int k; for (k = 0; k < 5 && strncmp(mm, K[k], 4); k++) ;
            if (k < 5 && !(k == 0 && mm[4] == 'd' && x->opcode[0] != 0xA5)) {
                int z = mm[4] == 'b' ? 1 : mm[4] == 'w' ? 2 : 4, lg = z >> 1;
                if (!rep && k < 3) {                        /* um elemento: direto */
                    cs_x86_op si = mk_mem(X86_REG_ESI, 0), di = mk_mem(X86_REG_EDI, 0); int v = HR[0];
                    if (k != 1) { v = k == 2 && z == 4 ? HR[0] : 1; ld(f, z, v, memop(f, &si, z, 9, 0)); }
                    if (k != 2) st(f, z, v, memop(f, &di, z, 9, 0));
                    else { if (z < 4) a_bfiw(c, HR[0], 1, 0, 8 * z); touch(f, 0); }
                    a_ldrw_i(c, 3, RC, OFF(df)); a_movw(c, 4, (uint32_t)z);
                    a64(c, 0x4B000000u | 3u << 16 | (uint32_t)(lg + 1) << 10 | 4u << 5 | 4);     /* w4 = z - df * 2z */
                    if (k != 1) { a_addw(c, HR[6], HR[6], 4); touch(f, 6); }
                    if (k != 2) { a_addw(c, HR[7], HR[7], 4); touch(f, 7); }
                    return 0;
                }
                a_movw(c, 1, (uint32_t)k); a_movw(c, 2, (uint32_t)z); a_movw(c, 3, (uint32_t)rep);
                misc(f, XM_STR);
                return 0;
            }
        }
    }
    if (!strcmp(m, "bsf") || !strcmp(m, "bsr")) {
        rd(f, &o[1], s, 1); rd(f, &o[0], s, 2);
        misc0(f, m[2] == 'f' ? XM_BSF : XM_BSR);
        wr(f, &o[0], s, 0, NULL); return 0;
    }
    if (!strcmp(m, "bswap")) { int r = rs(f, &o[0], 4, 1, 1), d = dst(&o[0], 0); a64(c, 0x5AC00800u | (uint32_t)r << 5 | (uint32_t)d); wr(f, &o[0], 4, d, NULL); return 0; }
    if (!strcmp(m, "bt") || !strcmp(m, "bts") || !strcmp(m, "btr") || !strcmp(m, "btc")) {
        if (o[0].type == X86_OP_MEM && o[1].type == X86_OP_REG) { f->err = "bt mem,reg"; return 1; }
        Adr A = { 0, 0, 0, 0 }; int im = o[0].type == X86_OP_MEM, a = 1;
        if (im) { A = memop(f, &o[0], s, RA, 0); if (f->err) return 1; ld(f, s, 1, A); } else a = rs(f, &o[0], s, 1, 1);
        rd(f, &o[1], s, 2);
        a_movw(c, 3, (uint32_t)(8 * s - 1)); a_andw(c, 2, 2, 3);
        a_lsrvw(c, 3, a, 2); a64(c, 0x12000063u);            /* and w3, w3, #1 */
        a_strw_i(c, 3, RC, OFF(cf));
        if (m[2]) {
            a_movw(c, 4, 1); a_lslvw(c, 4, 4, 2);
            if (m[2] == 's') a_orrw(c, 0, a, 4);
            else if (m[2] == 'c') a_eorw(c, 0, a, 4);
            else a64(c, 0x0A200000u | 4u << 16 | (uint32_t)a << 5);   /* bic w0, a, w4 */
            wr(f, &o[0], s, 0, im ? &A : NULL);
        }
        return 0;
    }
    if (!strcmp(m, "cbw")) { a_sxtb(c, 1, HR[0]); a_bfiw(c, HR[0], 1, 0, 16); touch(f, 0); return 0; }
    if (!strcmp(m, "cwd")) { a_sxth(c, 1, HR[0]); a_asrwi(c, 1, 1, 31); a_bfiw(c, HR[2], 1, 0, 16); touch(f, 2); return 0; }
    if (!strcmp(m, "pushal")) {   /* PUSHAD do x86ops.h */
        a_movrw(c, 3, gr(f, 4));
        for (int k = 0; k < 8; k++) push_w(f, k == 4 ? 3 : HR[k], 4);
        return 0;
    }
    if (!strcmp(m, "popal")) {
        for (int k = 7; k >= 0; k--) if (k == 4) f->ed += 4; else { pop_w(f, HR[k], 4); touch(f, k); }
        return 0;
    }
    if ((!strcmp(m, "push") || !strcmp(m, "pop")) && s == 2) {
        if (m[1] == 'u') push_w(f, rs(f, &o[0], 2, 1, 0), 2);
        else { pop_w(f, 1, 2); wr(f, &o[0], 2, 1, NULL); }
        return 0;
    }
    if (!strncmp(m, "loop", 4) || !strcmp(m, "jecxz") || !strcmp(m, "jcxz")) {
        uint32_t t = (uint32_t)o[0].imm;
        int w = HR[1];
        esp_sync(f);
        if (m[0] == 'l') { a_subwi(c, w, w, 1); touch(f, 1); }
        if (!strcmp(m, "jcxz")) { a_uxth(c, 1, w); w = 1; }
        if (m[0] == 'l' && m[4]) {
            a_cmpwi(c, w, 0); a_csetw(c, 0, CC_NE);
            a_ldrw_i(c, 2, RC, OFF(zf)); if (m[4] == 'n') a64(c, 0x52000042u); a_andw(c, 0, 0, 2); w = 0;
        }
        branch_to(f, m[0] == 'j' ? enc_cbz(0, w) : enc_cbnz(0, w), t);
        return 0;
    }
    /* aritmética */
    if (!strcmp(m, "add") || !strcmp(m, "sub") || !strcmp(m, "adc") || !strcmp(m, "sbb") || !strcmp(m, "and") ||
        !strcmp(m, "or") || !strcmp(m, "xor") || !strcmp(m, "cmp") || !strcmp(m, "test")) {
        int store = strcmp(m, "cmp") && strcmp(m, "test"), cy = !strcmp(m, "adc") || !strcmp(m, "sbb");
        int op = m[0] == 'a' ? (m[1] == 'n' ? A_AND : A_ADD) : m[0] == 's' || m[0] == 'c' ? A_SUB : m[0] == 't' ? A_AND : m[0] == 'o' ? A_OR : A_XOR;
        int live = flags_after(f, in, FALL);
        if (f->nzk && live) { f->err = "fusão"; return 1; }     /* não acontece: chain() já conferiu */
        if ((op == A_XOR || (op == A_SUB && store && !cy)) && o[0].type == X86_OP_REG && o[1].type == X86_OP_REG && o[0].reg == o[1].reg) {
            int d = dst(&o[0], 1);
            a_movw(c, d, 0); wr(f, &o[0], s, d, NULL);
            if (live & FCF) a_strw_i(c, XZR, RC, OFF(cf));
            if (live & FOF) a_strw_i(c, XZR, RC, OFF(of));
            if (live & FSF) a_strw_i(c, XZR, RC, OFF(sf));
            if (live & FPF) a_strw_i(c, XZR, RC, OFF(pfres));
            if (live & FZF) { a_movw(c, 2, 1); a_strw_i(c, 2, RC, OFF(zf)); }
            return 0;
        }
        if (!live && !store) return 0;
        int im = o[1].type == X86_OP_IMM, mem = o[0].type == X86_OP_MEM, sgn = 0, fused = 0;
        uint32_t iv = im ? (uint32_t)o[1].imm & (s == 4 ? 0xFFFFFFFFu : (1u << (8 * s)) - 1) : 0;
        if (!live && im && !cy && op <= A_SUB && o[0].type == X86_OP_REG && o[0].reg == X86_REG_ESP) { f->ed += (int32_t)(op == A_ADD ? iv : 0u - iv); return 0; }
        if (live && !cy && (s == 4 || !store)) fused = chain(f, nxt, op == A_SUB ? 1 : op == A_ADD ? 6 : 2, 0, &sgn, NULL);
        if (fused && !sgn && s < 4 && !store && op == A_AND && !mem && (im || (o[1].type == X86_OP_REG && o[0].reg == o[1].reg))) {
            int p, q = reg32(o[0].reg, &p);
            uint32_t e = q < 0 ? 0 : lgimm((im ? iv : s == 1 ? 0xFFu : 0xFFFFu) << (p == 9 ? 8 : 0));
            if (e) { a64(c, 0x72000000u | e | (uint32_t)gr(f, q) << 5 | XZR); return 0; }      /* tst no registrador inteiro */
        }
        Adr A = { 0, 0, 0, 0 };
        if (mem) { A = memop(f, &o[0], s, RA, 0); if (f->err) return 1; }
        int ext = s < 4 && (live || cy), a = 1, b = 2;
        if (mem) ld(f, s, 1, A); else a = rs(f, &o[0], s, 1, ext);
        if (!im || (cy && s < 4)) b = rs(f, &o[1], s, 2, ext);
        if (f->err) return 1;
        int d = store ? (s == 4 ? dst(&o[0], 0) : 0) : XZR;
        if (cy && s < 4) {
            movr(f, 1, a); movr(f, 2, b); helper(f, helper_slot(m, s)); wr(f, &o[0], s, 0, NULL);
            return 0;
        }
        if (cy) {
            if (im) { if (iv) { a_movw(c, 2, iv); b = 2; } else b = XZR; }
            if (f->cf_at != at || f->cf_k != (op == A_SUB)) {      /* senão, o C do add/sub logo antes já serve */
                a_ldrw_i(c, 3, RC, OFF(cf));
                if (op == A_ADD) a_cmpwi(c, 3, 1); else a_subsw(c, XZR, XZR, 3);      /* C = cf / C = !cf */
            }
            a64(c, (op == A_ADD ? 0x3A000000u : 0x7A000000u) | (uint32_t)b << 16 | (uint32_t)a << 5 | (uint32_t)d);   /* adcs/sbcs */
            if (live & FCF) { a_csetw(c, 3, op == A_ADD ? CC_HS : CC_LO); a_strw_i(c, 3, RC, OFF(cf)); }
            if (live & FOF) { a_csetw(c, 3, CC_VS); a_strw_i(c, 3, RC, OFF(of)); }
            store_nz(f, live, d);
            f->cf_at = nxt; f->cf_k = op == A_SUB;
        } else if (fused) {
            if (s < 4 && sgn) {
                int k = 32 - 8 * s; a_lslwi(c, 1, a, k);
                if (im) iv <<= k; else { a_lslwi(c, 2, b, k); b = 2; }
                a = 1;
            }
            alu(f, op, op <= A_AND, d, a, im, iv, b);
            if (op > A_AND) a_andsw(c, XZR, d, d);
        } else if (!live) alu(f, op, 0, d, a, im, iv, b);
        else { inline_flags(f, op, s, d, a, im, iv, b, live); if (op <= A_SUB && s == 4) { f->cf_at = nxt; f->cf_k = op == A_SUB; } }
        if (store) wr(f, &o[0], s, d, mem ? &A : NULL);
        return 0;
    }
    if (!strcmp(m, "inc") || !strcmp(m, "dec") || !strcmp(m, "neg") || !strcmp(m, "not")) {
        int live = m[1] == 'o' ? 0 : flags_after(f, in, FALL), mem = o[0].type == X86_OP_MEM, sgn = 0, a = 1;
        int op = m[0] == 'i' ? A_ADD : A_SUB, neg = m[0] == 'n', d = dst(&o[0], 0);
        if (!neg) live &= ~FCF;
        if (!neg && !live && d == HR[4]) { f->ed += op == A_ADD ? 1 : -1; return 0; }
        int fused = live && s == 4 && chain(f, nxt, neg ? 1 : 3, 0, &sgn, NULL);
        Adr A = { 0, 0, 0, 0 };
        if (mem) { A = memop(f, &o[0], s, RA, 0); if (f->err) return 1; ld(f, s, 1, A); } else a = rs(f, &o[0], s, 1, s < 4 && live);
        if (m[1] == 'o') a_mvnw(c, d, a);
        else if (neg) { if (fused) a_subsw(c, d, XZR, a); else if (live) inline_flags(f, A_SUB, s, d, XZR, 0, 0, a, live); else a_subw(c, d, XZR, a); }
        else if (!live || fused) alu(f, op, fused, d, a, 1, 1, 0);
        else inline_flags(f, op, s, d, a, 1, 1, 0, live);
        wr(f, &o[0], s, d, mem ? &A : NULL);
        return 0;
    }
    if (!strcmp(m, "shl") || !strcmp(m, "sal") || !strcmp(m, "shr") || !strcmp(m, "sar") || !strcmp(m, "rol") || !strcmp(m, "ror")) {
        const char *fn = !strcmp(m, "sal") ? "shl" : m;
        int left = fn[2] == 'l', ar = fn[1] == 'a', mem = o[0].type == X86_OP_MEM, live = flags_after(f, in, FALL);
        int fix = x->op_count == 1 ? 1 : o[1].type == X86_OP_IMM ? (int)(o[1].imm & 0x1F) : -1;
        Adr A = { 0, 0, 0, 0 }; int a = 1;
        if (mem) { A = memop(f, &o[0], s, RA, 0); if (f->err) return 1; ld(f, s, 1, A); }
        else a = rs(f, &o[0], s, 1, 1);
        if (s == 4 && fix > 0 && (fn[0] == 's' || !live)) {
            int d = dst(&o[0], 0);
            int sgn, fused = live && chain(f, nxt, 7, 0, &sgn, NULL);
            if (live && !fused) {     /* contagem fixa, flags vivos: cf/of/zf/sf/pfres como no x86ops.h */
                if (d == a && live & (FCF | FOF)) { movr(f, 1, a); a = 1; }
                if (left) a_lslwi(c, d, a, fix); else if (ar) a_asrwi(c, d, a, fix); else a_lsrwi(c, d, a, fix);
                if (live & (FCF | FOF)) { if (left) a_ubfmw(c, 3, a, 32 - fix, 32 - fix); else a_ubfmw(c, 3, a, fix - 1, fix - 1); }
                if (live & FCF) a_strw_i(c, 3, RC, OFF(cf));
                if (live & FOF) {
                    if (left) { a_lsrwi(c, 4, d, 31); a_eorw(c, 4, 4, 3); } else if (ar) a_movw(c, 4, 0); else a_lsrwi(c, 4, a, 31);
                    a_strw_i(c, 4, RC, OFF(of));
                }
                if (live & (FZF | FSF)) a_andsw(c, XZR, d, d);
                store_nz(f, live, d);
            } else if (fn[0] == 'r') { int k = left ? (32 - fix) & 31 : fix; a64(c, 0x13800000u | (uint32_t)a << 16 | (uint32_t)k << 10 | (uint32_t)a << 5 | (uint32_t)d); }   /* ror (extr) */
            else if (left) a_lslwi(c, d, a, fix); else if (ar) a_asrwi(c, d, a, fix); else a_lsrwi(c, d, a, fix);
            if (fused) a_andsw(c, XZR, d, d);
            wr(f, &o[0], 4, d, mem ? &A : NULL);
            return 0;
        }
        int b = 2;
        if (x->op_count > 1 && fix < 0) b = rs(f, &o[1], 1, 2, 0); else if (live || fn[0] != 's' || fix <= 0) a_movw(c, 2, (uint32_t)fix);
        if (fn[0] == 's' && !live && (s < 4 || fix < 0)) {
            /* contagem em cl: o A64 também usa a contagem módulo 32. Em 8/16
               bits o valor já veio estendido e só a parte baixa é gravada */
            int d = dst(&o[0], 0);
            if (s < 4) {
                if (ar) { if (s == 1) a_sxtb(c, 1, a); else a_sxth(c, 1, a); a = 1; }
                if (fix > 0) { if (left) a_lslwi(c, 0, a, fix); else if (ar) a_asrwi(c, 0, a, fix); else a_lsrwi(c, 0, a, fix);
                               wr(f, &o[0], s, 0, mem ? &A : NULL); return 0; }
            }
            if (left) a_lslvw(c, d, a, b); else if (ar) a_asrvw(c, d, a, b); else a_lsrvw(c, d, a, b);
            wr(f, &o[0], s, d, mem ? &A : NULL);
            return 0;
        }
        movr(f, 1, a); if (b != 2) a_uxtb(c, 2, b);
        helper(f, helper_slot(fn, s));
        wr(f, &o[0], s, 0, NULL);
        return 0;
    }
    if (!strcmp(m, "imul") && x->op_count >= 2 && s != 1) {
        const cs_x86_op *a = x->op_count == 2 ? &o[0] : &o[1], *b = x->op_count == 2 ? &o[1] : &o[2];
        int live = flags_after(f, in, FALL), wa = rs(f, a, s, 1, 1), wb = rs(f, b, s, 2, 1), d = dst(&o[0], 0);
        if (!live) a_mulw(c, d, wa, wb);   /* só os bits baixos importam */
        else { movr(f, 1, wa); movr(f, 2, wb); helper(f, helper_slot("imul", s)); d = 0; }
        wr(f, &o[0], s, d, NULL);
        return 0;
    }
    if (!strncmp(m, "set", 3)) {
        int cc = cc_of(m, "set"); if (cc < 0) { f->err = "setcc"; return 1; }
        if (f->nzk) a_csetw(c, 0, a64_cc(f->nzk, f->nzp, cc));
        else if (cond(f, cc)) a64(c, 0x52000000u);   /* eor w0, w0, #1 */
        wr(f, &o[0], 1, 0, NULL); return 0;
    }
    if (!strncmp(m, "cmov", 4)) {
        int cc = cc_of(m, "cmov"), ac = CC_NE; if (cc < 0) { f->err = "cmovcc"; return 1; }
        if (f->nzk) ac = a64_cc(f->nzk, f->nzp, cc);
        else { ac = cond(f, cc) ? CC_EQ : CC_NE; a_cmpwi(c, 0, 0); }
        int a = rs(f, &o[1], s, 1, 0), b = rs(f, &o[0], s, 2, 0), d = dst(&o[0], 1);
        a_cselw(c, d, a, b, ac);
        wr(f, &o[0], s, d, NULL); return 0;
    }
    if (is_ret(m)) {
        f->ed += 4 + (x->op_count ? (int32_t)(uint32_t)o[0].imm : 0);
        esp_sync(f); epilogue(f); return 1;
    }
    if (is_ftol2(f, in)) {
        if (f->x->keep_ra) { a_movw(c, 2, nxt); push_w(f, 2, 4); f->ed += 4; }
        ftol2(f); return 0;
    }
    if (!strcmp(m, "call")) {
        int im = o[0].type == X86_OP_IMM;
        if (!im) { int r = rs(f, &o[0], 4, 1, 1); movr(f, 1, r); }
        if (f->err) return 1;
        a_movw(c, 2, nxt); push_w(f, 2, 4); esp_sync(f);
        xl_add_call_fix(f->x, (uint32_t)c->n, im ? (uint32_t)o[0].imm : XL_T_DISP); a64(c, enc_bl(0));
        bc_clear(f);
        return 0;
    }
    if (!strcmp(m, "jmp")) {
        if (o[0].type == X86_OP_IMM) { jump_to(f, (uint32_t)o[0].imm); return 1; }
        rd(f, &o[0], 4, 1);
        esp_sync(f);
        const uint32_t *tb = NULL; int nt = table(f->x, in, &tb), p, ix = -1;
        if (o[0].type == X86_OP_MEM && o[0].mem.base == X86_REG_INVALID && o[0].mem.index != X86_REG_INVALID && o[0].mem.scale == 4) ix = reg32(o[0].mem.index, &p);
        int nat = nt > 4 && ix >= 0;
        for (int i = 0; i < nt && nat; i++) { uint32_t v = 0, a = (uint32_t)o[0].mem.disp + 4u * (uint32_t)i;
            if (a < f->x->img_lo || a + 4 > f->x->img_hi) nat = 0; else { memcpy(&v, f->x->mem + a, 4); if (v != tb[i]) nat = 0; } }
        if (nat) {      /* tabela de saltos nativa, pelo mesmo índice */
            uint32_t *q = malloc((size_t)nt * 4); memcpy(q, tb, (size_t)nt * 4);
            a_movw(c, 2, (uint32_t)nt); a_cmpw(c, HR[ix], 2);
            size_t j = c->n; a64(c, 0);
            a64(c, 0x10000000u | 4u << 5 | 17);                                     /* adr x17, tabela */
            a64(c, 0xB8A05800u | (uint32_t)HR[ix] << 16 | 17u << 5 | 16);           /* ldrsw x16, [x17, w, uxtw #2] */
            a64(c, 0x8B000000u | 16u << 16 | 17u << 5 | 16); a_br(c, 16);
            uint32_t base = (uint32_t)c->n;
            for (int i = 0; i < nt; i++) {
                uint32_t t = follow(f->x, q[i]);
                if (is_start(f, t)) { fix(f, FX_TAB, t); f->fx[f->nfx - 1].aux = base; a64(c, 0); }
                else a64(c, (uint32_t)nt * 4);                                      /* depois da tabela: caminho geral */
            }
            c->p[j] = enc_bcond((int32_t)(c->n - j), CC_HS);
            free(q);
        } else for (int i = 0; i < nt; i++) {
            uint32_t t = follow(f->x, tb[i]);
            int dup = 0; for (int j = 0; j < i; j++) if (tb[j] == tb[i]) dup = 1;
            if (dup || !is_start(f, t)) continue;
            a_movw(c, 2, tb[i]); a_cmpw(c, 1, 2); fix(f, FX_BLOCK, t); a64(c, enc_bcond(0, CC_EQ));
        }
        lr_back(f); xl_add_call_fix(f->x, (uint32_t)c->n, XL_T_DISP); a64(c, enc_b(0)); return 1;
    }
    if (m[0] == 'j') {
        int cc = cc_of(m, "j");
        if (cc < 0) { f->err = "jcc"; return 1; }
        esp_sync(f);
        if (f->nzk) branch_to(f, enc_bcond(0, a64_cc(f->nzk, f->nzp, cc)), (uint32_t)o[0].imm);
        else { int inv = cond(f, cc); branch_to(f, inv ? enc_cbz(0, 0) : enc_cbnz(0, 0), (uint32_t)o[0].imm); }
        return 0;
    }
    f->err = "instrução";
    return 1;
}

/* ---------- função ---------- */
static cs_insn *decode_at(F *f, uint32_t a) {
    Ent *e = ent(f, a, 1);
    if (!e) return NULL;
    if (e->in) return e->in;
    if (!in_code(f->x, a)) return NULL;
    const uint8_t *p = f->x->mem + a; size_t n = 15; uint64_t addr = a;
    cs_insn *in = cs_malloc(f->x->cs);
    if (!cs_disasm_iter(f->x->cs, &p, &n, &addr, in)) { cs_free(in, 1); return NULL; }
    e->in = in;
    return in;
}
static int is_jcc(const char *m) { return (m[0] == 'j' && strcmp(m, "jmp")) || !strcmp(m, "loop") || !strcmp(m, "loope") || !strcmp(m, "loopne"); }
static int cmp_u32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }

/* mexem no estado da pilha x87 de um jeito que o cache não acompanha */
static const char *const XKEEP[] = { "fincstp", "fdecstp", "ffree", "ffreep", "fninit", "fnsave", "frstor", "fldenv", "fnstenv", "fxam", "emms", NULL };

/* mesma descoberta do gen.py (FuncGen.discover) */
/* A função começa com "push ebp; mov ebp, esp" e nada mais escreve no ebp além
   do pop/leave do fim? Então [ebp + n] é memória da própria thread. */
static int ebp_frame(F *f) {
    const uint8_t *p = f->x->mem + f->faddr;
    if (!in_code(f->x, f->faddr + 4) || p[0] != 0x55 || !((p[1] == 0x8B && p[2] == 0xEC) || (p[1] == 0x89 && p[2] == 0xE5))) return 0;
    for (uint32_t h = 0; h <= f->mask; h++) {
        cs_insn *in = f->map[h].used ? f->map[h].in : NULL; if (!in) continue;
        cs_x86 *d = &in->detail->x86; const char *m = in->mnemonic; int q;
        if ((uint32_t)in->address == f->faddr + 1 || !strcmp(m, "leave") || !strcmp(m, "pop") || !strcmp(m, "cmp") || !strcmp(m, "test") || !strcmp(m, "push")) continue;
        if (!strcmp(m, "popal")) return 0;
        for (int i = 0; i < d->op_count && i < (strcmp(m, "xchg") && strcmp(m, "xadd") ? 1 : 2); i++)
            if (d->operands[i].type == X86_OP_REG && reg32(d->operands[i].reg, &q) == 5) return 0;
    }
    return 1;
}
static int func_pass(Xl *x, uint32_t fa, int leaf) {
    F f; memset(&f, 0, sizeof f); f.leaf = leaf;
    f.x = x; f.c = &x->code; f.faddr = fa;
    g_tso = x->tso; g_stk = -1; g_nfar = 0; bc_clear(&f);
    f.mask = (1u << 17) - 1; f.map = calloc(f.mask + 1, sizeof(Ent));
    uint32_t *work = malloc(65536 * sizeof(uint32_t)); int nw = 0;
    uint32_t *order = NULL; int norder = 0;
    size_t base = x->code.n; int cfb = x->ncfix;
    { Ent *fe = ent(&f, fa, 1); fe->start = fe->tgt = 1; } work[nw++] = fa;
    while (nw && !f.err) {
        uint32_t a = work[--nw];
        for (;;) {
            Ent *e = ent(&f, a, 1);
            if (!e) { f.err = "função grande demais"; break; }
            if (e->in) { e->tgt = 1; break; }   /* dois caminhos em sequência caem aqui (código desalinhado) */
            cs_insn *in = decode_at(&f, a);
            if (!in) break;
            if (f.n > 60000) { f.err = "função grande demais"; break; }
            const char *m = in->mnemonic;
            if (m[0] == 'f' && in_list(m, XKEEP)) f.xkeep = 1;
            uint32_t nxt = a + in->size;
            cs_x86 *d = &in->detail->x86;
            if (is_jcc(m) || !strcmp(m, "jmp") || !strcmp(m, "call")) {
                if (d->op_count && d->operands[0].type == X86_OP_IMM) {
                    uint32_t t = (uint32_t)d->operands[0].imm;
                    if (!strcmp(m, "call") || (x->is_func(x, t) && t != fa)) {
                        /* externa; mas, se esse código também estiver aqui dentro, jump_to vai direto a ele: é alvo de salto */
                        if (m[0] != 'c') { Ent *te = ent(&f, t, 1); if (te) te->tgt = 1; }
                    }
                    else { Ent *te = ent(&f, t, 1); if (te) te->tgt = 1; if (te && !te->start) { te->start = 1; if (nw < 65536) work[nw++] = t; } }
                } else if (!strcmp(m, "jmp")) {
                    const uint32_t *tb; int nt = table(x, in, &tb);
                    for (int i = 0; i < nt; i++) {
                        uint32_t t = follow(x, tb[i]);
                        if (x->is_func(x, t)) { Ent *fe = ent(&f, t, 1); if (fe) fe->tgt = 1; continue; }
                        Ent *te = ent(&f, t, 1); if (te) te->tgt = 1; if (te && !te->start) { te->start = 1; if (nw < 65536) work[nw++] = t; }
                    }
                }
            }
            if (!strcmp(m, "jmp") || !strcmp(m, "ret") || !strcmp(m, "int3") || !strcmp(m, "hlt") ||
                !strcmp(m, "repz ret") || !strcmp(m, "rep ret") || !strcmp(m, "bnd ret")) break;
            if (is_jcc(m)) { Ent *ne = ent(&f, nxt, 1); if (ne) ne->start = 1; }
            a = nxt;
        }
    }
    if (f.err) goto out;
    if (g_tso) f.ebpf = ebp_frame(&f);
    order = malloc((f.n + 1) * sizeof(uint32_t));
    for (uint32_t h = 0; h <= f.mask; h++) if (f.map[h].used && f.map[h].start) order[norder++] = f.map[h].addr;
    qsort(order, norder, sizeof(uint32_t), cmp_u32);
    if (!norder) { f.err = "vazia"; goto out; }
    /* entrada de fora: x17 = corpo, "enter" (xl_link.c) carrega os registradores e o chama */
    a64(f.c, 0x10000000u | 2u << 5 | 17); xl_add_call_fix(x, (uint32_t)x->code.n, XL_T_ENTER); a64(f.c, enc_b(0));
    if (!leaf) a64(f.c, 0xF81F0FFEu);                                                  /* str x30, [sp, #-16]! (entrada de dentro) */
    if (order[0] != fa) jump_to(&f, fa);
    for (int i = 0; i < norder && !f.err; i++) {
        uint32_t a = order[i];
        Ent *e = ent(&f, a, 0);
        if (e->tgt) { xv_flush(&f, 0); esp_sync(&f); bc_clear(&f); f.nzk = 0; f.cf_at = 0; f.skip[0] = f.skip[1] = 0; }   /* outro caminho chega aqui */
        e->lab = (uint32_t)x->code.n + 1;
        int ended = 0;
        for (;;) {
            Ent *ie = ent(&f, a, 0);
            if (!ie || !ie->in) { xv_flush(&f, 0); sync_out(&f); mov_x0(&f); a_movw(f.c, 1, a); call_slot(&f, XL_GOT_UNIMPL); ended = 1; break; }
            cs_insn *in = ie->in;
            {   /* desvio, chamada ou retorno: a pilha x87 volta ao struct antes */
                const char *mm = in->mnemonic;
                if (mm[0] == 'j' || (!strncmp(mm, "call", 4) && !is_ftol2(&f, in)) || strstr(mm, "ret") || !strncmp(mm, "loop", 4)) xv_flush(&f, is_jcc(mm) && mm[0] == 'j');
            }
            size_t c0 = x->code.n; int fx0 = f.nfx, cf0 = x->ncfix;
            F sv = f; int far0 = g_nfar;
            f.mn = in->mnemonic; f.nxt = a + in->size;
            int end = insn(&f, in);
            if (f.err) {
                {   /* desfaz o que a instrução tinha feito */
                    const char *er = f.err; Fix *fx = f.fx; int cap = f.capfx; uint32_t nn = f.n;
                    f = sv; f.err = er; f.fx = fx; f.capfx = cap; f.n = nn; x->ncfix = cf0; g_nfar = far0;
                }
                /* como o gen.py: instrução sem tradução vira aviso de não implementado */
                x->code.n = c0; f.nfx = fx0; x->n_unimpl++; x->last_unimpl = f.err; x->err_addr = a;
                if (getenv("XL_LIST_UNIMPL")) fprintf(stderr, "[xl] aviso %08x %s %s: %s\n", a, in->mnemonic, in->op_str, f.err);
                f.err = NULL; xv_flush(&f, 0);
                sync_out(&f); mov_x0(&f); a_movw(f.c, 1, a); call_slot(&f, XL_GOT_UNIMPL);
                ended = 1; break;
            }
            a += in->size;
            if (end) { ended = 1; break; }
            if (is_start(&f, a)) break;
        }
        if (!f.err && !ended && !(i + 1 < norder && order[i + 1] == a)) { jump_to(&f, a); ended = 1; }
        if (ended) { f.xon = 0; f.ed = 0; f.nzk = 0; f.cf_at = 0; f.skip[0] = f.skip[1] = 0; bc_clear(&f); }   /* nada passa daqui para o bloco seguinte */
    }
    if (f.err) { x->code.n = base; x->ncfix = cfb; goto out; }
    far_emit(f.c);
    for (int i = 0; i < f.nfx; i++) {
        Fix *z = &f.fx[i];
        Ent *te = ent(&f, z->target, 0); uint32_t L = te ? te->lab : 0;
        if (!L) { f.err = "rótulo"; x->code.n = base; x->ncfix = cfb; goto out; }
        if (z->kind == FX_TAB) { x->code.p[z->at] = (uint32_t)((int32_t)(L - 1) - (int32_t)z->aux) * 4u; continue; }
        int32_t d = (int32_t)(L - 1) - (int32_t)z->at;
        uint32_t ins = x->code.p[z->at];
        if ((ins & 0xFC000000u) == 0x14000000u) x->code.p[z->at] = enc_b(d);
        else x->code.p[z->at] = (ins & 0xFF00001Fu) | ((uint32_t)d & 0x7FFFF) << 5;
    }
    xl_add_func(x, fa, (uint32_t)base);
out:
    if (f.err) x->err = f.err;
    for (uint32_t h = 0; h <= f.mask; h++) if (f.map[h].in) cs_free(f.map[h].in, 1);
    free(f.map); free(work); free(order); free(f.fx);
    return f.err ? -1 : 0;
}
/* Duas passadas quando a primeira mostra que a função não chama ninguém (nem
   helper): a segunda sai sem guardar o endereço de retorno. */
int xl_func(Xl *x, uint32_t fa, uint32_t maxlen) {
    (void)maxlen;
    uint32_t n0 = (uint32_t)x->code.n; int cf0 = x->ncfix, nf0 = x->nfuncs; unsigned un0 = x->n_unimpl;
    if (func_pass(x, fa, 0)) return -1;
    for (uint32_t i = n0 + 2; i < x->code.n; i++) {
        uint32_t w = x->code.p[i];
        if ((w & 0xFC000000u) == 0x94000000u || (w & 0xFFFFFC1Fu) == 0xD63F0000u) return 0;
    }
    x->code.n = n0; x->ncfix = cf0; x->nfuncs = nf0; x->n_unimpl = un0;
    return func_pass(x, fa, 1);
}
