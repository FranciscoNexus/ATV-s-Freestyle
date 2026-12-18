/* Funções do jogo/bibliotecas reescritas à mão.
   O recompilador gera a versão original com o sufixo _gen (lista OVERRIDES
   em recomp/gen.py) e todas as chamadas passam a vir para cá. */
#include <stdio.h>
#include <string.h>
#include "cpu.h"
#include "x86ops.h"
#include "diag.h"

void F_300aa45(CPU *c);
void F_300a970(CPU *c);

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
        uint32_t n = RD32(head);
        int cnt = 0;
        while (n != head) {
            if (!n || depth >= CG_MAX_DEPTH || ++cnt > CG_MAX_ITEMS || n == g) { cg_bad("grupos", g, n, depth); break; }
            cg_update(c, n, depth + 1);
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
void F_4ca5a0_gen(CPU *c);
void F_4ca5a0(CPU *c) {
    if (RD32(c->esp + 4) == 1 && !getenv("ATV_QUIT_NORMAL")) {
        diag("estado", "Quit confirmado no menu do jogo: saindo");
        fflush(NULL);
        _exit(0);
    }
    F_4ca5a0_gen(c);
}
