/* Velocímetro: o app desenha (SpeedView.java) o que o jogo já calcula para a moto do
   jogador: velocidade, marcha e rotação do motor. Aparece e some com a barra de adrenalina
   (da largada até a tela de fim, menos na tela da volta) e na manobra especial. O que ele mostra é escolhido em Opções >
   Velocímetro, no menu principal do jogo (telas em gfxpatch.c, abertura em semlimites.c). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "diag.h"
#include "telas.h"
#include "velocimetro.h"

int rt_texts_on(void);

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static float ldf(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static int ok_ptr(uint32_t p) { return p >= 0x10000 && p < 0x7f000000; }

enum { V_SPEED = 1, V_RPM = 2, V_GEAR = 4, V_ALL = 7 };
static volatile int show_what = -1;   /* escolha do jogador (soma de V_), guardada em velocimetro.txt; começa com tudo; 0 = desligado */
static void speed_file(int save) {
    const char *d = getenv("ATV_USER_DIR"); char f[512]; int v;
    if (!save) show_what = V_ALL;
    if (!d) return;
    snprintf(f, sizeof f, "%s/velocimetro.txt", d);
    FILE *h = fopen(f, save ? "w" : "r"); if (!h) return;
    if (save) fprintf(h, "%d\n", 10 + show_what);
    else if (fscanf(h, "%d", &v) == 1) show_what = v >= 10 && v <= 10 + V_ALL ? v - 10 : v == 2 ? 0 : V_ALL;   /* até o teste 6: 1 = ligado, 2 = desligado */
    fclose(h);
}

/* escritos pela thread do jogo, lidos pela tela do app */
static volatile float v_speed, v_rpm;
static volatile int v_gear, special, since = 99;   /* since: quadros da corrida desde o último HUD desenhado */
static volatile double hud_t;
static uint32_t race_now;
static volatile double go_t;   /* quando a barra entrou; 0 = ela não está na tela */
int rt_race_last(void), rt_race_over(void);

/* uma vez por quadro da corrida, também em pausa (F_411970) */
void rt_speed_tick(uint32_t race) {
    if (since < 99) since++;
    if (race != race_now) { race_now = race; special = 0; }
    uint32_t g = RD32(race + 4), list, me, in;
    int bar = rt_race_last() == 6 && !rt_race_over();   /* 6 = correndo: antes dele, apresentação e contagem */
    if (!ok_ptr(g) || !ok_ptr(list = RD32(g + 0xd0)) || !ok_ptr(me = RD32(g + 0xe4))) return;
    uint32_t i = RD32(me + 0x50), bike = i < 16 ? RD32(list + 4 * i) : 0;
    /* dados de queda e volta do piloto: +0x18 = 5 com a tela da volta, que esconde a barra */
    if (bar && i < 16 && ok_ptr(in = RD32(g + 0x160)) && ok_ptr(in = RD32(in + 0xc)) && ok_ptr(in = RD32(in + 4 * i)) && RD32(in + 0x18) == 5) bar = 0;
    if (!bar) go_t = 0; else if (go_t <= 0) go_t = mono();
    if (!ok_ptr(bike)) return;
    float s = fabsf(ldf(bike + 0xacc)), r = ldf(bike + 0x50);
    v_speed = s < 200 ? s : 0; v_rpm = r >= 0 && r < 20000 ? r : 0;
    v_gear = (int)RD32(bike + 0x78);   /* 0 = ré, 1 a 5, 6 = ponto morto */
}
/* 0x4f0180 (thiscall, sem args): o jogo só chama quando o HUD aparece */
#define HUD_HIDE 0x91f0d4
void F_4f0180_gen(CPU *c);
void F_4f0180(CPU *c) {
    if (!RD8(HUD_HIDE)) { hud_t = mono(); since = 0; }
    F_4f0180_gen(c);
}
/* 0x4f7da0 (thiscall; nome, pontos, tipo, repetição): começo de uma manobra; tipo 3 = especial.
   0x4f8360 (thiscall; resultado, texto): fim dela, também quando o piloto cai. */
void F_4f7da0_gen(CPU *c);
void F_4f7da0(CPU *c) {
    special = RD32(c->esp + 12) == 3;
    F_4f7da0_gen(c);
}
void F_4f8360_gen(CPU *c);
void F_4f8360(CPU *c) {
    special = 0;
    F_4f8360_gen(c);
}
int rt_speed_read(float o[5]) {
    if (show_what < 0) speed_file(0);
    static int last = -1, n; static double t0;
    double t = mono();
    int why = !show_what ? 1 : special ? 2 : since > 3 || t - hud_t > 0.6 ? 3 : go_t <= 0 || t - go_t < 0.3 ? 4 : 0;
    if (n < 400 && (why != last || (!why && t - t0 > 10))) {   /* cada vez que some ou volta, e uma amostra a cada 10 s */
        static const char *const W[] = { "na tela", "desligado em Opções", "escondido: manobra especial", "escondido: o jogo não desenha o HUD", "escondido: sem a barra de adrenalina" };
        n++; last = why; t0 = t;
        diag("estado", "velocímetro %s; %.0f km/h, marcha %d, %.0f rpm", W[why], v_speed * 3.6f, v_gear, v_rpm);
    }
    if (why) return 0;
    int mph = !rt_texts_on();
    o[0] = v_speed * (mph ? 2.23694f : 3.6f); o[1] = (float)v_gear; o[2] = v_rpm; o[3] = (float)mph; o[4] = (float)show_what;
    return 1;
}

/* a tela do velocímetro (sl_open e sl_close, semlimites.c): linhas Velocidade, Rotação por minuto e
   Marchas; 0 = Sim, 1 = Não */
void rt_speed_row(CPU *c, uint32_t mv, int i) {
    const uint32_t s = scratch();
    if (show_what < 0) speed_file(0);
    val_num(s + 0x90, i); val_num(s + 0xa0, !(show_what >> i & 1)); movie_call(c, mv, "SetItemValue", s + 0x90, 2);
}
void rt_speed_save(CPU *c, uint32_t mv) {
    const uint32_t s = scratch(); int w = show_what < 0 ? V_ALL : show_what;
    for (int i = 0; i < 3; i++) {
        val_num(s + 0x90, i); const int v = (int)movie_call(c, mv, "GetItemValue", s + 0x90, 1);
        if (v == 0 || v == 1) w = v ? w & ~(1 << i) : w | 1 << i;
    }
    if (w != show_what) { show_what = w; speed_file(1); }
    diag("estado", "velocímetro: velocidade %s, rotação %s, marchas %s", w & V_SPEED ? "sim" : "não", w & V_RPM ? "sim" : "não", w & V_GEAR ? "sim" : "não");
}
