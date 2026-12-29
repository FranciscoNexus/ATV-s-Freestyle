#include <mutex>
#include <atomic>
#include <unistd.h>
#include <sys/mman.h>
#include <ctime>
#include <cerrno>
/* Ponte Direct3D 9 -> DXVK (Vulkan).

   O código recompilado do jogo enxerga objetos COM na memória do convidado
   (32 bits):  +0 vtable  +4 (não usado)  +8 tipo  +12 índice do objeto.
   Cada entrada da vtable é um thunk para br_dispatch(), que converte os
   argumentos (ponteiros de 32 bits do convidado, interfaces, HWND, estruturas
   com ponteiros) e chama o método correspondente do DXVK no host.

   A tabela de assinaturas (d3d9_sigs.h) é gerada a partir do d3d9.h por
   tools/d3d9_sigs.py; os métodos que precisam de conversão especial
   (Lock/Unlock, CreateDevice, Present, Clear...) têm tratadores próprios. */
#include <d3d9.h>
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <functional>

extern "C" {
#include "rt.h"
#include "fps_gate.h"
#include "diag.h"
ImpFn d3d_lookup(const char *name);
void input_DirectInput8Create(CPU *c);
void input_XInputGetState(CPU *c);
void input_XInputSetState(CPU *c);
void input_XInputGetCapabilities(CPU *c);
void rt_map_path(const char *win, char *out, size_t n);
uint32_t hlsl_compile(const char *src, uint32_t len, const char *entry, const char *profile, uint32_t defines,
                      uint32_t *out_code, uint32_t *out_size, char *err, size_t errn) __attribute__((weak));
}
#include "d3d9_sigs.h"
#define D3DXERR_INVALIDDATA ((HRESULT)0x88760B59)

/* ---------- tipos de objeto ---------- */
enum Kind { K_D3D, K_DEV, K_SWAP, K_SURF, K_VOL, K_VB, K_IB, K_TEX, K_CUBE, K_VTEX, K_DECL, K_VS, K_PS,
            K_SB, K_QUERY, K_XBUF, K_COUNT };
static const char KIND_LETTER[] = "adsSvBITCXDQPKY";
struct IfaceInfo { const char *name; const D3DSig *sig; int n; };
static const IfaceInfo IFACES[K_COUNT] = {
    { "IDirect3D9", sig_IDirect3D9, N_IDirect3D9 },
    { "IDirect3DDevice9", sig_IDirect3DDevice9, N_IDirect3DDevice9 },
    { "IDirect3DSwapChain9", sig_IDirect3DSwapChain9, N_IDirect3DSwapChain9 },
    { "IDirect3DSurface9", sig_IDirect3DSurface9, N_IDirect3DSurface9 },
    { "IDirect3DVolume9", sig_IDirect3DVolume9, N_IDirect3DVolume9 },
    { "IDirect3DVertexBuffer9", sig_IDirect3DVertexBuffer9, N_IDirect3DVertexBuffer9 },
    { "IDirect3DIndexBuffer9", sig_IDirect3DIndexBuffer9, N_IDirect3DIndexBuffer9 },
    { "IDirect3DTexture9", sig_IDirect3DTexture9, N_IDirect3DTexture9 },
    { "IDirect3DCubeTexture9", sig_IDirect3DCubeTexture9, N_IDirect3DCubeTexture9 },
    { "IDirect3DVolumeTexture9", sig_IDirect3DVolumeTexture9, N_IDirect3DVolumeTexture9 },
    { "IDirect3DVertexDeclaration9", sig_IDirect3DVertexDeclaration9, N_IDirect3DVertexDeclaration9 },
    { "IDirect3DVertexShader9", sig_IDirect3DVertexShader9, N_IDirect3DVertexShader9 },
    { "IDirect3DPixelShader9", sig_IDirect3DPixelShader9, N_IDirect3DPixelShader9 },
    { "IDirect3DStateBlock9", sig_IDirect3DStateBlock9, N_IDirect3DStateBlock9 },
    { "IDirect3DQuery9", sig_IDirect3DQuery9, N_IDirect3DQuery9 },
    { nullptr, nullptr, 0 },
};

struct LockRec { uint32_t key, shadow, size, flags; uint8_t *host; uint32_t pitch, rows, rowbytes, slices, slicepitch; };
struct Obj {
    Kind kind;
    IUnknown *host;
    uint32_t guest;
    Obj *twin = nullptr;                   /* mesmo objeto do host embrulhado antes com outro tipo */
    uint32_t shadow = 0, shadow_size = 0;  /* buffers: cópia no convidado */
    std::vector<LockRec> locks;
    std::vector<uint8_t> blob;             /* ID3DXBuffer */
    struct { int16_t reg, sun; } light[6]; /* pixel shader de pilotos/ATVs: constantes de luz ambiente e a do sol de cada uma (-1 = não tem) */
    uint8_t nlight = 0;
};
static std::unordered_map<IUnknown *, Obj *> g_by_host;
/* o jogo cria e libera texturas em várias threads ao mesmo tempo (carga em
   segundo plano); criar e apagar embrulhos precisa de trava. Achar um embrulho
   (toda chamada ao Direct3D, milhares por quadro) não usa trava: a tabela só
   cresce, fica sempre no mesmo endereço, cada vaga é escrita uma vez e um Obj
   nunca é liberado. */
static std::recursive_mutex g_objmu;
#define OBJLOCK std::lock_guard<std::recursive_mutex> objlock_(g_objmu)
#define OBJ_CHUNK 4096u
#define OBJ_CHUNKS 4096u          /* 16 milhões, mais que os embrulhos que cabem na área deles */
static std::atomic<std::atomic<Obj *> *> g_objtab[OBJ_CHUNKS];
static std::atomic<uint32_t> g_nobjs{0};
static inline Obj *obj_at(uint32_t id) {
    if (id >= OBJ_CHUNK * OBJ_CHUNKS) return nullptr;
    /* sem "acquire": cada leitura usa o ponteiro da anterior, e isso o ARM já
       mantém em ordem. Com ele, o processador parava a cada chamada gráfica
       até a memória responder (1,4% de todo o processador na corrida). */
    std::atomic<Obj *> *t = g_objtab[id / OBJ_CHUNK].load(std::memory_order_relaxed);
    return t ? t[id % OBJ_CHUNK].load(std::memory_order_relaxed) : nullptr;
}
/* com OBJLOCK */
static uint32_t obj_add(Obj *o) {
    uint32_t id = g_nobjs.load(std::memory_order_relaxed);
    if (id >= OBJ_CHUNK * OBJ_CHUNKS) { diag("falha", "tabela de objetos D3D cheia"); _exit(12); }
    auto &t = g_objtab[id / OBJ_CHUNK];
    if (!t.load(std::memory_order_relaxed)) t.store(new std::atomic<Obj *>[OBJ_CHUNK](), std::memory_order_release);
    t.load(std::memory_order_relaxed)[id % OBJ_CHUNK].store(o, std::memory_order_release);
    g_nobjs.store(id + 1, std::memory_order_relaxed);
    return id;
}
static uint32_t g_vtbl[K_COUNT];
typedef void (*Special)(CPU *c, Obj *o);
static Special g_special[K_COUNT][256];   /* o número do método tem 8 bits */
static SDL_Window *g_window;
extern "C" { unsigned g_frame; volatile int g_frozen; uint32_t rt_cs_count(void); }
static int g_trace_d3d;

static inline Obj *obj_of(uint32_t g) {
    if (!g) return nullptr;
    Obj *o = obj_at(RD32(g + 12));
    /* objeto já liberado (memória reaproveitada) ou ponteiro errado: o
       Obj guarda o endereço do convidado e o tipo; os dois têm de bater */
    if (o && (o->guest != g || !o->host || RD32(g + 8) != (uint32_t)o->kind)) return nullptr;
    return o;
}
/* Atalho para o caso comum (o jogo passa uma textura ou um buffer): os embrulhos
   ficam lado a lado na área deles, então o endereço já diz a posição aqui. Uma
   leitura de memória em vez de três (embrulho, tabela, Obj), e cada uma delas
   costumava esperar a memória. host nulo = liberado. */
#define WRAP_POOL_BASE 0xE0000000u
#define WRAP_POOL_END  0xEE000000u
struct Hot { std::atomic<IUnknown *> host; std::atomic<uint32_t> kind; };
static Hot *g_hot = [] {
    void *p = mmap(nullptr, (size_t)((WRAP_POOL_END - WRAP_POOL_BASE) / 16) * sizeof(Hot), PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? nullptr : (Hot *)p;
}();
static inline Hot *hot_of(uint32_t g) {
    uint32_t d = g - WRAP_POOL_BASE;
    return d < WRAP_POOL_END - WRAP_POOL_BASE && !(d & 15) && g_hot ? &g_hot[d / 16] : nullptr;
}
static void hot_set(const Obj *o) {
    Hot *t = hot_of(o->guest);
    if (!t) return;
    t->kind.store((uint32_t)o->kind, std::memory_order_relaxed);
    t->host.store(o->host, std::memory_order_release);
}
static __attribute__((noinline, cold)) void host_bad(uint32_t g) {
    char k[40]; snprintf(k, sizeof k, "inval:%08x", g);
    if (diag_once(k)) diag("d3d", "objeto D3D inválido 0x%08x passado ao Direct3D (já liberado?); trocado por nulo", g);
}
static inline IUnknown *host_of(uint32_t g) {
    if (!g) return nullptr;
    if (Hot *t = hot_of(g)) if (IUnknown *h = t->host.load(std::memory_order_relaxed)) return h;
    Obj *o = obj_of(g);
    if (__builtin_expect(o != nullptr, 1)) return o->host;
    host_bad(g);
    return nullptr;
}

/* diagnóstico: 0 = não é embrulho, 1 = vivo, 2 = liberado */
extern "C" int rt_d3d_guest_state(uint32_t g) {
    OBJLOCK;
    for (uint32_t i = 0, n = g_nobjs.load(); i < n; i++) { Obj *o = obj_at(i); if (o->guest == g) return o->host ? 1 : 2; }
    return 0;
}
static Kind kind_of_resource(IUnknown *u) {
    switch (((IDirect3DResource9 *)u)->GetType()) {
    case D3DRTYPE_SURFACE: return K_SURF;
    case D3DRTYPE_VOLUME: return K_VOL;
    case D3DRTYPE_TEXTURE: return K_TEX;
    case D3DRTYPE_VOLUMETEXTURE: return K_VTEX;
    case D3DRTYPE_CUBETEXTURE: return K_CUBE;
    case D3DRTYPE_VERTEXBUFFER: return K_VB;
    case D3DRTYPE_INDEXBUFFER: return K_IB;
    default: return K_SURF;
    }
}

/* Os embrulhos (16 bytes que o jogo vê como o objeto COM) ficam numa área
   própria da memória do convidado, fora do heap do jogo. No heap, um bloco
   pequeno liberado volta a ser usado, e um ponteiro antigo do jogo que ainda
   escrevia nele zerava o embrulho de uma textura viva: o destrutor da
   textura chamava Release por uma vtable zerada e o jogo fechava (crash ao
   iniciar corrida). Nunca são liberados. */
static uint32_t g_wrap_next = WRAP_POOL_BASE;
static uint32_t wrap_alloc(void) {
    OBJLOCK;
    if (g_wrap_next + 16 > WRAP_POOL_END) return rt_malloc(16);
    uint32_t g = g_wrap_next; g_wrap_next += 16;
    return g;
}
/* devolve o objeto do convidado para um objeto do host (sem mexer na contagem) */
static uint32_t wrap(IUnknown *h, Kind k) {
    if (!h) return 0;
    OBJLOCK;
    auto it = g_by_host.find(h);
    if (it != g_by_host.end()) for (Obj *x = it->second; x; x = x->twin) if (x->kind == k) return x->guest;
    Obj *o = new Obj();
    o->kind = k; o->host = h;
    if (it != g_by_host.end()) o->twin = it->second;
    o->guest = wrap_alloc();
    uint32_t id = obj_add(o);
    WR32(o->guest, g_vtbl[k]); WR32(o->guest + 4, 1); WR32(o->guest + 8, (uint32_t)k); WR32(o->guest + 12, id);
    hot_set(o);
    std::atomic_thread_fence(std::memory_order_release);
    g_by_host[h] = o;
    return o->guest;
}
static Kind kind_from_letter(char l, IUnknown *h) {
    if (l == 'b' || l == 'R') return kind_of_resource(h);
    const char *p = strchr(KIND_LETTER, l);
    return p ? (Kind)(p - KIND_LETTER) : K_SURF;
}
static void forget(Obj *o) {
    OBJLOCK;
    auto it = g_by_host.find(o->host);
    Obj *last = it != g_by_host.end() ? it->second : nullptr;   /* o embrulho mais novo; os outros vêm por "twin" */
    if (it != g_by_host.end()) g_by_host.erase(it);
    /* o mesmo objeto do host pode ter sido embrulhado duas vezes (tipos
       diferentes); o outro embrulho não pode ficar apontando para memória
       liberada */
    for (Obj *x = last; x; x = x->twin) if (x != o && x->host == o->host) {
        diag("d3d", "embrulho duplicado de um objeto liberado (tipo %d e %d)", (int)o->kind, (int)x->kind);
        x->host = nullptr; hot_set(x);
    }
    for (auto &l : o->locks) rt_free(l.shadow);
    if (o->shadow) rt_free(o->shadow);
    /* a memória do embrulho não volta ao heap: se o jogo usar o ponteiro de
       novo (liberação dupla), a vtable continua válida e o despacho vê o
       objeto como morto (registra e devolve erro) em vez de fechar o jogo */
    WR32(o->guest + 8, 0xDEADDEADu);
    o->host = nullptr; hot_set(o);
}

/* ---------- janela do host (SDL2; no DXVK nativo HWND = SDL_Window*) ---------- */
static HWND host_window(uint32_t w = 0, uint32_t h = 0) {
    if (!g_window) {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0)
            fprintf(stderr, "[d3d] SDL_Init falhou: %s\n", SDL_GetError());
#ifdef __ANDROID__
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        const Uint32 wflags = SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN;
#else
        const Uint32 wflags = SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN;
#endif
        g_window = SDL_CreateWindow("ATV's Freestyle", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    w ? (int)w : 1280, h ? (int)h : 720, wflags);
        if (!g_window) fprintf(stderr, "[d3d] SDL_CreateWindow falhou: %s\n", SDL_GetError());
    }
    return (HWND)g_window;
}

#ifdef __ANDROID__
#include <jni.h>
/* Tela do Android na resolução do jogo: a superfície passa a ter o tamanho do
   back buffer (ex. 1600x720) e quem amplia para a tela é o compositor do
   Android (hardware de vídeo), não a GPU com uma cópia extra a cada quadro.
   Só quando a proporção bate com a da tela; resolução nativa ou maior volta
   ao tamanho da tela. Desligado por padrão desde a 0.35: no Poco F6 (HyperOS 2)
   o compositor não ampliou e a imagem ficou pequena no canto. ATV_FIXEDSIZE=1 liga. */
static void android_fixed_size(uint32_t w, uint32_t h) {
    static uint32_t lw = ~0u, lh = ~0u;
    const char *e = getenv("ATV_FIXEDSIZE");
    if (!e || *e != '1') return;
    unsigned a = 0, b = 0; const char *sc = getenv("ATV_SCREEN");
    if (!sc || sscanf(sc, "%ux%u", &a, &b) != 2 || !a || !b || !w || !h) return;
    uint32_t sw = a > b ? a : b, sh = a > b ? b : a;
    double ra = (double)w / h, rs = (double)sw / sh;
    if (w >= sw || h >= sh) { w = 0; h = 0; }
    else if (ra < rs * 0.97 || ra > rs * 1.03) return;
    if (w == lw && h == lh) return;
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!env || !act) return;
    jclass cls = env->GetObjectClass(act);
    jmethodID m = env->GetMethodID(cls, "setGameSurfaceSize", "(II)V");
    if (m) {
        env->CallVoidMethod(act, m, (jint)w, (jint)h);
        lw = w; lh = h;
        fprintf(stderr, "[d3d] superfície do Android em %ux%u\n", w, h);
        diag("tela", "superfície do Android: %s %ux%u (tela %ux%u)", w ? "na resolução do jogo" : "no tamanho da tela", w ? w : sw, h ? h : sh, sw, sh);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
}
#endif

#ifdef __ANDROID__
/* Quit do jogo: pede ao Java que tire o app da lista de recentes e encerre.
   Devolve 1 se o pedido foi entregue. */
extern "C" int android_quit_task(void) {
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!env || !act) return 0;
    int ok = 0;
    jclass cls = env->GetObjectClass(act);
    jmethodID m = env->GetMethodID(cls, "quitFromNative", "()V");
    if (m) { env->CallVoidMethod(act, m); ok = 1; }
    if (env->ExceptionCheck()) { env->ExceptionClear(); ok = 0; }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
    return ok;
}
#endif

/* D3DPRESENT_PARAMETERS de 32 bits (56 bytes) <-> host */
static void pp_in(uint32_t g, D3DPRESENT_PARAMETERS *p) {
    memset(p, 0, sizeof *p);
    p->BackBufferWidth = RD32(g); p->BackBufferHeight = RD32(g + 4);
    p->BackBufferFormat = (D3DFORMAT)RD32(g + 8); p->BackBufferCount = RD32(g + 12);
    p->MultiSampleType = (D3DMULTISAMPLE_TYPE)RD32(g + 16); p->MultiSampleQuality = RD32(g + 20);
    p->SwapEffect = (D3DSWAPEFFECT)RD32(g + 24);
    p->hDeviceWindow = host_window(p->BackBufferWidth, p->BackBufferHeight);
#ifdef __ANDROID__
    android_fixed_size(p->BackBufferWidth, p->BackBufferHeight);
#endif
    p->Windowed = RD32(g + 32); p->EnableAutoDepthStencil = RD32(g + 36);
    p->AutoDepthStencilFormat = (D3DFORMAT)RD32(g + 40); p->Flags = RD32(g + 44);
    p->FullScreen_RefreshRateInHz = RD32(g + 48); p->PresentationInterval = RD32(g + 52);
    if (!getenv("ATV_FULLSCREEN")) { p->Windowed = TRUE; p->FullScreen_RefreshRateInHz = 0; }
    if (getenv("ATV_NOVSYNC")) p->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
}
static void pp_out(uint32_t g, const D3DPRESENT_PARAMETERS *p) {
    WR32(g, p->BackBufferWidth); WR32(g + 4, p->BackBufferHeight); WR32(g + 8, p->BackBufferFormat);
    WR32(g + 12, p->BackBufferCount); WR32(g + 16, p->MultiSampleType); WR32(g + 20, p->MultiSampleQuality);
    WR32(g + 24, p->SwapEffect); WR32(g + 36, p->EnableAutoDepthStencil); WR32(g + 40, p->AutoDepthStencilFormat);
    WR32(g + 44, p->Flags);
}

/* ---------- chamada genérica ---------- */
typedef uint64_t (*G12)(void *, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t);
static uint64_t vcall(IUnknown *h, int idx, const uint64_t *a) {
    void **vt = *(void ***)h;
    return ((G12)vt[idx])(h, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10]);
}

/* Telas de carregamento: o jogo carrega a fase numa thread separada, que
   também chama o Direct3D (criar e preencher buffers e texturas), enquanto a
   thread principal desenha a animação de carregamento a 120 quadros por
   segundo. No DXVK, o Present espera a tela (vsync) segurando a trava do
   dispositivo, e a thread que carrega fica parada esperando essa trava: o
   carregamento demora e a GPU parece ocupada. Quando outra thread usou o
   Direct3D há pouco, a animação fica limitada a 30 quadros por segundo e a
   espera é feita aqui, antes do Present e sem a trava. */
extern "C" void rt_cs_top(char *out, size_t n);
extern "C" void rt_wait_top(char *out, size_t n);
extern "C" void rt_bufcopy_top(char *out, size_t n, unsigned frames);
static std::atomic<long> g_present_tid{0};
static std::atomic<Uint64> g_bg_d3d_ms{0};
static long cur_tid(void) { static thread_local long t; if (!t) t = (long)SDL_ThreadID(); return t; }
static void note_d3d_thread(void) {
    long p = g_present_tid.load(std::memory_order_relaxed);
    if (p && cur_tid() != p) g_bg_d3d_ms.store(SDL_GetTicks64(), std::memory_order_relaxed);
}
static int g_loading_cap = -1;
static bool g_is_loading;
static void loading_throttle(void) {
    g_present_tid.store(cur_tid(), std::memory_order_relaxed);
    if (g_loading_cap < 0) { const char *e = getenv("ATV_LOAD_FPS"); g_loading_cap = e ? atoi(e) : 30; }
    if (g_loading_cap <= 0) return;
    static Uint64 last_us;
    Uint64 now_ms = SDL_GetTicks64();
    Uint64 now_us = SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency();
    /* Só conta como tela de carregamento depois de 1 s seguido de carga em
       outra thread: na Garagem cada peça carrega em ~0,3 s e o limite de 30
       qps derrubava o FPS a cada troca de peça. */
    static Uint64 run_start;
    bool bg = now_ms - g_bg_d3d_ms.load(std::memory_order_relaxed) < 300;
    if (!bg) run_start = 0; else if (!run_start) run_start = now_ms;
    bool loading = bg && now_ms - run_start >= 1000;
    if (loading && last_us) {
        Uint64 want = 1000000ull / (Uint64)g_loading_cap;
        if (now_us - last_us < want) {
            uint64_t t0 = rt_mono_ns();
            SDL_Delay((Uint32)((want - (now_us - last_us)) / 1000));
            RT_WAIT_ADD(RT_W_SLEEP, rt_mono_ns() - t0);
        }
    }
    g_is_loading = loading;
    static bool was;
    if (loading != was) {
        was = loading;
        static int nlog; if (nlog++ < 40) diag("d3d", loading ? "carregamento: animação limitada a %d qps" : "fim do carregamento (limite de %d qps desligado)", g_loading_cap);
    }
    last_us = SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency();
}

static void generic(CPU *c, Obj *o, int idx, const D3DSig &s) {
    uint64_t a[11] = {0};
    IUnknown *outs[4] = {0};
    uint32_t outg[4] = {0};
    int nout = 0, n = (int)strlen(s.sig);
    for (int j = 0; j < n; j++) {
        uint32_t v = ARG(1 + j);
        switch (s.sig[j]) {
        case 'u': a[j] = v; break;
        case 'p': a[j] = v ? (uint64_t)(uintptr_t)(M + v) : 0; break;
        case 'i': {
            a[j] = (uint64_t)(uintptr_t)host_of(v); break;
        }
        case 'O': outg[nout] = v; a[j] = v ? (uint64_t)(uintptr_t)&outs[nout] : 0; nout++; break;
        case 'h': a[j] = 0; break;
        case 'w': a[j] = (uint64_t)(uintptr_t)host_window(); break;
        default:
            fprintf(stderr, "[d3d] %s::%s: argumento '%c' sem conversão\n", IFACES[o->kind].name, s.name, s.sig[j]);
            exit(11);
        }
    }
    uint32_t r = (uint32_t)vcall(o->host, idx, a);
    /* falhas de Create* sempre vão para o log; ATV_TEXLOG=1 lista toda textura criada */
    static int texlog = getenv("ATV_TEXLOG") != nullptr;
    if ((int32_t)r < 0) {
        /* toda falha de método D3D vai para o diag.log: a 1ª de cada método e
           cada combinação diferente de argumentos em Create / Check */
        char key[160];
        if (!strncmp(s.name, "Create", 6) || !strncmp(s.name, "Check", 5))
            snprintf(key, sizeof key, "d3d:%s:%u:%u:%u:%x:%x:%u", s.name, ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6));
        else snprintf(key, sizeof key, "d3d:%s", s.name);
        if (diag_once(key))
            diag("d3d", "%s::%s(%u, %u, %u, 0x%x, 0x%x, %u) falhou: 0x%08x", IFACES[o->kind].name, s.name,
                 ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), r);
    }
    if (!strncmp(s.name, "Create", 6) && ((int32_t)r < 0 || (texlog && strstr(s.name, "Texture")))) {
        static int nfail;
        if ((int32_t)r >= 0 || nfail++ < 200)
            fprintf(stderr, "[d3d] %s(%u, %u, %u, 0x%x, fmt=0x%x, pool=%u) -> 0x%08x\n", s.name,
                    ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), r);
    }
    for (int k = 0; k < nout; k++) {
        if (!outg[k]) continue;
        if (outs[k]) WR32(outg[k], wrap(outs[k], kind_from_letter(s.outs[k], outs[k])));
        else WR32(outg[k], 0);
    }
    RET_STD(1 + n, r);
}

/* ---------- métodos chamados milhares de vezes por quadro ----------
   A chamada genérica lê a assinatura letra por letra a cada vez; estes vão
   direto. Falha continua indo para o diag, uma vez por método. */
static __attribute__((noinline, cold)) void fast_fail(CPU *c, const char *name, uint32_t r) {
    char key[64]; snprintf(key, sizeof key, "d3d:%s", name);
    if (diag_once(key))
        diag("d3d", "IDirect3DDevice9::%s(%u, %u, %u, 0x%x, 0x%x, %u) falhou: 0x%08x", name, ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), r);
}
#define FAST(name, nargs, call) \
    static void f_##name(CPU *c, Obj *o) { \
        IDirect3DDevice9 *dev = (IDirect3DDevice9 *)o->host; \
        HRESULT r = dev->name call; \
        if (__builtin_expect((int32_t)r < 0, 0)) fast_fail(c, #name, (uint32_t)r); \
        RET_STD(1 + nargs, r); }
#define GP(T, n) (ARG(n) ? (const T *)(M + ARG(n)) : nullptr)
FAST(SetRenderState, 2, ((D3DRENDERSTATETYPE)ARG(1), ARG(2)))
FAST(SetSamplerState, 3, (ARG(1), (D3DSAMPLERSTATETYPE)ARG(2), ARG(3)))
FAST(SetTextureStageState, 3, (ARG(1), (D3DTEXTURESTAGESTATETYPE)ARG(2), ARG(3)))
FAST(SetVertexShaderConstantF, 3, (ARG(1), GP(float, 2), ARG(3)))
FAST(SetVertexShader, 1, ((IDirect3DVertexShader9 *)host_of(ARG(1))))
FAST(SetVertexDeclaration, 1, ((IDirect3DVertexDeclaration9 *)host_of(ARG(1))))
FAST(SetIndices, 1, ((IDirect3DIndexBuffer9 *)host_of(ARG(1))))
FAST(SetStreamSource, 4, (ARG(1), (IDirect3DVertexBuffer9 *)host_of(ARG(2)), ARG(3), ARG(4)))
FAST(DrawPrimitive, 3, ((D3DPRIMITIVETYPE)ARG(1), ARG(2), ARG(3)))
FAST(DrawIndexedPrimitive, 6, ((D3DPRIMITIVETYPE)ARG(1), (INT)ARG(2), ARG(3), ARG(4), ARG(5), ARG(6)))
static __attribute__((noinline, cold)) void settex_bad(Kind k) {
    char key[48]; snprintf(key, sizeof key, "settex:%d", (int)k);
    if (diag_once(key)) diag("d3d", "SetTexture recebeu um objeto que não é textura (tipo %d); trocado por nulo", (int)k);
}
static void f_SetTexture(CPU *c, Obj *o) {
    uint32_t g = ARG(2);
    IUnknown *h = nullptr;
    if (g) {
        Kind k = K_TEX;
        Hot *t = hot_of(g);
        if (t && (h = t->host.load(std::memory_order_relaxed)) != nullptr) k = (Kind)t->kind.load(std::memory_order_relaxed);
        else if (Obj *x = obj_of(g)) { h = x->host; k = x->kind; }
        else host_bad(g);
        /* só textura: outro tipo derruba a DXVK */
        if (__builtin_expect(k != K_TEX && k != K_CUBE && k != K_VTEX, 0)) { settex_bad(k); h = nullptr; }
    }
    HRESULT r = ((IDirect3DDevice9 *)o->host)->SetTexture(ARG(1), (IDirect3DBaseTexture9 *)h);
    if (__builtin_expect((int32_t)r < 0, 0)) fast_fail(c, "SetTexture", (uint32_t)r);
    RET_STD(3, r);
}

static __attribute__((noinline, cold)) void br_dead(CPU *c, Kind k, int idx) {
    /* objeto já liberado: em vez de fechar o jogo, registra e devolve erro */
    const char *mn = IFACES[k].sig[idx].name;
    char key[80]; snprintf(key, sizeof key, "objinv:%s:%s", IFACES[k].name, mn);
    if (diag_once(key)) diag("d3d", "%s::%s chamado em objeto inválido 0x%08x (já liberado?)", IFACES[k].name, mn, ARG(0));
    fprintf(stderr, "[d3d] %s::%s em objeto inválido 0x%08x\n", IFACES[k].name, mn, ARG(0));
    bool ref = !strcmp(mn, "AddRef") || !strcmp(mn, "Release");
    RET_STD(1 + (int)strlen(IFACES[k].sig[idx].sig), ref ? 0u : 0x8876086Cu);
}
static void br_dispatch(CPU *c) {
    uint32_t d = imp_cur_data(c);
    Kind k = (Kind)(d >> 8);
    int idx = (int)(d & 0xFF);
    Obj *o = obj_of(ARG(0));   /* só devolve objeto vivo */
    if (__builtin_expect(!o, 0)) { br_dead(c, k, idx); return; }
    if (__builtin_expect(g_trace_d3d, 0)) fprintf(stderr, "[d3d] %s::%s\n", IFACES[o->kind].name, IFACES[k].sig[idx].name);
    if (__builtin_expect(!c->wait_main, 0)) note_d3d_thread();   /* wait_main = a thread que chama o Present */
    Special sp = g_special[k][idx];
    if (__builtin_expect(sp != nullptr, 1)) { sp(c, o); return; }
    generic(c, o, idx, IFACES[k].sig[idx]);
}


/* ---------- realce na sombra (pilotos e ATVs) ----------
   Os shaders de pilotos e veículos iluminam com "luz do sol x sombra + luz
   ambiente". Contra o sol só sobra o ambiente, bem fraco, e eles ficam pretos.
   Os pixel shaders trazem a tabela de constantes (CTAB) com os nomes; nos que
   têm light_ambientS (e light_skyS / light_groundS) somamos uma parte da cor
   do sol (light_diffuseS) ao ambiente, só enquanto esses shaders estão em uso. */
static std::atomic<float> g_shadow_boost{0.0f};
static float g_psc[256][4];            /* o que o jogo pediu */
static float g_psd[256][4];            /* o que está na placa (com o realce), quando g_psk = 1 */
static uint8_t g_psk[256];
static Obj *g_cur_ps;
/* o realce vale só durante a corrida: nos menus a imagem fica original */
extern "C" int rt_race_state(void);
extern "C" int rt_race_state_raw(void);
extern "C" int rt_photo_on(void);
static float boost_now(void) {
    float k = g_shadow_boost.load();
    if (k <= 0) return 0.0f;
    static unsigned n; static int racing;
    if ((n++ & 255) == 0) racing = rt_race_state() || rt_photo_on();   /* consulta o relógio só de vez em quando; no modo foto a corrida está parada, e o estado vem zerado */
    return racing ? k : 0.0f;
}

static void ps_parse_ctab(Obj *s, uint32_t fn) {
    if (!fn) return;
    static const char *const NAMES[8] = { "light_ambientS", "light_skyS", "light_groundS", "light_diffuseS",
                                          "light_ambient", "light_sky", "light_ground", "light_diffuse" };
    int16_t r[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    uint32_t p = fn + 4;
    for (int guard = 0; guard < 64; guard++) {
        uint32_t t = RD32(p);
        if ((t & 0xFFFF) != 0xFFFE) break;          /* só comentários no começo */
        uint32_t n = (t >> 16) & 0x7FFF;
        if (n >= 2 && RD32(p + 4) == 0x42415443u) {  /* "CTAB" */
            uint32_t ct = p + 8, sz = (n - 1) * 4;
            uint32_t cnt = RD32(ct + 12), info = RD32(ct + 16);
            for (uint32_t i = 0; i < cnt && info + i * 20 + 20 <= sz; i++) {
                uint32_t e = ct + info + i * 20;
                uint32_t no = RD32(e); uint16_t set = RD16(e + 4), reg = RD16(e + 6);
                if (set != 2 || no >= sz || reg >= 224) continue; /* D3DXRS_FLOAT4 */
                const char *nm = (const char *)(M + ct + no);
                if (getenv("ATV_CTAB_DUMP")) fprintf(stderr, "[ctab] ps%p c%u %s\n", (void *)s, reg, nm);
                for (int k = 0; k < 8; k++) if (!strcmp(nm, NAMES[k])) r[k] = (int16_t)reg;
            }
            /* os shaders de pilotos e ATVs têm as duas versões das luzes (com e
               sem "S") e as duas recebem o realce; o cenário não tem as "S" */
            if (r[0] >= 0 || r[1] >= 0 || r[2] >= 0)
                for (int k = 0; k < 8; k++) if ((k & 3) != 3 && r[k] >= 0) s->light[s->nlight++] = { r[k], r[k | 3] };
            return;
        }
        p += 4 + n * 4;
    }
}
/* luz ambiente += k x luz do sol (ou x(1+3k) se o shader não tem a do sol) */
static void ps_boosted(float *v, int reg, int sun, float k) {
    memcpy(v, g_psc[reg], 16);
    for (int i = 0; i < 3; i++) if (sun >= 0) v[i] += k * g_psc[sun][i]; else v[i] *= 1.0f + 3.0f * k;
}
static void ps_put(IDirect3DDevice9 *dev, int reg, const float *v) {
    if (g_psk[reg] && !memcmp(g_psd[reg], v, 16)) return;
    dev->SetPixelShaderConstantF(reg, v, 1);
    memcpy(g_psd[reg], v, 16); g_psk[reg] = 1;
}
/* algo mudou as constantes sem passar por aqui (Reset, bloco de estados) */
static void ps_forget(void) { memset(g_psk, 0, sizeof g_psk); }
static void s_StateBlock(CPU *c, Obj *o) {
    int idx = (int)(imp_cur_data(c) & 0xFF);
    generic(c, o, idx, IFACES[o->kind].sig[idx]);
    ps_forget();
}
static void s_CreatePixelShader(CPU *c, Obj *o) {
    uint32_t fn = ARG(1), pp = ARG(2);
    int idx = (int)(imp_cur_data(c) & 0xFF);
    generic(c, o, idx, IFACES[K_DEV].sig[idx]);
    if (c->eax == 0 && pp) {
        Obj *s = obj_of(RD32(pp));
        if (s) {
            ps_parse_ctab(s, fn);
            static int total, hits;
            total++;
            if (s->nlight) { hits++; if (hits <= 5) diag("sombra", "pixel shader com %d luzes ambientes (primeira c%d, sol c%d); %d de %d", s->nlight, s->light[0].reg, s->light[0].sun, hits, total); }
        }
    }
}
static void s_SetPixelShader(CPU *c, Obj *o) {
    Obj *prev = g_cur_ps, *next = ARG(1) ? obj_of(ARG(1)) : nullptr;
    IDirect3DDevice9 *dev = (IDirect3DDevice9 *)o->host;
    if (__builtin_expect(!next && ARG(1), 0)) host_bad(ARG(1));
    HRESULT r = dev->SetPixelShader((IDirect3DPixelShader9 *)(next ? next->host : nullptr));
    if (__builtin_expect((int32_t)r < 0, 0)) fast_fail(c, "SetPixelShader", (uint32_t)r);
    RET_STD(2, r);
    g_cur_ps = next;
    float k = boost_now();
    int nn = k > 0 && next ? next->nlight : 0;
    for (int i = 0; prev && i < prev->nlight; i++) {   /* devolve o valor original, menos onde o próximo também realça */
        int reg = prev->light[i].reg, j = 0;
        while (j < nn && next->light[j].reg != reg) j++;
        if (j == nn) ps_put(dev, reg, g_psc[reg]);
    }
    for (int i = 0; i < nn; i++) {
        float v[4]; ps_boosted(v, next->light[i].reg, next->light[i].sun, k);
        ps_put(dev, next->light[i].reg, v);
    }
}
static void s_SetPixelShaderConstantF(CPU *c, Obj *o) {
    uint32_t start = ARG(1), data = ARG(2), cnt = ARG(3);
    IDirect3DDevice9 *dev = (IDirect3DDevice9 *)o->host;
    const float *src = data ? (const float *)(M + data) : nullptr;
    const bool ok = src && start < 256 && cnt <= 256 - start;
    const Obj *s = g_cur_ps;
    float k = s && s->nlight ? boost_now() : 0;
    auto in = [&](int r) { return r >= 0 && (uint32_t)r - start < cnt; };
    if (ok) {
        memcpy(g_psc[start], src, cnt * 16);
        memcpy(g_psd[start], src, cnt * 16);
        if (k > 0) {   /* o realce já vai junto */
            bool any = false;
            for (int i = 0; i < s->nlight; i++) if (in(s->light[i].reg)) { ps_boosted(g_psd[s->light[i].reg], s->light[i].reg, s->light[i].sun, k); any = true; }
            if (any) src = g_psd[start];
        }
    }
    HRESULT r = dev->SetPixelShaderConstantF(start, src, cnt);
    if (__builtin_expect((int32_t)r < 0, 0)) fast_fail(c, "SetPixelShaderConstantF", (uint32_t)r);
    if (ok) memset(g_psk + start, SUCCEEDED(r), cnt);
    RET_STD(4, r);
    if (k > 0) for (int i = 0; i < s->nlight; i++) if (in(s->light[i].sun) && !in(s->light[i].reg)) {   /* mudou só o sol */
        float v[4]; ps_boosted(v, s->light[i].reg, s->light[i].sun, k);
        ps_put(dev, s->light[i].reg, v);
    }
}

/* ---------- métodos especiais ---------- */
static void s_QueryInterface(CPU *c, Obj *o) {
    void *out = nullptr;
    HRESULT hr = o->host->QueryInterface(*(const IID *)(M + ARG(1)), &out);
    if (SUCCEEDED(hr) && out == (void *)o->host) { WR32(ARG(2), o->guest); RET_STD(3, S_OK); return; }
    if (SUCCEEDED(hr)) ((IUnknown *)out)->Release();
    if (ARG(2)) WR32(ARG(2), 0);
    RET_STD(3, E_NOINTERFACE);
}
static void s_AddRef(CPU *c, Obj *o) { RET_STD(1, o->host->AddRef()); }
static void s_Release(CPU *c, Obj *o) {
    OBJLOCK;
    ULONG r = o->host->Release();
    if (r == 0) forget(o);
    RET_STD(1, r);
}

/* a parte gráfica não iniciou: avisa na tela e fecha (sem o aviso, o jogo segue sem
   dispositivo, chama um endereço vazio e o aplicativo fecha sem explicação) */
[[noreturn]] static void video_failed(void) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ATV's Freestyle",
        "A parte gráfica (Vulkan) não iniciou neste aparelho.\n"
        "Mande para o desenvolvedor os arquivos da pasta abaixo.\n\n"
        "Graphics (Vulkan) could not start on this device.\n"
        "Please send the developer the files in this folder.\n\n"
        "ATVsFreestyle/logs", NULL);
    fflush(stderr); _exit(1);
}

static void s_CreateDevice(CPU *c, Obj *o) {
    D3DPRESENT_PARAMETERS pp; pp_in(ARG(5), &pp);
    IDirect3DDevice9 *dev = nullptr;
    DWORD flags = ARG(4);
    HRESULT hr = ((IDirect3D9 *)o->host)->CreateDevice(ARG(1), (D3DDEVTYPE)ARG(2), host_window(), flags, &pp, &dev);
    fprintf(stderr, "[d3d] CreateDevice %ux%u fmt=%u (ret %08x pp %08x) -> 0x%08x\n", pp.BackBufferWidth, pp.BackBufferHeight,
            pp.BackBufferFormat, RD32(c->esp), ARG(5), (unsigned)hr);
#ifdef __ANDROID__
    if (FAILED(hr)) { diag("falha", "CreateDevice falhou: 0x%08x (o motivo está no atv.log)", (unsigned)hr); video_failed(); }
#endif
    if (getenv("ATV_STACK_DEV")) for (uint32_t i = 0; i < 0x800; i += 4) { uint32_t v = RD32(c->esp + i);
        if (v > 0x401000 && v < 0x7e0000) fprintf(stderr, "[d3d]  pilha +%x: %08x\n", i, v); }
    if (SUCCEEDED(hr)) { pp_out(ARG(5), &pp); WR32(ARG(6), wrap(dev, K_DEV)); }
    else if (ARG(6)) WR32(ARG(6), 0);
    RET_STD(7, hr);
}
static void s_GetAdapterMonitor(CPU *c, Obj *o) { RET_STD(2, 1); }
/* Lista fixa de modos de vídeo: a janela é sempre redimensionada pelo
   host (no celular, a tela inteira), então o jogo só precisa de opções. */
/* modos oferecidos ao jogo: lista fixa até 4K, mais a resolução nativa da
   tela (no celular, ex.: 2712x1220), em ordem crescente de área */
static uint32_t MODES[24][2];
static uint32_t NMODES;
static void init_modes(void) {
    if (NMODES) return;
    /* Alturas oferecidas; a largura segue a proporção da tela (no celular,
       ~20:9), para a imagem preencher a tela sem esticar (o jogo abre o
       campo de visão nas laterais). Sem tela conhecida, usa 16:9. */
    static const uint32_t hs[] = { 480, 540, 600, 720, 768, 900, 1080, 1260, 1440, 1800, 2160 };
    uint32_t nw = 0, nh = 0;
    SDL_DisplayMode dm;
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) {
        nw = (uint32_t)(dm.w > dm.h ? dm.w : dm.h); nh = (uint32_t)(dm.w > dm.h ? dm.h : dm.w);
    }
    if (!nw || !nh) {   /* no celular o app informa a tela (o SDL pode ainda não ter vídeo) */
        unsigned a = 0, b = 0; const char *e = getenv("ATV_SCREEN");
        if (e && sscanf(e, "%ux%u", &a, &b) == 2 && a && b) { nw = a > b ? a : b; nh = a > b ? b : a; }
    }
    double asp = 16.0 / 9.0;
#ifdef __ANDROID__
    if (nw && nh) asp = (double)nw / nh;
#endif
    if (getenv("ATV_ASPECT_16_9")) asp = 16.0 / 9.0;
    for (uint32_t h : hs) {
        uint32_t w = ((uint32_t)(h * asp + 1.0)) & ~1u;
        if (nh && h == nh) continue;
        if (getenv("ATV_MIN_H") && h < (uint32_t)atoi(getenv("ATV_MIN_H"))) continue;
        if (nw && nh && h > nh) { /* acima da nativa: fica, para quem quiser supersampling */ }
        MODES[NMODES][0] = w; MODES[NMODES][1] = h; NMODES++;
    }
    if (nw && nh) {
        uint32_t i = NMODES++;
        while (i > 0 && MODES[i - 1][1] > nh) { MODES[i][0] = MODES[i - 1][0]; MODES[i][1] = MODES[i - 1][1]; i--; }
        MODES[i][0] = nw; MODES[i][1] = nh;
    }
    diag("d3d", "tela %ux%u (proporção %.3f); %u resoluções oferecidas, de %ux%u a %ux%u", nw, nh, asp, NMODES,
         MODES[0][0], MODES[0][1], MODES[NMODES - 1][0], MODES[NMODES - 1][1]);
}
/* largura do modo oferecido com a altura h (0 se não há) */
extern "C" uint32_t rt_mode_width(uint32_t h) {
    init_modes();
    for (uint32_t i = 0; i < NMODES; i++) if (MODES[i][1] == h) return MODES[i][0];
    return 0;
}
static void s_GetAdapterModeCount(CPU *c, Obj *o) { init_modes(); RET_STD(3, ARG(2) == D3DFMT_X8R8G8B8 ? NMODES : 0); }
static void s_EnumAdapterModes(CPU *c, Obj *o) {
    init_modes();
    uint32_t i = ARG(3), p = ARG(4);
    if (ARG(2) != D3DFMT_X8R8G8B8 || i >= NMODES) { RET_STD(5, D3DERR_INVALIDCALL); return; }
    WR32(p, MODES[i][0]); WR32(p + 4, MODES[i][1]); WR32(p + 8, 60); WR32(p + 12, D3DFMT_X8R8G8B8);
    RET_STD(5, S_OK);
}
/* "resolução da área de trabalho": 1080p (a 0.13 informava 720p e o jogo
   já listava 1080p, então ele não esconde modos maiores que este) */
static void s_GetAdapterDisplayMode(CPU *c, Obj *o) {
    init_modes();
    uint32_t p = ARG(2);
    uint32_t want = 1080; if (getenv("ATV_DESKTOP_H")) want = (uint32_t)atoi(getenv("ATV_DESKTOP_H"));
    uint32_t k = 0; for (uint32_t i = 0; i < NMODES; i++) if (MODES[i][1] <= want) k = i;
    WR32(p, MODES[k][0]); WR32(p + 4, MODES[k][1]); WR32(p + 8, 60); WR32(p + 12, D3DFMT_X8R8G8B8);
    RET_STD(3, S_OK);
}

static void s_Reset(CPU *c, Obj *o) {
    D3DPRESENT_PARAMETERS pp; pp_in(ARG(1), &pp);
    HRESULT hr = ((IDirect3DDevice9 *)o->host)->Reset(&pp);
    ps_forget();
    if (SUCCEEDED(hr)) pp_out(ARG(1), &pp);
    RET_STD(2, hr);
}

static void screenshot(IDirect3DDevice9 *dev);
extern "C" int pad_start_held(void);
extern "C" volatile uint64_t g_pause_ns;
extern "C" void ds_pause(int) __attribute__((weak));
extern "C" int ds_diag_state(char *buf, int n) __attribute__((weak));
/* Start do controle: congela o jogo (a última imagem fica na tela e o relógio do
   jogo para); outro Start descongela */
/* Congelar: no PC pelo Start do controle; no Android pelo menu lateral do
   app (Select, botão voltar ou borda da tela), que chama nativeSetMenu. */
static volatile int g_menu_req;
#ifdef __ANDROID__
#include <jni.h>
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetMenu(JNIEnv *, jclass, jboolean on) { g_menu_req = on ? 1 : 0; }
/* imagem final (no DXVK): bit 0 = cor "viva", bit 1 = SGSR 1 */
extern "C" void atv_dxvk_set_present_mode(int mode);
extern "C" void atv_dxvk_present_size(int *out);
static volatile int g_present_mode;
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetShadowBoost(JNIEnv *, jclass, jfloat v) { g_shadow_boost.store((float)v); }
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetPresentMode(JNIEnv *, jclass, jint mode) { g_present_mode = (int)mode; atv_dxvk_set_present_mode((int)mode); }
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_HudOverlay_nativePresentSize(JNIEnv *env, jclass, jintArray out) {
    int v[4]; atv_dxvk_present_size(v);
    jint j[4] = { v[0], v[1], v[2], v[3] };
    if (env->GetArrayLength(out) >= 4) env->SetIntArrayRegion(out, 0, 4, j);
}
/* diag.log: o que o jogo desenha e o que a tela recebe, quando muda */
static void present_log(void) {
    static int last[5];
    int v[5]; atv_dxvk_present_size(v); v[4] = g_present_mode;
    if (!v[0] || !memcmp(v, last, sizeof v)) return;
    memcpy(last, v, sizeof v);
    diag("imagem", "jogo desenha %dx%d, tela recebe %dx%d, SGSR 1 %s", v[0], v[1], v[2], v[3],
         !(v[4] & 2) ? "desligado" : v[1] < v[3] ? "ligado" : "ligado, sem efeito");
}
#endif
/* Redesenho com o menu aberto: ao trocar uma opção que muda a imagem, o Java
   pede (nativeRedraw) e o jogo é solto por 2 quadros, com o relógio a 1/8, o
   som parado e o controle ignorado, e congela de novo. Assim a opção aparece na
   hora atrás do menu. */
extern "C" { volatile int g_menu_step; }
extern "C" void rt_clock_resume(uint64_t add, int slow);
extern "C" void rt_race_hold(int on);
extern "C" void rt_restyle_bars(CPU *c);
static std::atomic<int> g_redraw_req{0}, g_restyle_req{0};
static void start_freeze(CPU *c) {
    static int prev, frozen, steps;
    int now = pad_start_held();
    int edge = now && !prev; prev = now;
#ifdef __ANDROID__
    edge = g_menu_req;
#endif
    if (steps > 0) {                       /* estamos nos quadros de redesenho */
        if (edge && --steps > 0) return;
        steps = 0;
        rt_clock_resume(0, 0);             /* fim do trecho lento */
        g_menu_step = 0;
        if (!edge) frozen = 2;             /* fechou o menu no meio: solta tudo abaixo */
    }
    if (!edge && !frozen) return;
    if (!frozen) {
        fprintf(stderr, "[d3d] congelado\n");
        rt_race_hold(1);
        g_frozen = 1;
        if (ds_pause) ds_pause(1);
    }
    Uint64 t0 = SDL_GetTicks64();
    if (frozen != 2) for (;;) {
        frozen = 1;
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
            if (ev.type == SDL_QUIT) { fprintf(stderr, "[d3d] janela fechada\n"); exit(0); }
#ifdef __ANDROID__
        if (!g_menu_req) break;
        if (g_restyle_req.exchange(0)) { rt_restyle_bars(c); g_redraw_req = 1; }
        if (g_redraw_req.exchange(0)) {
            steps = 3;                     /* este Present devolve; os 2 seguintes já saem com a opção nova */
            g_menu_step = 1;
            rt_clock_resume((SDL_GetTicks64() - t0) * 1000000ull, 1);
            return;
        }
#else
        now = pad_start_held();
        if (now && !prev) { prev = now; break; }
        prev = now;
#endif
        SDL_Delay(8);
    }
    rt_clock_resume((SDL_GetTicks64() - t0) * 1000000ull, 0);
    if (ds_pause) ds_pause(0);
    fprintf(stderr, "[d3d] descongelado\n");
    rt_race_hold(0);
    g_frozen = 0;
    frozen = 0;
}
extern "C" float rt_screen_aspect(void) {
    init_modes();
    return NMODES ? (float)MODES[NMODES - 1][0] / (float)MODES[NMODES - 1][1] : 0.0f;
}
#ifdef __ANDROID__
extern "C" void atv_dxvk_set_async(int on);
extern "C" void atv_dxvk_set_pacing(int on);
extern "C" void rt_set_unlock(int on);
extern "C" void rt_post_fx_set(int what, int v);
extern "C" void rt_texts_set(int on);
extern "C" void rt_voz_set(int on);
extern "C" void rt_leg_video_set(int on);
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeRedraw(JNIEnv *, jclass) { g_redraw_req = 1; }
/* opções trocadas com o jogo aberto: 0 = assíncrono, 1 = ritmo estável,
   2 = pistas liberadas, 3 = medição do processador, 4 = estilo dos botões,
   5 = textos em português, 6 = narrador em português, 8 a 10 = cor, bloom e
   desfoque (0 original, 1 suave, 2 neutro/desligado) */
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetOption(JNIEnv *, jclass, jint what, jint v) {
    switch (what) {
    case 0: atv_dxvk_set_async(v); diag("efeitos", "assíncrono %s com o jogo aberto", v ? "ligado" : "desligado"); break;
    case 1: atv_dxvk_set_pacing(v); diag("ritmo", "ritmo estável %s com o jogo aberto", v ? "ligado" : "desligado"); break;
    case 2: rt_set_unlock(v); break;
    case 3: diag_prof(v); break;
    case 4: g_restyle_req = 1; break;
    case 5: rt_texts_set(v); break;
    case 6: rt_voz_set(v); break;
    case 7: rt_leg_video_set(v); break;
    case 8: case 9: case 10: rt_post_fx_set(what - 8, v); break;
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_HudOverlay_nativeWarn(JNIEnv *env, jclass, jstring js) {
    const char *t = env->GetStringUTFChars(js, nullptr);
    if (t) { diag("painel", "%s", t); env->ReleaseStringUTFChars(js, t); }
}
#endif
/* tempos de quadro para o painel de desempenho do Android */
#define FT_N 120
static float g_ft[FT_N];
static volatile unsigned g_ft_pos;
static volatile Uint64 g_ft_last_ms;
enum { LOW_N = 1000 };
static float g_low[LOW_N];
static volatile unsigned g_low_pos;
float low1(void) {
    unsigned n = g_low_pos < LOW_N ? g_low_pos : LOW_N, k = n / 100;
    if (k < 2) return 0;                       /* menos de 200 quadros não diz nada */
    std::vector<float> v(g_low, g_low + n);
    std::nth_element(v.begin(), v.begin() + k, v.end(), std::greater<float>());
    float s = 0; for (unsigned i = 0; i < k; i++) s += v[i];
    return s > 0 ? 1000.f * k / s : 0;
}
#ifdef __ANDROID__
extern "C" JNIEXPORT jint JNICALL Java_com_atvsfreestyle_HudOverlay_nativeFrameStats(JNIEnv *env, jclass, jfloatArray out) {
    jsize cap = env->GetArrayLength(out);
    unsigned pos = g_ft_pos, n = pos < FT_N ? pos : FT_N;
    if ((jsize)n > cap) n = (unsigned)cap;
    float tmp[FT_N];
    for (unsigned i = 0; i < n; i++) tmp[i] = g_ft[(pos - n + i) % FT_N];
    /* jogo parado (sem quadros há mais de 1 s): o último ponto vira o tempo
       parado, e o FPS cai para perto de zero */
    Uint64 idle = g_ft_last_ms ? SDL_GetTicks64() - g_ft_last_ms : 0;
    if (idle > 1000 && n > 0) tmp[n - 1] = (float)idle;
    env->SetFloatArrayRegion(out, 0, (jsize)n, tmp);
    return (jint)n;
}
/* 1% low: a média do 1% de quadros mais lentos entre os últimos 1000 de corrida
   (uns 25 s a 40 FPS), em FPS. Menu, carregamento e jogo congelado não entram. */
extern "C" JNIEXPORT jfloat JNICALL Java_com_atvsfreestyle_HudOverlay_nativeLow1(JNIEnv *, jclass) { return low1(); }
/* uso da GPU = 1 - (tempo ocioso medido pelo DXVK / tempo de relógio) */
extern "C" unsigned long long atv_dxvk_gpu_idle_us();
extern "C" JNIEXPORT jint JNICALL Java_com_atvsfreestyle_HudOverlay_nativeGpuLoad(JNIEnv *, jclass) {
    static unsigned long long prev_idle; static Uint64 prev_t;
    unsigned long long idle = atv_dxvk_gpu_idle_us();
    Uint64 t = SDL_GetPerformanceCounter();
    if (idle == ~0ull) return -1;
    jint r = -1;
    if (prev_t) {
        double wall_us = (double)(t - prev_t) * 1e6 / (double)SDL_GetPerformanceFrequency();
        double busy = wall_us > 0 ? 1.0 - (double)(idle - prev_idle) / wall_us : 0;
        if (busy < 0) busy = 0; if (busy > 1) busy = 1;
        r = (jint)(busy * 100.0 + 0.5);
    }
    prev_idle = idle; prev_t = t;
    return r;
}
#endif

/* ---------- gravador de quadros (logs/quadros.bin) ----------
   Um registro de 14 bytes por quadro, no relógio do diag.log:
   tempo (ms), duração do quadro, espera pela tela, espera em objetos
   (WaitForSingle/MultipleObjects) e no limite de FPS/sleep (em 10 µs),
   estado da corrida e marcas (bit 0 = congelado pelo menu).
   Até ~90 min a 120 FPS (cerca de 10 MB). ATV_NO_FRAMELOG=1 desliga. */
#pragma pack(push, 1)
struct FrameRec { uint32_t t_ms; uint16_t ft, present, waits, sleep; uint8_t state, flags; };
#pragma pack(pop)
static FILE *g_flog;
static int g_flog_state = 0;   /* 0 = não aberto, 1 = gravando, -1 = desligado/cheio */
static uint32_t g_flog_n;
extern "C" int rt_race_state_raw(void);
static inline uint16_t u10(uint64_t ns) { uint64_t v = ns / 10000; return (uint16_t)(v > 65535 ? 65535 : v); }
static void frame_log(double ft_ms) {
    if (g_flog_state < 0) return;
    if (g_flog_state == 0) {
        g_flog_state = -1;
        const char *dir = getenv("ATV_LOG_DIR");
        if (getenv("ATV_NO_FRAMELOG") || !dir || !*dir) return;
        std::string p = std::string(dir) + "/quadros.bin";
        g_flog = fopen(p.c_str(), "wb");
        if (!g_flog) return;
        setvbuf(g_flog, nullptr, _IOFBF, 1 << 16);
        const char hdr[8] = { 'A', 'T', 'V', 'Q', 1, (char)sizeof(FrameRec), 0, 0 };
        fwrite(hdr, 1, 8, g_flog);
        g_flog_state = 1;
    }
    static uint64_t prev[RT_WAIT_N];
    uint64_t cur[RT_WAIT_N];
    for (int k = 0; k < RT_WAIT_N; k++) cur[k] = __atomic_load_n(&rt_wait_ns[k], __ATOMIC_RELAXED);
    FrameRec r;
    r.t_ms = (uint32_t)(diag_now() * 1000.0);
    double f = ft_ms * 100.0; r.ft = (uint16_t)(f > 65535 ? 65535 : f < 0 ? 0 : f);
    r.present = u10(cur[RT_W_PRESENT] - prev[RT_W_PRESENT]);
    r.waits = u10(cur[RT_W_WAIT] - prev[RT_W_WAIT]);
    r.sleep = u10(cur[RT_W_SLEEP] - prev[RT_W_SLEEP]);
    int st = rt_race_state_raw(); r.state = (uint8_t)(st < 0 ? 255 : st);
    r.flags = (uint8_t)(g_frozen ? 1 : 0);
    memcpy(prev, cur, sizeof cur);
    fwrite(&r, sizeof r, 1, g_flog);
    if (++g_flog_n % 600 == 0) fflush(g_flog);
    if (g_flog_n >= 700000) { fclose(g_flog); g_flog = nullptr; g_flog_state = -1; diag("quadros", "gravador de quadros cheio (%u quadros); parou", g_flog_n); }
}
#ifdef __ANDROID__
extern "C" JNIEXPORT jdouble JNICALL Java_com_atvsfreestyle_HudOverlay_nativeNow(JNIEnv *, jclass) { return diag_now(); }
#endif
/* ---------- engasgos e efeitos montados ----------
   Contadores da DXVK (patch nosso): 0 montados na hora (travam), 1 ns nisso,
   2 desenhos pulados esperando o efeito ficar pronto (async), 3 montados no
   total, 4 ns no total, 5 montados em segundo plano, 6 pedidos a partir do
   arquivo de efeitos guardados, 7 receitas lidas do arquivo ao abrir. */
extern "C" void atv_dxvk_pipe_stats(uint64_t *out);
extern "C" void atv_dxvk_totals(uint64_t *out);              /* desenhos, passos, barreiras, envios, placa e DXVK ociosos (us) */
extern "C" void atv_dxvk_passes(int on, char *out, size_t n);
static void stutter_check(double ft_ms) {
    static double avg = 0; static uint64_t pp[8], pw[RT_WAIT_N]; static unsigned n_log;
    uint64_t p[8]; atv_dxvk_pipe_stats(p);
    uint64_t w[RT_WAIT_N];
    for (int k = 0; k < RT_WAIT_N; k++) w[k] = __atomic_load_n(&rt_wait_ns[k], __ATOMIC_RELAXED);
    bool longf = avg > 0 && ft_ms > 40.0 && ft_ms > avg * 2.0 && ft_ms > avg + 20.0;
    if (longf && n_log < 3000) {
        n_log++;
        double dw[RT_WAIT_N];
        for (int k = 0; k < RT_WAIT_N; k++) dw[k] = (w[k] - pw[k]) / 1e6;
        unsigned sync_n = (unsigned)(p[0] - pp[0]), skip_n = (unsigned)(p[2] - pp[2]), tot_n = (unsigned)(p[3] - pp[3]), bg_n = (unsigned)(p[5] - pp[5]), file_n = (unsigned)(p[6] - pp[6]);
        double sync_ms = (p[1] - pp[1]) / 1e6, tot_ms = (p[4] - pp[4]) / 1e6;
        /* causa provável: o maior pedaço medido */
        struct { const char *nome; double v; } c[] = {
            { "efeito montado na hora", sync_ms }, { "som (FMOD)", dw[RT_W_FMODCALL] + dw[RT_W_FMODLOCK] },
            { "espera de thread do jogo", dw[RT_W_WAIT] + dw[RT_W_CS] }, { "entrega à tela (GPU)", dw[RT_W_PRESENT] },
            { "leitura de disco", dw[RT_W_DISK] }, { "sleep", dw[RT_W_SLEEP] } };
        int best = 0; for (int i = 1; i < 6; i++) if (c[i].v > c[best].v) best = i;
        const char *causa = c[best].v >= ft_ms * 0.25 ? c[best].nome : (tot_n ? "efeitos montados em outra thread" : "processamento do jogo");
        diag("engasgo", "quadro %.0f ms (normal %.0f ms) | provável: %s | efeitos: na hora %u (%.1f ms), desenhos pulados %u, montados %u (%.1f ms), em segundo plano %u, do arquivo %u | som %.1f | threads %.1f | tela %.1f | disco %.1f",
             ft_ms, avg, causa, sync_n, sync_ms, skip_n, tot_n, tot_ms, bg_n, file_n,
             dw[RT_W_FMODCALL] + dw[RT_W_FMODLOCK], dw[RT_W_WAIT] + dw[RT_W_CS], dw[RT_W_PRESENT], dw[RT_W_DISK]);
    }
    if (ft_ms < 1000) avg = avg > 0 ? avg * 0.95 + ft_ms * 0.05 : ft_ms;
    memcpy(pp, p, sizeof p); memcpy(pw, w, sizeof w);
    /* efeitos montados: no carregamento (até começar a corrida) e durante a corrida */
    static int prev_racing = -1; static uint64_t at_start[8];
    int st = rt_race_state_raw();
    int racing = st >= 2;   /* 1 = carregando / vídeo de abertura */
    if (racing != prev_racing) {
        if (racing) {
            diag("efeitos", "corrida começou | efeitos até aqui: montados %llu (%.0f ms), em segundo plano %llu, pedidos do arquivo %llu, na hora %llu, desenhos pulados %llu",
                 (unsigned long long)p[3], p[4] / 1e6, (unsigned long long)p[5], (unsigned long long)p[6], (unsigned long long)p[0], (unsigned long long)p[2]);
            memcpy(at_start, p, sizeof p);
        } else if (prev_racing == 1) {
            diag("efeitos", "corrida terminou | montados durante a corrida %llu (%.0f ms), na hora %llu (%.0f ms), desenhos pulados %llu",
                 (unsigned long long)(p[3] - at_start[3]), (p[4] - at_start[4]) / 1e6, (unsigned long long)(p[0] - at_start[0]),
                 (p[1] - at_start[1]) / 1e6, (unsigned long long)(p[2] - at_start[2]));
        }
        prev_racing = racing;
    }
}
/* Carregamento demorado: conta o tempo na tela de carregamento da corrida
   (estado 1 sem vídeo de abertura) ou com a carga em outra thread. */
extern "C" int rt_bink_open(void);
static void loading_check(double ft_ms) {
    static double acc; static bool warned; static double t0;
    bool load = (rt_race_state_raw() == 1 && rt_bink_open() <= 0) || g_is_loading;
    if (!load) {
        if (warned) diag("carga", "carregamento demorado terminou: %.0f s no total", acc / 1000.0);
        acc = 0; warned = false; return;
    }
    if (acc == 0) t0 = diag_now();
    acc += ft_ms;
    if (acc > 15000 && !warned) {
        warned = true;
        uint64_t p[8]; atv_dxvk_pipe_stats(p);
        diag("carga", "AVISO: carregamento passou de 15 s (começou em %.1f s) | estado da corrida %d | efeitos montados até agora %llu, do arquivo %llu | disco %.0f ms no total",
             t0, rt_race_state_raw(), (unsigned long long)p[3], (unsigned long long)p[6], __atomic_load_n(&rt_wait_ns[RT_W_DISK], __ATOMIC_RELAXED) / 1e6);
    }
}
extern "C" void rt_unlock_tick(void);
extern "C" void rt_bars_tick(void);
static void after_present(CPU *c, IDirect3DDevice9 *dev) {
    g_frame++;
    rt_unlock_tick();
    rt_bars_tick();
    if (g_frame == 120) {   /* a DXVK já leu o arquivo de efeitos */
        uint64_t ps[8]; atv_dxvk_pipe_stats(ps);
        const char *dir = getenv("DXVK_STATE_CACHE_PATH");
        diag("efeitos", "pasta de efeitos: %s | receitas lidas do arquivo: %llu | pedidos a partir dele até agora: %llu",
             dir && *dir ? dir : "(padrão)", (unsigned long long)ps[7], (unsigned long long)ps[6]);
    }
    if (g_frame == 300) {
        const char *ok = getenv("ATV_DRIVER_OKFILE");
        if (ok && *ok) { FILE *f = fopen(ok, "w"); if (f) { fputs("ok\n", f); fclose(f); } }
    }
    {
        static Uint64 prev; Uint64 now = SDL_GetPerformanceCounter();
        if (prev) {
            double ft = (double)(now - prev) * 1000.0 / (double)SDL_GetPerformanceFrequency();
            g_ft[g_ft_pos % FT_N] = (float)ft; g_ft_pos++;
            int rs = rt_race_state_raw();
            if (rs >= 3 && rs <= 6 && !g_frozen && ft < 1000) { g_low[g_low_pos % LOW_N] = (float)ft; g_low_pos++; }
            frame_log(ft);
            if (!g_frozen) { stutter_check(ft); loading_check(ft); }
        }
        prev = now; g_ft_last_ms = SDL_GetTicks64();
#ifdef __ANDROID__
        present_log();
#endif
    }
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) { fprintf(stderr, "[d3d] janela fechada\n"); exit(0); }
    }
    if (!g_frozen && g_restyle_req.exchange(0)) rt_restyle_bars(c);
    start_freeze(c);
    /* estado a cada 5 s no diag.log */
    static int pass_shot, pass_shots;
    {
        static Uint64 last; static unsigned lastf;
        Uint64 now = SDL_GetTicks64();
        if (!last) { last = now; lastf = g_frame; }
        else if (now - last >= 5000) {
            char snd[200] = "-"; if (ds_diag_state) ds_diag_state(snd, sizeof snd);
            uint64_t ps[8]; atv_dxvk_pipe_stats(ps);
            diag("estado", "%.1f fps | seções críticas %u | som: %s | efeitos montados %llu (segundo plano %llu, do arquivo %llu, na hora %llu, desenhos pulados %llu)", (g_frame - lastf) * 1000.0 / (double)(now - last), rt_cs_count(), snd,
                 (unsigned long long)ps[3], (unsigned long long)ps[5], (unsigned long long)ps[6], (unsigned long long)ps[0], (unsigned long long)ps[2]);
            {   /* memória: a do app e a que sobra no aparelho */
                long rss = 0, sw = 0, av = 0, v; char ln[160];
                if (FILE *f = fopen("/proc/self/status", "r")) { while (fgets(ln, sizeof ln, f)) { if (sscanf(ln, "VmRSS: %ld", &v) == 1) rss = v; else if (sscanf(ln, "VmSwap: %ld", &v) == 1) sw = v; } fclose(f); }
                if (FILE *f = fopen("/proc/meminfo", "r")) { while (fgets(ln, sizeof ln, f)) if (sscanf(ln, "MemAvailable: %ld", &v) == 1) av = v; fclose(f); }
                diag("memória", "app %ld MB (+%ld MB em swap), livre no aparelho %ld MB", rss >> 10, sw >> 10, av >> 10);
            }
            {   /* onde a thread que desenha ficou parada nesses 5 s (ms por quadro) */
                static uint64_t prevw[RT_WAIT_N];
                double nf = g_frame > lastf ? (double)(g_frame - lastf) : 1.0, w[RT_WAIT_N], tot = 0;
                for (int k = 0; k < RT_WAIT_N; k++) { uint64_t v = __atomic_load_n(&rt_wait_ns[k], __ATOMIC_RELAXED); w[k] = (v - prevw[k]) / 1e6 / nf; prevw[k] = v; }
                for (int k = 0; k < RT_WAIT_N; k++) if (k != RT_W_FMODCALL) tot += w[k];
                double ft = (double)(now - last) / nf;
                char top[200]; rt_cs_top(top, sizeof top);
                char wtop[360]; rt_wait_top(wtop, sizeof wtop);
                diag("espera", "quadro %.2f ms: entrega à tela %.2f, travas %.2f, trava do som %.2f, esperas %.2f, sleep %.2f, disco %.2f (parado %.0f%%) | dentro do FMOD %.2f | travas: %s | esperas em: %s",
                     ft, w[RT_W_PRESENT], w[RT_W_CS], w[RT_W_FMODLOCK], w[RT_W_WAIT], w[RT_W_SLEEP], w[RT_W_DISK], ft > 0 ? 100.0 * tot / ft : 0.0, w[RT_W_FMODCALL], top[0] ? top : "-", wtop[0] ? wtop : "-");
                char cp[200]; rt_bufcopy_top(cp, sizeof cp, (unsigned)nf);
                {   /* uma vez por corrida, já com a pista carregada */
                    static int was; int in = rt_race_state();
                    if (in && !was) {
                        char mr[900]; rt_heap_report(mr, sizeof mr); diag("memória", "%s", mr);
                        unsigned cnt[K_COUNT] = {0}; uint64_t sh = 0;
                        { OBJLOCK; for (uint32_t i = 0, n = g_nobjs.load(); i < n; i++) { Obj *x = obj_at(i); if (x->host) { cnt[x->kind]++; if (x->shadow) sh += x->shadow_size; } } }
                        diag("memória", "objetos gráficos vivos: %u texturas, %u cubos, %u superfícies, %u modelos, %u índices (cópias: %u MB)",
                             cnt[K_TEX], cnt[K_CUBE], cnt[K_SURF], cnt[K_VB], cnt[K_IB], (unsigned)(sh >> 20));
                    }
                    was = in;
                }
                diag("copia", "modelos 3D gravados na memória de vídeo: %s", cp);
                char hp[200]; rt_heap_brief(hp, sizeof hp); diag("memória", "%s", hp);
                static uint64_t prevt[6]; uint64_t t[6]; atv_dxvk_totals(t);
                double us = (double)(now - last) * 10.0;   /* 1% do intervalo */
                diag("placa", "por quadro: %.0f desenhos, %.1f passos, %.1f barreiras, %.1f envios | placa ocupada %.0f%%, thread do DXVK %.0f%%",
                     (t[0] - prevt[0]) / nf, (t[1] - prevt[1]) / nf, (t[2] - prevt[2]) / nf, (t[3] - prevt[3]) / nf,
                     100.0 - (t[4] - prevt[4]) / us, 100.0 - (t[5] - prevt[5]) / us);
                memcpy(prevt, t, sizeof t);
                /* retrato de um quadro da corrida, 3 vezes por sessão, com 30 s entre elas */
                static int races; races = rt_race_state() ? races + 1 : 0;
                if (races % 6 == 3 && pass_shots < 3) { pass_shots++; pass_shot = 1 + 1; atv_dxvk_passes(1, nullptr, 0); }
            }
            last = now; lastf = g_frame;
        }
    }
    if (pass_shot && --pass_shot == 0) {
        static char p[6400]; atv_dxvk_passes(0, p, sizeof p);
        diag("placa", "passos de um quadro (L lê, C apaga, S guarda, - nada): %s", p);
    }
    static const char *shots = getenv("ATV_SHOT");
    if (shots) {
        char key[32]; snprintf(key, sizeof key, ",%u,", g_frame);
        std::string list = std::string(",") + shots + ",";
        if (list.find(key) != std::string::npos) screenshot(dev);
    }
    if (g_trace && g_frame % 300 == 0) fprintf(stderr, "[d3d] quadro %u\n", g_frame);
    /* ATV_SHOT_SEC=N: uma captura a cada N segundos de relógio (para trechos lentos) */
    static const char *every = getenv("ATV_SHOT_SEC");
    if (every) {
        static Uint64 next;
        Uint64 now = SDL_GetTicks64();
        if (!next) next = now + (Uint64)(atof(every) * 1000);
        else if (now >= next) { screenshot(dev); next = now + (Uint64)(atof(every) * 1000); }
    }
}
extern "C" void perf_frame_end(double hz);
extern "C" void perf_frame_begin(void);
static double refresh_hz(void) {
    static double hz; static Uint64 at;
    Uint64 now = SDL_GetTicks64();
    if (!at || now - at > 5000) {
        at = now; SDL_DisplayMode m;
        int di = g_window ? SDL_GetWindowDisplayIndex(g_window) : 0;
        if (SDL_GetCurrentDisplayMode(di < 0 ? 0 : di, &m) == 0 && m.refresh_rate > 0) hz = m.refresh_rate;
        if (hz <= 0) hz = 60;
    }
    return hz;
}

/* ---------- limite de FPS (menu do app) ----------
   Espera até a hora marcada de cada quadro, com o relógio absoluto (sem
   acumular erro): o frametime fica fixo. Se a tela do celular já está na
   mesma taxa do limite (fps_gate.h), a própria tela (vsync) segura o ritmo e não há
   espera aqui (duas esperas do mesmo período brigariam). 0 = sem limite. */
static std::atomic<int> g_fps_limit{0};
static std::atomic<float> g_panel_hz{0.f};
#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetFpsLimit(JNIEnv *, jclass, jint f) {
    int old = g_fps_limit.exchange((int)f);
    if (old != (int)f) diag("fps", "limite de FPS: %s", f > 0 ? std::to_string((int)f).c_str() : "sem limite");
}
extern "C" JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetPanelHz(JNIEnv *, jclass, jfloat hz) {
    float old = g_panel_hz.exchange((float)hz);
    if (old < hz - 0.5f || old > hz + 0.5f) diag("fps", "tela do celular a %.0f Hz", (double)hz);
}
#endif
/* fora da corrida (menus, garagem, abertura) mais que 60 só esquenta o celular */
enum { MENU_FPS = 60 };
static int fps_limit_now(void) {
    int L = g_fps_limit.load(std::memory_order_relaxed);
    return rt_race_state_raw() < 0 && (L <= 0 || L > MENU_FPS) ? MENU_FPS : L;
}
extern "C" void atv_dxvk_set_period(int64_t ns);
extern "C" void atv_dxvk_timing(int *out);
extern "C" int atv_dxvk_cmdpool(char *out, size_t n);
extern "C" int atv_dxvk_cycle_ns(void);
extern "C" void atv_dxvk_set_midflush(int on);
/* intervalo pedido entre dois quadros (ns), 0 = sem limite: usado pelo passo do
   jogo (overrides.c) e pela entrega com hora marcada (DXVK, atv_pacer.h) */
extern "C" int64_t rt_frame_period(void) {
    int L = fps_limit_now(); if (L <= 0) return 0;
    int64_t P = 1000000000ll / L; int c = atv_dxvk_cycle_ns();
    if (c <= 0) return P;
    /* 40 FPS numa tela de 119,9 Hz: sem acertar o limite com a volta de verdade,
       a cada poucos segundos um quadro fica uma volta a mais ou a menos */
    int64_t k = (P + c / 2) / c, q = k * c;
    return k > 0 && llabs(q - P) * 200 < P ? q : P;
}
/* O quadro vai para a placa em duas partes ou só no fim? Nos primeiros 80 s de
   corrida os dois se alternam a cada 10 s; fica o de duas partes, a não ser que
   ele tenha saído mais do ritmo. */
static struct { int on = 1, n = 0, done = 0; int seen[2] = { 0, 0 }, bad[2] = { 0, 0 }; } g_half;
static int half_send(void) { return g_half.on; }
static void half_send_block(int seen, int bad) {
    if (g_half.done) return;
    g_half.seen[g_half.on] += seen; g_half.bad[g_half.on] += bad;
    if (++g_half.n < 8) g_half.on ^= 1;
    else {
        double a = 100.0 * g_half.bad[0] / std::max(1, g_half.seen[0]), b = 100.0 * g_half.bad[1] / std::max(1, g_half.seen[1]);
        g_half.on = b <= a + 1.0; g_half.done = 1;
        diag("tela", "fora do ritmo: %.1f%% com envio só no fim, %.1f%% em duas partes; ficou %s", a, b, g_half.on ? "em duas partes" : "só no fim");
    }
    atv_dxvk_set_midflush(g_half.on);
}
/* a cada 10 s de corrida, quantos quadros apareceram fora do ritmo na tela */
static void timing_log(void) {
    static const char *const ST[] = { "sem suporte no aparelho", "medindo", "ligada", "desligada (não ajudou)" };
    static int st0 = -9, p[8]; static Uint64 at; static bool was;
    int v[8]; atv_dxvk_timing(v);
    if (v[0] != st0) { st0 = v[0]; diag("tela", "entrega com hora marcada: %s (folga %.1f ms, volta da tela %.2f ms)", ST[v[0] + 1], v[1] / 1e3, v[2] / 1e3); }
    static bool pool; char t[160];
    if (!pool && atv_dxvk_cmdpool(t, sizeof t)) { pool = true; diag("placa", "%s", t); }
    int st = rt_race_state_raw(); bool in = st >= 3 && st <= 6; Uint64 now = SDL_GetTicks64();
    if (in && was && now - at < 10000) return;
    if (was && v[3] - p[3] > 100)
        diag("tela", "%d quadros medidos, %.1f%% fora do ritmo; %d com hora marcada, %.1f%% atrasados (%d prontos a tempo); folga %.1f ms, volta %.4f ms, envio %s", v[3] - p[3], 100.0 * (v[4] - p[4]) / (v[3] - p[3]),
             v[5] - p[5], v[5] > p[5] ? 100.0 * (v[6] - p[6]) / (v[5] - p[5]) : 0.0, v[7] - p[7], v[1] / 1e3, atv_dxvk_cycle_ns() / 1e6, half_send() ? "em duas partes" : "só no fim");
    if (was && in && v[3] - p[3] > 100) half_send_block(v[3] - p[3], v[4] - p[4]);
    was = in; at = now; memcpy(p, v, sizeof p);
}
static void fps_limiter(void) {
    static uint64_t next;
    int L = fps_limit_now();
    atv_dxvk_set_period(rt_frame_period());
    timing_log();
    if (L <= 0) { next = 0; return; }
    static FpsGate gate; static int held = -1;
    uint64_t period = (uint64_t)rt_frame_period(), now = rt_mono_ns();
    float ph = g_panel_hz.load(std::memory_order_relaxed);
    int cyc = atv_dxvk_cycle_ns();
    bool h = gate.panel_holds(L, ph, cyc, now);
    if (h != held) { held = h; diag("fps", "limite de %d FPS seguro %s (Android informa %.0f Hz, volta medida %.2f ms)", L, h ? "pela tela" : "pelo aplicativo", (double)ph, cyc / 1e6); }
    if (h) { next = 0; return; }
    if (!next || now > next + period) { next = now + period; return; }   /* começo ou atraso grande: recomeça */
    if (now < next) {
        struct timespec ts; ts.tv_sec = (time_t)(next / 1000000000ull); ts.tv_nsec = (long)(next % 1000000000ull);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) { }
        RT_WAIT_ADD(RT_W_SLEEP, rt_mono_ns() - now);
    }
    next += period;
}
/* meta da dica de desempenho: o limite de FPS ou, sem limite, 60. Até a 0.52 era
   a taxa da tela: 120 com o jogo a 45-60, ou seja, clock no máximo o tempo todo.
   Não é um limite: quadros mais rápidos que isso continuam saindo. */
enum { FREE_GOAL_FPS = 60 };
static double target_hz(void) {
    double hz = refresh_hz(); int L = fps_limit_now();
    if (L <= 0) L = FREE_GOAL_FPS;
    return L < hz ? L : hz;
}
static void s_DevPresent(CPU *c, Obj *o) {
    IDirect3DDevice9 *dev = (IDirect3DDevice9 *)o->host;
    perf_frame_end(target_hz());
    loading_throttle();
    fps_limiter();
    c->wait_main = 1;
    uint64_t pt0 = rt_mono_ns();
    HRESULT hr = dev->Present(ARG(1) ? (const RECT *)(M + ARG(1)) : nullptr,
                              ARG(2) ? (const RECT *)(M + ARG(2)) : nullptr, nullptr, nullptr);
    RT_WAIT_ADD(RT_W_PRESENT, rt_mono_ns() - pt0);
    perf_frame_begin();
    if (FAILED(hr) && diag_once("present")) diag("d3d", "Present falhou: 0x%08x", (unsigned)hr);
    after_present(c, dev);
    RET_STD(5, hr);
}
static void s_SwapPresent(CPU *c, Obj *o) {
    IDirect3DSwapChain9 *sc = (IDirect3DSwapChain9 *)o->host;
    perf_frame_end(target_hz());
    loading_throttle();
    fps_limiter();
    c->wait_main = 1;
    uint64_t pt0 = rt_mono_ns();
    HRESULT hr = sc->Present(ARG(1) ? (const RECT *)(M + ARG(1)) : nullptr,
                             ARG(2) ? (const RECT *)(M + ARG(2)) : nullptr, nullptr, nullptr, ARG(5));
    RT_WAIT_ADD(RT_W_PRESENT, rt_mono_ns() - pt0);
    perf_frame_begin();
    IDirect3DDevice9 *dev = nullptr; sc->GetDevice(&dev);
    if (dev) { after_present(c, dev); dev->Release(); }
    RET_STD(6, hr);
}
static void s_GetPresentParameters(CPU *c, Obj *o) {
    D3DPRESENT_PARAMETERS pp;
    HRESULT hr = ((IDirect3DSwapChain9 *)o->host)->GetPresentParameters(&pp);
    if (SUCCEEDED(hr)) { pp_out(ARG(1), &pp); WR32(ARG(1) + 28, 0x00010010u); WR32(ARG(1) + 32, pp.Windowed); }
    RET_STD(2, hr);
}
static void s_CreateAdditionalSwapChain(CPU *c, Obj *o) {
    D3DPRESENT_PARAMETERS pp; pp_in(ARG(1), &pp);
    IDirect3DSwapChain9 *sc = nullptr;
    HRESULT hr = ((IDirect3DDevice9 *)o->host)->CreateAdditionalSwapChain(&pp, &sc);
    WR32(ARG(2), SUCCEEDED(hr) ? wrap(sc, K_SWAP) : 0);
    RET_STD(3, hr);
}
static void s_GetCreationParameters(CPU *c, Obj *o) {
    D3DDEVICE_CREATION_PARAMETERS p;
    HRESULT hr = ((IDirect3DDevice9 *)o->host)->GetCreationParameters(&p);
    WR32(ARG(1), p.AdapterOrdinal); WR32(ARG(1) + 4, p.DeviceType); WR32(ARG(1) + 8, 0x00010010u);
    WR32(ARG(1) + 12, p.BehaviorFlags);
    RET_STD(2, hr);
}
static void s_Clear(CPU *c, Obj *o) {
    float z; uint32_t zb = ARG(5); memcpy(&z, &zb, 4);
    HRESULT hr = ((IDirect3DDevice9 *)o->host)->Clear(ARG(1), ARG(2) ? (const D3DRECT *)(M + ARG(2)) : nullptr,
                                                      ARG(3), ARG(4), z, ARG(6));
    RET_STD(7, hr);
}
static void s_SetNPatchMode(CPU *c, Obj *o) {
    float f; uint32_t b = ARG(1); memcpy(&f, &b, 4);
    RET_STD(2, ((IDirect3DDevice9 *)o->host)->SetNPatchMode(f));
}
static void s_GetNPatchMode(CPU *c, Obj *o) {
    /* retorno float vai para ST(0) no x86 */
    float f = ((IDirect3DDevice9 *)o->host)->GetNPatchMode();
    c->top--; c->st[c->top] = f;
    c->esp += 8;
}
static void s_GetContainer(CPU *c, Obj *o) {
    void *out = nullptr;
    const IID &iid = *(const IID *)(M + ARG(1));
    HRESULT hr = ((IDirect3DSurface9 *)o->host)->GetContainer(iid, &out);
    if (SUCCEEDED(hr) && out) {
        Kind k = K_TEX;
        if (iid == __uuidof(IDirect3DDevice9)) k = K_DEV;
        else if (iid == __uuidof(IDirect3DSwapChain9)) k = K_SWAP;
        else k = kind_of_resource((IUnknown *)out);
        WR32(ARG(2), wrap((IUnknown *)out, k));
    } else if (ARG(2)) WR32(ARG(2), 0);
    RET_STD(3, hr);
}
static void s_GetDC(CPU *c, Obj *o) { RET_STD(2, D3DERR_INVALIDCALL); }

/* --- tamanhos de formato --- */
static bool is_block(D3DFORMAT f, uint32_t *bytes) {
    switch ((uint32_t)f) {
    case D3DFMT_DXT1: *bytes = 8; return true;
    case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: *bytes = 16; return true;
    case MAKEFOURCC('A', 'T', 'I', '1'): *bytes = 8; return true;
    case MAKEFOURCC('A', 'T', 'I', '2'): *bytes = 16; return true;
    default: return false;
    }
}
static uint32_t bytes_pp(D3DFORMAT f) {
    switch (f) {
    case D3DFMT_R8G8B8: return 3;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_A8B8G8R8: case D3DFMT_X8B8G8R8: case D3DFMT_A2R10G10B10:
    case D3DFMT_A2B10G10R10: case D3DFMT_G16R16: case D3DFMT_R32F: case D3DFMT_G16R16F: case D3DFMT_D24S8:
    case D3DFMT_D24X8: case D3DFMT_D32: case D3DFMT_Q8W8V8U8: case D3DFMT_V16U16: return 4;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_A8L8:
    case D3DFMT_R16F: case D3DFMT_D16: case D3DFMT_V8U8: case D3DFMT_L16: case D3DFMT_A8R3G3B2:
    case D3DFMT_X4R4G4B4: return 2;
    case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_P8: case D3DFMT_A4L4: case D3DFMT_R3G3B2: return 1;
    case D3DFMT_A16B16G16R16: case D3DFMT_A16B16G16R16F: case D3DFMT_G32R32F: return 8;
    case D3DFMT_A32B32G32R32F: return 16;
    default: return 4;
    }
}
/* linhas e bytes por linha de uma região w x h */
static void region_layout(D3DFORMAT f, uint32_t w, uint32_t h, uint32_t *rows, uint32_t *rowbytes) {
    uint32_t bb;
    if (is_block(f, &bb)) { *rows = (h + 3) / 4; *rowbytes = ((w + 3) / 4) * bb; }
    else { *rows = h; *rowbytes = w * bytes_pp(f); }
}

/* Trava uma região: o host devolve (pitch, bits); o convidado recebe uma
   cópia na memória dele, que volta para o host no Unlock. */
static uint32_t lock_region(Obj *o, uint32_t key, uint8_t *bits, uint32_t pitch, uint32_t rows, uint32_t rowbytes,
                            uint32_t slices, uint32_t slicepitch, uint32_t flags, uint32_t slack = 0) {
    LockRec l{};
    l.key = key; l.host = bits; l.pitch = pitch; l.rows = rows; l.rowbytes = rowbytes;
    l.slices = slices ? slices : 1; l.slicepitch = slicepitch; l.flags = flags;
    uint32_t span = rows ? (rows - 1) * pitch + rowbytes : 0;
    l.size = slices > 1 ? (slices - 1) * slicepitch + span : span;
    l.shadow = rt_malloc((l.size ? l.size : 4) + slack);
    if (!(flags & D3DLOCK_DISCARD) && l.size) memcpy(M + l.shadow, bits, l.size);
    o->locks.push_back(l);
    return l.shadow;
}
static void unlock_region(Obj *o, uint32_t key) {
    for (size_t i = o->locks.size(); i-- > 0;) {
        LockRec &l = o->locks[i];
        if (l.key != key) continue;
        if (!(l.flags & D3DLOCK_READONLY) && l.size) memcpy(l.host, M + l.shadow, l.size);
        /* o ponteiro que o jogo recebeu no Lock morre aqui; se ele ainda escrever nele, a armadilha de rt.c diz quem fez este Unlock */
        if (CPU *c = rt_cur_cpu()) rt_free_note(c, l.shadow);
        rt_free(l.shadow);
        o->locks.erase(o->locks.begin() + (long)i);
        return;
    }
}
/* Pedaço da imagem a travar. O jogo (0x5fcc88) passa direita e baixo já com 1 a
   menos (x+w-1, y+h-1) e depois grava w x h pontos. No Windows o ponteiro é o da
   imagem inteira e a sobra cai no lugar certo; aqui o jogo recebe uma cópia só
   do pedaço, e a última linha era gravada por cima do bloco vizinho da memória
   (1453 vezes num teste de 30 min) e nunca chegava à placa. O pedaço cresce 1
   linha e 1 coluna, até a borda da imagem; o que o jogo não gravar volta igual,
   porque a cópia começa com o conteúdo atual. Formatos em blocos de 4x4 não
   mudam (a conta deles já arredonda para cima). */
struct LockArea {
    RECT rc; bool part; uint32_t w, h;
    LockArea(uint32_t prect, D3DFORMAT f, uint32_t fullw, uint32_t fullh, uint32_t flags) : rc{}, part(prect != 0), w(fullw), h(fullh) {
        if (!part) return;
        rc.left = (LONG)RD32(prect); rc.top = (LONG)RD32(prect + 4); rc.right = (LONG)RD32(prect + 8); rc.bottom = (LONG)RD32(prect + 12);
        uint32_t bb;
        if (!is_block(f, &bb) && !(flags & D3DLOCK_DISCARD)) {
            if (rc.right < (LONG)fullw) rc.right++;
            if (rc.bottom < (LONG)fullh) rc.bottom++;
        }
        w = (uint32_t)(rc.right - rc.left); h = (uint32_t)(rc.bottom - rc.top);
    }
    const RECT *ptr() const { return part ? &rc : nullptr; }
    uint32_t slack(INT pitch) const { return part ? (uint32_t)pitch : 0; }   /* folga: uma linha a mais nunca alcança o vizinho */
};

static void rect_size(uint32_t prect, uint32_t fullw, uint32_t fullh, uint32_t *w, uint32_t *h) {
    if (prect) { *w = RD32(prect + 8) - RD32(prect); *h = RD32(prect + 12) - RD32(prect + 4); }
    else { *w = fullw; *h = fullh; }
}

/* IDirect3DSurface9::LockRect(D3DLOCKED_RECT*, const RECT*, flags) */
static void s_SurfLockRect(CPU *c, Obj *o) {
    IDirect3DSurface9 *s = (IDirect3DSurface9 *)o->host;
    D3DSURFACE_DESC d; s->GetDesc(&d);
    D3DLOCKED_RECT lr;
    LockArea a(ARG(2), d.Format, d.Width, d.Height, ARG(3));
    HRESULT hr = s->LockRect(&lr, a.ptr(), ARG(3));
    if (SUCCEEDED(hr)) {
        uint32_t rows, rb; region_layout(d.Format, a.w, a.h, &rows, &rb);
        uint32_t g = lock_region(o, 0, (uint8_t *)lr.pBits, (uint32_t)lr.Pitch, rows, rb, 1, 0, ARG(3), a.slack(lr.Pitch));
        WR32(ARG(1), (uint32_t)lr.Pitch); WR32(ARG(1) + 4, g);
    }
    RET_STD(4, hr);
}
static void s_SurfUnlockRect(CPU *c, Obj *o) {
    unlock_region(o, 0);
    RET_STD(1, ((IDirect3DSurface9 *)o->host)->UnlockRect());
}
/* IDirect3DTexture9::LockRect(level, D3DLOCKED_RECT*, const RECT*, flags) */
static void s_TexLockRect(CPU *c, Obj *o) {
    IDirect3DTexture9 *t = (IDirect3DTexture9 *)o->host;
    D3DSURFACE_DESC d; t->GetLevelDesc(ARG(1), &d);
    D3DLOCKED_RECT lr;
    LockArea a(ARG(3), d.Format, d.Width, d.Height, ARG(4));
    HRESULT hr = t->LockRect(ARG(1), &lr, a.ptr(), ARG(4));
    if (SUCCEEDED(hr)) {
        uint32_t rows, rb; region_layout(d.Format, a.w, a.h, &rows, &rb);
        uint32_t g = lock_region(o, ARG(1), (uint8_t *)lr.pBits, (uint32_t)lr.Pitch, rows, rb, 1, 0, ARG(4), a.slack(lr.Pitch));
        WR32(ARG(2), (uint32_t)lr.Pitch); WR32(ARG(2) + 4, g);
    }
    RET_STD(5, hr);
}
static void s_TexUnlockRect(CPU *c, Obj *o) {
    unlock_region(o, ARG(1));
    RET_STD(2, ((IDirect3DTexture9 *)o->host)->UnlockRect(ARG(1)));
}
/* IDirect3DCubeTexture9::LockRect(face, level, D3DLOCKED_RECT*, const RECT*, flags) */
static void s_CubeLockRect(CPU *c, Obj *o) {
    IDirect3DCubeTexture9 *t = (IDirect3DCubeTexture9 *)o->host;
    D3DSURFACE_DESC d; t->GetLevelDesc(ARG(2), &d);
    D3DLOCKED_RECT lr;
    LockArea a(ARG(4), d.Format, d.Width, d.Height, ARG(5));
    HRESULT hr = t->LockRect((D3DCUBEMAP_FACES)ARG(1), ARG(2), &lr, a.ptr(), ARG(5));
    if (SUCCEEDED(hr)) {
        uint32_t rows, rb; region_layout(d.Format, a.w, a.h, &rows, &rb);
        uint32_t g = lock_region(o, ARG(1) * 64 + ARG(2), (uint8_t *)lr.pBits, (uint32_t)lr.Pitch, rows, rb, 1, 0, ARG(5), a.slack(lr.Pitch));
        WR32(ARG(3), (uint32_t)lr.Pitch); WR32(ARG(3) + 4, g);
    }
    RET_STD(6, hr);
}
static void s_CubeUnlockRect(CPU *c, Obj *o) {
    unlock_region(o, ARG(1) * 64 + ARG(2));
    RET_STD(3, ((IDirect3DCubeTexture9 *)o->host)->UnlockRect((D3DCUBEMAP_FACES)ARG(1), ARG(2)));
}
/* volumes: D3DLOCKED_BOX {RowPitch, SlicePitch, pBits}; D3DBOX {Left,Top,Right,Bottom,Front,Back} */
static void box_lock(CPU *c, Obj *o, D3DVOLUME_DESC &d, D3DLOCKED_BOX &lb, uint32_t gbox, uint32_t gpbox, uint32_t key, uint32_t flags) {
    uint32_t w = d.Width, h = d.Height, dp = d.Depth;
    if (gpbox) { w = RD32(gpbox + 8) - RD32(gpbox); h = RD32(gpbox + 12) - RD32(gpbox + 4); dp = RD32(gpbox + 20) - RD32(gpbox + 16); }
    uint32_t rows, rb; region_layout(d.Format, w, h, &rows, &rb);
    uint32_t g = lock_region(o, key, (uint8_t *)lb.pBits, (uint32_t)lb.RowPitch, rows, rb, dp, (uint32_t)lb.SlicePitch, flags);
    WR32(gbox, (uint32_t)lb.RowPitch); WR32(gbox + 4, (uint32_t)lb.SlicePitch); WR32(gbox + 8, g);
}
static void s_VolTexLockBox(CPU *c, Obj *o) {
    IDirect3DVolumeTexture9 *t = (IDirect3DVolumeTexture9 *)o->host;
    D3DVOLUME_DESC d; t->GetLevelDesc(ARG(1), &d);
    D3DLOCKED_BOX lb;
    HRESULT hr = t->LockBox(ARG(1), &lb, ARG(3) ? (const D3DBOX *)(M + ARG(3)) : nullptr, ARG(4));
    if (SUCCEEDED(hr)) box_lock(c, o, d, lb, ARG(2), ARG(3), ARG(1), ARG(4));
    RET_STD(5, hr);
}
static void s_VolTexUnlockBox(CPU *c, Obj *o) {
    unlock_region(o, ARG(1));
    RET_STD(2, ((IDirect3DVolumeTexture9 *)o->host)->UnlockBox(ARG(1)));
}
static void s_VolLockBox(CPU *c, Obj *o) {
    IDirect3DVolume9 *v = (IDirect3DVolume9 *)o->host;
    D3DVOLUME_DESC d; v->GetDesc(&d);
    D3DLOCKED_BOX lb;
    HRESULT hr = v->LockBox(&lb, ARG(2) ? (const D3DBOX *)(M + ARG(2)) : nullptr, ARG(3));
    if (SUCCEEDED(hr)) box_lock(c, o, d, lb, ARG(1), ARG(2), 0, ARG(3));
    RET_STD(4, hr);
}
static void s_VolUnlockBox(CPU *c, Obj *o) {
    unlock_region(o, 0);
    RET_STD(1, ((IDirect3DVolume9 *)o->host)->UnlockBox());
}

/* Vertex/index buffer: cópia completa e persistente na memória do convidado */
static inline HRESULT buf_lock(Obj *o, uint32_t off, uint32_t size, void **bits, uint32_t flags) {
    return o->kind == K_VB ? ((IDirect3DVertexBuffer9 *)o->host)->Lock(off, size, bits, flags)
                           : ((IDirect3DIndexBuffer9 *)o->host)->Lock(off, size, bits, flags);
}
static inline HRESULT buf_unlock(Obj *o) {
    return o->kind == K_VB ? ((IDirect3DVertexBuffer9 *)o->host)->Unlock() : ((IDirect3DIndexBuffer9 *)o->host)->Unlock();
}
/* O jogo costuma travar o buffer inteiro (0, 0) para gravar um pedaço, e a
   cópia no Unlock levava o buffer inteiro. Nos lugares em que dá para saber o
   pedaço só pela pilha, trava e copia só ele:
   - 0x5633c0: marca de pneu; acrescenta 2 pontas de 48 bytes num buffer de
     2,6 MB (0x28B000), várias vezes por quadro;
   - 0x61c6e0: "escrever n bytes na posição p" (Lock + memcpy + Unlock).
   Na entrada do Lock: [esp] retorno, 5 argumentos, 1 variável de quem chamou.
   Devolve 0 quando não conhece o chamador. */
static int buf_hint(CPU *c, uint32_t total, uint32_t *off, uint32_t *size) {
    uint32_t ra = RD32(c->esp), a, n;
    if (ra == 0x0061c6d1u) {
        if (RD32(c->esp + 28) != 0x005633d1u) return 0;
        a = (RD32(c->esi + 4) + RD32(c->esi + 8)) * 48u; n = 96;
    } else if (ra == 0x0061c701u) {
        n = RD32(c->esp + 24 + 0x10); a = RD32(c->esp + 24 + 0x14);
    } else return 0;
    if (!n || a >= total || n > total - a) return 0;   /* fora do buffer: caminho normal */
    *off = a; *size = n;
    return 1;
}
/* bytes copiados para a GPU e os 4 lugares do jogo que mais copiaram (diag) */
static uint32_t g_cp_ra[4]; static uint64_t g_cp_b[4], g_cp_tot; static uint32_t g_cp_n;
void rt_bufcopy_top(char *out, size_t n, unsigned frames) {
    double q = frames ? 1.0 / frames : 1.0;
    size_t k = (size_t)snprintf(out, n, "%.0f KB/quadro em %.1f travas", g_cp_tot * q / 1024, g_cp_n * q);
    for (int i = 0; i < 4 && k < n; i++) if (g_cp_ra[i])
        k += (size_t)snprintf(out + k, n - k, "%s%08x %.0f KB", i ? ", " : ": ", g_cp_ra[i], g_cp_b[i] * q / 1024);
    memset(g_cp_ra, 0, sizeof g_cp_ra); memset(g_cp_b, 0, sizeof g_cp_b); g_cp_tot = 0; g_cp_n = 0;
}
static inline void cp_note(const CPU *c, uint32_t ra, uint32_t size) {
    if (!c->wait_main) return;   /* só a thread que desenha */
    g_cp_tot += size; g_cp_n++;
    int j = -1, lo = 0;
    for (int i = 0; i < 4; i++) { if (g_cp_ra[i] == ra) { j = i; break; } if (g_cp_b[i] < g_cp_b[lo]) lo = i; }
    if (j < 0) { j = lo; g_cp_ra[j] = ra; g_cp_b[j] = 0; }
    g_cp_b[j] += size;
}
static void s_BufLock(CPU *c, Obj *o) {
    if (!o->shadow) {
        uint32_t t;
        if (o->kind == K_VB) { D3DVERTEXBUFFER_DESC d; ((IDirect3DVertexBuffer9 *)o->host)->GetDesc(&d); t = d.Size; }
        else { D3DINDEXBUFFER_DESC d; ((IDirect3DIndexBuffer9 *)o->host)->GetDesc(&d); t = d.Size; }
        o->shadow = rt_malloc(t ? t : 4); o->shadow_size = t; memset(M + o->shadow, 0, t);
    }
    const uint32_t total = o->shadow_size, flags = ARG(4);
    uint32_t hoff = ARG(1), hsize = ARG(2), off = hoff, size = hsize;
    uint32_t gptr;                                     /* o que o jogo recebe: sempre a posição que ele pediu */
    if (!(flags & (D3DLOCK_READONLY | D3DLOCK_DISCARD)) && !off && !size && buf_hint(c, total, &off, &size)) {
        gptr = o->shadow; hoff = off; hsize = size;
    } else {
        if (off > total) off = total;
        if (!size || size > total - off) size = total - off;
        gptr = o->shadow + off;
    }
    void *bits = nullptr;
    HRESULT hr = buf_lock(o, hoff, hsize, &bits, flags);
    if (SUCCEEDED(hr)) {
        LockRec l{};
        l.key = off; l.host = (uint8_t *)bits; l.size = size; l.flags = flags;
        l.shadow = 0; l.pitch = RD32(c->esp);          /* buffers: pitch guarda quem travou (diag) */
        if (flags & D3DLOCK_READONLY) memcpy(M + o->shadow + off, bits, size);
        o->locks.push_back(l);
        WR32(ARG(3), gptr);
    } else WR32(ARG(3), 0);
    RET_STD(5, hr);
}
static void s_BufUnlock(CPU *c, Obj *o) {
    if (!o->locks.empty()) {
        LockRec l = o->locks.back(); o->locks.pop_back();
        if (!(l.flags & D3DLOCK_READONLY)) { memcpy(l.host, M + o->shadow + l.key, l.size); cp_note(c, l.pitch, l.size); }
    }
    RET_STD(1, buf_unlock(o));
}

/* ---------- vtables ---------- */
static void set_special(Kind k, const char *name, Special f) {
    const IfaceInfo &I = IFACES[k];
    for (int i = 0; i < I.n; i++) if (!strcmp(I.sig[i].name, name)) g_special[k][i] = f;
}
static void init_bridge() {
    if (g_vtbl[K_D3D]) return;
    g_trace_d3d = getenv("ATV_TRACE_D3D") != nullptr;
    for (int k = 0; k < K_XBUF; k++) {
        const IfaceInfo &I = IFACES[k];
        uint32_t vt = rt_malloc(4 * I.n);
        std::string dll = std::string("d3d9:") + I.name;
        for (int i = 0; i < I.n; i++)
            WR32(vt + 4 * i, imp_register_host(strdup(dll.c_str()), I.sig[i].name, br_dispatch, (uint32_t)(k << 8 | i)));
        g_vtbl[k] = vt;
        set_special((Kind)k, "QueryInterface", s_QueryInterface);
        set_special((Kind)k, "AddRef", s_AddRef);
        set_special((Kind)k, "Release", s_Release);
    }
    set_special(K_D3D, "CreateDevice", s_CreateDevice);
    set_special(K_D3D, "GetAdapterMonitor", s_GetAdapterMonitor);
    set_special(K_D3D, "GetAdapterModeCount", s_GetAdapterModeCount);
    set_special(K_D3D, "EnumAdapterModes", s_EnumAdapterModes);
    set_special(K_D3D, "GetAdapterDisplayMode", s_GetAdapterDisplayMode);
    set_special(K_DEV, "Reset", s_Reset);
    set_special(K_DEV, "EndStateBlock", s_StateBlock);
    set_special(K_SB, "Apply", s_StateBlock);
    set_special(K_DEV, "Present", s_DevPresent);
    set_special(K_DEV, "Clear", s_Clear);
    set_special(K_DEV, "CreatePixelShader", s_CreatePixelShader);
    set_special(K_DEV, "SetPixelShader", s_SetPixelShader);
    set_special(K_DEV, "SetPixelShaderConstantF", s_SetPixelShaderConstantF);
#define SF(name) set_special(K_DEV, #name, f_##name)
    SF(SetRenderState); SF(SetSamplerState); SF(SetTextureStageState); SF(SetVertexShaderConstantF); SF(SetVertexShader);
    SF(SetVertexDeclaration); SF(SetIndices); SF(SetStreamSource); SF(DrawPrimitive); SF(DrawIndexedPrimitive); SF(SetTexture);
#undef SF
    static const char *const pfx[3] = { "ATV_COR", "ATV_BLOOM", "ATV_DESFOQUE" };   /* no Android, o menu manda pelo nativeSetOption */
    for (int i = 0; i < 3; i++) if (const char *e = getenv(pfx[i])) rt_post_fx_set(i, atoi(e));
    if (const char *e = getenv("ATV_SHADOW_BOOST")) g_shadow_boost.store((float)atof(e));
    set_special(K_DEV, "SetNPatchMode", s_SetNPatchMode);
    set_special(K_DEV, "GetNPatchMode", s_GetNPatchMode);
    set_special(K_DEV, "GetCreationParameters", s_GetCreationParameters);
    set_special(K_DEV, "CreateAdditionalSwapChain", s_CreateAdditionalSwapChain);
    set_special(K_SWAP, "Present", s_SwapPresent);
    set_special(K_SWAP, "GetPresentParameters", s_GetPresentParameters);
    set_special(K_SURF, "LockRect", s_SurfLockRect);
    set_special(K_SURF, "UnlockRect", s_SurfUnlockRect);
    set_special(K_SURF, "GetContainer", s_GetContainer);
    set_special(K_SURF, "GetDC", s_GetDC);
    set_special(K_SURF, "ReleaseDC", s_GetDC);
    set_special(K_VOL, "LockBox", s_VolLockBox);
    set_special(K_VOL, "UnlockBox", s_VolUnlockBox);
    set_special(K_VOL, "GetContainer", s_GetContainer);
    set_special(K_TEX, "LockRect", s_TexLockRect);
    set_special(K_TEX, "UnlockRect", s_TexUnlockRect);
    set_special(K_CUBE, "LockRect", s_CubeLockRect);
    set_special(K_CUBE, "UnlockRect", s_CubeUnlockRect);
    set_special(K_VTEX, "LockBox", s_VolTexLockBox);
    set_special(K_VTEX, "UnlockBox", s_VolTexUnlockBox);
    set_special(K_VB, "Lock", s_BufLock);
    set_special(K_VB, "Unlock", s_BufUnlock);
    set_special(K_IB, "Lock", s_BufLock);
    set_special(K_IB, "Unlock", s_BufUnlock);
    /* conferência: todo argumento 'V' precisa de tratador especial */
    for (int k = 0; k < K_XBUF; k++)
        for (int i = 0; i < IFACES[k].n; i++)
            if (strchr(IFACES[k].sig[i].sig, 'V') && !g_special[k][i])
                fprintf(stderr, "[d3d] aviso: %s::%s sem tratador\n", IFACES[k].name, IFACES[k].sig[i].name);
}

/* ---------- captura de tela (ATV_SHOT=10,200 -> quadros 10 e 200) ---------- */
static void screenshot(IDirect3DDevice9 *dev) {
    IDirect3DSurface9 *bb = nullptr, *off = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return;
    D3DSURFACE_DESC d; bb->GetDesc(&d);
    if (SUCCEEDED(dev->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &off, nullptr)) &&
        SUCCEEDED(dev->GetRenderTargetData(bb, off))) {
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(off->LockRect(&lr, nullptr, D3DLOCK_READONLY))) {
            const char *dir = getenv("ATV_SHOT_DIR");
            char path[512]; snprintf(path, sizeof path, "%s/quadro_%05u.ppm", dir ? dir : ".", g_frame);
            FILE *f = fopen(path, "wb");
            if (f) {
                fprintf(f, "P6\n%u %u\n255\n", d.Width, d.Height);
                for (uint32_t y = 0; y < d.Height; y++) {
                    const uint8_t *row = (const uint8_t *)lr.pBits + (size_t)y * lr.Pitch;
                    for (uint32_t x = 0; x < d.Width; x++) { uint8_t px[3] = { row[4 * x + 2], row[4 * x + 1], row[4 * x] }; fwrite(px, 1, 3, f); }
                }
                fclose(f);
                fprintf(stderr, "[d3d] captura: %s\n", path);
            }
            off->UnlockRect();
        }
    }
    if (off) off->Release();
    bb->Release();
}

/* ---------- ID3DXBuffer (resultado do compilador de shaders) ---------- */
static uint32_t g_xbuf_vtbl;
static void xb_QueryInterface(CPU *c) { RET_STD(3, E_NOINTERFACE); }
static void xb_AddRef(CPU *c) { uint32_t r = RD32(ARG(0) + 4) + 1; WR32(ARG(0) + 4, r); RET_STD(1, r); }
static void xb_Release(CPU *c) {
    uint32_t o = ARG(0), r = RD32(o + 4) - 1; WR32(o + 4, r);
    if (!r) { rt_free(RD32(o + 8)); rt_free(o); }
    RET_STD(1, r);
}
static void xb_GetBufferPointer(CPU *c) { RET_STD(1, RD32(ARG(0) + 8)); }
static void xb_GetBufferSize(CPU *c) { RET_STD(1, RD32(ARG(0) + 12)); }
static uint32_t make_xbuffer(const void *data, uint32_t size) {
    if (!g_xbuf_vtbl) {
        g_xbuf_vtbl = rt_malloc(20);
        ImpFn f[5] = { xb_QueryInterface, xb_AddRef, xb_Release, xb_GetBufferPointer, xb_GetBufferSize };
        const char *n[5] = { "QueryInterface", "AddRef", "Release", "GetBufferPointer", "GetBufferSize" };
        for (int i = 0; i < 5; i++) WR32(g_xbuf_vtbl + 4 * i, imp_register_host("d3dx:ID3DXBuffer", n[i], f[i], 0));
    }
    uint32_t o = rt_malloc(16), b = rt_malloc(size ? size : 4);
    memcpy(M + b, data, size);
    WR32(o, g_xbuf_vtbl); WR32(o + 4, 1); WR32(o + 8, b); WR32(o + 12, size);
    return o;
}

/* ---------- driver de vídeo importado pelo usuário (libadrenotools) ----------
   O app (Java) passa ATV_DRIVER_DIR (pasta interna com o .so do driver),
   ATV_DRIVER_NAME (nome do .so), ATV_DRIVER_LABEL (nome para o log) e
   ATV_NATIVE_LIB_DIR (onde ficam os ganchos do adrenotools). Abre o driver,
   e passa à DXVK o vkGetInstanceProcAddr dele (ATV_VK_GIPA) e a janela nativa
   (ATV_ANW) para ela criar a superfície pelo driver novo. Se falhar, segue
   com o driver do sistema. */
#ifdef __ANDROID__
#include <SDL2/SDL_syswm.h>
#include <dlfcn.h>
#include <adrenotools/driver.h>
static void load_custom_driver(void) {
    const char *dir = getenv("ATV_DRIVER_DIR"), *name = getenv("ATV_DRIVER_NAME"), *hook = getenv("ATV_NATIVE_LIB_DIR");
    const char *label = getenv("ATV_DRIVER_LABEL");
    if (!dir || !*dir || !name || !*name || !hook) { diag("driver", "driver de vídeo: do sistema"); return; }
    std::string d = std::string(dir) + "/";
    void *h = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr, hook, d.c_str(), name, nullptr, nullptr);
    void *gipa = h ? dlsym(h, "vkGetInstanceProcAddr") : nullptr;
    SDL_SysWMinfo wi; SDL_VERSION(&wi.version);
    void *anw = (g_window && SDL_GetWindowWMInfo(g_window, &wi)) ? (void *)wi.info.android.window : nullptr;
    if (!gipa || !anw) {
        diag("driver", "driver importado \"%s\" não abriu (%s); usando o driver do sistema", label ? label : name, !h ? dlerror() : !gipa ? "sem vkGetInstanceProcAddr" : "sem janela nativa");
        return;
    }
    char buf[32];
    snprintf(buf, sizeof buf, "%llx", (unsigned long long)(uintptr_t)gipa); setenv("ATV_VK_GIPA", buf, 1);
    snprintf(buf, sizeof buf, "%llx", (unsigned long long)(uintptr_t)anw); setenv("ATV_ANW", buf, 1);
    diag("driver", "driver de vídeo importado: %s (%s)", label ? label : name, name);
}
#endif

/* ---------- funções exportadas: d3d9.dll / d3dx9_38.dll ---------- */
extern "C" IDirect3D9 *WINAPI Direct3DCreate9(UINT);
static void x_Direct3DCreate9(CPU *c) {
    init_bridge();
    host_window(); /* o DXVK pergunta ao SDL as extensões Vulkan */
#ifdef __ANDROID__
    { static bool once; if (!once) { once = true; load_custom_driver();
        diag("dxvk", "DXVK assíncrono (gplasync): %s", getenv("DXVK_ASYNC") && !strcmp(getenv("DXVK_ASYNC"), "0") ? "desligado" : "ligado"); } }
#endif
    IDirect3D9 *d = nullptr;
    try {
        d = Direct3DCreate9(ARG(0));
    } catch (...) {
        d = nullptr;
    }
    if (!d) {
        fprintf(stderr, "[d3d] Direct3DCreate9 falhou: o driver Vulkan não atende ao DXVK (veja o log do d3d9)\n");
        video_failed();
    }
    fprintf(stderr, "[d3d] Direct3DCreate9(%u) -> DXVK %p\n", ARG(0), (void *)d);
    RET_STD(1, d ? wrap(d, K_D3D) : 0);
}

/* DDS -> textura (DXT1/3/5 e formatos sem compressão comuns) */
static D3DFORMAT dds_format(const uint8_t *pf) {
    uint32_t flags, fourcc, bits, r, g, b, a;
    memcpy(&flags, pf + 4, 4); memcpy(&fourcc, pf + 8, 4); memcpy(&bits, pf + 12, 4);
    memcpy(&r, pf + 16, 4); memcpy(&g, pf + 20, 4); memcpy(&b, pf + 24, 4); memcpy(&a, pf + 28, 4);
    if (flags & 4) return (D3DFORMAT)fourcc;
    if (bits == 32) return (flags & 1) && a ? (r == 0xFF ? D3DFMT_A8B8G8R8 : D3DFMT_A8R8G8B8) : D3DFMT_X8R8G8B8;
    if (bits == 24) return D3DFMT_R8G8B8;
    if (bits == 16) {
        if (a == 0xF000) return D3DFMT_A4R4G4B4;
        if (a == 0x8000) return D3DFMT_A1R5G5B5;
        if (r == 0xFF && a == 0xFF00) return D3DFMT_A8L8;
        return D3DFMT_R5G6B5;
    }
    if (bits == 8) return (flags & 2) && !r ? D3DFMT_A8 : D3DFMT_L8;
    return D3DFMT_A8R8G8B8;
}
static uint32_t level_bytes(D3DFORMAT f, uint32_t w, uint32_t h, uint32_t *rows, uint32_t *rowbytes) {
    region_layout(f, w, h, rows, rowbytes);
    return *rows * *rowbytes;
}
static void copy_level(uint8_t *dst, uint32_t pitch, const uint8_t *src, uint32_t rows, uint32_t rowbytes) {
    for (uint32_t y = 0; y < rows; y++) memcpy(dst + (size_t)y * pitch, src + (size_t)y * rowbytes, rowbytes);
}
static HRESULT white_texture(IDirect3DDevice9 *dev, IUnknown **out);
/* ---- descompressão DXT -> A8R8G8B8 (texturas sem mipmaps do menu: no Adreno
   elas apareciam transparentes) ---- */
static uint32_t rgb565(uint16_t v) {
    uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}
static void dxt_color_block(const uint8_t *q, uint32_t *out /*16*/, bool dxt1) {
    uint16_t c0 = (uint16_t)(q[0] | q[1] << 8), c1 = (uint16_t)(q[2] | q[3] << 8);
    uint32_t c[4]; c[0] = rgb565(c0); c[1] = rgb565(c1);
    auto mix = [](uint32_t a, uint32_t b, int wa, int wb, int d) {
        uint32_t r = 0;
        for (int sh = 0; sh <= 16; sh += 8) r |= ((((a >> sh) & 255) * wa + ((b >> sh) & 255) * wb) / d) << sh;
        return r;
    };
    bool four = !dxt1 || c0 > c1;
    if (four) { c[2] = mix(c[0], c[1], 2, 1, 3) | 0xFF000000u; c[3] = mix(c[0], c[1], 1, 2, 3) | 0xFF000000u; }
    else { c[2] = mix(c[0], c[1], 1, 1, 2) | 0xFF000000u; c[3] = 0; }
    c[0] |= 0xFF000000u; c[1] |= 0xFF000000u;
    uint32_t bits = (uint32_t)q[4] | q[5] << 8 | q[6] << 16 | (uint32_t)q[7] << 24;
    for (int i = 0; i < 16; i++) out[i] = c[(bits >> (2 * i)) & 3];
}
static bool dxt_decode(D3DFORMAT f, const uint8_t *src, uint32_t w, uint32_t h, std::vector<uint32_t> &px) {
    bool d1 = f == D3DFMT_DXT1, d3 = f == D3DFMT_DXT2 || f == D3DFMT_DXT3, d5 = f == D3DFMT_DXT4 || f == D3DFMT_DXT5;
    if (!d1 && !d3 && !d5) return false;
    px.assign((size_t)w * h, 0);
    uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, bs = d1 ? 8 : 16;
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++) {
            const uint8_t *q = src + (size_t)(by * bw + bx) * bs;
            uint32_t col[16], alpha[16];
            dxt_color_block(d1 ? q : q + 8, col, d1);
            for (int i = 0; i < 16; i++) alpha[i] = col[i] >> 24;
            if (d3) for (int i = 0; i < 16; i++) { uint32_t n = (q[i / 2] >> (4 * (i & 1))) & 15; alpha[i] = n * 17; }
            if (d5) {
                uint32_t a0 = q[0], a1 = q[1], a[8]; a[0] = a0; a[1] = a1;
                if (a0 > a1) for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a0 + i * a1) / 7;
                else { for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a0 + i * a1) / 5; a[6] = 0; a[7] = 255; }
                uint64_t bits = 0; for (int i = 0; i < 6; i++) bits |= (uint64_t)q[2 + i] << (8 * i);
                for (int i = 0; i < 16; i++) alpha[i] = a[(bits >> (3 * i)) & 7];
            }
            for (int i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < w && y < h) px[(size_t)y * w + x] = (col[i] & 0xFFFFFFu) | alpha[i] << 24;
            }
        }
    return true;
}
static HRESULT tex_from_dds(IDirect3DDevice9 *dev, const uint8_t *p, uint32_t size, bool want_cube, IUnknown **out, Kind *k) {
    if (size < 128 || memcmp(p, "DDS ", 4)) return D3DXERR_INVALIDDATA;
    uint32_t h, w, depth, mips, caps2;
    memcpy(&h, p + 12, 4); memcpy(&w, p + 16, 4); memcpy(&depth, p + 24, 4); memcpy(&mips, p + 28, 4);
    memcpy(&caps2, p + 112, 4);
    if (!mips) mips = 1;
    D3DFORMAT fmt = dds_format(p + 76);
    if (getenv("ATV_TEXLOG")) fprintf(stderr, "[d3d] DDS %ux%u mips=%u fmt=0x%x cubo=%d\n", w, h, mips, (unsigned)fmt, (caps2 & 0x200) != 0);
    const uint8_t *data = p + 128, *end = p + size;
    bool cube = (caps2 & 0x200) != 0;
    if (cube || want_cube) {
        IDirect3DCubeTexture9 *t = nullptr;
        HRESULT hr = dev->CreateCubeTexture(w, mips, 0, fmt, D3DPOOL_MANAGED, &t, nullptr);
        if (FAILED(hr)) return hr;
        for (int face = 0; face < 6; face++)
            for (uint32_t l = 0; l < mips; l++) {
                uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1, rows, rb;
                uint32_t n = level_bytes(fmt, lw, lh, &rows, &rb);
                if (data + n > end) break;
                D3DLOCKED_RECT lr;
                if (SUCCEEDED(t->LockRect((D3DCUBEMAP_FACES)face, l, &lr, nullptr, 0))) {
                    copy_level((uint8_t *)lr.pBits, lr.Pitch, data, rows, rb);
                    t->UnlockRect((D3DCUBEMAP_FACES)face, l);
                }
                data += n;
            }
        *out = t; *k = K_CUBE;
        return S_OK;
    }
#ifdef __ANDROID__
    static bool decode_mip1 = !getenv("ATV_KEEP_DXT");
#else
    static bool decode_mip1 = getenv("ATV_DECODE_DXT") != nullptr;
#endif
    if (mips == 1 && decode_mip1) {
        uint32_t rows, rb; uint32_t n = level_bytes(fmt, w, h, &rows, &rb);
        std::vector<uint32_t> px;
        if (data + n <= end && dxt_decode(fmt, data, w, h, px)) {
            IDirect3DTexture9 *t = nullptr;
            HRESULT hr = dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr);
            if (SUCCEEDED(hr)) {
                D3DLOCKED_RECT lr;
                if (SUCCEEDED(t->LockRect(0, &lr, nullptr, 0))) {
                    copy_level((uint8_t *)lr.pBits, lr.Pitch, (const uint8_t *)px.data(), h, w * 4);
                    t->UnlockRect(0);
                }
                *out = t; *k = K_TEX;
                return S_OK;
            }
        }
    }
    IDirect3DTexture9 *t = nullptr;
    HRESULT hr = dev->CreateTexture(w, h, mips, 0, fmt, D3DPOOL_MANAGED, &t, nullptr);
    if (FAILED(hr)) { fprintf(stderr, "[d3d] DDS %ux%u fmt=0x%x: CreateTexture falhou\n", w, h, fmt); return hr; }
    for (uint32_t l = 0; l < mips; l++) {
        uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1, rows, rb;
        uint32_t n = level_bytes(fmt, lw, lh, &rows, &rb);
        if (data + n > end) break;
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(t->LockRect(l, &lr, nullptr, 0))) {
            copy_level((uint8_t *)lr.pBits, lr.Pitch, data, rows, rb);
            t->UnlockRect(l);
        }
        data += n;
    }
    *out = t; *k = K_TEX;
    return S_OK;
}
static HRESULT white_texture(IDirect3DDevice9 *dev, IUnknown **out) {
    IDirect3DTexture9 *t = nullptr;
    HRESULT hr = dev->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr);
    if (SUCCEEDED(hr)) {
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(t->LockRect(0, &lr, nullptr, 0))) { *(uint32_t *)lr.pBits = 0xFFFFFFFFu; t->UnlockRect(0); }
    }
    *out = t;
    return hr;
}
/* D3DXCreateTextureFromFileInMemory(device, pSrcData, SrcDataSize, ppTexture) */
static void x_CreateTexFromMem(CPU *c) {
    IUnknown *t = nullptr; Kind k = K_TEX;
    HRESULT hr = tex_from_dds((IDirect3DDevice9 *)host_of(ARG(0)), M + ARG(1), ARG(2), false, &t, &k);
    WR32(ARG(3), SUCCEEDED(hr) ? wrap(t, k) : 0);
    RET_STD(4, hr);
}
static void x_CreateCubeFromMem(CPU *c) {
    IUnknown *t = nullptr; Kind k = K_CUBE;
    HRESULT hr = tex_from_dds((IDirect3DDevice9 *)host_of(ARG(0)), M + ARG(1), ARG(2), true, &t, &k);
    WR32(ARG(3), SUCCEEDED(hr) ? wrap(t, k) : 0);
    RET_STD(4, hr);
}
static HRESULT tex_from_file(IDirect3DDevice9 *dev, const char *wpath, IUnknown **t, Kind *k) {
    char p[4096]; rt_map_path(wpath, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "[d3d] textura não encontrada: %s\n", wpath); diag("d3d", "textura não encontrada: %s (%s)", wpath, p); return D3DXERR_INVALIDDATA; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> buf((size_t)n);
    size_t got = fread(buf.data(), 1, (size_t)n, f);
    fclose(f);
    HRESULT hr = tex_from_dds(dev, buf.data(), (uint32_t)got, false, t, k);
    if (FAILED(hr)) { fprintf(stderr, "[d3d] textura em formato não suportado (só DDS): %s\n", wpath); diag("d3d", "textura em formato não suportado, trocada por branca: %s", wpath); *k = K_TEX; hr = white_texture(dev, t); }
    return hr;
}
/* D3DXCreateTextureFromFileA(device, pSrcFile, ppTexture) */
static void x_CreateTexFromFile(CPU *c) {
    IUnknown *t = nullptr; Kind k = K_TEX;
    HRESULT hr = tex_from_file((IDirect3DDevice9 *)host_of(ARG(0)), STR(ARG(1)), &t, &k);
    WR32(ARG(2), SUCCEEDED(hr) ? wrap(t, k) : 0);
    RET_STD(3, hr);
}
/* D3DXCreateTextureFromFileExA: 14 argumentos, ppTexture é o último */
static void x_CreateTexFromFileEx(CPU *c) {
    IUnknown *t = nullptr; Kind k = K_TEX;
    HRESULT hr = tex_from_file((IDirect3DDevice9 *)host_of(ARG(0)), STR(ARG(1)), &t, &k);
    if (ARG(11)) memset(M + ARG(11), 0, 28);
    WR32(ARG(13), SUCCEEDED(hr) ? wrap(t, k) : 0);
    RET_STD(14, hr);
}
/* D3DXLoadSurfaceFromMemory(pDestSurface, pDestPalette, pDestRect, pSrcMemory, SrcFormat,
                             SrcPitch, pSrcPalette, pSrcRect, Filter, ColorKey) */
static uint32_t read_px(D3DFORMAT f, const uint8_t *p) {
    switch (f) {
    case D3DFMT_A8: return (uint32_t)p[0] << 24 | 0xFFFFFF;
    case D3DFMT_L8: return 0xFF000000u | p[0] * 0x010101u;
    case D3DFMT_A8L8: return (uint32_t)p[1] << 24 | p[0] * 0x010101u;
    case D3DFMT_X8R8G8B8: { uint32_t v; memcpy(&v, p, 4); return v | 0xFF000000u; }
    case D3DFMT_A8B8G8R8: { uint32_t v; memcpy(&v, p, 4); return (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16; }
    case D3DFMT_R8G8B8: return 0xFF000000u | p[2] << 16 | p[1] << 8 | p[0];
    default: { uint32_t v; memcpy(&v, p, 4); return v; }
    }
}
static void write_px(D3DFORMAT f, uint8_t *p, uint32_t v) {
    switch (f) {
    case D3DFMT_A8: p[0] = (uint8_t)(v >> 24); break;
    case D3DFMT_L8: p[0] = (uint8_t)(((v >> 16 & 0xFF) + (v >> 8 & 0xFF) + (v & 0xFF)) / 3); break;
    case D3DFMT_A8L8: p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)(v >> 24); break;
    case D3DFMT_A8B8G8R8: { uint32_t o = (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16; memcpy(p, &o, 4); break; }
    case D3DFMT_A4R4G4B4: { uint16_t o = (uint16_t)((v >> 28) << 12 | (v >> 20 & 0xF) << 8 | (v >> 12 & 0xF) << 4 | (v >> 4 & 0xF)); memcpy(p, &o, 2); break; }
    default: memcpy(p, &v, 4); break;
    }
}
static void x_LoadSurfaceFromMemory(CPU *c) {
    IDirect3DSurface9 *s = (IDirect3DSurface9 *)host_of(ARG(0));
    D3DFORMAT sf = (D3DFORMAT)ARG(4);
    uint32_t spitch = ARG(5), srect = ARG(7);
    if (!s || !srect) { RET_STD(10, D3DERR_INVALIDCALL); return; }
    D3DSURFACE_DESC d; s->GetDesc(&d);
    uint32_t sx = RD32(srect), sy = RD32(srect + 4), w = RD32(srect + 8) - sx, h = RD32(srect + 12) - sy;
    uint32_t dw, dh; rect_size(ARG(2), d.Width, d.Height, &dw, &dh);
    if (dw < w) w = dw;
    if (dh < h) h = dh;
    D3DLOCKED_RECT lr;
    HRESULT hr = s->LockRect(&lr, ARG(2) ? (const RECT *)(M + ARG(2)) : nullptr, 0);
    if (FAILED(hr)) { RET_STD(10, hr); return; }
    const uint8_t *src = M + ARG(3);
    uint32_t bb;
    if (sf == d.Format) {
        uint32_t rows, rb; region_layout(sf, w, h, &rows, &rb);
        uint32_t ox = is_block(sf, &bb) ? (sx / 4) * bb : sx * bytes_pp(sf), oy = is_block(sf, &bb) ? sy / 4 : sy;
        for (uint32_t y = 0; y < rows; y++) memcpy((uint8_t *)lr.pBits + (size_t)y * lr.Pitch, src + (size_t)(oy + y) * spitch + ox, rb);
    } else if (!is_block(sf, &bb) && !is_block(d.Format, &bb)) {
        /* linha a linha, com a escolha do formato fora do laço dos pixels */
        uint32_t sb = bytes_pp(sf), db = bytes_pp(d.Format);
        std::vector<uint32_t> row(w);
        for (uint32_t y = 0; y < h; y++) {
            const uint8_t *sp = src + (size_t)(sy + y) * spitch + (size_t)sx * sb;
            uint8_t *dp = (uint8_t *)lr.pBits + (size_t)y * lr.Pitch;
            uint32_t *r = row.data();
            switch (sf) {
            case D3DFMT_A8R8G8B8: memcpy(r, sp, (size_t)w * 4); break;
            case D3DFMT_X8R8G8B8: memcpy(r, sp, (size_t)w * 4); for (uint32_t x = 0; x < w; x++) r[x] |= 0xFF000000u; break;
            case D3DFMT_A8B8G8R8: memcpy(r, sp, (size_t)w * 4); for (uint32_t x = 0; x < w; x++) { uint32_t v = r[x]; r[x] = (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16; } break;
            case D3DFMT_L8: for (uint32_t x = 0; x < w; x++) r[x] = 0xFF000000u | sp[x] * 0x010101u; break;
            case D3DFMT_A8: for (uint32_t x = 0; x < w; x++) r[x] = (uint32_t)sp[x] << 24 | 0xFFFFFF; break;
            default: for (uint32_t x = 0; x < w; x++) r[x] = read_px(sf, sp + (size_t)x * sb); break;
            }
            switch (d.Format) {
            case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: memcpy(dp, r, (size_t)w * 4); break;
            case D3DFMT_A8B8G8R8: for (uint32_t x = 0; x < w; x++) { uint32_t v = r[x]; v = (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16; memcpy(dp + 4 * x, &v, 4); } break;
            default: for (uint32_t x = 0; x < w; x++) write_px(d.Format, dp + (size_t)x * db, r[x]); break;
            }
        }
    } else {
        static int warned;
        if (!warned++) fprintf(stderr, "[d3d] D3DXLoadSurfaceFromMemory: conversão %u -> %u não suportada\n", sf, d.Format);
        { char k[64]; snprintf(k, sizeof k, "lsfm:%u:%u", sf, (unsigned)d.Format); if (diag_once(k)) diag("d3d", "D3DXLoadSurfaceFromMemory: conversão %u -> %u não suportada (imagem fica vazia)", sf, (unsigned)d.Format); }
    }
    s->UnlockRect();
    RET_STD(10, S_OK);
}
/* D3DXCompileShader(pSrc, SrcLen, pDefines, pInclude, pFunctionName, pProfile, Flags,
                     ppShader, ppErrorMsgs, ppConstantTable) */
static void x_CompileShader(CPU *c) {
    const char *entry = ARG(4) ? STR(ARG(4)) : "main", *prof = ARG(5) ? STR(ARG(5)) : "ps_2_0";
    if (const char *dump = getenv("ATV_DUMP_SHADERS")) {
        static int n;
        char path[512]; snprintf(path, sizeof path, "%s/shader_%02d_%s.hlsl", dump, n++, prof);
        if (FILE *f = fopen(path, "w")) {
            for (uint32_t d = ARG(2); d && RD32(d); d += 8)
                fprintf(f, "#define %s %s\n", STR(RD32(d)), RD32(d + 4) ? STR(RD32(d + 4)) : "");
            fwrite(M + ARG(0), 1, ARG(1), f);
            fclose(f);
        }
    }
    if (ARG(8)) WR32(ARG(8), 0);
    if (ARG(9)) WR32(ARG(9), 0);
    if (hlsl_compile) {
        uint32_t code = 0, size = 0; char err[512] = "";
        uint32_t hr = hlsl_compile(STR(ARG(0)), ARG(1), entry, prof, ARG(2), &code, &size, err, sizeof err);
        if (!hr) {
            if (ARG(7)) WR32(ARG(7), make_xbuffer(M + code, size));
            rt_free(code);
            RET_STD(10, 0);
            return;
        }
        fprintf(stderr, "[d3d] D3DXCompileShader %s (%s) falhou: %s\n", entry, prof, err);
        diag("d3d", "shader %s (%s) não compilou, usando substituto: %s", entry, prof, err);
    }
    /* Sem compilador HLSL: devolve um shader substituto válido, para o jogo
       seguir (a imagem fica errada nesses materiais até haver compilador). */
    static int warned;
    if (!warned++) fprintf(stderr, "[d3d] D3DXCompileShader: sem compilador HLSL; usando shaders substitutos\n");
    static const uint32_t ps[] = { 0xFFFF0200u, 0x02000001u, 0x800F0800u, 0xA0E40000u, 0x0000FFFFu };
    static const uint32_t vs[] = { 0xFFFE0101u, 0x0000001Fu, 0x80000000u, 0x900F0000u,
                                   0x00000001u, 0xC00F0000u, 0x90E40000u, 0x0000FFFFu };
    bool is_ps = prof[0] == 'p';
    if (ARG(7)) WR32(ARG(7), is_ps ? make_xbuffer(ps, sizeof ps) : make_xbuffer(vs, sizeof vs));
    RET_STD(10, S_OK);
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

extern "C" ImpFn d3d_lookup(const char *name) {
    static const struct { const char *n; ImpFn f; } t[] = {
        { "DirectInput8Create", input_DirectInput8Create },
        { "XInputGetState", input_XInputGetState }, { "XInputSetState", input_XInputSetState },
        { "XInputGetCapabilities", input_XInputGetCapabilities },
        { "#2", input_XInputGetState }, { "#3", input_XInputSetState }, { "#4", input_XInputGetCapabilities },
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
    for (auto &e : t) if (!strcmp(e.n, name)) return e.f;
    return nullptr;
}
