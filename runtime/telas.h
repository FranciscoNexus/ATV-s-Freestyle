#pragma once
/* conversa com as telas Flash do jogo (lan.c e semlimites.c) */
#include <stdio.h>
#include <string.h>
#include "rt.h"
static inline uint32_t scratch(void) {   /* 0: iterador; 0x70: referência; 0x80 em diante: conversa com as telas (movie_call) */
    static uint32_t p;
    if (!p) { p = rt_malloc(0x180); memset(M + p, 0, 0x180); }
    return p;
}
/* vt+0x48 do filme (nome, resultado, valores, quantos);
   cada valor tem 16 bytes: tipo (3 = número, 4 = texto) e o conteúdo em +8.
   O tipo do resultado é o pedido: 0x14 = "converta para texto" (o jogo usa quando não
   quer resposta); 0 = como vier. Com 0x14, o número lido era lixo, sempre perto de zero. */
static inline void val_num(uint32_t v, double d) { memset(M + v, 0, 16); WR32(v, 3); memcpy(M + v + 8, &d, 8); }
static inline void val_str(uint32_t v, uint32_t s) { memset(M + v, 0, 16); WR32(v, 4); WR32(v + 8, s); }
static inline double movie_call(CPU *c, uint32_t mv, const char *fn, uint32_t vals, uint32_t n) {
    uint32_t s = scratch(), a[4] = { s + 0x100, s + 0x80, vals, n };
    snprintf((char *)M + s + 0x100, 0x60, "%s%s", *fn == '_' ? "" : "_root.theController_mc.", fn);
    memset(M + s + 0x80, 0, 16); 
    c->ecx = mv; rt_guest_call(c, RD32(RD32(mv) + 0x48), 4, a);
    if (RD32(s + 0x80) == 2) return RD8(s + 0x88) != 0;
    if (RD32(s + 0x80) != 3) return -1;   /* sem resposta */
    double d; memcpy(&d, M + s + 0x88, 8); return d;
}
static inline void val_bool(uint32_t v, int on) { memset(M + v, 0, 16); WR32(v, 2); WR8(v + 8, on != 0); }
/* o filme de uma tela do menu, pelo guardador dele */
static inline uint32_t movie_of(uint32_t holder) { return holder ? RD32(holder + 4) : 0; }
