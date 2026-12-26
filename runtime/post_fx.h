/* Opções de imagem do menu: cor (filtro amarelo), bloom e desfoque de movimento.
   Cada uma: 0 = original (nada muda), 1 = suave, 2 = neutro/desligado.
   Mexe na cópia dos ajustes de pós-processamento que o jogo monta a cada quadro
   (já misturada com nitro, batida e manobras), antes de ela ir para os efeitos.
   Sem dependências, para o teste em tools/post_fx_test.c. */
#ifndef POST_FX_H
#define POST_FX_H
#include <math.h>
#include <stdint.h>
#include <string.h>

enum {
    PFX_BASE_TONE = 0x20,         /* tom do ToneMapper, R G B */
    PFX_BLOOM_SCALE_TONE = 0x48,  /* tom da escala do bloom */
    PFX_BLOOM_SCALE = 0x60,
    PFX_BLOOM_TONE = 0x8c,        /* tom final do brilho do bloom */
    PFX_BLUR_ON = 0xac,           /* 1 byte */
    PFX_BLUR_AMOUNT = 0xb0
};

static float pfx_get(const uint8_t *p) { float f; memcpy(&f, p, 4); return f; }
static void pfx_put(uint8_t *p, float f) { memcpy(p, &f, 4); }

/* leva a cor ao cinza de mesmo brilho: 1 = meio caminho, 2 = cinza */
static void pfx_neutral(uint8_t *p, int mode) {
    float v[3], l;
    for (int i = 0; i < 3; i++) { v[i] = pfx_get(p + 4 * i); if (!(v[i] > 0.0f && v[i] < 100.0f)) return; }
    l = 0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2];
    for (int i = 0; i < 3; i++) pfx_put(p + 4 * i, mode >= 2 ? l : sqrtf(v[i] * l));
}

static void pfx_apply(uint8_t *cfg, int color, int bloom, int blur) {
    if (color > 0) {
        pfx_neutral(cfg + PFX_BASE_TONE, color);
        pfx_neutral(cfg + PFX_BLOOM_SCALE_TONE, color);
        pfx_neutral(cfg + PFX_BLOOM_TONE, color);
    }
    /* desligado = escala 0, com o efeito ainda ligado: o mesmo desenho também
       clareia a imagem (ToneMapper), e sem ele a cena ficaria escura */
    if (bloom > 0) pfx_put(cfg + PFX_BLOOM_SCALE, bloom >= 2 ? 0.0f : pfx_get(cfg + PFX_BLOOM_SCALE) * 0.5f);
    if (blur >= 2) cfg[PFX_BLUR_ON] = 0;
    else if (blur > 0) pfx_put(cfg + PFX_BLUR_AMOUNT, pfx_get(cfg + PFX_BLUR_AMOUNT) * 0.5f);
}
#endif
