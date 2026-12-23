/* DirectInput 8 e XInput provisórios: teclado e mouse sem teclas apertadas,
   nenhum controle conectado. A entrada real (toque/gamepad via SDL) vem depois. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"

typedef struct { const char *name; ImpFn fn; uint32_t nargs; } Method;

static void m_ok(CPU *c) { RET_STD(imp_cur_data(c), 0); }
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
#define JOY_GUID_D1 0x41545631u /* "ATV1": guid do controle virtual */

/* IDirectInputDevice8A */
/* teclado: estado vindo de pad_keyboard (input_pad.c), se estiver no build */
void pad_keyboard(uint8_t *keys) __attribute__((weak));
#include <time.h>
static uint32_t tick_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u); }
static uint8_t kb_prev[256];
static uint32_t kb_seq;
static int is_keyboard(uint32_t dev) { return RD32(dev + 8) == 1; }
static int is_joy(uint32_t dev) { return RD32(dev + 8) == 2; }

/* ---- controle (joystick do DirectInput) ----
   objetos: eixos 0..4 = X Y Z Rx Ry; POV 0; botões 0..9 */
void pad_joy_state(int32_t *axes, int32_t *pov, uint8_t *btn) __attribute__((weak));
enum { JA_X, JA_Y, JA_Z, JA_RX, JA_RY, JA_N };
#define JOY_NBTN 10
typedef struct { uint32_t ofs; int kind; int idx; } JoyObj; /* kind 1 eixo, 2 botão, 3 POV */
static JoyObj joy_fmt[64]; static int joy_nfmt; static uint32_t joy_datasize;
static int32_t joy_min[JA_N], joy_max[JA_N];
static int axis_from_guid(uint32_t d1) {
    switch (d1) { case 0xA36D02E0u: return JA_X; case 0xA36D02E1u: return JA_Y; case 0xA36D02E2u: return JA_Z;
                  case 0xA36D02F4u: return JA_RX; case 0xA36D02F5u: return JA_RY; default: return -1; }
}
static void joy_reset_range(void) { for (int i = 0; i < JA_N; i++) { joy_min[i] = 0; joy_max[i] = 65535; } }
/* SetDataFormat(this, LPCDIDATAFORMAT): {dwSize, dwObjSize, dwFlags, dwDataSize, dwNumObjs, rgodf}
   DIOBJECTDATAFORMAT: {pguid, dwOfs, dwType, dwFlags} */
static void dev_SetDataFormat(CPU *c) {
    if (is_joy(ARG(0))) {
        uint32_t f = ARG(1), objsz = RD32(f + 4), n = RD32(f + 16), arr = RD32(f + 20);
        joy_datasize = RD32(f + 12); joy_nfmt = 0; joy_reset_range();
        int used_axis[JA_N] = { 0 }, next_btn = 0, next_pov = 0;
        for (uint32_t i = 0; i < n && joy_nfmt < 64; i++) {
            uint32_t o = arr + i * objsz, pg = RD32(o), ofs = RD32(o + 4), ty = RD32(o + 8);
            uint32_t inst = (ty >> 8) & 0xFFFF; int any = inst == 0xFFFF;
            uint32_t g = pg ? RD32(pg) : 0;
            JoyObj jo = { ofs, 0, -1 };
            if (g == 0xA36D02F0u || (!pg && (ty & 0x0C))) { /* botão */
                int b = any ? next_btn++ : (int)inst;
                if (b < JOY_NBTN) { jo.kind = 2; jo.idx = b; }
            } else if (g == 0xA36D02F2u || (!pg && (ty & 0x10))) { /* POV */
                int pv = any ? next_pov++ : (int)inst;
                if (pv == 0) { jo.kind = 3; jo.idx = 0; } else { jo.kind = 3; jo.idx = -1; }
            } else if (axis_from_guid(g) >= 0 || (!pg && (ty & 0x03))) {
                int a = axis_from_guid(g);
                if (a < 0) { a = any ? 0 : (int)inst; while (a < JA_N && used_axis[a]) a++; }
                if (a >= 0 && a < JA_N && !used_axis[a]) { used_axis[a] = 1; jo.kind = 1; jo.idx = a; }
            }
            if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] joy fmt ofs=%u guid=%08x type=%08x -> kind=%d idx=%d\n", ofs, g, ty, jo.kind, jo.idx);
            joy_fmt[joy_nfmt++] = jo;
        }
    }
    RET_STD(2, 0);
}
/* SetProperty(this, rguidProp, DIPROPHEADER*): DIPROP_RANGE = 4; how 0 = dispositivo, 1 = por offset */
static int joy_axis_at_ofs(uint32_t ofs) {
    for (int i = 0; i < joy_nfmt; i++) if (joy_fmt[i].kind == 1 && joy_fmt[i].ofs == ofs) return joy_fmt[i].idx;
    return -1;
}
static void dev_SetProperty(CPU *c) {
    uint32_t prop = ARG(1), h = ARG(2);
    if (is_joy(ARG(0)) && prop == 4 && h) {
        uint32_t obj = RD32(h + 8), how = RD32(h + 12);
        int32_t lo = (int32_t)RD32(h + 16), hi = (int32_t)RD32(h + 20);
        if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] joy range how=%u obj=%u %d..%d\n", how, obj, lo, hi);
        if (how == 0) for (int i = 0; i < JA_N; i++) { joy_min[i] = lo; joy_max[i] = hi; }
        else { int a = how == 1 ? joy_axis_at_ofs(obj) : (int)((obj >> 8) & 0xFFFF);
               if (how == 2) { /* DIPH_BYID: instância do eixo */ }
               if (a >= 0 && a < JA_N) { joy_min[a] = lo; joy_max[a] = hi; } }
    } else if (getenv("ATV_PAD_DEBUG") && is_joy(ARG(0))) fprintf(stderr, "[pad] joy SetProperty %u\n", prop);
    RET_STD(3, 0);
}
static void dev_GetProperty(CPU *c) {
    uint32_t prop = ARG(1), h = ARG(2);
    if (is_joy(ARG(0)) && prop == 4 && h) { WR32(h + 16, (uint32_t)joy_min[0]); WR32(h + 20, (uint32_t)joy_max[0]); RET_STD(3, 0); return; }
    RET_STD(3, is_joy(ARG(0)) ? 0x80070002u : 0); /* DIERR_OBJECTNOTFOUND */
}
static void joy_fill(uint32_t out, uint32_t size) {
    int32_t ax[JA_N] = { 32767, 32767, 32767, 32767, 32767 }; int32_t pov = -1; uint8_t btn[16] = { 0 };
    if (pad_joy_state) pad_joy_state(ax, &pov, btn);
    for (int i = 0; i < joy_nfmt; i++) {
        JoyObj *o = &joy_fmt[i];
        if (o->ofs + 4 > size && o->kind != 2) continue;
        if (o->kind == 1) {
            int64_t v = joy_min[o->idx] + ((int64_t)ax[o->idx] * ((int64_t)joy_max[o->idx] - joy_min[o->idx])) / 65535;
            WR32(out + o->ofs, (uint32_t)(int32_t)v);
        } else if (o->kind == 2 && o->ofs < size) WR8(out + o->ofs, btn[o->idx] ? 0x80 : 0);
        else if (o->kind == 3) WR32(out + o->ofs, o->idx == 0 ? (uint32_t)pov : 0xFFFFFFFFu);
    }
}
static void dev_GetDeviceState(CPU *c) {
    { static int n; if (getenv("ATV_PAD_DEBUG") && n++ < 8) fprintf(stderr, "[pad] GetDeviceState kind=%u size=%u\n", RD32(ARG(0) + 8), ARG(1)); }
    memset(M + ARG(2), 0, ARG(1));
    if (is_joy(ARG(0))) joy_fill(ARG(2), ARG(1));
    else if (ARG(1) == 256 && pad_keyboard) pad_keyboard(M + ARG(2));
    RET_STD(3, 0);
}
/* EnumObjects(this, cb, ref, flags): DIDEVICEOBJECTINSTANCEA (316 bytes) */
static void dev_EnumObjects(CPU *c) {
    uint32_t cb = ARG(1), ref = ARG(2), fl = ARG(3);
    if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] EnumObjects kind=%u flags=%08x\n", RD32(ARG(0) + 8), fl);
    if (is_joy(ARG(0)) && cb) {
        static const char *AXN[JA_N] = { "X Axis", "Y Axis", "Z Axis", "X Rotation", "Y Rotation" };
        static const uint32_t AXG[JA_N] = { 0xA36D02E0u, 0xA36D02E1u, 0xA36D02E2u, 0xA36D02F4u, 0xA36D02F5u };
        uint32_t d = rt_malloc(316);
        for (int k = 0; k < JA_N + 1 + JOY_NBTN; k++) {
            int isax = k < JA_N, ispov = k == JA_N, b = k - JA_N - 1;
            uint32_t type = isax ? (0x02u | ((uint32_t)k << 8)) : ispov ? 0x10u : (0x04u | ((uint32_t)b << 8));
            if (fl && !(fl & (type & 0x1F))) continue; /* DIDFT_AXIS 3, BUTTON 0xC, POV 0x10 */
            memset(M + d, 0, 316); WR32(d, 316);
            uint32_t g = isax ? AXG[k] : ispov ? 0xA36D02F2u : 0xA36D02F0u;
            WR32(d + 4, g); WR16(d + 8, 0xC9F3); WR16(d + 10, 0x11CF); memcpy(M + d + 12, "\xBF\xC7\x44\x45\x53\x54\x00\x00", 8);
            WR32(d + 20, isax ? 4u * (uint32_t)k : ispov ? 32 : 48u + (uint32_t)b); /* ofs em c_dfDIJoystick2 */
            WR32(d + 24, type);
            if (isax) WR32(d + 28, 0x100); /* DIDOI_ASPECTPOSITION */
            char name[32]; if (isax) snprintf(name, sizeof name, "%s", AXN[k]); else if (ispov) snprintf(name, sizeof name, "Hat Switch"); else snprintf(name, sizeof name, "Button %d", b);
            strcpy((char *)M + d + 32, name);
            uint32_t a[2] = { d, ref };
            if (!rt_guest_call(c, cb, 2, a)) break; /* DIENUM_STOP */
        }
    }
    RET_STD(4, 0);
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
static void dev_GetCapabilities(CPU *c) {
    uint32_t p = ARG(1); uint32_t sz = RD32(p); memset(M + p + 4, 0, sz > 4 ? sz - 4 : 0); WR32(p + 4, 1);
    if (is_joy(ARG(0)) && sz >= 24) { WR32(p + 4, 5); WR32(p + 8, 0x00010215u); WR32(p + 12, JA_N); WR32(p + 16, JOY_NBTN); WR32(p + 20, 1); }
    RET_STD(2, 0);
}

static const Method M_DEV[] = {
    { "QueryInterface", m_qi, 3 }, { "AddRef", m_addref, 1 }, { "Release", m_release, 1 },
    { "GetCapabilities", dev_GetCapabilities, 2 }, { "EnumObjects", dev_EnumObjects, 4 }, { "GetProperty", dev_GetProperty, 3 },
    { "SetProperty", dev_SetProperty, 3 }, { "Acquire", 0, 1 }, { "Unacquire", 0, 1 },
    { "GetDeviceState", dev_GetDeviceState, 3 }, { "GetDeviceData", dev_GetDeviceData, 5 },
    { "SetDataFormat", dev_SetDataFormat, 2 }, { "SetEventNotification", 0, 2 }, { "SetCooperativeLevel", 0, 3 },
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
    if (ARG(1) && RD32(ARG(1)) == JOY_GUID_D1) WR32(o + 8, 2);
    WR32(ARG(2), o); RET_STD(4, 0);
}
/* um controle "Xbox 360" do DirectInput: eixos X/Y (analógico esq.), Z (gatilhos
   juntos), Rx/Ry (analógico dir.), um POV (direcional) e 10 botões
   (A B X Y LB RB Back Start LS RS), como o driver do Windows o apresenta */
static void put_joy_guid(uint32_t p) { WR32(p, JOY_GUID_D1); WR16(p + 4, 0x5046); WR16(p + 6, 0x0001); memcpy(M + p + 8, "ATVSPAD0", 8); }
static void di_EnumDevices(CPU *c) {
    uint32_t type = ARG(1), cb = ARG(2), ref = ARG(3);
    if (getenv("ATV_PAD_DEBUG")) fprintf(stderr, "[pad] EnumDevices type=%u flags=%u\n", type, ARG(4));
    /* 0 = todos, 4 = DI8DEVCLASS_GAMECTRL, 0x14/0x15/0x18 = DI8DEVTYPE_JOYSTICK/GAMEPAD/DRIVING */
    int want = type == 0 || type == 4 || type == 0x14 || type == 0x15 || type == 0x18;
    if (want && cb && !getenv("ATV_NO_JOY")) {
        uint32_t d = rt_malloc(0x244);
        memset(M + d, 0, 0x244);
        WR32(d, 0x244);
        put_joy_guid(d + 4); put_joy_guid(d + 20);
        WR32(d + 36, 0x00010215u); /* DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8) | DIDEVTYPE_HID */
        strcpy((char *)M + d + 40, "Controller (XBOX 360 For Windows)");
        strcpy((char *)M + d + 300, "Controller (XBOX 360 For Windows)");
        WR16(d + 576, 1); WR16(d + 578, 5);
        uint32_t a[2] = { d, ref };
        rt_guest_call(c, cb, 2, a);
    }
    RET_STD(5, 0);
}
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
