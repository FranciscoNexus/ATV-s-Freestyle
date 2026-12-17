/* WINMM waveOut sobre o áudio do SDL: o FMOD (fmodex.dll recompilada) escreve
   blocos PCM com waveOutWrite e acompanha a posição/flags WHDR_DONE. Um único
   dispositivo; o callback do SDL consome os cabeçalhos na ordem. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "rt.h"

void rt_set_event(uint32_t h); /* imports.c */

enum { WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_INQUEUE = 0x10 };
#define QMAX 256
static struct {
    SDL_AudioDeviceID dev;
    uint32_t cbtype, cb, frame_bytes;
    uint32_t q[QMAX]; int qh, qt;   /* cabeçalhos (endereços do convidado) */
    uint32_t off;                   /* deslocamento dentro do cabeçalho atual */
    uint64_t played;                /* bytes tocados desde o open/reset */
    int open;
} wo;
static int dbg = -1;

static void audio_cb(void *ud, Uint8 *out, int len) {
    (void)ud;
    int pos = 0;
    while (pos < len && wo.qh != wo.qt) {
        uint32_t h = wo.q[wo.qh];
        uint32_t data = RD32(h), blen = RD32(h + 4);
        uint32_t n = blen - wo.off; if (n > (uint32_t)(len - pos)) n = (uint32_t)(len - pos);
        memcpy(out + pos, M + data + wo.off, n);
        pos += (int)n; wo.off += n; wo.played += n;
        if (wo.off >= blen) {
            WR32(h + 16, (RD32(h + 16) & ~WHDR_INQUEUE) | WHDR_DONE);
            wo.qh = (wo.qh + 1) % QMAX; wo.off = 0;
            if (wo.cbtype == 0x50000u && wo.cb) rt_set_event(wo.cb); /* CALLBACK_EVENT */
        }
    }
    if (pos < len) memset(out + pos, 0, (size_t)(len - pos)); /* falta de dados: silêncio */
}

void wo_waveOutGetNumDevs(CPU *c) { RET_STD(0, 1); }
/* WAVEOUTCAPSA */
void wo_waveOutGetDevCapsA(CPU *c) {
    uint32_t p = ARG(1), sz = ARG(2);
    if (sz >= 52) {
        memset(M + p, 0, 52);
        WR16(p, 1); WR16(p + 2, 1); WR32(p + 4, 0x100);
        memcpy(M + p + 8, "ATV's Freestyle (SDL)", 22);
        WR32(p + 40, 0xFFFFF); WR16(p + 44, 2); WR32(p + 48, 0x2C); /* VOLUME|LRVOLUME|POSITION */
    }
    RET_STD(3, 0);
}
/* waveOutOpen(phwo, dev, pwfx, cb, inst, flags) */
void wo_waveOutOpen(CPU *c) {
    uint32_t phwo = ARG(0), fx = ARG(2), cb = ARG(3), flags = ARG(5);
    uint16_t tag = RD16(fx), ch = RD16(fx + 2), bits = RD16(fx + 14);
    uint32_t rate = RD32(fx + 4);
    if (dbg < 0) dbg = getenv("ATV_AUDIO_DEBUG") != NULL;
    fprintf(stderr, "[audio] waveOutOpen tag=%u ch=%u %uHz %ubits cb=%08x flags=%08x\n", tag, ch, rate, bits, cb, flags);
    if (tag != 1 && tag != 3 && tag != 0xFFFE) { RET_STD(6, 32); return; } /* WAVERR_BADFORMAT */
    if (flags & 1) { RET_STD(6, 0); return; } /* WAVE_FORMAT_QUERY */
    if (wo.open) { RET_STD(6, 4); return; }   /* MMSYSERR_ALLOCATED */
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "[audio] SDL audio: %s\n", SDL_GetError()); RET_STD(6, 2); return;
    }
    SDL_AudioSpec want, have; memset(&want, 0, sizeof want);
    want.freq = (int)rate; want.channels = (Uint8)ch; want.samples = 1024; want.callback = audio_cb;
    want.format = bits == 8 ? AUDIO_U8 : bits == 32 ? (tag == 1 ? AUDIO_S32LSB : AUDIO_F32LSB) : AUDIO_S16LSB;
    wo.dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!wo.dev) { fprintf(stderr, "[audio] SDL_OpenAudioDevice: %s\n", SDL_GetError()); RET_STD(6, 2); return; }
    wo.cbtype = flags & 0x70000u; wo.cb = cb; wo.frame_bytes = (uint32_t)ch * bits / 8;
    wo.qh = wo.qt = 0; wo.off = 0; wo.played = 0; wo.open = 1;
    if (phwo) WR32(phwo, 0x0A0D1000u);
    SDL_PauseAudioDevice(wo.dev, 0);
    RET_STD(6, 0);
}
void wo_waveOutClose(CPU *c) {
    if (wo.open) { SDL_CloseAudioDevice(wo.dev); wo.open = 0; }
    RET_STD(1, 0);
}
void wo_waveOutPrepareHeader(CPU *c) { uint32_t h = ARG(1); WR32(h + 16, (RD32(h + 16) | WHDR_PREPARED) & ~WHDR_DONE); RET_STD(3, 0); }
void wo_waveOutUnprepareHeader(CPU *c) { uint32_t h = ARG(1); WR32(h + 16, RD32(h + 16) & ~WHDR_PREPARED); RET_STD(3, 0); }
void wo_waveOutWrite(CPU *c) {
    uint32_t h = ARG(1);
    if (!wo.open) { RET_STD(3, 5); return; }
    SDL_LockAudioDevice(wo.dev);
    int nt = (wo.qt + 1) % QMAX;
    if (nt == wo.qh) { SDL_UnlockAudioDevice(wo.dev); RET_STD(3, 7); return; } /* fila cheia */
    WR32(h + 16, (RD32(h + 16) & ~WHDR_DONE) | WHDR_INQUEUE);
    wo.q[wo.qt] = h; wo.qt = nt;
    SDL_UnlockAudioDevice(wo.dev);
    { static int n; if (dbg && n++ < 5) fprintf(stderr, "[audio] waveOutWrite %u bytes\n", RD32(h + 4)); }
    RET_STD(3, 0);
}
void wo_waveOutReset(CPU *c) {
    if (wo.open) {
        SDL_LockAudioDevice(wo.dev);
        while (wo.qh != wo.qt) { uint32_t h = wo.q[wo.qh]; WR32(h + 16, (RD32(h + 16) & ~WHDR_INQUEUE) | WHDR_DONE); wo.qh = (wo.qh + 1) % QMAX; }
        wo.off = 0; wo.played = 0;
        SDL_UnlockAudioDevice(wo.dev);
    }
    RET_STD(1, 0);
}
/* MMTIME: wType + união; TIME_MS=1, TIME_SAMPLES=2, TIME_BYTES=4 */
void wo_waveOutGetPosition(CPU *c) {
    uint32_t p = ARG(1);
    uint64_t b = wo.played;
    uint32_t type = RD32(p);
    if (type == 2 && wo.frame_bytes) WR32(p + 4, (uint32_t)(b / wo.frame_bytes));
    else { WR32(p, 4); WR32(p + 4, (uint32_t)b); }
    RET_STD(3, 0);
}
void wo_waveOutPause(CPU *c) { if (wo.open) SDL_PauseAudioDevice(wo.dev, 1); RET_STD(1, 0); }
void wo_waveOutRestart(CPU *c) { if (wo.open) SDL_PauseAudioDevice(wo.dev, 0); RET_STD(1, 0); }

/* ===================== DirectSound 8 sobre SDL =====================
   O FMOD Ex escolhe a saída DSOUND no Windows: enumera os drivers, cria um
   buffer secundário em loop, consulta o cursor de reprodução e escreve com
   Lock/Unlock. O buffer fica na memória do convidado; o callback do SDL lê a
   partir do cursor de reprodução. */
typedef struct { const char *name; ImpFn fn; uint32_t nargs; } DsMethod;
static void ds_ok(CPU *c) { RET_STD(imp_cur_data(), 0); }
static void ds_addref(CPU *c) { uint32_t r = RD32(ARG(0) + 4) + 1; WR32(ARG(0) + 4, r); RET_STD(1, r); }
static void ds_release(CPU *c) { uint32_t r = RD32(ARG(0) + 4); if (r) r--; WR32(ARG(0) + 4, r); RET_STD(1, r); }
static uint32_t ds_build(const char *iface, const DsMethod *ms, int n) {
    uint32_t v = rt_malloc(4u * (uint32_t)n);
    for (int i = 0; i < n; i++)
        WR32(v + 4u * (uint32_t)i, imp_register_host(iface, ms[i].name, ms[i].fn ? ms[i].fn : ds_ok, ms[i].nargs));
    return v;
}
/* objeto: [0] vtable, [4] refs, [8] índice do buffer (buffers) */
#define DSB_MAX 32
static struct DsBuf {
    uint32_t obj, mem, size, play, primary, playing, looping;
    uint16_t ch, bits; uint32_t rate;
} dsb[DSB_MAX];
static int ndsb;
static SDL_AudioDeviceID ds_dev;
static int ds_active = -1;
static uint32_t vt_ds, vt_dsb;

static void ds_audio_cb(void *ud, Uint8 *out, int len) {
    (void)ud;
    struct DsBuf *b = ds_active >= 0 ? &dsb[ds_active] : NULL;
    if (!b || !b->playing || !b->size) { memset(out, b && b->bits == 8 ? 0x80 : 0, (size_t)len); return; }
    int pos = 0;
    while (pos < len) {
        uint32_t n = b->size - b->play; if (n > (uint32_t)(len - pos)) n = (uint32_t)(len - pos);
        memcpy(out + pos, M + b->mem + b->play, n);
        pos += (int)n; b->play += n;
        if (b->play >= b->size) {
            b->play = 0;
            if (!b->looping) { b->playing = 0; memset(out + pos, 0, (size_t)(len - pos)); break; }
        }
    }
}
static int ds_open_device(struct DsBuf *b) {
    if (ds_dev) SDL_CloseAudioDevice(ds_dev);
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "[audio] SDL audio: %s\n", SDL_GetError()); return 0;
    }
    SDL_AudioSpec want, have; memset(&want, 0, sizeof want);
    want.freq = (int)b->rate; want.channels = (Uint8)b->ch; want.samples = 512; want.callback = ds_audio_cb;
    want.format = b->bits == 8 ? AUDIO_U8 : b->bits == 32 ? AUDIO_F32LSB : AUDIO_S16LSB;
    ds_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!ds_dev) { fprintf(stderr, "[audio] SDL_OpenAudioDevice: %s\n", SDL_GetError()); return 0; }
    fprintf(stderr, "[audio] DirectSound -> SDL %uHz %uch %ubits, buffer %u bytes\n", b->rate, b->ch, b->bits, b->size);
    return 1;
}
static struct DsBuf *buf_of(uint32_t obj) { uint32_t i = RD32(obj + 8); return i < (uint32_t)ndsb ? &dsb[i] : NULL; }

/* IDirectSoundBuffer8 */
static void dsb_QueryInterface(CPU *c) {
    uint32_t iid = ARG(1), out = ARG(2);
    uint32_t d1 = RD32(iid);
    if (d1 == 0x6825a449u || d1 == 0x279AFA85u || d1 == 0) { WR32(out, ARG(0)); WR32(ARG(0) + 4, RD32(ARG(0) + 4) + 1); RET_STD(3, 0); return; }
    if (out) WR32(out, 0);
    RET_STD(3, 0x80004002u);
}
static void dsb_GetCaps(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0)); uint32_t p = ARG(1);
    WR32(p + 4, b && b->primary ? 0x1u | 0x8u : 0x8u | 0x10000u); WR32(p + 8, b ? b->size : 0);
    WR32(p + 12, 0); WR32(p + 16, 0);
    RET_STD(2, 0);
}
static void dsb_GetCurrentPosition(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0));
    uint32_t play = b ? b->play : 0;
    uint32_t write = b && b->size ? (play + (b->rate * b->ch * b->bits / 8) / 100) % b->size : 0; /* ~10 ms à frente */
    if (ARG(1)) WR32(ARG(1), play);
    if (ARG(2)) WR32(ARG(2), write);
    RET_STD(3, 0);
}
static void dsb_GetFormat(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0)); uint32_t p = ARG(1), sz = ARG(2);
    if (p && sz >= 16 && b) {
        WR16(p, b->bits == 32 ? 3 : 1); WR16(p + 2, b->ch); WR32(p + 4, b->rate);
        WR32(p + 8, b->rate * b->ch * b->bits / 8); WR16(p + 12, (uint16_t)(b->ch * b->bits / 8)); WR16(p + 14, b->bits);
        if (sz >= 18) WR16(p + 16, 0);
    }
    if (ARG(3)) WR32(ARG(3), 18);
    RET_STD(4, 0);
}
static void dsb_GetStatus(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0));
    WR32(ARG(1), b && b->playing ? (1u | (b->looping ? 4u : 0u)) : 0);
    RET_STD(2, 0);
}
static void dsb_Lock(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0));
    uint32_t off = ARG(1), bytes = ARG(2), p1 = ARG(3), n1 = ARG(4), p2 = ARG(5), n2 = ARG(6), flags = ARG(7);
    if (!b || !b->size) { RET_STD(8, 0x80070057u); return; }
    if (flags & 1) off = b->play;           /* DSBLOCK_FROMWRITECURSOR */
    if (flags & 2) bytes = b->size;         /* DSBLOCK_ENTIREBUFFER */
    off %= b->size; if (bytes > b->size) bytes = b->size;
    uint32_t a = b->size - off; if (a > bytes) a = bytes;
    WR32(p1, b->mem + off); WR32(n1, a);
    if (p2) WR32(p2, bytes > a ? b->mem : 0);
    if (n2) WR32(n2, bytes > a ? bytes - a : 0);
    RET_STD(8, 0);
}
static void dsb_Play(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0));
    if (b && !b->primary) {
        int idx = (int)RD32(ARG(0) + 8);
        if (ds_active != idx || !ds_dev) {
            if (ds_dev) SDL_LockAudioDevice(ds_dev);
            ds_active = idx;
            if (ds_dev) SDL_UnlockAudioDevice(ds_dev);
            if (!ds_dev || dsb[idx].rate) ds_open_device(b);
        }
        b->looping = (ARG(3) & 1) != 0; b->playing = 1;
        if (ds_dev) SDL_PauseAudioDevice(ds_dev, 0);
    } else if (b) b->playing = 1;
    RET_STD(4, 0);
}
static void dsb_SetCurrentPosition(CPU *c) { struct DsBuf *b = buf_of(ARG(0)); if (b && b->size) b->play = ARG(1) % b->size; RET_STD(2, 0); }
static void dsb_SetFormat(CPU *c) {
    struct DsBuf *b = buf_of(ARG(0)); uint32_t fx = ARG(1);
    if (b && fx) { b->ch = RD16(fx + 2); b->rate = RD32(fx + 4); b->bits = RD16(fx + 14); }
    RET_STD(2, 0);
}
static void dsb_Stop(CPU *c) { struct DsBuf *b = buf_of(ARG(0)); if (b) b->playing = 0; RET_STD(1, 0); }
static void dsb_GetVolume(CPU *c) { WR32(ARG(1), 0); RET_STD(2, 0); }
static void dsb_GetFrequency(CPU *c) { struct DsBuf *b = buf_of(ARG(0)); WR32(ARG(1), b ? b->rate : 44100); RET_STD(2, 0); }
static const DsMethod M_DSB[] = {
    { "QueryInterface", dsb_QueryInterface, 3 }, { "AddRef", ds_addref, 1 }, { "Release", ds_release, 1 },
    { "GetCaps", dsb_GetCaps, 2 }, { "GetCurrentPosition", dsb_GetCurrentPosition, 3 }, { "GetFormat", dsb_GetFormat, 4 },
    { "GetVolume", dsb_GetVolume, 2 }, { "GetPan", dsb_GetVolume, 2 }, { "GetFrequency", dsb_GetFrequency, 2 },
    { "GetStatus", dsb_GetStatus, 2 }, { "Initialize", 0, 3 }, { "Lock", dsb_Lock, 8 }, { "Play", dsb_Play, 4 },
    { "SetCurrentPosition", dsb_SetCurrentPosition, 2 }, { "SetFormat", dsb_SetFormat, 2 }, { "SetVolume", 0, 2 },
    { "SetPan", 0, 2 }, { "SetFrequency", 0, 2 }, { "Stop", dsb_Stop, 1 }, { "Unlock", 0, 5 }, { "Restore", 0, 1 },
    { "SetFX", 0, 4 }, { "AcquireResources", 0, 4 }, { "GetObjectInPath", 0, 5 } };

/* IDirectSound8 */
static void ds_QueryInterface(CPU *c) {
    uint32_t out = ARG(2);
    uint32_t d1 = RD32(ARG(1));
    if (d1 == 0xC50A7E93u || d1 == 0x279AFA83u || d1 == 0) { WR32(out, ARG(0)); RET_STD(3, 0); return; }
    if (out) WR32(out, 0);
    RET_STD(3, 0x80004002u);
}
/* CreateSoundBuffer(this, DSBUFFERDESC*, IDirectSoundBuffer**, unk) */
static void ds_CreateSoundBuffer(CPU *c) {
    uint32_t d = ARG(1), out = ARG(2);
    uint32_t flags = RD32(d + 4), bytes = RD32(d + 8), fx = RD32(d + 16);
    if (ndsb >= DSB_MAX) { RET_STD(4, 0x8007000Eu); return; }
    struct DsBuf *b = &dsb[ndsb]; memset(b, 0, sizeof *b);
    b->primary = (flags & 1) != 0;
    b->ch = 2; b->bits = 16; b->rate = 44100;
    if (fx) { b->ch = RD16(fx + 2); b->rate = RD32(fx + 4); b->bits = RD16(fx + 14); }
    if (!b->primary && bytes) { b->size = bytes; b->mem = rt_malloc(bytes); memset(M + b->mem, b->bits == 8 ? 0x80 : 0, bytes); }
    uint32_t o = rt_malloc(16); WR32(o, vt_dsb); WR32(o + 4, 1); WR32(o + 8, (uint32_t)ndsb); WR32(o + 12, 0);
    b->obj = o; ndsb++;
    fprintf(stderr, "[audio] CreateSoundBuffer flags=%08x bytes=%u %uHz %uch %ubits\n", flags, bytes, b->rate, b->ch, b->bits);
    WR32(out, o);
    RET_STD(4, 0);
}
static void ds_GetCaps(CPU *c) {
    uint32_t p = ARG(1), sz = RD32(p);
    if (sz > 4) memset(M + p + 4, 0, sz - 4);
    WR32(p + 4, 0x0Fu | 0x0F00u);       /* primário/secundário mono/estéreo 8/16 bits */
    WR32(p + 8, 100); WR32(p + 12, 200000);
    RET_STD(2, 0);
}
static void ds_GetSpeakerConfig(CPU *c) { WR32(ARG(1), 4); RET_STD(2, 0); } /* DSSPEAKER_STEREO */
static const DsMethod M_DS[] = {
    { "QueryInterface", ds_QueryInterface, 3 }, { "AddRef", ds_addref, 1 }, { "Release", ds_release, 1 },
    { "CreateSoundBuffer", ds_CreateSoundBuffer, 4 }, { "GetCaps", ds_GetCaps, 2 }, { "DuplicateSoundBuffer", 0, 3 },
    { "SetCooperativeLevel", 0, 3 }, { "Compact", 0, 1 }, { "GetSpeakerConfig", ds_GetSpeakerConfig, 2 },
    { "SetSpeakerConfig", 0, 2 }, { "Initialize", 0, 2 }, { "VerifyCertification", 0, 2 } };

static void ds_init(void) {
    if (!vt_ds) {
        vt_ds = ds_build("dsound:IDirectSound8", M_DS, (int)(sizeof M_DS / sizeof M_DS[0]));
        vt_dsb = ds_build("dsound:IDirectSoundBuffer8", M_DSB, (int)(sizeof M_DSB / sizeof M_DSB[0]));
    }
}
/* DirectSoundCreate(8)(guid, ppDS, unk) */
void ds_DirectSoundCreate8(CPU *c) {
    ds_init();
    uint32_t o = rt_malloc(16); WR32(o, vt_ds); WR32(o + 4, 1); WR32(o + 8, 0); WR32(o + 12, 0);
    WR32(ARG(1), o);
    fprintf(stderr, "[audio] DirectSoundCreate\n");
    RET_STD(3, 0);
}
/* DirectSoundEnumerateA(cb, ctx): cb(LPGUID, desc, module, ctx) */
void ds_DirectSoundEnumerateA(CPU *c) {
    uint32_t cb = ARG(0), ctx = ARG(1);
    static uint32_t guid, s_prim, s_dev, s_mod;
    if (!guid) {
        static const uint8_t g[16] = { 0x41,0x54,0x56,0x53, 0x46,0x52, 0x45,0x45, 0x53,0x44,0x4C,0x00,0x00,0x00,0x00,0x01 };
        guid = rt_malloc(16); memcpy(M + guid, g, 16);
        const char *a = "Primary Sound Driver", *b = "ATV's Freestyle (SDL)", *m = "";
        s_prim = rt_malloc(32); strcpy((char *)M + s_prim, a);
        s_dev = rt_malloc(32); strcpy((char *)M + s_dev, b);
        s_mod = rt_malloc(4); strcpy((char *)M + s_mod, m);
    }
    uint32_t a1[4] = { 0, s_prim, s_mod, ctx };
    uint32_t r = rt_guest_call(c, cb, 4, a1);
    if (r) { uint32_t a2[4] = { guid, s_dev, s_mod, ctx }; rt_guest_call(c, cb, 4, a2); }
    RET_STD(2, 0);
}
void ds_DirectSoundCaptureEnumerateA(CPU *c) { RET_STD(2, 0); }
