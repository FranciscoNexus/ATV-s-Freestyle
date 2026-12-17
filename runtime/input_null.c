/* DirectInput 8 e XInput provisórios: teclado e mouse sem teclas apertadas,
   nenhum controle conectado. A entrada real (toque/gamepad via SDL) vem depois. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"

typedef struct { const char *name; ImpFn fn; uint32_t nargs; } Method;

static void m_ok(CPU *c) { RET_STD(imp_cur_data(), 0); }
static void m_qi(CPU *c) { if (ARG(2)) WR32(ARG(2), 0); RET_STD(3, 0x80004002u); }
static void m_addref(CPU *c) { uint32_t r = RD32(ARG(0) + 4) + 1; WR32(ARG(0) + 4, r); RET_STD(1, r); }
static void m_release(CPU *c) { uint32_t r = RD32(ARG(0) + 4); if (r) r--; WR32(ARG(0) + 4, r); RET_STD(1, r); }

static uint32_t build(const char *iface, const Method *ms, int n) {
    uint32_t v = rt_malloc(4u * (uint32_t)n);
    for (int i = 0; i < n; i++)
        WR32(v + 4u * (uint32_t)i, imp_register_host(iface, ms[i].name, ms[i].fn ? ms[i].fn : m_ok, ms[i].nargs));
    return v;
}
static uint32_t obj(uint32_t vt) { uint32_t o = rt_malloc(16); WR32(o, vt); WR32(o + 4, 1); WR32(o + 8, 0); WR32(o + 12, 0); return o; }

static uint32_t vt_di, vt_dev;

/* IDirectInputDevice8A */
/* teclado: estado vindo de pad_keyboard (input_pad.c), se estiver no build */
void pad_keyboard(uint8_t *keys) __attribute__((weak));
#include <time.h>
static uint32_t tick_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u); }
static uint8_t kb_prev[256];
static uint32_t kb_seq;
static int is_keyboard(uint32_t dev) { return RD32(dev + 8) == 1; }
static void dev_GetDeviceState(CPU *c) {
    { static int n; if (getenv("ATV_PAD_DEBUG") && n++ < 8) fprintf(stderr, "[pad] GetDeviceState kb=%d size=%u\n", is_keyboard(ARG(0)), ARG(1)); }
    memset(M + ARG(2), 0, ARG(1));
    if (ARG(1) == 256 && pad_keyboard) pad_keyboard(M + ARG(2));
    RET_STD(3, 0);
}
/* GetDeviceData(this, cbObjectData, rgdod, pdwInOut, flags): eventos de tecla
   gerados comparando com o estado anterior */
static void dev_GetDeviceData(CPU *c) {
    { static int n; if (getenv("ATV_PAD_DEBUG") && n++ < 8) fprintf(stderr, "[pad] GetDeviceData kb=%d sz=%u max=%u fl=%u\n", is_keyboard(ARG(0)), ARG(1), ARG(3) ? RD32(ARG(3)) : 0, ARG(4)); }
    uint32_t sz = ARG(1), out = ARG(2), pn = ARG(3), max = pn ? RD32(pn) : 0, n = 0;
    if (is_keyboard(ARG(0)) && pad_keyboard) {
        uint8_t now[256]; pad_keyboard(now);
        for (int k = 0; k < 256 && n < max; k++) {
            if (now[k] == kb_prev[k]) continue;
            if (out) {
                uint32_t e = out + n * sz;
                memset(M + e, 0, sz);
                WR32(e, (uint32_t)k); WR32(e + 4, now[k]); WR32(e + 8, tick_ms()); WR32(e + 12, ++kb_seq);
            }
            if (!(ARG(4) & 1)) kb_prev[k] = now[k]; /* DIGDD_PEEK não consome */
            n++;
        }
    }
    if (pn) WR32(pn, n);
    RET_STD(5, 0);
}
static void dev_GetCapabilities(CPU *c) { uint32_t p = ARG(1); uint32_t sz = RD32(p); memset(M + p + 4, 0, sz > 4 ? sz - 4 : 0); WR32(p + 4, 1); RET_STD(2, 0); }

static const Method M_DEV[] = {
    { "QueryInterface", m_qi, 3 }, { "AddRef", m_addref, 1 }, { "Release", m_release, 1 },
    { "GetCapabilities", dev_GetCapabilities, 2 }, { "EnumObjects", 0, 4 }, { "GetProperty", 0, 3 },
    { "SetProperty", 0, 3 }, { "Acquire", 0, 1 }, { "Unacquire", 0, 1 },
    { "GetDeviceState", dev_GetDeviceState, 3 }, { "GetDeviceData", dev_GetDeviceData, 5 },
    { "SetDataFormat", 0, 2 }, { "SetEventNotification", 0, 2 }, { "SetCooperativeLevel", 0, 3 },
    { "GetObjectInfo", 0, 4 }, { "GetDeviceInfo", 0, 2 }, { "RunControlPanel", 0, 3 }, { "Initialize", 0, 4 },
    { "CreateEffect", 0, 5 }, { "EnumEffects", 0, 4 }, { "GetEffectInfo", 0, 3 },
    { "GetForceFeedbackState", 0, 2 }, { "SendForceFeedbackCommand", 0, 2 },
    { "EnumCreatedEffectObjects", 0, 4 }, { "Escape", 0, 2 }, { "Poll", 0, 1 }, { "SendDeviceData", 0, 5 },
    { "EnumEffectsInFile", 0, 5 }, { "WriteEffectToFile", 0, 5 }, { "BuildActionMap", 0, 4 },
    { "SetActionMap", 0, 4 }, { "GetImageInfo", 0, 2 } };

/* IDirectInput8A */
/* GUID_SysKeyboard = {6F1D2B61-D5A0-11CF-BFC7-444553540000} */
static void di_CreateDevice(CPU *c) {
    if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] CreateDevice guid=%08x\n", ARG(1) ? RD32(ARG(1)) : 0);
    uint32_t o = obj(vt_dev);
    if (ARG(1) && RD32(ARG(1)) == 0x6F1D2B61u) WR32(o + 8, 1);
    WR32(ARG(2), o); RET_STD(4, 0);
}
static void di_EnumDevices(CPU *c) {
    if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] EnumDevices type=%u flags=%u\n", ARG(1), ARG(4)); RET_STD(5, 0); } /* nenhum joystick */
static const Method M_DI[] = {
    { "QueryInterface", m_qi, 3 }, { "AddRef", m_addref, 1 }, { "Release", m_release, 1 },
    { "CreateDevice", di_CreateDevice, 4 }, { "EnumDevices", di_EnumDevices, 5 }, { "GetDeviceStatus", 0, 2 },
    { "RunControlPanel", 0, 3 }, { "Initialize", 0, 3 }, { "FindDevice", 0, 4 },
    { "EnumDevicesBySemantics", 0, 6 }, { "ConfigureDevices", 0, 5 } };

void input_DirectInput8Create(CPU *c) {
    if (!vt_di) {
        vt_di = build("dinput8:IDirectInput8A", M_DI, (int)(sizeof M_DI / sizeof M_DI[0]));
        vt_dev = build("dinput8:IDirectInputDevice8A", M_DEV, (int)(sizeof M_DEV / sizeof M_DEV[0]));
    }
    WR32(ARG(3), obj(vt_di));
    RET_STD(5, 0);
}

/* XInputGetState/SetState/GetCapabilities: 2 ou 3 argumentos; nenhum controle */
void input_XInput2(CPU *c) { RET_STD(2, 1167); } /* ERROR_DEVICE_NOT_CONNECTED */
void input_XInput3(CPU *c) { RET_STD(3, 1167); }
