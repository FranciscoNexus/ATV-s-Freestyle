/* Fase 3: tradutor x86-32 -> A64, feito para rodar no próprio aparelho.
   Primeira versão: mesma semântica do recomp/gen.py, com o estado da CPU no
   struct CPU (x19) e a memória do jogo em x20. Instruções com flags vivas
   chamam as mesmas funções de runtime/x86ops.h (helpers.c), então o
   resultado é idêntico ao do código em C. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <capstone/capstone.h>
#include "a64.h"
#include "xl.h"
#include "../../runtime/cpu.h"

/* registradores do host */
enum { RC = 19, RM = 20, RA = 21, RG = 22 };   /* CPU*, M, endereço preservado, tabela */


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
        a64(c, 0x35000000u | 4u << 5 | 17);                                  /* cbnz w17, desalinhado */
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);
        a64(c, acq | 17u << 5 | (uint32_t)t);
        a64(c, enc_b(3));
        a_ldr_g(c, size, t, base, m);
        a64(c, 0xD50339BFu);                                                 /* dmb ishld */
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
        a64(c, 0x35000000u | 4u << 5 | 17);
        a64(c, 0x8B204000u | (uint32_t)m << 16 | (uint32_t)base << 5 | 17);
        a64(c, rel | 17u << 5 | (uint32_t)t);
        a64(c, enc_b(3));
        a64(c, 0xD5033BBFu);                                                 /* dmb ish */
        a_str_g(c, size, t, base, m);
    }
}
#define a_ldr_g ldr_g_
#define a_str_g str_g_

#define OFF(f) ((uint32_t)offsetof(CPU, f))
static const uint32_t REGOFF[8] = { 0, 4, 8, 12, 16, 20, 24, 28 }; /* eax ecx edx ebx esp ebp esi edi */

typedef struct { uint32_t at; int kind; uint32_t target; } Fix;
enum { FX_BLOCK, FX_GOT };

typedef struct { uint32_t addr; uint8_t start, used; uint32_t lab; cs_insn *in; } Ent;
typedef struct {
    Xl *x;
    Code *c;
    uint32_t faddr;
    Ent *map; uint32_t mask, n;   /* instruções por endereço (hash aberto) */
    Fix *fx; int nfx, capfx;
    const char *err;
    uint32_t got_adrp;
    uint32_t fuse_at; int fuse_kind;
    const char *mn;                    /* instrução atual (estatística XL_STATS) */
    /* pilha x87 em registradores (d16..d23) dentro de um bloco: posição
       relativa ao topo do começo do trecho (w14 = esse topo); xd = topo atual */
    int xon, xd; int xpos[8]; uint8_t xval[8], xdirty[8];
    int8_t hr[8];                      /* registrador do host que guarda cada registrador x86 (-1 = no struct) */   /* flags só nos NZCV do A64, para o jcc em fuse_at (1 = sub, 2 = and) */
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
    f->fx[f->nfx++] = (Fix){ (uint32_t)f->c->n, kind, target };
}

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
static void got_load(F *f, int rd, int slot) { a_ldrx_i(f->c, rd, RG, (uint32_t)slot * 8); }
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
static void xv_flush(F *f);
static void call_slot(F *f, int slot) { xv_flush(f); stat_call(f); got_load(f, 16, slot); a_blr(f->c, 16); }
static void sync_out(F *f);
static void sync_in(F *f);
/* chamada que pode ler/escrever os registradores x86 no struct */
static void call_sync(F *f, int slot) { sync_out(f); call_slot(f, slot); sync_in(f); }

/* ---------- operandos ---------- */
static void ldreg(F *f, int w, int r) { if (r == 4) g_stk = w; else if (w == g_stk) g_stk = -1;
    if (f->hr[r] >= 0) a_movrw(f->c, w, f->hr[r]); else a_ldrw_i(f->c, w, RC, REGOFF[r]); }
static void streg(F *f, int w, int r) { if (f->hr[r] >= 0) a_movrw(f->c, f->hr[r], w); else a_strw_i(f->c, w, RC, REGOFF[r]); }
/* registradores x86 guardados em x23..x28 dentro da função: o struct CPU só
   vale nas bordas (chamadas, retorno, helpers que leem os registradores) */
static void sync_out(F *f) { for (int r = 0; r < 8; r++) if (f->hr[r] >= 0) a_strw_i(f->c, f->hr[r], RC, REGOFF[r]); }
static void sync_in(F *f) { for (int r = 0; r < 8; r++) if (f->hr[r] >= 0) a_ldrw_i(f->c, f->hr[r], RC, REGOFF[r]); }

/* endereço efetivo em w(dst) */
static int ea(F *f, const cs_x86_op *op, int dst) {
    const x86_op_mem *m = &op->mem;
    int p, have = 0;
    if (m->segment == X86_REG_GS) { f->err = "gs"; return 0; }
    if (m->base != X86_REG_INVALID) {
        int r = reg32(m->base, &p); if (r < 0 || p) { f->err = "base"; return 0; }
        ldreg(f, dst, r); have = 1;
    }
    if (m->index != X86_REG_INVALID) {
        int r = reg32(m->index, &p); if (r < 0 || p) { f->err = "index"; return 0; }
        int sh = m->scale == 1 ? 0 : m->scale == 2 ? 1 : m->scale == 4 ? 2 : 3;
        ldreg(f, 10, r);
        if (have) a_addw_lsl(f->c, dst, dst, 10, sh); else a_addw_lsl(f->c, dst, XZR, 10, sh);
        have = 1;
    }
    uint32_t d = (uint32_t)m->disp;
    if (!have) a_movw(f->c, dst, d);
    else if (d && d < 4096) a_addwi(f->c, dst, dst, d);
    else if (d && (0u - d) < 4096) a_subwi(f->c, dst, dst, 0u - d);
    else if (d) { a_movw(f->c, 11, d); a_addw(f->c, dst, dst, 11); }
    if (m->segment == X86_REG_FS) { a_ldrw_i(f->c, 11, RC, OFF(fs_base)); a_addw(f->c, dst, dst, 11); }
    g_stk = (m->base == X86_REG_ESP && m->segment != X86_REG_FS) ? dst : -1;
    return 1;
}

/* lê operando (tamanho s) em w(dst); para memória usa w(adr) como endereço */
static void rd(F *f, const cs_x86_op *op, int s, int dst, int adr) {
    int p;
    if (op->type == X86_OP_IMM) { a_movw(f->c, dst, (uint32_t)op->imm & (s == 4 ? 0xFFFFFFFFu : (1u << (8 * s)) - 1)); return; }
    if (op->type == X86_OP_REG) {
        int r = reg32(op->reg, &p);
        if (r < 0) {
            uint32_t sv; switch (op->reg) {   /* gen.py SEGREGS */
            case X86_REG_CS: sv = 0x1B; break; case X86_REG_SS: case X86_REG_DS: case X86_REG_ES: sv = 0x23; break;
            case X86_REG_FS: sv = 0x3B; break; case X86_REG_GS: sv = 0; break; default: f->err = "reg"; return; }
            a_movw(f->c, dst, sv); return;
        }
        ldreg(f, dst, r);
        if (p == 16) a_uxth(f->c, dst, dst);
        else if (p == 8) a_uxtb(f->c, dst, dst);
        else if (p == 9) a_ubfmw(f->c, dst, dst, 8, 15);
        return;
    }
    if (op->type == X86_OP_MEM) {
        if (s != 1 && s != 2 && s != 4) { f->err = "mem size"; return; }
        if (!ea(f, op, adr)) return;
        a_ldr_g(f->c, s, dst, RM, adr);
        return;
    }
    f->err = "op";
}
/* escreve w(val) no operando; memória: endereço já em w(adr) se have_adr */
static void wr(F *f, const cs_x86_op *op, int s, int val, int adr, int have_adr) {
    int p;
    if (op->type == X86_OP_REG) {
        int r = reg32(op->reg, &p);
        if (r < 0) { f->err = "reg"; return; }
        if (!p) { streg(f, val, r); return; }
        ldreg(f, 12, r);
        if (p == 16) a_bfiw(f->c, 12, val, 0, 16);
        else if (p == 8) a_bfiw(f->c, 12, val, 0, 8);
        else a_bfiw(f->c, 12, val, 8, 8);
        streg(f, 12, r);
        return;
    }
    if (op->type == X86_OP_MEM) {
        if (s != 1 && s != 2 && s != 4) { f->err = "mem size"; return; }
        if (!have_adr && !ea(f, op, adr)) return;
        a_str_g(f->c, s, val, RM, adr);
        return;
    }
    f->err = "wr";
}

/* ---------- condições (resultado 0/1 em w0) ---------- */
static void mov_x0(F *f) { a_movrx(f->c, 0, RC); }
static void flag(F *f, int w, uint32_t off) { a_ldrw_i(f->c, w, RC, off); }
/* cc no formato do x86 (0 = o, 1 = no, 2 = b, 3 = ae, ... 15 = g) */
static void cond(F *f, int cc) {
    Code *c = f->c;
    switch (cc >> 1) {
    case 0: flag(f, 0, OFF(of)); break;
    case 1: flag(f, 0, OFF(cf)); break;
    case 2: flag(f, 0, OFF(zf)); break;
    case 3: flag(f, 0, OFF(cf)); flag(f, 1, OFF(zf)); a_orrw(c, 0, 0, 1); break;
    case 4: flag(f, 0, OFF(sf)); break;
    case 5:   /* PF = paridade par do byte baixo de pfres, sem chamar helper */
        flag(f, 0, OFF(pfres)); a_uxtb(c, 0, 0);
        a_lsrwi(c, 1, 0, 4); a_eorw(c, 0, 0, 1);
        a_lsrwi(c, 1, 0, 2); a_eorw(c, 0, 0, 1);
        a_lsrwi(c, 1, 0, 1); a_eorw(c, 0, 0, 1);
        a64(c, 0x12000000u);   /* and w0, w0, #1 */
        a64(c, 0x52000000u);   /* eor w0, w0, #1 */
        break;
    case 6: flag(f, 0, OFF(sf)); flag(f, 1, OFF(of)); a_eorw(c, 0, 0, 1); break;
    case 7: flag(f, 0, OFF(sf)); flag(f, 1, OFF(of)); a_eorw(c, 0, 0, 1); flag(f, 1, OFF(zf)); a_orrw(c, 0, 0, 1); break;
    }
    if (cc & 1) a64(c, 0x52000000u);   /* eor w0, w0, #1 */
}
static int cc_reads_cf(int cc) { return (cc >> 1) == 1 || (cc >> 1) == 3; }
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
static void jump_to(F *f, uint32_t t) {
    xv_flush(f);
    if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(f->c, enc_b(0)); return; }
    /* fora da função: chamada de cauda */
    sync_out(f); mov_x0(f); a_movw(f->c, 1, t); xl_add_call_fix(f->x, (uint32_t)f->c->n, t); a64(f->c, enc_bl(0));
    a64(f->c, enc_b(0)); fix(f, FX_BLOCK, 0xFFFFFFFFu); f->fx[f->nfx - 1].at = (uint32_t)f->c->n - 1;
}
/* sai da função; quem chama já gravou os registradores no struct (sync_out) */
static void epilogue(F *f) {
    Code *c = f->c;
    int use[3] = { 0, 0, 0 };
    for (int r = 0; r < 8; r++) if (f->hr[r] >= 0) use[(f->hr[r] - 23) / 2] = 1;
    for (int p = 2; p >= 0; p--) if (use[p]) a_ldp(c, 23 + 2 * p, 24 + 2 * p, SP, 48 + 16 * p);
    a_ldp(c, 21, 22, SP, 32);
    a_ldp(c, 19, 20, SP, 16);
    a_ldp_post(c, 29, 30, SP, 96);
    a_ret(c);
}
static void prologue(F *f) {
    Code *c = f->c;
    a_stp_pre(c, 29, 30, SP, -96);
    a_stp(c, 19, 20, SP, 16);
    a_stp(c, 21, 22, SP, 32);
    {
        int use[3] = { 0, 0, 0 };
        for (int r = 0; r < 8; r++) if (f->hr[r] >= 0) use[(f->hr[r] - 23) / 2] = 1;
        for (int p = 0; p < 3; p++) if (use[p]) a_stp(c, 23 + 2 * p, 24 + 2 * p, SP, 48 + 16 * p);
    }
    a_movrx(c, RC, 0);
    f->got_adrp = (uint32_t)c->n;
    fix(f, FX_GOT, 0); a64(c, enc_adrp(RG, 0));
    fix(f, FX_GOT, 1); a_addxi(c, RG, RG, 0);
    got_load(f, RM, XL_GOT_M);
    sync_in(f);
}

static void misc(F *f, int idx) { mov_x0(f); call_sync(f, XL_GOT_MISC + idx); }
/* chama helper h(c, w1, w2) -> w0 */
static void helper(F *f, int slot) { mov_x0(f); call_slot(f, slot); }

static int helper_slot(const char *fn, int s) {
    static const char *N[] = { "add", "sub", "adc", "sbb", "and", "or", "xor", "inc", "dec", "neg",
                               "shl", "shr", "sar", "rol", "ror", "imul" };
    for (int i = 0; i < 16; i++) if (!strcmp(fn, N[i]))
        return XL_GOT_HELPERS + i * 3 + (s == 1 ? 0 : s == 2 ? 1 : 2);
    return -1;
}

/* ---------- vivacidade dos flags (gen.py: flags_dead/_flags_live) ---------- */
static int cond_reads(const char *sfx) {
    if (!strcmp(sfx, "b") || !strcmp(sfx, "ae") || !strcmp(sfx, "c") || !strcmp(sfx, "nc") || !strcmp(sfx, "nae") || !strcmp(sfx, "nb")) return 1;
    if (!strcmp(sfx, "be") || !strcmp(sfx, "a") || !strcmp(sfx, "na") || !strcmp(sfx, "nbe")) return 3;
    return 2;
}
static int in_list(const char *m, const char *const *l) { for (; *l; l++) if (!strcmp(m, *l)) return 1; return 0; }
static const char *const FLAG_KILL[] = { "add", "sub", "and", "or", "xor", "cmp", "test", "neg", "imul", "mul", NULL };
static const char *const FLAG_NEUTRAL[] = { "mov", "movzx", "movsx", "lea", "push", "pop", "nop", "not", "xchg", "bswap",
    "cdq", "cwde", "cbw", "cwd", "cld", "std", "leave", NULL };
typedef struct { uint32_t a[128]; uint8_t need[128]; int n; int budget; } Seen;
static int flags_live(F *f, uint32_t a, int need, Seen *sn) {
    for (;;) {
        for (int i = 0; i < sn->n; i++) if (sn->a[i] == a && sn->need[i] == need) return 0;
        if (sn->n < 128) { sn->a[sn->n] = a; sn->need[sn->n] = (uint8_t)need; sn->n++; }
        if (--sn->budget < 0) return 1;
        Ent *e = ent(f, a, 0);
        if (!e || !e->in) return 1;
        cs_insn *n = e->in; cs_x86 *d = &n->detail->x86; const cs_x86_op *ops = d->operands;
        const char *m = n->mnemonic;
        if (!strcmp(m, "call") || !strcmp(m, "ret") || !strcmp(m, "repz ret") || !strcmp(m, "rep ret") || !strcmp(m, "bnd ret")) return 0;
        if (!strcmp(m, "hlt") || !strcmp(m, "int3") || !strcmp(m, "ud2")) return 0;
        if (m[0] == 'j' && strcmp(m, "jmp")) {
            int r = (!strcmp(m, "jecxz") || !strcmp(m, "jcxz")) ? 0 : cond_reads(m + 1);
            if (r & need) return 1;
            if (!d->op_count || ops[0].type != X86_OP_IMM) return 1;
            uint32_t t = (uint32_t)ops[0].imm;
            if (!(f->x->is_func(f->x, t) && t != f->faddr) && flags_live(f, t, need, sn)) return 1;
            a += n->size; continue;
        }
        if (!strcmp(m, "loop") || !strcmp(m, "loope") || !strcmp(m, "loopne")) {
            int r = !strcmp(m, "loop") ? 0 : 2;
            if (r & need) return 1;
            if (!d->op_count || ops[0].type != X86_OP_IMM) return 1;
            if (flags_live(f, (uint32_t)ops[0].imm, need, sn)) return 1;
            a += n->size; continue;
        }
        if (!strcmp(m, "jmp")) {
            if (!d->op_count || ops[0].type != X86_OP_IMM) return 1;
            uint32_t t = (uint32_t)ops[0].imm;
            if (f->x->is_func(f->x, t) && t != f->faddr) return 0;
            a = t; continue;
        }
        if (!strncmp(m, "set", 3) || !strncmp(m, "cmov", 4)) {
            if (cond_reads(m + (m[0] == 's' ? 3 : 4)) & need) return 1;
            a += n->size; continue;
        }
        if (!strcmp(m, "adc") || !strcmp(m, "sbb") || !strcmp(m, "rcl") || !strcmp(m, "rcr") || !strcmp(m, "cmc")) {
            if (need & 1) return 1;
            if (!strcmp(m, "adc") || !strcmp(m, "sbb")) return 0;
            a += n->size; continue;
        }
        if (!strcmp(m, "pushfd") || !strcmp(m, "pushf") || !strcmp(m, "lahf") || !strcmp(m, "into") || !strcmp(m, "salc")) return 1;
        if (in_list(m, FLAG_KILL)) return 0;
        if ((!strcmp(m, "shl") || !strcmp(m, "sal") || !strcmp(m, "shr") || !strcmp(m, "sar")) && d->op_count > 1 && ops[1].type == X86_OP_IMM) {
            if (ops[1].imm & 0x1F) return 0;
            a += n->size; continue;
        }
        if (!strcmp(m, "inc") || !strcmp(m, "dec")) { need &= ~2; if (!need) return 0; a += n->size; continue; }
        if (!strcmp(m, "bt") || !strcmp(m, "bts") || !strcmp(m, "btr") || !strcmp(m, "btc") || !strcmp(m, "rol") || !strcmp(m, "ror")) {
            if (!strncmp(m, "bt", 2) || (d->op_count > 1 && ops[1].type == X86_OP_IMM && (ops[1].imm & 0x1F))) need &= ~1;
            if (!need) return 0;
            a += n->size; continue;
        }
        if (in_list(m, FLAG_NEUTRAL) || (m[0] == 'f' && strcmp(m, "fcomi") && strcmp(m, "fcomip") && strcmp(m, "fucomi") && strcmp(m, "fucomip"))) {
            a += n->size; continue;
        }
        const char *last = strrchr(m, ' '); last = last ? last + 1 : m;
        if (!strncmp(last, "stos", 4) || !strncmp(last, "movs", 4) || !strncmp(last, "lods", 4)) { a += n->size; continue; }
        return 1;
    }
}
static int flags_dead(F *f, cs_insn *in, int need) {
    if (f->x->no_flagopt) return 0;
    Seen sn; sn.n = 0; sn.budget = 96;
    return !flags_live(f, (uint32_t)in->address + in->size, need, &sn);
}

/* add/sub/and/or/xor com flags vivos, sem chamar helper: w1 op w2 -> w0 e
   cf/zf/sf/of/pfres iguais aos do x86ops.h (operandos já com s bytes) */
static void inline_flags(F *f, const char *fn, int s) {
    Code *c = f->c;
    int k = 32 - 8 * s, logic = !(fn[0] == 'a' && fn[1] == 'd') && !(fn[0] == 's');
    if (!logic) {
        int add = fn[0] == 'a';
        if (s < 4) {
            a_lslwi(c, 3, 1, k); a_lslwi(c, 4, 2, k);
            if (add) a_addsw(c, 5, 3, 4); else a_subsw(c, 5, 3, 4);
            a_lsrwi(c, 0, 5, k);
        } else if (add) a_addsw(c, 0, 1, 2); else a_subsw(c, 0, 1, 2);
        a_csetw(c, 3, add ? CC_HS : CC_LO); a_strw_i(c, 3, RC, OFF(cf));
        a_csetw(c, 3, CC_VS); a_strw_i(c, 3, RC, OFF(of));
    } else {
        if (fn[0] == 'a') a_andw(c, 0, 1, 2); else if (fn[0] == 'o') a_orrw(c, 0, 1, 2); else a_eorw(c, 0, 1, 2);
        if (s < 4) { a_lslwi(c, 3, 0, k); a_andsw(c, XZR, 3, 3); } else a_andsw(c, XZR, 0, 0);
        a_strw_i(c, XZR, RC, OFF(cf)); a_strw_i(c, XZR, RC, OFF(of));
    }
    a_csetw(c, 3, CC_EQ); a_strw_i(c, 3, RC, OFF(zf));
    a_csetw(c, 3, CC_MI); a_strw_i(c, 3, RC, OFF(sf));
    a_uxtb(c, 3, 0); a_strw_i(c, 3, RC, OFF(pfres));
}

/* cmp/test/sub/and/inc/dec seguidos de jcc: o jcc usa os flags do A64 direto,
   sem gravar nada, se ninguém mais lê os flags depois do salto (nos dois caminhos) */
static int a64_cc(int kind, int cc) {
    static const int SUB[16] = { CC_VS, CC_VC, CC_LO, CC_HS, CC_EQ, CC_NE, CC_LS, CC_HI, CC_MI, CC_PL, -1, -1, CC_LT, CC_GE, CC_LE, CC_GT };
    static const int AND[16] = { -1, -1, -1, -1, CC_EQ, CC_NE, CC_EQ, CC_NE, CC_MI, CC_PL, -1, -1, CC_LT, CC_GE, CC_LE, CC_GT };
    return kind == 1 ? SUB[cc] : AND[cc];
}
static int fuse_ok(F *f, cs_insn *in, int kind, int no_cf) {
    if (f->x->no_flagopt) return 0;
    uint32_t na = (uint32_t)in->address + in->size;
    if (is_start(f, na)) return 0;              /* outro caminho chega no jcc */
    Ent *e = ent(f, na, 0);
    if (!e || !e->in) return 0;
    cs_insn *j = e->in; const char *m = j->mnemonic;
    if (m[0] != 'j' || !strcmp(m, "jmp") || !strcmp(m, "jecxz") || !strcmp(m, "jcxz")) return 0;
    int cc = cc_of(m, "j");
    if (cc < 0 || a64_cc(kind, cc) < 0) return 0;
    if (no_cf && (cc_reads_cf(cc))) return 0;    /* inc/dec não mexem no CF */
    cs_x86 *d = &j->detail->x86;
    if (!d->op_count || d->operands[0].type != X86_OP_IMM) return 0;
    uint32_t t = (uint32_t)d->operands[0].imm;
    if (f->x->is_func(f->x, t) && t != f->faddr) return 0;   /* salto de cauda: sem análise */
    Seen sn; sn.n = 0; sn.budget = 96;
    if (flags_live(f, na + j->size, 3, &sn)) return 0;
    sn.n = 0; sn.budget = 96;
    if (flags_live(f, t, 3, &sn)) return 0;
    f->fuse_at = na; f->fuse_kind = kind;
    return 1;
}


/* ---------- pilha x87 em registradores ----------
   Num trecho de instruções x87 dentro de um bloco, os valores de ST(i) ficam
   em d16..d23 (registrador = posição & 7) e o topo só é gravado no fim.
   Tudo volta ao struct CPU (st[], top) antes de qualquer chamada, desvio
   ou fim de bloco, então o resto do código vê o mesmo estado de antes.
   Valores tirados da pilha (pop) também são gravados, como no x86ops.h. */
#define XT 14
static void a_fmov_dd(Code *c, int d, int n) { if (d != n) a64(c, 0x1E604000u | (uint32_t)n << 5 | (uint32_t)d); }
static void xv_addr(F *f, int pos) {   /* x17 = &st[(topo0 + pos) & 7] - OFF(st) */
    Code *c = f->c;
    if (pos == 0) { a_and7w(c, 17, XT); }
    else { if (pos > 0) a_addwi(c, 17, XT, (uint32_t)pos); else a_subwi(c, 17, XT, (uint32_t)-pos); a_and7w(c, 17, 17); }
    a_add_uxtw3(c, 17, RC, 17);
}
static void xv_wb(F *f, int k) {
    if (f->xval[k] && f->xdirty[k]) { xv_addr(f, f->xpos[k]); a_strd_i(f->c, 16 + k, 17, OFF(st)); f->xdirty[k] = 0; }
}
static void xv_flush(F *f) {
    if (!f->xon) return;
    for (int k = 0; k < 8; k++) xv_wb(f, k);
    if (f->xd) {
        Code *c = f->c;
        if (f->xd > 0) a_addwi(c, 17, XT, (uint32_t)f->xd); else a_subwi(c, 17, XT, (uint32_t)-f->xd);
        a_and7w(c, 17, 17); a_strw_i(c, 17, RC, OFF(top));
    }
    f->xon = 0;
}
static void xv_begin(F *f) {
    if (f->xon) return;
    a_ldrw_i(f->c, XT, RC, OFF(top));
    f->xon = 1; f->xd = 0;
    memset(f->xval, 0, sizeof f->xval); memset(f->xdirty, 0, sizeof f->xdirty);
}
static int xv_claim(F *f, int pos) {
    int k = pos & 7;
    if (f->xval[k] && f->xpos[k] != pos) { xv_wb(f, k); f->xval[k] = 0; }
    return k;
}
static int XR(F *f, int i) {           /* registrador com ST(i) */
    int pos = f->xd + i, k = xv_claim(f, pos);
    if (!f->xval[k]) { xv_addr(f, pos); a_ldrd_i(f->c, 16 + k, 17, OFF(st)); f->xval[k] = 1; f->xdirty[k] = 0; f->xpos[k] = pos; }
    return 16 + k;
}
static int XW(F *f, int i) {           /* registrador onde escrever ST(i) */
    int pos = f->xd + i, k = xv_claim(f, pos);
    f->xval[k] = 1; f->xdirty[k] = 1; f->xpos[k] = pos;
    return 16 + k;
}
static void XPUSH(F *f) { f->xd--; }
static void XPOP(F *f) { f->xd++; }

/* x87 mais comum direto em A64 (mesma conta em double do x86ops.h); o
   endereço das formas com memória já está em w1. Devolve 0 se não cobre. */
static void st_addr(F *f, int i) {     /* x10 = &st[(top+i)&7] - OFF(st); w9 = top */
    Code *c = f->c;
    a_ldrw_i(c, 9, RC, OFF(top));
    if (i) { a_addwi(c, 11, 9, (uint32_t)i); a_and7w(c, 11, 11); a_add_uxtw3(c, 10, RC, 11); }
    else a_add_uxtw3(c, 10, RC, 9);
}
static void fpush_d0(F *f) {
    Code *c = f->c;
    a_ldrw_i(c, 9, RC, OFF(top)); a_subwi(c, 9, 9, 1); a_and7w(c, 9, 9); a_strw_i(c, 9, RC, OFF(top));
    a_add_uxtw3(c, 10, RC, 9); a_strd_i(c, 0, 10, OFF(st));
}
static void fpop(F *f) {   /* depois de st_addr: w9 = top */
    Code *c = f->c;
    a_addwi(c, 9, 9, 1); a_and7w(c, 9, 9); a_strw_i(c, 9, RC, OFF(top));
}
/* x10 = &st0 - OFF(st), x12 = &st(i) - OFF(st), w9 = top */
static void st_pair(F *f, int i) {
    Code *c = f->c;
    a_ldrw_i(c, 9, RC, OFF(top)); a_add_uxtw3(c, 10, RC, 9);
    if (i) { a_addwi(c, 11, 9, (uint32_t)i); a_and7w(c, 11, 11); a_add_uxtw3(c, 12, RC, 11); }
    else a_movrx(c, 12, 10);
}
/* fsw_cc como o FCOM do runtime: > 0, < C0, = C3, sem ordem C0|C2|C3 (compara d0 com d1) */
static void fcom_d01(F *f) {
    Code *c = f->c;
    a_fcmp_d(c, 0, 1);
    a_movw(c, 11, 0);
    a_movw(c, 13, 0x100); a_cselw(c, 11, 13, 11, 4);      /* mi: menor */
    a_movw(c, 13, 0x4000); a_cselw(c, 11, 13, 11, 0);     /* eq */
    a_movw(c, 13, 0x4500); a_cselw(c, 11, 13, 11, 6);     /* vs: sem ordem */
    a_strhw_i(c, 11, RC, OFF(fsw_cc));
}
static void fcom_dd(F *f, int a, int b) {   /* como fcom_d01, comparando d(a) com d(b) */
    Code *c = f->c;
    a_fcmp_d(c, a, b);
    a_movw(c, 11, 0);
    a_movw(c, 13, 0x100); a_cselw(c, 11, 13, 11, 4);
    a_movw(c, 13, 0x4000); a_cselw(c, 11, 13, 11, 0);
    a_movw(c, 13, 0x4500); a_cselw(c, 11, 13, 11, 6);
    a_strhw_i(c, 11, RC, OFF(fsw_cc));
}
static int x87_inline(F *f, int op0, int modrm, int slot) {
    Code *c = f->c;
    if (slot < 8) {
        int r = slot;
        if (op0 == 0xD9 && r == 5) {                                /* fldcw */
            a_ldr_g(c, 2, 11, RM, 1); a_strhw_i(c, 11, RC, OFF(fcw)); return 1;
        }
        if (op0 == 0xD9 && r == 7) {                                /* fnstcw */
            a_ldrhw_i(c, 11, RC, OFF(fcw)); a_str_g(c, 2, 11, RM, 1); return 1;
        }
        int d64 = op0 == 0xDD || op0 == 0xDC;
        static const uint32_t OPS[8] = { F_ADD, F_MUL, 0, 0, F_SUB, F_SUB, F_DIV, F_DIV };
        int ok = ((op0 == 0xD8 || op0 == 0xDC) && (r == 2 || r == 3 || OPS[r])) ||
                 (op0 == 0xDB && (r == 0 || r == 2 || r == 3)) || (op0 == 0xDF && r == 0) ||
                 ((op0 == 0xD9 || op0 == 0xDD) && (r == 0 || r == 2 || r == 3));
        if (!ok) return 0;
        xv_begin(f);
        if ((op0 == 0xD8 || op0 == 0xDC) && (r == 2 || r == 3)) {   /* fcom/fcomp m32/m64 */
            if (d64) a_ldrd_r(c, 1, RM, 1); else { a_ldrs_r(c, 1, RM, 1); a_fcvt_ds(c, 1, 1); }
            fcom_dd(f, XR(f, 0), 1);
            if (r == 3) XPOP(f);
            return 1;
        }
        if (op0 == 0xDB && (r == 2 || r == 3)) {                    /* fist/fistp m32, como o FIST32 do runtime */
            int v = XR(f, 0);
            a_frint_d(c, FR_N, 2, v); a_frint_d(c, FR_M, 3, v); a_frint_d(c, FR_P, 4, v); a_frint_d(c, FR_Z, 5, v);
            a_ldrhw_i(c, 11, RC, OFF(fcw)); a_ubfmw(c, 11, 11, 10, 11);   /* RC = (fcw >> 10) & 3 */
            a_cmpwi(c, 11, 1); a_fcsel_d(c, 2, 3, 2, 0);
            a_cmpwi(c, 11, 2); a_fcsel_d(c, 2, 4, 2, 0);
            a_cmpwi(c, 11, 3); a_fcsel_d(c, 2, 5, 2, 0);
            a_fcvtzs_xd(c, 12, 2);
            a_movw(c, 13, 0x80000000u);
            a_cmp_x_wsxtw(c, 12, 12); a_cselw(c, 12, 12, 13, 0);      /* fora do int32 -> 0x80000000 */
            a_fcmp_d(c, 2, 2); a_cselw(c, 12, 13, 12, 6);             /* NaN -> 0x80000000 */
            a_str_g(c, 4, 12, RM, 1);
            if (r == 3) XPOP(f);
            return 1;
        }
        if ((op0 == 0xDB || op0 == 0xDF) && r == 0) {               /* fild m32/m16 */
            if (op0 == 0xDB) a_ldr_g(c, 4, 11, RM, 1); else { a_ldr_g(c, 2, 11, RM, 1); a_sxth(c, 11, 11); }
            XPUSH(f); a_scvtf_dw(c, XW(f, 0), 11);
            return 1;
        }
        if ((op0 == 0xD9 || op0 == 0xDD) && r == 0) {               /* fld m32/m64 */
            if (d64) a_ldrd_r(c, 0, RM, 1); else { a_ldrs_r(c, 0, RM, 1); a_fcvt_ds(c, 0, 0); }
            XPUSH(f); a_fmov_dd(c, XW(f, 0), 0);
            return 1;
        }
        if ((op0 == 0xD9 || op0 == 0xDD) && (r == 2 || r == 3)) {   /* fst/fstp m32/m64 */
            int v = XR(f, 0);
            if (d64) a_strd_r(c, v, RM, 1); else { a_fcvt_sd(c, 0, v); a_strs_r(c, 0, RM, 1); }
            if (r == 3) XPOP(f);
            return 1;
        }
        /* st0 = st0 op m32/m64 */
        if (d64) a_ldrd_r(c, 1, RM, 1); else { a_ldrs_r(c, 1, RM, 1); a_fcvt_ds(c, 1, 1); }
        int v = XR(f, 0), w = XW(f, 0);
        if (r == 5 || r == 7) a_fop_d(c, OPS[r], w, 1, v); else a_fop_d(c, OPS[r], w, v, 1);
        return 1;
    }
    int rm = modrm & 63, reg = rm >> 3, i = rm & 7;
    static const uint32_t AOP[8] = { F_ADD, F_MUL, 0, 0, F_SUB, F_SUB, F_DIV, F_DIV };
    if (op0 == 0xDF && rm == 0x20) {                                    /* fnstsw ax: lê o topo do struct */
        xv_flush(f);
        a_ldrhw_i(c, 11, RC, OFF(fsw_cc));
        a_ldrw_i(c, 9, RC, OFF(top)); a_and7w(c, 9, 9);
        a_addw_lsl(c, 11, 11, 9, 11);
        ldreg(f, 12, 0); a_bfiw(c, 12, 11, 0, 16); streg(f, 12, 0);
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
        int a0 = XR(f, 0), ai = XR(f, i), w = XW(f, 0);
        if (reg == 5 || reg == 7) a_fop_d(c, AOP[reg], w, ai, a0); else a_fop_d(c, AOP[reg], w, a0, ai);
        return 1;
    }
    if ((op0 == 0xDC || op0 == 0xDE) && AOP[reg]) {  /* st(i) = st(i) op st0 (4 e 6 invertidos); DE tira da pilha */
        int a0 = XR(f, 0), ai = XR(f, i), w = XW(f, i);
        if (reg == 4 || reg == 6) a_fop_d(c, AOP[reg], w, a0, ai); else a_fop_d(c, AOP[reg], w, ai, a0);
        if (op0 == 0xDE) XPOP(f);
        return 1;
    }
    if (((op0 == 0xD8 || op0 == 0xDC) && (reg == 2 || reg == 3)) || (op0 == 0xDD && (reg == 4 || reg == 5))) {
        fcom_dd(f, XR(f, 0), XR(f, i));
        if (reg == 3 || reg == 5) XPOP(f);
        return 1;
    }
    if ((op0 == 0xDE && rm == 0x19) || (op0 == 0xDA && rm == 0x29)) {   /* fcompp / fucompp */
        fcom_dd(f, XR(f, 0), XR(f, 1));
        XPOP(f); XPOP(f);
        return 1;
    }
    if (op0 == 0xD9 && (rm == 0x20 || rm == 0x21 || rm == 0x3A)) {      /* fchs, fabs, fsqrt */
        int v = XR(f, 0), w = XW(f, 0);
        if (rm == 0x20) a_fneg_d(c, w, v); else if (rm == 0x21) a_fabs_d(c, w, v); else a_fsqrt_d(c, w, v);
        return 1;
    }
    if (op0 == 0xD9 && rm == 0x24) {                                    /* ftst */
        a_fmov_d0(c, 1); fcom_dd(f, XR(f, 0), 1); return 1;
    }
    if (op0 == 0xD9 && (rm == 0x28 || rm == 0x2E)) {                    /* fld1, fldz */
        XPUSH(f); int w = XW(f, 0);
        if (rm == 0x28) a_fmov_d1(c, w); else a_fmov_d0(c, w);
        return 1;
    }
    if (op0 == 0xD9 && rm < 8) {                                        /* fld st(i) */
        int v = XR(f, rm);
        a_fmov_dd(c, 0, v);
        XPUSH(f); a_fmov_dd(c, XW(f, 0), 0);
        return 1;
    }
    if (op0 == 0xDD && rm >= 0x18 && rm < 0x20) {                       /* fstp st(i) */
        int k = rm - 0x18;
        if (k) { int v = XR(f, 0); a_fmov_dd(c, 0, v); a_fmov_dd(c, XW(f, k), 0); }
        XPOP(f);
        return 1;
    }
    /* fxch st(i) */
    {
        int k = rm - 8;
        int a0 = XR(f, 0), ak = XR(f, k);
        a_fmov_dd(c, 0, a0); a_fmov_dd(c, a0, ak); a_fmov_dd(c, ak, 0);
        XW(f, 0); XW(f, k);
        return 1;
    }
}

/* ---------- uma instrução; devolve 1 se encerra o bloco ---------- */
static int insn(F *f, cs_insn *in) {
    Code *c = f->c;
    g_stk = -1;
    uint32_t fz = f->fuse_at; int fk = f->fuse_kind; f->fuse_at = 0; f->fuse_kind = 0;
    (void)fz; (void)fk;
    cs_x86 *x = &in->detail->x86;
    const cs_x86_op *o = x->operands;
    const char *m = in->mnemonic;
    uint32_t nxt = (uint32_t)in->address + in->size;
    int s = x->op_count ? o[0].size : 4;

    if (m[0] == 'f' && x->opcode[0] >= 0xD8 && x->opcode[0] <= 0xDF) {
        int op0 = x->opcode[0], modrm = x->modrm, slot;
        if ((modrm >> 6) != 3) {
            int k; for (k = 0; k < x->op_count && o[k].type != X86_OP_MEM; k++) ;
            if (k == x->op_count) { f->err = "x87 mem"; return 1; }
            if (!ea(f, &o[k], 1)) return 1;
            slot = (modrm >> 3) & 7;
        } else slot = 8 + (modrm & 63);
        int g = (op0 - 0xD8) * 72 + slot;
        if (!XL_X87[g]) { f->err = "x87"; return 1; }
        if (!f->x->no_x87inline && x87_inline(f, op0, modrm, slot)) return 0;
        mov_x0(f);
        if (op0 == 0xDF && modrm == 0xE0) call_sync(f, XL_GOT_X87 + g);   /* fnstsw ax escreve eax */
        else call_slot(f, XL_GOT_X87 + g);
        return 0;
    }
    if (!strcmp(m, "nop") || !strcmp(m, "pause") || !strcmp(m, "wait") || !strcmp(m, "fwait")) return 0;
    {   /* o gen.py também não traduz estas (código que nunca roda): fica o aviso de não implementado */
        static const char *const J[] = { "int3", "hlt", "in", "out", "cli", "sti", "aam", "aas", "aaa", "daa", "das",
            "iretd", "ljmp", "int1", "les", "insb", "insd", "outsb", "outsd", "salc", "into", "bound", "retf",
            "xlatb", "arpl", "verw", "sldt", "lcall", "int", "lds", "enter", NULL };
        for (int i = 0; J[i]; i++) if (!strcmp(m, J[i])) {
            sync_out(f); mov_x0(f); a_movw(c, 1, (uint32_t)in->address); call_slot(f, XL_GOT_UNIMPL); return 1;
        }
    }
    if (!strcmp(m, "mov") || !strcmp(m, "movzx")) {
        rd(f, &o[1], o[1].size, 1, 9); wr(f, &o[0], s, 1, 9, 0); return 0;
    }
    if (!strcmp(m, "movsx")) {
        rd(f, &o[1], o[1].size, 1, 9);
        if (o[1].size == 1) a_sxtb(c, 1, 1); else a_sxth(c, 1, 1);
        wr(f, &o[0], s, 1, 9, 0); return 0;
    }
    if (!strcmp(m, "lea")) {
        cs_x86_op t = o[1]; t.mem.segment = X86_REG_INVALID;
        if (!ea(f, &t, 1)) return 1;
        wr(f, &o[0], s, 1, 9, 0); return 0;
    }
    if (!strcmp(m, "push") && s == 4) {
        rd(f, &o[0], 4, 1, 9);
        ldreg(f, 2, 4); a_subwi(c, 2, 2, 4); streg(f, 2, 4);
        a_str_g(c, 4, 1, RM, 2); return 0;
    }
    if (!strcmp(m, "pop") && s == 4) {
        ldreg(f, 2, 4); a_ldr_g(c, 4, 1, RM, 2); a_addwi(c, 2, 2, 4); streg(f, 2, 4);
        wr(f, &o[0], 4, 1, 9, 0); return 0;
    }
    if (!strcmp(m, "leave")) {
        ldreg(f, 2, 5); a_ldr_g(c, 4, 1, RM, 2); a_addwi(c, 2, 2, 4); streg(f, 2, 4); streg(f, 1, 5); return 0;
    }
    if (!strcmp(m, "cdq")) { ldreg(f, 1, 0); a_asrwi(c, 1, 1, 31); streg(f, 1, 2); return 0; }
    if (!strcmp(m, "cwde")) { ldreg(f, 1, 0); a_sxth(c, 1, 1); streg(f, 1, 0); return 0; }
    if (!strcmp(m, "xchg") && o[0].type == X86_OP_REG && o[1].type == X86_OP_REG) {
        rd(f, &o[0], s, 1, 9); rd(f, &o[1], s, 2, 9); wr(f, &o[0], s, 2, 9, 0); wr(f, &o[1], s, 1, 9, 0); return 0;
    }
    if (!strncmp(m, "lock ", 5) || ((!strcmp(m, "xadd") || !strcmp(m, "cmpxchg")) && o[0].type == X86_OP_MEM)) {
        const char *mm = strncmp(m, "lock ", 5) ? m : m + 5;
        if (o[0].type != X86_OP_MEM) { f->err = "lock reg"; return 1; }
        int lg = s == 1 ? 0 : s == 2 ? 1 : 2;
        if (!ea(f, &o[0], RA)) return 1;
        if (!strcmp(mm, "xadd") || !strcmp(mm, "xchg") || !strcmp(mm, "cmpxchg")) {
            rd(f, &o[1], s, 2, 9); a_movrw(c, 1, RA); a_movw(c, 3, (uint32_t)s);
            misc(f, !strcmp(mm, "xadd") ? XM_XADD : !strcmp(mm, "xchg") ? XM_XCHG : XM_CMPXCHG);
            if (strcmp(mm, "cmpxchg")) wr(f, &o[1], s, 0, 9, 0);
            return 0;
        }
        static const char *const OPS[] = { "add", "sub", "or", "and", "xor", "inc", "dec", NULL };
        int k; for (k = 0; OPS[k] && strcmp(OPS[k], mm); k++) ;
        if (!OPS[k]) { f->err = "lock op"; return 1; }
        if (k < 5) rd(f, &o[1], s, 2, 9); else a_movw(c, 2, 1);
        a_movrw(c, 1, RA); a_movw(c, 3, (uint32_t)(k * 4 + lg));
        misc(f, XM_LOCKRMW);
        return 0;
    }
    if (!strcmp(m, "xchg")) {   /* com memória (atômico, como o C) */
        const cs_x86_op *mo = o[0].type == X86_OP_MEM ? &o[0] : &o[1], *ro = mo == &o[0] ? &o[1] : &o[0];
        if (!ea(f, mo, RA)) return 1;
        rd(f, ro, s, 2, 9); a_movrw(c, 1, RA); a_movw(c, 3, (uint32_t)s);
        misc(f, XM_XCHG); wr(f, ro, s, 0, 9, 0);
        return 0;
    }
    if (x->op_count == 1 && (!strcmp(m, "mul") || !strcmp(m, "div") || !strcmp(m, "idiv") || !strcmp(m, "imul"))) {
        int b = !strcmp(m, "mul") ? XM_MUL : !strcmp(m, "div") ? XM_DIV : !strcmp(m, "idiv") ? XM_IDIV : XM_IMUL1;
        rd(f, &o[0], s, 1, 9);
        misc(f, b + (s == 1 ? 0 : s == 2 ? 1 : 2));
        return 0;
    }
    if (!strcmp(m, "rcl") || !strcmp(m, "rcr")) {
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        if (x->op_count > 1) rd(f, &o[1], 1, 2, 9); else a_movw(c, 2, 1);
        misc(f, (!strcmp(m, "rcl") ? XM_RCL : XM_RCR) + (s == 1 ? 0 : s == 2 ? 1 : 2));
        wr(f, &o[0], s, 0, RA, 1);
        return 0;
    }
    if (!strcmp(m, "shld") || !strcmp(m, "shrd")) {
        if (s != 4) { f->err = "shxd16"; return 1; }
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        rd(f, &o[1], 4, 2, 9); rd(f, &o[2], 1, 3, 9);
        misc(f, !strcmp(m, "shld") ? XM_SHLD : XM_SHRD);
        wr(f, &o[0], s, 0, RA, 1);
        return 0;
    }
    if (!strcmp(m, "pushfd")) {
        misc(f, XM_GETFLAGS);
        ldreg(f, 2, 4); a_subwi(c, 2, 2, 4); streg(f, 2, 4); a_str_g(c, 4, 0, RM, 2); return 0;
    }
    if (!strcmp(m, "popfd")) {
        ldreg(f, 2, 4); a_ldr_g(c, 4, 1, RM, 2); a_addwi(c, 2, 2, 4); streg(f, 2, 4); misc(f, XM_SETFLAGS); return 0;
    }
    if (!strcmp(m, "sahf")) { misc(f, XM_SAHF); return 0; }
    if (!strcmp(m, "lahf")) { misc(f, XM_LAHF); return 0; }
    if (!strcmp(m, "cpuid")) { misc(f, XM_CPUID); return 0; }
    if (!strcmp(m, "rdtsc")) { misc(f, XM_RDTSC); return 0; }
    if (!strcmp(m, "clc") || !strcmp(m, "stc")) { a_movw(c, 1, m[0] == 's'); a_strw_i(c, 1, RC, OFF(cf)); return 0; }
    if (!strcmp(m, "cld") || !strcmp(m, "std")) { a_movw(c, 1, m[1] == 't'); a_strw_i(c, 1, RC, OFF(df)); return 0; }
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
                a_movw(c, 1, (uint32_t)k); a_movw(c, 2, mm[4] == 'b' ? 1 : mm[4] == 'w' ? 2 : 4); a_movw(c, 3, (uint32_t)rep);
                misc(f, XM_STR);
                return 0;
            }
        }
    }
    if (!strcmp(m, "bsf") || !strcmp(m, "bsr")) {
        rd(f, &o[1], s, 1, 9); rd(f, &o[0], s, 2, 10);
        misc(f, m[2] == 'f' ? XM_BSF : XM_BSR);
        wr(f, &o[0], s, 0, 9, 0); return 0;
    }
    if (!strcmp(m, "bswap")) { rd(f, &o[0], 4, 1, 9); a64(c, 0x5AC00800u | 1 << 5 | 0); wr(f, &o[0], 4, 0, 9, 0); return 0; }
    if (!strcmp(m, "bt") || !strcmp(m, "bts") || !strcmp(m, "btr") || !strcmp(m, "btc")) {
        if (o[0].type == X86_OP_MEM && o[1].type == X86_OP_REG) { f->err = "bt mem,reg"; return 1; }
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        rd(f, &o[1], s, 2, 9);
        a_movw(c, 3, (uint32_t)(8 * s - 1)); a_andw(c, 2, 2, 3);
        a_lsrvw(c, 3, 1, 2); a64(c, 0x12000063u);            /* and w3, w3, #1 */
        a_strw_i(c, 3, RC, OFF(cf));
        if (m[2]) {
            a_movw(c, 4, 1); a_lslvw(c, 4, 4, 2);
            if (m[2] == 's') a_orrw(c, 0, 1, 4);
            else if (m[2] == 'c') a_eorw(c, 0, 1, 4);
            else { a_mvnw(c, 4, 4); a_andw(c, 0, 1, 4); }
            wr(f, &o[0], s, 0, RA, 1);
        }
        return 0;
    }
    if (!strcmp(m, "cbw")) { ldreg(f, 1, 0); a_sxtb(c, 1, 1); ldreg(f, 2, 0); a_bfiw(c, 2, 1, 0, 16); streg(f, 2, 0); return 0; }
    if (!strcmp(m, "cwd")) { ldreg(f, 1, 0); a_sxth(c, 1, 1); a_asrwi(c, 1, 1, 31); ldreg(f, 2, 2); a_bfiw(c, 2, 1, 0, 16); streg(f, 2, 2); return 0; }
    if (!strcmp(m, "pushal")) {   /* PUSHAD do x86ops.h */
        ldreg(f, 2, 4); a_movrw(c, 3, 2);
        static const int ord[8] = { 0, 1, 2, 3, -1, 5, 6, 7 };
        for (int k = 0; k < 8; k++) {
            if (ord[k] < 0) a_movrw(c, 1, 3); else ldreg(f, 1, ord[k]);
            a_subwi(c, 2, 2, 4); a_str_g(c, 4, 1, RM, 2);
        }
        streg(f, 2, 4); return 0;
    }
    if (!strcmp(m, "popal")) {
        static const int ord[8] = { 7, 6, 5, -1, 3, 2, 1, 0 };
        ldreg(f, 2, 4);
        for (int k = 0; k < 8; k++) {
            if (ord[k] >= 0) { a_ldr_g(c, 4, 1, RM, 2); streg(f, 1, ord[k]); }
            a_addwi(c, 2, 2, 4);
        }
        streg(f, 2, 4); return 0;
    }
    if ((!strcmp(m, "push") || !strcmp(m, "pop")) && s == 2) {
        if (m[1] == 'u') { rd(f, &o[0], 2, 1, 9); ldreg(f, 2, 4); a_subwi(c, 2, 2, 2); streg(f, 2, 4); a_str_g(c, 2, 1, RM, 2); }
        else { ldreg(f, 2, 4); a_ldr_g(c, 2, 1, RM, 2); a_addwi(c, 2, 2, 2); streg(f, 2, 4); wr(f, &o[0], 2, 1, 9, 0); }
        return 0;
    }
    if (!strcmp(m, "loop") || !strcmp(m, "loope") || !strcmp(m, "loopne") || !strcmp(m, "jecxz") || !strcmp(m, "jcxz")) {
        uint32_t t = (uint32_t)o[0].imm;
        ldreg(f, 1, 1);
        if (m[0] == 'l') { a_subwi(c, 1, 1, 1); streg(f, 1, 1); }
        if (!strcmp(m, "jcxz")) a_uxth(c, 1, 1);
        if (m[0] == 'j') { a_cmpwi(c, 1, 0); a_csetw(c, 0, CC_EQ); }
        else {
            a_cmpwi(c, 1, 0); a_csetw(c, 0, CC_NE);
            if (m[4]) { a_ldrw_i(c, 2, RC, OFF(zf)); if (m[4] == 'n') a64(c, 0x52000042u); a_andw(c, 0, 0, 2); }
        }
        if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(c, enc_cbnz(0, 0)); }
        else { a64(c, enc_cbz(0, 0)); size_t at = c->n; jump_to(f, t); c->p[at - 1] = enc_cbz((int32_t)(c->n - (at - 1)), 0); }
        return 0;
    }
    /* aritmética: sempre com flags pelos helpers (mesma semântica do C) */
    if (!strcmp(m, "add") || !strcmp(m, "sub") || !strcmp(m, "adc") || !strcmp(m, "sbb") || !strcmp(m, "and") ||
        !strcmp(m, "or") || !strcmp(m, "xor") || !strcmp(m, "cmp") || !strcmp(m, "test")) {
        const char *fn = !strcmp(m, "cmp") ? "sub" : !strcmp(m, "test") ? "and" : m;
        int store = strcmp(m, "cmp") && strcmp(m, "test");
        int dead = strcmp(m, "adc") && strcmp(m, "sbb") && flags_dead(f, in, 3);
        if ((!strcmp(m, "xor") || !strcmp(m, "sub")) && o[0].type == X86_OP_REG && o[1].type == X86_OP_REG && o[0].reg == o[1].reg) {
            a_movw(c, 1, 0); wr(f, &o[0], s, 1, 9, 0);
            if (!dead) { a_strw_i(c, 1, RC, OFF(cf)); a_strw_i(c, 1, RC, OFF(of)); a_strw_i(c, 1, RC, OFF(sf));
                         a_strw_i(c, 1, RC, OFF(pfres)); a_movw(c, 2, 1); a_strw_i(c, 2, RC, OFF(zf)); }
            return 0;
        }
        if (dead && !store) return 0;
        if (!dead && (fn[0] == 's' && fn[1] == 'u' || fn[0] == 'a' && fn[1] == 'n') && (s == 4 || !store) &&
            fuse_ok(f, in, fn[0] == 's' ? 1 : 2, 0)) {
            if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
            if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
            rd(f, &o[1], s, 2, 9);
            if (s < 4) { a_lslwi(c, 1, 1, 32 - 8 * s); a_lslwi(c, 2, 2, 32 - 8 * s); }
            if (fn[0] == 's') a_subsw(c, store ? 0 : XZR, 1, 2); else a_andsw(c, store ? 0 : XZR, 1, 2);
            if (store) wr(f, &o[0], s, 0, RA, 1);
            return 0;
        }
        if (dead) {
            if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
            if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
            rd(f, &o[1], s, 2, 9);
            switch (fn[0]) {
            case 'a': if (fn[1] == 'd') a_addw(c, 0, 1, 2); else a_andw(c, 0, 1, 2); break;
            case 's': a_subw(c, 0, 1, 2); break;
            case 'o': a_orrw(c, 0, 1, 2); break;
            default: a_eorw(c, 0, 1, 2); break;
            }
            wr(f, &o[0], s, 0, RA, 1);
            return 0;
        }
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        rd(f, &o[1], s, 2, 9);
        if (fn[0] == 'a' && fn[1] == 'd' && fn[2] == 'c' || fn[0] == 's' && fn[1] == 'b') helper(f, helper_slot(fn, s));
        else inline_flags(f, fn, s);
        if (store) wr(f, &o[0], s, 0, RA, 1);
        return 0;
    }
    if (!strcmp(m, "inc") || !strcmp(m, "dec") || !strcmp(m, "neg") || !strcmp(m, "not")) {
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        if (!strcmp(m, "not")) { a_mvnw(c, 0, 1); }
        else if ((!strcmp(m, "inc") || !strcmp(m, "dec")) && flags_dead(f, in, 2)) {
            if (m[0] == 'i') a_addwi(c, 0, 1, 1); else a_subwi(c, 0, 1, 1);
        }
        else if ((!strcmp(m, "inc") || !strcmp(m, "dec")) && s == 4 && fuse_ok(f, in, 1, 1)) {
            a_movw(c, 2, 1);
            if (m[0] == 'i') a_addsw(c, 0, 1, 2); else a_subsw(c, 0, 1, 2);
        }
        else if (!strcmp(m, "neg")) { a_movrw(c, 2, 1); a_movw(c, 1, 0); inline_flags(f, "sub", s); }
        else helper(f, helper_slot(m, s));
        wr(f, &o[0], s, 0, RA, 1);
        return 0;
    }
    if (!strcmp(m, "shl") || !strcmp(m, "sal") || !strcmp(m, "shr") || !strcmp(m, "sar") || !strcmp(m, "rol") || !strcmp(m, "ror")) {
        const char *fn = !strcmp(m, "sal") ? "shl" : m;
        if (o[0].type == X86_OP_MEM && !ea(f, &o[0], RA)) return 1;
        if (s == 4 && fn[0] == 's' && x->op_count > 1 && o[1].type == X86_OP_IMM && (o[1].imm & 0x1F) && flags_dead(f, in, 3)) {
            int k = (int)(o[1].imm & 0x1F);
            if (o[0].type == X86_OP_MEM) a_ldr_g(c, 4, 1, RM, RA); else rd(f, &o[0], 4, 1, 9);
            if (fn[1] == 'h' && fn[2] == 'l') a_lslwi(c, 0, 1, k); else if (fn[1] == 'h') a_lsrwi(c, 0, 1, k); else a_asrwi(c, 0, 1, k);
            wr(f, &o[0], 4, 0, RA, 1);
            return 0;
        }
        if (s == 4 && fn[0] == 's' && (x->op_count == 1 || (o[1].type == X86_OP_IMM && (o[1].imm & 0x1F)))) {
            /* contagem fixa, flags vivos: cf/of/zf/sf/pfres inline, como no x86ops.h */
            int k = x->op_count == 1 ? 1 : (int)(o[1].imm & 0x1F);
            if (o[0].type == X86_OP_MEM) a_ldr_g(c, 4, 1, RM, RA); else rd(f, &o[0], 4, 1, 9);
            if (fn[1] == 'h' && fn[2] == 'l') {
                a_lslwi(c, 0, 1, k); a_ubfmw(c, 3, 1, 32 - k, 32 - k);
                a_lsrwi(c, 4, 0, 31); a_eorw(c, 4, 4, 3);
            } else {
                if (fn[1] == 'h') { a_lsrwi(c, 0, 1, k); a_lsrwi(c, 4, 1, 31); }
                else { a_asrwi(c, 0, 1, k); a_movw(c, 4, 0); }
                a_ubfmw(c, 3, 1, k - 1, k - 1);
            }
            a_strw_i(c, 3, RC, OFF(cf)); a_strw_i(c, 4, RC, OFF(of));
            a_andsw(c, XZR, 0, 0);
            a_csetw(c, 3, CC_EQ); a_strw_i(c, 3, RC, OFF(zf));
            a_csetw(c, 3, CC_MI); a_strw_i(c, 3, RC, OFF(sf));
            a_uxtb(c, 3, 0); a_strw_i(c, 3, RC, OFF(pfres));
            wr(f, &o[0], 4, 0, RA, 1);
            return 0;
        }
        if (o[0].type == X86_OP_MEM) a_ldr_g(c, s, 1, RM, RA); else rd(f, &o[0], s, 1, 9);
        if (x->op_count > 1) rd(f, &o[1], 1, 2, 9); else a_movw(c, 2, 1);
        if (s == 4 && fn[0] == 's' && x->op_count > 1 && o[1].type == X86_OP_REG && flags_dead(f, in, 3)) {
            /* contagem em cl: o A64 também usa a contagem módulo 32 */
            if (fn[1] == 'h' && fn[2] == 'l') a_lslvw(c, 0, 1, 2); else if (fn[1] == 'h') a_lsrvw(c, 0, 1, 2); else a_asrvw(c, 0, 1, 2);
        } else helper(f, helper_slot(fn, s));
        wr(f, &o[0], s, 0, RA, 1);
        return 0;
    }
    if (!strcmp(m, "imul") && x->op_count >= 2 && s != 1) {
        const cs_x86_op *a = x->op_count == 2 ? &o[0] : &o[1], *b = x->op_count == 2 ? &o[1] : &o[2];
        rd(f, a, s, 1, 9); rd(f, b, s, 2, 9);
        if (flags_dead(f, in, 3)) a_mulw(c, 0, 1, 2);   /* só os bits baixos importam */
        else helper(f, helper_slot("imul", s));
        wr(f, &o[0], s, 0, 9, 0);
        return 0;
    }
    if (!strncmp(m, "set", 3)) {
        int cc = cc_of(m, "set"); if (cc < 0) { f->err = "setcc"; return 1; }
        cond(f, cc); wr(f, &o[0], 1, 0, 9, 0); return 0;
    }
    if (!strncmp(m, "cmov", 4)) {
        int cc = cc_of(m, "cmov"); if (cc < 0) { f->err = "cmovcc"; return 1; }
        cond(f, cc);
        rd(f, &o[1], s, 1, 9); rd(f, &o[0], s, 2, 10);
        a_cmpwi(c, 0, 0); a_cselw(c, 1, 1, 2, CC_NE);
        wr(f, &o[0], s, 1, 9, 0); return 0;
    }
    if (!strcmp(m, "ret") || !strcmp(m, "repz ret") || !strcmp(m, "rep ret") || !strcmp(m, "bnd ret")) {
        uint32_t n = x->op_count ? (uint32_t)o[0].imm : 0;
        ldreg(f, 1, 4);
        if (4 + n < 4096) a_addwi(c, 1, 1, 4 + n); else { a_movw(c, 2, 4 + n); a_addw(c, 1, 1, 2); }
        streg(f, 1, 4);
        sync_out(f); epilogue(f); return 1;
    }
    if (!strcmp(m, "call")) {
        if (o[0].type == X86_OP_IMM) a_movw(c, 3, (uint32_t)o[0].imm); else rd(f, &o[0], 4, 3, 9);
        a_movw(c, 1, nxt); ldreg(f, 2, 4); a_subwi(c, 2, 2, 4); streg(f, 2, 4); a_str_g(c, 4, 1, RM, 2);
        a_movrw(c, 1, 3);
        mov_x0(f);
        sync_out(f);
        if (o[0].type == X86_OP_IMM) { xl_add_call_fix(f->x, (uint32_t)c->n, (uint32_t)o[0].imm); a64(c, enc_bl(0)); }
        else call_slot(f, XL_GOT_CALL);
        sync_in(f);
        return 0;
    }
    if (!strcmp(m, "jmp")) {
        if (o[0].type == X86_OP_IMM) { jump_to(f, (uint32_t)o[0].imm); return 1; }
        rd(f, &o[0], 4, 1, 9);
        const uint32_t *tb = NULL; int nt = table(f->x, in, &tb);
        for (int i = 0; i < nt; i++) {
            uint32_t t = follow(f->x, tb[i]);
            int dup = 0; for (int j = 0; j < i; j++) if (tb[j] == tb[i]) dup = 1;
            if (dup || !is_start(f, t)) continue;
            a_movw(c, 2, tb[i]); a_cmpw(c, 1, 2); fix(f, FX_BLOCK, t); a64(c, enc_bcond(0, CC_EQ));
        }
        sync_out(f); mov_x0(f); call_slot(f, XL_GOT_CALL); epilogue(f); return 1;
    }
    if (m[0] == 'j') {
        int cc = cc_of(m, "j");
        if (cc < 0) { f->err = "jcc"; return 1; }
        uint32_t t = (uint32_t)o[0].imm;
        if (fk && fz == (uint32_t)in->address) {
            int ac = a64_cc(fk, cc);
            if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(c, enc_bcond(0, ac)); }
            else { size_t at = c->n + 1; a64(c, enc_bcond(0, ac ^ 1)); jump_to(f, t); c->p[at - 1] = enc_bcond((int32_t)(c->n - (at - 1)), ac ^ 1); }
            return 0;
        }
        cond(f, cc);
        if (is_start(f, t)) { fix(f, FX_BLOCK, t); a64(c, enc_cbnz(0, 0)); }
        else { a64(c, enc_cbz(0, 0) | (4u << 5)); /* pula a cauda */ size_t at = c->n; jump_to(f, t);
               c->p[at - 1] = enc_cbz((int32_t)(c->n - (at - 1)), 0); }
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

/* escolhe até 6 registradores x86 mais usados na função para x23..x28 */
static void choose_regs(F *f) {
    int cnt[8] = { 0 }, p;
    memset(f->hr, -1, sizeof f->hr);
    if (f->x->no_regcache) return;
    for (uint32_t h = 0; h <= f->mask; h++) {
        cs_insn *in = f->map[h].used ? f->map[h].in : NULL;
        if (!in) continue;
        cs_x86 *d = &in->detail->x86;
        for (int k = 0; k < d->op_count; k++) {
            const cs_x86_op *o = &d->operands[k]; int r;
            if (o->type == X86_OP_REG && (r = reg32(o->reg, &p)) >= 0) cnt[r]++;
            if (o->type == X86_OP_MEM) {
                if (o->mem.base != X86_REG_INVALID && (r = reg32(o->mem.base, &p)) >= 0) cnt[r]++;
                if (o->mem.index != X86_REG_INVALID && (r = reg32(o->mem.index, &p)) >= 0) cnt[r]++;
            }
        }
        const char *m = in->mnemonic;
        if (!strcmp(m, "push") || !strcmp(m, "pop") || !strcmp(m, "call") || !strncmp(m, "ret", 3) || !strcmp(m, "leave")) cnt[4] += 2;
    }
    for (int k = 0; k < 6; k++) {
        int best = -1;
        for (int r = 0; r < 8; r++) if (f->hr[r] < 0 && cnt[r] >= 3 && (best < 0 || cnt[r] > cnt[best])) best = r;
        if (best < 0) break;
        f->hr[best] = (int8_t)(23 + k);
    }
}

/* mesma descoberta do gen.py (FuncGen.discover) */
int xl_func(Xl *x, uint32_t fa, uint32_t maxlen) {
    (void)maxlen;
    F f; memset(&f, 0, sizeof f);
    f.x = x; f.c = &x->code; f.faddr = fa;
    g_tso = x->tso; g_stk = -1;
    f.mask = (1u << 17) - 1; f.map = calloc(f.mask + 1, sizeof(Ent));
    uint32_t *work = malloc(65536 * sizeof(uint32_t)); int nw = 0;
    uint32_t *order = NULL; int norder = 0;
    size_t base = x->code.n;
    ent(&f, fa, 1)->start = 1; work[nw++] = fa;
    while (nw && !f.err) {
        uint32_t a = work[--nw];
        for (;;) {
            Ent *e = ent(&f, a, 1);
            if (!e) { f.err = "função grande demais"; break; }
            if (e->in) break;
            cs_insn *in = decode_at(&f, a);
            if (!in) break;
            if (f.n > 60000) { f.err = "função grande demais"; break; }
            const char *m = in->mnemonic;
            uint32_t nxt = a + in->size;
            cs_x86 *d = &in->detail->x86;
            if (is_jcc(m) || !strcmp(m, "jmp") || !strcmp(m, "call")) {
                if (d->op_count && d->operands[0].type == X86_OP_IMM) {
                    uint32_t t = (uint32_t)d->operands[0].imm;
                    if (!strcmp(m, "call") || (x->is_func(x, t) && t != fa)) { /* externa */ }
                    else { Ent *te = ent(&f, t, 1); if (te && !te->start) { te->start = 1; if (nw < 65536) work[nw++] = t; } }
                } else if (!strcmp(m, "jmp")) {
                    const uint32_t *tb; int nt = table(x, in, &tb);
                    for (int i = 0; i < nt; i++) {
                        uint32_t t = follow(x, tb[i]);
                        if (x->is_func(x, t)) continue;
                        Ent *te = ent(&f, t, 1); if (te && !te->start) { te->start = 1; if (nw < 65536) work[nw++] = t; }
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
    order = malloc((f.n + 1) * sizeof(uint32_t));
    for (uint32_t h = 0; h <= f.mask; h++) if (f.map[h].used && f.map[h].start) order[norder++] = f.map[h].addr;
    qsort(order, norder, sizeof(uint32_t), cmp_u32);
    if (!norder) { f.err = "vazia"; goto out; }
    choose_regs(&f);
    prologue(&f);
    if (order[0] != fa) jump_to(&f, fa);
    for (int i = 0; i < norder && !f.err; i++) {
        uint32_t a = order[i];
        Ent *e = ent(&f, a, 0);
        e->lab = (uint32_t)x->code.n + 1;
        int ended = 0;
        for (;;) {
            Ent *ie = ent(&f, a, 0);
            if (!ie || !ie->in) { sync_out(&f); mov_x0(&f); a_movw(f.c, 1, a); call_slot(&f, XL_GOT_UNIMPL); ended = 1; break; }
            cs_insn *in = ie->in;
            {   /* desvio, chamada ou retorno: a pilha x87 volta ao struct antes */
                const char *mm = in->mnemonic;
                if (mm[0] == 'j' || !strncmp(mm, "call", 4) || strstr(mm, "ret") || !strncmp(mm, "loop", 4)) xv_flush(&f);
            }
            size_t c0 = x->code.n; int fx0 = f.nfx;
            int xs_on = f.xon, xs_d = f.xd, xs_pos[8]; uint8_t xs_val[8], xs_dirty[8];
            memcpy(xs_pos, f.xpos, sizeof xs_pos); memcpy(xs_val, f.xval, 8); memcpy(xs_dirty, f.xdirty, 8);
            f.mn = in->mnemonic;
            int end = insn(&f, in);
            if (f.err) {
                f.xon = xs_on; f.xd = xs_d; memcpy(f.xpos, xs_pos, sizeof xs_pos); memcpy(f.xval, xs_val, 8); memcpy(f.xdirty, xs_dirty, 8);
                /* como o gen.py: instrução sem tradução vira aviso de não implementado */
                x->code.n = c0; f.nfx = fx0; x->n_unimpl++; x->last_unimpl = f.err; x->err_addr = a;
                if (getenv("XL_LIST_UNIMPL")) fprintf(stderr, "[xl] aviso %08x %s %s: %s\n", a, in->mnemonic, in->op_str, f.err);
                f.err = NULL; f.fuse_at = 0; f.fuse_kind = 0;
                sync_out(&f); mov_x0(&f); a_movw(f.c, 1, a); call_slot(&f, XL_GOT_UNIMPL);
                ended = 1; break;
            }
            a += in->size;
            if (end) { xv_flush(&f); ended = 1; break; }
            if (is_start(&f, a)) { xv_flush(&f); break; }
        }
        if (!f.err && !ended && !(i + 1 < norder && order[i + 1] == a)) jump_to(&f, a);
    }
    if (f.err) { x->code.n = base; goto out; }
    {   size_t ep = x->code.n;
        epilogue(&f);
        for (int i = 0; i < f.nfx; i++) {
            Fix *z = &f.fx[i];
            if (z->kind == FX_GOT) { xl_add_got_fix(x, z->at, z->target); continue; }
            uint32_t L;
            if (z->target == 0xFFFFFFFFu) L = (uint32_t)ep + 1;
            else { Ent *te = ent(&f, z->target, 0); L = te ? te->lab : 0; }
            if (!L) { f.err = "rótulo"; x->code.n = base; goto out; }
            int32_t d = (int32_t)(L - 1) - (int32_t)z->at;
            uint32_t ins = x->code.p[z->at];
            if ((ins & 0xFC000000u) == 0x14000000u) x->code.p[z->at] = enc_b(d);
            else x->code.p[z->at] = (ins & 0xFF00001Fu) | ((uint32_t)d & 0x7FFFF) << 5;
        }
    }
    xl_add_func(x, fa, (uint32_t)base);
out:
    if (f.err) x->err = f.err;
    for (uint32_t h = 0; h <= f.mask; h++) if (f.map[h].in) cs_free(f.map[h].in, 1);
    free(f.map); free(work); free(order); free(f.fx);
    return f.err ? -1 : 0;
}
