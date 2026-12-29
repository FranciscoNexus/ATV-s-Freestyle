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
    if (t->len == 63 && t->body + 4 > t->end) return 0;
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


/* ---------- MainMenu.gfx: "Jogo online" vira "Freeride" ----------
   O item manda SetPlayModeMM com "FreerideMode" (mesmo tamanho de "OnlineRanked",
   porque os desvios da função contam bytes); quem entende é F_4ca730 (overrides.c). */
typedef struct { size_t off, len; int op; } Act; /* len = tamanho total da ação */
static int list_actions(const uint8_t *b, size_t p, size_t end, Act **out) {
    int n = 0, cap = 0; Act *a = NULL;
    while (p < end) {
        int op = b[p]; size_t l = 1;
        if (op >= 0x80) { if (p + 3 > end) break; l = 3 + (b[p + 1] | b[p + 2] << 8); }
        if (p + l > end) break;   /* arquivo estragado */
        if (n == cap) { cap = cap * 2 + 256; a = realloc(a, cap * sizeof *a); }
        a[n++] = (Act){ p, l, op };
        p += l;
        if (op == 0) break;
    }
    *out = a; return n;
}
static int patch_actions_mainmenu(uint8_t *b, size_t len, int pt, Buf *out) {
    Act *a; int n = list_actions(b, 0, len, &a);
    char *pool[512]; int np = 0;
    for (int i = 0; i < n; i++) if (a[i].op == 0x88) {
        size_t q = a[i].off + 3; int c = b[q] | b[q + 1] << 8; q += 2;
        for (int k = 0; k < c && np < 512; k++) { pool[np++] = (char *)b + q; q += strlen((char *)b + q) + 1; }
        break;
    }
    /* 1) a posição 3 (online) abre o Freeride; a 4 (LAN) fica como no original */
    int arg = 0;
    for (int i = 0; i < n; i++) {
        if (a[i].op != 0x83) continue;
        uint8_t *q = memmem(b + a[i].off, a[i].len, "SetPlayModeMM\0OnlineRanked", 27);
        if (q) { memcpy(q + 14, "FreerideMode", 12); arg++; }
    }
    /* a linha do menu de testes: a tela mostra 9 linhas, ou 10 com AllowQAMenu ligado
       (push da constante e do número 0.0, com a palavra alta primeiro) */
    for (int i = 0; i < n; i++) {
        uint8_t *q = b + a[i].off;
        if (a[i].op != 0x96 || a[i].len != 14 || q[3] != 8 || q[5] != 6 || q[4] >= np || strcmp(pool[q[4]], "AllowQAMenu")) continue;
        q[8] = 0xF0; q[9] = 0x3F; break;   /* 1.0 */
    }
    /* 2) os textos do item online, na tabela de constantes, viram os do modo Sem Limites */
    Buf cp = {0}; int txt = 0, ci = -1;
    for (int i = 0; i < n && ci < 0; i++) if (a[i].op == 0x88) ci = i;
    if (ci >= 0) {
        b16(&cp, np);
        for (int k = 0; k < np; k++) {
            const char *s = pool[k];
            if (!strcmp(s, "TEXT_ONLINE_PLAY")) { s = pt ? "$Sem Limites" : "$No Limits"; txt++; }
            else if (!strcmp(s, "TEXT_HELP_ONLINE_PLAY")) { s = pt ? "$Ande por onde quiser, dentro e fora da pista, sem limites." : "$Ride anywhere you want, on and off the track, with no limits."; txt++; }
            else if (!pt && !strcmp(s, "TEXT_LAN_PLAY")) s = "$Local Multiplayer";   /* em português o nome vem de textos/pt.tsv */
            bput(&cp, s, strlen(s) + 1);
        }
    }
    if (arg != 1 || txt != 2) { free(cp.b); free(a); return 0; }
    for (int i = 0; i < n; i++) {
        if (i == ci) { b8(out, 0x88); b16(out, cp.n); bput(out, cp.b, cp.n); }
        else bput(out, b + a[i].off, a[i].len);
    }
    free(cp.b);
    /* sobra depois da última ação (não deve haver) */
    if (n && a[n - 1].off + a[n - 1].len < len) bput(out, b + a[n - 1].off + a[n - 1].len, len - a[n - 1].off - a[n - 1].len);
    free(a);
    return 1;
}
static int patch_main_menu(const uint8_t *in, size_t n, int pt, Buf *out) {
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int done = 0;
    while (next_tag(&t)) {
        if (t.code == 12 && !done && memmem(in + t.body, t.len, "TEXT_ONLINE_PLAY", 16)) {
            uint8_t *cp = malloc(t.len); memcpy(cp, in + t.body, t.len);
            Buf body = {0};
            if (patch_actions_mainmenu(cp, t.len, pt, &body)) { btag(out, 12, &body); done = 1; free(body.b); free(cp); continue; }
            free(body.b); free(cp);
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!done) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* ---------- Lobby.gfx: uma cor para cada jogador ----------
   A barra de cada vaga (o clipe com os quadros "slotfullnotselected"...) só tem
   dois visuais para vaga ocupada. Ganha mais 32 quadros: "c0" a "c15", um por cor,
   e "s0" a "s15", os mesmos com a borda forte da barra escolhida. Quem manda ir
   para eles é F_4d8220 (lan.c). A barra nova é desenhada em cinza, em faixas, com
   o contorno da original, e pintada pela cor do quadro; a borda fica por baixo. */
#define BAR_ID   0x7000   /* números de forma livres no arquivo */
#define EDGE_ID  0x7001
#define BAR_N    12       /* faixas */
#define BAR_X0   11.0
#define BAR_X1   398.6
#define BAR_Y0   13.8
#define BAR_Y1   53.8
const uint32_t rt_lan_colors[16] = { 0xaf080a, 0x0c54be, 0x188224, 0xd67006, 0x781ea0, 0x00828c, 0xc41e6e, 0xaa8c00,
                                     0x5a3214, 0x4a5a6a, 0x64a00a, 0xe05a50, 0x28288c, 0x009664, 0xa06ec8, 0x303030 };
int g_lobby_bars;   /* 1 = a tela em uso tem os quadros c0.. e s0.. */
typedef struct { double x, y; } Pt;
/* contorno no sentido do relógio, em pixels da forma original, com folga g para fora */
static int bar_outline(Pt *p, double g) {
    static const Pt C[] = { {12, 53.8}, {10.9, 38.7}, {13.5, 26.6}, {19.1, 18}, {29.6, 13.8}, {398.6, 13.8}, {397, 23}, {393.3, 30.8}, {388.5, 38.8}, {383.3, 45}, {377.5, 50}, {370.8, 53.8} };
    const double cx = (BAR_X0 + BAR_X1) / 2, cy = (BAR_Y0 + BAR_Y1) / 2, kx = 1 + 2 * g / (BAR_X1 - BAR_X0), ky = 1 + 2 * g / (BAR_Y1 - BAR_Y0);
    int n = sizeof C / sizeof C[0];
    for (int i = 0; i < n; i++) p[i] = (Pt){ cx + (C[i].x - cx) * kx, cy + (C[i].y - cy) * ky };
    return n;
}
static int tw(double v) { return (int)(v * 20 + (v < 0 ? -0.5 : 0.5)); }
static int nbits(int v) { int n = 1; for (unsigned a = v < 0 ? ~v : v; a; a >>= 1) n++; return n; }
static void bedge(BW *w, int x, int y, int f0, int f1) {   /* anda até (x,y) e escolhe os dois lados */
    int n = nbits(x), m = nbits(y); if (m > n) n = m;
    bw(w, 0, 1); bw(w, 7, 5); bw(w, n, 5); bw(w, x, n); bw(w, y, n); bw(w, f0, 4); bw(w, f1, 4);
}
static void bseg(BW *w, int dx, int dy) {
    if (!dx && !dy) return;
    int n = nbits(dx), m = nbits(dy); if (m > n) n = m; if (n < 2) n = 2;
    bw(w, 3, 2); bw(w, n - 2, 4); bw(w, 1, 1); bw(w, dx, n); bw(w, dy, n);
}
static void bar_shape(Buf *o, int id, int strips, double grow) {
    Pt p[24]; int n = bar_outline(p, grow); double cut[BAR_N + 1];
    for (int i = 0; i <= strips; i++) cut[i] = BAR_X0 - 2 + (BAR_X1 - BAR_X0 + 4) * i / strips;
    Buf s = {0}; BW w = { &s, 0, 0 };
    b16(&s, id);
    bw(&w, 15, 5); bw(&w, 0, 15); bw(&w, 512 * 20, 15); bw(&w, 0, 15); bw(&w, 64 * 20, 15); bwflush(&w);
    b8(&s, strips);
    for (int i = 0; i < strips; i++) {   /* claro na esquerda, escuro perto da ponta */
        double t = (i + 0.5) / strips; int v = strips == 1 ? 255 : (int)(t < 0.35 ? 255 - 35 * t / 0.35 : t < 0.8 ? 220 - 45 * (t - 0.35) / 0.45 : 175 + 45 * (t - 0.8) / 0.2);
        b8(&s, 0); b8(&s, v); b8(&s, v); b8(&s, v); b8(&s, 255);
    }
    b8(&s, 0);                          /* sem traço */
    bw(&w, 4, 4); bw(&w, 0, 4);
    for (int i = 0; i < n; i++) {       /* contorno, cortado onde muda de faixa: a faixa fica à direita (lado 1) */
        Pt a = p[i], b = p[(i + 1) % n]; int dir = b.x > a.x ? 1 : -1;
        while (1) {
            int k = 0; double mid = dir > 0 ? a.x + 1e-6 : a.x - 1e-6;
            while (k < strips - 1 && mid > cut[k + 1]) k++;
            double lim = dir > 0 ? cut[k + 1] : cut[k]; Pt e = b;
            int more = dir > 0 ? b.x > lim + 1e-6 : b.x < lim - 1e-6;
            if (more) e = (Pt){ lim, a.y + (b.y - a.y) * (lim - a.x) / (b.x - a.x) };
            bedge(&w, tw(a.x), tw(a.y), 0, k + 1); bseg(&w, tw(e.x) - tw(a.x), tw(e.y) - tw(a.y));
            if (!more) break;
            a = e;
        }
    }
    for (int k = 1; k < strips; k++) {  /* divisas, de cima para baixo: à direita de quem desce fica a faixa anterior */
        double y0 = 1e9, y1 = -1e9;
        for (int i = 0; i < n; i++) {
            Pt a = p[i], b = p[(i + 1) % n];
            if ((a.x - cut[k]) * (b.x - cut[k]) > 0 || a.x == b.x) continue;
            double y = a.y + (b.y - a.y) * (cut[k] - a.x) / (b.x - a.x);
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        bedge(&w, tw(cut[k]), tw(y0), k + 1, k); bseg(&w, 0, tw(y1) - tw(y0));
    }
    bw(&w, 0, 6); bwflush(&w);
    btag(o, 32, &s); free(s.b);
}
static void bcolor(Buf *s, int r, int g, int b, int a) {   /* multiplicadores, 256 = 1 */
    BW w = { s, 0, 0 };
    bw(&w, 0, 1); bw(&w, 1, 1); bw(&w, 11, 4); bw(&w, r, 11); bw(&w, g, 11); bw(&w, b, 11); bw(&w, a, 11); bwflush(&w);
}
static void bar_frames(Buf *o, const uint8_t *mtx, size_t nm, const uint8_t *txt[2], const size_t ntxt[2]) {
    for (int f = 0; f < 32; f++) {
        char lab[8]; snprintf(lab, sizeof lab, "%c%d", f < 16 ? 'c' : 's', f & 15); tag_str(o, 43, lab);
        uint32_t c = rt_lan_colors[f & 15];
        for (int k = 0; k < 2; k++) {   /* 4: borda; 5: barra */
            Buf s = {0}; b8(&s, f ? 9 : 14); b16(&s, 4 + k);
            if (!f) { b16(&s, k ? BAR_ID : EDGE_ID); bput(&s, mtx, nm); }
            if (k) { int m = f < 16 ? 0 : 30; bcolor(&s, ((c >> 16) + m) * 256 / 220, ((c >> 8 & 255) + m) * 256 / 220, ((c & 255) + m) * 256 / 220, 256); }
            else bcolor(&s, 256, 256, 256, f < 16 ? 110 : 256);
            btag(o, 26, &s); free(s.b);
        }
        if (!f) for (int k = 0; k < 2; k++) bput(o, txt[k], ntxt[k]);
        b16(o, 1 << 6);
    }
}
static size_t mtx_len(const uint8_t *b) {   /* bytes de uma matriz do Flash */
    size_t p = 0;
#define BITS(n) ({ unsigned v_ = 0; for (int i_ = 0; i_ < (n); i_++, p++) v_ = v_ << 1 | (b[p >> 3] >> (7 - (p & 7)) & 1); v_; })
    for (int k = 0; k < 2; k++) if (BITS(1)) { int n = BITS(5); p += 2 * n; }
    int n = BITS(5); p += 2 * n;
#undef BITS
    return (p + 7) / 8;
}
static int patch_lobby(const uint8_t *in, size_t n, Buf *out) {
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int bar = 0, txt = 0;
    while (next_tag(&t)) {
        const uint8_t *b = in + t.body;
        if (t.code == 39 && !bar && t.len > 40 && memmem(b, t.len, "slotfullselected", 17)) {
            Tag q = { in, t.body + 4, t.body + t.len }; int frame = 1; size_t end = 0;
            const uint8_t *mtx = NULL, *tx[2] = { NULL, NULL }; size_t nm = 0, nt[2] = { 0, 0 };
            while (next_tag(&q)) {
                const uint8_t *c = in + q.body;
                if (q.code == 1) frame++;
                if (!q.code) { end = q.hdr; break; }
                int d = q.code == 26 && q.len > 7 ? c[1] | c[2] << 8 : q.code == 70 && q.len > 8 ? c[2] | c[3] << 8 : 0;
                if (frame == 1 && (d == 6 || d == 7)) { tx[d - 6] = in + q.hdr; nt[d - 6] = q.pos - q.hdr; }
                if (frame == 2 && d == 5 && q.code == 26 && (c[0] & 7) == 7) { mtx = c + 5; nm = mtx_len(mtx); }
            }
            if (!end || !mtx || !tx[0] || !tx[1]) return 0;
            bar_shape(out, BAR_ID, BAR_N, 0); bar_shape(out, EDGE_ID, 1, 1.3);
            Buf s = {0}; int frames = b[2] | b[3] << 8;
            bput(&s, b, 2); b16(&s, frames + 32); bput(&s, b + 4, end - t.body - 4);
            bar_frames(&s, mtx, nm, tx, nt); b16(&s, 0);
            btag(out, 39, &s); free(s.b); bar = 1; continue;
        }
        if (t.code == 59 && memmem(b, t.len, "SetUpBar", 9)) {   /* o nome fica branco em toda vaga ocupada */
            size_t at = out->n + (t.body - t.hdr); static const uint8_t G[5] = { 7, 0xcc, 0xcc, 0xcc, 0 };
            bput(out, in + t.hdr, t.pos - t.hdr);
            for (uint8_t *q = out->b + at, *e = out->b + out->n; (q = memmem(q, (size_t)(e - q), G, 5)); q += 5) { memset(q + 1, 255, 3); txt++; }
            continue;
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!bar || txt != 2) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* ---------- LobbyOptions.gfx e CreateMatch.gfx: "Mostrar nomes na corrida" ----------
   Mais uma linha no fim dos ajustes do host (OptionSet0 e OptionSet0_Champ), igual à
   das colisões. O comando dela é o mesmo das outras, com a posição 4: F_4d96a0 (lan.c).
   Na tela de criar sala (create = 1) a lista é OptionSet1, e o jogo lê os valores
   ao sair da tela, como faz com as colisões: F_4d5040 (lan.c). */
int g_names_row;    /* 1 = a tela em uso tem a linha nova */
int g_create_row;   /* o mesmo, na tela de criar sala */
static void push_str(Buf *a, const char *s) { b8(a, 0); bput(a, s, strlen(s) + 1); }
static void push_int(Buf *a, uint32_t v) { b8(a, 7); b32(a, v); }
static void act_push(Buf *o, Buf *a) { b8(o, 0x96); b16(o, a->n); bput(o, a->b, a->n); a->n = 0; }
static void names_item(Buf *o, int pt, int create) {
    Buf a = {0};
    push_str(&a, "TEXT_ON"); push_str(&a, "TEXT_OFF"); push_int(&a, 2); push_str(&a, create ? "SetCustomOptions" : "SetOption"); act_push(o, &a); b8(o, 0x1c);
    b8(&a, 2); push_str(&a, create ? "StartCreate" : "ChangeSettingsSelect"); act_push(o, &a); b8(o, 0x1c);
    push_str(&a, "ButtonID"); act_push(o, &a); b8(o, 0x1c);
    push_str(&a, create ? "AB" : "B"); act_push(o, &a); b8(o, 0x4e);
    if (create) {
        push_str(&a, "ButtonID"); act_push(o, &a); b8(o, 0x1c);
        push_str(&a, "LR"); act_push(o, &a); b8(o, 0x4e); b8(o, 0x47);
    }
    push_str(&a, pt ? "$Mostra no rodapé da corrida o nome de cada jogador, com a cor dele na sala." : "$Shows each player's name at the bottom of the race, in their lobby colour.");
    push_str(&a, pt ? "$Mostrar nomes na corrida" : "$Show Names in Race");
    push_str(&a, "EnumBar"); push_int(&a, 10); act_push(o, &a); b8(o, 0x42);
    free(a.b);
}
/* Sem Limites: a tela de criar sala com outra lista. Três funções novas na linha do
   tempo principal, chamadas por F_4f9600 (semlimites.c) antes de a tela aparecer:
   NoLimits monta a lista do modo, LanOptions devolve a da sala, e StartNL é o botão A
   das linhas (vai às pistas; os outros botões seguem o caminho normal). */
static void func(Buf *o, const char *name, const char *arg, const Buf *code) {   /* nome = function (arg) { code } */
    Buf a = {0}; push_str(&a, name); act_push(o, &a);
    b8(&a, 0); b16(&a, arg ? 1 : 0); if (arg) bput(&a, arg, strlen(arg) + 1);
    b16(&a, code->n); b8(o, 0x9b); b16(o, a.n); bput(o, a.b, a.n); free(a.b);
    bput(o, code->b, code->n); b8(o, 0x1d);
}
static void call_ctl(Buf *o, Buf *a, const char *fn) {   /* theController_mc.fn(o que está na pilha) */
    push_str(a, "_root"); act_push(o, a); b8(o, 0x1c); push_str(a, "theController_mc"); act_push(o, a); b8(o, 0x4e);
    push_str(a, fn); act_push(o, a); b8(o, 0x52); b8(o, 0x17);
}
static void go_func(Buf *o, const char *name, const char *go, size_t n) {   /* o botão A de uma linha abre outra tela */
    Buf f = {0}, a = {0};
    push_str(&a, "zSelect"); act_push(&f, &a); b8(&f, 0x1c); b8(&f, 0x12);       /* if (!zSelect) return false; */
    b8(&f, 0x9d); b16(&f, 2); b16(&f, 3 + n + 6);
    b8(&f, 0x83); b16(&f, n); bput(&f, go, n);
    for (int r = 1; r >= 0; r--) { b8(&a, 5); b8(&a, r); act_push(&f, &a); b8(&f, 0x3e); }
    func(o, name, "zSelect", &f); free(f.b); free(a.b);
}
/* start = a função do botão A; NULL: a linha só tem ◀ ▶ e B */
static void nl_row(Buf *o, const char *title, const char *help, const char *const *val, int n, const char *start) {
    Buf a = {0};
    for (int i = n - 1; i >= 0; i--) push_str(&a, val[i]);
    push_int(&a, n); push_str(&a, "SetCustomOptions"); act_push(o, &a); b8(o, 0x1c);
    b8(&a, 2); push_str(&a, start ? start : "SpeedA"); act_push(o, &a); b8(o, 0x1c);
    push_str(&a, "ButtonID"); act_push(o, &a); b8(o, 0x1c); push_str(&a, start ? "AB" : "B"); act_push(o, &a); b8(o, 0x4e);
    push_str(&a, "ButtonID"); act_push(o, &a); b8(o, 0x1c); push_str(&a, "LR"); act_push(o, &a); b8(o, 0x4e); b8(o, 0x47);
    push_str(&a, help); push_str(&a, title); push_str(&a, "EnumBar"); push_int(&a, 8 + n); act_push(o, &a); b8(o, 0x42);
    free(a.b);
}
static void no_limits(Buf *o, int pt) {
    static const char *const BAR[2][2] = { { "$Full", "$Normal" }, { "$Cheio", "$Normal" } };   /* a primeira de cada linha é o padrão */
    const char *dur[10]; char mt[9][12]; static const int M[9] = { 3, 4, 5, 6, 7, 8, 9, 10, 15 };
    for (int i = 0; i < 9; i++) { snprintf(mt[i], sizeof mt[i], "$%d min", M[i]); dur[i + 1] = mt[i]; }
    dur[0] = pt ? "$Sem Limites" : "$No Limits";
    Buf f = {0}, a = {0};
    static const char *const RST[2][2] = { { "$No", "$Yes" }, { "$Não", "$Sim" } };
    static const char GO[] = "FSCommand:LayerGosub\0trackselect";
    go_func(o, "StartNL", GO, sizeof GO);
    nl_row(&f, pt ? "$Restauração automática" : "$Automatic Reset",
        pt ? "$Não: depois de uma queda, o piloto volta andando para o ATV. Acelere para voltar à pista." : "$No: after a crash, the rider walks back to the ATV. Accelerate to return to the track.", RST[pt != 0], 2, "StartNL");
    nl_row(&f, pt ? "$Barra de Adrenalina" : "$Thrill Bar",
        pt ? "$Cheio: nitro infinito, com a manobra especial sempre pronta." : "$Full: unlimited boost, with the special trick always ready.", BAR[pt != 0], 2, "StartNL");
    nl_row(&f, pt ? "$Duração" : "$Duration",
        pt ? "$Escolha a duração do evento. Ao sair antes do fim, o placar final também aparece." : "$Choose how long the event lasts. If you leave early, the final results still appear.", dur, 10, "StartNL");
    push_int(&a, 3); act_push(&f, &a); b8(&f, 0x42);                              /* [linha, linha, linha] */
    push_str(&a, "nlList"); act_push(&f, &a); b8(&f, 0x4d); b8(&f, 0x1d);         /* nlList = lista */
    push_int(&a, 3); push_str(&a, "nlList"); act_push(&f, &a); b8(&f, 0x1c); push_int(&a, 2); call_ctl(&f, &a, "SetOptionList");
    push_str(&a, pt ? "$Sem Limites" : "$No Limits"); push_int(&a, 1); call_ctl(&f, &a, "SetScreenTitle");
    func(o, "NoLimits", NULL, &f); f.n = 0;
    push_int(&a, 4); push_str(&a, "OptionSet1"); act_push(&f, &a); b8(&f, 0x1c); push_int(&a, 2); call_ctl(&f, &a, "SetOptionList");
    push_str(&a, "TEXT_SESSION_SETUP"); push_int(&a, 1); call_ctl(&f, &a, "SetScreenTitle");
    func(o, "LanOptions", NULL, &f); f.n = 0;
    /* tela do velocímetro, aberta por Opções */
    static const char *const YES[2][2] = { { "$Yes", "$No" }, { "$Sim", "$Não" } };
    b8(&a, 5); b8(&a, 0); act_push(&f, &a); b8(&f, 0x3e); func(o, "SpeedA", "zSelect", &f); f.n = 0;   /* return false */
    nl_row(&f, pt ? "$Marchas" : "$Gears", pt ? "$Mostra a marcha engatada." : "$Shows the current gear.", YES[pt != 0], 2, NULL);
    nl_row(&f, pt ? "$Rotação por minuto" : "$Engine RPM", pt ? "$Mostra a rotação do motor em uma escala de barras." : "$Shows the engine speed as a row of bars.", YES[pt != 0], 2, NULL);
    nl_row(&f, pt ? "$Velocidade" : "$Speed", pt ? "$Mostra a velocidade. Com as três opções em Não, o velocímetro fica desligado." : "$Shows your speed. With all three set to No, the speedometer is off.", YES[pt != 0], 2, NULL);
    push_int(&a, 3); act_push(&f, &a); b8(&f, 0x42);
    push_str(&a, "spList"); act_push(&f, &a); b8(&f, 0x4d); b8(&f, 0x1d);
    push_int(&a, 3); push_str(&a, "spList"); act_push(&f, &a); b8(&f, 0x1c); push_int(&a, 2); call_ctl(&f, &a, "SetOptionList");
    push_str(&a, pt ? "$Velocímetro" : "$Speedometer"); push_int(&a, 1); call_ctl(&f, &a, "SetScreenTitle");
    func(o, "SpeedOptions", NULL, &f);
    free(f.b); free(a.b);
}
/* tamanho de um valor de uma ação "push"; em s, o texto dele, se for texto */
static size_t push_val(const uint8_t *b, size_t p, size_t end, char **pool, int np, const char **s) {
    *s = NULL;
    switch (b[p]) {
    case 0: *s = (const char *)b + p + 1; return 2 + strnlen(*s, end - p - 1);
    case 1: case 7: return 5;
    case 2: case 3: return 1;
    case 4: case 5: return 2;
    case 6: return 9;
    case 8: if (b[p + 1] < np) *s = pool[b[p + 1]]; return 2;
    case 9: { int k = b[p + 1] | b[p + 2] << 8; if (k < np) *s = pool[k]; return 3; }
    }
    return end - p;
}
static int is_set(const char *s, int create) {
    return s && (create ? !strcmp(s, "OptionSet1") : !strcmp(s, "OptionSet0") || !strcmp(s, "OptionSet0_Champ"));
}
static int patch_options(const uint8_t *in, size_t n, int pt, int create, Buf *out) {
    const char *mark = create ? "OptionSet1" : "OptionSet0_Champ"; int rows = create ? 3 : 4, want = create ? 1 : 2;
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int lists = 0, sizes = 0, uses = 0;
    while (next_tag(&t)) {
        if (t.code != 12 || !memmem(in + t.body, t.len, mark, strlen(mark) + 1)) {
            bput(out, in + t.hdr, t.pos - t.hdr);
            if (!t.code) break;
            continue;
        }
        uint8_t *b = malloc(t.len); memcpy(b, in + t.body, t.len);
        Act *a; int na = list_actions(b, 0, t.len, &a); char *pool[512]; int np = 0; Buf body = {0}; size_t end = 0;
        int open = 0;   /* 1 = montando uma das duas listas */
        for (int i = 0; i < na; i++) {
            size_t p = a[i].off, e = p + a[i].len; end = e;
            if (a[i].op == 0x88 && !np) {
                size_t q = p + 5; int c = b[p + 3] | b[p + 4] << 8;
                for (int k = 0; k < c && np < 512 && q < e; k++) { pool[np++] = (char *)b + q; q += strnlen((char *)b + q, e - q) + 1; }
            }
            if (a[i].op == 0x96) {
                const char *s; size_t q = p + 3, l = push_val(b, q, e, pool, np, &s);
                if (is_set(s, create) && q + l < e) {          /* 'nome' 'TEXT_OFF' ...: a linha nova entra no fundo da pilha = fim da lista */
                    Buf v = {0}; bput(&v, b + q, l); act_push(&body, &v);
                    names_item(&body, pt, create);
                    bput(&v, b + q + l, e - q - l); act_push(&body, &v); free(v.b);
                    open = 1; lists++; continue;
                }
                if (b[q] == 7 && b[q + 1] == rows) { /* 4 'OptionSet0': quantas linhas a tela usa */
                    const char *s2 = NULL; if (q + 5 < e) push_val(b, q + 5, e, pool, np, &s2);
                    if (is_set(s2, create)) { b[q + 1]++; uses++; }
                    else if (open && q + 5 == e && i + 1 < na && a[i + 1].op == 0x42) { b[q + 1]++; sizes++; open = 0; }
                }
            }
            if (!a[i].op && create) no_limits(&body, pt);
            bput(&body, b + p, e - p);
        }
        if (end < t.len) bput(&body, b + end, t.len - end);
        btag(out, 12, &body); free(body.b); free(a); free(b);
    }
    if (lists != want || sizes != want || uses != want) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* ---------- OptionsScreen.gfx: "Velocímetro", antes dos Créditos ----------
   A linha entra na posição 4 e os Créditos passam para a 5. Ela abre a tela 0x2b (criar sala),
   que F_4d4de0 (sl_open, semlimites.c) monta com SpeedOptions quando vem de Opções. */
static void speed_item(Buf *o, int pt) {
    Buf a = {0};
    b8(&a, 2); b8(&a, 2); push_str(&a, "SpeedOpen"); act_push(o, &a); b8(o, 0x1c);
    push_str(&a, "ButtonID"); act_push(o, &a); b8(o, 0x1c); push_str(&a, "AB"); act_push(o, &a); b8(o, 0x4e);
    push_str(&a, pt ? "$Escolha o que o velocímetro mostra durante a corrida." : "$Choose what the speedometer shows while you ride.");
    push_str(&a, pt ? "$Velocímetro" : "$Speedometer");
    push_str(&a, "Bar"); push_int(&a, 7); act_push(o, &a); b8(o, 0x42);
    free(a.b);
}
static int patch_optscreen(const uint8_t *in, size_t n, int pt, Buf *out) {
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int cred = 0, row = 0, size = 0, use = 0;
    while (next_tag(&t)) {
        if (t.code != 12 || !memmem(in + t.body, t.len, "OptionInfo", 11)) {
            bput(out, in + t.hdr, t.pos - t.hdr);
            if (!t.code) break;
            continue;
        }
        uint8_t *b = malloc(t.len); memcpy(b, in + t.body, t.len);
        Act *a; int na = list_actions(b, 0, t.len, &a), open = 0; char *pool[512]; int np = 0; Buf body = {0}; size_t end = 0;
        for (int i = 0; i < na; i++) {
            size_t p = a[i].off, e = p + a[i].len; end = e;
            if (a[i].op == 0x88 && !np) {
                size_t q = p + 5; int c = b[p + 3] | b[p + 4] << 8;
                for (int k = 0; k < c && np < 512 && q < e; k++) { pool[np++] = (char *)b + q; q += strnlen((char *)b + q, e - q) + 1; }
            }
            if (a[i].op == 0x96) {
                const char *s; size_t q = p + 3, l = push_val(b, q, e, pool, np, &s), q2 = q + l;
                if (s && !strcmp(s, "OptionInfo") && q2 < e && !open) {   /* começo da lista: antes, a função que abre a tela do velocímetro */
                    static const char GO[] = "FSCommand:LayerGosub\0creatematch";
                    go_func(&body, "SpeedOpen", GO, sizeof GO);
                    open = 1;
                }
                if (b[q] == 4 && q2 + 5 == e && b[q2] == 7 && b[q2 + 1] == 4 && !open && i + 1 < na && a[i + 1].op == 0x66) { b[q2 + 1] = 5; cred++; }
                if (b[q] == 7 && b[q + 1] == 5 && open) {
                    const char *s2 = NULL; if (q2 < e) push_val(b, q2, e, pool, np, &s2);
                    if (q2 == e && i + 1 < na && a[i + 1].op == 0x42) { b[q + 1] = 6; size++; }
                    else if (s2 && !strcmp(s2, "OptionInfo")) { b[q + 1] = 6; use++; }
                }
            }
            bput(&body, b + p, e - p);
            if (a[i].op == 0x42 && open == 1) { speed_item(&body, pt); row++; open = 2; }   /* os Créditos entram primeiro: são o fim da lista */
        }
        if (end < t.len) bput(&body, b + end, t.len - end);
        btag(out, 12, &body); free(body.b); free(a); free(b);
    }
    if (cred != 1 || row != 1 || size != 1 || use != 1) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

static size_t swf_hdr(const uint8_t *in, size_t n);
/* ---------- EventSelect.gfx: a explicação do 4o cartão (Freeride) ----------
   O texto do rodapé era fixo, o das salas. Passa a vir da variável frHlp, que
   F_4f9600 (semlimites.c) preenche: a sala continua com o dela e o Treino ganha o seu. */
int g_event_help;
static int patch_event(const uint8_t *in, size_t n, Buf *out) {
    static const char OLD[] = "\x83\x29\0FSCommand:PB_HelpText\0TEXT_HELP_FREERIDE";
    Buf a = {0}, o = {0};
    push_str(&a, "FSCommand:PB_HelpText"); push_str(&a, "_root.frHlp"); act_push(&o, &a); b8(&o, 0x1c); b8(&o, 0x9a); b16(&o, 1); b8(&o, 0);
    bput(out, in, n);
    uint8_t *q = n > 30 && !memcmp(in, "GFX", 3) && o.n == sizeof OLD ? memmem(out->b, n, OLD, sizeof OLD) : NULL;
    int ok = q && !memmem(q + 1, out->b + n - q - 1, OLD, sizeof OLD);
    if (ok) memcpy(q, o.b, o.n);   /* mesmo tamanho: nenhum salto muda */
    /* "Nível da IA / None" no cartão do Freeride: são os textos de rascunho dos campos. Nos
       outros três cartões o jogo escreve por cima deles; no quarto, no Treino, ninguém escreve. */
    size_t hdr = ok ? swf_hdr(in, n) : 0;
    if (hdr && hdr < n) for (Tag t = { in, hdr, n }; next_tag(&t); ) {
        static const char *const W[] = { "TEXT_Ai_DIFFICULTY", "None" };
        if (t.code == 37) for (int i = 0; i < 2; i++) { size_t w = strlen(W[i]); if (t.len > w + 1 && !memcmp(in + t.body + t.len - w - 1, W[i], w + 1)) memset(out->b + t.body + t.len - w - 1, ' ', w); }
    }
    free(a.b); free(o.b);
    return ok;
}

/* ---------- FreerideResults.gfx: placar de um piloto só ----------
   Cada quadro do placar (nitro, pontos, dano, tempo) tem duas linhas; sozinho na pista
   a segunda ficava com o traço. Uma máscara na profundidade 1 corta o quadro abaixo da
   primeira linha, menos na ponta esquerda, onde fica a faixa com o nome do quadro. */
#define MASK_ID 0x7002
static int patch_results(const uint8_t *in, size_t n, Buf *out) {
    if (n < 30 || memcmp(in, "GFX", 3)) return 0;
    size_t hdr = swf_hdr(in, n); if (!hdr || hdr >= n) return 0;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int done = 0;
    while (next_tag(&t)) {
        const uint8_t *b = in + t.body;
        if (t.code == 37) {   /* textos de rascunho dos campos ("dummy", "Biggest Air"), que piscavam antes dos de verdade */
            static const char *const W[] = { "dummy", "Biggest Air", "1st", "2nd" };
            size_t at = out->n; bput(out, in + t.hdr, t.pos - t.hdr);
            for (int i = 0; i < 4; i++) { size_t w = strlen(W[i]); if (t.len > w + 1 && !memcmp(b + t.len - w - 1, W[i], w)) memset(out->b + at + (t.body - t.hdr) + t.len - w - 1, ' ', w); }
            continue;
        }
        if (t.code == 39 && !done && t.len > 40 && memmem(b, t.len, "row2_col1_text", 15) && memmem(b, t.len, "large_floral_mc", 16)) {
            Tag q = { in, t.body + 4, t.body + t.len }; Buf s = {0}, x = {0}; int d1 = 0, d2 = 0, frame = 1;
            bput(&s, b, 4);
            while (next_tag(&q)) {
                const uint8_t *c = in + q.body; int d = q.code == 26 && q.len > 5 ? c[1] | c[2] << 8 : 0;
                if (q.code == 1) frame++;
                if (d == 1 || d == 2) {
                    if (frame != 1 || (c[0] & 1)) { d1 = -9; break; }
                    if (d == 1) { b8(&x, 0x42); b16(&x, 1); b16(&x, MASK_ID); b16(&x, 60); btag(&s, 26, &x); x.n = 0; d1++; } else d2++;
                    bput(&x, c, q.len); x.b[1] = d + 1; btag(&s, 26, &x); x.n = 0; continue;
                }
                if (d == 3) { d1 = -9; break; }
                bput(&s, in + q.hdr, q.pos - q.hdr);
                if (!q.code) break;
            }
            if (d1 == 1 && d2 == 1) {
                static const int P[6][2] = { { -490, -212 }, { 492, -212 }, { 492, -160 }, { -248, -160 }, { -248, -110 }, { -490, -110 } };
                BW w = { &x, 0, 0 };
                b16(&x, MASK_ID);
                bw(&w, 15, 5); bw(&w, -490 * 20, 15); bw(&w, 492 * 20, 15); bw(&w, -212 * 20, 15); bw(&w, -110 * 20, 15); bwflush(&w);
                b8(&x, 1); b8(&x, 0); b32(&x, 0xffffffff); b8(&x, 0);
                bw(&w, 4, 4); bw(&w, 0, 4);
                bedge(&w, P[0][0] * 20, P[0][1] * 20, 0, 1);
                for (int i = 0; i < 6; i++) bseg(&w, (P[(i + 1) % 6][0] - P[i][0]) * 20, (P[(i + 1) % 6][1] - P[i][1]) * 20);
                bw(&w, 0, 6); bwflush(&w);
                btag(out, 32, &x); btag(out, 39, &s); done = 1;
            }
            free(s.b); free(x.b);
            if (done) continue;
            return 0;
        }
        bput(out, in + t.hdr, t.pos - t.hdr);
        if (!t.code) break;
    }
    if (!done) return 0;
    uint32_t L = out->n; memcpy(out->b + 4, &L, 4);
    return 1;
}

/* ---------- RecordsTable.gfx: tabela do Ranking ----------
   As setas ao lado do título trocavam entre recordes do mundo, de amigos e locais, no
   servidor online: no PC nenhuma tecla faz isso, e saem da tela (ShowArrows passa a
   esconder sempre). O rodapé vinha da tela anterior, com um A que não faz nada: ao
   entrar, a tela agora pede só o B. Ao sair ela já devolvia A e B (TransitionOut).
   O nome da pista (campo com "TEXT_WY_R1") cresce até quase encher a faixa preta: 1,35 na
   largura e 1,6 na altura. O mais comprido, Sandy Mountain, ainda acaba antes do enfeite do título. */
static void track_name(Buf *o, const uint8_t *b, size_t len) {   /* o PlaceObject3 do campo, com a matriz nova */
    Buf s = {0}; size_t k = 6 + mtx_len(b + 6); BW w = { &s, 0, 0 };
    bput(&s, b, 6);
    bw(&w, 1, 1); bw(&w, 18, 5); bw(&w, (uint32_t)(1.35 * 65536), 18); bw(&w, (uint32_t)(1.6 * 65536), 18); bw(&w, 0, 1);
    bw(&w, 10, 5); bw(&w, (uint32_t)-174 & 0x3ff, 10); bw(&w, (uint32_t)-250 & 0x3ff, 10); bwflush(&w);
    bput(&s, b + k, len - k); btag(o, 70, &s); free(s.b);
}
static int patch_records(const uint8_t *in, size_t n, Buf *out) {
    static const char ON[] = "FSCommand:PB_BarOn", BT[] = "FSCommand:PB_Buttons\0" "2", TX[] = "FSCommand:PB_ButtonText\0;TEXT_BACK;;;";
    const size_t add = 3 + sizeof BT + 3 + sizeof TX;
    if (n < 30 || in[0] != 'G' || memcmp(in + 1, "FX", 2)) return 0;
    int nb = in[8] >> 3; size_t hdr = 8 + (5 + 4 * nb + 7) / 8 + 4;
    bput(out, in, hdr);
    Tag t = { in, hdr, n }; int bar = 0, arrows = 0, field = -1, name = 0;
    while (next_tag(&t)) {
        const uint8_t *c = in + t.body;
        if (t.code == 37 && t.len > 13 && memmem(c, t.len, "TEXT_WY_R1", 11)) field = c[0] | c[1] << 8;
        if (t.code == 39 && !name && field >= 0 && t.len > 4) {
            Tag q = { in, t.body + 4, t.body + t.len }; Buf s = {0}; size_t at = t.body;
            while (!name && next_tag(&q)) {
                const uint8_t *d = in + q.body;
                if (q.code != 70 || q.len < 30 || (d[0] & 7) != 6 || (d[4] | d[5] << 8) != field) continue;
                bput(&s, in + at, q.hdr - at); track_name(&s, d, q.len); at = q.pos; name = 1;
            }
            if (name) { bput(&s, in + at, t.body + t.len - at); btag(out, 39, &s); free(s.b); continue; }
            free(s.b);
        }
        if (t.code != 59 || !memmem(in + t.body, t.len, "ShowArrows", 11) || !memmem(in + t.body, t.len, ON, sizeof ON)) {
            bput(out, in + t.hdr, t.pos - t.hdr);
            if (!t.code) break;
            continue;
        }
        uint8_t *b = malloc(t.len); memcpy(b, in + t.body, t.len);
        char *pool[256]; int np = 0; const char *nm = ""; size_t at = 0, cs_at = 0;   /* at: onde entram os comandos novos */
        for (size_t p = 2; p < t.len; ) {
            size_t cs, body, l = b[p] >= 0x80 ? p + 3 <= t.len ? 3 + (b[p + 1] | b[p + 2] << 8) : t.len : 1;
            if (p + l > t.len) break;
            if (b[p] == 0x88 && !np && l > 5) {
                int c = b[p + 3] | b[p + 4] << 8; size_t q = p + 5;
                for (int k = 0; k < c && np < 256 && q < p + l; k++) { pool[np++] = (char *)b + q; q += strnlen((char *)b + q, p + l - q) + 1; }
            }
            if (!fn_head(b, p, t.len, &cs, &body)) { nm = push_last(b, p, pool, np); p += l; continue; }
            size_t e = body + (b[cs] | b[cs + 1] << 8);
            if (!strcmp(nm, "ShowArrows")) {      /* _visible = zShow vira _visible = false */
                for (size_t q = body; q < e; q += b[q] >= 0x80 ? 3 + (b[q + 1] | b[q + 2] << 8) : 1) {
                    size_t z = q + 3 + (b[q + 1] | b[q + 2] << 8);
                    if (b[q] == 0x96 && z <= e && z - q > 6 && b[z - 2] == 4 && b[z - 1] == 2 && b[z] == 0x4f) { b[z - 2] = 5; b[z - 1] = 0; arrows++; }
                }
            }
            if (!strcmp(nm, "TransitionIn")) {
                for (size_t q = body; q < e; ) {
                    size_t z = q + (b[q] >= 0x80 ? 3 + (b[q + 1] | b[q + 2] << 8) : 1);
                    if (z > e) break;
                    if (b[q] == 0x83 && !memcmp(b + q + 3, ON, sizeof ON)) { at = z; cs_at = cs; bar++; }
                    else if (b[q] == 0x99 || b[q] == 0x9d) { bar = 9; }   /* um desvio aqui contaria bytes */
                    q = z;
                }
            }
            p = e; nm = "";
        }
        if (bar == 1 && arrows == 2) {
            int v = (b[cs_at] | b[cs_at + 1] << 8) + (int)add; b[cs_at] = v; b[cs_at + 1] = v >> 8;
            for (size_t p = 2; p < at; ) {        /* desvios de fora da função que passam por cima dela */
                size_t cs, body, l = b[p] >= 0x80 ? 3 + (b[p + 1] | b[p + 2] << 8) : 1;
                if (fn_head(b, p, t.len, &cs, &body)) { p = body + (b[cs] | b[cs + 1] << 8); continue; }
                if ((b[p] == 0x99 || b[p] == 0x9d) && l == 5) {
                    int j = (int16_t)(b[p + 3] | b[p + 4] << 8);
                    if ((long)(p + l) + j >= (long)at) { j += (int)add; if (j > 32767) { free(b); return 0; } b[p + 3] = j; b[p + 4] = j >> 8; }
                }
                p += l;
            }
            Buf s = {0}; bput(&s, b, at);
            b8(&s, 0x83); b16(&s, sizeof BT); bput(&s, BT, sizeof BT);
            b8(&s, 0x83); b16(&s, sizeof TX); bput(&s, TX, sizeof TX);
            bput(&s, b + at, t.len - at); btag(out, 59, &s); free(s.b);
        }
        free(b);
        if (bar != 1 || arrows != 2) return 0;
    }
    if (bar != 1 || !name) return 0;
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
    if (!strcasecmp(base, "Lobby.gfx")) which = 7;
    if (!strcasecmp(base, "LobbyOptions.gfx")) which = 8;
    if (!strcasecmp(base, "CreateMatch.gfx")) which = 9;
    if (!strcasecmp(base, "RecordsTable.gfx")) which = 10;
    int rt_solo_results(void);   /* semlimites.c */
    if (!strcasecmp(base, "FreerideResults.gfx") && rt_solo_results()) which = 11;   /* na sala fica o original */
    if (!strcasecmp(base, "EventSelect.gfx")) which = 12;
    if (!strcasecmp(base, "OptionsScreen.gfx")) which = 13;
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
    snprintf(dst, sizeof dst, "%s/gfxcache/v19_%d%s_%s%s", cache_dir, which, (which == 2 || which == 8 || which == 9 || which == 13) && pt ? "pt" : "", tag, base);
    struct stat ss, sd;
    if (stat(src, &ss)) return 0;
    if (!stat(dst, &sd) && sd.st_mtime >= ss.st_mtime && sd.st_size > 0) {
        if (which == 7) g_lobby_bars = 1;
        if (which == 8) g_names_row = 1;
        if (which == 9) g_create_row = 1;
        if (which == 12) g_event_help = 1;
        snprintf(out, n, "%s", dst); return 1;
    }
    FILE *f = fopen(src, "rb"); if (!f) return 0;
    uint8_t *in = malloc(ss.st_size);
    size_t got = fread(in, 1, ss.st_size, f); fclose(f);
    Buf o = {0}; int ok = 0;
    if (got == (size_t)ss.st_size && which == 1) ok = patch_prompt_bar(in, got, &o);
    if (got == (size_t)ss.st_size && which == 2) {
        ok = patch_main_menu(in, got, pt, &o);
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
    if (got == (size_t)ss.st_size && which == 7) ok = patch_lobby(in, got, &o);
    if (got == (size_t)ss.st_size && (which == 8 || which == 9)) ok = patch_options(in, got, pt, which == 9, &o);
    if (got == (size_t)ss.st_size && which == 10) ok = patch_records(in, got, &o);
    if (got == (size_t)ss.st_size && which == 11) ok = patch_results(in, got, &o);
    if (got == (size_t)ss.st_size && which == 12) ok = patch_event(in, got, &o);
    if (got == (size_t)ss.st_size && which == 13) ok = patch_optscreen(in, got, pt, &o);
    if (which >= 7) diag("telas", "%s: %s", base, ok ? "ajustada" : "arquivo diferente do esperado, fica o original");
    free(in);
    if (ok) {
        char tmp[4200]; snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        f = fopen(tmp, "wb");
        if (f && fwrite(o.b, 1, o.n, f) == o.n && !fclose(f) && !rename(tmp, dst)) { snprintf(out, n, "%s", dst); ok = 1; }
        else { if (f) fclose(f); ok = 0; }
    }
    free(o.b);
    if (which == 7) g_lobby_bars = ok;
    if (which == 8) g_names_row = ok;
    if (which == 9) g_create_row = ok;
    if (which == 12) g_event_help = ok;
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
