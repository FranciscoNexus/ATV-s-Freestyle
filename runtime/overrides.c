/* Funções do jogo/bibliotecas reescritas à mão.
   O recompilador gera a versão original com o sufixo _gen (lista OVERRIDES
   em recomp/gen.py) e todas as chamadas passam a vir para cá. */
#include <stdio.h>
#include <string.h>
#include "cpu.h"
#include "x86ops.h"
#include "diag.h"
#include "rt.h"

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
        diag("estado", "Quit confirmado no menu do jogo: saindo");
        fflush(NULL);
        /* Android: o Java tira o app dos recentes e mata o processo; se não
           acontecer em 2 s, sai daqui mesmo */
        if (android_quit_task && android_quit_task()) usleep(2000000);
        _exit(0);
    }
    F_4ca5a0_gen(c);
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
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
void F_4e17b0_gen(CPU *c);
void F_4e17b0(CPU *c) {
    uint32_t self = c->ecx;
    F_4e17b0_gen(c);
    if (!self) return;
    int st = (int)RD32(self + 8);
    if (st != g_race_st) diag("corrida", "estado da corrida: %d", st);
    g_race_st = st;
    g_race_t = mono();
    { extern volatile int rt_prof_tag; rt_prof_tag = st >= 3 && st <= 6; }   /* perfil: amostras da corrida */
}
int rt_race_state_raw(void) { return (g_race_st < 0 || mono() - g_race_t > 1.5) ? -1 : g_race_st; }
/* aviso "Press     to skip" na tela: dicionário inglês com o vão, corrida no
   estado 1 (apresentação) e um vídeo Bink aberto */
extern volatile int g_skip_gap;
int rt_bink_open(void);
int rt_skip_prompt(void) { return g_skip_gap && rt_race_state_raw() == 1 && rt_bink_open() > 0; }
int rt_race_state(void) {
    if (g_race_st < 0 || mono() - g_race_t > 1.5) return 0;
    return g_race_st == 7 || g_race_st == 8 ? 0 : 1;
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
static void ev_get_log(const char *who, uint32_t name, uint32_t mode, uint32_t res, uint32_t outp) {
    if (getenv("ATV_NO_SOMLOG")) return;
    char nm[96]; ev_name(name, nm, sizeof nm);
    char k[128]; snprintf(k, sizeof k, "ev:%s:%s", who, nm);
    static unsigned fails;
    if (res != 0) {
        if (fails < 40 || (fails & (fails - 1)) == 0)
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
void F_3210e40_gen(CPU *c);
void F_3210e40(CPU *c) {
    uint32_t h = RD32(c->esp + 4), ra = RD32(c->esp);
    F_3210e40_gen(c);
    if (c->eax != 0 && !getenv("ATV_NO_SOMLOG")) {
        static unsigned n;
        if (n < 40 || (n & (n - 1)) == 0)
            diag("som", "Event::start(handle 0x%08x) falhou: FMOD_RESULT %u, chamado de 0x%08x (vez %u)", h, c->eax, ra, n + 1);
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
    if ((vt == 0x03225b00u || vt < 0x03200000u || vt >= 0x03240000u) && !getenv("ATV_NO_EVCHECK")) {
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
void F_41ff60_gen(CPU *c);
void F_41ff60(CPU *c) {
    uint32_t self = c->ecx, i = RD32(c->esp + 4), fl = RD8(c->esp + 8);
    uint32_t mv = self ? RD32(self) : 0;
    F_41ff60_gen(c);
    static unsigned n;
    if (n++ < 200)
        diag("treino", "animação mostrada: %u (%s), flag %u, filme 0x%08x", i, train_anim_name(i), fl, mv);
}

/* "Liberar todas as pistas" (menu lateral, ATV_UNLOCK_ALL=1): liga as chaves
   de teste do próprio jogo "Profile/Unlockables/Unlock_Everything" (byte em
   0x8f7bd8) e "Unlock All Signature Tricks" (0x8f7bd0). O jogo só as consulta
   na hora de perguntar "está trancado?" (0x42b9b0, 0x42ba10, 0x42c1f0...): o
   que está trancado no save continua trancado no save, então desligar a
   opção volta tudo ao normal. Reposto a cada quadro porque o menu interno de
   testes do jogo (0x499030) também pode mexer nelas. */
void rt_unlock_tick(void) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("ATV_UNLOCK_ALL");
        on = e && *e == '1';
        if (on) diag("estado", "todas as pistas e manobras liberadas (opção do menu; o save não é alterado)");
    }
    if (!on) return;
    if (!RD8(0x8f7bd8)) WR8(0x8f7bd8, 1);
    if (!RD8(0x8f7bd0)) WR8(0x8f7bd0, 1);
}
