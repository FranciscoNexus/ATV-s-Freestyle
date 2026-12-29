/* Freeride sem sala: o modo Sem Limites (menu principal) e o Freeride original do Treino.

   O jogo só oferece o Freeride dentro de uma sala online, mas a lógica da prova
   (cPlayerFreerideLogic) é local.

   Sem Limites: o item do menu (gfxpatch.c) manda SetPlayModeMM com "FreerideMode". O
   jogo recebe "SinglePlayer" (evento único), a prova vira Freeride com um piloto só, e
   no lugar da tela de tipo de evento (0x15) entra a de ajustes (0x2b, a de criar sala,
   com outra lista). Dela vai à lista de pistas (0x24), e da lista volta a ela.
   Treino: a tela de tipo de evento ganha o 4o cartão, que ela já tem. A prova corre
   como evento único (é como o jogo original corre o Freeride) e volta a ser treino
   quando o jogador volta à tela de tipo de evento.

   G = 0x91bbb8 (preparação da prova): +0 tipo (2 = Freeride), +4 variação, +0x10 tempo,
   +0x80 modo (0 evento único, 1 torneio, 2 treino, 3 a 5 online), +0x84 classe, +0x88
   número de pilotos. */
#include <math.h>
#include <stdlib.h>
#include "cpu.h"
#include "diag.h"
#include "lan.h"
#include "telas.h"
#include "velocimetro.h"

#define FR_G    0x91bbb8u
#define LAYERS  0x8f313cu   /* gerente de telas; +0xc = vetor delas pelo número */
#define L_EVENT 0x15
#define L_TRACK 0x24
#define L_SETUP 0x2b
#define UNLIM_T 3600.f      /* sem limite: o relógio do jogo fica parado aqui */
extern int g_create_row, g_event_help;
int rt_texts_on(void);
int rt_race_last(void);
void rt_end_text(int quit);   /* overrides.c */

static float ldf(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static void stf(uint32_t a, float f) { memcpy(M + a, &f, 4); }

enum { FR_NO, FR_FREE, FR_TRIAL };   /* FR_FREE = Sem Limites */
static int fr_on, fr_menu;           /* escolhido no menu; dentro do comando do menu */
static const int MINUTES[10] = { 0, 3, 4, 5, 6, 7, 8, 9, 10, 15 };   /* 0 = sem limite */
static int sl_dur, sl_bar = 1, sl_walk = 1;   /* escolhas da tela: posição em MINUTES; 1 = barra cheia; 1 = sem restauração automática.
   As três voltam ao padrão (sem limite, cheia, Não) a cada entrada no modo. */

static int fr_event(void) { return fr_on && RD32(FR_G) == 2 && !RD32(FR_G + 0x80); }
static int sl(void) { return fr_on == FR_FREE && fr_event(); }

static uint32_t text_mem(int k, const char *s) {   /* textos passados ao jogo: 4 de 128 bytes */
    static uint32_t p;
    if (!p) { p = rt_malloc(4 * 128); memset(M + p, 0, 4 * 128); }
    snprintf((char *)M + p + 128 * k, 128, "%s", s);
    return p + 128 * k;
}
/* 0x5f8050 (thiscall(guardador, nome, texto, 1)): escreve um texto numa variável da tela */
static void movie_text(CPU *c, uint32_t holder, const char *var, const char *s) {
    uint32_t a[3] = { text_mem(0, var), text_mem(1, s), 1 };
    c->ecx = holder; rt_guest_call(c, 0x5f8050, 3, a);
}

/* ---------- caminho pelo menu ---------- */
void F_4ca730_gen(CPU *c);
void F_4ca730(CPU *c) {   /* thiscall(?, comando, ?, argumento) do menu principal; comando 0 = SetPlayModeMM */
    const uint32_t E = c->esp, arg = RD32(E + 16);
    if (RD32(E + 8) || !arg) { F_4ca730_gen(c); return; }
    fr_on = !strcmp((const char *)M + arg, "FreerideMode") ? FR_FREE : FR_NO;
    if (!fr_on) { F_4ca730_gen(c); return; }
    WR32(E + 16, 0x82ce08);   /* "SinglePlayer" */
    fr_menu = 1; sl_dur = 0; sl_bar = 1; sl_walk = 1;
    F_4ca730_gen(c);
    fr_menu = 0;
    WR32(FR_G, 2); WR32(FR_G + 4, 0); WR32(FR_G + 0x84, 2); WR32(FR_G + 0x88, 1);
    diag("estado", "modo Sem Limites pelo menu principal");
}
void F_4f9f30_gen(CPU *c);
void F_4f9f30(CPU *c) {   /* thiscall(tela): abre uma tela do menu, ou volta a ela se já está na pilha */
    uint32_t id = RD32(c->esp + 4);
    if (id == L_EVENT && fr_on == FR_FREE) {
        /* sem a lista nova (arquivo do jogo diferente), vai direto às pistas, com os ajustes de fábrica */
        if (!g_create_row) id = fr_menu ? L_TRACK : 0x10; else id = L_SETUP;
        WR32(c->esp + 4, id);
    } else if (id == L_EVENT && fr_on == FR_TRIAL) {
        fr_on = FR_NO; WR32(FR_G, 0); WR32(FR_G + 0x80, 2);
    } else if (id == L_TRACK && !fr_on && RD32(FR_G) == 2 && RD32(FR_G + 0x80) == 2) {
        fr_on = FR_TRIAL; WR32(FR_G + 0x80, 0); WR32(FR_G + 0x88, 1);
        diag("estado", "Freeride original pelo Treino");
    }
    F_4f9f30_gen(c);
}

/* ---------- telas ----------
   0x4c9310 (thiscall(tela + 8)) abre a de tipo de evento e chama 0x4f9600, a abertura
   comum a todas, que monta os itens. Antes dela: o 4o cartão no Treino e a explicação
   dele no rodapé. O jogo já zerou a posição do menu, porque conta 3 cartões. */
static int es_open, es_pos;
void F_4c9310_gen(CPU *c);
void F_4c9310(CPU *c) {
    const uint32_t st = RD32(c->ecx + 0x70);
    if (fr_on == FR_TRIAL && st != 1 && st != 2) {   /* voltou das pistas pelo B: o jogo reabre a tela sem passar por F_4f9f30 */
        fr_on = FR_NO; WR32(FR_G, 0); WR32(FR_G + 0x80, 2);
        diag("estado", "volta ao Treino, com o cartão do Freeride");
    }
    es_open = 1; es_pos = (int)RD32(c->ecx + 0x6c);
    F_4c9310_gen(c);
    es_open = 0;
}
static int cm_open;   /* tela de ajustes abrindo: 1 = a de criar sala, 2 = a do Sem Limites, 3 = a do velocímetro */
static int sp_scr;    /* a tela de ajustes aberta é a do velocímetro */
static uint32_t last_scr;   /* tipo da última tela aberta; 0x813d58 = Opções */
void F_4f9600_gen(CPU *c);
void F_4f9600(CPU *c) {
    const uint32_t o = c->ecx, st = RD32(o + 0x70), h = (es_open || cm_open) && st != 1 && st != 2 ? RD32(o + 8) : 0;   /* 1 e 2: já aberta */
    if (h) {
        CPU keep = *c;
        c->ecx = h; rt_guest_call(c, 0x5f81e0, 0, NULL);   /* carrega a tela, se ainda não está carregada */
        uint32_t mv = movie_of(h), s = scratch(); int trial = RD32(FR_G + 0x80) == 2, pt = rt_texts_on();
        if (mv && es_open) {
            if (g_event_help) movie_text(c, h, "_root.frHlp", !trial ? "TEXT_HELP_FREERIDE" :
                pt ? "$O Freeride original: ande sozinho na pista, com restauração automática." : "$The original Freeride: ride the track alone, with automatic reset.");
            if (trial) {
                val_num(s + 0x90, 4); movie_call(c, mv, "SetNumEvents", s + 0x90, 1);
                if (es_pos == 3) WR32(o + 0x6c, 3);
            }
        }
        if (mv && cm_open && g_create_row) movie_call(c, mv, cm_open == 3 ? "_root.SpeedOptions" : cm_open == 2 ? "_root.NoLimits" : "_root.LanOptions", s + 0x90, 0);
        es_open = cm_open = 0;
        *c = keep;
    }
    if (st != 1 && st != 2) last_scr = RD32(o);
    F_4f9600_gen(c);
}
/* a tela de criar sala (F_4d4de0 e F_4d5040, em lan.c), quando é a do Sem Limites */
int sl_open(CPU *c) {
    const uint32_t o = c->ecx, st0 = RD32(o + 0x70);
    if (st0 != 1 && st0 != 2) sp_scr = last_scr == 0x813d58 && g_create_row;
    cm_open = sp_scr ? 3 : fr_on == FR_FREE ? 2 : 1;
    if (cm_open == 1) return 0;
    F_4f9600(c);   /* os mesmos argumentos: a volta ao jogo é a dela */
    CPU keep = *c; uint32_t mv = movie_of(RD32(o + 8)), s = scratch();
    if (mv) for (int i = 0; i < 3; i++) {
        if (sp_scr) { rt_speed_row(c, mv, i); continue; }
        val_num(s + 0x90, i); val_num(s + 0xa0, i == 0 ? sl_dur : i == 1 ? !sl_bar : !sl_walk);
        movie_call(c, mv, "SetItemValue", s + 0x90, 2);
    }
    *c = keep;
    return 1;
}
int sl_close(CPU *c) {   /* thiscall(tela + 8, x) */
    if (fr_on != FR_FREE && !sp_scr) return 0;
    const uint32_t o = c->ecx, x = RD32(c->esp + 4), mv = movie_of(RD32(o + 8)), s = scratch();
    CPU keep = *c;
    if (sp_scr) { if (mv) rt_speed_save(c, mv); }
    else if (mv) {
        val_num(s + 0x90, 0); int d = (int)movie_call(c, mv, "GetItemValue", s + 0x90, 1);
        val_num(s + 0x90, 1); int b = (int)movie_call(c, mv, "GetItemValue", s + 0x90, 1);
        val_num(s + 0x90, 2); int w = (int)movie_call(c, mv, "GetItemValue", s + 0x90, 1);
        if (d >= 0 && d < 10) sl_dur = d;
        if (b == 0 || b == 1) sl_bar = !b;   /* 0 = Cheio, 1 = Normal */
        if (w == 0 || w == 1) sl_walk = !w;   /* 0 = Não, 1 = Sim */
        diag("estado", "Sem Limites: %d min (0 = sem limite), barra de adrenalina %s, restauração automática %s", MINUTES[sl_dur], sl_bar ? "cheia" : "normal", sl_walk ? "não" : "sim");
    }
    *c = keep;
    c->ecx = o; rt_guest_call(c, 0x4f96f0, 1, &x);   /* o fechamento comum a todas as telas */
    c->esp = keep.esp + 8;
    return 1;
}
/* 0x4cd220 (thiscall(tela)): mostra a pista escolhida, com o tempo da prova (+0xcc, em
   segundos). No Sem Limites o tempo é o da tela de ajustes, e o botão que o trocava sai. */
void F_4cd220_gen(CPU *c);
void F_4cd220(CPU *c) {
    static int ours;
    const uint32_t o = c->ecx; const int on = sl(), min = MINUTES[sl_dur];
    if (on) { WR32(o + 0xcc, min ? min * 60 : (int)UNLIM_T); ours = 1; }
    else if (ours) { WR32(o + 0xcc, 600); ours = 0; }   /* o de fábrica */
    F_4cd220_gen(c);
    if (!on) return;
    const uint32_t h = RD32(o + 0x10), mv = movie_of(h), s = scratch();
    if (!mv) return;
    CPU keep = *c;
    val_bool(s + 0x90, 0); movie_call(c, mv, "EnableTimeLimitButton", s + 0x90, 1);
    if (!min) {   /* o rótulo se ajeita à esquerda do número quando a tela recebe o tempo */
        movie_text(c, h, "_root.info_mc.info_mc.mLapsText.mLapsText.text", rt_texts_on() ? "$Sem Limites" : "$No Limits");
        val_num(s + 0x90, 0); movie_call(c, mv, "SetTimeLimit", s + 0x90, 1);
        movie_text(c, h, "_root.info_mc.info_mc.mLapNumText.mLapNumText.text", "");
    }
    *c = keep;
}

/* ---------- relógio e saída com o placar ----------
   Estado do Freeride: +0x38 = tempo que falta. 0x4dfbc0 (thiscall(entrada)) prepara a
   largada; 0x4dfbf0 (thiscall(dt, entrada)) desconta o tempo a cada quadro, com o
   estado da corrida em entrada+8 (6 = correndo) e o tempo que falta em entrada+0x48.
   Zerado, a prova termina sozinha e mostra o placar. */
static float sl_run; static int sl_end;   /* segundos corridos; 1 = terminar já */
void F_4dfbc0_gen(CPU *c);
void F_4dfbc0(CPU *c) {
    const uint32_t o = c->ecx;
    F_4dfbc0_gen(c);
    if (!sl()) return;
    int min = MINUTES[sl_dur];
    stf(o + 0x38, min ? min * 60.f : UNLIM_T);
    sl_run = 0;
    if (sl_end) rt_end_text(0);
    sl_end = 0;
}
void F_4dfbf0_gen(CPU *c);
void F_4dfbf0(CPU *c) {
    if (sl()) {
        const float dt = ldf(c->esp + 4); const uint32_t in = RD32(c->esp + 8);
        if (RD32(in + 8) == 6) {
            sl_run += dt;
            if (sl_end) stf(in + 0x48, 0);
            else if (!MINUTES[sl_dur]) stf(in + 0x48, UNLIM_T + dt);
        }
    }
    F_4dfbf0_gen(c);
}
/* 0x4f23c0 (thiscall(segundos)): escreve o relógio na tela. Sem limite de tempo, ele
   mostra há quanto tempo o piloto está andando. */
void F_4f23c0_gen(CPU *c);
void F_4f23c0(CPU *c) {
    if (sl() && !MINUTES[sl_dur]) stf(c->esp + 4, sl_run);
    F_4f23c0_gen(c);
}
/* 0x423790 (thiscall(tela + 8, ?)): o menu de pausa terminou de fechar; +0x80 = o que
   fazer: 1 continuar, 2 recomeçar, 3 sair. No Sem Limites, sair vira continuar com o
   tempo zerado: a prova acaba e o placar aparece antes do menu principal. */
void F_423790_gen(CPU *c);
void F_423790(CPU *c) {
    const uint32_t o = c->ecx;
    if (!RD32(c->esp + 4) && RD32(o + 0x80) == 3 && sl() && rt_race_last() == 6) {
        WR32(o + 0x80, 1); sl_end = 1; rt_end_text(1);   /* "Tempo esgotado!" não vale aqui */
        diag("corrida", "Sem Limites: saída pelo menu depois de %.0f s, mostrando o placar", sl_run);
    }
    F_423790_gen(c);
}
/* 0x422800 (thiscall(texto)): o título do placar, "Freeride - pista" */
void F_422800_gen(CPU *c);
void F_422800(CPU *c) {
    uint32_t t = RD32(c->esp + 4); const char *p = t && sl() ? strstr((const char *)M + t, " - ") : NULL;
    if (p) {
        char b[128]; snprintf(b, sizeof b, "%s%s", rt_texts_on() ? "Sem Limites" : "No Limits", p);
        WR32(c->esp + 4, text_mem(2, b));
    }
    F_422800_gen(c);
}
/* 0x4e7a80: a cada quadro do Freeride, troca o dano/pontos do piloto com a sessão de
   rede. Sem sala não há sessão (o ponteiro é nulo): responde "nada recebido". */
void F_4e7a80_gen(CPU *c);
void F_4e7a80(CPU *c) {
    const uint32_t m = RD32(FR_G + 0x80);
    if (m >= 3 && m <= 5) { F_4e7a80_gen(c); return; }
    WR8(RD32(c->esp + 20), 0);
    c->esp += 4 + 0x18;
}
/* o placar tem uma linha para o 2o colocado; sozinho na pista ela some (gfxpatch.c) */
int rt_solo_results(void) { return fr_event(); }

/* ---------- barra de adrenalina ----------
   0x55a6c0 (thiscall(barra, dt)): nível em +4 (0 a 1), a cada quadro. O próprio jogo
   tem o pedido "QA/Fill Boost" (0x8fb500), que enche a barra e se apaga. A manobra
   especial liberada fica em +0x2c. */
void F_55a6c0_gen(CPU *c);
void F_55a6c0(CPU *c) {
    if (sl_bar && sl()) { WR8(0x8fb500, 1); WR8(c->ecx + 0x2c, 1); }
    F_55a6c0_gen(c);
}
/* 0x4f4260 (thiscall(HUD, aviso, texto)): um aviso no meio da tela; o 0 é "Manobra especial"
   liberada. Com a barra sempre cheia ela está sempre liberada, e o aviso nunca saía. */
void F_4f4260_gen(CPU *c);
void F_4f4260(CPU *c) {
    if (!RD32(c->esp + 4) && sl_bar && sl()) { c->esp += 4 + 8; return; }
    F_4f4260_gen(c);
}

/* ---------- quedas e volta ----------
   0x4e51e0 (thiscall(entrada, saída), uma vez por quadro e piloto): decide quedas e
   voltas à pista. No Sem Limites dá para explorar o mapa: os avisos de "saiu do
   caminho" chegam apagados, como faz a opção QA_DisableRespots dos criadores do jogo.
   Entrada: +0 posição (y para cima), +0x20 e +0x30 para cima e para a frente do quadriciclo, +0x4c tempo
   do quadro, +0x9c progresso negativo, +0x9d nó da pista, +0x9e material do chão, +0x9f
   e +0xa0 caixa de volta, +0xa3 fora da pista (encurta o tempo de "preso"), +0xc0 e
   +0xc4 tempo na contramão. Saída: +0 motivo, +0x14 estado (0 andando, 1 queda, 2 preso,
   3 rolando para trás, 4 pedindo a volta, 5 tela). Em this+8 fica há quanto tempo está
   preso ou rolando: parado em zero, acelerar contra um obstáculo não restaura mais.
   Continuam os tombos e as batidas, que voltam no mesmo lugar (F_4eae40), e "Voltar à
   pista" (+0xa1). Quem passar direto pelo chão e cair sem parar volta à pista (+0x9c, que nunca derruba). */
static int same_place; static float ride_dir[3] = { 0, 0, 1 };
#include "andar.h"
/* a imagem escurece e perde a cor na queda (peso +0x20 dos efeitos do quadro, em F_411970): no Sem
   Limites, só quando ele já está voltando à pista */
int rt_fall_color(void) {
    const uint32_t I = sl() ? me_info() : 0;
    return I && RD32(I + 0x18) < 4 && !walk.cut;
}
void F_4e51e0_gen(CPU *c);
static void me_4e51e0(CPU *c, int on);
void F_4e51e0(CPU *c) {
    const int on = sl();
    if (on) { const uint32_t me = me_info(); if (me && me + 4 != RD32(c->esp + 8)) { F_4e51e0_gen(c); return; } }   /* outro piloto */
    me_4e51e0(c, on);
    walk_locks(c);
}
static void me_4e51e0(CPU *c, int on) {
    static float ly, t;
    const uint32_t in = RD32(c->esp + 4), out = RD32(c->esp + 8), o = c->ecx;
    if (on) {
        const float h = ldf(in + 4), dt = ldf(in + 0x4c); const uint32_t st = RD32(out + 0x14);
        t = dt > 0 && (ly - h) > 25 * dt && (ly - h) < 200 * dt ? t + dt : 0;
        ly = h;
        WR8(in + 0x9c, t > 5);
        WR32(in + 0x9d, 0);   /* 0x9d a 0xa0 */
        WR8(in + 0xa3, 0);
        stf(in + 0xc0, 0); stf(in + 0xc4, 0);
        if (st == 2 || st == 3) stf(o + 8, 0);
        for (int i = 0; i < 3; i++) ride_pos[i] = ldf(in + 4 * i);
        if (walk_bail(c, in, out, o, dt)) {   /* subiu no quadriciclo: volta a dirigir dali mesmo, sem a tela da volta */
            WR32(out + 0x14, 0); stf(out + 0xc, 0); stf(o, 0); stf(o + 8, 0); stf(o + 0xc, 0);
            memset(&walk, 0, sizeof walk); mnt.conv = 0; mnt.w = 1; rt_walk_on = same_place = 0;
            diag("corrida", "piloto montou: segue sem a tela da volta");
            c->esp += 4 + 8;
            return;
        }
        if (st == 0) {
            const float x = ldf(in + 0x30), z = ldf(in + 0x38), n = sqrtf(x * x + z * z);
            if (ldf(in + 0x24) > 0.3f && n > 0.3f) { ride_dir[0] = x / n; ride_dir[2] = z / n; }
        }
    }
    F_4e51e0_gen(c);
    if (on) {
        const uint32_t st = RD32(out + 0x14), why = RD32(out);
        if (st == 0) { same_place = 0; if (walk.on) memset(&walk, 0, sizeof walk); rt_walk_on = 0; }
        if (st == 1) same_place = why >= 1 && why <= 9;
        if (st == 4 && (why == 0xc || why == 0x10 || walk.lost || walk.cut)) same_place = 0;   /* sem chão, "Voltar à pista" ou acelerador */
    }
}
/* 0x4eae40 (thiscall(posição, direção, velocidade, ?, ?), ret 0x14): procura na pista o
   lugar da volta. A posição chega com a do momento da queda e o jogo põe o quadriciclo
   no chão embaixo dela: basta responder que serve, com a direção em que ele andava. */
void F_4eae40_gen(CPU *c);
void F_4eae40(CPU *c) {
    if (!same_place || !sl()) { F_4eae40_gen(c); return; }
    const uint32_t E = c->esp, o = c->ecx, pos = RD32(E + 4), dir = RD32(E + 8);
    float y; const float sl1 = walk_slope(c, walk.bike_ok ? walk.bike[0] : ldf(pos), walk.bike_ok ? walk.bike[2] : ldf(pos + 8), &y);
    if (sl1 < 0 || sl1 > .9f) { same_place = 0; diag("corrida", "ladeira forte demais para ficar em pé: volta à pista"); F_4eae40_gen(c); return; }
    for (int i = 0; i < 3; i++) stf(dir + 4 * i, ride_dir[i]);
    if (walk.bike_ok) for (int i = 0; i < 3; i++) { stf(pos + 4 * i, walk.bike[i]); stf(dir + 4 * i, walk.bdir[i]); }
    stf(RD32(E + 12), 0);
    stf(o + 0x5c, 0); stf(o + 0x60, 0);
    diag("corrida", "volta no lugar da queda: %.1f %.1f %.1f", ldf(pos), ldf(pos + 4), ldf(pos + 8));
    c->eax = (c->eax & ~0xffu) | 1;
    c->esp += 4 + 0x14;
}
