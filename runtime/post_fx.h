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
    PFX_BLUR_AMOUNT = 0xb0,
    PFX_BLUR_BLEND = 0xb4,        /* quanto da imagem borrada entra, mesmo parado */
    PFX_VIG1_OUTER = 0x108,       /* tom das bordas: 1 = cantos escuros, 2 = faixa alaranjada */
    PFX_VIG2_OUTER = 0x148
};

static float pfx_get(const uint8_t *p) { float f; memcpy(&f, p, 4); return f; }
static void pfx_put(uint8_t *p, float f) { memcpy(p, &f, 4); }

static float pfx_lum(const uint8_t *p) { return 0.2126f * pfx_get(p) + 0.7152f * pfx_get(p + 4) + 0.0722f * pfx_get(p + 8); }

/* leva a cor ao cinza de mesmo brilho: 1 = meio caminho, 2 = cinza */
static void pfx_neutral(uint8_t *p, int mode) {
    float v[3], l;
    for (int i = 0; i < 3; i++) { v[i] = pfx_get(p + 4 * i); if (!(v[i] > 0.0f && v[i] < 100.0f)) return; }
    l = pfx_lum(p);
    for (int i = 0; i < 3; i++) pfx_put(p + 4 * i, mode >= 2 ? l : sqrtf(v[i] * l));
}

static void pfx_apply(uint8_t *cfg, int color, int bloom, int blur) {
    if (color > 0) {
        pfx_neutral(cfg + PFX_BASE_TONE, color);
        pfx_neutral(cfg + PFX_BLOOM_SCALE_TONE, color);
        pfx_neutral(cfg + PFX_BLOOM_TONE, color);
        pfx_neutral(cfg + PFX_VIG1_OUTER, color);
        pfx_neutral(cfg + PFX_VIG2_OUTER, color);
    }
    /* desligado = escala 0, com o efeito ainda ligado: o mesmo desenho também
       clareia a imagem (ToneMapper), e sem ele a cena ficaria escura */
    if (bloom > 0) {
        float s = pfx_get(cfg + PFX_BLOOM_SCALE), k = bloom >= 2 ? 1.0f : 0.5f;
        /* o bloom também soma luz na imagem toda: devolve pelo tom, na proporção
           do que saiu. 0,186 vem dos prints da TL_R2 (escala 1,2: 17% mais
           escura sem bloom, 8% no suave). */
        float gain = 1.0f + 0.186f * k * s * pfx_lum(cfg + PFX_BLOOM_TONE);
        if (gain > 1.0f && gain < 10.0f) {
            if (gain > 1.3f) gain = 1.3f;
            for (int i = 0; i < 3; i++) pfx_put(cfg + PFX_BASE_TONE + 4 * i, pfx_get(cfg + PFX_BASE_TONE + 4 * i) * gain);
        }
        pfx_put(cfg + PFX_BLOOM_SCALE, s * (1.0f - k));
    }
    /* desligado = força e mistura 0, com o efeito ainda ligado: o mesmo desenho
       escurece os cantos da imagem, e sem ele a borda ficaria clara */
    if (blur > 0) {
        float k = blur >= 2 ? 0.0f : 0.5f;
        pfx_put(cfg + PFX_BLUR_AMOUNT, pfx_get(cfg + PFX_BLUR_AMOUNT) * k);
        pfx_put(cfg + PFX_BLUR_BLEND, pfx_get(cfg + PFX_BLUR_BLEND) * k);
    }
}
#endif
