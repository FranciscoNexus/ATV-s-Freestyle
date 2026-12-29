/* XInput: o jogo vê um controle de Xbox 360 no slot 0. Ele é alimentado por
   (1) um controle real via SDL, (2) o teclado e (3) um roteiro de testes em
   ATV_PAD="quadro:BOTOES:duração,..." (ex.: "2500:START:10,2700:A:10").
   No Android, o controle virtual na tela vai alimentar o mesmo estado. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>
#include "velocimetro.h"
#include "rt.h"
#include "lan.h"
#include "diag.h"

extern unsigned g_frame;

enum { B_UP = 0x1, B_DOWN = 0x2, B_LEFT = 0x4, B_RIGHT = 0x8, B_START = 0x10, B_BACK = 0x20,
       B_LTHUMB = 0x40, B_RTHUMB = 0x80, B_LB = 0x100, B_RB = 0x200,
       B_A = 0x1000, B_B = 0x2000, B_X = 0x4000, B_Y = 0x8000 };

static const struct { const char *n; uint16_t b; } NAMES[] = {
    { "UP", B_UP }, { "DOWN", B_DOWN }, { "LEFT", B_LEFT }, { "RIGHT", B_RIGHT },
    { "START", B_START }, { "BACK", B_BACK }, { "LB", B_LB }, { "RB", B_RB },
    { "A", B_A }, { "B", B_B }, { "X", B_X }, { "Y", B_Y } };

struct KeyMapEnt { SDL_Scancode s; uint8_t dik; };
static uint8_t dik_from_name(const char *name);
typedef struct { unsigned frame, dur; uint16_t buttons; uint8_t lt, rt; uint8_t keys[4]; int nkeys; int allkeys; int joyonly; int lx, ly; } Step;
static Step steps[256];
static int nsteps = -1;

static void parse_script(void) {
    nsteps = 0;
    const char *s = getenv("ATV_PAD");
    if (!s) return;
    char buf[4096], *outer = NULL; snprintf(buf, sizeof buf, "%s", s);
    for (char *tok = strtok_r(buf, ",", &outer); tok && nsteps < 256; tok = strtok_r(NULL, ",", &outer)) {
        Step st; memset(&st, 0, sizeof st); st.dur = 6;
        char names[256] = "";
        if (sscanf(tok, "%u:%255[^:]:%u", &st.frame, names, &st.dur) < 2) continue;
        char *save = NULL;
        for (char *m = strtok_r(names, "+", &save); m; m = strtok_r(NULL, "+", &save)) {
            if (!strcmp(m, "RT")) st.rt = 255;
            if (!strcmp(m, "JOY")) st.joyonly = 1; /* teste: só o controle, sem teclado */
            if (!strcmp(m, "SL")) st.lx = -32768;
            if (!strcmp(m, "SR")) st.lx = 32767;
            if (!strcmp(m, "SU")) st.ly = -32768;
            if (!strcmp(m, "SD")) st.ly = 32767;
            if (!strcmp(m, "ALLKEYS")) st.allkeys = 1; /* teste: todas as teclas menos Esc/Enter/Tab/F1-F4 */
            else if (!strcmp(m, "LT")) st.lt = 255;
            for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
                if (!strcmp(m, NAMES[i].n)) st.buttons |= NAMES[i].b;
            /* K_<tecla>: uma tecla do teclado pelo nome do SDL (ex.: K_W, K_Space) */
            if (!strncmp(m, "K_", 2) && st.nkeys < 4) {
                uint8_t d = dik_from_name(m + 2);
                if (d) st.keys[st.nkeys++] = d;
            }
        }
        steps[nsteps++] = st;
    }
}

static SDL_GameController *pad;
/* 1 = quadros de redesenho com o menu lateral aberto: o controle está mexendo
   no menu, então o jogo não pode ver nada apertado */
extern volatile int g_menu_step __attribute__((weak));
int rt_photo_on(void) __attribute__((weak));
/* menu lateral aberto ou modo foto: nada do controle vai para o jogo */
static int menu_step(void) { return (&g_menu_step && g_menu_step) || (rt_photo_on && rt_photo_on()); }

/* controle de toque (app Android, TouchControls.java): botões no formato
   XInput (B_*), analógico esquerdo no sentido do SDL (y para baixo positivo)
   e gatilhos 0..255. B_START no toque é o botão de pausa (tecla Esc). */
static volatile int t_btn, t_lx, t_ly, t_lt, t_rt, t_rx, t_ry;

/* 1 = a pessoa está apertando o acelerador: dedo no pedal da tela (B_GAS, que o AUTO ligado
   sozinho não liga) ou gatilho do controle */
#define B_GAS 0x10000
int rt_gas_held(void) {
    if (menu_step()) return 0;
    return (t_btn & B_GAS) || (pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 9800);
}

/* 1 = o piloto está caído, voltando a pé ou subindo no quadriciclo: o acelerador (também o AUTO) e
   o nitro não chegam ao jogo (andar.h) */
int rt_gas_block(void) __attribute__((weak));
static void gas_block(uint16_t *btn, int *rt) { if (rt_gas_block && rt_gas_block()) { *rt = 0; *btn &= (uint16_t)~0x4000; } }

/* Enter que confirma o texto digitado no teclado do celular (o texto em si
   vai como WM_CHAR, ver nativeType) */
typedef struct { uint8_t dik, shift; } TKey;
static TKey t_q[300]; static volatile int t_qn, t_qi, t_enter_wait; static double t_qt0;
int rt_message_pending(void) __attribute__((weak));
static int rt_message_pending_w(void) { return rt_message_pending ? rt_message_pending() : 0; }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
/* estado das teclas do texto neste instante (cada tecla: 40 ms apertada, 30 ms solta) */
static void type_keys(uint8_t *keys) {
    if (t_enter_wait) {
        if (rt_message_pending_w()) return;
        t_enter_wait = 0; t_qt0 = now_s() + 0.15; t_qi = 0; t_qn = 1;
    }
    if (t_qi >= t_qn || now_s() < t_qt0) return;
    double el = now_s() - t_qt0; int i = (int)(el / 0.070);
    if (i >= t_qn) { t_qi = t_qn; return; }
    if (el - i * 0.070 < 0.040) { keys[t_q[i].dik] = 0x80; if (t_q[i].shift) keys[0x2A] = 0x80; }
}
/* com uma caixa de texto aberta o jogo só sai dela pelos caracteres Enter
   (13, confirma) e Esc (27, cancela): o A e o B do toque ou do controle viram
   esses caracteres */
int rt_text_active(void) __attribute__((weak));
void rt_post_message(uint32_t msg, uint32_t wp, uint32_t lp) __attribute__((weak));
static void text_enter_edge(int src, int btn) {
    static int prev[2];
    int now = btn & (B_A | B_B), edge = now & ~prev[src];
    prev[src] = now;
    if (!edge || !rt_text_active || !rt_post_message || !rt_text_active()) return;
    if (edge & B_A) rt_post_message(0x102, 13, 1);        /* confirma */
    else if (edge & B_B) rt_post_message(0x102, 27, 1);   /* cancela */
}
#ifdef __ANDROID__
#include <jni.h>
JNIEXPORT void JNICALL Java_com_atvsfreestyle_TouchControls_nativeTouch(JNIEnv *e, jclass c,
        jint btn, jint lx, jint ly, jint lt, jint rt, jint rx, jint ry) {
    (void)e; (void)c;
    text_enter_edge(1, btn);
    t_btn = btn; t_lx = lx; t_ly = ly; t_lt = lt; t_rt = rt; t_rx = rx; t_ry = ry;
}
int rt_text_active(void);
int rt_text_get(char *out, int n);
/* o texto vai como WM_CHAR pela fila de mensagens da janela (o WndProc do
   jogo entrega à caixa de texto ativa); quando a fila esvazia, um Enter pelo
   teclado do DirectInput confirma a tela */
JNIEXPORT void JNICALL Java_com_atvsfreestyle_TouchControls_nativeType(JNIEnv *e, jclass c, jstring js) {
    (void)c;
    /* a caixa abre com o nome atual já escrito: apaga (caractere 8) antes de digitar */
    char cur[72]; int have = rt_text_get(cur, sizeof cur);
    for (int i = 0; i < have; i++) rt_post_message(0x102, 8, 1);
    diag("texto", "nome trocado: %d letra(s) apagadas", have);
    const char *s = (*e)->GetStringUTFChars(e, js, NULL);
    const unsigned char *p = (const unsigned char *)s;
    while (p && *p) {
        uint32_t cp = *p++;
        if (cp >= 0xC0 && cp < 0xE0 && (*p & 0xC0) == 0x80) cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
        else if (cp >= 0x80) { while ((*p & 0xC0) == 0x80) p++; continue; }   /* fora do Latin-1 */
        if (cp < 0x20 || cp > 0xFF) continue;
        rt_post_message(0x102, cp, 1);
    }
    (*e)->ReleaseStringUTFChars(e, js, s);
    rt_post_message(0x102, 13, 1);   /* Enter: a caixa de texto do jogo só fecha com o caractere 13 */
}
/* o que já está escrito na caixa de texto do jogo */
JNIEXPORT jstring JNICALL Java_com_atvsfreestyle_TouchControls_nativeTextGet(JNIEnv *e, jclass c) {
    (void)c;
    char cur[72]; rt_text_get(cur, sizeof cur);
    char u[160]; int k = 0;   /* Latin-1 -> UTF-8 */
    for (const unsigned char *q = (unsigned char *)cur; *q; q++)
        if (*q < 0x80) u[k++] = (char)*q; else { u[k++] = (char)(0xC0 | *q >> 6); u[k++] = (char)(0x80 | (*q & 0x3F)); }
    u[k] = 0;
    return (*e)->NewStringUTF(e, u);
}
/* botões que o rodapé da tela do jogo mostra (B_A | B_B | B_X | B_Y) */
int rt_menu_buttons(void);
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeMenuButtons(JNIEnv *e, jclass c) { (void)e; (void)c; return rt_menu_buttons(); }
/* 1 = barra de adrenalina cheia, manobra especial disponível */
int rt_special_ready(void);
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeSpecialReady(JNIEnv *e, jclass c) { (void)e; (void)c; return rt_special_ready(); }
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeTextActive(JNIEnv *e, jclass c) {
    (void)e; (void)c; return rt_text_active();
}
/* 1 = corrida em andamento (layout de corrida), 0 = menus, pausa ou corrida encerrada */
int rt_race_state(void);
int rt_race_paused(void);
int rt_tutorial_wait(void);
int rt_race_state_raw(void);
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeRaceState(JNIEnv *e, jclass c) {
    (void)e; (void)c; 
    /* apresentação da pista e do piloto (0 a 2): botões de menu, porque o A pula o vídeo */
    return rt_race_state() && rt_race_state_raw() > 2 && !rt_race_paused() && !rt_tutorial_wait();
}
/* rede local: nomes no rodapé e aviso de quem saiu (lan.c; desenho em LanView.java) */
JNIEXPORT jstring JNICALL Java_com_atvsfreestyle_LanView_nativeOverlay(JNIEnv *e, jclass c, jboolean names, jboolean msg) {
    (void)c; char b[1024];
    return lan_overlay(b, sizeof b, names, msg) ? (*e)->NewStringUTF(e, b) : NULL;
}
/* velocímetro (velocimetro.c; desenho em SpeedView.java) */
JNIEXPORT jboolean JNICALL Java_com_atvsfreestyle_SpeedView_nativeSpeed(JNIEnv *e, jclass c, jfloatArray out) {
    (void)c; float v[5];
    if (!rt_speed_read(v)) return 0;
    (*e)->SetFloatArrayRegion(e, out, 0, 5, v);
    return 1;
}
/* modo foto (overrides.c): dx e dy em alturas de tela */
void rt_photo_set(int on);
void rt_photo_drag(float dx, float dy);
void rt_photo_zoom(float lnk);
int rt_ui_screen(void);
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_UpdateView_nativeScreen(JNIEnv *e, jclass c) { (void)e; (void)c; return rt_ui_screen(); }
int rt_photo_state(void);
JNIEXPORT void JNICALL Java_com_atvsfreestyle_PhotoMode_nativePhoto(JNIEnv *e, jclass c, jboolean on) { (void)e; (void)c; rt_photo_set(on); }
JNIEXPORT void JNICALL Java_com_atvsfreestyle_PhotoMode_nativePhotoDrag(JNIEnv *e, jclass c, jfloat dx, jfloat dy) { (void)e; (void)c; rt_photo_drag(dx, dy); }
JNIEXPORT void JNICALL Java_com_atvsfreestyle_PhotoMode_nativePhotoZoom(JNIEnv *e, jclass c, jfloat k) { (void)e; (void)c; rt_photo_zoom(k); }
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_PhotoMode_nativePhotoState(JNIEnv *e, jclass c) { (void)e; (void)c; return rt_photo_state(); }
int rt_skip_prompt(void);
int rt_video_now(void);
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeVideo(JNIEnv *e, jclass c) { (void)e; (void)c; return rt_video_now(); }
JNIEXPORT jint JNICALL Java_com_atvsfreestyle_TouchControls_nativeSkipPrompt(JNIEnv *e, jclass c) {
    (void)e; (void)c; return rt_skip_prompt();
}
#endif
static int absmax(int a, int b) { return (b < 0 ? -b : b) > (a < 0 ? -a : a) ? b : a; }

static int16_t clamp16(int v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

/* controle em uso: abre o primeiro que aparecer, larga o que foi desligado */
static SDL_GameController *pad_open(void) {
    if (pad && !SDL_GameControllerGetAttached(pad)) { SDL_GameControllerClose(pad); pad = NULL; }
    if (!pad) for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i))) break;
    return pad;
}
/* soma o controle ao que já veio do roteiro; eixos como no SDL (Y cresce para baixo). 0 = sem controle */
static int pad_read(uint16_t *btn, int *lx, int *ly, int *rx, int *ry, int *lt, int *rt) {
    static const struct { SDL_GameControllerButton s; uint16_t b; } MAP[] = {
        { SDL_CONTROLLER_BUTTON_DPAD_UP, B_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, B_DOWN },
        { SDL_CONTROLLER_BUTTON_DPAD_LEFT, B_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, B_RIGHT },
        { SDL_CONTROLLER_BUTTON_START, B_START }, { SDL_CONTROLLER_BUTTON_BACK, B_BACK },
        { SDL_CONTROLLER_BUTTON_LEFTSTICK, B_LTHUMB }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, B_RTHUMB },
        { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, B_LB }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, B_RB },
        { SDL_CONTROLLER_BUTTON_A, B_A }, { SDL_CONTROLLER_BUTTON_B, B_B },
        { SDL_CONTROLLER_BUTTON_X, B_X }, { SDL_CONTROLLER_BUTTON_Y, B_Y } };
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER) || !pad_open()) return 0;
    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++)
        if (SDL_GameControllerGetButton(pad, MAP[i].s)) *btn |= MAP[i].b;
    *lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    *ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    *rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
    *ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
    int a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7; if (a > *lt) *lt = a;
    a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7; if (a > *rt) *rt = a;
    return 1;
}

/* Vídeo que pode ser pulado: o jogo só aceita o A (e o Esc do teclado), mas o
   aviso mostra o botão de voltar. Enquanto o vídeo passa, o B faz o papel do A
   e o A não faz nada. Depois, os dois só voltam a valer quando forem soltos,
   para o mesmo toque não mexer no menu que aparece atrás. */
int rt_skip_video(void) __attribute__((weak));
int rt_video_now(void) __attribute__((weak));
static uint16_t skip_btn(uint16_t b) {
    static int hold;
    int on = rt_skip_video && rt_skip_video();
    if (!on && rt_video_now && rt_video_now() == 3) { hold = 1; return b & B_B ? (uint16_t)((b & ~B_B) | B_A) : b; }   /* abertura: o B também pula */
    if (on) hold = 1;
    if (!hold) return b;
    int back = b & B_B;
    if (!on && !(b & (B_A | B_B))) hold = 0;
    b &= (uint16_t)~(B_A | B_B);
    return on && back ? b | B_A : b;
}

/* XINPUT_STATE: DWORD pacote; WORD botões; BYTE LT, RT; SHORT LX, LY, RX, RY */
static void fill_state(uint32_t p) {
    static uint32_t packet;
    uint16_t btn = 0; int lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
    if (nsteps < 0) parse_script();
    for (int i = 0; i < nsteps; i++)
        if (g_frame >= steps[i].frame && g_frame < steps[i].frame + steps[i].dur) {
            btn |= steps[i].buttons;
            if (steps[i].lt) lt = steps[i].lt;
            if (steps[i].rt) rt = steps[i].rt;
        }
    if (pad_read(&btn, &lx, &ly, &rx, &ry, &lt, &rt)) { ly = -ly; ry = -ry; }   /* no XInput o Y cresce para cima */
    if (SDL_WasInit(SDL_INIT_VIDEO)) {
        const Uint8 *k = SDL_GetKeyboardState(NULL);
        if (k[SDL_SCANCODE_UP]) ly = 32767;
        if (k[SDL_SCANCODE_DOWN]) ly = -32768;
        if (k[SDL_SCANCODE_LEFT]) lx = -32768;
        if (k[SDL_SCANCODE_RIGHT]) lx = 32767;
        if (k[SDL_SCANCODE_UP]) btn |= B_UP;
        if (k[SDL_SCANCODE_DOWN]) btn |= B_DOWN;
        if (k[SDL_SCANCODE_LEFT]) btn |= B_LEFT;
        if (k[SDL_SCANCODE_RIGHT]) btn |= B_RIGHT;
        if (k[SDL_SCANCODE_RETURN]) btn |= B_START | B_A;
        if (k[SDL_SCANCODE_ESCAPE]) btn |= B_BACK | B_B;
        if (k[SDL_SCANCODE_SPACE]) btn |= B_A;
        if (k[SDL_SCANCODE_W]) rt = 255;
        if (k[SDL_SCANCODE_S]) lt = 255;
        if (k[SDL_SCANCODE_LSHIFT]) btn |= B_X;
        if (k[SDL_SCANCODE_Q]) btn |= B_LB;
        if (k[SDL_SCANCODE_E]) btn |= B_RB;
    }
    text_enter_edge(0, btn);
    { int tb = t_btn & ~B_START;
      btn |= (uint16_t)tb;
      lx = absmax(lx, t_lx); ly = absmax(ly, -t_ly);
      rx = absmax(rx, t_rx); ry = absmax(ry, -t_ry);
      if (t_lt > lt) lt = t_lt;
      if (t_rt > rt) rt = t_rt; }
    btn = skip_btn(btn);
    if (menu_step()) { btn = 0; lt = rt = 0; lx = ly = rx = ry = 0; }
    gas_block(&btn, &rt);
    WR32(p, ++packet);
    WR16(p + 4, btn); WR8(p + 6, (uint8_t)lt); WR8(p + 7, (uint8_t)rt);
    WR16(p + 8, (uint16_t)clamp16(lx)); WR16(p + 10, (uint16_t)clamp16(ly));
    WR16(p + 12, (uint16_t)clamp16(rx)); WR16(p + 14, (uint16_t)clamp16(ry));
}

void input_XInputGetState(CPU *c) {
    static int n; if (getenv("ATV_PAD_DEBUG") && n++ < 5) fprintf(stderr, "[pad] GetState(%u)\n", ARG(0));
    if (ARG(0) != 0) { RET_STD(2, 1167); return; }
    fill_state(ARG(1));
    RET_STD(2, 0);
}
void input_XInputSetState(CPU *c) {
    static int n; if (getenv("ATV_PAD_DEBUG") && n++ < 5) fprintf(stderr, "[pad] SetState(%u, %08x)\n", ARG(0), ARG(1));
 RET_STD(2, ARG(0) == 0 ? 0 : 1167); }
/* XINPUT_CAPABILITIES: BYTE tipo, subtipo; WORD flags; XINPUT_GAMEPAD; XINPUT_VIBRATION */
void input_XInputGetCapabilities(CPU *c) {
    if (ARG(0) != 0) { RET_STD(3, 1167); return; }
    uint32_t p = ARG(2);
    memset(M + p, 0, 20);
    WR8(p, 1); WR8(p + 1, 1); /* XINPUT_DEVTYPE_GAMEPAD, XINPUT_DEVSUBTYPE_GAMEPAD */
    WR16(p + 4, 0xF3FF); WR8(p + 6, 255); WR8(p + 7, 255);
    WR16(p + 8, 0xFFC0); WR16(p + 10, 0xFFC0); WR16(p + 12, 0xFFC0); WR16(p + 14, 0xFFC0);
    WR16(p + 16, 0xFFFF); WR16(p + 18, 0xFFFF);
    RET_STD(3, 0);
}

/* ---------- teclado do DirectInput (códigos DIK) ---------- */
static const struct KeyMapEnt KEYMAP[] = {
    { SDL_SCANCODE_ESCAPE, 0x01 }, { SDL_SCANCODE_1, 0x02 }, { SDL_SCANCODE_2, 0x03 }, { SDL_SCANCODE_3, 0x04 },
    { SDL_SCANCODE_4, 0x05 }, { SDL_SCANCODE_5, 0x06 }, { SDL_SCANCODE_6, 0x07 }, { SDL_SCANCODE_7, 0x08 },
    { SDL_SCANCODE_8, 0x09 }, { SDL_SCANCODE_9, 0x0A }, { SDL_SCANCODE_0, 0x0B }, { SDL_SCANCODE_BACKSPACE, 0x0E },
    { SDL_SCANCODE_TAB, 0x0F }, { SDL_SCANCODE_Q, 0x10 }, { SDL_SCANCODE_W, 0x11 }, { SDL_SCANCODE_E, 0x12 },
    { SDL_SCANCODE_R, 0x13 }, { SDL_SCANCODE_T, 0x14 }, { SDL_SCANCODE_Y, 0x15 }, { SDL_SCANCODE_U, 0x16 },
    { SDL_SCANCODE_I, 0x17 }, { SDL_SCANCODE_O, 0x18 }, { SDL_SCANCODE_P, 0x19 }, { SDL_SCANCODE_RETURN, 0x1C },
    { SDL_SCANCODE_LCTRL, 0x1D }, { SDL_SCANCODE_A, 0x1E }, { SDL_SCANCODE_S, 0x1F }, { SDL_SCANCODE_D, 0x20 },
    { SDL_SCANCODE_F, 0x21 }, { SDL_SCANCODE_G, 0x22 }, { SDL_SCANCODE_H, 0x23 }, { SDL_SCANCODE_J, 0x24 },
    { SDL_SCANCODE_K, 0x25 }, { SDL_SCANCODE_L, 0x26 }, { SDL_SCANCODE_LSHIFT, 0x2A }, { SDL_SCANCODE_Z, 0x2C },
    { SDL_SCANCODE_X, 0x2D }, { SDL_SCANCODE_C, 0x2E }, { SDL_SCANCODE_V, 0x2F }, { SDL_SCANCODE_B, 0x30 },
    { SDL_SCANCODE_N, 0x31 }, { SDL_SCANCODE_M, 0x32 }, { SDL_SCANCODE_RSHIFT, 0x36 }, { SDL_SCANCODE_LALT, 0x38 },
    { SDL_SCANCODE_SPACE, 0x39 }, { SDL_SCANCODE_F1, 0x3B }, { SDL_SCANCODE_F2, 0x3C }, { SDL_SCANCODE_F3, 0x3D },
    { SDL_SCANCODE_F4, 0x3E }, { SDL_SCANCODE_KP_ENTER, 0x9C }, { SDL_SCANCODE_RCTRL, 0x9D },
    { SDL_SCANCODE_UP, 0xC8 }, { SDL_SCANCODE_LEFT, 0xCB }, { SDL_SCANCODE_RIGHT, 0xCD }, { SDL_SCANCODE_DOWN, 0xD0 },
    { SDL_SCANCODE_HOME, 0xC7 }, { SDL_SCANCODE_END, 0xCF }, { SDL_SCANCODE_DELETE, 0xD3 },
    { SDL_SCANCODE_KP_8, 0x48 }, { SDL_SCANCODE_KP_4, 0x4B }, { SDL_SCANCODE_KP_6, 0x4D }, { SDL_SCANCODE_KP_2, 0x50 },
    { SDL_SCANCODE_KP_0, 0x52 }, { SDL_SCANCODE_F9, 0x43 }, { SDL_SCANCODE_F12, 0x58 } };

static uint8_t dik_from_name(const char *name) {
    SDL_Scancode sc = SDL_GetScancodeFromName(name);
    for (size_t i = 0; i < sizeof KEYMAP / sizeof KEYMAP[0]; i++)
        if (KEYMAP[i].s == sc) return KEYMAP[i].dik;
    return 0;
}
/* controle real -> teclas do PC (o jogo, por padrão, só ouve o teclado).
   Com o acelerador (R2) apertado o controle está em "modo corrida":
     A = manobra básica (1), B = intermediária (2), Y = avançada (3)
   Sem o R2 está em "modo menu": A = Enter, B = Esc, Y = F9, X = F12.
   Sempre: R2 = W, L2 = S, X = espaço (nitro) na corrida, L1 = variação (tecla A),
   R1 = manobra especial (Q), analógico esq./direcional = setas, analógico dir. =
   olhar (teclado numérico), L3 = preload (Ctrl), Select = Esc. Start congela. */
static void pad_real_keys(uint8_t *keys) {
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return;
    if (!pad_open()) return;
#define BT(x) SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_##x)
#define AX(x) SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_##x)
    /* Agora o jogo reconhece o controle como Xbox 360 e usa o mapeamento
       original dele (joystick do DirectInput + XInput nos menus). Do teclado
       emulado fica só a pausa (Esc). O mapeamento antigo, botão -> tecla,
       continua disponível com ATV_PAD_KEYS=1 ou ATV_NO_XPAD=1. */
    if (!getenv("ATV_PAD_KEYS") && !getenv("ATV_NO_XPAD")) {
#ifdef __ANDROID__
        if (BT(START)) keys[0x01] = 0x80;
#else
        if (BT(BACK)) keys[0x01] = 0x80;
#endif
        return;
    }
    const int T = 16000, TT = 8000;
    int rt = AX(TRIGGERRIGHT) > TT, lt = AX(TRIGGERLEFT) > TT;
    int lx = AX(LEFTX), ly = AX(LEFTY), rx = AX(RIGHTX), ry = AX(RIGHTY);
    static int race; /* modo corrida enquanto o R2 estiver apertado */
    race = rt;
    if (rt) keys[0x11] = 0x80;            /* W */
    if (lt) keys[0x1F] = 0x80;            /* S */
    if (BT(DPAD_UP) || ly < -T) keys[0xC8] = 0x80;
    if (BT(DPAD_DOWN) || ly > T) keys[0xD0] = 0x80;
    if (BT(DPAD_LEFT) || lx < -T) keys[0xCB] = 0x80;
    if (BT(DPAD_RIGHT) || lx > T) keys[0xCD] = 0x80;
    if (ry < -T) keys[0x48] = 0x80;
    if (ry > T) keys[0x50] = 0x80;
    if (rx < -T) keys[0x4B] = 0x80;
    if (rx > T) keys[0x4D] = 0x80;
    if (BT(RIGHTSTICK)) keys[0x52] = 0x80; /* olhar livre (Num 0) */
    if (BT(LEFTSTICK)) keys[0x1D] = 0x80;  /* preload (Ctrl) */
    if (BT(LEFTSHOULDER)) keys[0x1E] = 0x80;  /* variação (A) */
    if (BT(RIGHTSHOULDER)) keys[0x10] = 0x80; /* especial (Q) */
#ifdef __ANDROID__
    /* Start abre o menu de pausa do jogo (Esc); o Select fica com o app
       (congela e abre o menu lateral, tratado no Java) */
    if (BT(START)) keys[0x01] = 0x80;
#else
    if (BT(BACK)) keys[0x01] = 0x80;
#endif
    if (race) {
        if (BT(A)) keys[0x02] = 0x80;
        if (BT(B)) keys[0x03] = 0x80;
        if (BT(Y)) keys[0x04] = 0x80;
        if (BT(X)) keys[0x39] = 0x80;
    } else {
        if (BT(A)) keys[0x1C] = 0x80;
        if (BT(B)) keys[0x01] = 0x80;
        if (BT(Y)) keys[0x43] = 0x80;
        if (BT(X)) keys[0x58] = 0x80;
    }
#undef BT
#undef AX
}

/* estado atual das 256 teclas: teclado real + controle + roteiro (START/A = Enter, B = Esc, setas) */
void pad_keyboard(uint8_t *keys) {
    memset(keys, 0, 256);
    if (menu_step()) return;
    pad_real_keys(keys);
    if (t_btn & B_START) keys[0x01] = 0x80;  /* pausa do controle de toque */
    type_keys(keys);
    if (SDL_WasInit(SDL_INIT_VIDEO)) {
        const Uint8 *k = SDL_GetKeyboardState(NULL);
        for (size_t i = 0; i < sizeof KEYMAP / sizeof KEYMAP[0]; i++)
            if (k[KEYMAP[i].s]) keys[KEYMAP[i].dik] = 0x80;
    }
    if (nsteps < 0) parse_script();
    for (int i = 0; i < nsteps; i++)
        if (g_frame >= steps[i].frame && g_frame < steps[i].frame + steps[i].dur && !steps[i].joyonly) {
            uint16_t b = steps[i].buttons;
            if (b & (B_START | B_A)) keys[0x1C] = 0x80;
            if (b & (B_B | B_BACK)) keys[0x01] = 0x80;
            if (b & B_UP) keys[0xC8] = 0x80;
            if (b & B_DOWN) keys[0xD0] = 0x80;
            if (b & B_LEFT) keys[0xCB] = 0x80;
            if (b & B_RIGHT) keys[0xCD] = 0x80;
            for (int j = 0; j < steps[i].nkeys; j++) keys[steps[i].keys[j]] = 0x80;
            if (steps[i].allkeys)
                for (size_t k = 0; k < sizeof KEYMAP / sizeof KEYMAP[0]; k++) {
                    uint8_t d = KEYMAP[k].dik;
                    if (d != 0x01 && d != 0x1C && d != 0x9C && d != 0x0F && (d < 0x3B || d > 0x3E)) keys[d] = 0x80;
                }
        }
}

/* ---------- GetKeyboardState do Windows (códigos VK) ---------- */
void pad_vk_keyboard(uint8_t *vk) {
    uint8_t dik[256]; pad_keyboard(dik);
    static const struct { uint8_t dik, vk; } T[] = {
        { 0x01, 0x1B }, { 0x0E, 0x08 }, { 0x0F, 0x09 }, { 0x1C, 0x0D }, { 0x9C, 0x0D }, { 0x39, 0x20 },
        { 0x1D, 0x11 }, { 0x9D, 0x11 }, { 0x2A, 0x10 }, { 0x36, 0x10 }, { 0x38, 0x12 },
        { 0xCB, 0x25 }, { 0xC8, 0x26 }, { 0xCD, 0x27 }, { 0xD0, 0x28 }, { 0xC7, 0x24 }, { 0xCF, 0x23 }, { 0xD3, 0x2E },
        { 0x3B, 0x70 }, { 0x3C, 0x71 }, { 0x3D, 0x72 }, { 0x3E, 0x73 }, { 0x43, 0x78 }, { 0x58, 0x7B },
        { 0x48, 0x68 }, { 0x4B, 0x64 }, { 0x4D, 0x66 }, { 0x50, 0x62 }, { 0x52, 0x60 },
        { 0x02, '1' }, { 0x03, '2' }, { 0x04, '3' }, { 0x05, '4' }, { 0x06, '5' }, { 0x07, '6' }, { 0x08, '7' },
        { 0x09, '8' }, { 0x0A, '9' }, { 0x0B, '0' },
        { 0x10, 'Q' }, { 0x11, 'W' }, { 0x12, 'E' }, { 0x13, 'R' }, { 0x14, 'T' }, { 0x15, 'Y' }, { 0x16, 'U' },
        { 0x17, 'I' }, { 0x18, 'O' }, { 0x19, 'P' }, { 0x1E, 'A' }, { 0x1F, 'S' }, { 0x20, 'D' }, { 0x21, 'F' },
        { 0x22, 'G' }, { 0x23, 'H' }, { 0x24, 'J' }, { 0x25, 'K' }, { 0x26, 'L' }, { 0x2C, 'Z' }, { 0x2D, 'X' },
        { 0x2E, 'C' }, { 0x2F, 'V' }, { 0x30, 'B' }, { 0x31, 'N' }, { 0x32, 'M' } };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (dik[T[i].dik]) vk[T[i].vk] = 0x80;
    if (dik[0x2A]) vk[0xA0] = 0x80;
    if (dik[0x36]) vk[0xA1] = 0x80;
    if (dik[0x1D]) vk[0xA2] = 0x80;
}

/* ---------- joystick do DirectInput (controle "Xbox 360") ----------
   eixos 0..65535 (centro 32767): X/Y analógico esquerdo (Y para baixo = maior),
   Z = gatilhos (LT sobe, RT desce), Rx/Ry analógico direito; POV em centésimos
   de grau; botões A B X Y LB RB Back Start LS RS */
void pad_joy_state(int32_t *axes, int32_t *pov, uint8_t *btn) {
    { static int done; const char *e = getenv("ATV_BIND_DUMP");
      if (e && !done && g_frame >= (unsigned)atoi(e)) { done = 1;
        fprintf(stderr, "[bind] kb/joy0 tabelas:\n");
        static const uint32_t A[4][2] = { {0x980150, 0xc0}, {0x980210, 0x90}, {0x97fe50, 0xc0}, {0x9802a0, 0x90} };
        for (int t = 0; t < 4; t++) { fprintf(stderr, "[bind] %06x:", A[t][0]);
          for (uint32_t i = 0; i < A[t][1]; i += 4) fprintf(stderr, " %x", RD32(A[t][0] + i)); fprintf(stderr, "\n"); } } }
    uint16_t b = 0; int lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
    if (nsteps < 0) parse_script();
    for (int i = 0; i < nsteps; i++)
        if (g_frame >= steps[i].frame && g_frame < steps[i].frame + steps[i].dur) {
            b |= steps[i].buttons;
            if (steps[i].lt) lt = steps[i].lt;
            if (steps[i].rt) rt = steps[i].rt;
            if (steps[i].lx) lx = steps[i].lx;
            if (steps[i].ly) ly = steps[i].ly;
        }
    pad_read(&b, &lx, &ly, &rx, &ry, &lt, &rt);
    b |= (uint16_t)(t_btn & ~B_START);
    lx = absmax(lx, t_lx); ly = absmax(ly, t_ly);
    rx = absmax(rx, t_rx); ry = absmax(ry, t_ry);
    if (t_lt > lt) lt = t_lt;
    if (t_rt > rt) rt = t_rt;
    b = skip_btn(b);
    if (menu_step()) { b = 0; lx = ly = rx = ry = lt = rt = 0; }
    gas_block(&b, &rt);
    axes[0] = lx + 32768 > 65535 ? 65535 : lx + 32768;
    axes[1] = ly + 32768 > 65535 ? 65535 : ly + 32768;
    axes[3] = rx + 32768 > 65535 ? 65535 : rx + 32768;
    axes[4] = ry + 32768 > 65535 ? 65535 : ry + 32768;
    axes[2] = 32767 + (lt * 32768) / 255 - (rt * 32767) / 255;
    if (axes[2] > 65535) axes[2] = 65535;
    int u = !!(b & B_UP), d = !!(b & B_DOWN), l = !!(b & B_LEFT), r = !!(b & B_RIGHT);
    if (u && d) u = d = 0;
    if (l && r) l = r = 0;
    *pov = u ? (r ? 4500 : l ? 31500 : 0) : d ? (r ? 13500 : l ? 22500 : 18000) : r ? 9000 : l ? 27000 : -1;
    /* Start fica de fora: ele congela/descongela a tela (pad_start_held) */
    static const uint16_t ORDER[10] = { B_A, B_B, B_X, B_Y, B_LB, B_RB, B_BACK, 0, B_LTHUMB, B_RTHUMB };
    for (int i = 0; i < 10; i++) btn[i] = (b & ORDER[i]) ? 1 : 0;
}

/* Start do controle real (para congelar a tela) */
int pad_start_held(void) {
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return 0;
    SDL_GameControllerUpdate();
    if (!pad) for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i))) break;
    return pad && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
}
