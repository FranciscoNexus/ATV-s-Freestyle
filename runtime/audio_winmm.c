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
