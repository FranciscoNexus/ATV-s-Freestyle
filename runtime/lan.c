/* Rede local: regras da sala, avisos de quem saiu e o registro completo da partida.

   O jogo já tinha o texto "saiu do jogo", mas ele só aparece quando o outro sai da
   SALA. Quem sai da corrida volta para a sala e continua nela (num campeonato pode
   correr a próxima etapa), então nada aparecia. Aqui a situação de cada jogador é
   acompanhada e o aviso é desenhado pelo app (LanView.java), por 3 segundos. A moto de quem saiu passa para a
   IA e os resultados dele ficam como estavam naquele momento.

   Situação de cada um (cATVNetDOPeerGameState+0x58): 9 = correndo, 10 = chegou,
   11 = depois da corrida, 2 = na sala. Quem desiste vai de 9 direto a 11; quem
   termina passa pelo 10. Situação da sala (0x4586d0): 6 a 8 = corrida em curso. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "diag.h"
#include "lan.h"

#define NET_PTR 0x8f315cu     /* cATVNetManager */
#define SETUP   0x91bbb8u     /* preparação da prova (veja FR_G em overrides.c) */
int rt_texts_on(void);

static float gf(uint32_t a) { uint32_t v = RD32(a); float f; memcpy(&f, &v, 4); return f; }
static uint32_t call0(CPU *c, uint32_t fn, uint32_t ecx) { c->ecx = ecx; return rt_guest_call(c, fn, 0, NULL); }
static uint32_t call1(CPU *c, uint32_t fn, uint32_t ecx, uint32_t a) { c->ecx = ecx; return rt_guest_call(c, fn, 1, &a); }
static uint32_t scratch(void) {   /* 0: iterador; 0x70: referência; 0x80 em diante: conversa com as telas (movie_call) */
    static uint32_t p;
    if (!p) { p = rt_malloc(0x180); memset(M + p, 0, 0x180); }
    return p;
}

/* ---------- jogadores da sala ---------- */
#define MAXP 16
typedef struct { uint32_t st; char name[20]; int state, me, host, miss, gone, col; } Pl;
static Pl pl[MAXP];
static int npl, me_state, room_state, in_room;
static uint32_t host_st;
static int my_names = 1, room_names = 1;   /* "Mostrar nomes na corrida": a escolha daqui e a da sala (a do host) */
static pthread_mutex_t lmu = PTHREAD_MUTEX_INITIALIZER;   /* o que a thread de rede também lê */

static const char *state_name(int s) {
    static const char *const N[] = { "indefinido", "entrando na sala", "na sala", "conferindo", "trocando dados", "falhou ao trocar dados", "dados trocados",
                                     "carregando", "pronto", "correndo", "chegou", "depois da corrida", "perdeu a conexão" };
    return s >= 0 && s < 13 ? N[s] : "?";
}
static const char *mode_name(void) {
    uint32_t r = RD32(SETUP + 0x7c), o = SETUP + 20 * (r < 6 ? r : 0), k = RD32(o), v = RD32(o + 4);
    if (v == 2) return "Sprint";
    if (v == 3) return rt_texts_on() ? "Sprint Reverso" : "Reverse Sprint";
    return k == 1 ? "Freestyle" : k == 2 ? "Freeride" : rt_texts_on() ? "Corrida" : "Race";
}

/* avisos esperando a vez na tela da corrida (LanView.java pega um por vez) */
#define MAXQ 8
static struct { char t[96]; double at; } msgq[MAXQ];
static int nmsg;
static void say(const char *t) {
    diag("sala", "aviso: %s", t);
    if (nmsg == MAXQ) { memmove(msgq, msgq + 1, sizeof msgq - sizeof msgq[0]); nmsg--; }
    snprintf(msgq[nmsg].t, sizeof msgq[0].t, "%s", t); msgq[nmsg++].at = diag_now();
}
/* onde: 0 saiu da prova e está no lobby, 1 saiu do lobby, 2 saiu dos dois de uma vez */
static void say_left(const Pl *p, int where) {
    char b[96]; const char *h = p->host ? " (host)" : "", *m = mode_name();
    if (rt_texts_on()) {
        if (where == 1) snprintf(b, sizeof b, "%s%s saiu do lobby", p->name, h);
        else snprintf(b, sizeof b, "%s%s saiu d%c %s e %s lobby", p->name, h, !strcmp(m, "Corrida") ? 'a' : 'o', m, where ? "do" : "está no");
    } else if (where == 1) snprintf(b, sizeof b, "%s%s left the lobby", p->name, h);
    else snprintf(b, sizeof b, "%s%s left the %s and %s the lobby", p->name, h, m, where ? "left" : "is in");
    say(b);
}
static void say_host(const Pl *p) {
    char b[96];
    if (rt_texts_on()) snprintf(b, sizeof b, p->me ? "Você é o novo host" : "%s é o novo host", p->name);
    else snprintf(b, sizeof b, p->me ? "You are the new host" : "%s is the new host", p->name);
    say(b);
}
static int racing(int s) { return s == 9; }

/* pilotos da largada: posição na lista de motos -> jogador */
static struct { int human, me; uint32_t st; char name[20]; } slot[16];

static void room_clear(void) {
    if (in_room) diag("sala", "saiu da sala");
    in_room = 0; npl = 0; host_st = 0; me_state = 0; room_state = 0;
}
static void slots_read(CPU *c, uint32_t net) {
    uint32_t sm = RD32(net + 0x80);
    if (sm < 0x10000) return;
    if (me_state >= 3 && me_state <= 8) memset(slot, 0, sizeof slot);   /* preparando a próxima largada */
    for (int i = 0; i < 16; i++) {
        uint32_t o = RD32(sm + 8 + 0x264u * (uint32_t)i);
        if (o < 0x10000 || !RD8(o + 0x5c)) continue;   /* quem já largou fica anotado mesmo depois de sair */
        slot[i].st = call0(c, 0x73f430, o); slot[i].me = (call0(c, 0x73f3e0, o) & 0xff) != 0; slot[i].human = 1;
    }
}
static void names_file(int save) {
    const char *d = getenv("ATV_USER_DIR"); char f[512]; int v;
    if (!d) return;
    snprintf(f, sizeof f, "%s/nomes-na-corrida.txt", d);
    FILE *h = fopen(f, save ? "w" : "r"); if (!h) return;
    if (save) fprintf(h, "%d\n", my_names); else if (fscanf(h, "%d", &v) == 1) my_names = v != 0;
    fclose(h);
}
static void colors_set(int running);
/* o nome vem em Latin-1 ou UTF-8; sai em UTF-8 válido (o Java exige), sem cortar letra no meio */
static void name_utf8(char out[20], const uint8_t *s) {
    int n = 0;
    while (*s) {
        uint32_t cp = *s++; int len = 1; char b[3] = { (char)cp };
        if (cp < 32) b[0] = '?';
        else if (cp >= 0xc2 && cp < 0xe0 && (s[0] & 0xc0) == 0x80) { b[1] = (char)*s++; len = 2; }
        else if (cp >= 0xe1 && cp < 0xf0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80) { b[1] = (char)*s++; b[2] = (char)*s++; len = 3; }
        else if (cp >= 0x80) { b[0] = (char)(0xc0 | cp >> 6); b[1] = (char)(0x80 | (cp & 0x3f)); len = 2; }
        if (n + len > 17) break;
        memcpy(out + n, b, (size_t)len); n += len;
    }
    out[n] = 0;
}
/* 5 vezes por segundo, na thread do jogo */
void lan_tick(CPU *c, uint32_t net) {
    static double next; static int host_new;
    double t = diag_now();
    if (t < next) return;
    next = t + 0.2;
    uint32_t mode = RD32(net + 8);
    if ((mode != 2 && mode != 3) || !(call0(c, 0x5b7000, net + 4) & 0xff)) {
        pthread_mutex_lock(&lmu); room_clear(); pthread_mutex_unlock(&lmu); host_new = 0; return;
    }
    uint32_t it = scratch(), ses = call0(c, 0x748300, 0), hs = ses ? call0(c, 0x73f430, ses) : 0;
    struct { uint32_t st; int state, me; char name[20]; } now[MAXP]; int n = 0;
    call0(c, 0x9def20, it);
    for (uint32_t o, k = 0; (o = RD32(it + 4)) >= 0x10000 && k < 64; k++) {
        if (n < MAXP) { now[n].state = RD8(o + 0x58); now[n].st = call0(c, 0x73f430, o); now[n].me = (call0(c, 0x73f3e0, o) & 0xff) != 0; n++; }
        call1(c, 0x73eb60, it, 0);
    }
    call0(c, 0x73eb10, it);
    for (int i = 0; i < n; i++) {
        uint32_t s = call1(c, 0x452e70, net, now[i].st);
        name_utf8(now[i].name, s >= 0x10000 ? M + s : (const uint8_t *)"");
    }
    int champ = call0(c, 0x450380, net) == 1, rs = RD32(net + 0x74) ? (int)call0(c, 0x4586d0, RD32(net + 0x74)) : 0;
    slots_read(c, net);

    pthread_mutex_lock(&lmu);
    if (!in_room) {
        uint32_t r = call0(c, 0x5b72f0, net + 4);
        names_file(0); in_room = 1; room_names = my_names;
        diag("sala", "entrou na sala: até %u jogadores, %s", r ? RD32(r + 0x50) : 0, champ ? "campeonato" : "evento único");
    }
    if (rs != room_state) { diag("sala", "situação da sala: %d para %d", room_state, rs); room_state = rs; }
    static double run_t;   /* na troca de host a situação da sala some por um instante */
    if (rs >= 6 && rs <= 8) run_t = t; else if (rs >= 1 && rs <= 5) run_t = 0;
    int running = run_t && t - run_t < 4;
    for (int i = 0; i < npl; i++) pl[i].miss++;
    for (int i = 0; i < n; i++) {
        Pl *p = NULL;
        for (int k = 0; k < npl; k++) if (pl[k].st == now[i].st) p = &pl[k];
        if (!p) {
            if (npl == MAXP || !now[i].name[0]) continue;   /* o nome chega um pouco depois */
            p = &pl[npl++]; memset(p, 0, sizeof *p); p->st = now[i].st; p->state = p->col = -1;
        }
        p->miss = 0; p->me = now[i].me; if (now[i].name[0]) memcpy(p->name, now[i].name, sizeof p->name);
        if (p->state < 0) diag("sala", "%s%s está na sala (%s)", p->name, p->me ? " (este aparelho)" : "", state_name(now[i].state));
        else if (p->state != now[i].state) diag("sala", "%s: %s, agora %s", p->name, state_name(p->state), state_name(now[i].state));
        int was = p->state; p->state = now[i].state;
        if (racing(p->state)) p->gone = 0;
        int quit = racing(was) && !racing(p->state) && p->state != 10;           /* desistiu */
        int done = (was == 10 || was == 11) && p->state == 2 && me_state == 9;   /* terminou e voltou enquanto a prova segue */
        if ((quit || done) && running && !p->gone) {
            p->gone = 1;
            if (!p->me) say_left(p, 0);
        }
        for (int k = 0; k < 16; k++) if (slot[k].human && slot[k].st == p->st) memcpy(slot[k].name, p->name, sizeof slot[k].name);
        if (p->me) me_state = p->state;
    }
    for (int i = 0; i < npl; i++) if (pl[i].miss >= 4) {   /* sumiu por 0,8 s: saiu da sala ou perdeu a conexão */
        diag("sala", "%s saiu da sala (estava: %s)", pl[i].name, state_name(pl[i].state));
        if (!pl[i].me) say_left(&pl[i], racing(pl[i].state) && running ? 2 : 1);
        memmove(&pl[i], &pl[i + 1], sizeof pl[0] * (size_t)(--npl - i)); i--;
    }
    colors_set(running);
    if (hs && hs != host_st) {
        Pl *p = NULL;
        for (int k = 0; k < npl; k++) if (pl[k].st == hs) p = &pl[k];
        if (!host_st || ++host_new >= 6) {   /* o aviso de quem saiu vem antes */
            if (p) {
                if (host_st) say_host(p); else diag("sala", "o host é %s%s", p->name, p->me ? " (este aparelho)" : "");
                host_st = hs; host_new = 0;
            }
        }
    }
    if (hs == host_st) { host_new = 0; for (int k = 0; k < npl; k++) pl[k].host = pl[k].st == host_st; }
    pthread_mutex_unlock(&lmu);
}

/* 0x454f60 (thiscall(this, dt)): cada quadro do gerente da rede */
void F_454f60_gen(CPU *c);
void F_454f60(CPU *c) {
    uint32_t net = c->ecx;
    lan_tick(c, net);
    c->ecx = net;
    F_454f60_gen(c);
}

/* ---------- avisos e nomes na tela da corrida ----------
   0x4f5500 (thiscall(hud, nome, entrou)) escreve "entrou/saiu do jogo" em
   _root.network_mc; o "saiu" não aparece, porque o nosso aviso diz mais. */
void F_4f5500_gen(CPU *c);
void F_4f5500(CPU *c) {
    if (in_room && !RD32(c->esp + 8)) { c->esp += 4 + 8; return; }
    F_4f5500_gen(c);
}
/* Cor de cada um: a ordem dos números de estação, igual em todos os aparelhos
   da sala. Com a prova em curso ninguém troca de cor; quem chega pega uma livre. */
static void colors_set(int running) {
    unsigned used = 0;
    if (!running) for (int i = 0; i < npl; i++) {
        pl[i].col = 0;
        for (int k = 0; k < npl; k++) pl[i].col += pl[k].st < pl[i].st;
        used |= 1u << pl[i].col;
    }
    else for (int i = 0; i < npl; i++) if (pl[i].col >= 0) used |= 1u << pl[i].col;
    for (int i = 0; i < npl; i++) if (pl[i].col < 0) {
        int k = 0; while (k < MAXP - 1 && used >> k & 1) k++;
        pl[i].col = k; used |= 1u << k;
    }
}
/* funções das telas Flash: vt+0x48 do filme (nome, resultado, valores, quantos);
   cada valor tem 16 bytes: tipo (3 = número, 4 = texto) e o conteúdo em +8 */
static void val_num(uint32_t v, double d) { memset(M + v, 0, 16); WR32(v, 3); memcpy(M + v + 8, &d, 8); }
static void val_str(uint32_t v, uint32_t s) { memset(M + v, 0, 16); WR32(v, 4); WR32(v + 8, s); }
static double movie_call(CPU *c, uint32_t mv, const char *fn, uint32_t vals, uint32_t n) {
    uint32_t s = scratch(), a[4] = { s + 0x100, s + 0x80, vals, n };
    snprintf((char *)M + s + 0x100, 0x60, "_root.theController_mc.%s", fn);
    memset(M + s + 0x80, 0, 16); WR32(s + 0x80, 0x14);
    c->ecx = mv; rt_guest_call(c, RD32(RD32(mv) + 0x48), 4, a);
    double d; memcpy(&d, M + s + 0x88, 8); return d;
}

/* 0x4d8220 (thiscall(lobby)): monta as barras dos jogadores. Barra i em +0x88 + 100*i:
   estação, nome (+4) e pontos (+0x4c); a escolhida (+0x6d8) conta a partir de 1.
   Aqui cada barra ocupada vai para o quadro da cor do jogador, que patch_lobby
   (gfxpatch.c) acrescentou à tela. */
extern int g_lobby_bars;
void F_4d8220_gen(CPU *c);
void F_4d8220(CPU *c) {
    uint32_t o = c->ecx;
    F_4d8220_gen(c);
    if (!in_room || !g_lobby_bars) return;
    CPU keep = *c;
    uint32_t h = RD32(o + 0x10), mv = h ? RD32(h + 4) : 0, s = scratch(), sel = RD32(o + 0x6d8);
    if (mv) for (uint32_t i = 0; i < 16; i++) {
        uint32_t e = o + 0x88 + 100 * i, st = RD32(e), nm = RD32(e + 4), sc = RD32(e + 0x4c);
        if (!st) continue;
        for (int k = 0; k < npl; k++) if (pl[k].st == st && pl[k].col >= 0) {
            WR8(s + 0x160, 0); snprintf((char *)M + s + 0x168, 8, "%c%d", i + 1 == sel ? 's' : 'c', pl[k].col & 15);
            val_num(s + 0x90, i); val_str(s + 0xa0, s + 0x168); val_str(s + 0xb0, nm ? nm : s + 0x160); val_str(s + 0xc0, sc ? sc : s + 0x160);
            movie_call(c, mv, "SetUpBar", s + 0x90, 4);
            break;
        }
    }
    *c = keep;
}

/* "Mostrar nomes na corrida": a linha 4 de "Mudar ajustes" (patch_options).
   0x4d9530 (thiscall(tela + 8)) abre a tela e escreve os valores atuais; 0x4d96a0
   (thiscall(tela, ?, comando, ?, linha)) recebe a mudança. */
#define NAMES_ROW 4
extern int g_names_row;
static void names_choose(int on) {
    if (on == my_names && on == room_names) return;
    pthread_mutex_lock(&lmu); my_names = room_names = on; pthread_mutex_unlock(&lmu);
    names_file(1);
    diag("sala", "mostrar nomes na corrida: %s", on ? "ligado" : "desligado");
}
void F_4d9530_gen(CPU *c);
void F_4d9530(CPU *c) {
    uint32_t o = c->ecx;
    F_4d9530_gen(c);
    int set = (int)RD32(0x91eadc);   /* qual lista: 0 = ajustes do host, 10 = os mesmos no campeonato */
    if (!g_names_row || (set && set != 10)) return;
    CPU keep = *c; uint32_t h = RD32(o + 8), mv = h ? RD32(h + 4) : 0, s = scratch();
    if (mv) { val_num(s + 0x90, NAMES_ROW); val_num(s + 0xa0, room_names); movie_call(c, mv, "SetItemValue", s + 0x90, 2); }
    *c = keep;
}
void F_4d96a0_gen(CPU *c);
void F_4d96a0(CPU *c) {
    uint32_t o = c->ecx, row = RD32(c->esp + 16);
    if (!RD32(c->esp + 8) && row >= 0x10000 && atoi((const char *)M + row) == NAMES_ROW) {
        uint32_t h = RD32(o + 0x10), mv = h ? RD32(h + 4) : 0, s = scratch();
        if (mv) { val_num(s + 0x90, NAMES_ROW); names_choose(movie_call(c, mv, "GetItemValue", s + 0x90, 1) != 0); }
        c->esp += 4 + 0x10; return;
    }
    F_4d96a0_gen(c);
}

/* A mesma opção na tela de criar sala, na linha 3 (patch_options). 0x4d4de0
   (thiscall(tela + 8)) abre a tela; 0x4d5040 (thiscall(tela + 8, x)) fecha e é onde o
   jogo lê as escolhas. */
#define CREATE_ROW 3
extern int g_create_row;
void F_4d4de0_gen(CPU *c);
void F_4d4de0(CPU *c) {
    uint32_t o = c->ecx;
    F_4d4de0_gen(c);
    if (!g_create_row) return;
    names_file(0);
    CPU keep = *c; uint32_t h = RD32(o + 8), mv = h ? RD32(h + 4) : 0, s = scratch();
    if (mv) { val_num(s + 0x90, CREATE_ROW); val_num(s + 0xa0, my_names); movie_call(c, mv, "SetItemValue", s + 0x90, 2); }
    *c = keep;
}
void F_4d5040_gen(CPU *c);
void F_4d5040(CPU *c) {
    CPU keep = *c; uint32_t h = RD32(c->ecx + 8), mv = h ? RD32(h + 4) : 0, s = scratch();
    if (mv && g_create_row) { val_num(s + 0x90, CREATE_ROW); names_choose(movie_call(c, mv, "GetItemValue", s + 0x90, 1) != 0); }
    *c = keep;
    F_4d5040_gen(c);
}

/* O que o app desenha por cima da corrida. Uma linha por jogador que largou e
   ainda está na sala, em ordem de cor: "N<cor> <1 = está no lobby> <nome>".
   Com msg, também o próximo aviso ("M<texto>"), que sai da fila. */
int lan_overlay(char *out, int n, int names, int msg) {
    int w = 0; double t = diag_now();
    out[0] = 0;
    pthread_mutex_lock(&lmu);
    if (names && in_room && room_names) for (int col = 0; col < MAXP; col++) for (int i = 0; i < npl; i++) {
        const Pl *p = &pl[i]; int in = 0;
        if (p->col != col) continue;
        for (int k = 0; k < 16; k++) in |= slot[k].human && slot[k].st == p->st;
        if (in && w < n - 40) w += snprintf(out + w, (size_t)(n - w), "N%d %d %s\n", col, p->gone || p->state == 2, p->name);
    }
    while (nmsg && t - msgq[0].at > 20) memmove(msgq, msgq + 1, sizeof msgq[0] * (size_t)--nmsg);
    if (msg && nmsg && me_state >= 9 && me_state <= 11 && w < n - 100) {
        w += snprintf(out + w, (size_t)(n - w), "M%s\n", msgq[0].t);
        diag("sala", "aviso na tela: %s", msgq[0].t);
        memmove(msgq, msgq + 1, sizeof msgq[0] * (size_t)--nmsg);
    }
    pthread_mutex_unlock(&lmu);
    return w;
}

/* ---------- número de pilotos ----------
   0x44e0c0 (cATVNetEventSlotManager::Host_PopulateSlots) completa com a IA até 16,
   seja qual for o limite escolhido para a sala. Aqui o limite vale para todos: a IA
   só ocupa as vagas que sobrarem. Dentro dela, 0x44f010 ("sou o host?") é
   perguntado antes de criar cada piloto (ebp = a vaga). */
static int pop_max, pop_hum;
void F_44f010_gen(CPU *c);
void F_44f010(CPU *c) {
    if (pop_max && RD32(c->esp) == 0x44e52f) {
        int s = (int)c->ebp;
        if (pop_hum < 0) pop_hum = s;
        if (s >= pop_max) { c->eax = 0; c->esp += 4; return; }
    }
    F_44f010_gen(c);
}
static uint32_t pop_count(uint32_t n) {
    uint32_t w = pop_hum > pop_max ? (uint32_t)pop_hum : (uint32_t)pop_max;
    return pop_max && pop_hum >= 0 && n > w ? w : n;
}
void F_45e890_gen(CPU *c);
void F_45e890(CPU *c) { WR32(c->esp + 4, pop_count(RD32(c->esp + 4))); F_45e890_gen(c); }
void F_44e0c0_gen(CPU *c);
void F_44e0c0(CPU *c) {
    uint32_t sm = c->ecx, net = RD32(NET_PTR), r = call0(c, 0x5b72f0, net + 4), m = r ? RD32(r + 0x50) : 0;
    pop_max = m >= 1 && m < 16 ? (int)m : 0; pop_hum = -1;
    memset(slot, 0, sizeof slot);
    c->ecx = sm;
    F_44e0c0_gen(c);
    uint32_t n = pop_count(RD32(sm + 4));
    WR32(sm + 4, n);
    diag("sala", "largada montada: %u pilotos (sala de até %u); os que não são pessoas são da IA", n, m);
    pop_max = 0;
}

/* ---------- colisão e medição da corrida ----------
   0x41ce10 (thiscall(tempos, marcas, motos, n, dt)): só nas corridas em rede. O
   original tira a colisão de toda moto abaixo de 5 m/s por mais de 0,5 s; com um
   dos jogadores parado, os dois se atravessavam. Com a colisão ligada na sala ela
   agora vale sempre, menos para a moto parada de quem já saiu da corrida.
   Moto: +0xa6c posição, +0xacc velocidade (m/s). */
typedef struct { float p[3], v, vmax; double dist, move, still, frz, frz_max; int seen, jumps, frz_n; float jump_max; } Bk;
static Bk bk[16];
static uint32_t bk_obj[16];   /* a moto de cada posição da lista */
static struct { double t0, last, game, fmax; int n, frames, slow; double near_min; int near_n; } rc;
static double w_t, w_game; static int w_fr;   /* janela do último resumo */
static float r_fps, r_speed;
static int slot_gone(int i) {
    for (int k = 0; k < npl; k++) if (pl[k].st == slot[i].st) return pl[k].gone;
    return 1;
}
static const char *slot_name(int i) {
    for (int k = 0; k < npl; k++) if (pl[k].st == slot[i].st) return pl[k].name;
    return slot[i].name[0] ? slot[i].name : "jogador que saiu";
}
static void race_step(uint32_t bikes, int n, double dt) {
    double t = diag_now(), real = t - rc.last;
    if (!rc.last || real > 3 || n != rc.n) {
        memset(bk, 0, sizeof bk); memset(&rc, 0, sizeof rc);
        rc.t0 = t; rc.n = n; rc.near_min = 1e9; w_t = t; w_game = 0; w_fr = 0; real = dt;
        int hum = 0; for (int i = 0; i < n; i++) hum += slot[i].human;
        diag("corrida", "%s em rede: %d pilotos, %d pessoas, %d da IA; colisão %s", mode_name(), n, hum, n - hum, RD8(SETUP + 0x2b28) ? "desligada" : "ligada");
    }
    rc.last = t; rc.game += dt; rc.frames++; w_game += dt; w_fr++;
    if (real > rc.fmax) rc.fmax = real;
    if (real > 0.1) rc.slow++;
    for (int i = 0; i < n; i++) {
        uint32_t o = RD32(bikes + 4 * (uint32_t)i); Bk *b = &bk[i]; float p[3];
        bk_obj[i] = o;
        if (o < 0x10000) continue;
        for (int k = 0; k < 3; k++) p[k] = gf(o + 0xa6c + 4u * (uint32_t)k);
        b->v = gf(o + 0xacc);
        if (b->seen) {
            double d = sqrt((double)(p[0] - b->p[0]) * (p[0] - b->p[0]) + (double)(p[1] - b->p[1]) * (p[1] - b->p[1]) + (double)(p[2] - b->p[2]) * (p[2] - b->p[2]));
            if (d > 2 + 3 * b->v * (dt > real ? dt : real)) { b->jumps++; if (d > b->jump_max) b->jump_max = (float)d; }
            else b->dist += d;
            if (b->v > 1) b->move += dt; else b->still += dt;
            if (b->v > 3 && d < 0.005) { b->frz += real; if (b->frz > b->frz_max) b->frz_max = b->frz; if (b->frz >= 0.25 && b->frz - real < 0.25) b->frz_n++; }
            else b->frz = 0;
        }
        if (b->v > b->vmax) b->vmax = b->v;
        memcpy(b->p, p, sizeof p); b->seen = 1;
    }
    for (int i = 0; i < n; i++) if (slot[i].human) for (int j = i + 1; j < n; j++) if (slot[j].human) {
        double x = bk[i].p[0] - bk[j].p[0], y = bk[i].p[1] - bk[j].p[1], z = bk[i].p[2] - bk[j].p[2], d = sqrt(x * x + y * y + z * z);
        if (d < rc.near_min) rc.near_min = d;
        if (d < 1.5) rc.near_n++;
    }
}
void F_41ce10_gen(CPU *c);
void F_41ce10(CPU *c) {
    uint32_t tm = c->ecx, fl = ARG(0), bikes = ARG(1); int n = (int)ARG(2); float dt = gf(c->esp + 16);
    if (n > 0 && n <= 16) {
        pthread_mutex_lock(&lmu);
        race_step(bikes, n, dt);
        int on = in_room && !RD8(SETUP + 0x2b28);
        if (on) for (int i = 0; i < n; i++) { WR32(tm + 4 * (uint32_t)i, 0); WR8(fl + 0x10 + (uint32_t)i, !(slot[i].human && slot_gone(i) && bk[i].v < 1)); }
        pthread_mutex_unlock(&lmu);
        if (on) { c->esp += 4 + 0x10; return; }
    }
    F_41ce10_gen(c);
}

/* ---------- a moto de quem saiu vira bot ----------
   0x52df70 (thiscall(piloto, f, pode_ia, só_ia, saída, f)) escolhe a cada quadro quem
   pilota: piloto+4 = 0 ninguém, 1 pessoa, 2 IA, 3 outro aparelho; +0x18 = posição na
   lista de motos. Quando um jogador sai, o jogo passa a moto para outro aparelho e o
   3 vira 2; mas para as motos de pessoas a IA era proibida (0x52eafd) e o 3 virava 0:
   a moto ficava parada na pista. Aqui a IA é permitida. Se a moto não for passada a
   ninguém (o aparelho sumiu da rede), cada um que ficou põe a IA nela por conta própria. */
static double gone_at[16];
static uint8_t ia_here[16];   /* a IA deste aparelho pilota a moto? */
static int upd_lost(CPU *c, int i) {   /* os dados da moto ainda são do aparelho que saiu, ou de ninguém? */
    uint32_t net = RD32(NET_PTR), s = scratch() + 0x70, a[2] = { s, (uint32_t)i };
    c->ecx = RD32(net + 0x80); rt_guest_call(c, 0x44cc30, 2, a);
    int lost = 1; uint32_t st = 0;
    if (call0(c, 0x44b3e0, s) & 0xff) {
        st = call0(c, 0x73f430, RD32(s));
        for (int k = 0; k < npl; k++) if (pl[k].st == st && st != slot[i].st) lost = 0;
    }
    call0(c, 0x73e820, s);
    return lost;
}
void F_52df70_gen(CPU *c);
void F_52df70(CPU *c) {
    uint32_t b = c->ecx, i = RD32(b + 0x18), was = RD32(b + 4);
    int other = in_room && i < 16 && slot[i].human && !slot[i].me;
    if (other) {
        WR32(c->esp + 8, 1);
        if (!slot_gone((int)i)) gone_at[i] = 0;
        else {
            double t = diag_now();
            if (!gone_at[i]) gone_at[i] = t;
            if (!was && RD32(b + 0x10)) WR32(b + 4, 3);
            if (t - gone_at[i] > 1) {
                uint32_t sp = c->esp;
                int lost = upd_lost(c, (int)i);
                c->esp = sp; c->ecx = b;
                if (lost) WR32(c->esp + 12, 1);
            }
        }
    }
    F_52df70_gen(c);
    if (i < 16) ia_here[i] = other && RD32(b + 4) == 2;
    if (other && RD32(b + 4) != was) {
        static const char *const Q[] = { "ninguém", "uma pessoa", "a IA deste aparelho", "outro aparelho" };
        uint32_t q = RD32(b + 4);
        diag("corrida", "a moto de %s agora é pilotada por: %s", slot_name((int)i), q < 4 ? Q[q] : "?");
    }
}

/* ---------- o piloto de quem saiu volta para a moto ----------
   Se o jogador saiu com o piloto caído, a IA assumia a moto e o piloto ficava de pé na
   pista (teste-lan-3). 0x40b300 (cdecl) monta a cada quadro os dados do piloto: arg 0 =
   regras da pista (+0x18 fase da queda, 0 = nenhuma; +0x1c caído; +0x58 = 1 manda montar),
   3 = moto, 15 = física (+0x138 = 1 pede para cair), 18 = piloto (+0x27c = fora da moto).
   Só mexe em moto de quem saiu, pilotada pela IA deste aparelho. O jogo tem a vez dele:
   1 s quando já deu a queda por encerrada, 8 s no meio dela. */
static double fora_t[16];
void lan_rider(uint32_t bike, uint32_t trk, uint32_t phy, uint32_t rider) {
    int i = 0;
    while (i < 16 && bk_obj[i] != bike) i++;
    if (i == 16 || bike < 0x10000 || trk < 0x10000 || phy < 0x10000 || rider < 0x10000) return;
    if (!in_room || !slot[i].human || slot[i].me || !ia_here[i] || !slot_gone(i) || !RD32(rider + 0x27c)) { fora_t[i] = 0; return; }
    double t = diag_now(); uint32_t fase = RD32(trk + 0x18), caido = RD8(trk + 0x1c), pede = RD32(phy + 0x138);
    if (!fora_t[i]) {
        fora_t[i] = t;
        diag("corrida", "o piloto de %s está fora da moto (fase %u, caído %u, física %u)", slot_name(i), fase, caido, pede);
    }
    if (t - fora_t[i] < (fase || caido ? 8 : 1)) return;
    WR32(trk + 0x18, 0); WR8(trk + 0x1c, 0); WR8(trk + 0x57, 0); WR8(trk + 0x58, 1); WR32(phy + 0x138, 0);
    diag("corrida", "o piloto de %s voltou para a moto (fase %u, caído %u, física %u)", slot_name(i), fase, caido, pede);
    fora_t[i] = 0;
}
void F_40b300_gen(CPU *c);
void F_40b300(CPU *c) {
    if (in_room) lan_rider(ARG(3), ARG(0), ARG(15), ARG(18));
    F_40b300_gen(c);
}

/* ---------- resultados de quem saiu ----------
   0x4e9d20 (thiscall(regras, antes, dt, prova, x, agora)) calcula a cada quadro os
   resultados de todos a partir dos do quadro anterior e chama 0x4e95c0 para pôr em
   ordem. agora+4 = ordem de chegada, +0xc = um objeto por piloto: +0x24 posição, +0x1c
   tempo, +0xb0 melhor volta, +0xc8 tempo final, +0x5c maior combo, +0xdc pontos do
   Freestyle. A tela final lê daí. Quando alguém sai, os valores dele são guardados e
   postos de volta a cada quadro. As regras do jogo continuam vendo os valores do bot:
   eles voltam ao lugar antes da conta seguinte. */
#define FZ 8
static const uint8_t FZ_RACE[FZ] = { 0x1c, 0x2c, 0x5c, 0xb0, 0xbc, 0xc8, 0xcc };
static const uint8_t FZ_STYLE[FZ] = { 0x1c, 0x2c, 0x5c, 0xb0, 0xdc };
static const uint8_t FZ_RIDE[FZ] = { 0x1c, 0x2c, 0x5c, 0xb0, 0xc8, 0xcc, 0xd0, 0xd4 };
static struct { int on; uint32_t obj, pos, keep[FZ], bot[FZ]; } fz[16];
static uint32_t fz_rules, fz_data, fz_prev, fz_kind; static int fz_in;
static const uint8_t *fz_list(void) { return fz_kind == 1 ? FZ_STYLE : fz_kind == 2 ? FZ_RIDE : FZ_RACE; }
void F_4e9d20_gen(CPU *c);
void F_4e9d20(CPU *c) {
    uint32_t rules = c->ecx, prev = ARG(0), set = ARG(2), r = RD32(set + 0x7c), k = RD32(set + 20 * r);
    if (rules != fz_rules || k != fz_kind || !in_room || (me_state >= 1 && me_state <= 8)) { memset(fz, 0, sizeof fz); fz_data = 0; }
    fz_rules = rules; fz_kind = k; fz_prev = prev;
    if (prev == fz_data) for (int i = 0; i < 16; i++) if (fz[i].on && fz[i].obj == RD32(RD32(prev + 0xc) + 4u * (uint32_t)i))
        for (int j = 0; j < FZ && fz_list()[j]; j++) WR32(fz[i].obj + fz_list()[j], fz[i].bot[j]);
    fz_data = 0;
    c->ecx = rules; fz_in = 1;
    F_4e9d20_gen(c);
    fz_in = 0;
}
void F_4e95c0_gen(CPU *c);
void F_4e95c0(CPU *c) {
    uint32_t n = RD32(c->ecx), d = ARG(1), ord = RD32(d + 4), objs = RD32(d + 0xc); int any = 0;
    if (!fz_in || !in_room || n > 16) { F_4e95c0_gen(c); return; }
    const uint8_t *L = fz_list();
    for (uint32_t i = 0; i < n; i++) {
        uint32_t o = RD32(objs + 4 * i);
        if (!fz[i].on) {
            if (!slot[i].human || slot[i].me || !slot_gone((int)i)) continue;
            fz[i].on = 1; fz[i].pos = RD32(RD32(RD32(fz_prev + 0xc) + 4 * i) + 0x24);
            if (fz[i].pos >= n) fz[i].pos = n - 1;
            for (int j = 0; j < FZ && L[j]; j++) fz[i].keep[j] = RD32(o + L[j]);
            char x[48] = "";
            if (fz_kind == 1) snprintf(x, sizeof x, ", %d pontos, maior combo %d", (int)RD32(o + 0xdc), (int)RD32(o + 0x5c));
            diag("corrida", "%s saiu: resultado guardado em %uº, com %.0f s de corrida, melhor volta %.2f s%s", slot_name((int)i), fz[i].pos + 1, rc.game, gf(o + 0xb0), x);
        }
        fz[i].obj = o; any = 1;
        for (int j = 0; j < FZ && L[j]; j++) { fz[i].bot[j] = RD32(o + L[j]); WR32(o + L[j], fz[i].keep[j]); }
    }
    F_4e95c0_gen(c);
    if (!any) return;
    fz_data = d;
    if (fz_kind == 1) return;   /* no Freestyle a posição sai dos pontos guardados */
    uint32_t was[16], now[16], k = 0;
    memset(now, 0xff, sizeof now);
    for (uint32_t p = 0; p < n; p++) was[p] = RD32(ord + 4 * p);
    for (uint32_t i = 0; i < n; i++) if (fz[i].on) { uint32_t p = fz[i].pos; while (now[p] != ~0u) p = (p + 1) % n; now[p] = i; }
    for (uint32_t p = 0; p < n; p++) {
        if (now[p] != ~0u) continue;
        while (k < n && was[k] < 16 && fz[was[k]].on) k++;
        if (k < n) now[p] = was[k++];
    }
    for (uint32_t p = 0; p < n; p++) if (now[p] < n) { WR32(ord + 4 * p, now[p]); WR32(RD32(objs + 4 * now[p]) + 0x24, p); }
}

/* ---------- resumo trocado entre os aparelhos ----------
   Cada celular conta aos outros onde está de verdade e como está rodando. Assim um
   só log mostra os dois lados: quanto o piloto do outro aparece fora do lugar. */
typedef struct { char name[18]; uint8_t state, racing; float p[3], v, dist, fps, speed; int32_t jumps; uint8_t host, names; } Share;
_Static_assert(sizeof(Share) <= LAN_SHARE_MAX, "resumo grande demais");
static struct { uint32_t ip; char name[20]; Share s; double at, err, err_max; int nerr; } rem[MAXP];
static int race_on(void) { return rc.last && diag_now() - rc.last < 1.5; }
int lan_share(uint8_t *out) {
    Share s; memset(&s, 0, sizeof s);
    pthread_mutex_lock(&lmu);
    int ok = 0;
    for (int k = 0; k < npl; k++) if (pl[k].me) { snprintf(s.name, sizeof s.name, "%.17s", pl[k].name); s.state = (uint8_t)pl[k].state; s.host = (uint8_t)pl[k].host; ok = in_room; }
    s.names = (uint8_t)room_names;
    s.racing = (uint8_t)race_on(); s.fps = r_fps; s.speed = r_speed;
    for (int i = 0; i < 16; i++) if (slot[i].human && slot[i].me) {
        memcpy(s.p, bk[i].p, sizeof s.p); s.v = bk[i].v; s.dist = (float)bk[i].dist; s.jumps = bk[i].jumps; break;
    }
    pthread_mutex_unlock(&lmu);
    memcpy(out, &s, sizeof s);
    return ok ? (int)sizeof s : 0;
}
void lan_shared(uint32_t ip, const uint8_t *d, int n) {
    Share s; if (n != (int)sizeof s) return;
    memcpy(&s, d, sizeof s); s.name[17] = 0;
    for (char *q = s.name; *q; q++) if ((unsigned char)*q < 32) *q = '?';
    pthread_mutex_lock(&lmu);
    int k = 0; while (k < MAXP && rem[k].ip && rem[k].ip != ip) k++;
    if (k < MAXP) {
        if (s.host && in_room && s.names != room_names) { room_names = s.names; diag("sala", "nomes na corrida: %s (escolha do host)", room_names ? "ligado" : "desligado"); }
        rem[k].ip = ip; rem[k].s = s; rem[k].at = diag_now(); snprintf(rem[k].name, sizeof rem[k].name, "%s", s.name);
        if (s.racing && race_on()) for (int i = 0; i < 16; i++) if (slot[i].human && !slot[i].me && bk[i].seen && !strcmp(slot_name(i), s.name)) {
            double x = bk[i].p[0] - s.p[0], y = bk[i].p[1] - s.p[1], z = bk[i].p[2] - s.p[2], e = sqrt(x * x + y * y + z * z);
            if (isfinite(e)) { rem[k].err += e; rem[k].nerr++; if (e > rem[k].err_max) rem[k].err_max = e; }
            break;
        }
    }
    pthread_mutex_unlock(&lmu);
}
void lan_peer_name(uint32_t ip, char *out, int n) {
    out[0] = 0;
    pthread_mutex_lock(&lmu);
    for (int k = 0; k < MAXP; k++) if (rem[k].ip == ip) snprintf(out, (size_t)n, "%s", rem[k].name);
    pthread_mutex_unlock(&lmu);
}
void lan_report(double dt) {
    static int was;
    (void)dt;
    pthread_mutex_lock(&lmu);
    int on = race_on(); double t = diag_now();
    if ((on || was) && rc.last) {
        double w = rc.last - w_t;
        if (w > 1) { r_fps = (float)(w_fr / w); r_speed = (float)(100 * w_game / w); w_t = rc.last; w_game = 0; w_fr = 0; }
        diag("corrida", "%s %s, %.0f s: %.0f FPS, velocidade do jogo %.0f%% (100%% = normal), maior travada %.2f s, quadros acima de 0,1 s: %d",
             mode_name(), on ? "em curso" : "terminou aqui", rc.last - rc.t0, r_fps, r_speed, rc.fmax, rc.slow);
        double bd = 0; int bots = 0;
        for (int i = 0; i < rc.n; i++) {
            Bk *b = &bk[i];
            if (!slot[i].human) { bots++; bd += b->dist; continue; }
            diag("corrida", "  %s%s: andou %.0f m, agora %.0f km/h, máxima %.0f km/h, parado %.0f s, saltos %d (maior %.1f m), congelou %d vez(es) (maior %.2f s)%s",
                 slot_name(i), slot[i].me ? " (este aparelho)" : "", b->dist, b->v * 3.6, b->vmax * 3.6, b->still, b->jumps, b->jump_max, b->frz_n, b->frz_max,
                 slot_gone(i) ? ", já saiu" : "");
        }
        if (bots) diag("corrida", "  %d da IA: andaram em média %.0f m", bots, bd / bots);
        if (rc.near_min < 1e8) diag("corrida", "  menor distância entre dois jogadores: %.1f m; quadros encostados (menos de 1,5 m): %d", rc.near_min, rc.near_n);
    }
    was = on;
    for (int k = 0; k < MAXP; k++) if (rem[k].ip && t - rem[k].at < 10) {
        Share *s = &rem[k].s;
        if (s->racing && s->fps > 0) diag("corrida", "  no aparelho de %s: %.0f FPS, velocidade do jogo %.0f%%, andou %.0f m, saltos %d", rem[k].name, s->fps, s->speed, s->dist, s->jumps);
        if (rem[k].nerr) diag("corrida", "  %s aparece aqui, em média, a %.1f m de onde está de verdade (máximo %.1f m)", rem[k].name, rem[k].err / rem[k].nerr, rem[k].err_max);
        rem[k].err = rem[k].err_max = 0; rem[k].nerr = 0;
    }
    pthread_mutex_unlock(&lmu);
}

/* ---------- mensagens internas da rede do jogo ----------
   0x6450b0 é o printf de depuração, vazio na versão final. As frases da rede do
   jogo (sala, troca de host, vagas) voltam a sair, no log. Só lê a pilha: os
   registradores ficam como estavam. */
static void guest_fmt(CPU *c, const char *f, uint32_t a, char *out, size_t cap) {
    size_t n = 0; (void)c;
    while (*f && n + 1 < cap) {
        if (*f != '%') { if (*f != '\n') out[n++] = *f; f++; continue; }
        char sp[16]; int k = 0; sp[k++] = *f++;
        while (*f && strchr("0123456789.-+# l", *f) && k < 12) sp[k++] = *f++;
        char t = *f ? *f++ : 0; sp[k] = t; sp[k + 1] = 0; int w = 0; char *o = out + n; size_t r = cap - n;
        if (t == '%') w = snprintf(o, r, "%%");
        else if (t == 's') { uint32_t p = RD32(a); a += 4; w = snprintf(o, r, "%.60s", p >= 0x10000 && p < HEAP_END ? (const char *)M + p : "(nulo)"); }
        else if (strchr("feg", t) && t) { double v; memcpy(&v, M + a, 8); a += 8; w = snprintf(o, r, "%.3f", v); }
        else if (t && strchr("diuxXcp", t)) { uint32_t v = RD32(a); a += 4; if (strchr(sp, 'l')) w = snprintf(o, r, "%u", v); else if (t == 'p') w = snprintf(o, r, "%x", v); else w = snprintf(o, r, sp, v); }
        else break;
        if (w > 0) n += (size_t)w < r ? (size_t)w : r - 1;
    }
    out[n < cap ? n : cap - 1] = 0;
}
void F_6450b0(CPU *c) {
    uint32_t f = RD32(c->esp + 4);
    if ((f >= 0x7fd900 && f < 0x801900) || (f >= 0x83d800 && f < 0x841000) || f == 0x7f27cc || f == 0x7f27b4) {
        const char *q = (const char *)M + f;
        if (q[0] == '%' && q[1] == 's' && (!q[2] || q[2] == '\n')) { c->esp += 4; return; }   /* só o valor, sem frase: nome de conta, chaves */
        static struct { uint32_t f, n; double t; } seen[256]; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
        double t = diag_now(); int ok = 0; uint32_t skip = 0;
        pthread_mutex_lock(&mu);
        for (uint32_t i = 0, k = f >> 2; i < 256; i++, k++) {
            k &= 255;
            if (seen[k].f && seen[k].f != f) continue;
            seen[k].f = f; ok = seen[k].n < 6 || t - seen[k].t > 10;   /* as repetidas saem no máximo a cada 10 s */
            seen[k].n++;
            if (ok) { skip = seen[k].n; seen[k].t = t; }
            break;
        }
        pthread_mutex_unlock(&mu);
        if (ok) { char b[240]; guest_fmt(c, (const char *)M + f, c->esp + 8, b, sizeof b); diag("jogo-rede", "%s (nº %u)", b, skip); }
    }
    c->esp += 4;
}
