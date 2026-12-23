/* Direct3D 9 "nulo": aceita todas as chamadas do jogo sem desenhar nada.
   Serve para o código recompilado avançar além da inicialização gráfica
   enquanto a ponte real (Direct3D 9 -> Vulkan) não existe.

   Cada objeto COM vive na memória do convidado:
     +0 vtable   +4 refcount   +8 tipo   +12.. dados do objeto
   As entradas da vtable são thunks para funções do host. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "x86ops.h"

enum { T_D3D = 1, T_DEVICE, T_TEXTURE, T_CUBE, T_VOLUME, T_SURFACE, T_VB, T_IB, T_DECL,
       T_VS, T_PS, T_SB, T_QUERY, T_SWAP, T_BUFFER, T_COUNT };

/* campos de dados (a partir de +12) */
#define O_W 12
#define O_H 16
#define O_FMT 20
#define O_LEVELS 24
#define O_USAGE 28
#define O_POOL 32
#define O_LEN 36
#define O_LOCK 40   /* buffer de travamento no convidado */
#define O_LOCKSZ 44
#define O_SIZE 64

static uint32_t vtbl[T_COUNT];
static uint32_t g_device; /* o device único */

static uint32_t new_obj(int type) {
    uint32_t o = rt_malloc(O_SIZE);
    memset(M + o, 0, O_SIZE);
    WR32(o, vtbl[type]); WR32(o + 4, 1); WR32(o + 8, (uint32_t)type);
    return o;
}

/* ---------- métodos genéricos ---------- */
#define THIS ARG(0)
static void m_ok(CPU *c) { RET_STD(imp_cur_data(c), 0); }
static void m_zero(CPU *c) { RET_STD(imp_cur_data(c), 0); }
static void m_one(CPU *c) { RET_STD(imp_cur_data(c), 1); }
static void m_qi(CPU *c) { if (ARG(2)) WR32(ARG(2), 0); RET_STD(3, 0x80004002u); }
static void m_addref(CPU *c) { uint32_t r = RD32(THIS + 4) + 1; WR32(THIS + 4, r); RET_STD(1, r); }
static void m_release(CPU *c) {
    uint32_t r = RD32(THIS + 4); if (r) r--; WR32(THIS + 4, r);
    RET_STD(1, r);
}
static void m_getdevice(CPU *c) { if (ARG(1)) WR32(ARG(1), g_device); RET_STD(2, 0); }

static uint32_t bpp(uint32_t fmt) {
    switch (fmt) {
    case 20: return 24;                                   /* R8G8B8 */
    case 21: case 22: case 32: case 33: case 31: case 35: case 75: case 77: return 32;
    case 23: case 24: case 25: case 26: case 29: case 30: case 80: case 81: return 16;
    case 28: case 50: return 8;
    case 113: return 64;  /* A16B16G16R16F */
    case 114: return 32;  /* R32F */
    case 116: return 128; /* A32B32G32R32F */
    case 111: return 16;  /* R16F */
    case 112: return 32;  /* G16R16F */
    default: return 32;
    }
}
static int is_dxt(uint32_t fmt) {
    return fmt == 0x31545844 || fmt == 0x32545844 || fmt == 0x33545844 || fmt == 0x34545844 || fmt == 0x35545844;
}
static void level_dims(uint32_t o, uint32_t lvl, uint32_t *w, uint32_t *h) {
    *w = RD32(o + O_W) >> lvl; *h = RD32(o + O_H) >> lvl;
    if (!*w) *w = 1;
    if (!*h) *h = 1;
}
static uint32_t pitch_of(uint32_t fmt, uint32_t w) {
    if (is_dxt(fmt)) return ((w + 3) / 4) * (fmt == 0x31545844 ? 8 : 16);
    return w * bpp(fmt) / 8;
}
static uint32_t rows_of(uint32_t fmt, uint32_t h) { return is_dxt(fmt) ? (h + 3) / 4 : h; }

static uint32_t lock_buf(uint32_t o, uint32_t size) {
    if (RD32(o + O_LOCKSZ) < size) {
        if (RD32(o + O_LOCK)) rt_free(RD32(o + O_LOCK));
        WR32(o + O_LOCK, rt_malloc(size)); WR32(o + O_LOCKSZ, size);
    }
    return RD32(o + O_LOCK);
}

/* D3DSURFACE_DESC: Format, Type, Usage, Pool, MultiSampleType, MultiSampleQuality, Width, Height */
static void fill_surface_desc(uint32_t d, uint32_t o, uint32_t w, uint32_t h, uint32_t type) {
    WR32(d, RD32(o + O_FMT)); WR32(d + 4, type); WR32(d + 8, RD32(o + O_USAGE)); WR32(d + 12, RD32(o + O_POOL));
    WR32(d + 16, 0); WR32(d + 20, 0); WR32(d + 24, w); WR32(d + 28, h);
}
static uint32_t make_surface(uint32_t w, uint32_t h, uint32_t fmt, uint32_t usage, uint32_t pool) {
    uint32_t s = new_obj(T_SURFACE);
    WR32(s + O_W, w); WR32(s + O_H, h); WR32(s + O_FMT, fmt); WR32(s + O_USAGE, usage); WR32(s + O_POOL, pool);
    WR32(s + O_LEVELS, 1);
    return s;
}

/* ---------- IDirect3D9 ---------- */
static void d_GetAdapterCount(CPU *c) { RET_STD(1, 1); }
static void d_GetAdapterIdentifier(CPU *c) {
    uint32_t p = ARG(3); memset(M + p, 0, 1100);
    strcpy(STR(p), "atv.dll"); strcpy(STR(p + 512), "ATV's Freestyle Vulkan"); strcpy(STR(p + 1024), "\\\\.\\DISPLAY1");
    WR32(p + 1064, 0x10DE); WR32(p + 1068, 0x0402);
    RET_STD(4, 0);
}
static const uint32_t modes[][2] = { {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1920, 1080} };
static void d_GetAdapterModeCount(CPU *c) { RET_STD(3, sizeof modes / sizeof modes[0]); }
static void d_EnumAdapterModes(CPU *c) {
    uint32_t i = ARG(3), p = ARG(4);
    if (i >= sizeof modes / sizeof modes[0]) { RET_STD(5, 0x8876086Cu); return; }
    WR32(p, modes[i][0]); WR32(p + 4, modes[i][1]); WR32(p + 8, 60); WR32(p + 12, 22);
    RET_STD(5, 0);
}
static void d_GetAdapterDisplayMode(CPU *c) {
    uint32_t p = ARG(2); WR32(p, 1280); WR32(p + 4, 720); WR32(p + 8, 60); WR32(p + 12, 22);
    RET_STD(3, 0);
}
static void fill_caps(uint32_t p) {
    memset(M + p, 0, 304);
    for (uint32_t off = 8; off < 88; off += 4) WR32(p + off, 0xFFFFFFFFu);
    WR32(p + 0, 1);
    WR32(p + 88, 8192); WR32(p + 92, 8192); WR32(p + 96, 2048); WR32(p + 100, 8192); WR32(p + 104, 8192);
    WR32(p + 108, 16);
    float f = 1e10f; memcpy(M + p + 112, &f, 4);
    f = -1e8f; memcpy(M + p + 116, &f, 4); memcpy(M + p + 120, &f, 4);
    f = 1e8f; memcpy(M + p + 124, &f, 4); memcpy(M + p + 128, &f, 4);
    WR32(p + 136, 0xFFu); WR32(p + 140, 0x80008u); WR32(p + 144, 0xFFFFFFFFu);
    WR32(p + 148, 8); WR32(p + 152, 8); WR32(p + 156, 0xFFu); WR32(p + 160, 8); WR32(p + 164, 6);
    WR32(p + 168, 4); WR32(p + 172, 255);
    f = 256.0f; memcpy(M + p + 176, &f, 4);
    WR32(p + 180, 0xFFFFFF); WR32(p + 184, 0xFFFFFF); WR32(p + 188, 16); WR32(p + 192, 255);
    WR32(p + 196, 0xFFFE0300u); WR32(p + 200, 256); WR32(p + 204, 0xFFFF0300u);
    f = 65504.0f; memcpy(M + p + 208, &f, 4);
    WR32(p + 212, 0xFFu); WR32(p + 236, 0x3FFu); WR32(p + 240, 4); WR32(p + 244, 0xFFFFFFFFu);
    WR32(p + 248, 1); WR32(p + 252, 24); WR32(p + 256, 32); WR32(p + 260, 4);
    WR32(p + 264, 0x1F); WR32(p + 268, 24); WR32(p + 272, 32); WR32(p + 276, 4); WR32(p + 280, 512);
    WR32(p + 284, 0xFFFFFFFFu); WR32(p + 288, 65535); WR32(p + 292, 65535); WR32(p + 296, 32768); WR32(p + 300, 32768);
}
static void d_GetDeviceCaps(CPU *c) { fill_caps(ARG(3)); RET_STD(4, 0); }
static void d_GetAdapterMonitor(CPU *c) { RET_STD(2, 0x30001); }
static uint32_t g_pp[14];
static void d_CreateDevice(CPU *c) {
    memcpy(g_pp, M + ARG(5), sizeof g_pp);
    if (g_trace) fprintf(stderr, "[d3d] CreateDevice %ux%u fmt=%u janela=%u\n", g_pp[0], g_pp[1], g_pp[2], g_pp[8]);
    if (!g_pp[0]) { g_pp[0] = 1280; WR32(ARG(5), 1280); }
    if (!g_pp[1]) { g_pp[1] = 720; WR32(ARG(5) + 4, 720); }
    if (!g_device) g_device = new_obj(T_DEVICE);
    WR32(ARG(6), g_device);
    RET_STD(7, 0);
}

/* ---------- IDirect3DDevice9 ---------- */
static void v_TestCooperativeLevel(CPU *c) { RET_STD(1, 0); }
static void v_GetAvailableTextureMem(CPU *c) { RET_STD(1, 1024u << 20); }
static void v_GetDeviceCaps(CPU *c) { fill_caps(ARG(1)); RET_STD(2, 0); }
static void v_GetDisplayMode(CPU *c) {
    uint32_t p = ARG(2); WR32(p, g_pp[0]); WR32(p + 4, g_pp[1]); WR32(p + 8, 60); WR32(p + 12, 22);
    RET_STD(3, 0);
}
static void v_Reset(CPU *c) { memcpy(g_pp, M + ARG(1), sizeof g_pp); RET_STD(2, 0); }
static uint32_t frames;
static void v_Present(CPU *c) {
    frames++;
    if (g_trace && (frames < 5 || frames % 300 == 0)) fprintf(stderr, "[d3d] Present quadro %u\n", frames);
    RET_STD(5, 0);
}
static void v_GetBackBuffer(CPU *c) { WR32(ARG(4), make_surface(g_pp[0], g_pp[1], 22, 1, 0)); RET_STD(5, 0); }
/* nos métodos COM, ARG(0) é o "this" */
static void v_CreateTexture(CPU *c) {
    uint32_t t = new_obj(T_TEXTURE), lv = ARG(3);
    if (!lv) { uint32_t m = ARG(1) > ARG(2) ? ARG(1) : ARG(2); lv = 1; while (m > 1) { m >>= 1; lv++; } }
    WR32(t + O_W, ARG(1)); WR32(t + O_H, ARG(2)); WR32(t + O_LEVELS, lv); WR32(t + O_USAGE, ARG(4));
    WR32(t + O_FMT, ARG(5)); WR32(t + O_POOL, ARG(6));
    WR32(ARG(7), t);
    RET_STD(9, 0);
}
static void v_CreateVolumeTexture(CPU *c) {
    uint32_t t = new_obj(T_VOLUME);
    WR32(t + O_W, ARG(1)); WR32(t + O_H, ARG(2)); WR32(t + O_LEVELS, ARG(4) ? ARG(4) : 1); WR32(t + O_FMT, ARG(6));
    WR32(ARG(8), t);
    RET_STD(10, 0);
}
static void v_CreateCubeTexture(CPU *c) {
    uint32_t t = new_obj(T_CUBE), lv = ARG(2);
    if (!lv) { uint32_t m = ARG(1); lv = 1; while (m > 1) { m >>= 1; lv++; } }
    WR32(t + O_W, ARG(1)); WR32(t + O_H, ARG(1)); WR32(t + O_LEVELS, lv); WR32(t + O_USAGE, ARG(3));
    WR32(t + O_FMT, ARG(4)); WR32(t + O_POOL, ARG(5));
    WR32(ARG(6), t);
    RET_STD(8, 0);
}
static void v_CreateVertexBuffer(CPU *c) {
    uint32_t b = new_obj(T_VB);
    WR32(b + O_LEN, ARG(1)); WR32(b + O_USAGE, ARG(2)); WR32(b + O_FMT, ARG(3)); WR32(b + O_POOL, ARG(4));
    WR32(ARG(5), b);
    RET_STD(7, 0);
}
static void v_CreateIndexBuffer(CPU *c) {
    uint32_t b = new_obj(T_IB);
    WR32(b + O_LEN, ARG(1)); WR32(b + O_USAGE, ARG(2)); WR32(b + O_FMT, ARG(3)); WR32(b + O_POOL, ARG(4));
    WR32(ARG(5), b);
    RET_STD(7, 0);
}
static void v_CreateRenderTarget(CPU *c) { WR32(ARG(7), make_surface(ARG(1), ARG(2), ARG(3), 1, 0)); RET_STD(9, 0); }
static void v_CreateDepthStencilSurface(CPU *c) { WR32(ARG(7), make_surface(ARG(1), ARG(2), ARG(3), 2, 0)); RET_STD(9, 0); }
static void v_CreateOffscreenPlainSurface(CPU *c) { WR32(ARG(5), make_surface(ARG(1), ARG(2), ARG(3), 0, ARG(4))); RET_STD(7, 0); }
static void v_GetRenderTarget(CPU *c) { WR32(ARG(2), make_surface(g_pp[0], g_pp[1], 22, 1, 0)); RET_STD(3, 0); }
static void v_GetDepthStencilSurface(CPU *c) { WR32(ARG(1), make_surface(g_pp[0], g_pp[1], 75, 2, 0)); RET_STD(2, 0); }
static void v_CreateStateBlock(CPU *c) { WR32(ARG(2), new_obj(T_SB)); RET_STD(3, 0); }
static void v_EndStateBlock(CPU *c) { WR32(ARG(1), new_obj(T_SB)); RET_STD(2, 0); }
static void v_CreateVertexDeclaration(CPU *c) { WR32(ARG(2), new_obj(T_DECL)); RET_STD(3, 0); }
static void v_CreateVertexShader(CPU *c) { WR32(ARG(2), new_obj(T_VS)); RET_STD(3, 0); }
static void v_CreatePixelShader(CPU *c) { WR32(ARG(2), new_obj(T_PS)); RET_STD(3, 0); }
static void v_CreateQuery(CPU *c) {
    if (ARG(2)) { uint32_t q = new_obj(T_QUERY); WR32(q + O_FMT, ARG(1)); WR32(ARG(2), q); }
    RET_STD(3, 0);
}
static void v_GetSwapChain(CPU *c) { WR32(ARG(2), new_obj(T_SWAP)); RET_STD(3, 0); }
static void v_GetNumberOfSwapChains(CPU *c) { RET_STD(1, 1); }
static void v_GetViewport(CPU *c) {
    uint32_t p = ARG(1); WR32(p, 0); WR32(p + 4, 0); WR32(p + 8, g_pp[0]); WR32(p + 12, g_pp[1]);
    float z0 = 0, z1 = 1; memcpy(M + p + 16, &z0, 4); memcpy(M + p + 20, &z1, 4);
    RET_STD(2, 0);
}
static void v_ValidateDevice(CPU *c) { if (ARG(1)) WR32(ARG(1), 1); RET_STD(2, 0); }
static void v_GetCreationParameters(CPU *c) { uint32_t p = ARG(1); WR32(p, 0); WR32(p + 4, 1); WR32(p + 8, 0x00010010u); WR32(p + 12, 0x40); RET_STD(2, 0); }
static void v_GetObjOut1(CPU *c) { if (ARG(1)) WR32(ARG(1), 0); RET_STD(2, 0); } /* GetTexture etc. com 1 arg de saída */

/* ---------- texturas e superfícies ---------- */
static void t_GetLevelCount(CPU *c) { RET_STD(1, RD32(THIS + O_LEVELS)); }
static void t_GetLevelDesc(CPU *c) {
    uint32_t w, h; level_dims(THIS, ARG(1), &w, &h);
    fill_surface_desc(ARG(2), THIS, w, h, 1);
    RET_STD(3, 0);
}
static void t_GetSurfaceLevel(CPU *c) {
    uint32_t w, h; level_dims(THIS, ARG(1), &w, &h);
    WR32(ARG(2), make_surface(w, h, RD32(THIS + O_FMT), RD32(THIS + O_USAGE), RD32(THIS + O_POOL)));
    RET_STD(3, 0);
}
static void lock_rect(uint32_t o, uint32_t lvl, uint32_t out) {
    uint32_t w, h; level_dims(o, lvl, &w, &h);
    uint32_t fmt = RD32(o + O_FMT), pitch = pitch_of(fmt, w);
    WR32(out, pitch); WR32(out + 4, lock_buf(o, pitch * rows_of(fmt, h)));
}
static void t_LockRect(CPU *c) { lock_rect(THIS, ARG(1), ARG(2)); RET_STD(5, 0); }
static void t_UnlockRect(CPU *c) { RET_STD(2, 0); }
static void cube_GetLevelDesc(CPU *c) { uint32_t w, h; level_dims(THIS, ARG(1), &w, &h); fill_surface_desc(ARG(2), THIS, w, h, 1); RET_STD(3, 0); }
static void cube_GetCubeMapSurface(CPU *c) {
    uint32_t w, h; level_dims(THIS, ARG(2), &w, &h);
    WR32(ARG(3), make_surface(w, h, RD32(THIS + O_FMT), RD32(THIS + O_USAGE), RD32(THIS + O_POOL)));
    RET_STD(4, 0);
}
static void cube_LockRect(CPU *c) { lock_rect(THIS, ARG(2), ARG(3)); RET_STD(6, 0); }
static void s_GetDesc(CPU *c) { fill_surface_desc(ARG(1), THIS, RD32(THIS + O_W), RD32(THIS + O_H), 1); RET_STD(2, 0); }
static void s_LockRect(CPU *c) { lock_rect(THIS, 0, ARG(1)); RET_STD(4, 0); }
static void s_GetContainer(CPU *c) { if (ARG(2)) WR32(ARG(2), 0); RET_STD(3, 0x80004002u); }

/* ---------- buffers ---------- */
static void b_Lock(CPU *c) {
    uint32_t len = RD32(THIS + O_LEN), off = ARG(1);
    uint32_t buf = lock_buf(THIS, len ? len : 16);
    WR32(ARG(3), buf + (off < len ? off : 0));
    RET_STD(5, 0);
}
/* D3DVERTEXBUFFER_DESC / D3DINDEXBUFFER_DESC: Format, Type, Usage, Pool, Size, (FVF) */
static void b_GetDesc(CPU *c) {
    uint32_t d = ARG(1), vb = RD32(THIS + 8) == T_VB;
    WR32(d, vb ? 100 : RD32(THIS + O_FMT)); WR32(d + 4, vb ? 6 : 7); WR32(d + 8, RD32(THIS + O_USAGE));
    WR32(d + 12, RD32(THIS + O_POOL)); WR32(d + 16, RD32(THIS + O_LEN));
    if (vb) WR32(d + 20, RD32(THIS + O_FMT));
    RET_STD(2, 0);
}

/* ---------- consultas ---------- */
static void q_GetDataSize(CPU *c) { RET_STD(1, 4); }
static void q_GetData(CPU *c) {
    if (ARG(1) && ARG(2) >= 4) WR32(ARG(1), RD32(THIS + O_FMT) == 9 ? 100000 : 1);
    RET_STD(4, 0);
}

/* ---------- ID3DXBuffer ---------- */
static void buf_GetPointer(CPU *c) { RET_STD(1, RD32(THIS + O_LOCK)); }
static void buf_GetSize(CPU *c) { RET_STD(1, RD32(THIS + O_LEN)); }
static uint32_t make_buffer(const void *data, uint32_t n) {
    uint32_t b = new_obj(T_BUFFER), p = rt_malloc(n ? n : 4);
    if (data) memcpy(M + p, data, n); else memset(M + p, 0, n);
    WR32(b + O_LOCK, p); WR32(b + O_LEN, n);
    return b;
}

/* ---------- montagem das vtables ---------- */
typedef struct { const char *name; ImpFn fn; uint32_t nargs; } Method;

static uint32_t build_vtable(const char *iface, const Method *ms, int n) {
    uint32_t v = rt_malloc(4u * (uint32_t)n);
    for (int i = 0; i < n; i++) {
        ImpFn fn = ms[i].fn ? ms[i].fn : m_ok;
        WR32(v + 4u * (uint32_t)i, imp_register_host(iface, ms[i].name, fn, ms[i].nargs));
    }
    return v;
}
#define UNK { "QueryInterface", m_qi, 3 }, { "AddRef", m_addref, 1 }, { "Release", m_release, 1 }
#define RES { "GetDevice", m_getdevice, 2 }, { "SetPrivateData", 0, 5 }, { "GetPrivateData", 0, 4 }, \
    { "FreePrivateData", 0, 2 }, { "SetPriority", m_zero, 2 }, { "GetPriority", m_zero, 1 }, { "PreLoad", 0, 1 }, { "GetType", 0, 1 }
#define BASETEX { "SetLOD", m_zero, 2 }, { "GetLOD", m_zero, 1 }, { "GetLevelCount", t_GetLevelCount, 1 }, \
    { "SetAutoGenFilterType", 0, 2 }, { "GetAutoGenFilterType", m_zero, 1 }, { "GenerateMipSubLevels", 0, 1 }

static const Method M_D3D[] = { UNK,
    { "RegisterSoftwareDevice", 0, 2 }, { "GetAdapterCount", d_GetAdapterCount, 1 },
    { "GetAdapterIdentifier", d_GetAdapterIdentifier, 4 }, { "GetAdapterModeCount", d_GetAdapterModeCount, 3 },
    { "EnumAdapterModes", d_EnumAdapterModes, 5 }, { "GetAdapterDisplayMode", d_GetAdapterDisplayMode, 3 },
    { "CheckDeviceType", 0, 6 }, { "CheckDeviceFormat", 0, 7 }, { "CheckDeviceMultiSampleType", 0, 7 },
    { "CheckDepthStencilMatch", 0, 6 }, { "CheckDeviceFormatConversion", 0, 5 },
    { "GetDeviceCaps", d_GetDeviceCaps, 4 }, { "GetAdapterMonitor", d_GetAdapterMonitor, 2 },
    { "CreateDevice", d_CreateDevice, 7 } };

static const Method M_DEV[] = { UNK,
    { "TestCooperativeLevel", v_TestCooperativeLevel, 1 }, { "GetAvailableTextureMem", v_GetAvailableTextureMem, 1 },
    { "EvictManagedResources", 0, 1 }, { "GetDirect3D", 0, 2 }, { "GetDeviceCaps", v_GetDeviceCaps, 2 },
    { "GetDisplayMode", v_GetDisplayMode, 3 }, { "GetCreationParameters", v_GetCreationParameters, 2 },
    { "SetCursorProperties", 0, 4 }, { "SetCursorPosition", 0, 4 }, { "ShowCursor", m_zero, 2 },
    { "CreateAdditionalSwapChain", 0, 3 }, { "GetSwapChain", v_GetSwapChain, 3 },
    { "GetNumberOfSwapChains", v_GetNumberOfSwapChains, 1 }, { "Reset", v_Reset, 2 }, { "Present", v_Present, 5 },
    { "GetBackBuffer", v_GetBackBuffer, 5 }, { "GetRasterStatus", 0, 3 }, { "SetDialogBoxMode", 0, 2 },
    { "SetGammaRamp", 0, 4 }, { "GetGammaRamp", 0, 3 }, { "CreateTexture", v_CreateTexture, 9 },
    { "CreateVolumeTexture", v_CreateVolumeTexture, 10 }, { "CreateCubeTexture", v_CreateCubeTexture, 8 },
    { "CreateVertexBuffer", v_CreateVertexBuffer, 7 }, { "CreateIndexBuffer", v_CreateIndexBuffer, 7 },
    { "CreateRenderTarget", v_CreateRenderTarget, 9 }, { "CreateDepthStencilSurface", v_CreateDepthStencilSurface, 9 },
    { "UpdateSurface", 0, 5 }, { "UpdateTexture", 0, 3 }, { "GetRenderTargetData", 0, 3 },
    { "GetFrontBufferData", 0, 3 }, { "StretchRect", 0, 6 }, { "ColorFill", 0, 4 },
    { "CreateOffscreenPlainSurface", v_CreateOffscreenPlainSurface, 7 }, { "SetRenderTarget", 0, 3 },
    { "GetRenderTarget", v_GetRenderTarget, 3 }, { "SetDepthStencilSurface", 0, 2 },
    { "GetDepthStencilSurface", v_GetDepthStencilSurface, 2 }, { "BeginScene", 0, 1 }, { "EndScene", 0, 1 },
    { "Clear", 0, 7 }, { "SetTransform", 0, 3 }, { "GetTransform", 0, 3 }, { "MultiplyTransform", 0, 3 },
    { "SetViewport", 0, 2 }, { "GetViewport", v_GetViewport, 2 }, { "SetMaterial", 0, 2 }, { "GetMaterial", 0, 2 },
    { "SetLight", 0, 3 }, { "GetLight", 0, 3 }, { "LightEnable", 0, 3 }, { "GetLightEnable", 0, 3 },
    { "SetClipPlane", 0, 3 }, { "GetClipPlane", 0, 3 }, { "SetRenderState", 0, 3 }, { "GetRenderState", 0, 3 },
    { "CreateStateBlock", v_CreateStateBlock, 3 }, { "BeginStateBlock", 0, 1 }, { "EndStateBlock", v_EndStateBlock, 2 },
    { "SetClipStatus", 0, 2 }, { "GetClipStatus", 0, 2 }, { "GetTexture", 0, 3 }, { "SetTexture", 0, 3 },
    { "GetTextureStageState", 0, 4 }, { "SetTextureStageState", 0, 4 }, { "GetSamplerState", 0, 4 },
    { "SetSamplerState", 0, 4 }, { "ValidateDevice", v_ValidateDevice, 2 }, { "SetPaletteEntries", 0, 3 },
    { "GetPaletteEntries", 0, 3 }, { "SetCurrentTexturePalette", 0, 2 }, { "GetCurrentTexturePalette", 0, 2 },
    { "SetScissorRect", 0, 2 }, { "GetScissorRect", 0, 2 }, { "SetSoftwareVertexProcessing", 0, 2 },
    { "GetSoftwareVertexProcessing", m_zero, 1 }, { "SetNPatchMode", 0, 2 }, { "GetNPatchMode", m_zero, 1 },
    { "DrawPrimitive", 0, 4 }, { "DrawIndexedPrimitive", 0, 7 }, { "DrawPrimitiveUP", 0, 5 },
    { "DrawIndexedPrimitiveUP", 0, 9 }, { "ProcessVertices", 0, 7 },
    { "CreateVertexDeclaration", v_CreateVertexDeclaration, 3 }, { "SetVertexDeclaration", 0, 2 },
    { "GetVertexDeclaration", v_GetObjOut1, 2 }, { "SetFVF", 0, 2 }, { "GetFVF", v_GetObjOut1, 2 },
    { "CreateVertexShader", v_CreateVertexShader, 3 }, { "SetVertexShader", 0, 2 }, { "GetVertexShader", v_GetObjOut1, 2 },
    { "SetVertexShaderConstantF", 0, 4 }, { "GetVertexShaderConstantF", 0, 4 }, { "SetVertexShaderConstantI", 0, 4 },
    { "GetVertexShaderConstantI", 0, 4 }, { "SetVertexShaderConstantB", 0, 4 }, { "GetVertexShaderConstantB", 0, 4 },
    { "SetStreamSource", 0, 5 }, { "GetStreamSource", 0, 5 }, { "SetStreamSourceFreq", 0, 3 },
    { "GetStreamSourceFreq", 0, 3 }, { "SetIndices", 0, 2 }, { "GetIndices", v_GetObjOut1, 2 },
    { "CreatePixelShader", v_CreatePixelShader, 3 }, { "SetPixelShader", 0, 2 }, { "GetPixelShader", v_GetObjOut1, 2 },
    { "SetPixelShaderConstantF", 0, 4 }, { "GetPixelShaderConstantF", 0, 4 }, { "SetPixelShaderConstantI", 0, 4 },
    { "GetPixelShaderConstantI", 0, 4 }, { "SetPixelShaderConstantB", 0, 4 }, { "GetPixelShaderConstantB", 0, 4 },
    { "DrawRectPatch", 0, 4 }, { "DrawTriPatch", 0, 4 }, { "DeletePatch", 0, 2 }, { "CreateQuery", v_CreateQuery, 3 } };

static const Method M_TEX[] = { UNK, RES, BASETEX,
    { "GetLevelDesc", t_GetLevelDesc, 3 }, { "GetSurfaceLevel", t_GetSurfaceLevel, 3 },
    { "LockRect", t_LockRect, 5 }, { "UnlockRect", t_UnlockRect, 2 }, { "AddDirtyRect", 0, 2 } };
static const Method M_CUBE[] = { UNK, RES, BASETEX,
    { "GetLevelDesc", cube_GetLevelDesc, 3 }, { "GetCubeMapSurface", cube_GetCubeMapSurface, 4 },
    { "LockRect", cube_LockRect, 6 }, { "UnlockRect", 0, 3 }, { "AddDirtyRect", 0, 3 } };
static const Method M_VOL[] = { UNK, RES, BASETEX,
    { "GetLevelDesc", 0, 3 }, { "GetVolumeLevel", 0, 3 }, { "LockBox", 0, 5 }, { "UnlockBox", 0, 2 }, { "AddDirtyBox", 0, 2 } };
static const Method M_SURF[] = { UNK, RES,
    { "GetContainer", s_GetContainer, 3 }, { "GetDesc", s_GetDesc, 2 }, { "LockRect", s_LockRect, 4 },
    { "UnlockRect", 0, 1 }, { "GetDC", 0, 2 }, { "ReleaseDC", 0, 2 } };
static const Method M_BUF[] = { UNK, RES, { "Lock", b_Lock, 5 }, { "Unlock", 0, 1 }, { "GetDesc", b_GetDesc, 2 } };
static const Method M_DECL[] = { UNK, { "GetDevice", m_getdevice, 2 }, { "GetDeclaration", 0, 3 } };
static const Method M_SHADER[] = { UNK, { "GetDevice", m_getdevice, 2 }, { "GetFunction", 0, 3 } };
static const Method M_SB[] = { UNK, { "GetDevice", m_getdevice, 2 }, { "Capture", 0, 1 }, { "Apply", 0, 1 } };
static const Method M_QUERY[] = { UNK, { "GetDevice", m_getdevice, 2 }, { "GetType", 0, 1 },
    { "GetDataSize", q_GetDataSize, 1 }, { "Issue", 0, 2 }, { "GetData", q_GetData, 4 } };
static const Method M_SWAP[] = { UNK, { "Present", 0, 6 }, { "GetFrontBufferData", 0, 2 },
    { "GetBackBuffer", 0, 4 }, { "GetRasterStatus", 0, 2 }, { "GetDisplayMode", 0, 2 },
    { "GetDevice", m_getdevice, 2 }, { "GetPresentParameters", 0, 2 } };
static const Method M_XBUF[] = { UNK, { "GetBufferPointer", buf_GetPointer, 1 }, { "GetBufferSize", buf_GetSize, 1 } };

#define BUILD(t, iface, arr) vtbl[t] = build_vtable(iface, arr, (int)(sizeof arr / sizeof arr[0]))
static void init_vtables(void) {
    if (vtbl[T_D3D]) return;
    BUILD(T_D3D, "d3d9:IDirect3D9", M_D3D);
    BUILD(T_DEVICE, "d3d9:IDirect3DDevice9", M_DEV);
    BUILD(T_TEXTURE, "d3d9:IDirect3DTexture9", M_TEX);
    BUILD(T_CUBE, "d3d9:IDirect3DCubeTexture9", M_CUBE);
    BUILD(T_VOLUME, "d3d9:IDirect3DVolumeTexture9", M_VOL);
    BUILD(T_SURFACE, "d3d9:IDirect3DSurface9", M_SURF);
    BUILD(T_VB, "d3d9:IDirect3DVertexBuffer9", M_BUF);
    BUILD(T_IB, "d3d9:IDirect3DIndexBuffer9", M_BUF);
    BUILD(T_DECL, "d3d9:IDirect3DVertexDeclaration9", M_DECL);
    BUILD(T_VS, "d3d9:IDirect3DVertexShader9", M_SHADER);
    BUILD(T_PS, "d3d9:IDirect3DPixelShader9", M_SHADER);
    BUILD(T_SB, "d3d9:IDirect3DStateBlock9", M_SB);
    BUILD(T_QUERY, "d3d9:IDirect3DQuery9", M_QUERY);
    BUILD(T_SWAP, "d3d9:IDirect3DSwapChain9", M_SWAP);
    BUILD(T_BUFFER, "d3dx:ID3DXBuffer", M_XBUF);
}

/* ---------- funções exportadas ---------- */
static void x_Direct3DCreate9(CPU *c) {
    init_vtables();
    if (g_trace) fprintf(stderr, "[d3d] Direct3DCreate9(%u) -> dispositivo nulo\n", ARG(0));
    RET_STD(1, new_obj(T_D3D));
}

/* Lê largura/altura/níveis de um DDS na memória do convidado */
static uint32_t tex_from_dds(uint32_t data, uint32_t size, int cube) {
    uint32_t w = 1, h = 1, lv = 1, fmt = 21;
    if (size >= 128 && RD32(data) == 0x20534444) {
        h = RD32(data + 12); w = RD32(data + 16); lv = RD32(data + 28); if (!lv) lv = 1;
        uint32_t pf = data + 76;
        if (RD32(pf + 4) & 4) fmt = RD32(pf + 8);
    }
    uint32_t t = new_obj(cube ? T_CUBE : T_TEXTURE);
    WR32(t + O_W, w); WR32(t + O_H, h); WR32(t + O_LEVELS, lv); WR32(t + O_FMT, fmt); WR32(t + O_POOL, 1);
    return t;
}
/* D3DXCreateTextureFromFileInMemory(device, pSrcData, SrcDataSize, ppTexture) */
static void x_CreateTexFromMem(CPU *c) { WR32(ARG(3), tex_from_dds(ARG(1), ARG(2), 0)); RET_STD(4, 0); }
static void x_CreateCubeFromMem(CPU *c) { WR32(ARG(3), tex_from_dds(ARG(1), ARG(2), 1)); RET_STD(4, 0); }
/* D3DXCreateTextureFromFileA(device, pSrcFile, ppTexture) */
static void x_CreateTexFromFile(CPU *c) { WR32(ARG(2), tex_from_dds(0, 0, 0)); RET_STD(3, 0); }
/* D3DXCreateTextureFromFileExA: 14 argumentos, ppTexture é o último */
static void x_CreateTexFromFileEx(CPU *c) {
    uint32_t t = tex_from_dds(0, 0, 0);
    WR32(t + O_W, ARG(2) ? ARG(2) : 1); WR32(t + O_H, ARG(3) ? ARG(3) : 1);
    WR32(ARG(13), t);
    RET_STD(14, 0);
}
/* D3DXLoadSurfaceFromMemory: 10 argumentos */
static void x_LoadSurfaceFromMemory(CPU *c) { RET_STD(10, 0); }
/* D3DXCompileShader(pSrc, SrcLen, pDefines, pInclude, pFunctionName, pProfile, Flags,
                     ppShader, ppErrorMsgs, ppConstantTable) */
static void x_CompileShader(CPU *c) {
    if (g_trace) fprintf(stderr, "[d3d] D3DXCompileShader %s (%s)\n", ARG(4) ? STR(ARG(4)) : "?", ARG(5) ? STR(ARG(5)) : "?");
    static const uint32_t dummy[] = { 0xFFFF0300u, 0x0000FFFFu };
    if (ARG(7)) WR32(ARG(7), make_buffer(dummy, sizeof dummy));
    if (ARG(8)) WR32(ARG(8), 0);
    if (ARG(9)) WR32(ARG(9), 0);
    RET_STD(10, 0);
}
static void x_Float32To16Array(CPU *c) {
    uint32_t out = ARG(0), in = ARG(1), n = ARG(2);
    for (uint32_t i = 0; i < n; i++) {
        float f; memcpy(&f, M + in + 4 * i, 4);
        _Float16 h = (_Float16)f; uint16_t b; memcpy(&b, &h, 2); WR16(out + 2 * i, b);
    }
    RET_STD(3, out);
}
static void x_Float16To32Array(CPU *c) {
    uint32_t out = ARG(0), in = ARG(1), n = ARG(2);
    for (uint32_t i = 0; i < n; i++) {
        uint16_t b = RD16(in + 2 * i); _Float16 h; memcpy(&h, &b, 2);
        float f = (float)h; memcpy(M + out + 4 * i, &f, 4);
    }
    RET_STD(3, out);
}

void input_DirectInput8Create(CPU *c);
void input_XInput2(CPU *c);
void input_XInput3(CPU *c);

ImpFn d3d_lookup(const char *name) {
    static const struct { const char *n; ImpFn f; } t[] = {
        { "DirectInput8Create", input_DirectInput8Create },
        { "XInputGetState", input_XInput2 }, { "XInputSetState", input_XInput2 },
        { "XInputGetCapabilities", input_XInput3 }, { "#2", input_XInput2 }, { "#3", input_XInput2 },
        { "Direct3DCreate9", x_Direct3DCreate9 },
        { "D3DXCreateTextureFromFileInMemory", x_CreateTexFromMem },
        { "D3DXCreateCubeTextureFromFileInMemory", x_CreateCubeFromMem },
        { "D3DXCreateTextureFromFileA", x_CreateTexFromFile },
        { "D3DXCreateTextureFromFileExA", x_CreateTexFromFileEx },
        { "D3DXLoadSurfaceFromMemory", x_LoadSurfaceFromMemory },
        { "D3DXCompileShader", x_CompileShader },
        { "D3DXFloat32To16Array", x_Float32To16Array },
        { "D3DXFloat16To32Array", x_Float16To32Array },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(t[i].n, name)) return t[i].f;
    return NULL;
}

_Static_assert(sizeof M_D3D / sizeof M_D3D[0] == 17, "IDirect3D9 tem 17 métodos");
_Static_assert(sizeof M_DEV / sizeof M_DEV[0] == 119, "IDirect3DDevice9 tem 119 métodos");
_Static_assert(sizeof M_TEX / sizeof M_TEX[0] == 22, "IDirect3DTexture9 tem 22 métodos");
_Static_assert(sizeof M_SURF / sizeof M_SURF[0] == 17, "IDirect3DSurface9 tem 17 métodos");
_Static_assert(sizeof M_BUF / sizeof M_BUF[0] == 14, "buffers têm 14 métodos");

/* mesmos serviços que o d3d9_dxvk.cpp oferece ao resto do runtime */
int rt_d3d_guest_state(uint32_t g) { (void)g; return 0; }
uint32_t rt_mode_width(uint32_t h) { return (h * 16 + 8) / 9; }
