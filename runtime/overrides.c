/* Funções do jogo/bibliotecas reescritas à mão.
   O recompilador gera a versão original com o sufixo _gen (lista OVERRIDES
   em recomp/gen.py) e todas as chamadas passam a vir para cá. */
#include <stdio.h>
#include <string.h>
#include "velocimetro.h"
#include "cpu.h"
#include "x86ops.h"
#include "diag.h"
#include <pthread.h>
#include "voz.h"
#include "rt.h"
static void som_resumo(void);   /* sons que não tocaram; ver ev_get_log */

void F_300aa45(CPU *c);
void F_300a970(CPU *c);
void F_300aa69(CPU *c);
void F_300c217(CPU *c);

static float ldf(uint32_t a) { float f; memcpy(&f, M + a, 4); return f; }
static void stf(uint32_t a, float f) { memcpy(M + a, &f, 4); }

#define CG_MAX_DEPTH 24
#define CG_MAX_ITEMS 4096

static void cg_bad(const char *what, uint32_t g, uint32_t n, int depth) {
    char k[48]; snprintf(k, sizeof k, "cgloop:%s:%08x", what, g);
    if (diag_once(k))
        diag("som", "FMOD: lista de %s do grupo 0x%08x não fecha (nó 0x%08x, nível %d); interrompida para não travar",
             what, g, n, depth);
}

/* Grupo filho já apagado (memória zerada: a sentinela da lista de canais em
   +0x24 nunca é 0 num grupo vivo) ainda pendurado na lista do pai. Na 0.44,
   saindo do tutorial, isso deixou o menu a 8 fps (o FMOD gastava ~100 ms por
   quadro andando pela lista estragada). Tira o nó da lista do pai: o anterior
   passa a apontar para a cabeça (o "próximo" do nó apagado se perdeu). Nós:
   {próximo, anterior}. */
static int cg_dead_child(uint32_t g, uint32_t head, uint32_t prev, uint32_t n) {
    if (!n || n == head || RD32(n + 0x24) != 0) return 0;
    WR32(prev, head);
    WR32(head + 4, prev);
    char k[48]; snprintf(k, sizeof k, "cgdead:%08x", n);
    if (diag_once(k)) {
        char w[200]; rt_free_who(n, w, sizeof w);
        diag("som", "FMOD: grupo de canais já apagado (0x%08x) ainda na lista do grupo 0x%08x; tirado da lista%s", n, g, w);
    }
    return 1;
}

/* fmodex 0x3008fdb: ChannelGroupI::updateFinalVolume.
   volume final = volume próprio (+0x38) x volume final do pai (+0x1c -> +0x3c);
   depois repassa aos grupos filhos (lista circular em +0x20) e aos canais
   (lista circular com sentinela em +0x24, canal em nó+8).  A versão original
   fica em laço infinito se alguma lista estiver circular sem voltar à
   cabeça; aqui há limite de profundidade e de itens. */
static void cg_update(CPU *c, uint32_t g, int depth) {
    uint32_t parent = RD32(g + 0x1c);
    float pv = parent ? ldf(parent + 0x3c) : 1.0f;
    float v = (float)((double)ldf(g + 0x38) * (double)pv);
    float old = ldf(g + 0x3c);
    uint32_t changed = !(v == old);
    stf(g + 0x3c, v);

    uint32_t head = RD32(g + 0x20);
    if (head) {
        uint32_t n = RD32(head), prev = head;
        int cnt = 0;
        while (n != head) {
            if (cg_dead_child(g, head, prev, n)) break;
            if (!n || depth >= CG_MAX_DEPTH || ++cnt > CG_MAX_ITEMS || n == g) { cg_bad("grupos", g, n, depth); break; }
            cg_update(c, n, depth + 1);
            prev = n;
            n = RD32(n);
            head = RD32(g + 0x20);
        }
    }

    uint32_t sent = g + 0x24;
    uint32_t n = RD32(sent);
    int cnt = 0;
    while (n != sent) {
        if (!n || ++cnt > CG_MAX_ITEMS) { cg_bad("canais", g, n, depth); break; }
        uint32_t ch = RD32(n + 8);
        uint32_t ebx = c->ebx, esi = c->esi, edi = c->edi, ebp = c->ebp;
        /* float local no convidado para o resultado de F_300aa45 */
        c->esp -= 4;
        uint32_t tmp = c->esp;
        stf(tmp, 1.0f);
        PUSH(c, tmp); c->ecx = ch; PUSH(c, 0x300904eu); F_300aa45(c);   /* ret 4 */
        float cv = ldf(tmp);
        uint32_t fb; memcpy(&fb, &cv, 4);
        PUSH(c, changed); PUSH(c, fb); c->ecx = ch; PUSH(c, 0x300905fu); F_300a970(c);  /* ret 8 */
        c->esp += 4;
        c->ebx = ebx; c->esi = esi; c->edi = edi; c->ebp = ebp;
        n = RD32(n);
    }
}

void F_3008fdb(CPU *c) {
    uint32_t esi = c->esi, edi = c->edi, ebx = c->ebx, ebp = c->ebp;
    c->esp -= 16;   /* espaço como o da função original (ebp, 2 locais, esi) */
    cg_update(c, c->ecx, 0);
    c->esp += 16;
    c->esi = esi; c->edi = edi; c->ebx = ebx; c->ebp = ebp;
    c->eax = 0;
    c->esp += 4;    /* ret */
}

/* fmodex 0x3009083: a irmã de updateFinalVolume para o segundo valor do
   grupo (próprio em +0x50, final em +0x54; provavelmente o pitch final).
   Mesma estrutura: final = próprio x final do pai, depois grupos filhos
   (+0x20) e canais (sentinela em +0x24): F_300aa69(canal, &tmp) e
   F_300c217(canal, tmp).  Travou na criação de ATV da 0.27 com a lista em
   círculo; aqui com os mesmos limites de cg_update. */
static void cg_update2(CPU *c, uint32_t g, int depth) {
    uint32_t parent = RD32(g + 0x1c);
    float pv = parent ? ldf(parent + 0x54) : 1.0f;
    stf(g + 0x54, (float)((double)ldf(g + 0x50) * (double)pv));

    uint32_t head = RD32(g + 0x20);
    if (head) {
        uint32_t n = RD32(head), prev = head;
        int cnt = 0;
        while (n != head) {
            if (cg_dead_child(g, head, prev, n)) break;
            if (!n || depth >= CG_MAX_DEPTH || ++cnt > CG_MAX_ITEMS || n == g) { cg_bad("grupos (2)", g, n, depth); break; }
            cg_update2(c, n, depth + 1);
            prev = n;
            n = RD32(n);
            head = RD32(g + 0x20);
        }
    }

    uint32_t sent = g + 0x24;
    uint32_t n = RD32(sent);
    if (n == sent) return;
    uint32_t ebx = c->ebx, esi = c->esi, edi = c->edi, ebp = c->ebp;
    c->esp -= 4;
    uint32_t tmp = c->esp;     /* o [ebp-4] da original: começa com o valor do pai */
    stf(tmp, pv);
    int cnt = 0;
    while (n != sent) {
        if (!n || ++cnt > CG_MAX_ITEMS) { cg_bad("canais (2)", g, n, depth); break; }
        uint32_t ch = RD32(n + 8);
        PUSH(c, tmp); c->ecx = ch; PUSH(c, 0x30090d8u); F_300aa69(c);   /* ret 4 */
        uint32_t fb = RD32(tmp);
        PUSH(c, fb); c->ecx = ch; PUSH(c, 0x30090e6u); F_300c217(c);    /* ret 4 */
        c->ebx = ebx; c->esi = esi; c->edi = edi; c->ebp = ebp;
        n = RD32(n);
    }
    c->esp += 4;
}

void F_3009083(CPU *c) {
    uint32_t esi = c->esi, edi = c->edi, ebx = c->ebx, ebp = c->ebp;
    c->esp -= 20;   /* espaço como o da função original */
    cg_update2(c, c->ecx, 0);
    c->esp += 20;
    c->esi = esi; c->edi = edi; c->ebx = ebx; c->ebp = ebp;
    c->eax = 0;
    c->esp += 4;    /* ret */
}

/* ---------- Scaleform: Invoke(nome, ...) ----------
   O jogo de PC chama sempre a versão "PC" das funções das telas Flash; os
   mesmos arquivos trazem as versões de Xbox 360 (Xenon) e PS3.  Conforme
   ATV_PAD_STYLE o nome é trocado antes de chegar ao Scaleform. */
#include <stdlib.h>
#include "rt.h"
int rt_pad_style(void);
void F_6950c0_gen(CPU *c);
void F_698960_gen(CPU *c);

static uint32_t gstr(const char *s) {
    size_t n = strlen(s) + 1;
    uint32_t g = rt_malloc((uint32_t)n);
    memcpy(M + g, s, n);
    return g;
}

static void gfx_name(CPU *c) {
    static int log = -1;
    static uint32_t s_xenon, s_ps3;
    if (log < 0) log = getenv("ATV_GFXLOG") != NULL;
    uint32_t a = c->esp + 4, p = RD32(a);
    if (!p) return;
    const char *n = (const char *)(M + p);
    if (log) fprintf(stderr, "[gfx] invoke %.80s\n", n);
    if (strstr(n, "anim_") || strstr(n, "pcText") || strstr(n, "Training")) {
        static unsigned k;
        if (k++ < 100) diag("treino", "Scaleform: %.100s", n);
    }
    int st = rt_pad_style();
    if (!st) return;
    if (!strcmp(n, "InitPC")) {
        if (st == 1) { if (!s_xenon) s_xenon = gstr("InitXenon"); WR32(a, s_xenon); }
        else { if (!s_ps3) s_ps3 = gstr("InitPS3"); WR32(a, s_ps3); }
    }
}
void F_6950c0(CPU *c) { gfx_name(c); F_6950c0_gen(c); }
void F_698960(CPU *c) { gfx_name(c); F_698960_gen(c); }

/* Tela de controles (cControlOptions): a versão de PC mostra o mapeamento do
   teclado ou de um controle, escolhido na linha "dispositivo". Aqui fica
   sempre no controle (índice 1 = primeiro controle; 0 = teclado). A função
   0x494520 redesenha a lista para o dispositivo atual e é chamada ao abrir a
   tela e depois de "próximo/anterior dispositivo". */
void F_494520_gen(CPU *c);
void F_494520(CPU *c) {
    uint32_t self = c->ecx;
    if (self && RD32(self + 0x8c) >= 1 && RD32(self + 0x90) != 1 && !getenv("ATV_KEYBOARD_MAP"))
        WR32(self + 0x90, 1);
    F_494520_gen(c);
}

/* Resposta da caixa "Are you sure you want to quit?" do menu principal
   (1 = sim). No PC o jogo desmonta tudo (FMOD, threads) antes de sair, e aqui
   esse desmonte trava. O save já está gravado nesse ponto, então ao confirmar
   o processo sai direto, como o "Sair do jogo" do menu lateral. */
#include <unistd.h>
int android_quit_task(void) __attribute__((weak));
void F_4ca5a0_gen(CPU *c);
void F_4ca5a0(CPU *c) {
    if (RD32(c->esp + 4) == 1 && !getenv("ATV_QUIT_NORMAL")) {
        som_resumo();
        diag("estado", "Quit confirmado no menu do jogo: saindo");
        fflush(NULL);
        /* Android: o Java tira o app dos recentes e mata o processo; se não
           acontecer em 2 s, sai daqui mesmo */
        if (android_quit_task && android_quit_task()) usleep(2000000);
        _exit(0);
    }
    F_4ca5a0_gen(c);
}

/* 0x7485b0 (cdecl(lista, tipo, ms)): pergunta à rede local quem tem partida aberta e
   espera ms parado. O jogo espera 1 s; num celular a resposta pode chegar depois
   disso, porque o Wi-Fi dorme entre um pacote e outro. net.c repete a pergunta. */
void F_7485b0_gen(CPU *c);
void F_7485b0(CPU *c) {
    if (RD32(c->esp + 12) < 2000) WR32(c->esp + 12, 2000);
    F_7485b0_gen(c);
}

/* 0x646750: o jogo usa WMI para listar os controles XInput (VID/PID) e marcar
   o controle do DirectInput como "Xbox" (byte +0x2ed do dispositivo). Com essa
   marca ele aplica o mapeamento padrão próprio para controle de Xbox 360
   (tabelas 0x84f708/0x84f7c8); sem ela fica num genérico. Não há WMI aqui, então
   acrescentamos à lista (0x9804e0) o produto do nosso controle virtual. */
void F_646750_gen(CPU *c);
void F_646750(CPU *c) {
    F_646750_gen(c);
    if (getenv("ATV_NO_XPAD")) return;
    uint32_t sz = 8, node = rt_guest_call(c, 0x5a2860, 1, &sz);
    if (!node) return;
    WR32(node, 0x41545631u);            /* guidProduct.Data1 do controle (input_null.c) */
    WR32(node + 4, RD32(0x9804e0));
    WR32(0x9804e0, node);
    diag("controle", "controle marcado como Xbox 360 para o jogo (mapeamento padrão do jogo)");
}

/* 0x6476a0 (thiscall, 3 args: dispositivo {éTeclado, índice}, tabela 0xC0,
   tabela 0x90): grava o mapeamento de um dispositivo. Saves feitos enquanto o
   jogo não reconhecia o controle trazem o controle todo "No Bind" (tipo 3 em
   todas as entradas); nesse caso usamos o padrão do jogo para Xbox 360. */
static int binds_empty(uint32_t t, uint32_t n) {
    for (uint32_t i = 0; i < n; i += 12) if (RD32(t + i + 4) != 3) return 0;
    return 1;
}
void F_6476a0_gen(CPU *c);
void F_6476a0(CPU *c) {
    uint32_t dev = RD32(c->esp + 4), t1 = RD32(c->esp + 8), t2 = RD32(c->esp + 12);
    if (!getenv("ATV_NO_XPAD") && dev && RD32(dev) == 0 && t1 != 0x84f708 &&
        binds_empty(t1, 0xc0) && binds_empty(t2, 0x90)) {
        WR32(c->esp + 8, 0x84f708); WR32(c->esp + 12, 0x84f7c8);
        diag("controle", "mapeamento do controle %u vazio: aplicado o padrão do jogo para Xbox 360", RD32(dev + 4));
    }
    F_6476a0_gen(c);
}

/* 0x42a790 (salta para 0x51e550): valores padrão de um perfil novo (sem save). O jogo começa em
   qualidade baixa (GfxQualityMode 0), sem sombras e 1024x768, que nem existe
   na lista de resoluções do celular (fica esticado). ATV_DEF_TIER, escolhido
   pelo app conforme o aparelho: 0 = fraco (baixa, 540p), 1 = intermediário
   (alta, sombras, 720p), 2 = forte (alta, sombras, 1080p). */
uint32_t rt_mode_width(uint32_t h);
void F_42a790_gen(CPU *c);
void F_42a790(CPU *c) {
    uint32_t self = c->ecx;
    F_42a790_gen(c);
    const char *e = getenv("ATV_DEF_TIER");
    if (!e || !self) return;
    int tier = atoi(e); if (tier < 0) tier = 0; if (tier > 2) tier = 2;
    static const uint32_t H[3] = { 540, 720, 1080 };
    uint32_t h = H[tier], w = rt_mode_width(h);
    if (!w) { h = 720; w = rt_mode_width(h); }
    WR32(self + 0x110, tier ? 2 : 0);          /* GfxQualityMode: 0 baixa, 1 média, 2 alta */
    WR8(self + 0x10e, tier ? 1 : 0);            /* ShadowsEnabled */
    if (w) { WR32(self + 0x114, w); WR32(self + 0x118, h); }
    const char *gpu = getenv("ATV_GPU_NAME");
    diag("estado", "perfil novo: padrão do aparelho nível %d (%s) -> qualidade %s, sombras %s, %ux%u", tier,
         gpu ? gpu : "?", tier ? "alta" : "baixa", tier ? "sim" : "não", w ? w : 1024, w ? h : 768);
}

/* 0x42af80 (thiscall, 1 arg: o leitor/gravador): lê ou grava as opções de
   vídeo do perfil (GfxScreenResolutionWidth/Height em this+0x114/0x118).
   Perfis antigos guardam 1280x720 (16:9), que no celular sai esticado. Se a
   altura existe na lista de resoluções (que segue a proporção da tela),
   troca a largura pela da lista: o jogo usa campo de visão vertical, então
   a imagem fica mais larga dos lados, sem esticar. */
void F_42af80_gen(CPU *c);
void F_42af80(CPU *c) {
    uint32_t self = c->ecx;
    F_42af80_gen(c);
    if (!self || getenv("ATV_ASPECT_16_9")) return;
    uint32_t w = RD32(self + 0x114), h = RD32(self + 0x118), mw = h ? rt_mode_width(h) : 0;
    if (mw && w != mw) {
        WR32(self + 0x114, mw);
        diag("estado", "resolução do perfil %ux%u -> %ux%u (formato da tela)", w, h, mw, h);
    }
}

/* 0x4e17b0 (thiscall, 1 arg): máquina de estados da corrida, chamada a cada
   quadro enquanto há uma corrida. Estado em this+8: 0 RESET, 1 LEVEL_INTRO,
   2 PLAYER_INTRO, 3 PLAYER_INTRO_COUNTDOWN, 4 RACING_WAITING_FOR_PLAYERS,
   5 RACING_COUNTDOWN, 6 RACING, 7 PLAYER_FINISHED ("Finished" na tela),
   8 ALL_FINISHED, 0xb TRAINING_WAITING_FOR_COUNTDOWN (textos de log do próprio
   jogo em 0x81832f..0x81872c). Serve para o app trocar o layout dos controles
   de toque. Sem chamadas por 1,5 s (saiu da corrida, tela de carregamento)
   conta como menu. */
#include <time.h>
static volatile int g_race_st = -1;
static volatile double g_race_t;
static volatile uint32_t g_pause_obj;
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static volatile int g_race_over;   /* a tela de fim já apareceu; dela até a próxima largada não há mais comandos nem velocímetro */
int rt_race_over(void) { return g_race_over; }
void rt_prompt_refresh(void);
void F_4e17b0_gen(CPU *c);
void F_4e17b0(CPU *c) {
    uint32_t self = c->ecx;
    F_4e17b0_gen(c);
    if (!self) return;
    int st = (int)RD32(self + 8);
    int mudou = st != g_race_st;
    if (mudou) { diag("corrida", "estado da corrida: %d", st); som_resumo(); }
    if (st < 5) g_pause_obj = 0, g_race_over = 0;   /* corrida nova: o objeto da pausa anterior pode já não existir */
    g_race_st = st;
    g_race_t = mono();
    if (mudou) rt_prompt_refresh();
    { extern volatile int rt_prof_tag; rt_prof_tag = st >= 3 && st <= 6; }   /* perfil: amostras da corrida */
}
/* Com o menu lateral aberto o jogo não roda e a corrida "sumiria" depois de
   1,5 s: enquanto durar o congelamento vale a resposta do começo dele. */
static volatile int g_race_hold = -1;   /* -1 = sem congelamento, 0 = menu, 1 = corrida */
static int race_live(void) { return g_race_hold >= 0 ? g_race_hold : g_race_st >= 0 && mono() - g_race_t <= 1.5; }
void rt_race_hold(int on) {
    if (on) { if (g_race_hold < 0) g_race_hold = race_live(); }
    else { if (g_race_hold == 1) g_race_t = mono(); g_race_hold = -1; }
}
int rt_race_last(void) { return g_race_st; }   /* o último estado, mesmo com o jogo pausado */
int rt_race_state_raw(void) { return race_live() ? g_race_st : -1; }
/* vídeo que pode ser pulado na tela agora: 1 = apresentação da pista (corrida
   no estado 1 com um vídeo aberto), 2 = vídeo com narração e legenda (os do
   tutorial, no menu ou antes da corrida), 0 = nenhum */
int rt_bink_open(void);
int rt_bink_story(void);
int rt_skip_video(void) { return rt_bink_story() ? 2 : rt_race_state_raw() == 1 && rt_bink_open() ? 1 : 0; }
/* vídeo de tela inteira agora, para os botões de toque: 1 e 2 como acima, 3 =
   abertura e logotipos, que aceitam o A e o B, sem aviso */
int rt_bink_full(void);
int rt_video_now(void) { int v = rt_skip_video(); return v ? v : rt_bink_full() ? 3 : 0; }
/* aviso de pular vídeo desenhado pelo app: o texto do jogo vira um espaço (ver
   rt_prompt_refresh). O app pergunta a cada 200 ms. */
extern volatile int g_skip_gap;
int rt_skip_prompt(void) { rt_prompt_refresh(); return g_skip_gap ? rt_skip_video() : 0; }
/* 0x423060 (thiscall; 2 args; ret 8): pausa da corrida. this+0xc: 0 = correndo,
   1 = menu de pausa (tela 0x34), 3 e 4 = telas de fim. Serve para os botões de
   corrida não ficarem na frente do menu de pausa. */
void F_423060_gen(CPU *c);
void F_423060(CPU *c) {
    uint32_t self = c->ecx;
    F_423060_gen(c);
    if (self >= 0x10000 && RD32(self + 0xc) - 1 < 4) {
        if (g_pause_obj != self) diag("corrida", "pausa: estado %u", RD32(self + 0xc));
        g_pause_obj = self;
        if (RD32(self + 0xc) >= 3 && RD32(0x91bbb8) == 2) g_race_over = 1;   /* só no Freeride: nos outros o estado muda sozinho */
    }
}
int rt_race_paused(void) {
    uint32_t p = g_pause_obj;
    if (!p) return 0;
    if (!race_live()) { g_pause_obj = 0; return 0; }
    if (RD32(p + 0xc) - 1 < 4) return 1;
    g_pause_obj = 0;
    return 0;
}
int rt_race_state(void) {
    if (!race_live()) return 0;
    return g_race_st == 7 || g_race_st == 8 || g_race_over ? 0 : 1;
}

/* ---------- modo foto ----------
   O botão de câmera do app congela a corrida, apaga o HUD do jogo e deixa o dedo
   girar a câmera em volta do piloto; a pinça de dois dedos aproxima e afasta. Tudo acontece na thread do jogo:
   0x411970 (thiscall, corrida; 2 args) roda uma vez por quadro, com a corrida
   andando ou pausada; 0x422460 (thiscall, corrida+8) monta a vista do quadro a
   partir da câmera final, em [this+8]+0x100: posição (3 floats) e, em +0x10, as
   linhas direita, cima e frente (passo de 0x10). Pausado, o jogo não refaz nem
   essa câmera nem a vista; quem as mantém é este código.
   Congelar = a pausa do próprio jogo sem abrir o menu dela (0x423060 com o
   primeiro argumento 0); voltar = 0x4232a0. Online a corrida não para: só a
   câmera e o HUD mudam. 0x91f0d4 = "Hud/Hide Everything". */
#include <math.h>
#define PAUSE_PTR 0x8f70b0u
#define HUD_HIDE  0x91f0d4u
static volatile int g_ph_want, g_ph_on, g_ph_dx, g_ph_dy, g_ph_dz;   /* pedido do app; em uso; arrasto pendente em 1/10000 da altura da tela; pinça em 1/10000 de ln(razão) */
static volatile double g_ph_t;
static struct {
    uint32_t cam, race; int froze, moved;
    float t[3], rel[3], row[3][3];   /* piloto, câmera em relação a ele e linhas da câmera ao entrar */
    float az, el, el0, side;         /* giro acumulado, elevação atual e a do começo, sentido do giro */
    float dist, z;                   /* distância ao piloto ao entrar e quanto dela vale agora (1 = a do começo) */
} ph;
static float gf(uint32_t a) { uint32_t v = RD32(a); float f; memcpy(&f, &v, 4); return f; }
static void pf(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); WR32(a, v); }
static uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }

void rt_photo_set(int on) { if (on) g_ph_dx = g_ph_dy = g_ph_dz = 0; g_ph_want = on != 0; }
void rt_photo_drag(float dx, float dy) {
    __atomic_fetch_add(&g_ph_dx, (int)lrintf(dx * 10000), __ATOMIC_RELAXED);
    __atomic_fetch_add(&g_ph_dy, (int)lrintf(dy * 10000), __ATOMIC_RELAXED);
}
/* lnk = ln(abertura nova dos dedos / abertura antiga): positivo aproxima */
void rt_photo_zoom(float lnk) { __atomic_fetch_add(&g_ph_dz, (int)lrintf(lnk * 10000), __ATOMIC_RELAXED); }
/* 0 = fora; 1 = pedido, ainda sem quadro; 2 = na tela. Sem quadros de corrida por 1,5 s o modo acabou */
int rt_photo_state(void) {
    if (!g_ph_want && !g_ph_on) return 0;
    if (g_ph_on && mono() - g_ph_t > 1.5) return 0;
    return g_ph_on ? 2 : 1;
}
/* os comandos ficam presos enquanto o modo estiver na tela (corrida abandonada: soltos de novo) */
int rt_photo_on(void) { return g_ph_want || (g_ph_on && mono() - g_ph_t < 1.5); }

/* altura do terreno em (x, z): o mesmo caminho do reposicionamento na pista (0x411d20) */
int rt_ground(CPU *c, uint32_t game, float x, float z, float *y) {
    static uint32_t cell;
    uint32_t w = RD32(game + 0x68), ter = w >= 0x10000 ? RD32(w + 0x1c) : 0;
    if (ter < 0x10000) return 0;
    if (!cell && !(cell = rt_malloc(0x40))) return 0;
    for (int i = 0; i < 0x40; i += 4) WR32(cell + i, 0);
    uint32_t a[3] = { fbits(x), fbits(z), cell };
    c->ecx = ter;
    if (!rt_guest_call(c, 0x6051a0, 3, a)) return 0;
    c->ecx = cell;
    rt_guest_call(c, 0x604cd0, 2, a);
    *y = (float)c->st[c->top++];
    return 1;
}
static void ph_rider(uint32_t game, float t[3]) {
    uint32_t r = RD32(RD32(game + 0xd0) + 4 * RD32(RD32(game + 0xe4) + 0x50));
    for (int i = 0; i < 3; i++) t[i] = gf(r + 0xa6c + 4 * i);
}
static void ph_yaw(const float v[3], float a, float o[3]) {
    float s = sinf(a), k = cosf(a);
    o[0] = v[0] * k + v[2] * s; o[1] = v[1]; o[2] = v[2] * k - v[0] * s;
}
/* gira v em volta do eixo horizontal (kx, 0, kz) */
static void ph_tilt(const float v[3], float kx, float kz, float a, float o[3]) {
    float s = sinf(a), k = cosf(a), d = (kx * v[0] + kz * v[2]) * (1 - k);
    o[0] = v[0] * k - kz * v[1] * s + kx * d;
    o[1] = v[1] * k + (kz * v[0] - kx * v[2]) * s;
    o[2] = v[2] * k + kx * v[1] * s + kz * d;
}
/* câmera (posição e linhas) para o giro az e a elevação el; o conjunto gira inteiro,
   então o enquadramento do começo é mantido. O zoom anda na reta até o piloto, que
   por isso fica no mesmo ponto da tela */
static void ph_pose(float az, float el, float pos[3], float row[3][3]) {
    float r[3], q[3];
    ph_yaw(ph.rel, az, r);
    float h = hypotf(r[0], r[2]), kx = h > 1e-4f ? -r[2] / h : 1, kz = h > 1e-4f ? r[0] / h : 0;
    ph_tilt(r, kx, kz, el - ph.el0, q);
    for (int i = 0; i < 3; i++) pos[i] = ph.t[i] + q[i] * ph.z;
    if (row) for (int i = 0; i < 3; i++) { ph_yaw(ph.row[i], az, r); ph_tilt(r, kx, kz, el - ph.el0, row[i]); }
}
#define PH_CLEAR 0.4f    /* folga até o chão */
#define PH_TOP   1.48f   /* ~85 graus */
#define PH_NEAR  1.6f    /* zoom: mais perto e mais longe do piloto, em metros */
#define PH_FAR   16.0f
static int ph_clear(CPU *c, uint32_t game, float el) {
    float p[3], y;
    ph_pose(ph.az, el, p, NULL);
    return !rt_ground(c, game, p[0], p[2], &y) || p[1] >= y + PH_CLEAR;
}
static void ph_turn(CPU *c, uint32_t game) {
    int dx = __atomic_exchange_n(&g_ph_dx, 0, __ATOMIC_RELAXED), dy = __atomic_exchange_n(&g_ph_dy, 0, __ATOMIC_RELAXED);
    int dz = __atomic_exchange_n(&g_ph_dz, 0, __ATOMIC_RELAXED);
    if (!dx && !dy && !dz) return;
    if (dz && ph.dist > 0.01f) {   /* quem já entrou mais perto ou mais longe que os limites não leva um pulo */
        float a = fminf(1, PH_NEAR / ph.dist), b = fmaxf(1, PH_FAR / ph.dist);
        ph.z = fmaxf(a, fminf(b, ph.z * expf(-dz * 1e-4f)));
    }
    ph.moved = 1;
    ph.az = remainderf(ph.az + ph.side * dx * 1e-4f * 3.0f, 6.2831853f);   /* a altura da tela = ~170 graus */
    float lo = ph.el, el = fmaxf(-1.2f, fminf(PH_TOP, ph.el + dy * 1e-4f * 2.2f));
    if (ph_clear(c, game, el)) { ph.el = el; return; }
    /* embaixo do chão: sobe até a primeira elevação livre */
    lo = el;
    float hi = el;
    do { lo = hi; hi += 0.035f; } while (hi < PH_TOP && !ph_clear(c, game, hi));
    if (hi > PH_TOP) hi = PH_TOP;
    for (int i = 0; i < 6; i++) { float m = (lo + hi) / 2; if (ph_clear(c, game, m)) hi = m; else lo = m; }
    ph.el = hi;
}
static void ph_begin(CPU *c, uint32_t race) {
    uint32_t game = RD32(race + 4), cam = RD32(game + 0x9c), P = RD32(PAUSE_PTR), net = RD32(0x8f315c);
    if (cam < 0x10000 || P < 0x10000 || RD32(P + 0xc) != 0) { g_ph_want = 0; diag("foto", "pedido recusado: a corrida já está parada"); return; }
    memset(&ph, 0, sizeof ph);
    ph.race = race; ph.cam = cam + 0x100;
    ph_rider(game, ph.t);
    for (int i = 0; i < 3; i++) {
        ph.rel[i] = gf(ph.cam + 4 * i) - ph.t[i];
        for (int j = 0; j < 3; j++) ph.row[i][j] = gf(ph.cam + 0x10 + 0x10 * i + 4 * j);
    }
    ph.el = ph.el0 = atan2f(ph.rel[1], hypotf(ph.rel[0], ph.rel[2]));
    ph.dist = sqrtf(ph.rel[0] * ph.rel[0] + ph.rel[1] * ph.rel[1] + ph.rel[2] * ph.rel[2]); ph.z = 1;
    /* arrastar para a direita leva a câmera para a esquerda dela, como nos jogos de celular */
    ph.side = ph.rel[2] * ph.row[0][0] - ph.rel[0] * ph.row[0][2] > 0 ? -1.0f : 1.0f;
    int online = net >= 0x10000 && (RD32(net + 8) == 2 || RD32(net + 8) == 3);
    if (!online) {
        uint32_t a[2] = { 0, 0 };
        c->ecx = P;
        rt_guest_call(c, 0x423060, 2, a);
        ph.froze = RD32(P + 0xc) == 1;
        if (!ph.froze) { g_ph_want = 0; diag("foto", "pedido recusado: o jogo não pausou"); return; }
    }
    WR8(HUD_HIDE, 1);
    g_ph_on = 1;
    diag("foto", "modo foto ligado (%s); câmera a %.1f do piloto, elevação %.0f graus", online ? "online, a corrida continua" : "corrida congelada",
         ph.dist, ph.el0 * 57.29578f);
}
static void ph_end(CPU *c) {
    uint32_t P = RD32(PAUSE_PTR);
    WR8(HUD_HIDE, 0);
    g_ph_on = 0;
    if (ph.froze && P >= 0x10000 && RD32(P + 0xc) == 1) { c->ecx = P; rt_guest_call(c, 0x4232a0, 0, NULL); }
    diag("foto", "modo foto desligado; giro %.0f graus, elevação %.0f graus, câmera a %.1f do piloto", ph.az * 57.29578f, ph.el * 57.29578f, ph.dist * ph.z);
}
void F_411970_gen(CPU *c);
uint32_t rt_race_obj;   /* a corrida em andamento, a cada quadro; +4 = o objeto com a pista e os pilotos */
void F_411970(CPU *c) {
    uint32_t race = rt_race_obj = c->ecx;
    rt_speed_tick(race);
    if (g_ph_want || g_ph_on) {
        if (g_ph_on && race != ph.race) { WR8(HUD_HIDE, 0); g_ph_on = g_ph_want = 0; }   /* outra corrida */
        else if (g_ph_on && !g_ph_want) ph_end(c);
        else if (!g_ph_on) ph_begin(c, race);
        if (g_ph_on) {
            g_ph_t = mono();
            ph_turn(c, RD32(race + 4));
            if (ph.froze) { c->ecx = race + 8; rt_guest_call(c, 0x422460, 0, NULL); }
        }
        c->ecx = race;
    }
    const uint32_t fx = RD32(c->esp + 8);
    F_411970_gen(c);
    { int rt_fall_color(void); if (fx >= 0x10000 && rt_fall_color()) WR32(fx + 0x20, 0); }   /* Sem Limites: a queda continua colorida */
}
void F_422460_gen(CPU *c);
void F_422460(CPU *c) {
    if (g_ph_on && RD32(c->ecx + 8) + 0x100 == ph.cam) {
        float p[3], r[3][3];
        if (!ph.froze) ph_rider(RD32(ph.race + 4), ph.t);
        ph_pose(ph.az, ph.el, p, r);
        if (ph.moved || !ph.froze) for (int i = 0; i < 3; i++) {
            pf(ph.cam + 4 * i, p[i]);
            for (int j = 0; j < 3; j++) pf(ph.cam + 0x10 + 0x10 * i + 4 * j, r[i][j]);
        }
    } else if (rt_race_obj && RD32(c->ecx + 8) == RD32(RD32(rt_race_obj + 4) + 0x9c)) {   /* queda no Sem Limites (andar.h) */
        void rt_walk_cam(CPU *c, uint32_t m);
        CPU keep = *c;
        rt_walk_cam(c, RD32(c->ecx + 8) + 0x100);
        *c = keep;
    }
    F_422460_gen(c);
}
/* 0x41faf0 (thiscall, sem args): textos do tutorial por cima da corrida, uma vez
   por quadro. this+0x14 = mensagem que espera o jogador, com a corrida parada
   ("Hora do teste final!"); this+0x10 = o rodapé já mostra "Continuar" (só depois
   da fala do narrador, em 0x420620); this+0x20 = menu de pausa por cima. */
static volatile int g_tut_wait;   /* 0 = nada; 1 = mensagem, sem rodapé ainda; 2 = com o rodapé */
static volatile double g_tut_t;
void F_41faf0_gen(CPU *c);
void F_41faf0(CPU *c) {
    uint32_t s = c->ecx;
    int w = !RD32(s + 0x14) || RD8(s + 0x20) ? 0 : RD8(s + 0x10) ? 2 : 1;
    g_tut_t = mono();
    if (w != g_tut_wait) { g_tut_wait = w; diag("toque", "mensagem do treino: %s", w == 2 ? "esperando o Continuar" : w ? "narrador falando" : "fechada"); }
    if (g_ph_on) { c->esp += 4; return; }
    F_41faf0_gen(c);
}

/* Falas do narrador (voz.c). fmodex, stdcall:
   0x304049d System::createSound(sistema, nome, modo, exinfo, Sound **saída): guarda quais
   sons são o arquivo de falas; exinfo+0x1c = fala com que o arquivo já abre.
   0x303f3a5 Sound::getSubSound(som, n, saída) e 0x303f371 Sound::setSubSound(som, n, sub):
   o número pedido passa por voz_map. Tudo sob a trava do FMOD. */
static uint32_t voz_snd[16];
static int voz_known(uint32_t s) { if (s) for (int i = 0; i < 16; i++) if (voz_snd[i] == s) return 1; return 0; }
void F_304049d_gen(CPU *c);
void F_304049d(CPU *c) {
    uint32_t name = RD32(c->esp + 8), mode = RD32(c->esp + 12), ex = RD32(c->esp + 16), outp = RD32(c->esp + 20);
    /* 0x10001800: memória, ponteiro de memória ou bruto (nome não é um caminho) */
    int sp = name >= 0x10000u && !(mode & 0x10001800u) && voz_is_speech((const char *)M + name);
    uint32_t want = 0; int patched = 0;
    if (sp && ex >= 0x10000u && RD32(ex) >= 0x20) {
        want = RD32(ex + 0x1c);
        uint32_t to = (uint32_t)voz_map((int32_t)want);
        if (to != want) { WR32(ex + 0x1c, to); patched = 1; }
    }
    F_304049d_gen(c);
    if (patched) WR32(ex + 0x1c, want);
    uint32_t s = c->eax == 0 && outp ? RD32(outp) : 0;
    if (!s) return;
    for (int i = 0; i < 16; i++) if (voz_snd[i] == s) voz_snd[i] = 0;   /* endereço reaproveitado */
    static int at;
    if (sp) { voz_snd[at] = s; at = (at + 1) % 16; }
}
static void voz_sub(CPU *c, void (*gen)(CPU *)) {
    if (voz_known(RD32(c->esp + 4))) WR32(c->esp + 8, (uint32_t)voz_map((int32_t)RD32(c->esp + 8)));
    gen(c);
}
void F_303f3a5_gen(CPU *c);
void F_303f3a5(CPU *c) { voz_sub(c, F_303f3a5_gen); }
void F_303f371_gen(CPU *c);
void F_303f371(CPU *c) { voz_sub(c, F_303f371_gen); }

/* binkw32 (0x18000000, carregada em 0x03300000): narrador em português nos vídeos.
   0x330ee20(BINK, posição da faixa, ...; eax = pacote): prepara o som de uma faixa
   para um quadro. O pacote começa com o total de bytes do som pronto.
   0x3313790(saída, bytes, entrada, fim; esi = faixa do descompressor): prepara um
   bloco. O bloco pronto fica em [esi+0x1c], com [esi+8]-[esi+0xc] bytes, e o fim
   dele, que se mistura com o bloco seguinte, já foi guardado à parte: trocar as
   amostras aqui não atrapalha o Bink. Só a faixa de número 7 (narrador) é trocada. */
static __thread struct { uint32_t bink, left, rate; } bk_cur;
void F_330ee20_gen(CPU *c); void F_3313790_gen(CPU *c);
void F_330ee20(CPU *c) {
    uint32_t b = RD32(c->esp + 4), i = RD32(c->esp + 8);
    bk_cur.bink = 0;
    if (voz_video_has(b) && i < RD32(b + 0x114)) {
        uint32_t t = RD32(RD32(b + 0x11c) + 4 * i), ty = RD32(RD32(b + 0x2a8) + 4 * t);
        if (RD32(RD32(b + 0x2ac) + 4 * t) == 7 && !(ty & 0x20000000u)) { bk_cur.bink = b; bk_cur.left = RD32(c->eax); bk_cur.rate = ty & 0xffff; }
    }
    F_330ee20_gen(c);
    bk_cur.bink = 0;
}
void F_3313790(CPU *c) {
    const uint32_t h = c->esi, b = bk_cur.bink;
    F_3313790_gen(c);
    if (!b) return;
    uint32_t n = RD32(h + 8) - RD32(h + 0xc);
    if (n > bk_cur.left) n = bk_cur.left;
    bk_cur.left -= n;
    voz_video_pcm(b, RD32(b + 0xc), bk_cur.rate, (int16_t *)(M + RD32(h + 0x1c)), n / 2);
}

/* fmod_event 0x10010d00 (carregada em 0x03200000): converte o handle público de
   um Event no objeto interno EventI (cdecl: handle, EventI **saída; devolve
   FMOD_RESULT). Na 0.35, criando dois ATVs bem rápido e confirmando o nome, o
   jogo chamou Event::start com um handle que a tabela do FMOD ainda aceitava,
   mas cuja memória já era de outra coisa (o primeiro campo não era a vtable do
   EventI, 0x03225b0c); a chamada virtual caiu no endereço 0 e o jogo fechou.
   Aqui, se o objeto não tem a vtable do EventI, devolvemos
   FMOD_ERR_INVALID_HANDLE (0x24), como o FMOD faz para um handle vencido; o jogo
   já trata esse erro (só deixa de tocar aquele som). */
void F_3210d00_gen(CPU *c);
void F_3210d00(CPU *c) {
    uint32_t h = RD32(c->esp + 4), outp = RD32(c->esp + 8);
    F_3210d00_gen(c);
    if (c->eax != 0 || !outp || getenv("ATV_NO_EVCHECK")) return;
    uint32_t obj = RD32(outp);
    uint32_t vt = obj >= 0x10000 ? RD32(obj) : 0;
    if (vt == 0x03225b0cu) return;
    static unsigned n;
    if (n < 5 || (n & (n - 1)) == 0)
        diag("som", "evento de som já apagado (handle 0x%08x, objeto 0x%08x, vtable 0x%08x); chamada recusada, vez %u", h, obj, vt, n + 1);
    n++;
    WR32(outp, 0);
    c->eax = 0x24;
}

/* Diagnóstico do som (0.39): música que não tocou no loading do trial.
   EventGroupI::getEvent (0x3209e60) e EventSystemI::getEvent (0x3219c30),
   stdcall (this, nome, modo, Event **saída): registra cada nome na primeira
   vez e toda falha. Event::start (0x3210e40, stdcall (handle)): registra
   falhas. Não muda nada no comportamento. */
static void ev_name(uint32_t a, char *out, size_t n) {
    size_t i = 0;
    if (a >= 0x10000) for (; i + 1 < n; i++) { char ch = (char)RD8(a + i); if (!ch) break; out[i] = (ch >= 32 && ch < 127) ? ch : '?'; }
    out[i] = 0;
}
/* Sons que não tocaram: conta por nome e resume, só com o que é novo, a cada
   mudança de estado da corrida e ao sair (som_resumo). O jogo procura primeiro no
   grupo, só com o nome, e depois no sistema, com o caminho inteiro: a falha do
   grupo só vale se o sistema não foi consultado para o mesmo nome. */
#define EV_N 4096
typedef struct { uint32_t h, base; char nm[72]; uint8_t path; uint32_t res; unsigned ok, info, play, start, seen; } EvS;
static EvS ev_t[EV_N];
static struct { uint32_t h; int k; } ev_h[1024];   /* handle -> nome, para as falhas de Event::start */
static unsigned ev_full;
static pthread_mutex_t ev_mx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t ev_hash(const char *s) { uint32_t h = 2166136261u; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h ? h : 1; }
static int ev_find(const char *nm) {
    uint32_t h = ev_hash(nm);
    for (uint32_t i = 0; i < EV_N; i++) {
        EvS *e = &ev_t[(h + i) & (EV_N - 1)];
        if (e->h == h) return (int)(e - ev_t);
        if (!e->h) {
            if (ev_full >= EV_N * 3 / 4) return -1;
            ev_full++;
            const char *b = strrchr(nm, '/');
            snprintf(e->nm, sizeof e->nm, "%s", nm);
            e->path = b != NULL; e->base = ev_hash(b ? b + 1 : nm); e->h = h;
            return (int)(e - ev_t);
        }
    }
    return -1;
}
static const char *ev_why(uint32_t r) {
    switch (r) {
        case 36: return "o som já tinha acabado";
        case 37: return "pedido inválido do jogo";
        case 87: return "não existe nos arquivos de som do jogo";
    }
    return "recusado pelo FMOD";
}
static void som_resumo(void) {
    int n = 0;
    pthread_mutex_lock(&ev_mx);
    for (int i = 0; i < EV_N; i++) {
        EvS *e = &ev_t[i];
        unsigned f = e->info + e->play + e->start;
        if (!e->h || !f || e->seen) continue;
        if (!e->start) {
            if (e->ok) continue;
            int dup = 0;
            for (int j = 0; !e->path && !dup && j < EV_N; j++) dup = ev_t[j].h && ev_t[j].path && ev_t[j].base == e->base;
            if (dup) { e->seen = 1; continue; }
        }
        e->seen = 1;
        if (!n++) diag("som", "sons que não tocaram (só os novos desde o último resumo):");
        diag("som", "  \"%s\": %s (FMOD_RESULT %u) | %u ao consultar, %u ao pedir, %u ao tocar", e->nm, ev_why(e->res), e->res, e->info, e->play, e->start);
    }
    if (n) diag("som", "total do resumo: %d som(ns)%s", n, ev_full >= EV_N * 3 / 4 ? "; tabela cheia, pode faltar nome" : "");
    pthread_mutex_unlock(&ev_mx);
}
static void ev_get_log(const char *who, uint32_t name, uint32_t mode, uint32_t res, uint32_t outp) {
    if (getenv("ATV_NO_SOMLOG")) return;
    char nm[96]; ev_name(name, nm, sizeof nm);
    char k[128]; snprintf(k, sizeof k, "ev:%s:%s", who, nm);
    static unsigned fails;
    pthread_mutex_lock(&ev_mx);
    int t = ev_find(nm);
    if (t >= 0) {
        EvS *e = &ev_t[t];
        if (res) { e->res = res; if (mode & 4) e->info++; else e->play++; }   /* 4 = FMOD_EVENT_INFOONLY */
        else {
            e->ok++;
            uint32_t h = outp >= 0x10000 && !(mode & 4) ? RD32(outp) : 0;
            if (h) { uint32_t q = (h * 2654435761u) >> 22; ev_h[q].h = h; ev_h[q].k = t; }
        }
    }
    pthread_mutex_unlock(&ev_mx);
    if (res != 0) {
        if (fails < 10)
            diag("som", "%s getEvent(\"%s\", modo 0x%x) falhou: FMOD_RESULT %u (vez %u)", who, nm, mode, res, fails + 1);
        fails++;
    } else if (diag_once(k)) {
        diag("som", "%s getEvent(\"%s\", modo 0x%x) ok -> 0x%08x", who, nm, mode, outp ? RD32(outp) : 0);
    }
}
void F_3209e60_gen(CPU *c);
void F_3209e60(CPU *c) {
    uint32_t name = RD32(c->esp + 8), mode = RD32(c->esp + 12), outp = RD32(c->esp + 16);
    F_3209e60_gen(c);
    ev_get_log("grupo", name, mode, c->eax, outp);
}
void F_3219c30_gen(CPU *c);
void F_3219c30(CPU *c) {
    uint32_t name = RD32(c->esp + 8), mode = RD32(c->esp + 12), outp = RD32(c->esp + 16);
    F_3219c30_gen(c);
    ev_get_log("sistema", name, mode, c->eax, outp);
}
/* As batidas do quadriciclo do jogador ("collisions/…/BIKE_*" e "TYRE_*"; os outros são AIBIKE).
   Quando ele é posto em pé atrás da câmera, depois de uma queda, as que ainda soam param
   (rt_bike_hush), e nenhuma começa até o piloto montar (rt_bike_mute, andar.h). */
int rt_bike_mute(void) __attribute__((weak));
static uint32_t ev_on[128]; static unsigned ev_on_n;   /* os últimos eventos que começaram */
static int ev_nm(uint32_t h, char *nm) {   /* com ev_mx; 1 = batida do quadriciclo */
    const uint32_t q = (h * 2654435761u) >> 22;
    if (!h || ev_h[q].h != h) return -1;
    memcpy(nm, ev_t[ev_h[q].k].nm, 72);
    const char *b = strrchr(nm, '/'); b = b ? b + 1 : nm;
    return !strncmp(b, "BIKE_", 5) || !strncmp(b, "TYRE_", 5);
}
static uint32_t ev_call(CPU *c, uint32_t imp, uint32_t h, uint32_t x) {
    const uint32_t f = RD32(imp), a[2] = { h, x }; CPU keep = *c;
    const uint32_t r = f ? rt_guest_call(c, f, 2, a) : 1;
    *c = keep;
    return r;
}
void rt_bike_hush(CPU *c) {
    static uint32_t st; char l[600]; int at = 0, n = 0;
    if (!st && !(st = rt_malloc(16))) return;
    for (int i = 0; i < 128; i++) {
        char nm[72]; pthread_mutex_lock(&ev_mx); const uint32_t h = ev_on[i]; const int k = ev_nm(h, nm); pthread_mutex_unlock(&ev_mx);
        if (k < 0) continue;
        int dup = 0; for (int j = 0; j < i && !dup; j++) dup = ev_on[j] == h;
        WR32(st, 0);
        if (dup || ev_call(c, 0x7e6544, h, st) || !(RD32(st) & 0x18)) continue;   /* getState: 8 = tocando, 0x10 = com canais ativos */
        if (k) { ev_call(c, 0x7e6530, h, 1); n++; }                          /* stop(já) */
        if (at < (int)sizeof l - 80) at += snprintf(l + at, sizeof l - (size_t)at, "%s%s%s", at ? ", " : "", k ? "*" : "", nm);
    }
    diag("som", "quadriciclo em pé: %d som(ns) de batida parado(s) (*); tocando: %s", n, at ? l : "nada");
}
void F_3210e40_gen(CPU *c);
void F_3210e40(CPU *c) {
    uint32_t h = RD32(c->esp + 4), ra = RD32(c->esp);
    { char b[72]; pthread_mutex_lock(&ev_mx); const int k = ev_nm(h, b); if (h) ev_on[ev_on_n++ & 127] = h; pthread_mutex_unlock(&ev_mx);
      if (k == 1 && rt_bike_mute && rt_bike_mute()) { c->eax = 0; c->esp += 8; return; } }
    F_3210e40_gen(c);
    if (c->eax != 0 && !getenv("ATV_NO_SOMLOG")) {
        static unsigned n;
        char nm[72] = "?";
        uint32_t q = (h * 2654435761u) >> 22;
        pthread_mutex_lock(&ev_mx);
        if (ev_h[q].h == h && h) { EvS *e = &ev_t[ev_h[q].k]; e->res = c->eax; e->start++; memcpy(nm, e->nm, sizeof nm); }
        pthread_mutex_unlock(&ev_mx);
        if (n < 40 || (n & (n - 1)) == 0)
            diag("som", "Event::start(\"%s\", handle 0x%08x) falhou: FMOD_RESULT %u, chamado de 0x%08x (vez %u)", nm, h, c->eax, ra, n + 1);
        n++;
    }
}

/* fmod_event 0x32144d0 (thiscall, ret 4): para um EventI marcando a flag
   0x2000000 em +0x138 e chamando vtable[2]. A 0.39 XL fechou aqui ao sair do
   trial: o objeto já tinha passado pelo destrutor (vtable trocada para a da
   classe base, 0x03225b00, cuja entrada 2 não é código). Objeto com essa
   vtable (ou vtable fora do fmod_event) volta como "já parado" (eax 0), igual ao caminho da flag. */
void F_32144d0_gen(CPU *c);
void F_32144d0(CPU *c) {
    uint32_t obj = c->ecx;
    uint32_t vt = obj >= 0x10000 ? RD32(obj) : 0;
    /* só a vtable do evento vivo serve: apagado fica com a da classe base
       (0x03225b00) ou com restos (0x03220000 no crash de 22/12) */
    if (vt != 0x03225b0cu && !getenv("ATV_NO_EVCHECK")) {
        static unsigned n;
        if (n < 5 || (n & (n - 1)) == 0)
            diag("som", "parar evento já apagado (objeto 0x%08x, vtable 0x%08x, chamado de 0x%08x); ignorado, vez %u", obj, vt, RD32(c->esp), n + 1);
        n++;
        c->eax = 0;
        c->esp += 8;   /* ret 4 */
        return;
    }
    F_32144d0_gen(c);
}

/* Listas circulares do FMOD (nó: próximo, anterior) que terminam quando voltam
   ao começo. Se um evento é apagado e zerado ainda dentro da lista, o "próximo"
   vira 0 e o FMOD gira para sempre (tela congelada, 22/12). Fecha a lista no
   ponto quebrado antes de o FMOD percorrer: só os itens depois dele somem. */
static void fmod_list_close(uint32_t head, const char *what) {
    uint32_t n = head;
    for (int i = 0; i < 65536; i++) {
        uint32_t nx = RD32(n);
        if (nx == head) return;
        if (nx < 0x10000u || nx >= 0xF0000000u || (nx & 3)) {
            static _Atomic unsigned k; unsigned v = ++k;
            if (v <= 5 || (v & (v - 1)) == 0) {
                char w[200]; w[0] = 0; rt_free_who(n, w, sizeof w);
                diag("som", "lista de %s quebrada (começo 0x%08x, item %d em 0x%08x aponta para 0x%08x); fechada ali, vez %u%s", what, head, i, n, nx, v, w);
            }
            WR32(n, head);
            return;
        }
        n = nx;
    }
}
/* cria a instância de um evento: [esp+4] = evento modelo, lista em +0x14c */
void F_3206b40_gen(CPU *c);
void F_3206b40(CPU *c) {
    uint32_t ev = RD32(c->esp + 4);
    if (ev >= 0x10000u && RD32(c->esp + 8)) fmod_list_close(ev + 0x14c, "camadas do evento");
    F_3206b40_gen(c);
}
/* procura um evento pelo nome: grupo em ecx, subgrupos em [+0x24]+4 (nó =
   grupo+4) e eventos em +0x30 */
static void fmod_group_close(uint32_t g, int depth) {
    if (g < 0x10000u || depth > 8) return;
    fmod_list_close(g + 0x30, "eventos do grupo");
    uint32_t sub = RD32(g + 0x24);
    if (sub < 0x10000u) return;
    fmod_list_close(sub + 4, "subgrupos");
    int k = 0;
    for (uint32_t n = RD32(sub + 4); n != sub + 4 && k < 4096; n = RD32(n), k++) fmod_group_close(n - 4, depth + 1);
}
void F_3205eb0_gen(CPU *c);
void F_3205eb0(CPU *c) {
    fmod_group_close(c->ecx, 0);
    F_3205eb0_gen(c);
}

/* ---------- animações do controle no treino (tutorial) ----------
   O jogo de PC tem a lógica do treino inteira: em cada etapa pede uma
   animação (tabela 0x8aff80: "Basic_go_Play", "Preload_loopstart_Play",
   "Trick_go_Play", "Boost_go_Play"...) na camada
   UI/Tutorial_Overlays_Seperate_Anim/Training_Elements_PC.gfx, que o runtime
   já troca pela versão XBOX/PS conforme o estilo. Aqui só registramos no
   diag.log quando a camada é criada e cada animação pedida, para ver no
   celular onde a cadeia para.
   0x41f350: construtor da camada (thiscall; [this] = filme Scaleform).
   0x420790: pede animação (thiscall; áudio, animação A, animação B, flag).
   0x41ff60: mostra a animação da vez (thiscall; índice, flag, tempo). */
static const char *train_anim_name(uint32_t i) {
    static const char *t[] = { "?", "Basic_go_Play", "Preload_loopstart_Play", "Preload_loopdownstart_Play",
        "Preload_quickdown_Stop", "Preload_quickup_Stop", "Preload_loopstart_Play", "Trick_go_Play", "Boost_go_Play" };
    return i < sizeof t / sizeof t[0] ? t[i] : "?";
}
void F_41f350_gen(CPU *c);
void F_41f350(CPU *c) {
    uint32_t self = c->ecx;
    F_41f350_gen(c);
    diag("treino", "camada das animações do controle criada (objeto 0x%08x, filme 0x%08x, estilo %d)",
         self, self ? RD32(self) : 0, rt_pad_style());
}
void F_420790_gen(CPU *c);
void F_41ff60(CPU *c);
void F_420790(CPU *c) {
    uint32_t au = RD32(c->esp + 4), a = RD32(c->esp + 8), b = RD32(c->esp + 12), fl = RD8(c->esp + 16);
    diag("treino", "animação pedida: áudio %u, animação %u (%s), depois %u (%s), flag %u",
         au, a, train_anim_name(a), b, train_anim_name(b), fl);
    uint32_t self = c->ecx;
    F_420790_gen(c);
    /* A versão de PC só mostra a animação quando o sistema de fala avisa
       (retorno 0x469230 -> 0x420710), e esse aviso nunca chegou nos testes da
       0.44: as animações eram pedidas e nunca mostradas. Aqui mostramos a
       animação A na hora, como 0x420710 faria no primeiro aviso, e zeramos o
       pedido pendente (0x8f7314) para ela não ser mostrada duas vezes. */
    uint32_t obj = RD32(0x8f7304u);
    if (!obj) obj = self;
    uint32_t layer = obj ? RD32(obj) : 0;
    if (a && layer && rt_pad_style() && !getenv("ATV_NO_TRAINANIM")) {
        uint32_t eax = c->eax, ebx = c->ebx, esi = c->esi, edi = c->edi, ebp = c->ebp, edx = c->edx;
        WR32(0x8f7314u, 0);
        PUSH(c, 0u);           /* tempo 0.0f */
        PUSH(c, fl);
        PUSH(c, a);
        c->ecx = layer;
        PUSH(c, 0x420750u);    /* retorno falso (ret 0xc tira os 3 argumentos) */
        F_41ff60(c);
        c->eax = eax; c->ebx = ebx; c->esi = esi; c->edi = edi; c->ebp = ebp; c->edx = edx;
    }
}
/* A arte do controle é de uma tela 4:3 (1280x960) e o Scaleform a estica para
   a tela toda: numa tela larga ela sai achatada. O jogo escreve uma escala e um
   deslocamento no filme (+0x130/+0x134 e +0x138/+0x13c, em unidades de recorte:
   1 = meia tela, para cima positivo) e os copia para o desenhista (+0x198 a
   +0x1a4) antes de cada desenho, mas a versão de PC do desenhista nunca os usa;
   só a dos consoles usava. Por isso o controle ficava no meio, na frente do
   piloto. Aqui a escala horizontal compensa a proporção da tela, o desenho vai
   para a esquerda, acima do analógico, e F_5f9930 aplica os valores. */
#define TRAIN_SY 0.95f
#define TRAIN_OFF_X (-0.528f)
#define TRAIN_OFF_Y 0.341f
static float g_train_sx;
float rt_screen_aspect(void) __attribute__((weak));
/* 0x5f9930 (thiscall; desenhista; ret 0x18): BeginDisplay do Scaleform. Deixa em
   +0x1ac a matriz {a b tx; c d ty} do palco para a tela. Só o filme do treino
   (reconhecido pelos valores gravados em F_41ff60) recebe a escala. */
void F_5f9930_gen(CPU *c);
void F_5f9930(CPU *c) {
    uint32_t r = c->ecx;
    F_5f9930_gen(c);
    if (!g_train_sx || ldf(r + 0x198) != g_train_sx || ldf(r + 0x1a0) != TRAIN_OFF_X) return;
    float sx = ldf(r + 0x198), sy = ldf(r + 0x19c), ox = ldf(r + 0x1a0), oy = ldf(r + 0x1a4);
    for (int i = 0; i < 3; i++) {
        stf(r + 0x1ac + 4u * i, ldf(r + 0x1ac + 4u * i) * sx);
        stf(r + 0x1b8 + 4u * i, ldf(r + 0x1b8 + 4u * i) * sy);
    }
    stf(r + 0x1b4, ldf(r + 0x1b4) + ox);
    stf(r + 0x1c0, ldf(r + 0x1c0) + oy);
    if (diag_once("treino_escala"))
        diag("treino", "controle desenhado na proporção certa: escala %.2f x %.2f, posição %.2f, %.2f", sx, sy, ox, oy);
}
void F_41ff60_gen(CPU *c);
void F_41ff60(CPU *c) {
    uint32_t self = c->ecx, i = RD32(c->esp + 4), fl = RD8(c->esp + 8);
    uint32_t mv = self ? RD32(self) : 0;
    F_41ff60_gen(c);
    if (mv && !getenv("ATV_TRAIN_ORIG")) {
        float asp = rt_screen_aspect ? rt_screen_aspect() : 0;
        if (asp > 1.4f) {
            g_train_sx = TRAIN_SY * (4.0f / 3.0f) / asp;
            stf(mv + 0x130, g_train_sx); stf(mv + 0x134, TRAIN_SY);
            stf(mv + 0x138, TRAIN_OFF_X); stf(mv + 0x13c, TRAIN_OFF_Y);
        }
    }
    static unsigned n;
    if (n++ < 200)
        diag("treino", "animação mostrada: %u (%s), flag %u, filme 0x%08x", i, train_anim_name(i), fl, mv);
}

/* Vagas da garagem com a opção ligada. O jogo guarda a tranca no próprio estado
   da vaga (garagem = [0x8f3140]+0x140; vaga i em +0x10+0x250*i: 0 vazia,
   1 em montagem, 2 montada, 3 trancada), e a chave Unlock_Everything não olha
   para ela. Aqui as trancadas viram vazias e g_vagas lembra quais foram. Ao
   desligar, as que continuam vazias voltam a trancar; um quadriciclo montado
   numa delas fica. No save, as vazias emprestadas são gravadas como trancadas. */
#define VAGAS 11u
static uint32_t g_vagas;       /* bit i = vaga aberta só pela opção */
static volatile int g_vagas_io;  /* save sendo lido ou gravado: o quadro não mexe */
static uint32_t vaga_garagem(void) {
    uint32_t p = RD32(0x8f3140);
    return p && RD32(p + 0x140) == 0x7f5efc ? p + 0x140 : 0;
}
static uint32_t vaga_estado(uint32_t gar, uint32_t i) { return gar + 0x10 + 0x250 * i; }
static void vagas_fecha(uint32_t gar) {
    for (uint32_t i = 0; i < VAGAS; i++)
        if ((g_vagas >> i & 1) && RD32(vaga_estado(gar, i)) == 0) WR32(vaga_estado(gar, i), 3);
    g_vagas = 0;
}
static void vagas_tick(int on) {
    uint32_t gar;
    if (g_vagas_io || (!on && !g_vagas) || !(gar = vaga_garagem())) return;
    if (!on) { vagas_fecha(gar); return; }
    for (uint32_t i = 0; i < VAGAS; i++)
        if (RD32(vaga_estado(gar, i)) == 3) { WR32(vaga_estado(gar, i), 0); g_vagas |= 1u << i; }
}
/* 0x427e10 (thiscall garagem; arquivo; ret 4): lê e grava a garagem no save */
void F_427e10_gen(CPU *c);
void F_427e10(CPU *c) {
    uint32_t gar = vaga_garagem();
    int nossa = gar && c->ecx == gar;
    if (nossa) { g_vagas_io = 1; vagas_fecha(gar); }
    F_427e10_gen(c);
    if (nossa) g_vagas_io = 0;   /* o próximo quadro abre de novo */
}
/* 0x42c060 (thiscall liberáveis = [0x8f3140]+0x22d0; tours completos, valer; ret 8):
   entrega a próxima vaga da carreira. +0x33c = vagas já entregues (tours + 2). O
   jogo desiste quando a vaga da vez não está trancada, e as seguintes nunca mais
   sairiam: a vaga aberta pela opção tem de contar como entregue. */
void F_42c060_gen(CPU *c);
void F_42c060(CPU *c) {
    uint32_t u = c->ecx, tours = RD32(c->esp + 4), gar = vaga_garagem(), k = RD32(u + 0x33c);
    if (gar && u == gar - 0x140 + 0x22d0 && k < VAGAS && k < RD32(0x8b0a24) && tours + 2 > k && RD32(vaga_estado(gar, k)) != 3) {
        if (RD8(c->esp + 8)) { WR32(u + 0x33c, k + 1); g_vagas &= ~(1u << k); }
        c->eax = 1;
        c->esp += 12;
        return;
    }
    F_42c060_gen(c);
}

/* "Liberar todas as pistas" (menu lateral, ATV_UNLOCK_ALL=1): liga as chaves
   de teste do próprio jogo "Profile/Unlockables/Unlock_Everything" (byte em
   0x8f7bd8) e "Unlock All Signature Tricks" (0x8f7bd0). O jogo só as consulta
   na hora de perguntar "está trancado?" (0x42b9b0, 0x42ba10, 0x42c1f0...): o
   que está trancado no save continua trancado no save, então desligar a
   opção volta tudo ao normal. Reposto a cada quadro porque o menu interno de
   testes do jogo (0x499030) também pode mexer nelas. */
static volatile int g_unlock = -1;
void rt_set_unlock(int on) {
    int old = g_unlock;
    g_unlock = on;
    if (on && old != 1) diag("estado", "pistas, manobras e vagas da garagem liberadas (opção do menu; o save não é alterado)");
    if (!on && old == 1) {
        WR8(0x8f7bd8, 0); WR8(0x8f7bd0, 0);
        diag("estado", "pistas, manobras e vagas da garagem de volta ao que está no save");
    }
}
void rt_unlock_tick(void) {
    if (g_unlock < 0) { const char *e = getenv("ATV_UNLOCK_ALL"); rt_set_unlock(e && *e == '1'); }
    vagas_tick(g_unlock);
    if (!g_unlock) return;
    if (!RD8(0x8f7bd8)) WR8(0x8f7bd8, 1);
    if (!RD8(0x8f7bd0)) WR8(0x8f7bd0, 1);
}

/* ---------- reserva de memória do jogo (pool) ----------
   0x629740 (thiscall pool; bloco, tamanho; ret 8) devolve um bloco à lista de
   livres e pinta o conteúdo com 0xFEEDFEED (chave 0x97fc6a). Na 0.46 parte da
   imagem da fmodex.dll apareceu pintada com esse valor depois de uma corrida, e
   o jogo fechou no som: alguém devolveu um bloco que não era do pool, com um
   "tamanho" qualquer no lugar do cabeçalho. Aqui o bloco só entra se estiver
   inteiro dentro de um dos pedaços do pool ([pool] = lista; pedaço: +8 =
   tamanho total, +0xc = próximo) e sem cobrir um bloco já livre. Senão a
   devolução é recusada (perde-se só aquele bloco) e o diag guarda quem pediu.
   0x59f880 (cdecl; destino, valor, bytes) é a pintura, usada só pelo pool. */
static void pool_stack(CPU *c, char *out, size_t n) {
    size_t k = 0; out[0] = 0;
    int f = 0;
    for (uint32_t a = c->esp; a < c->esp + 0x400 && f < 10 && k + 12 < n; a += 4) {
        uint32_t v = RD32(a);
        if (v < 0x401005 || v >= 0x7e0000 || RD8(v - 5) != 0xe8) continue;   /* só retornos de call */
        k += (size_t)snprintf(out + k, n - k, " %x", v); f++;
    }
}
static void pool_refuse(CPU *c, const char *why, uint32_t pool, uint32_t b, uint32_t sz) {
    static unsigned n;
    if (n < 20 || (n & (n - 1)) == 0) {
        char st[160]; pool_stack(c, st, sizeof st);
        diag("memória", "devolução recusada (%s): pool 0x%08x, bloco 0x%08x, tamanho %u, vez %u; pilha:%s", why, pool, b, sz, n + 1, st);
    }
    n++;
}
static void pool_paint(uint32_t a, uint32_t v, uint32_t n) {
    while (n && (a & 3)) { WR8(a, (uint8_t)(v >> (8 * (a & 3)))); a++; n--; }
    for (; n >= 4; n -= 4, a += 4) WR32(a, v);
    while (n) { WR8(a, (uint8_t)(v >> (8 * (a & 3)))); a++; n--; }
}
void F_59f880_gen(CPU *c);
void F_59f880(CPU *c) {
    uint32_t a = RD32(c->esp + 4), v = RD32(c->esp + 8), n = RD32(c->esp + 12);
    if (n && (a < 0x10000 || n > 0x7fffffffu - a || (a < HEAP_BASE && a + n > 0x03000000u))) pool_refuse(c, "pintura fora do pool", 0, a, n);
    else pool_paint(a, v, n);
    c->eax = a;
    c->esp += 4;
}
void F_629740_gen(CPU *c);
void F_629740(CPU *c) {
    uint32_t pool = c->ecx, b = RD32(c->esp + 4), sz = RD32(c->esp + 8);
    int inside = 0;
    if (sz >= 0x10 && b + sz > b)
        for (uint32_t k = RD32(pool), i = 0; k && i < 4096; k = RD32(k + 0xc), i++)
            if (b >= k + 0x10 && b + sz <= k + RD32(k + 8)) { inside = 1; break; }
    if (!inside) { pool_refuse(c, "fora dos pedaços do pool", pool, b, sz); c->esp += 12; return; }
    /* lista de livres em ordem de endereço: prev < b < next */
    uint32_t prev = 0, next = RD32(pool + 4);
    while (next && b > next) { prev = next; next = RD32(next + 4); }
    if (next == b || (prev && prev + RD32(prev) > b) || (next && b + sz > next)) {
        pool_refuse(c, "bloco já livre", pool, b, sz); c->esp += 12; return;
    }
    int paint = RD8(0x97fc6a) != 0; uint32_t v = RD32(0x8dbf84);
    WR32(b, sz);
    if (paint) pool_paint(b + 0x10, v, sz - 0x10);
    if (next && b + sz == next) {                 /* junta com o de cima */
        uint32_t nn = RD32(next + 4);
        sz += RD32(next); WR32(b, sz);
        if (paint) pool_paint(next, v, 0x10);
        next = nn;
    }
    if (prev && prev + RD32(prev) == b) {         /* junta com o de baixo */
        WR32(prev, RD32(prev) + sz); WR32(prev + 4, next);
        if (paint) pool_paint(b, v, 0x10);
    } else {
        WR32(b + 4, next);
        if (prev) WR32(prev + 4, b); else WR32(pool + 4, b);
    }
    c->esp += 12;
}

/* ---------- barra de botões do jogo (A B X Y no rodapé) ----------
   0x497a40 (thiscall; 2 args; ret 8) monta a barra e chama InitPC no filme dela;
   0x497df0 desmonta. Guardamos as barras vivas para repetir o Init com o
   desenho novo quando o estilo muda no menu lateral: o filme (gfxpatch.c) só
   troca o quadro dos quatro ícones ou mostra o nome das teclas. Filme = [[barra+0x10]+4], Invoke = vtable+0x44. */
static uint32_t g_bars[8];
void F_497a40_gen(CPU *c);
void F_497a40(CPU *c) {
    uint32_t self = c->ecx;
    F_497a40_gen(c);
    for (int i = 0; i < 8; i++) if (!g_bars[i] || g_bars[i] == self) { g_bars[i] = self; break; }
}
/* 0x496ef0 (thiscall; ecx = campo, 0x1c bytes; const char*; ret 4) escreve um
   campo de texto no filme. Os campos 0x8bb7a8 + 0x1c*i são o nome da tecla de A,
   B, X e Y. Com o desenho de Xbox ou PS eles ficam escondidos atrás do ícone, mas
   o jogo ainda usa a largura deles no espaçamento da barra; "ESC" tem mais ou
   menos a largura de um ícone. */
void F_496ef0_gen(CPU *c);
void F_496ef0(CPU *c) {
    static uint32_t s_esc;
    uint32_t k = (c->ecx - 0x8bb7a8u) / 0x1c;
    if (k < 4 && c->ecx == 0x8bb7a8u + 0x1c * k && rt_pad_style()) {
        if (!s_esc) s_esc = gstr("ESC");
        WR32(c->esp + 4, s_esc);
    }
    F_496ef0_gen(c);
}
void F_497df0_gen(CPU *c);
void F_497df0(CPU *c) {
    for (int i = 0; i < 8; i++) if (g_bars[i] == c->ecx) g_bars[i] = 0;
    F_497df0_gen(c);
}
/* Botões que o rodapé mostra: o próprio jogo guarda a máscara em barra+0x1ac
   (1 = A, 2 = B, 4 = X, 8 = Y), calculada pelos textos da tela e zerada quando a
   barra some. Chamada a cada quadro, na thread que desenha. */
static volatile int g_menu_btn = -1;
/* Tela do logo e menu principal: o gerenciador de telas ([0x8f313c]) guarda em +0xc
   os ponteiros das telas pelo número (0x38 lugares, 0x404c26). Cada uma é reconhecida pela vtable:
   0x8140bc = cTitleScreenLayer, 0x8139dc = cMainMenu; +0x70 = 0 fora, 1 entrando, 2 na tela,
   3 saindo. Só lê. 0 = outra coisa, 1 = tela do logo, 2 = menu principal. */
static volatile int g_ui_screen;
static int ui_layer_on(uint32_t list, uint32_t vt, int *at) {
    uint32_t p = *at >= 0 ? RD32(list + 4 * (uint32_t)*at) : 0;
    if (p < 0x10000 || p >= 0xF0000000u || RD32(p) != vt) {
        *at = -1;
        for (int i = 0; i < 0x38 && *at < 0; i++) {
            p = RD32(list + 4 * (uint32_t)i);
            if (p >= 0x10000 && p < 0xF0000000u && !(p & 3) && RD32(p) == vt) *at = i;
        }
        if (*at < 0) return 0;
    }
    uint32_t s = RD32(p + 0x70);
    return s == 1 || s == 2;
}
static void ui_screen_tick(void) {
    static int title = -1, menu = -1; static unsigned n;
    if (n++ & 3) return;   /* a cada 4 quadros */
    uint32_t mg = RD32(0x8f313c), list = mg >= 0x10000 && mg < 0xF0000000u ? RD32(mg + 0xc) : 0;
    int s = list < 0x10000 || list >= 0xF0000000u ? 0 : ui_layer_on(list, 0x8139dc, &menu) ? 2 : ui_layer_on(list, 0x8140bc, &title) ? 1 : 0;
    if (s != g_ui_screen) { g_ui_screen = s; if (s) diag("estado", "%s na tela", s == 1 ? "tela do logo" : "menu principal"); }
}
int rt_ui_screen(void) { return g_ui_screen; }
void rt_bars_tick(void) {
    ui_screen_tick();
    static double t0; static int last = -1; static unsigned n;
    int live = 0, m = 0;
    for (int i = 0; i < 8; i++) if (g_bars[i]) { live = 1; m |= (int)(RD32(g_bars[i] + 0x1ac) & 15); }
    if (!live) m = -1;
    double t = mono();
    if (m != last) { last = m; t0 = t; }
    /* ao trocar de tela a barra some e volta: só vale "sem botões" depois de 0,4 s */
    if (m == g_menu_btn || (m <= 0 && t - t0 < 0.4)) return;
    g_menu_btn = m;
    if (n++ < 200) diag("toque", "rodapé do jogo: %s%s%s%s%s", m < 0 ? "sem barra" : m ? "" : "sem botões", m > 0 && m & 1 ? "A " : "", m > 0 && m & 2 ? "B " : "", m > 0 && m & 4 ? "X " : "", m > 0 && m & 8 ? "Y" : "");
}
/* no formato XInput. Sem rodapé (vídeos, título, carregamento): só o A, que
   confirma ou pula. Conferido com o jogo rodando: a máscara bate com o rodapé de
   todas as telas testadas, mas não zera ao voltar da pausa para a corrida; por
   isso só vale fora da corrida (TouchControls decide por nativeRaceState). Nas
   mensagens do treino que esperam o jogador: só o A, e nada enquanto o narrador fala. */
int rt_tutorial_wait(void) { return race_live() && (g_race_hold >= 0 || mono() - g_tut_t < 0.5) ? g_tut_wait : 0; }
int rt_menu_buttons(void) { int m = g_menu_btn, w = rt_tutorial_wait(); if (w) return w == 2 ? 0x1000 : 0; return (m > 0 ? m << 12 : 0x1000) | (rt_skip_video() ? 0x2000 : 0); }
/* só na thread que desenha, entre dois quadros */
void rt_restyle_bars(CPU *c) {
    static const char *const fn_name[3] = { "InitPC", "InitXenon", "InitPS3" }, *const st_name[3] = { "PC", "Xbox", "PlayStation" };
    int st = rt_pad_style(), n = 0;
    static uint32_t s_name[3], s_res;
    if (!s_name[st]) s_name[st] = gstr(fn_name[st]);
    if (!s_res) s_res = rt_malloc(32);
    rt_prompt_refresh();
    for (int i = 0; i < 8; i++) {
        uint32_t b = g_bars[i], h = b ? RD32(b + 0x10) : 0, mv = h ? RD32(h + 4) : 0, vt = mv ? RD32(mv) : 0, fn = vt ? RD32(vt + 0x44) : 0;
        if (!fn) continue;
        memset(M + s_res, 0, 32);
        uint32_t args[4] = { mv, s_name[st], s_res, 0 };
        uint32_t esp = c->esp;
        rt_guest_call(c, fn, 4, args);
        c->esp = esp;               /* função cdecl: quem chama limpa a pilha */
        n++;
    }
    if (n) rt_guest_call(c, 0x497860, 0, NULL);   /* relê o mapa do teclado e regrava os quatro nomes de tecla */
    diag("estado", "estilo dos botões trocado para %s com o jogo aberto; %d barra(s) atualizada(s)", st_name[st], n);
}

/* ---------- sinais para os controles de toque ----------
   0x46ab10 (thiscall; veículo, ?, dt): o som do quadriciclo do jogador lê o
   estado dele a cada quadro; [veículo+0x6e8] = segundos no ar. Os botões não
   dependem mais disso (0.48); fica só o registro da duração dos saltos.
   0x4f7b40 (thiscall; disponível): a barra de adrenalina recebe a cada quadro
   se a manobra especial está liberada. */
static volatile int g_special;
static volatile double g_special_t;
void F_46ab10_gen(CPU *c);
void F_46ab10(CPU *c) {
    uint32_t v = RD32(c->esp + 4);
    if (v >= 0x10000) {
        float s = ldf(v + 0x6e8);
        static int old; static unsigned n;
        int ms = s > 0 && s < 60 ? (int)(s * 1000) + 1 : 0;
        if (old > 400 && !ms && n++ < 200) diag("toque", "salto terminou: %.2f s no ar", old / 1000.0);
        old = ms;
    }
    F_46ab10_gen(c);
}
void F_4f7b40_gen(CPU *c);
void F_4f7b40(CPU *c) {
    int on = RD32(c->esp + 4) != 0;
    static unsigned n;
    if (on != g_special && n++ < 100) diag("toque", "manobra especial %s", on ? "disponível" : "indisponível");
    g_special = on; g_special_t = mono();
    F_4f7b40_gen(c);
}
int rt_special_ready(void) { return g_special && (g_race_hold >= 0 || mono() - g_special_t < 0.7); }

/* ---------- cor, bloom e desfoque de movimento ----------
   0x467640 (thiscall; 3 args) entrega aos efeitos os ajustes do quadro, já
   misturados com nitro, batida e manobras. O primeiro argumento é uma cópia na
   pilha de 0x467d10 (sub esp,0x230 + 3 push), refeita a cada quadro: dá para
   mudar sem desfazer. O endereço de volta de 0x467d10, 0x228 bytes acima da
   cópia, diz qual tela pediu: corrida e carregamento mudam, garagem e menus não. */
#include "post_fx.h"
static volatile int g_pfx[3];
void rt_post_fx_set(int what, int v) {
    static const char *const nome[3] = { "cor", "bloom", "desfoque" }, *const modo[3] = { "original", "suave", "neutro/desligado" };
    if (what < 0 || what > 2) return;
    v = v < 0 || v > 2 ? 0 : v;
    g_pfx[what] = v;
    diag("imagem", "%s: %s", nome[what], modo[v]);
}
void F_467640_gen(CPU *c);
void F_467640(CPU *c) {
    uint32_t cfg = RD32(c->esp + 4), ra = cfg >= 0x10000 ? RD32(cfg + 0x228) : 0;
    int load = ra == 0x49e315, race = ra == 0x4152b4 || ra == 0x4169c5;
    static uint32_t seen[12]; static int last[12], ns;
    int k = 0, now = 1 + g_pfx[0] + 3 * g_pfx[1] + 9 * g_pfx[2];
    while (k < ns && seen[k] != ra) k++;
    if (k == ns && ns < 12) { seen[ns] = ra; last[ns++] = 0; }
    int log = k < 12 && last[k] != now;
    if (log) {
        last[k] = now;
        diag("imagem", "%s (0x%08x): tom %.2f/%.2f/%.2f | bloom %d escala %.2f tom %.2f/%.2f/%.2f | desfoque %d força %.0f mistura %.2f",
             load ? "carregamento" : race ? "corrida" : "outra tela, sem mudança", ra, ldf(cfg + 0x20), ldf(cfg + 0x24), ldf(cfg + 0x28),
             RD8(cfg + 0x58), ldf(cfg + 0x60), ldf(cfg + 0x8c), ldf(cfg + 0x90), ldf(cfg + 0x94), RD8(cfg + 0xac), ldf(cfg + 0xb0), ldf(cfg + 0xb4));
    }
    if ((load || race) && now > 1) {
        pfx_apply(M + cfg, g_pfx[0], g_pfx[1], g_pfx[2]);
        if (log) diag("imagem", "  depois: tom %.2f/%.2f/%.2f | bloom escala %.2f tom %.2f/%.2f/%.2f | desfoque %d força %.0f mistura %.2f",
                      ldf(cfg + 0x20), ldf(cfg + 0x24), ldf(cfg + 0x28), ldf(cfg + 0x60), ldf(cfg + 0x8c), ldf(cfg + 0x90), ldf(cfg + 0x94),
                      RD8(cfg + 0xac), ldf(cfg + 0xb0), ldf(cfg + 0xb4));
    }
    F_467640_gen(c);
}

/* ---------- constantes dos shaders ----------
   O motor manda cada linha de matriz numa chamada separada
   (Set*ShaderConstantF com 1 vetor, ou 4 de cada vez); por objeto desenhado dá
   dezenas de idas à ponte e à trava do DXVK. Aqui o bloco inteiro vai de uma
   vez: juntamos as linhas na pilha do jogo e fazemos uma chamada só, pela mesma
   vtable. Faixa que não caberia nos registradores segue pelo laço original,
   porque lá só as linhas de fora falham.
   0x624d30 / 0x624dc0 (thiscall; vértice / pixel): this = {reg base, liga, ...,
   +0x10 quantidade, +0x14 itens de 12 bytes {tipo, dados}}, linhas = [tipo+8].
   0x624e50 (vértice): dados seguidos em +0x24; reg e quantidade em tipo+4/+8.
   0x624ed0 (pixel): [+0] reg, [+4] quantidade arredondada para 4, dados em +0x24. */
enum { SET_VS_F = 0x178, SET_PS_F = 0x1b4 };
static void shader_consts(CPU *c, uint32_t method, uint32_t reg, uint32_t data, uint32_t n) {
    uint32_t dev = RD32(RD32(0x8f3118) + 0x2c), args[4] = { dev, reg, data, n };
    rt_guest_call(c, RD32(RD32(dev) + method), 4, args);
}
static int consts_by_item(CPU *c, uint32_t method, uint32_t regs) {
    uint32_t t = c->ecx, cnt = RD32(t + 4) ? RD32(t + 0x10) : 0, it = RD32(t + 0x14), base = RD32(t), rows = 0;
    if (cnt > regs) return 0;
    for (uint32_t i = 0; i < cnt; i++) { uint32_t n = RD32(RD32(it + 12 * i) + 8); if (n > regs || (rows += n) > regs) return 0; }
    if (base > regs - rows) return 0;
    if (rows) {
        uint32_t esp = c->esp, buf = (esp - 16 * rows) & ~15u, p = buf;
        for (uint32_t i = 0; i < cnt; i++) {
            uint32_t n = 16 * RD32(RD32(it + 12 * i) + 8);
            memcpy(M + p, M + RD32(it + 12 * i + 4), n);
            p += n;
        }
        c->esp = buf;
        shader_consts(c, method, base, buf, rows);
        c->esp = esp;
    }
    c->esp += 4;
    return 1;
}
void F_624d30_gen(CPU *c);
void F_624d30(CPU *c) { if (!consts_by_item(c, SET_VS_F, 256)) F_624d30_gen(c); }
void F_624dc0_gen(CPU *c);
void F_624dc0(CPU *c) { if (!consts_by_item(c, SET_PS_F, 224)) F_624dc0_gen(c); }
void F_624e50_gen(CPU *c);
void F_624e50(CPU *c) {
    uint32_t t = c->ecx, cnt = RD32(t + 4) ? RD32(t + 0x10) : 0, it = RD32(t + 0x14), data = RD32(t + 0x24), reg = 0, n = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t k = RD32(it + 12 * i), r = RD32(k + 4);
        if (r > 256 || RD32(k + 8) > 256 - r) { F_624e50_gen(c); return; }
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t k = RD32(it + 12 * i), r = RD32(k + 4), m = RD32(k + 8);
        if (r != reg + n) {
            if (n) { shader_consts(c, SET_VS_F, reg, data, n); data += 16 * n; }
            reg = r; n = 0;
        }
        n += m;
    }
    if (n) shader_consts(c, SET_VS_F, reg, data, n);
    c->esp += 4;
}
void F_624ed0_gen(CPU *c);
void F_624ed0(CPU *c) {
    uint32_t t = c->ecx, n = (RD32(t + 4) + 3) & ~3u, reg = RD32(t);
    if (n > 224 || reg > 224 - n) { F_624ed0_gen(c); return; }
    if (n) shader_consts(c, SET_PS_F, reg, RD32(t + 0x24), n);
    c->esp += 4;
}

/* ---------- CRC-32 dos nomes ----------
   0x5a29b0 (cdecl; dados, tamanho em 64 bits, crc inicial; sem inversões) anda
   byte a byte numa tabela em 0x83c2a0. É o CRC-32 comum, que o processador faz
   sozinho, 8 bytes por vez; só vale se a tabela for mesmo a padrão. */
void F_5a29b0_gen(CPU *c);
#ifdef __aarch64__
#include <arm_acle.h>
#include <sys/auxv.h>
static int crc_std(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t v = i;
        for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xEDB88320u : 0);
        if (RD32(0x83c2a0 + 4 * i) != v) return 0;
    }
    return getauxval(AT_HWCAP) >> 7 & 1;        /* HWCAP_CRC32 */
}
__attribute__((target("crc"))) static uint32_t crc_hw(uint32_t v, const uint8_t *p, uint64_t n) {
    for (; n >= 8; n -= 8, p += 8) { uint64_t q; memcpy(&q, p, 8); v = __crc32d(v, q); }
    for (; n; n--) v = __crc32b(v, *p++);
    return v;
}
#endif
void F_5a29b0(CPU *c) {
#ifdef __aarch64__
    static int ok = -1;
    if (__builtin_expect(ok < 0, 0)) ok = crc_std();
    uint32_t p = RD32(c->esp + 4), n = RD32(c->esp + 8);
    if (ok && !RD32(c->esp + 12) && n <= 0u - p) {
        c->eax = crc_hw(RD32(c->esp + 16), M + p, n);
        c->ecx = c->edx = 0; c->esp += 4;
        return;
    }
#endif
    F_5a29b0_gen(c);
}

/* ---------- threads de trabalho: encerramento que ninguém via ----------
   0x6435f0 (thiscall; +0x20 condição, +0x24 "encerrar"): dorme até alguém avisar.
   Quem encerra o grupo (0x643770) liga +0x24, avisa uma vez e espera a thread
   sair. Duas falhas do jogo a deixavam dormindo para sempre, com a tela preta no
   fim da corrida:
   - o aviso saía entre a thread olhar +0x24 e dormir. Aqui +0x24 é olhado de
     novo já com a trava, que quem avisa também precisa pegar;
   - 0x642ed0, o laço da tarefa que espera uma cerca (ebx = tarefa, repete
     enquanto [ebx+4] == ebp), não olha +0x24: acordava, via a cerca fechada e
     dormia de novo. A fila já foi apagada nessa hora, então nada pode ser
     gravado nela: mudamos só o ebp comparado, e o fim da função o restaura.
   A cerca também pode abrir (0x643410) sem aviso; ela é olhada com a trava. */
void F_6435f0(CPU *c) {
    const uint32_t t = c->ecx, esp = c->esp, lk = esp - 16, cond = RD32(t + 0x20);
    const int fence = RD32(esp) == 0x642ef2u;
    c->esp = lk;
    WR32(lk, RD32(cond + 12)); WR32(lk + 4, 0);                    /* trava {mutex, presa} */
    c->ecx = lk; rt_guest_call(c, 0x641bd0, 0, NULL);
    WR8(lk + 4, 1);
    int quit = RD8(t + 0x24);
    if (!quit && !(fence && RD32(RD32(c->ebx + 8) + 12))) { c->ecx = cond; rt_guest_call(c, 0x6418b0, 1, &lk); quit = RD8(t + 0x24); }
    if (RD8(lk + 4)) { c->ecx = lk; rt_guest_call(c, 0x641be0, 0, NULL); }
    if (quit && fence) c->ebp = ~RD32(c->ebx + 4);
    c->esp = esp + 4;
}

/* 0x641a40 (thiscall): acorda quem dorme na condição. Dois destruidores do jogo
   (0x4acaf0 e 0x4b0500) ligam "encerrar", avisam sem pegar a trava e esperam a
   thread sair: se ela estava entre olhar o estado e dormir, o aviso se perdia e o
   jogo parava ali. Com a trava, ou ela já dorme e acorda, ou ainda vai olhar. */
void F_641a40_gen(CPU *c);
void F_641a40(CPU *c) {
    const uint32_t ra = RD32(c->esp);
    if (ra != 0x4acb34u && ra != 0x4b0550u) { F_641a40_gen(c); return; }
    const uint32_t cond = c->ecx, esp = c->esp, lk = esp - 8;
    c->esp = lk;
    WR32(lk, RD32(cond + 12)); WR32(lk + 4, 0);
    c->ecx = lk; rt_guest_call(c, 0x641bd0, 0, NULL);
    PUSH(c, ra); c->ecx = cond; F_641a40_gen(c);
    c->ecx = lk; rt_guest_call(c, 0x641be0, 0, NULL);
    c->esp = esp + 4;
}

/* Daqui para baixo as contas do FMOD têm de sair iguais às do original: sem
   juntar multiplicação e soma numa instrução só, que arredonda diferente. */
#pragma STDC FP_CONTRACT OFF

/* ---------- FMOD: mudança de taxa das vozes ----------
   0x305288f (cdecl; saída float, n, dados, formato 1 a 5 = 8/16/24/32 bits e
   float, posição 32.32, passo 32.32, canais): interpola entre duas amostras. O
   original faz em x87, uma voz por vez, e era 1/6 do gasto do som. Mesmas contas
   em double, com o arredondamento para float nos mesmos pontos: resultado
   idêntico bit a bit. As barreiras guardam a ordem de memória que o FMOD supõe. */
static inline int32_t smp(const uint8_t *p, int f) {
    if (f == 1) return (int8_t)*p;
    if (f == 2) { int16_t v; memcpy(&v, p, 2); return v; }
    if (f == 3) return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
    int32_t v; memcpy(&v, p, 4); return v;
}
static inline __attribute__((always_inline)) uint64_t resample(uint32_t out, uint32_t n, uint32_t in, int f, uint64_t pos, uint64_t step, uint32_t ch, double k, double scale) {
    const uint32_t sz = f == 5 ? 4 : (uint32_t)f;
    for (; n; n--, pos += step) {
        const double b = (float)((double)(uint32_t)pos * k), a = 1.0 - b;
        uint32_t p = in + (uint32_t)(pos >> 32) * ch * sz;
        for (uint32_t i = 0; i < ch; i++, p += sz, out += 4) {
            double x, y;
            if (f == 5) { x = ldf(p); y = ldf(p + 4 * ch); }
            else { x = (float)(smp(M + p, f) * scale); y = (float)(smp(M + p + sz * ch, f) * scale); }
            float r = (float)(x * a + y * b);
            memcpy(M + out, &r, 4);
        }
    }
    return pos;
}
void F_305288f_gen(CPU *c);
void F_305288f(CPU *c) {
    uint32_t e = c->esp, out = RD32(e + 4), n = RD32(e + 8), in = RD32(e + 12), f = RD32(e + 16), pp = RD32(e + 20), sp = RD32(e + 24), ch = RD32(e + 28);
    if (f < 1 || f > 5 || ch < 1 || ch > 16 || n > 0x100000u) { F_305288f_gen(c); return; }
    static const uint32_t sc[6] = { 0, 0x3095c10, 0x3095c18, 0x3095c20, 0x3096b80, 0 };
    double k, scale = 0;
    memcpy(&k, M + 0x3096b78, 8); if (sc[f]) memcpy(&scale, M + sc[f], 8);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint64_t pos = RD64(pp), step = RD64(sp);
#define RS(F, C) resample(out, n, in, F, pos, step, C, k, scale)
    if (f == 2) pos = ch == 1 ? RS(2, 1) : ch == 2 ? RS(2, 2) : RS(2, ch);
    else if (f == 5) pos = ch == 1 ? RS(5, 1) : RS(5, ch);
    else pos = f == 1 ? RS(1, ch) : f == 3 ? RS(3, ch) : RS(4, ch);
#undef RS
    __atomic_thread_fence(__ATOMIC_RELEASE);
    WR64(pp, pos);
    c->esp += 4;
}

/* ---------- FMOD: som comprimido (IMA ADPCM) ----------
   0x307c7b0 (cdecl; entrada, saída, blocos, pulo entre blocos, amostras por
   bloco, distância entre amostras da saída): 4 bits viram 16. As tabelas são as
   do próprio FMOD. Devolve 0, ou 0x13 se o bloco vier estragado. */
void F_307c7b0_gen(CPU *c);
void F_307c7b0(CPU *c) {
    uint32_t e = c->esp, in = RD32(e + 4), out = RD32(e + 8), nb = RD32(e + 12), skip = RD32(e + 16), spb = RD32(e + 20), st = 2 * RD32(e + 24), r = 0;
    if (!spb || spb > 0x100000u) { F_307c7b0_gen(c); return; }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    for (; nb; nb--, in += skip) {
        uint32_t h = RD32(in), p = in + 4;
        int s = (int16_t)h, ix = h >> 16 & 0xFF;
        if (ix > 88) { r = 0x13; break; }
        WR16(out, s); out += st;
        uint32_t b = 0;
        for (uint32_t i = 0; i < spb - 1; i++, out += st) {
            uint32_t d = i & 1 ? b >> 4 : (b = RD8(p++)) & 15;
            int q = (int16_t)RD16(0x3097d48 + 2 * ix), v = q >> 3;
            if (d & 1) v += q >> 2;
            if (d & 2) v += q >> 1;
            if (d & 4) v += q;
            s += d & 8 ? -v : v;
            if (s != (int16_t)s) s = s < -32768 ? -32768 : 32767;
            ix += (int32_t)RD32(0x3097d08 + 4 * d);
            ix = ix < 0 ? 0 : ix > 88 ? 88 : ix;
            WR16(out, s);
        }
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    c->eax = r; c->esp += 4;
}

/* ---------- FMOD: eco do ambiente ----------
   0x305c2c0 (thiscall; entrada, saída, canais, n, ganho, ganho seco, canais com
   eco): filtro de entrada, dois passa-tudo, até 8 linhas de atraso com mistura
   em borboleta e soma na saída. Era a parte mais cara do som. Cada conta é feita
   em double e arredondada para float onde o original guardava em memória, então
   o resultado é o mesmo bit a bit. Parâmetro que mudou vai do valor antigo ao
   novo ao longo do bloco (MIX). */
#define RI(o) RD32(t + (o))
#define RF(o) ldf(t + (o))
static inline uint32_t back(uint32_t a, uint32_t mask) { uint32_t i = (RD32(a) - 1) & mask; WR32(a, i); return i; }
static void ramp(uint32_t t, uint32_t src, uint32_t now, uint32_t flag, uint32_t old, uint32_t prev) {
    uint32_t v = RI(src); WR32(t + now, v);
    if (ldf(t + now) == RF(prev)) { WR8(t + flag, 0); return; }
    WR8(t + flag, 1); WR32(t + old, RI(prev)); WR32(t + prev, v);
}
static void reverb_params(uint32_t t) {
    uint32_t w = RI(0x4bc), mask = RI(0x4b8);
    for (uint32_t k = 0; k < 9; k++) {
        uint32_t a = t + 0x460 + 4 * k, cur = RD32(a), old = RD32(a + 0x24);
        WR32(a + 0x60, (cur + w - 1) & mask);
        WR8(t + 0x4a8 + k, cur != old);
        if (cur != old) { WR32(a + 0x84, (old + w - 1) & mask); WR32(a + 0x24, cur); }
    }
    for (uint32_t j = 0; j < 8; j++) {
        uint32_t a = t + 0x30c + 4 * j, fl = t + 0x38c + j, m = RD32(a + 0x88), p = RD32(a + 0xa8), cur = RD32(a), old = RD32(a + 0x20);
        WR32(a + 0xc8, (cur + p - 1) & m); WR32(a + 0x108, (RD32(a + 0x40) + p - 1) & m);
        WR8(fl, cur != old);
        if (cur != old) { WR32(a + 0xe8, (p + old - 1) & m); WR32(a + 0x20, cur); }
        uint32_t v = RD32(a - 0x118); WR32(a - 0xf8, v);
        if (ldf(a - 0xf8) == ldf(a - 0xd8)) WR32(a - 0xb8, v);
        else {
            if (!RD8(fl)) { WR8(fl, 1); WR32(a + 0xe8, (p + RD32(a + 0x20) - 1) & m); }
            WR32(a - 0xb8, RD32(a - 0xd8)); WR32(a - 0xd8, v);
        }
        v = RD32(a - 0x2c8); WR32(a - 0x2a0, v); stf(a - 0x280, 1.0 - ldf(a - 0x2a0));
        fl = t + 0x64 + j;
        if (ldf(a - 0x2a0) == ldf(a - 0x240)) WR8(fl, 0);
        else { WR8(fl, 1); WR32(a - 0x260, RD32(a - 0x240)); WR32(a - 0x240, v); }
    }
    ramp(t, 0x28c, 0x294, 0x290, 0x298, 0x29c); ramp(t, 0x288, 0x2a4, 0x2a0, 0x2a8, 0x2ac);
    ramp(t, 8, 0x10, 0xc, 0x14, 0x18); ramp(t, 0x274, 0x27c, 0x278, 0x280, 0x284);
    ramp(t, 0x2b0, 0x2b8, 0x2b4, 0x2bc, 0x2c0);
}
void F_305c2c0_gen(CPU *c);
void F_305c2c0(CPU *c) {
    const uint32_t t = c->ecx, e = c->esp, in = RD32(e + 4), out = RD32(e + 8), n = RD32(e + 16), wet = RD16(e + 28), dryb = RD32(e + 24);
    const int32_t nch = (int32_t)RD32(e + 12), lines = (int32_t)RI(0x2c8);
    if (nch < 1 || nch > 8 || lines > 8 || !n || n > 0x100000u) { F_305c2c0_gen(c); return; }
    float dry; memcpy(&dry, &dryb, 4);
    double tiny; memcpy(&tiny, M + 0x3096fa8, 8);
    for (uint32_t i = 0; i < n; i++)
        for (int32_t k = 0; k < nch; k++) { uint32_t o = 4 * (i * nch + k); stf(out + o, i & 1 ? ldf(in + o) - tiny : ldf(in + o) + tiny); }
    uint32_t a4[4] = { n, (uint32_t)nch, out, RD32(e + 20) };
    rt_guest_call(c, 0x305bd9c, 4, a4);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    reverb_params(t);
    const double inv = (float)(1.0 / n);
    const uint32_t mono = RI(0), pre = RI(0x434), pmask = RI(0x4b8), er = RI(0x508), emask = RI(0x548), P = RI(0x1ec), Q = RI(0x1f0);
    const double ap = RF(0x2c4);
    const int biq = !(RF(0x38) == 0), per = 8 / nch;
#define MIX(flag, old, now) (float)(RD8(t + (flag)) ? ((double)RF(old) * rem + pos * RF(now)) * inv : RF(now))
    for (uint32_t i = 0; i < n; i++) {
        const double pos = i, rem = n - i;
        float L[8];
        /* entrada: dois passa-baixas e, se ligado, um filtro de segunda ordem */
        const double k = MIX(0xc, 0x14, 0x10), g = MIX(0x278, 0x280, 0x27c), decay = MIX(0x2b4, 0x2bc, 0x2b8), k1 = (float)(1.0 - k);
        double y = (float)(k * ldf(mono + 4 * i) + k1 * RF(0x1c)); stf(t + 0x1c, y);
        y = (float)(RF(0x20) * k1 + y * k); stf(t + 0x20, y);
        if (biq) {
            double o = (float)((double)RF(0x24) * y + RF(0x3c));
            stf(t + 0x3c, ((double)RF(0x28) * y + RF(0x40)) + RF(0x30) * o);
            stf(t + 0x40, y * RF(0x2c) + RF(0x34) * o);
            y = o;
        }
        stf(pre + 4 * back(t + 0x4bc, pmask), y);
        /* primeiras reflexões */
        double ge = MIX(0x2a0, 0x2a8, 0x2a4), v = (float)(ldf(pre + 4 * back(t + 0x4c0, pmask)) * ge);
        if (RD8(t + 0x4a8)) v = (float)(((double)(float)(ldf(pre + 4 * back(t + 0x4e4, pmask)) * ge) * rem + pos * v) * inv);
        for (uint32_t a = t + 0x58c; a < t + 0x594; a += 4) {
            uint32_t m = RD32(a), b = RD32(a - 0x20), w = back(a + 8, m), r = back(a + 16, m);
            double u = (float)(ldf(b + 4 * r) - v * ap);
            stf(b + 4 * w, u * ap + v); v = u;
        }
        L[0] = (float)v; stf(er + 4 * back(t + 0x54c, emask), v);
        for (uint32_t j = 1; j < 8; j++) L[j] = ldf(er + 4 * back(t + 0x54c + 4 * j, emask));
        /* linhas de atraso */
        const double gl = lines > 0 ? MIX(0x290, 0x298, 0x294) : 0;
        for (int32_t j = 0; j < lines; j++) {
            const uint32_t o = t + 4 * j, m = RD32(o + 0x394), b = RD32(o + 0x2cc);
            double x = ldf(pre + 4 * back(o + 0x4c4, pmask)), s;
            if (RD8(t + 0x4a9 + j)) x = (float)((ldf(pre + 4 * back(o + 0x4e8, pmask)) * rem + pos * x) * inv);
            x = (float)(gl * x);
            s = (double)ldf(b + 4 * back(o + 0x3d4, m)) * ldf(o + 0x214);
            if (RD8(t + 0x38c + j)) s = ((float)s * pos + (float)((double)ldf(b + 4 * back(o + 0x3f4, m)) * ldf(o + 0x254)) * rem) * inv;
            x = (float)(decay * (float)(s + x));
            const double z = ldf(P + 4 * j), now = ldf(o + 0x6c);
            if (RD8(t + 0x64 + j)) { double q = (float)((ldf(o + 0xac) * rem + now * pos) * inv); stf(P + 4 * j, (float)(1.0 - q) * z + q * x); }
            else stf(P + 4 * j, now * x + ldf(o + 0x8c) * z);
            back(o + 0x3b4, m);
        }
        /* mistura em borboleta: três passadas de 8 */
        float q[32]; memcpy(q, M + P, 32);
        for (int s = 0, h = 1; s < 3; s++, h *= 2)
            for (int j = 0; j < 8; j++) {
                const double lo = q[8 * s + (j & ~h)], hi = q[8 * s + (j | h)];
                q[8 * s + 8 + j] = (float)(j & h ? hi - lo * g : hi * g + lo);
            }
        memcpy(M + Q, q + 8, 96);
        for (uint32_t j = 0; j < 8; j++) stf(RI(0x2cc + 4 * j) + 4 * RI(0x3b4 + 4 * j), q[24 + ((j + 1) & 7)]);
        /* saída */
        for (int32_t ch = 0; ch < nch; ch++) {
            const uint32_t o = 4 * (i * nch + ch);
            if (!(wet >> ch & 1)) { WR32(out + o, RD32(in + o)); continue; }
            float l = 0, r = 0;
            for (int32_t j = ch, z = 0; z < per; z++, j += nch) {
                l = (float)((double)ldf(RI(0x2cc + 4 * j) + 4 * back(t + 0x414 + 4 * j, RI(0x394 + 4 * j))) + l);
                r = (float)((double)L[j] + r);
            }
            stf(out + o, dry == 0 ? (double)r + l : (double)ldf(in + o) * dry + r + l);
        }
    }
#undef MIX
    __atomic_thread_fence(__ATOMIC_RELEASE);
    c->eax = n; c->esp = e + 4 + 0x1c;
}
#undef RI
#undef RF

/* ---------- passo do jogo por quadro ----------
   0x61c7c0 mede o tempo desde o quadro anterior com um relógio de ms inteiros e
   guarda o inverso em this+0x18; é por quanto o mundo anda no quadro. Um quadro
   preparado em 28 ms seguido de um em 22 fazia a paisagem andar 28 e 22, mas a
   tela mostra os dois por 25: em alta velocidade ela parecia pular. Aqui o passo
   é o intervalo do limite de FPS, com correção lenta para não se afastar do
   relógio de verdade. ATV_NOSTEP=1 volta ao original. */
int64_t rt_frame_period(void) __attribute__((weak));
uint64_t rt_game_ns(void);
extern volatile int g_menu_step __attribute__((weak));
double rt_smooth_step(double real_now, double period, int restart) {
    static double v, last, avg;
    double real = real_now - last;
    last = real_now;
    if (restart || real <= 0 || real > 250e6) { v = real_now; avg = 0; return 0; }
    avg = avg > 0 ? avg + (real - avg) / 16 : real;
    double step = period > 0 && avg <= period * 1.06 && avg >= period * 0.9 ? period : avg;   /* fora do limite, para mais ou para menos: a média */
    double p = v;
    v += step;
    double e = real_now - v;
    if (e > 1.5 * step || e < -1.5 * step) v = real_now; else v += 0.05 * e;
    if (v - p < 0.25 * step) v = p + 0.25 * step;
    return v - p;
}
void F_61c7c0_gen(CPU *c);
void F_61c7c0(CPU *c) {
    static int off = -1;
    uint32_t self = c->ecx;
    F_61c7c0_gen(c);
    if (off < 0) off = getenv("ATV_NOSTEP") != NULL;
    if (off) return;
    double d = rt_smooth_step((double)rt_game_ns(), rt_frame_period ? (double)rt_frame_period() : 0, &g_menu_step && g_menu_step);
    if (d > 0) stf(self + 0x18, (float)(1e9 / d));
}

/* ---------- textos em português ----------
   0x63ed90 acerta os ponteiros de um dicionário (.dct) recém-carregado: tabela em
   +0xc, quantidade em +0x10, cada texto com 12 bytes {código, ponteiro, 0}. Depois
   dela, os códigos que temos em pt.bin (ATV_TEXTS) passam a apontar para o texto
   em português. Os arquivos do jogo não são alterados. Os ponteiros originais
   ficam guardados: o menu lateral troca o idioma com o jogo aberto (rt_texts_set).
   pt.bin: "ATVT", n, n x {código, posição} em ordem de código, textos com zero no fim. */
static uint32_t pt_base, pt_n;
static int pt_want = -1;   /* ligado? começa por ATV_TEXTS_ON (sem ela, ligado) */
int rt_texts_on(void) {
    if (pt_want < 0) { const char *p = getenv("ATV_TEXTS"), *o = getenv("ATV_TEXTS_ON"); pt_want = p && *p && !(o && *o == '0'); }
    return pt_want;
}
static void pt_load(void) {
    static int done;
    if (done) return;
    done = 1;
    const char *p = getenv("ATV_TEXTS");
    FILE *f = p && *p ? fopen(p, "rb") : NULL;
    if (!f) { diag("textos", "idioma original do jogo"); return; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    uint32_t a = n > 8 && n < 1 << 20 ? rt_malloc((uint32_t)n + 1) : 0;
    if (a) rt_page_open(a, (uint32_t)n + 1);
    if (a && fread(M + a, 1, (size_t)n, f) == (size_t)n && !memcmp(M + a, "ATVT", 4) && RD32(a + 4) < (uint32_t)n / 8) {
        M[a + n] = 0; pt_base = a; pt_n = RD32(a + 4);
        for (uint32_t i = 0; i < pt_n; i++) if (RD32(a + 12 + 8 * i) >= (uint32_t)n) { pt_n = 0; break; }
    }
    if (!pt_n) diag("textos", "arquivo dos textos em português inválido");
    fclose(f);
}
static uint32_t pt_find(uint32_t h) {
    uint32_t lo = 0, hi = pt_n;
    while (lo < hi) { uint32_t k = (lo + hi) / 2, v = RD32(pt_base + 8 + 8 * k); if (v < h) lo = k + 1; else hi = k; }
    return lo < pt_n && RD32(pt_base + 8 + 8 * lo) == h ? pt_base + RD32(pt_base + 12 + 8 * lo) : 0;
}
/* Avisos "Aperte ..." (tela inicial e pular vídeo): o texto segue o estilo dos
   botões. Os dois códigos apontam para um espaço nosso, reescrito quando o
   estilo muda. O de pular, com controle, fica um espaço: o app desenha o aviso
   com o botão (SkipView). No estilo PC fica a tecla (na tela inicial só o Enter, o botão que aparece). No idioma original só o dicionário inglês tem os dois. */
#define PR_LEN 48
static uint32_t pr_buf;
int rt_pad_style(void);
int rt_race_state_raw(void);
extern volatile int g_skip_gap;
void rt_prompt_refresh(void) {
    static const char *const T[2][2][3] = {
        {{"Press Enter", "Press A", "Press X"}, {"Press ESC to skip", "Press B to skip", "Press O to skip"}},
        {{"Aperte Enter", "Aperte A", "Aperte X"}, {"Aperte ESC para pular", "Aperte B para pular", "Aperte O para pular"}},
    };
    if (!pr_buf) return;
    int st = rt_pad_style(), pt = pt_n && rt_texts_on();
    for (int i = 0; i < 2; i++) {
        const char *t = i && st && g_skip_gap ? " " : T[pt][i][st];
        char b[PR_LEN] = {0};
        snprintf(b, sizeof b, "%s", t);
        if (memcmp(M + pr_buf + PR_LEN * i, b, PR_LEN)) memcpy(M + pr_buf + PR_LEN * i, b, PR_LEN);
    }
}
/* dicionários carregados: objeto, tabela, quantidade e ponteiros originais */
#define NDICT 8
static struct { uint32_t d, t, n, k, *orig; } pt_dict[NDICT];
static pthread_mutex_t pt_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t pt_pick(uint32_t h) {
    int pt = pt_n && rt_texts_on();
    if (pr_buf && (pt || g_skip_gap) && h == 0x309b5d2a) return pr_buf;
    if (pr_buf && (pt || g_skip_gap) && h == 0x3f05f3a9) return pr_buf + PR_LEN;
    return pt ? pt_find(h) : 0;
}
static uint32_t pt_apply(int x) {
    uint32_t t = pt_dict[x].t, k = 0;
    for (uint32_t i = 0; i < pt_dict[x].n; i++) {
        uint32_t o = pt_dict[x].orig[i];
        if (!o) continue;
        uint32_t s = pt_pick(RD32(t + 12 * i));
        if (s) k++; else s = o;
        if (RD32(t + 12 * i + 4) != s) WR32(t + 12 * i + 4, s);
    }
    return k;
}
/* o dicionário ainda é o mesmo? (o jogo pode ter liberado ou recarregado) */
static int pt_alive(int x) {
    uint32_t d = pt_dict[x].d, t = pt_dict[x].t, n = pt_dict[x].n;
    if (!d || RD32(d + 0xc) != t || RD32(d + 0x10) != n) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t o = pt_dict[x].orig[i], v = RD32(t + 12 * i + 4);
        if (v == o) continue;
        uint32_t h = RD32(t + 12 * i);
        if (!o || !v || (v != pt_find(h) && !(pr_buf && v >= pr_buf && v < pr_buf + 3 * PR_LEN))) return 0;
    }
    return 1;
}
void F_63ed90_gen(CPU *c);
void F_63ed90(CPU *c) {
    uint32_t d = c->ecx;
    F_63ed90_gen(c);
    if (!(c->eax & 0xff)) return;
    uint32_t t = RD32(d + 0xc), n = RD32(d + 0x10);
    pthread_mutex_lock(&pt_mu);
    pt_load();
    if ((pt_n || g_skip_gap) && t && n && n <= 100000) {
        if (!pr_buf) {
            uint32_t a = rt_malloc(3 * PR_LEN);
            if (a) { rt_page_open(a, 3 * PR_LEN); memset(M + a, 0, 3 * PR_LEN); pr_buf = a; }
        }
        rt_prompt_refresh();
        static int at;
        int x = -1;
        for (int i = 0; i < NDICT; i++) if (pt_dict[i].d == d) x = i;
        if (x < 0) { x = at; at = (at + 1) % NDICT; }
        free(pt_dict[x].orig); pt_dict[x].d = 0;
        pt_dict[x].orig = malloc(n * 4);
        if (pt_dict[x].orig) {
            for (uint32_t i = 0; i < n; i++) pt_dict[x].orig[i] = RD32(t + 12 * i + 4);
            pt_dict[x].d = d; pt_dict[x].t = t; pt_dict[x].n = n;
            uint32_t k = pt_apply(x);
            if (pt_n) diag("textos", "%s: %u de %u textos trocados", rt_texts_on() ? "português" : "idioma original", k, n);
        }
    }
    pthread_mutex_unlock(&pt_mu);
}
/* fim da prova: "Tempo esgotado!" vira outro texto quando foi o jogador que saiu */
void rt_end_text(int quit) {
    pthread_mutex_lock(&pt_mu);
    if (pr_buf) snprintf((char *)M + pr_buf + 2 * PR_LEN, PR_LEN, "%s", pt_n && rt_texts_on() ? "  Fim do passeio!" : "  Ride over!");   /* os espaços tiram a primeira letra de baixo do relógio */
    for (int x = 0; pr_buf && x < NDICT; x++) {
        if (!pt_dict[x].d || !pt_alive(x)) continue;
        for (uint32_t i = 0, t = pt_dict[x].t; i < pt_dict[x].n; i++) {
            uint32_t h = RD32(t + 12 * i), o = pt_dict[x].orig[i];
            if (!o || (h != 0x7b636dd0 && h != 0xe76717c5)) continue;
            uint32_t s = quit ? pr_buf + 2 * PR_LEN : pt_pick(h);
            WR32(t + 12 * i + 4, s ? s : o);
        }
    }
    pthread_mutex_unlock(&pt_mu);
}
/* menu lateral, com o jogo congelado: troca o idioma dos textos já carregados.
   Uma tela aberta só muda quando o jogo escreve o texto de novo. */
void rt_texts_set(int on) {
    pthread_mutex_lock(&pt_mu);
    int m = 0; uint32_t k = 0;
    pt_want = on != 0;
    rt_prompt_refresh();
    for (int i = 0; i < NDICT; i++) if (pt_dict[i].d && pt_alive(i)) { k += pt_apply(i); m++; }
    pthread_mutex_unlock(&pt_mu);
    diag("textos", "trocado com o jogo aberto: %s (%d dicionários, %u textos)", on ? "português" : "idioma original", m, k);
}
