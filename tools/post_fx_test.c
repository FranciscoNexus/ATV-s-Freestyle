/* Teste das opções de cor, bloom e desfoque (runtime/post_fx.h).
   cc -O2 tools/post_fx_test.c -lm -o /tmp/post_fx_test && /tmp/post_fx_test */
#include "../runtime/post_fx.h"
#include <stdio.h>
#include <stdlib.h>
#define OK(c) do { if (!(c)) { printf("falhou na linha %d: %s\n", __LINE__, #c); return 1; } } while (0)
static uint8_t o[0x234], g[0x234];
static float at(int off) { return pfx_get(g + off); }
static float lum(int off) { return 0.2126f * at(off) + 0.7152f * at(off + 4) + 0.0722f * at(off + 8); }
static int near(float a, float b) { return fabsf(a - b) < 1e-4f; }
/* bytes alterados fora das faixas permitidas */
static int others(const int (*r)[2], int n) {
    int bad = 0;
    for (int i = 0; i < (int)sizeof g; i++) {
        int in = 0;
        for (int k = 0; k < n; k++) in |= i >= r[k][0] && i < r[k][0] + r[k][1];
        bad += !in && o[i] != g[i];
    }
    return bad;
}
int main(void) {
    static const float tone[3] = { 0.9f, 0.75f, 0.5f }, blo[3] = { 0.6f, 0.75f, 0.95f };
    for (int i = 0; i < (int)sizeof o; i++) o[i] = (uint8_t)(i * 37 + 11);
    for (int i = 0; i < 3; i++) {
        pfx_put(o + PFX_BASE_TONE + 4 * i, tone[i]); pfx_put(o + PFX_BLOOM_TONE + 4 * i, blo[i]);
        pfx_put(o + PFX_BLOOM_SCALE_TONE + 4 * i, 1.0f);
    }
    pfx_put(o + PFX_BLOOM_SCALE, 1.2f); o[PFX_BLUR_ON] = 1; pfx_put(o + PFX_BLUR_AMOUNT, 20.0f);
#define RUN(c, b, m) (memcpy(g, o, sizeof g), pfx_apply(g, c, b, m))
    RUN(0, 0, 0); OK(!memcmp(o, g, sizeof g));
    static const int rc[][2] = { { PFX_BASE_TONE, 12 }, { PFX_BLOOM_SCALE_TONE, 12 }, { PFX_BLOOM_TONE, 12 } };
    float l0 = lum(PFX_BASE_TONE);
    RUN(2, 0, 0); OK(!others(rc, 3));
    OK(near(at(0x20), at(0x24)) && near(at(0x24), at(0x28)) && near(lum(PFX_BASE_TONE), l0));
    OK(near(at(0x8c), at(0x94)) && near(at(0x48), 1.0f));
    RUN(1, 0, 0); OK(!others(rc, 3));
    OK(near(at(0x28) / at(0x20), sqrtf(0.5f / 0.9f)) && fabsf(lum(PFX_BASE_TONE) - l0) < 0.02f);
    static const int rb[][2] = { { PFX_BLOOM_SCALE, 4 } };
    RUN(0, 1, 0); OK(near(at(PFX_BLOOM_SCALE), 0.6f) && !others(rb, 1));
    RUN(0, 2, 0); OK(at(PFX_BLOOM_SCALE) == 0.0f && !others(rb, 1));
    static const int rm[][2] = { { PFX_BLUR_ON, 1 }, { PFX_BLUR_AMOUNT, 4 } };
    RUN(0, 0, 1); OK(near(at(PFX_BLUR_AMOUNT), 10.0f) && g[PFX_BLUR_ON] == 1 && !others(rm, 2));
    RUN(0, 0, 2); OK(g[PFX_BLUR_ON] == 0 && near(at(PFX_BLUR_AMOUNT), 20.0f) && !others(rm, 2));
    /* valor estranho na cor (zero, NaN): fica como está */
    pfx_put(o + PFX_BASE_TONE, NAN); RUN(2, 0, 0); OK(near(at(0x24), 0.75f));
    puts("ok"); return 0;
}
