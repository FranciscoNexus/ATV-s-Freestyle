/* Compilador mínimo de HLSL para bytecode Direct3D 9 (vs_1_1/vs_2_0/ps_2_0/ps_3_0).

   Substitui o D3DXCompileShader. O Pure compila em tempo de execução só
   shaders pequenos (Scaleform e Bink): variáveis float/float2/float4,
   constantes em registradores, samplers, structs de entrada/saída e as
   operações + - * /, dot, lerp, tex2D, saturate, construtores floatN e
   swizzles. Este compilador cobre esse subconjunto e gera o bytecode que o
   DXVK traduz para SPIR-V. Não contém nenhum shader do jogo: o texto HLSL
   vem do próprio Pure.exe na hora em que o jogo pede a compilação. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"

/* ---------- tokens e pré-processador ---------- */
typedef struct { char s[64]; } Tok;
typedef struct { char name[64]; int nparams; char params[8][64]; Tok *body; int nbody; } Macro;

typedef struct {
    Tok *t; int n, cap, pos;
    Macro mac[64]; int nmac;
    char *err; size_t errn; int failed;
} Lex;

static void fail(Lex *L, const char *fmt, ...) {
    if (L->failed) return;
    L->failed = 1;
    va_list ap; va_start(ap, fmt); vsnprintf(L->err, L->errn, fmt, ap); va_end(ap);
}
static void push_tok(Tok **t, int *n, int *cap, const char *s) {
    if (*n == *cap) { *cap = *cap ? *cap * 2 : 256; *t = realloc(*t, (size_t)*cap * sizeof(Tok)); }
    snprintf((*t)[(*n)++].s, sizeof(Tok), "%s", s);
}
/* divide uma linha em tokens */
static void tokenize(const char *p, const char *end, Tok **t, int *n, int *cap) {
    char buf[64];
    while (p < end) {
        if (isspace((unsigned char)*p)) { p++; continue; }
        if (p + 1 < end && p[0] == '/' && p[1] == '/') { while (p < end && *p != '\n') p++; continue; }
        if (p + 1 < end && p[0] == '/' && p[1] == '*') { p += 2; while (p + 1 < end && !(p[0] == '*' && p[1] == '/')) p++; p += 2; continue; }
        int k = 0;
        if (isalpha((unsigned char)*p) || *p == '_') {
            while (p < end && (isalnum((unsigned char)*p) || *p == '_') && k < 63) buf[k++] = *p++;
        } else if (isdigit((unsigned char)*p) || (*p == '.' && p + 1 < end && isdigit((unsigned char)p[1]))) {
            while (p < end && (isalnum((unsigned char)*p) || *p == '.' ||
                               ((*p == '-' || *p == '+') && (p[-1] == 'e' || p[-1] == 'E'))) && k < 63) buf[k++] = *p++;
        } else if (p + 1 < end && strchr("+-*/=!<>#", p[0]) && (p[1] == '=' || (p[0] == '#' && p[1] == '#'))) {
            buf[k++] = *p++; buf[k++] = *p++;
        } else buf[k++] = *p++;
        buf[k] = 0;
        push_tok(t, n, cap, buf);
    }
}
static Macro *find_macro(Lex *L, const char *s) {
    for (int i = 0; i < L->nmac; i++) if (!strcmp(L->mac[i].name, s)) return &L->mac[i];
    return NULL;
}
/* expande macros de uma sequência de tokens, recursivamente */
static void expand(Lex *L, Tok *in, int nin, Tok **out, int *nout, int *cap, int depth) {
    if (depth > 16) { fail(L, "macros recursivas demais"); return; }
    for (int i = 0; i < nin; i++) {
        Macro *m = find_macro(L, in[i].s);
        if (!m) { push_tok(out, nout, cap, in[i].s); continue; }
        Tok *args[8] = {0}; int nargs[8] = {0}, acap[8] = {0}, na = 0;
        if (m->nparams >= 0) {
            if (i + 1 >= nin || strcmp(in[i + 1].s, "(")) { push_tok(out, nout, cap, in[i].s); continue; }
            int lvl = 0; i += 2;
            for (; i < nin; i++) {
                if (!strcmp(in[i].s, "(")) lvl++;
                if (!strcmp(in[i].s, ")")) { if (!lvl) break; lvl--; }
                if (!strcmp(in[i].s, ",") && !lvl) { na++; continue; }
                if (na < 8) push_tok(&args[na], &nargs[na], &acap[na], in[i].s);
            }
            if (m->nparams > 0) na++;
        }
        /* substitui parâmetros e aplica ## */
        Tok *rep = NULL; int nrep = 0, rcap = 0;
        for (int b = 0; b < m->nbody; b++) {
            const char *s = m->body[b].s;
            if (!strcmp(s, "##") && nrep > 0 && b + 1 < m->nbody) {
                const char *nx = m->body[++b].s;
                int pi = -1;
                for (int q = 0; q < m->nparams; q++) if (!strcmp(m->params[q], nx)) pi = q;
                char glued[64];
                snprintf(glued, sizeof glued, "%s%s", rep[nrep - 1].s, pi >= 0 && nargs[pi] ? args[pi][0].s : nx);
                snprintf(rep[nrep - 1].s, sizeof(Tok), "%s", glued);
                continue;
            }
            int pi = -1;
            for (int q = 0; q < m->nparams; q++) if (!strcmp(m->params[q], s)) pi = q;
            if (pi >= 0) for (int q = 0; q < nargs[pi]; q++) push_tok(&rep, &nrep, &rcap, args[pi][q].s);
            else push_tok(&rep, &nrep, &rcap, s);
        }
        for (int q = 0; q < 8; q++) free(args[q]);
        /* evita expandir a própria macro de novo */
        char saved[64]; snprintf(saved, sizeof saved, "%s", m->name); m->name[0] = 0;
        expand(L, rep, nrep, out, nout, cap, depth + 1);
        snprintf(m->name, sizeof m->name, "%s", saved);
        free(rep);
    }
}
static void define(Lex *L, const char *line, const char *end) {
    Tok *t = NULL; int n = 0, cap = 0;
    while (line < end && isspace((unsigned char)*line)) line++;
    const char *nm = line;
    while (line < end && (isalnum((unsigned char)*line) || *line == '_')) line++;
    if (L->nmac >= 64) return;
    Macro *m = &L->mac[L->nmac++];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%.*s", (int)(line - nm), nm);
    m->nparams = -1;
    if (line < end && *line == '(') {
        m->nparams = 0; line++;
        while (line < end && *line != ')') {
            while (line < end && (isspace((unsigned char)*line) || *line == ',')) line++;
            const char *ps = line;
            while (line < end && (isalnum((unsigned char)*line) || *line == '_')) line++;
            if (line > ps && m->nparams < 8) snprintf(m->params[m->nparams++], 64, "%.*s", (int)(line - ps), ps);
            while (line < end && isspace((unsigned char)*line)) line++;
        }
        line++;
    }
    tokenize(line, end, &t, &n, &cap);
    m->body = t; m->nbody = n;
}
static void preprocess(Lex *L, const char *src, uint32_t len) {
    const char *p = src, *end = src + len;
    Tok *raw = NULL; int nraw = 0, rcap = 0;
    while (p < end) {
        const char *ls = p;
        while (p < end && *p != '\n') {
            if (*p == '\\' && p + 1 < end && p[1] == '\n') p += 2; else p++;
        }
        const char *le = p; if (p < end) p++;
        const char *q = ls;
        while (q < le && isspace((unsigned char)*q)) q++;
        if (q < le && *q == '#') {
            q++;
            while (q < le && isspace((unsigned char)*q)) q++;
            if (!strncmp(q, "define", 6)) {
                /* junta continuações de linha */
                char *tmp = malloc((size_t)(le - q) + 1); size_t k = 0;
                for (const char *r = q + 6; r < le; r++) { if (*r == '\\' && r + 1 < le && r[1] == '\n') { r++; continue; } tmp[k++] = *r; }
                define(L, tmp, tmp + k);
                free(tmp);
            }
            continue; /* outras diretivas são ignoradas */
        }
        tokenize(ls, le, &raw, &nraw, &rcap);
    }
    expand(L, raw, nraw, &L->t, &L->n, &L->cap, 0);
    free(raw);
}

/* ---------- gerador de bytecode ---------- */
enum { R_TEMP = 0, R_INPUT = 1, R_CONST = 2, R_TEXTURE = 3, R_RASTOUT = 4, R_ATTROUT = 5, R_TEXCRDOUT = 6,
       R_COLOROUT = 8, R_SAMPLER = 10 };
enum { OP_MOV = 1, OP_ADD = 2, OP_SUB = 3, OP_MAD = 4, OP_MUL = 5, OP_RCP = 6, OP_DP3 = 8, OP_DP4 = 9,
       OP_MIN = 10, OP_MAX = 11, OP_LRP = 18, OP_DCL = 31, OP_TEX = 66, OP_DEF = 81 };

typedef struct { int type, idx; uint8_t swz[4]; int neg; int n; } Val; /* n = componentes */

typedef struct { char name[64]; int kind; /* 0 var, 1 const reg, 2 sampler, 3 struct param */
                 Val v; int n; int arr; char stype[64]; int is_out; char sem[32]; int bound; } Sym;
typedef struct { char name[64]; char fname[16][64]; char fsem[16][32]; int fn[16]; int nf; } Struct;

typedef struct {
    Lex *L;
    int ps, major, minor;
    uint32_t *code; int ncode, cap;
    uint32_t *head; int nhead, hcap;  /* dcl/def ficam antes das instruções */
    Sym sym[128]; int nsym;
    Struct st[8]; int nst;
    int temp_used[32], nvar_temps;
    int next_def, next_in;
    char ret_sem[32]; int ret_n; char ret_struct[64];
    int out_temp[16]; char out_sem[16][32]; int nout;
} Gen;

static void emitw(uint32_t **b, int *n, int *cap, uint32_t w) {
    if (*n == *cap) { *cap = *cap ? *cap * 2 : 256; *b = realloc(*b, (size_t)*cap * 4); }
    (*b)[(*n)++] = w;
}
static uint32_t reg_bits(int type, int idx) {
    return 0x80000000u | (uint32_t)(type & 7) << 28 | (uint32_t)((type >> 3) & 3) << 11 | (uint32_t)idx;
}
static uint32_t dst_tok(int type, int idx, int mask) { return reg_bits(type, idx) | (uint32_t)mask << 16; }
static uint32_t src_tok(Val v) {
    uint32_t s = 0;
    for (int i = 0; i < 4; i++) s |= (uint32_t)(v.swz[i] & 3) << (2 * i);
    return reg_bits(v.type, v.idx) | s << 16 | (v.neg ? 1u << 24 : 0);
}
static uint32_t op_tok(Gen *g, int op, int nparams) {
    return (uint32_t)op | (g->major >= 2 ? (uint32_t)nparams << 24 : 0);
}
static void ins(Gen *g, int op, uint32_t dst, int ns, Val *s) {
    emitw(&g->code, &g->ncode, &g->cap, op_tok(g, op, 1 + ns));
    emitw(&g->code, &g->ncode, &g->cap, dst);
    for (int i = 0; i < ns; i++) emitw(&g->code, &g->ncode, &g->cap, src_tok(s[i]));
}
static Val mkval(int type, int idx, int n) {
    Val v = { type, idx, {0, 1, 2, 3}, 0, n };
    if (n == 1) v.swz[1] = v.swz[2] = v.swz[3] = 0;
    return v;
}
static int alloc_temp(Gen *g) {
    for (int i = 0; i < 32; i++) if (!g->temp_used[i]) { g->temp_used[i] = 1; return i; }
    fail(g->L, "registradores temporários esgotados");
    return 0;
}
static Val new_temp(Gen *g, int n) { return mkval(R_TEMP, alloc_temp(g), n); }
static Val def_const(Gen *g, float a, float b, float c, float d) {
    int r = g->next_def--;
    emitw(&g->head, &g->nhead, &g->hcap, op_tok(g, OP_DEF, 5));
    emitw(&g->head, &g->nhead, &g->hcap, dst_tok(R_CONST, r, 0xF));
    float f[4] = { a, b, c, d };
    for (int i = 0; i < 4; i++) { uint32_t w; memcpy(&w, &f[i], 4); emitw(&g->head, &g->nhead, &g->hcap, w); }
    return mkval(R_CONST, r, 4);
}
static void dcl(Gen *g, uint32_t usage_tok, uint32_t dst) {
    emitw(&g->head, &g->nhead, &g->hcap, op_tok(g, OP_DCL, 2));
    emitw(&g->head, &g->nhead, &g->hcap, usage_tok);
    emitw(&g->head, &g->nhead, &g->hcap, dst);
}

/* ---------- parser ---------- */
static const char *peek(Gen *g) { Lex *L = g->L; return L->pos < L->n ? L->t[L->pos].s : ""; }
static const char *next(Gen *g) { Lex *L = g->L; return L->pos < L->n ? L->t[L->pos++].s : ""; }
static int accept(Gen *g, const char *s) { if (!strcmp(peek(g), s)) { g->L->pos++; return 1; } return 0; }
static void expect(Gen *g, const char *s) { if (!accept(g, s)) fail(g->L, "esperado '%s' e veio '%s'", s, peek(g)); }

static int type_n(const char *t) {
    if (!strcmp(t, "float") || !strcmp(t, "half") || !strcmp(t, "int")) return 1;
    if (!strncmp(t, "float", 5) || !strncmp(t, "half", 4)) {
        int n = t[strlen(t) - 1] - '0';
        return n >= 1 && n <= 4 ? n : 0;
    }
    return 0;
}
static Struct *find_struct(Gen *g, const char *s) {
    for (int i = 0; i < g->nst; i++) if (!strcmp(g->st[i].name, s)) return &g->st[i];
    return NULL;
}
static Sym *find_sym(Gen *g, const char *s) {
    for (int i = g->nsym - 1; i >= 0; i--) if (!strcmp(g->sym[i].name, s)) return &g->sym[i];
    return NULL;
}
static Sym *add_sym(Gen *g, const char *name) {
    if (g->nsym >= 128) { fail(g->L, "símbolos demais"); return &g->sym[0]; }
    Sym *s = &g->sym[g->nsym++];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    return s;
}

/* semântica -> registrador */
static int sem_parse(const char *sem, char *base, int *idx) {
    int k = 0;
    while (sem[k] && !isdigit((unsigned char)sem[k])) { base[k] = (char)toupper((unsigned char)sem[k]); k++; }
    base[k] = 0;
    *idx = sem[k] ? atoi(sem + k) : 0;
    return 1;
}
static Val input_reg(Gen *g, const char *sem, int n) {
    char b[32]; int i; sem_parse(sem, b, &i);
    if (g->ps && g->major < 3) {
        if (!strcmp(b, "TEXCOORD")) { dcl(g, 0x80000000u, dst_tok(R_TEXTURE, i, 0xF)); return mkval(R_TEXTURE, i, n); }
        if (!strcmp(b, "COLOR")) { dcl(g, 0x80000000u, dst_tok(R_INPUT, i, 0xF)); return mkval(R_INPUT, i, n); }
        fail(g->L, "entrada de pixel shader não suportada: %s", sem);
        return mkval(R_INPUT, 0, n);
    }
    uint32_t usage = 0;
    if (!strcmp(b, "POSITION")) usage = 0;
    else if (!strcmp(b, "BLENDWEIGHT")) usage = 1;
    else if (!strcmp(b, "BLENDINDICES")) usage = 2;
    else if (!strcmp(b, "NORMAL")) usage = 3;
    else if (!strcmp(b, "TEXCOORD")) usage = 5;
    else if (!strcmp(b, "TANGENT")) usage = 6;
    else if (!strcmp(b, "COLOR")) usage = 10;
    else fail(g->L, "semântica não suportada: %s", sem);
    int r = g->next_in++;
    dcl(g, 0x80000000u | usage | (uint32_t)i << 16, dst_tok(R_INPUT, r, 0xF));
    return mkval(R_INPUT, r, n);
}
/* saída: grava num temporário e copia para o registrador no fim */
static Val output_temp(Gen *g, const char *sem, int n) {
    if (g->nout >= 16) { fail(g->L, "saídas demais"); return mkval(R_TEMP, 0, n); }
    int t = alloc_temp(g);
    g->out_temp[g->nout] = t;
    snprintf(g->out_sem[g->nout], 32, "%s", sem);
    g->nout++;
    /* valor inicial definido: (0,0,0,1) */
    Val z = def_const(g, 0, 0, 0, 1);
    ins(g, OP_MOV, dst_tok(R_TEMP, t, 0xF), 1, &z);
    return mkval(R_TEMP, t, n);
}
static void finish_outputs(Gen *g) {
    for (int k = 0; k < g->nout; k++) {
        char b[32]; int i; sem_parse(g->out_sem[k], b, &i);
        Val v = mkval(R_TEMP, g->out_temp[k], 4);
        uint32_t d;
        if (g->ps) {
            if (!strcmp(b, "COLOR")) d = dst_tok(R_COLOROUT, i, 0xF);
            else if (!strcmp(b, "DEPTH")) d = dst_tok(9, 0, 1);
            else { fail(g->L, "saída de pixel shader não suportada: %s", g->out_sem[k]); return; }
        } else if (g->major >= 3) {
            fail(g->L, "vs_3_0 não suportado"); return;
        } else {
            if (!strcmp(b, "POSITION")) d = dst_tok(R_RASTOUT, 0, 0xF);
            else if (!strcmp(b, "COLOR")) d = dst_tok(R_ATTROUT, i, 0xF);
            else if (!strcmp(b, "TEXCOORD")) d = dst_tok(R_TEXCRDOUT, i, 0xF);
            else if (!strcmp(b, "PSIZE")) d = dst_tok(R_RASTOUT, 2, 1);
            else if (!strcmp(b, "FOG")) d = dst_tok(R_RASTOUT, 1, 1);
            else { fail(g->L, "saída de vertex shader não suportada: %s", g->out_sem[k]); return; }
        }
        ins(g, OP_MOV, d, 1, &v);
    }
}

static Val expr(Gen *g);
static void free_scratch(Gen *g, Val v) {
    if (v.type != R_TEMP) return;
    for (int i = 0; i < g->nsym; i++) if (g->sym[i].kind == 0 && g->sym[i].v.type == R_TEMP && g->sym[i].v.idx == v.idx) return;
    for (int i = 0; i < g->nout; i++) if (g->out_temp[i] == v.idx) return;
    g->temp_used[v.idx] = 0;
}
static int swz_comp(char ch) {
    switch (ch) { case 'x': case 'r': return 0; case 'y': case 'g': return 1; case 'z': case 'b': return 2; case 'w': case 'a': return 3; }
    return -1;
}
static Val apply_swizzle(Gen *g, Val v, const char *s) {
    Val r = v; int n = (int)strlen(s);
    if (n < 1 || n > 4) { fail(g->L, "swizzle inválido .%s", s); return v; }
    for (int i = 0; i < 4; i++) {
        int c = swz_comp(s[i < n ? i : n - 1]);
        if (c < 0) { fail(g->L, "swizzle inválido .%s", s); return v; }
        r.swz[i] = v.swz[c];
    }
    r.n = n;
    return r;
}
static Val binop(Gen *g, int op, Val a, Val b) {
    int n = a.n > b.n ? a.n : b.n;
    Val d = new_temp(g, n);
    Val s[2] = { a, b };
    ins(g, op, dst_tok(R_TEMP, d.idx, 0xF), 2, s);
    free_scratch(g, a); free_scratch(g, b);
    d.n = n;
    return d;
}
static float parse_num(const char *s) { return (float)strtod(s, NULL); }

static Val call(Gen *g, const char *fn) {
    Val a[4]; int na = 0;
    expect(g, "(");
    if (!accept(g, ")")) {
        do { if (na < 4) a[na++] = expr(g); else expr(g); } while (accept(g, ","));
        expect(g, ")");
    }
    int tn = type_n(fn);
    if (tn) { /* construtor floatN(...) */
        int all_lit = 1;
        (void)all_lit;
        Val d = new_temp(g, tn);
        int comp = 0;
        for (int i = 0; i < na && comp < 4; i++) {
            int mask = 0;
            Val src = a[i];
            Val sh = src;
            for (int k = 0; k < src.n && comp < 4; k++, comp++) { mask |= 1 << comp; sh.swz[comp] = src.swz[k]; }
            for (int k = 0; k < 4; k++) if (!(mask >> k & 1)) sh.swz[k] = sh.swz[0];
            if (src.n == 1) for (int k = 0; k < 4; k++) sh.swz[k] = src.swz[0];
            ins(g, OP_MOV, dst_tok(R_TEMP, d.idx, mask), 1, &sh);
            free_scratch(g, src);
        }
        return d;
    }
    if (!strcmp(fn, "dot") && na == 2) {
        int n = a[0].n < a[1].n ? a[0].n : a[1].n;
        Val d = new_temp(g, 1);
        if (n >= 3) ins(g, n == 4 ? OP_DP4 : OP_DP3, dst_tok(R_TEMP, d.idx, 0xF), 2, a);
        else {
            ins(g, OP_MUL, dst_tok(R_TEMP, d.idx, 0xF), 2, a);
            Val x = d, y = d;
            for (int k = 0; k < 4; k++) { x.swz[k] = 0; y.swz[k] = 1; }
            Val s[2] = { x, y };
            if (n == 2) ins(g, OP_ADD, dst_tok(R_TEMP, d.idx, 0xF), 2, s);
        }
        free_scratch(g, a[0]); free_scratch(g, a[1]);
        d = mkval(R_TEMP, d.idx, 1);
        return d;
    }
    if (!strcmp(fn, "lerp") && na == 3) {
        int n = a[0].n > a[1].n ? a[0].n : a[1].n;
        Val d = new_temp(g, n);
        if (g->ps) {
            Val s[3] = { a[2], a[1], a[0] };
            ins(g, OP_LRP, dst_tok(R_TEMP, d.idx, 0xF), 3, s);
        } else {
            Val nb = a[0]; nb.neg = !nb.neg;
            Val s1[2] = { a[1], nb };
            ins(g, OP_ADD, dst_tok(R_TEMP, d.idx, 0xF), 2, s1);
            Val s2[3] = { a[2], d, a[0] };
            ins(g, OP_MAD, dst_tok(R_TEMP, d.idx, 0xF), 3, s2);
        }
        for (int k = 0; k < 3; k++) free_scratch(g, a[k]);
        d.n = n;
        return d;
    }
    if ((!strcmp(fn, "tex2D") || !strcmp(fn, "tex2Dproj") || !strcmp(fn, "texCUBE")) && na == 2) {
        Val d = new_temp(g, 4);
        Val s[2] = { a[1], a[0] };
        emitw(&g->code, &g->ncode, &g->cap, op_tok(g, OP_TEX, 3) | (!strcmp(fn, "tex2Dproj") ? 1u << 16 : 0));
        emitw(&g->code, &g->ncode, &g->cap, dst_tok(R_TEMP, d.idx, 0xF));
        Val coord = s[0];
        if (coord.n < 4) { coord = mkval(coord.type, coord.idx, 4); memcpy(coord.swz, s[0].swz, 4); }
        emitw(&g->code, &g->ncode, &g->cap, src_tok(coord));
        emitw(&g->code, &g->ncode, &g->cap, src_tok(mkval(R_SAMPLER, a[0].idx, 4)));
        free_scratch(g, a[1]);
        return d;
    }
    if (!strcmp(fn, "saturate") && na == 1) {
        Val d = new_temp(g, a[0].n);
        ins(g, OP_MOV, dst_tok(R_TEMP, d.idx, 0xF) | 0x00100000u, 1, a);
        free_scratch(g, a[0]);
        return d;
    }
    if ((!strcmp(fn, "min") || !strcmp(fn, "max")) && na == 2)
        return binop(g, fn[1] == 'i' ? OP_MIN : OP_MAX, a[0], a[1]);
    if (!strcmp(fn, "mul") && na == 2) return binop(g, OP_MUL, a[0], a[1]);
    fail(g->L, "função não suportada: %s", fn);
    return a[0];
}

static Val primary(Gen *g) {
    const char *t = next(g);
    Val v = mkval(R_CONST, 0, 4);
    if (!strcmp(t, "(")) { v = expr(g); expect(g, ")"); }
    else if (!strcmp(t, "-")) {
        v = primary(g);
        v.neg = !v.neg;
        return v;
    } else if (isdigit((unsigned char)t[0]) || t[0] == '.') {
        float f = parse_num(t);
        v = def_const(g, f, f, f, f); v.n = 1;
        for (int k = 0; k < 4; k++) v.swz[k] = 0;
    } else if (!strcmp(peek(g), "(")) {
        char fn[64]; snprintf(fn, sizeof fn, "%s", t);
        v = call(g, fn);
    } else {
        Sym *s = find_sym(g, t);
        if (!s) { fail(g->L, "nome desconhecido: %s", t); return v; }
        if (s->kind == 3) { /* struct de entrada: In.campo */
            expect(g, ".");
            const char *f = next(g);
            char full[140]; snprintf(full, sizeof full, "%s.%s", t, f);
            Sym *fs = find_sym(g, full);
            if (!fs) { fail(g->L, "campo desconhecido: %s", full); return v; }
            v = fs->v;
        } else {
            v = s->v;
            if (s->arr && accept(g, "[")) {
                const char *ix = next(g);
                v.idx += atoi(ix);
                expect(g, "]");
            }
        }
    }
    while (accept(g, ".")) v = apply_swizzle(g, v, next(g));
    return v;
}
static Val term(Gen *g) {
    Val v = primary(g);
    for (;;) {
        if (accept(g, "*")) v = binop(g, OP_MUL, v, primary(g));
        else if (accept(g, "/")) {
            Val b = primary(g);
            Val r = new_temp(g, 1);
            ins(g, OP_RCP, dst_tok(R_TEMP, r.idx, 0xF), 1, &b);
            free_scratch(g, b);
            v = binop(g, OP_MUL, v, r);
        } else return v;
    }
}
static Val expr(Gen *g) {
    Val v = term(g);
    for (;;) {
        if (accept(g, "+")) v = binop(g, OP_ADD, v, term(g));
        else if (accept(g, "-")) { Val b = term(g); b.neg = !b.neg; v = binop(g, OP_ADD, v, b); }
        else return v;
    }
}

/* grava `val` em `dst` com máscara: componente k da máscara recebe val[k] */
static void store(Gen *g, Val dst, const char *mask_s, Val val) {
    int comps[4] = {0, 1, 2, 3}, nc = 0;
    if (mask_s) { for (int i = 0; mask_s[i] && nc < 4; i++) comps[nc++] = swz_comp(mask_s[i]); }
    else for (int i = 0; i < 4; i++) comps[nc++] = i;
    int mask = 0;
    Val s = val;
    for (int k = 0; k < nc; k++) { mask |= 1 << comps[k]; s.swz[comps[k]] = val.swz[val.n == 1 ? 0 : (k < 4 ? k : 3)]; }
    for (int k = 0; k < 4; k++) if (!(mask >> k & 1)) s.swz[k] = s.swz[comps[0]];
    ins(g, OP_MOV, dst_tok(R_TEMP, dst.idx, mask), 1, &s);
}
/* variável que ainda aponta para registrador de entrada/constante vira temporário */
static void make_writable(Gen *g, Sym *s) {
    if (s->v.type == R_TEMP) return;
    Val src = mkval(s->v.type, s->v.idx, 4);
    Val t = new_temp(g, s->n);
    ins(g, OP_MOV, dst_tok(R_TEMP, t.idx, 0xF), 1, &src);
    s->v = t; s->kind = 0;
}

static void statement(Gen *g) {
    if (accept(g, ";")) return;
    if (accept(g, "return")) {
        if (g->ret_struct[0]) {
            /* devolve struct: copia campo a campo para as saídas */
            char sname[64]; snprintf(sname, sizeof sname, "%s", next(g));
            expect(g, ";");
            Struct *st = find_struct(g, g->ret_struct);
            for (int f = 0; st && f < st->nf; f++) {
                char full[140]; snprintf(full, sizeof full, "%s.%s", sname, st->fname[f]);
                Sym *fs = find_sym(g, full);
                if (!fs) { fail(g->L, "campo desconhecido: %s", full); return; }
                Val o = output_temp(g, st->fsem[f], st->fn[f]);
                store(g, o, NULL, fs->v);
            }
            return;
        }
        Val v = expr(g);
        expect(g, ";");
        {
        } else {
            Val o = output_temp(g, g->ret_sem, g->ret_n);
            store(g, o, NULL, v);
        }
        free_scratch(g, v);
        return;
    }
    accept(g, "const"); accept(g, "static");
    int tn = type_n(peek(g));
    if (tn) {
        next(g);
        char name[64]; snprintf(name, sizeof name, "%s", next(g));
        Sym *s = add_sym(g, name);
        s->kind = 0; s->n = tn;
        if (accept(g, "=")) {
            if (accept(g, "{")) {
                float f[4] = {0, 0, 0, 0}; int k = 0;
                do { int neg = accept(g, "-"); float x = parse_num(next(g)); if (k < 4) f[k++] = neg ? -x : x; } while (accept(g, ","));
                expect(g, "}");
                s->v = def_const(g, f[0], f[1], f[2], f[3]); s->v.n = tn;
                s->kind = 1; /* constante: só leitura até alguém escrever */
            } else {
                Val v = expr(g);
                s->v = new_temp(g, tn);
                store(g, s->v, NULL, v);
                free_scratch(g, v);
            }
        } else s->v = new_temp(g, tn);
        expect(g, ";");
        return;
    }
    /* atribuição */
    const char *nm = next(g);
    Sym *s = find_sym(g, nm);
    if (!s) { fail(g->L, "variável desconhecida: %s", nm); return; }
    char mask[8] = {0}; int has_mask = 0;
    if (accept(g, ".")) { snprintf(mask, sizeof mask, "%s", next(g)); has_mask = 1; }
    const char *op = next(g);
    Val v = expr(g);
    expect(g, ";");
    if (s->kind != 0 || s->v.type != R_TEMP) make_writable(g, s);
    Val cur = s->v;
    if (has_mask) { /* lê só os componentes da máscara */
        Val c2 = cur;
        for (int i = 0; i < 4 && mask[i]; i++) c2.swz[i] = (uint8_t)swz_comp(mask[i]);
        c2.n = (int)strlen(mask);
        cur = c2;
    }
    if (!strcmp(op, "+=")) v = binop(g, OP_ADD, cur, v);
    else if (!strcmp(op, "*=")) v = binop(g, OP_MUL, cur, v);
    else if (!strcmp(op, "-=")) { v.neg = !v.neg; v = binop(g, OP_ADD, cur, v); }
    else if (strcmp(op, "=")) { fail(g->L, "operador não suportado: %s", op); return; }
    store(g, s->v, has_mask ? mask : NULL, v);
    free_scratch(g, v);
}

static void parse_semantic(Gen *g, char *sem) {
    sem[0] = 0;
    if (accept(g, ":")) snprintf(sem, 32, "%s", next(g));
}
static int parse_register(Gen *g, char *kind) {
    /* : register(c4) */
    expect(g, "register"); expect(g, "(");
    const char *r = next(g);
    *kind = r[0];
    int idx = atoi(r + 1);
    expect(g, ")");
    return idx;
}

static void function(Gen *g, const char *rtype) {
    expect(g, "(");
    if (find_struct(g, rtype)) snprintf(g->ret_struct, sizeof g->ret_struct, "%s", rtype);
    g->ret_n = type_n(rtype);
    while (!accept(g, ")")) {
        int is_out = accept(g, "out"); accept(g, "in"); accept(g, "uniform");
        char ty[64]; snprintf(ty, sizeof ty, "%s", next(g));
        char name[64]; snprintf(name, sizeof name, "%s", next(g));
        char sem[32]; parse_semantic(g, sem);
        Struct *st = find_struct(g, ty);
        if (st) {
            Sym *s = add_sym(g, name); s->kind = 3;
            for (int f = 0; f < st->nf; f++) {
                char full[140]; snprintf(full, sizeof full, "%s.%s", name, st->fname[f]);
                Sym *fs = add_sym(g, full); fs->kind = 1; fs->n = st->fn[f];
                fs->v = input_reg(g, st->fsem[f], st->fn[f]);
            }
        } else {
            Sym *s = add_sym(g, name);
            s->n = type_n(ty);
            if (is_out) { s->kind = 0; s->v = output_temp(g, sem, s->n); }
            else { s->kind = 1; s->v = input_reg(g, sem, s->n); }
        }
        accept(g, ",");
        if (g->L->failed) return;
    }
    parse_semantic(g, g->ret_sem);
    expect(g, "{");
    while (!accept(g, "}") && !g->L->failed && g->L->pos < g->L->n) statement(g);
}

static void top_level(Gen *g, const char *entry) {
    while (g->L->pos < g->L->n && !g->L->failed) {
        accept(g, "static"); accept(g, "uniform"); accept(g, "const");
        if (accept(g, "struct")) {
            Struct *st = &g->st[g->nst < 8 ? g->nst++ : 7];
            memset(st, 0, sizeof *st);
            snprintf(st->name, sizeof st->name, "%s", next(g));
            expect(g, "{");
            while (!accept(g, "}") && !g->L->failed) {
                char ty[64]; snprintf(ty, sizeof ty, "%s", next(g));
                if (st->nf < 16) {
                    st->fn[st->nf] = type_n(ty);
                    snprintf(st->fname[st->nf], 64, "%s", next(g));
                    parse_semantic(g, st->fsem[st->nf]);
                    st->nf++;
                }
                expect(g, ";");
            }
            accept(g, ";");
            continue;
        }
        char ty[64]; snprintf(ty, sizeof ty, "%s", next(g));
        char name[64]; snprintf(name, sizeof name, "%s", next(g));
        if (!strcmp(peek(g), "(")) {
            if (!strcmp(name, entry)) { function(g, ty); return; }
            /* outra função: pula o corpo */
            int lvl = 0;
            while (g->L->pos < g->L->n) { const char *t = next(g); if (!strcmp(t, "{")) lvl++; if (!strcmp(t, "}") && !--lvl) break; }
            continue;
        }
        int arr = 0;
        if (accept(g, "[")) { arr = atoi(next(g)); expect(g, "]"); }
        if (!strcmp(ty, "sampler") || !strncmp(ty, "sampler", 7) || !strcmp(ty, "texture")) {
            Sym *s = add_sym(g, name); s->kind = 2;
            char k = 's'; int idx = 0;
            if (accept(g, ":")) idx = parse_register(g, &k);
            s->v = mkval(R_SAMPLER, idx, 4);
            if (g->ps) dcl(g, 0x80000000u | 2u << 27, dst_tok(R_SAMPLER, idx, 0xF));
            while (!accept(g, ";") && g->L->pos < g->L->n) next(g);
            continue;
        }
        int n = type_n(ty);
        if (!strcmp(ty, "float4x4") || !strcmp(ty, "matrix")) { n = 4; arr = arr ? arr * 4 : 4; }
        Sym *s = add_sym(g, name); s->kind = 1; s->n = n; s->arr = arr;
        char k = 'c'; int idx = 0;
        if (accept(g, ":")) idx = parse_register(g, &k);
        s->v = mkval(R_CONST, idx, n);
        if (accept(g, "=")) while (strcmp(peek(g), ";") && g->L->pos < g->L->n) next(g);
        expect(g, ";");
    }
}

uint32_t hlsl_compile(const char *src, uint32_t len, const char *entry, const char *profile, uint32_t defines,
                      uint32_t *out_code, uint32_t *out_size, char *err, size_t errn) {
    Lex L; memset(&L, 0, sizeof L);
    L.err = err; L.errn = errn; err[0] = 0;
    for (uint32_t d = defines; d && RD32(d); d += 8) {
        char line[512];
        snprintf(line, sizeof line, "%s %s", STR(RD32(d)), RD32(d + 4) ? STR(RD32(d + 4)) : "");
        define(&L, line, line + strlen(line));
    }
    preprocess(&L, src, len);
    Gen *g = calloc(1, sizeof *g);
    g->L = &L;
    g->ps = profile[0] == 'p';
    g->major = profile[3] - '0';
    g->minor = profile[5] - '0';
    g->next_def = g->ps ? (g->major >= 3 ? 223 : 31) : 95;
    top_level(g, entry);
    if (!L.failed && !g->nout) fail(&L, "função %s não encontrada ou sem saída", entry);
    if (!L.failed) finish_outputs(g);
    uint32_t r = 1;
    if (!L.failed) {
        uint32_t n = 1 + (uint32_t)g->nhead + (uint32_t)g->ncode + 1;
        uint32_t buf = rt_malloc(4 * n);
        uint32_t ver = (g->ps ? 0xFFFF0000u : 0xFFFE0000u) | (uint32_t)g->major << 8 | (uint32_t)g->minor;
        WR32(buf, ver);
        memcpy(M + buf + 4, g->head, 4u * (uint32_t)g->nhead);
        memcpy(M + buf + 4 + 4u * (uint32_t)g->nhead, g->code, 4u * (uint32_t)g->ncode);
        WR32(buf + 4 * (n - 1), 0x0000FFFFu);
        *out_code = buf; *out_size = 4 * n;
        r = 0;
    }
    for (int i = 0; i < L.nmac; i++) free(L.mac[i].body);
    free(L.t); free(g->code); free(g->head); free(g);
    return r;
}
