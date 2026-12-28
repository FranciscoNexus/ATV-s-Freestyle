/* Ajustes nas telas Flash (Scaleform .gfx) do jogo, feitos no aparelho a
   partir dos arquivos do próprio usuário. Nada do jogo vai no APK: o arquivo
   original é lido, alterado em memória e gravado num cache na pasta de dados.

   Prompt_Bar.gfx: a versão de PC mostra o nome da tecla ("Enter") num campo
   de texto icon_mc. O mesmo arquivo traz a imagem "circle_buttons" (os botões
   A/B/X/Y e ✕/○/□/△ originais) que o PC não usa. Aqui criamos um clipe, art_mc,
   com um quadro vazio ("PC") e um para cada botão, rotulado Xenon_A.. /
   PS3_Cross.., colocado no mesmo lugar do campo de texto, que continua lá. Cada
   quadro mostra ou esconde o campo. As funções InitXenon / InitPS3 do arquivo
   passam a escolher o quadro de art_mc, e InitPC, vazia no original, a mandar
   para o quadro "PC": assim o estilo troca nos três sentidos com a barra aberta. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "diag.h"

typedef struct { uint8_t *b; size_t n, cap; } Buf;
static void bput(Buf *o, const void *p, size_t n) {
    if (o->n + n > o->cap) { o->cap = (o->n + n) * 2 + 256; o->b = realloc(o->b, o->cap); }
    memcpy(o->b + o->n, p, n); o->n += n;
}
static void b8(Buf *o, unsigned v) { uint8_t c = v; bput(o, &c, 1); }
static void b16(Buf *o, unsigned v) { b8(o, v & 255); b8(o, v >> 8); }
static void b32(Buf *o, uint32_t v) { b16(o, v & 0xffff); b16(o, v >> 16); }
static void btag(Buf *o, int code, const Buf *body) {
    if (body->n < 63) b16(o, (code << 6) | body->n);
    else { b16(o, (code << 6) | 63); b32(o, body->n); }
    bput(o, body->b, body->n);
}

/* escritor de bits (SWF é MSB primeiro) */
typedef struct { Buf *o; uint32_t acc; int nb; } BW;
static void bw(BW *w, uint32_t v, int n) {
    for (int i = n - 1; i >= 0; i--) {
        w->acc = (w->acc << 1) | ((v >> i) & 1);
        if (++w->nb == 8) { b8(w->o, w->acc); w->acc = 0; w->nb = 0; }
    }
}
static void bwflush(BW *w) { while (w->nb) bw(w, 0, 1); }

typedef struct { const uint8_t *b; size_t pos, end; int code; size_t body, len, hdr; } Tag;
static int next_tag(Tag *t) {
    if (t->pos + 2 > t->end) return 0;
    unsigned h = t->b[t->pos] | (t->b[t->pos + 1] << 8);
    t->code = h >> 6; t->len = h & 63; t->hdr = t->pos; t->body = t->pos + 2;
    if (t->len == 63) { const uint8_t *q = t->b + t->body; t->len = q[0] | q[1] << 8 | q[2] << 16 | (uint32_t)q[3] << 24; t->body += 4; }
    if (t->body + t->len > t->end) return 0;
    t->pos = t->body + t->len;
    return 1;
}

/* forma 32x32 px preenchida com a célula (cx,cy) da imagem 128x64 */
static void shape_cell(Buf *o, int id, int bmp, int cx, int cy) {
    Buf s = {0}; BW w = { &s, 0, 0 };
    b16(&s, id);
    bw(&w, 11, 5); bw(&w, 0, 11); bw(&w, 640, 11); bw(&w, 0, 11); bw(&w, 640, 11); bwflush(&w);
    b8(&s, 1); b8(&s, 0x41); b16(&s, bmp);
    bw(&w, 1, 1); bw(&w, 22, 5); bw(&w, 20 << 16, 22); bw(&w, 20 << 16, 22);
    bw(&w, 0, 1);
    bw(&w, 13, 5); bw(&w, (uint32_t)(-cx * 640) & 0x1fff, 13); bw(&w, (uint32_t)(-cy * 640) & 0x1fff, 13);
    bwflush(&w);
    b8(&s, 0);              /* sem linhas */
    bw(&w, 1, 4); bw(&w, 0, 4);
    bw(&w, 0, 1); bw(&w, 0, 1); bw(&w, 0, 1); bw(&w, 0, 1); bw(&w, 1, 1); bw(&w, 1, 1);
    bw(&w, 1, 5); bw(&w, 0, 1); bw(&w, 0, 1);
    bw(&w, 1, 1);           /* estilo de preenchimento 0 = 1 */
    static const int ed[4][2] = { {640, 0}, {0, 640}, {-640, 0}, {0, -640} };
    for (int i = 0; i < 4; i++) {
        bw(&w, 1, 1); bw(&w, 1, 1); bw(&w, 9, 4); bw(&w, 0, 1);
        if (ed[i][1] == 0) { bw(&w, 0, 1); bw(&w, (uint32_t)ed[i][0] & 0x7ff, 11); }
        else { bw(&w, 1, 1); bw(&w, (uint32_t)ed[i][1] & 0x7ff, 11); }
    }
    bw(&w, 0, 6); bwflush(&w);
    btag(o, 2, &s); free(s.b);
}

static void tag_str(Buf *o, int code, const char *str) { Buf s = {0}; bput(&s, str, strlen(str) + 1); btag(o, code, &s); free(s.b); }

/* DoAction da barra: a tabela de textos (0x88) ganha "art_mc" e "PC" no fim;
   InitXenon e InitPS3 trocam icon_mc por art_mc; InitPC (sem código no original)
   recebe uma cópia de InitXenon com todos os rótulos trocados por "PC". */
static int fn_head(const uint8_t *b, size_t p, size_t end, size_t *cs, size_t *body) {
    if (p + 3 > end || (b[p] != 0x9b && b[p] != 0x8e)) return 0;
    size_t l = b[p + 1] | b[p + 2] << 8;
    if (p + 3 + l > end || l < 5 || !memchr(b + p + 3, 0, l)) return 0;
    *cs = p + 3 + l - 2;            /* os 2 últimos bytes do cabeçalho: tamanho do código */
    *body = p + 3 + l;
    return *body + (b[*cs] | b[*cs + 1] << 8) <= end;
}
/* as funções da barra não têm nome no cabeçalho: ele vem no push logo antes
   (push "InitPC"; function() {...}). Devolve o último texto de um push, ou "" */
static const char *push_last(const uint8_t *b, size_t p, char *const *pool, int np) {
    if (b[p] != 0x96) return "";
    size_t q = p + 3, e = q + (b[p + 1] | b[p + 2] << 8); const char *r = "";
    while (q < e) {
        int t = b[q++]; r = "";
        if (t == 8) { r = b[q] < np ? pool[b[q]] : ""; q++; }
        else if (t == 0) { r = (const char *)b + q; q += strlen(r) + 1; }
        else if (t == 1 || t == 7) q += 4;
        else if (t == 4 || t == 5) q += 1;
        else if (t == 6) q += 8;
        else if (t == 9) q += 2;
    }
    return r;
}
/* copia um trecho de código trocando índices da tabela (push tipo 8): devolve as trocas */
static int copy_code(const uint8_t *b, size_t p, size_t end, Buf *o, int from, int to, const uint8_t *lbl, int lblto) {
    int hits = 0; size_t base = o->n, p0 = p;
    bput(o, b + p, end - p);
    while (p < end) {
        int op = b[p]; size_t l = op >= 0x80 ? 3 + (b[p + 1] | b[p + 2] << 8) : 1;
        if (p + l > end) return -1;
        if (op == 0x96) for (size_t q = p + 3; q < p + l; ) {
            int t = b[q++];
            if (t == 8) {
                uint8_t *d = o->b + base + (q - p0);
                if (b[q] == from) { *d = to; hits++; }
                else if (lbl && lbl[b[q]]) *d = lblto;
                q++;
            }
            else if (t == 0) q += strlen((const char *)b + q) + 1;
            else if (t == 1 || t == 7) q += 4;
            else if (t == 4 || t == 5) q += 1;
            else if (t == 6) q += 8;
            else if (t == 9) q += 2;
            else if (t != 2 && t != 3) return -1;
        }
        p += l;
    }
    return hits;
}
static int patch_prompt_actions(const uint8_t *b, size_t len, Buf *out) {
    if (len < 5 || b[0] != 0x88) return 0;
    size_t pl = b[1] | b[2] << 8, q = 5, pe = 3 + pl; int np = b[3] | b[4] << 8, icon = -1;
    if (pe > len || np > 253) return 0;
    uint8_t xen[256] = {0}; char *pool[256];
    for (int i = 0; i < np; i++) {
        size_t sl = strnlen((const char *)b + q, pe - q);
        if (q + sl >= pe) return 0;
        pool[i] = (char *)b + q;
        if (!strcmp((const char *)b + q, "icon_mc")) icon = i;
        if (!strncmp((const char *)b + q, "Xenon_", 6)) xen[i] = 1;
        q += sl + 1;
    }
    if (icon < 0 || q != pe) return 0;
    int art = np, pc = np + 1;
    size_t xb = 0, xe = 0;              /* corpo de InitXenon */
    const char *nm = "";
    for (size_t p = pe; p < len && b[p]; ) {
        size_t cs, body;
        if (fn_head(b, p, len, &cs, &body)) {
            size_t e = body + (b[cs] | b[cs + 1] << 8);
            if (!strcmp(nm, "InitXenon")) { xb = body; xe = e; }
            p = e; nm = ""; continue;
        }
        nm = push_last(b, p, pool, np);
        p += b[p] >= 0x80 ? 3 + (b[p + 1] | b[p + 2] << 8) : 1;
    }
    if (xe <= xb) return 0;
    b8(out, 0x88); b16(out, pl + 10); b16(out, np + 2);
    bput(out, b + 5, pe - 5); bput(out, "art_mc\0PC", 10);
    int seen = 0;
    nm = "";
    for (size_t p = pe; p < len; ) {
        size_t cs, body;
        if (b[p] && fn_head(b, p, len, &cs, &body)) {
            size_t e = body + (b[cs] | b[cs + 1] << 8);
            if (!strcmp(nm, "InitPC") && e == body) {
                bput(out, b + p, cs - p); b16(out, xe - xb);
                if (copy_code(b, xb, xe, out, icon, art, xen, pc) != 4) return 0;
                seen |= 1;
            } else if (!strcmp(nm, "InitXenon")) {
                bput(out, b + p, body - p);
                if (copy_code(b, body, e, out, icon, art, NULL, 0) != 4) return 0;
                seen |= 2;
            } else if (!strcmp(nm, "InitPS3")) {
                bput(out, b + p, body - p);
                if (copy_code(b, body, e, out, icon, art, NULL, 0) < 4) return 0;
                seen |= 4;
            } else bput(out, b + p, e - p);
            p = e; nm = ""; continue;
        }
        nm = push_last(b, p, pool, np);
        size_t l = b[p] >= 0x80 ? 3 + (b[p + 1] | b[p + 2] << 8) : 1;
        if (p + l > len) return 0;
        bput(out, b + p, l); p += l;
    }
    return seen == 7;
}

static int patch_prompt_bar(const uint8_t *in, size_t n, Buf *out) {
    /* posições na imagem: linha 0 = Y B A X, linha 1 = ○ □ △ ✕ */
    static const struct { const char *lbl; int cx, cy; } cells[8] = {
        {"Xenon_A", 2, 0}, {"Xenon_B", 1, 0}, {"Xenon_X", 3, 0}, {"Xenon_Y", 0, 0},
        {"PS3_Cross", 3, 1}, {"PS3_Circle", 0, 1}, {"PS3_Square", 1, 1}, {"PS3_Triangle", 2, 1},
    };
    const int SH = 60001, SP = 60020;
    /* o campo de texto original tem 204 px e é alinhado à direita */
    enum { ICON_X = 168 };
    if (n < 30 || memcmp(in + 1, "FX", 2) || in[0] != 'G') return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    /* acha a imagem circle_buttons (DefineExternalImage, tag 1001) */
    int bmp = -1, done = 0, acts = 0;
    Tag t = { in, hdr, n };
    while (next_tag(&t)) {
        if (t.code == 1001 && t.len > 24 && memmem(in + t.body, t.len, "circle_buttons", 14))
            bmp = in[t.body] | in[t.body + 1] << 8;
        if (!t.code) break;
    }
    if (bmp < 0) return 0;
    bput(out, in, hdr);
    t = (Tag){ in, hdr, n };
    while (next_tag(&t)) {
        if (t.code == 39 && t.len > 4 && !done) {
            /* sprite que tem o PlaceObject3 de "icon_mc" (campo de texto) */
            Tag u = { in, t.body + 4, t.body + t.len }, ic = {0};
            int maxd = 0;
            while (next_tag(&u)) {
                if ((u.code == 26 || u.code == 70) && u.len > 6) {
                    const uint8_t *d = in + u.body + (u.code == 70 ? 2 : 1);
                    if ((d[0] | d[1] << 8) > maxd) maxd = d[0] | d[1] << 8;
                }
                if (u.code == 70 && u.len > 12 && (in[u.body] & 0x22) == 0x22 && memmem(in + u.body, u.len, "icon_mc\0", 8)) ic = u;
            }
            if (ic.b) {
                for (int i = 0; i < 8; i++) shape_cell(out, SH + i, bmp, cells[i].cx, cells[i].cy);
                Buf s = {0};
                b16(&s, SP); b16(&s, 9);
                for (int i = -1; i < 8; i++) {
                    /* stop() no primeiro; _parent.icon_mc._visible = (quadro PC) */
                    Buf a = {0};
                    if (i < 0) b8(&a, 0x07);
                    static const uint8_t vis[] = { 0x96, 9, 0, 0, '_','p','a','r','e','n','t', 0, 0x1c, 0x96, 9, 0, 0, 'i','c','o','n','_','m','c', 0, 0x4e,
                        0x96, 12, 0, 0, '_','v','i','s','i','b','l','e', 0, 5 };
                    bput(&a, vis, sizeof vis); b8(&a, i < 0); b8(&a, 0x4f); b8(&a, 0);
                    btag(&s, 12, &a); free(a.b);
                    if (i > 0) { Buf r = {0}; b16(&r, 1); btag(&s, 28, &r); free(r.b); }
                    if (i >= 0) {
                        Buf p = {0}; b8(&p, 0x06); b16(&p, 1); b16(&p, SH + i);
                        { BW m = { &p, 0, 0 }; bw(&m, 0, 1); bw(&m, 0, 1); bw(&m, 13, 5); bw(&m, ICON_X * 20, 13); bw(&m, 0, 13); bwflush(&m); }
                        btag(&s, 26, &p); free(p.b);
                    }
                    tag_str(&s, 43, i < 0 ? "PC" : cells[i].lbl);
                    Buf e = {0}; btag(&s, 1, &e);
                }
                Buf e = {0}; btag(&s, 0, &e);
                btag(out, 39, &s); free(s.b);
                /* o sprite do botão com art_mc logo depois de icon_mc: mesma
                   posição e filtro, outra profundidade, outro personagem e nome */
                Buf c = {0}, a = {0};
                size_t cut = ic.pos, nm = (const uint8_t *)memmem(in + ic.body, ic.len, "icon_mc\0", 8) - in;
                bput(&c, in + t.body, cut - t.body);
                b8(&a, in[ic.body]); b8(&a, in[ic.body + 1]); b16(&a, maxd + 1); b16(&a, SP);
                bput(&a, in + ic.body + 6, nm - ic.body - 6); bput(&a, "art_mc", 7);
                bput(&a, in + nm + 8, ic.body + ic.len - nm - 8);
                btag(&c, 70, &a); free(a.b);
                bput(&c, in + cut, t.body + t.len - cut);
                btag(out, 39, &c); free(c.b);
                done = 1;
                continue;
            }
        }
        if (t.code == 12 && memmem(in + t.body, t.len, "zCrossToConfirm", 16)) {
            uint8_t *cp = malloc(t.len); memcpy(cp, in + t.body, t.len);
            /* InitPS3(zCrossToConfirm): o jogo chama sem argumento, o que daria
               ○ para confirmar (padrão japonês). Troca "push r1" por "push true". */
            uint8_t *f = memmem(cp, t.len, "zCrossToConfirm", 16), *e = cp + t.len;
            for (uint8_t *q = f; q + 7 <= e && q < f + 64; q++)
                if (q[0] == 0x96 && q[1] == 2 && q[2] == 0 && q[3] == 4 && q[4] == 1 && q[5] == 0x12) { q[3] = 5; q[4] = 1; break; }
            Buf body = {0};
            acts = patch_prompt_actions(cp, t.len, &body);
            btag(out, 12, &body); free(body.b); free(cp);
            if (!acts) return 0;
            continue;
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!done || !acts) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}


/* ---------- MainMenu.gfx: "Jogo online" vira "Freeride" e "Jogo em rede (LAN)" sai ----------
   O item manda SetPlayModeMM com "FreerideMode" (mesmo tamanho de "OnlineRanked",
   porque os desvios da função contam bytes); quem entende é F_4ca730 (overrides.c). */
typedef struct { size_t off, len; int op; } Act; /* len = tamanho total da ação */
static int list_actions(const uint8_t *b, size_t p, size_t end, Act **out) {
    int n = 0, cap = 0; Act *a = NULL;
    while (p < end) {
        int op = b[p]; size_t l = 1;
        if (op >= 0x80) { if (p + 3 > end) break; l = 3 + (b[p + 1] | b[p + 2] << 8); }
        if (n == cap) { cap = cap * 2 + 256; a = realloc(a, cap * sizeof *a); }
        a[n++] = (Act){ p, l, op };
        p += l;
        if (op == 0) break;
    }
    *out = a; return n;
}
/* uma "push" contém a string s (direta ou pela tabela de constantes)? */
static int push_has(const uint8_t *b, const Act *a, char **pool, int np, const char *s) {
    if (a->op != 0x96) return 0;
    size_t q = a->off + 3, e = a->off + a->len;
    while (q < e) {
        int t = b[q++];
        const char *v = NULL;
        switch (t) {
        case 0: v = (const char *)b + q; q += strlen(v) + 1; break;
        case 1: case 7: q += 4; break;
        case 2: case 3: break;
        case 4: case 5: q += 1; break;
        case 6: q += 8; break;
        case 8: { int i = b[q++]; if (i < np) v = pool[i]; break; }
        case 9: { int i = b[q] | b[q + 1] << 8; q += 2; if (i < np) v = pool[i]; break; }
        default: return 0;
        }
        if (v && !strcmp(v, s)) return 1;
    }
    return 0;
}
/* push com um único inteiro (tipo 7) ou registrador+inteiro: devolve ponteiro para o int */
static uint8_t *push_int_ptr(uint8_t *b, const Act *a, int want_reg) {
    if (a->op != 0x96) return NULL;
    size_t q = a->off + 3, e = a->off + a->len;
    if (want_reg) { if (q + 7 != e || b[q] != 4) return NULL; q += 2; }
    else if (q + 5 != e) return NULL;
    if (b[q] != 7) return NULL;
    return b + q + 1;
}
static int32_t rd_i32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (int32_t)((uint32_t)p[3] << 24); }
static void wr_i32(uint8_t *p, int32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = (uint32_t)v >> 24; }

static int patch_actions_mainmenu(uint8_t *b, size_t len, Buf *out) {
    Act *a; int n = list_actions(b, 0, len, &a);
    char *pool[512]; int np = 0;
    for (int i = 0; i < n; i++) if (a[i].op == 0x88) {
        size_t q = a[i].off + 3; int c = b[q] | b[q + 1] << 8; q += 2;
        for (int k = 0; k < c && np < 512; k++) { pool[np++] = (char *)b + q; q += strlen((char *)b + q) + 1; }
        break;
    }
    /* 1) SelectCallback: a posição 3 (online) fica com o Freeride, a 4 (LAN) some; 5..9 viram 4..8.
          É a primeira função; as comparações são "push r0, N; strictEq". */
    int fixed = 0, arg = 0;
    for (int i = 0; i + 1 < n && fixed < 6; i++) {
        if (a[i].op == 0x1d) break; /* fim da primeira função */
        uint8_t *v = push_int_ptr(b, &a[i], 1);
        if (!v || a[i + 1].op != 0x66) continue;
        int32_t x = rd_i32(v);
        if (x == 4) wr_i32(v, 94);
        else if (x >= 5 && x <= 9) wr_i32(v, x - 1);
        else continue;
        fixed++;
    }
    for (int i = 0; i < n; i++) {
        if (a[i].op != 0x83) continue;
        uint8_t *q = memmem(b + a[i].off, a[i].len, "SetPlayModeMM\0OnlineRanked", 27);
        if (q) { memcpy(q + 14, "FreerideMode", 12); arg++; }
    }
    /* 2) tira o item da LAN dos conjuntos de opções e ajusta "push 10; initarray" */
    uint8_t *keep = calloc(n, 1); memset(keep, 1, n);
    int removed = 0, sets = 0;
    for (int i = 0; i < n; i++) {
        if (!push_has(b, &a[i], pool, np, "TEXT_LAN_PLAY")) continue;
        if (i + 1 >= n || a[i + 1].op != 0x42) continue;
        int j = i - 1;
        while (j >= 0 && a[j].op != 0x42) j--;
        if (j < 0 || i - j > 12) continue;
        for (int k = j + 1; k <= i + 1; k++) keep[k] = 0;
        removed++;
    }
    for (int i = 0; i + 1 < n && removed; i++) {
        uint8_t *v = push_int_ptr(b, &a[i], 0);
        if (v && rd_i32(v) == 10 && a[i + 1].op == 0x42 && keep[i]) {
            /* só conta se algum item antes dele (desde o último conjunto) saiu */
            wr_i32(v, 9); sets++;
        }
    }
    /* 3) os textos do item online, na tabela de constantes, viram os do Freeride */
    Buf cp = {0}; int txt = 0, ci = -1;
    for (int i = 0; i < n && ci < 0; i++) if (a[i].op == 0x88) ci = i;
    if (ci >= 0) {
        b16(&cp, np);
        for (int k = 0; k < np; k++) {
            const char *s = pool[k];
            if (!strcmp(s, "TEXT_ONLINE_PLAY")) { s = "TEXT_FREERIDE"; txt++; }
            else if (!strcmp(s, "TEXT_HELP_ONLINE_PLAY")) { s = "TEXT_HELP_FREERIDE"; txt++; }
            bput(&cp, s, strlen(s) + 1);
        }
    }
    if (fixed != 6 || arg != 1 || txt != 2 || !removed || sets != removed) { free(cp.b); free(keep); free(a); return 0; }
    for (int i = 0; i < n; i++) {
        if (i == ci) { b8(out, 0x88); b16(out, cp.n); bput(out, cp.b, cp.n); }
        else if (keep[i]) bput(out, b + a[i].off, a[i].len);
    }
    free(cp.b);
    /* sobra depois da última ação (não deve haver) */
    if (n && a[n - 1].off + a[n - 1].len < len) bput(out, b + a[n - 1].off + a[n - 1].len, len - a[n - 1].off - a[n - 1].len);
    free(keep); free(a);
    return 1;
}
static int patch_main_menu(const uint8_t *in, size_t n, Buf *out) {
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int done = 0;
    while (next_tag(&t)) {
        if (t.code == 12 && !done && memmem(in + t.body, t.len, "TEXT_ONLINE_PLAY", 16)) {
            uint8_t *cp = malloc(t.len); memcpy(cp, in + t.body, t.len);
            Buf body = {0};
            if (patch_actions_mainmenu(cp, t.len, &body)) { btag(out, 12, &body); done = 1; free(body.b); free(cp); continue; }
            free(body.b); free(cp);
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!done) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* Menu principal sem o "QA Menu" (menu dos testadores). Tira a linha dos três
   conjuntos de opções e acerta quantas linhas a tela mostra ("push 9, AllowQAMenu;
   add": o 9 vira o número de linhas que sobrou, e a chave fica desligada). Roda
   depois de patch_main_menu e não depende de a linha da rede local ter saído. */
static int main_menu_sem_qa(const uint8_t *in, size_t n, Buf *out) {
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int ok = 0;
    while (next_tag(&t)) {
        if (t.code == 12 && !ok && memmem(in + t.body, t.len, "$QA Menu", 9)) {
            uint8_t *b = malloc(t.len); memcpy(b, in + t.body, t.len);
            Act *a; int na = list_actions(b, 0, t.len, &a), qa = -1, chave = -1;
            uint8_t *keep = malloc(na + 1); memset(keep, 1, na + 1);
            if (na && a[0].op == 0x88) {
                size_t q = 5, e = a[0].len; int c = b[3] | b[4] << 8;
                for (int k = 0; k < c && q < e; k++) {
                    const char *s = (const char *)b + q;
                    if (!strcmp(s, "$QA Menu")) qa = k;
                    if (!strcmp(s, "AllowQAMenu")) chave = k;
                    q += strlen(s) + 1;
                }
            }
            int itens = 0, tirou = 0, linhas = 0, conjuntos = 0, telas = 0, desl = 0;
            for (int i = 0; i + 1 < na && qa >= 0 && chave >= 0; i++) {
                uint8_t *p = b + a[i].off;
                if (a[i].op != 0x96) continue;
                if (a[i + 1].op == 0x42 && a[i].len == 14 && p[3] == 8 && p[5] == 8 && p[7] == 8 && p[9] == 7) {
                    itens++;                                         /* dica, nome, "Bar", 7; initArray */
                    if (p[6] != qa) continue;
                    /* a linha começa no "push" depois do initArray anterior; na
                       primeira de cada conjunto esse push traz também o nome do
                       conjunto ("OptionSet0"), que tem de ficar */
                    int j = i; while (j > 0 && a[j - 1].op != 0x42 && a[j - 1].op != 0x3c && a[j - 1].op != 0x1d) j--;
                    uint8_t *f = b + a[j].off;
                    if (a[j].op != 0x96 || f[3] != 8) { itens = -999; break; }
                    f[1] = 2; f[2] = 0; a[j].len = 5;
                    for (int k = j + 1; k <= i + 1; k++) keep[k] = 0;
                    itens--; tirou++;
                } else if (a[i + 1].op == 0x42 && a[i].len == 8 && p[3] == 7 && itens > 1) {
                    if (linhas && linhas != itens) { linhas = -1; break; }
                    linhas = itens; itens = 0; conjuntos++;
                    p[4] = linhas; p[5] = p[6] = p[7] = 0;
                } else if (a[i].len == 10 && p[3] == 7 && p[8] == 8 && p[9] == chave && p[4] == 9) { p[4] = linhas; telas++; }
                else if (a[i].len == 14 && p[3] == 8 && p[4] == chave && p[5] == 6) { memset(p + 6, 0, 8); desl++; }
            }
            if (tirou == 3 && conjuntos == 3 && telas == 3 && desl == 1 && linhas > 0) {
                Buf body = {0}; size_t end = 0;
                for (int i = 0; i < na; i++) if (keep[i]) bput(&body, b + a[i].off, a[i].len);
                if (na) { end = a[na - 1].off + a[na - 1].len; if (end < t.len) bput(&body, b + end, t.len - end); }
                btag(out, 12, &body); free(body.b); ok = linhas;
            }
            free(keep); free(a); free(b);
            if (ok) continue;
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (ok) { uint32_t L = out->n; memcpy(out->b + 4, &L, 4); }
    return ok;
}

/* QA_Menu.gfx: os textos do menu de testes ficam na tabela de constantes do
   código da tela, fora do dicionário. Com os textos em português ligados,
   trocamos cada um; o "$" do começo continua, como no original. Os textos
   curtos ("Finish 1st" .. "Finish 16th") são montados pelo número. */
static const char *qa_text(const char *s, char *tmp, size_t n) {
    static const char *const T[][2] = {
        {"$QA Menu", "$Menu de testes"},
        {"$Enable Info Overlay", "$Mostrar informações"},
        {"$The overlay shows the build version, Devon database version and player position.",
         "$Mostra a versão do jogo, a versão do banco de dados e a posição do jogador."},
        {"$Unlock Everything", "$Liberar tudo"},
        {"$Unlock all items that can be unlocked in career mode",
         "$Libera todos os itens do modo carreira."},
        {"$Fake Race", "$Corrida simulada"},
        {"$Complete a career mode event without actually having to play it",
         "$Conclui um evento da carreira sem precisar jogar."},
        {"$One Player Online", "$Online com 1 jogador"},
        {"$Enable one player online games",
         "$Permite partidas online com um só jogador."},
        {"$Test Qualification", "$Testar classificação"},
        {"$Test new qualification mode", "$Testa o novo modo de classificação."},
        {"$Show TrueSkill Data", "$Mostrar TrueSkill"},
        {"$(Xenon only for now) Shows extended Trueskill info in the online leaderboard",
         "$(Só no Xbox 360) Mostra dados de TrueSkill na tabela online."},
        {"$Yes", "$Sim"},
        {"$No", "$Não"},
    };
    int k = 0; char suf[4] = "";
    if (sscanf(s, "$Finish %d%2[a-z]", &k, suf) == 2) { snprintf(tmp, n, "$Terminar em %dº", k); return tmp; }
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(s, T[i][0])) return T[i][1];
    return NULL;
}
static int patch_qa_menu(const uint8_t *in, size_t n, Buf *out) {
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int hits = 0;
    while (next_tag(&t)) {
        const uint8_t *b = in + t.body;
        /* a tabela de constantes (0x88) é a primeira ação da etiqueta */
        if (t.code == 12 && !hits && t.len > 5 && b[0] == 0x88) {
            size_t end = 3 + (b[1] | b[2] << 8), p = 5; int cnt = b[3] | b[4] << 8, i = 0;
            Buf pool = {0}, body = {0};
            for (; end <= t.len && i < cnt && p < end; i++) {
                size_t l = strnlen((const char *)b + p, end - p);
                if (p + l >= end) break;
                char tmp[64]; const char *r = qa_text((const char *)b + p, tmp, sizeof tmp);
                if (r) { bput(&pool, r, strlen(r) + 1); hits++; } else bput(&pool, b + p, l + 1);
                p += l + 1;
            }
            if (i == cnt && p == end && hits && pool.n < 65000) {
                b8(&body, 0x88); b16(&body, pool.n + 2); b16(&body, cnt);
                bput(&body, pool.b, pool.n); bput(&body, b + end, t.len - end);
                btag(out, 12, &body); free(pool.b); free(body.b); continue;
            }
            free(pool.b); free(body.b); return 0;
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!hits) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* Dicionário de textos (*.dct): strings terminadas em NUL com tabela de
   deslocamentos. Troca no mesmo lugar, completando com NUL, sem mudar offsets. */
static int patch_dict(const uint8_t *in, size_t n, Buf *out) {
    static const char *rep[][2] = {
        {"Press Enter or ESC", "Press START"},
        {"Druk op Enter of op ESC", "Druk op START"},
        {"Appuyer sur Entr\xc3\xa9" "e ou Echap", "Appuyer sur START"},
        {"Enter oder ESC dr\xc3\xbc" "cken.", "START dr\xc3\xbc" "cken."},
        {"Premi Invio o ESC", "Premi START"},
        {"Naci\xc5\x9bnij ENTER lub ESC", "Naci\xc5\x9bnij START"},
        {"Pulsa Enter o ESC", "Pulsa START"},
        /* aviso dos vídeos antes da corrida: rt_prompt_refresh põe o texto
           certo na memória. Fica um espaço, não vazio: com tradução vazia o
           Scaleform mostra a chave crua do campo ("Text_Press_To_Exit") */
        {"Press ESC to skip", " "},
    };
    if (n < 8 || memcmp(in, "DICT", 4)) return 0;
    bput(out, in, n);
    int hits = 0;
    for (size_t r = 0; r < sizeof rep / sizeof rep[0]; r++) {
        size_t a = strlen(rep[r][0]), b = strlen(rep[r][1]);
        for (size_t i = 1; i + a < n; i++)
            if (!out->b[i - 1] && !out->b[i + a] && !memcmp(out->b + i, rep[r][0], a)) {
                memset(out->b + i, 0, a); memcpy(out->b + i, rep[r][1], b); hits++;
            }
    }
    return hits > 0;
}

/* ---------- legendas dos vídeos dublados (UI/Overlays) ----------
   Cada vídeo com narração abre junto uma tela Flash de UI/Overlays. Nas dos
   tutoriais (Tutorial*.gfx) ela traz a caixa cinza ("Subtitlebar") e os textos
   TEXT_TUT_VID_*; nas de Race, Sprint, Freestyle e Freeride só o aviso de pular.
   Opção "Legendas em vídeos" (ATV_LEGENDA_VIDEO, menu lateral):
   desligada: os clipes da caixa e dos textos ficam vazios, com o mesmo número de
   quadros, e as animações e desenhos de botões continuam como são;
   ligada: a tela dos tutoriais é a original, e as outras ganham a mesma caixa e
   os textos abaixo, na fonte do jogo, no tempo da narração (só com os textos do
   jogo em português). A opção vale a partir do próximo vídeo. */
static volatile int leg_video = -1;
int rt_leg_video_on(void) {
    if (leg_video < 0) { const char *e = getenv("ATV_LEGENDA_VIDEO"); leg_video = e && *e == '1'; }
    return leg_video;
}
void rt_leg_video_set(int on) { leg_video = on != 0; diag("textos", "legendas em vídeos: %s", on ? "ligadas" : "desligadas"); }

typedef struct { const char *arq; float t; const char *txt; } Leg;   /* t = começo da fala, em s */
static const Leg LEGS[] = {
    {"Race", 2.20f, "Parece que você está pronto para corridas de verdade."},
    {"Race", 10.84f, "Vá logo para a pista e acelere contra quinze adversários."},
    {"Race", 19.34f, "O objetivo é simples: cruze a linha antes dos outros pilotos."},
    {"Race", 23.58f, "Para acompanhar os líderes, faça manobras sempre que der e ganhe o máximo de energia."},
    {"Race", 30.96f, "Assim você capricha no nitro e deixa o pelotão para trás!"},
    {"Race", 35.44f, "Fique de olho nos atalhos. Eles nem sempre são óbvios, e às vezes é preciso saltar mais alto para alcançá-los."},
    {"Race", 42.60f, NULL},
    {"Sprint", 0.88f, "Quer uma dose rápida de corrida? Então veio ao lugar certo."},
    {"Sprint", 8.38f, "Nestas pistas planas e travadas, você ganha segundos acertando o melhor traçado e aproveitando ao máximo a aderência nas curvas."},
    {"Sprint", 19.40f, "Aproveite bem os saltos, porque eles são poucos."},
    {"Sprint", 25.70f, "Não existe corrida de quadriciclo mais intensa que esta. Não alivie, e fique de olho nos adversários, porque eles vão tentar te fechar!"},
    {"Sprint", 35.00f, NULL},
    {"Freestyle", 3.82f, "No Freestyle, o negócio é fazer o máximo de pontos antes que a gasolina acabe."},
    {"Freestyle", 12.08f, "Acerte uma manobra e ganhe gasolina. Quanto mais insana, mais o tanque enche."},
    {"Freestyle", 20.48f, "Só não vá cair, senão não ganha nada."},
    {"Freestyle", 25.26f, "Fique de olho nos itens, porque eles dão vantagem. Não existe item ruim, então pegue todos!"},
    {"Freestyle", 33.04f, "Enchemos a pista de rampas incríveis. Use todas e voe o mais alto que puder."},
    {"Freestyle", 40.10f, "Lembre-se: no Freestyle, o que vale são os pontos. Entre lá e mostre do que você é capaz!"},
    {"Freestyle", 46.70f, NULL},
    {"Freeride", 0.36f, "Depois de um dia puxado de quadriciclo, você quer um lugar para curtir a paisagem."},
    {"Freeride", 6.56f, "É para isso que existe o Freeride."},
    {"Freeride", 9.86f, "A pista é toda sua, sem limite de caminho ou direção."},
    {"Freeride", 14.68f, "Ideal para treinar trajetos, achar atalhos, aperfeiçoar saltos, ou só curtir com os amigos."},
    {"Freeride", 22.44f, "E para os mais competitivos, há muitas estatísticas para você se gabar à vontade."},
    {"Freeride", 29.00f, NULL},
};
enum { NLEG = sizeof LEGS / sizeof LEGS[0], LEG_FPS = 60, LEG_IDS = 60040 };
/* "Race_FE_xbox.gfx" -> "Race"; NULL quando a tela não é de um desses vídeos */
static const char *leg_name(const char *base) {
    for (int i = 0; i < NLEG; i++) {
        size_t l = strlen(LEGS[i].arq);
        if (!strncasecmp(base, LEGS[i].arq, l) && base[l] == '_') return LEGS[i].arq;
    }
    return NULL;
}
static size_t swf_hdr(const uint8_t *in, size_t n) { return n < 40 || memcmp(in, "GFX", 3) ? 0 : 8 + (5 + 4 * (in[8] >> 3) + 7) / 8 + 4; }
static int stage_h(const uint8_t *in) {   /* retângulo do cabeçalho: 5 bits de tamanho e xmin, xmax, ymin, ymax */
    int nb = in[8] >> 3, v = 0;
    for (int i = 5 + 3 * nb; i < 5 + 4 * nb; i++) v = v << 1 | (in[8 + i / 8] >> (7 - i % 8) & 1);
    return v;
}
static int leg_bar_bmp(const uint8_t *in, size_t n, size_t hdr) {
    Tag t = { in, hdr, n };
    while (next_tag(&t) && t.code)
        if (t.code == 1001 && t.len > 24 && memmem(in + t.body, t.len, "Subtitlebar", 11)) return in[t.body] | in[t.body + 1] << 8;
    return -1;
}
/* algum quadro do clipe coloca um dos objetos marcados em alvo? */
static int sprite_places(const uint8_t *in, const Tag *t, const uint8_t *alvo) {
    Tag u = { in, t->body + 4, t->body + t->len };
    while (next_tag(&u)) {
        size_t k = u.code == 26 ? 3 : u.code == 70 ? 4 : 0;
        if (k && u.len >= k + 2 && (in[u.body] & 2) && alvo[in[u.body + k] | in[u.body + k + 1] << 8]) return 1;
    }
    return 0;
}
static int leg_strip(const uint8_t *in, size_t n, Buf *out) {
    size_t hdr = swf_hdr(in, n);
    int bmp = hdr ? leg_bar_bmp(in, n, hdr) : -1, k = 0;
    if (!hdr) return 0;
    uint8_t *alvo = calloc(1, 65536);
    if (!alvo) return 0;
    bput(out, in, hdr);
    Tag t = { in, hdr, n };
    while (next_tag(&t)) {
        const uint8_t *b = in + t.body;
        int id = t.len > 1 ? b[0] | b[1] << 8 : 0;
        if (t.code == 37 && memmem(b, t.len, "TEXT_TUT_VID_", 13)) alvo[id] = 1;
        if (t.code == 2 && bmp >= 0 && t.len < 128) {
            /* preenchimento com a imagem da caixa: tipo 0x43, número da imagem, matriz com escala */
            uint8_t f[4] = { 0x43, bmp & 255, bmp >> 8, 0xd9 };
            if (memmem(b + 2, t.len - 2, f, 4)) alvo[id] = 1;
        }
        if (t.code == 39 && t.len > 4 && sprite_places(in, &t, alvo)) {
            Buf s = {0};
            bput(&s, b, 4);
            Tag u = { in, t.body + 4, t.body + t.len };
            while (next_tag(&u)) if (u.code != 26 && u.code != 70 && u.code != 28) bput(&s, in + u.hdr, u.body + u.len - u.hdr);
            btag(out, 39, &s); free(s.b); k++;
        } else bput(out, in + t.hdr, t.body + t.len - t.hdr);
        if (!t.code) break;
    }
    free(alvo);
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return k >= 2;   /* a caixa e os textos */
}
static int sbits(int v) { int n = 1; while (v < -(1 << (n - 1)) || v >= 1 << (n - 1)) n++; return n; }
static void bmove(Buf *o, int x, int y) {   /* matriz só com posição, em twips */
    BW w = { o, 0, 0 }; int a = sbits(x), b = sbits(y), n = a > b ? a : b;
    bw(&w, 0, 2); bw(&w, n, 5); bw(&w, (uint32_t)x & ((1u << n) - 1), n); bw(&w, (uint32_t)y & ((1u << n) - 1), n); bwflush(&w);
}
/* PlaceObject2: id >= 0 coloca, id < 0 move o que está na camada; alfa de 0 a 256 */
static void leg_place(Buf *o, int depth, int id, int x, int y, int alfa) {
    Buf p = {0}; BW w = { &p, 0, 0 };
    b8(&p, (id >= 0 ? 2 : 1) | 4 | 8); b16(&p, depth); if (id >= 0) b16(&p, id);
    bmove(&p, x, y);
    bw(&w, 1, 2); bw(&w, 10, 4); bw(&w, 256, 10); bw(&w, 256, 10); bw(&w, 256, 10); bw(&w, alfa, 10); bwflush(&w);
    btag(o, 26, &p); free(p.b);
}
static void leg_remove(Buf *o, int depth) { Buf r = {0}; b16(&r, depth); btag(o, 28, &r); free(r.b); }
/* mesmas medidas da legenda dos tutoriais: caixa de 1024x238 centrada, com o
   topo em 326,9 e 179/256 de opacidade; texto de 989x114, letra de 23 px */
enum { BAR_W = 20484, BAR_H = 4752, BAR_X = -10242, BAR_Y = 6538, BAR_OUT = 10922, BAR_A = 179, TXT_X = -9878, TXT_Y = 7881, BAR_FR = 24, TXT_FR = 8 };
static void leg_bar(Buf *o, int id, int bmp) {
    Buf s = {0}; BW w = { &s, 0, 0 };
    b16(&s, id);
    bw(&w, 16, 5); bw(&w, 0, 16); bw(&w, BAR_W, 16); bw(&w, 0, 16); bw(&w, BAR_H, 16); bwflush(&w);
    b8(&s, 1); b8(&s, 0x43); b16(&s, bmp);
    bw(&w, 1, 1); bw(&w, 22, 5); bw(&w, BAR_W * 64, 22); bw(&w, BAR_H * 256, 22);   /* 1024x256 px na caixa toda */
    bw(&w, 0, 1); bw(&w, 0, 5); bwflush(&w);
    b8(&s, 0);
    bw(&w, 1, 4); bw(&w, 0, 4);
    bw(&w, 0, 4); bw(&w, 1, 1); bw(&w, 1, 1); bw(&w, 1, 5); bw(&w, 0, 2); bw(&w, 1, 1);
    static const int ed[4][2] = { {BAR_W, 0}, {0, BAR_H}, {-BAR_W, 0}, {0, -BAR_H} };
    for (int i = 0; i < 4; i++) {
        bw(&w, 3, 2); bw(&w, 14, 4); bw(&w, 0, 1); bw(&w, ed[i][0] == 0, 1);
        bw(&w, (uint32_t)(ed[i][0] + ed[i][1]) & 0xffff, 16);
    }
    bw(&w, 0, 6); bwflush(&w);
    btag(o, 2, &s); free(s.b);
}
static void leg_text(Buf *o, int id, int font, const char *txt) {
    Buf s = {0}; BW w = { &s, 0, 0 };
    b16(&s, id);
    bw(&w, 16, 5); bw(&w, (uint32_t)-40 & 0xffff, 16); bw(&w, 19739, 16); bw(&w, (uint32_t)-40 & 0xffff, 16); bw(&w, 2242, 16); bwflush(&w);
    b8(&s, 0xed); b8(&s, 0x21); b16(&s, font); b16(&s, 460); b32(&s, 0xffffffff);
    b8(&s, 2); b16(&s, 0); b16(&s, 0); b16(&s, 0); b16(&s, 140);   /* centrado */
    b8(&s, 0);
    bput(&s, txt, strlen(txt) + 1);
    btag(o, 37, &s); free(s.b);
    /* clipe do texto, com a mesma sombra da legenda original */
    static const uint8_t sombra[] = { 1, 0, 0, 0, 0, 0xff, 0, 0, 3, 0, 0, 0, 3, 0, 0x0f, 0xc9, 0, 0, 0, 0, 0, 0, 0, 3, 0x22 };
    Buf c = {0}, p = {0};
    b16(&c, id + 1); b16(&c, 1);
    b8(&p, 6); b8(&p, 1); b16(&p, 1); b16(&p, id); bmove(&p, 0, 0); bput(&p, sombra, sizeof sombra);
    btag(&c, 70, &p); b16(&c, 1 << 6); b16(&c, 0);
    btag(o, 39, &c); free(p.b); free(c.b);
}
static int leg_add(const uint8_t *in, size_t n, const char *nome, Buf *out) {
    size_t hdr = swf_hdr(in, n);
    int bmp = hdr ? leg_bar_bmp(in, n, hdr) : -1, font = -1, pronto = 0;
    if (bmp < 0) return 0;
    Tag t = { in, hdr, n };
    while (next_tag(&t) && t.code)
        if (t.code == 71) {
            const uint8_t *q = memmem(in + t.body, t.len, "$EtelkaMediumPro", 17);
            if (q && q - (in + t.body) >= 2) font = q[-2] | q[-1] << 8;
        }
    if (font < 0) return 0;
    int alt = stage_h(in), raiz = -1;   /* altura do palco, em twips; camada do aviso de pular */
    if (alt < 7200 || alt > 19200) return 0;
    bput(out, in, hdr);
    t = (Tag){ in, hdr, n };
    while (next_tag(&t)) {
        if (t.code == 26 && t.len > 3) raiz = in[t.body + 1] | in[t.body + 2] << 8;
        if (t.code == 1 && !pronto) {   /* antes de mostrar o único quadro da raiz */
            leg_bar(out, LEG_IDS, bmp);
            Buf s = {0}; int fr = 0, nf = 62 * LEG_FPS, ult = -1, k = 0;
            for (int i = 0; i < NLEG; i++) if (!strcmp(LEGS[i].arq, nome) && LEGS[i].txt) leg_text(out, LEG_IDS + 1 + 2 * i, font, LEGS[i].txt);
            b16(&s, LEG_IDS + 1 + 2 * NLEG); b16(&s, nf);
            int de[16], qual[16], m = 0;
            for (int i = 0; i < NLEG && m < 16; i++) if (!strcmp(LEGS[i].arq, nome)) { de[m] = (int)(LEGS[i].t * LEG_FPS + 0.5f) - 6; qual[m++] = i; }
            int fim = de[m - 1], ini = de[0] - BAR_FR > 0 ? de[0] - BAR_FR : 0;
            for (; fr < nf; fr++) {
                if (fr >= ini && fr <= ini + BAR_FR) {
                    float u = 1.f - (float)(fr - ini) / BAR_FR;
                    leg_place(&s, 1, fr == ini ? LEG_IDS : -1, BAR_X, BAR_Y + (int)((BAR_OUT - BAR_Y) * u * u), BAR_A);
                }
                if (fr >= fim && fr < fim + BAR_FR) {
                    float u = (float)(fr - fim) / BAR_FR;
                    leg_place(&s, 1, -1, BAR_X, BAR_Y + (int)((BAR_OUT - BAR_Y) * u * u), BAR_A);
                }
                if (fr == fim + BAR_FR) leg_remove(&s, 1);
                if (k < m && fr == (de[k] > 0 ? de[k] : 0)) {
                    if (ult >= 0) leg_remove(&s, 2);
                    ult = LEGS[qual[k]].txt ? fr : -1;
                    if (ult >= 0) leg_place(&s, 2, LEG_IDS + 2 + 2 * qual[k], TXT_X, TXT_Y, 0);
                    k++;
                } else if (ult >= 0 && fr - ult <= TXT_FR) leg_place(&s, 2, -1, TXT_X, TXT_Y, 256 * (fr - ult) / TXT_FR);
                b16(&s, 1 << 6);
            }
            b16(&s, 0);
            btag(out, 39, &s); free(s.b);
            Buf p = {0};
            b8(&p, 6); b16(&p, 900); b16(&p, LEG_IDS + 1 + 2 * NLEG);
            BW w = { &p, 0, 0 };   /* as medidas são de um palco de 960 px de altura; as telas _ps3 têm 720 */
            bw(&w, 1, 1); bw(&w, 18, 5); bw(&w, 65536, 18); bw(&w, (uint32_t)(65536LL * alt / 19200), 18);
            bw(&w, 0, 1); bw(&w, 15, 5); bw(&w, 12800, 15); bw(&w, 7200 * alt / 19200, 15); bwflush(&w);
            btag(out, 26, &p); free(p.b);
            /* o aviso de pular do jogo (só no estilo PC) sobe para cima da caixa */
            if (raiz >= 0) { Buf q = {0}; b8(&q, 5); b16(&q, raiz); bmove(&q, 12800, 7200 - 3300 * alt / 19200); btag(out, 26, &q); free(q.b); }
            pronto = 1;
        }
        bput(out, in + t.hdr, t.body + t.len - t.hdr);
        if (!t.code) break;
    }
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return pronto;
}

/* 1 quando o dicionário carregado é o inglês: o texto de pular vídeo passa a ser
   nosso (rt_prompt_refresh) e o app desenha o aviso da apresentação da corrida */
volatile int g_skip_gap;

/* Devolve 1 e o caminho do arquivo ajustado em out quando há ajuste para src. */
int rt_gfx_patch(const char *src, const char *cache_dir, int style, char *out, size_t n) {
    const char *base = strrchr(src, '/'); base = base ? base + 1 : src;
    int which = 0;
    /* sempre, também no estilo PC: o estilo pode mudar com a barra aberta */
    if (!strcasecmp(base, "Prompt_Bar.gfx")) which = 1;
    if (!strcasecmp(base, "MainMenu.gfx")) which = 2;
    size_t bl = strlen(base);
    if (!strcasecmp(base, "ENGLISH_WIN32.dct")) g_skip_gap = 1;
    int rt_texts_on(void);
    int pt = rt_texts_on();
    if (pt && !strcasecmp(base, "QA_Menu.gfx")) which = 4;
    if (style && bl > 10 && !strcasecmp(base + bl - 10, "_WIN32.dct")) which = 3;
    /* telas dos vídeos com narração */
    const char *vid = NULL;
    if (bl > 4 && !strcasecmp(base + bl - 4, ".gfx") && base - src > 10 && !strncasecmp(base - 10, "/Overlays/", 10)) {
        vid = leg_name(base);
        if (!rt_leg_video_on()) which = !strncasecmp(base, "Tutorial", 8) ? 5 : 0;
        else which = vid && pt ? 6 : 0;
    }
    if (!which) return 0;
    /* nome no cache: pasta-mãe + nome, para separar Common/Frontend/InGame */
    char tag[256] = "";
    if (base > src + 1) {
        const char *q = base - 2; while (q > src && *q != '/') q--;
        snprintf(tag, sizeof tag, "%.*s_", (int)(base - 1 - (*q == '/' ? q + 1 : q)), *q == '/' ? q + 1 : q);
    }
    char dst[4096];
    snprintf(dst, sizeof dst, "%s/gfxcache", cache_dir); mkdir(dst, 0755);
    snprintf(dst, sizeof dst, "%s/gfxcache/v12_%d_%s%s", cache_dir, which, tag, base);
    struct stat ss, sd;
    if (stat(src, &ss)) return 0;
    if (!stat(dst, &sd) && sd.st_mtime >= ss.st_mtime && sd.st_size > 0) { snprintf(out, n, "%s", dst); return 1; }
    FILE *f = fopen(src, "rb"); if (!f) return 0;
    uint8_t *in = malloc(ss.st_size);
    size_t got = fread(in, 1, ss.st_size, f); fclose(f);
    Buf o = {0}; int ok = 0;
    if (got == (size_t)ss.st_size && which == 1) ok = patch_prompt_bar(in, got, &o);
    if (got == (size_t)ss.st_size && which == 2) {
        ok = patch_main_menu(in, got, &o);
        if (ok) {
            Buf q = {0}; int h = main_menu_sem_qa(o.b, o.n, &q);
            if (h) { free(o.b); o = q; diag("menu", "QA Menu fora do menu principal: %d linhas", h); }
            else { free(q.b); diag("menu", "QA Menu: não achei a linha no menu principal"); }
        }
    }
    if (got == (size_t)ss.st_size && which == 3) ok = patch_dict(in, got, &o);
    if (got == (size_t)ss.st_size && which == 4) ok = patch_qa_menu(in, got, &o);
    if (got == (size_t)ss.st_size && which == 5) ok = leg_strip(in, got, &o);
    if (got == (size_t)ss.st_size && which == 6) ok = leg_add(in, got, vid, &o);
    free(in);
    if (ok) {
        char tmp[4200]; snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        f = fopen(tmp, "wb");
        if (f && fwrite(o.b, 1, o.n, f) == o.n && !fclose(f) && !rename(tmp, dst)) { snprintf(out, n, "%s", dst); ok = 1; }
        else { if (f) fclose(f); ok = 0; }
    }
    free(o.b);
    if (getenv("ATV_GFXLOG")) fprintf(stderr, "[gfx] patch %s -> %s\n", src, ok ? dst : "(falhou)");
    return ok;
}

/* ---------- pacote de texturas do treino com os quadros do controle ----------
   As animações do treino (Training_Elements_XBOX/PS.gfx) importam as imagens
   do corpo do controle ("PS3_FT_Fr01".."08" / "XBox_FT_Fr01".."08"), mas o
   pacote do treino da versão de PC (Tutorial_Overlays_Seperate_Anim.textures)
   não traz essas imagens. Elas existem no pacote do menu (Frontend.textures).
   Montamos uma cópia do pacote do treino com os 8 quadros do estilo escolhido
   acrescentados no fim. Formato (.textures, "SXET" versão 0xb):
     cabeçalho 7 u32: magia, 0xb, 0, n, 1, n, tamanho dos dados
     n entradas de 7 u32: hash, formato, ?, ?, largura, altura, deslocamento
     dados: blocos [u32 tamanho][DDS]
     "MN2C" e n nomes: [hash][u32 comprimento][nome]  */
static int rd_all(FILE *f, long off, void *p, size_t n) { return fseek(f, off, SEEK_SET) == 0 && fread(p, 1, n, f) == n; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

typedef struct { uint32_t n, dsz; uint8_t *ent; long names_off; } TexHdr;
static int tex_hdr(FILE *f, TexHdr *h) {
    uint8_t b[28];
    if (!rd_all(f, 0, b, 28) || memcmp(b, "SXET", 4) || le32(b + 4) != 0xb) return 0;
    h->n = le32(b + 12); h->dsz = le32(b + 24);
    if (!h->n || h->n > 100000) return 0;
    h->ent = malloc((size_t)h->n * 28);
    if (!rd_all(f, 28, h->ent, (size_t)h->n * 28)) { free(h->ent); return 0; }
    h->names_off = 28 + (long)h->n * 28 + h->dsz;
    return 1;
}

int rt_tex_patch(const char *src, const char *cache_dir, int style, char *out, size_t n) {
    const char *base = strrchr(src, '/'); base = base ? base + 1 : src;
    /* só PS: os quadros do Xbox já estão no pacote comum (Common.textures),
       carregado o tempo todo; repetir o nome em dois pacotes é arriscado */
    if (style != 2) return 0;
    if (strcasecmp(base, "Tutorial_Overlays_Seperate_Anim.textures")) return 0;
    /* .../UI/Tutorial_Overlays_Seperate_Anim/Textures/x.textures -> .../UI */
    char ui[4096]; snprintf(ui, sizeof ui, "%s", src);
    for (int k = 0; k < 3; k++) { char *s = strrchr(ui, '/'); if (!s) return 0; *s = 0; }
    char fe[4200]; snprintf(fe, sizeof fe, "%s/Frontend/Textures/Frontend.textures", ui);
    char dst[4096];
    snprintf(dst, sizeof dst, "%s/gfxcache", cache_dir); mkdir(dst, 0755);
    snprintf(dst, sizeof dst, "%s/gfxcache/v1_tex_%s_%s", cache_dir, style == 1 ? "XBOX" : "PS", base);
    struct stat ss, sd, sf;
    if (stat(src, &ss) || stat(fe, &sf)) { diag("treino", "texturas: não achei %s", stat(src, &ss) ? src : fe); return 0; }
    if (!stat(dst, &sd) && sd.st_mtime >= ss.st_mtime && sd.st_size > ss.st_size) { snprintf(out, n, "%s", dst); return 1; }

    const char *pre = style == 1 ? "XBox_FT_Fr0" : "PS3_FT_Fr0";
    FILE *fa = fopen(src, "rb"), *fb = fopen(fe, "rb"), *fo = NULL;
    TexHdr ha = {0}, hb = {0};
    uint8_t *names_a = NULL, *names_b = NULL, *newent = NULL, *blk = NULL;
    int ok = 0, nadd = 0;
    uint32_t addidx[8];
    char tmp[4200]; snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    if (!fa || !fb || !tex_hdr(fa, &ha) || !tex_hdr(fb, &hb)) goto done;
    long la = (long)ss.st_size - ha.names_off, lb = (long)sf.st_size - hb.names_off;
    if (la < 4 || lb < 4 || lb > (64 << 20)) goto done;
    names_a = malloc(la); names_b = malloc(lb);
    if (!rd_all(fa, ha.names_off, names_a, la) || !rd_all(fb, hb.names_off, names_b, lb)) goto done;
    if (memcmp(names_a, "MN2C", 4) || memcmp(names_b, "MN2C", 4)) goto done;
    /* acha no pacote do menu os 8 quadros (pelo nome) e o índice de cada um */
    {
        size_t p = 4;
        while (p + 8 <= (size_t)lb && nadd < 8) {
            uint32_t hsh = le32(names_b + p), L = le32(names_b + p + 4);
            if (L > 256 || p + 8 + L > (size_t)lb) break;
            const char *nm = (const char *)names_b + p + 8;
            if (L >= strlen(pre) + 1 && !strncmp(nm, pre, strlen(pre))) {
                for (uint32_t i = 0; i < hb.n; i++) if (le32(hb.ent + i * 28) == hsh) { addidx[nadd++] = i; break; }
            }
            p += 8 + L;
        }
    }
    if (nadd == 0) { diag("treino", "texturas: o pacote do menu não tem %s*", pre); goto done; }
    fo = fopen(tmp, "wb");
    if (!fo) goto done;
    /* tamanho de cada bloco novo: até o próximo deslocamento do pacote do menu */
    uint32_t addoff[8], addsz[8], dsz = ha.dsz;
    for (int k = 0; k < nadd; k++) {
        uint32_t i = addidx[k], o = le32(hb.ent + i * 28 + 24), nx = hb.dsz;
        for (uint32_t j = 0; j < hb.n; j++) { uint32_t oj = le32(hb.ent + j * 28 + 24); if (oj > o && oj < nx) nx = oj; }
        addoff[k] = dsz; addsz[k] = nx - o; dsz += addsz[k];
    }
    uint8_t h[28];
    if (!rd_all(fa, 0, h, 28)) goto done;
    put32(h + 12, ha.n + nadd); put32(h + 20, ha.n + nadd); put32(h + 24, dsz);
    fwrite(h, 1, 28, fo);
    fwrite(ha.ent, 1, (size_t)ha.n * 28, fo);
    newent = malloc((size_t)nadd * 28);
    for (int k = 0; k < nadd; k++) {
        memcpy(newent + k * 28, hb.ent + addidx[k] * 28, 28);
        put32(newent + k * 28 + 24, addoff[k]);
    }
    fwrite(newent, 1, (size_t)nadd * 28, fo);
    /* dados originais */
    blk = malloc(1 << 20);
    if (fseek(fa, 28 + (long)ha.n * 28, SEEK_SET)) goto done;
    for (uint32_t left = ha.dsz; left; ) {
        size_t c = left < (1u << 20) ? left : (1u << 20);
        if (fread(blk, 1, c, fa) != c || fwrite(blk, 1, c, fo) != c) goto done;
        left -= c;
    }
    for (int k = 0; k < nadd; k++) {
        uint32_t o = le32(hb.ent + addidx[k] * 28 + 24);
        if (fseek(fb, 28 + (long)hb.n * 28 + o, SEEK_SET)) goto done;
        for (uint32_t left = addsz[k]; left; ) {
            size_t c = left < (1u << 20) ? left : (1u << 20);
            if (fread(blk, 1, c, fb) != c || fwrite(blk, 1, c, fo) != c) goto done;
            left -= c;
        }
    }
    /* nomes: os originais e os novos */
    fwrite(names_a, 1, la, fo);
    {
        size_t p = 4;
        while (p + 8 <= (size_t)lb) {
            uint32_t hsh = le32(names_b + p), L = le32(names_b + p + 4);
            if (L > 256 || p + 8 + L > (size_t)lb) break;
            for (int k = 0; k < nadd; k++) if (le32(hb.ent + addidx[k] * 28) == hsh) { fwrite(names_b + p, 1, 8 + L, fo); break; }
            p += 8 + L;
        }
    }
    ok = !ferror(fo);
done:
    if (fo) { if (fclose(fo)) ok = 0; }
    if (ok && rename(tmp, dst)) ok = 0;
    if (!ok) unlink(tmp);
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    free(ha.ent); free(hb.ent); free(names_a); free(names_b); free(newent); free(blk);
    diag("treino", "texturas do treino com os quadros do controle %s: %s (%d acrescentados)",
         style == 1 ? "Xbox" : "PS", ok ? "ok" : "falhou", nadd);
    if (ok) snprintf(out, n, "%s", dst);
    return ok;
}
