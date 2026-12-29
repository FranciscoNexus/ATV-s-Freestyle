/* Velocímetro: o app desenha (SpeedView.java) o que o jogo já calcula para a moto do
   jogador: velocidade, marcha e rotação do motor. Aparece e some com a barra de adrenalina
   (da largada até a tela de fim, menos na tela da volta) e na manobra especial. Liga e desliga em Opções, no menu
   principal do jogo (OptionsScreen.gfx, ajustada em gfxpatch.c). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "diag.h"
#include "telas.h"
#include "velocimetro.h"

#define SPEED_ROW 4
extern int g_speed_row;
int rt_texts_on(void);

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static float ldf(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static int ok_ptr(uint32_t p) { return p >= 0x10000 && p < 0x7f000000; }

static int on = -1;   /* escolha do jogador, guardada em velocimetro.txt; começa ligado */
static void speed_file(int save) {
    const char *d = getenv("ATV_USER_DIR"); char f[512]; int v;
    if (!save) on = 1;
    if (!d) return;
    snprintf(f, sizeof f, "%s/velocimetro.txt", d);
    FILE *h = fopen(f, save ? "w" : "r"); if (!h) return;
    if (save) fprintf(h, "%d\n", on ? 1 : 2); else if (fscanf(h, "%d", &v) == 1) on = v != 2;   /* o 0 do teste 4 foi gravado sem o jogador pedir */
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
int rt_speed_read(float o[4]) {
    if (on < 0) speed_file(0);
    static int last = -1, n; static double t0;
    double t = mono();
    int why = !on ? 1 : special ? 2 : since > 3 || t - hud_t > 0.6 ? 3 : go_t <= 0 || t - go_t < 0.3 ? 4 : 0;
    if (n < 400 && (why != last || (!why && t - t0 > 10))) {   /* cada vez que some ou volta, e uma amostra a cada 10 s */
        static const char *const W[] = { "na tela", "desligado em Opções", "escondido: manobra especial", "escondido: o jogo não desenha o HUD", "escondido: sem a barra de adrenalina" };
        n++; last = why; t0 = t;
        diag("estado", "velocímetro %s; %.0f km/h, marcha %d, %.0f rpm", W[why], v_speed * 3.6f, v_gear, v_rpm);
    }
    if (why) return 0;
    int mph = !rt_texts_on();
    o[0] = v_speed * (mph ? 2.23694f : 3.6f); o[1] = (float)v_gear; o[2] = v_rpm; o[3] = (float)mph;
    return 1;
}

/* a tela de opções abrindo (F_4f9600, depois do jogo) e fechando (0x4cb920, thiscall com 1 arg) */
void rt_speed_open(CPU *c, uint32_t o) {
    if (RD32(o) != 0x813d58 || !g_speed_row) return;
    if (on < 0) speed_file(0);
    CPU keep = *c; uint32_t mv = movie_of(RD32(o + 8)), s = scratch();
    if (mv) { val_num(s + 0x90, SPEED_ROW); val_num(s + 0xa0, on); movie_call(c, mv, "SetItemValue", s + 0x90, 2); }
    *c = keep;
}
void F_4cb920_gen(CPU *c);
void F_4cb920(CPU *c) {
    CPU keep = *c; uint32_t mv = movie_of(RD32(c->ecx + 8)), s = scratch();
    if (mv && g_speed_row) {
        val_num(s + 0x90, SPEED_ROW); int v = (int)movie_call(c, mv, "GetItemValue", s + 0x90, 1);
        if ((v == 0 || v == 1) && v != on) { on = v; speed_file(1); diag("estado", "velocímetro: %s", on ? "ligado" : "desligado"); }
    }
    *c = keep;
    F_4cb920_gen(c);
}
