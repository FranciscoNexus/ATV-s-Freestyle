#pragma once
/* A própria tela já segura o limite de FPS? Só então o limitador não espera.
   A taxa que o Android informa não basta: em alguns aparelhos (Nothing A001,
   Android 16), depois de pedir 40 Hz ele responde 40, mas a tela segue a 120 e o
   jogo corria sem limite, com a placa a 100%. Vale também a volta medida pela
   DXVK e, sem ela, o ritmo real dos quadros. Tempos em ns; cycle 0 = não medida. */
#include <stdint.h>
struct FpsGate {
    int limit = 0; float hz = 0; bool fast = false;
    uint64_t last = 0, sum = 0; int n = 0;
    bool panel_holds(int L, float panel_hz, int64_t cycle, uint64_t now) {
        if (L != limit || panel_hz > hz + 0.5f || panel_hz < hz - 0.5f) { limit = L; hz = panel_hz; fast = false; last = sum = 0; n = 0; }
        if (!(panel_hz > 1.f && panel_hz > L - 1.5f && panel_hz < L + 1.5f)) return false;
        const int64_t P = 1000000000ll / L;
        if (cycle > 0 && (cycle < P - P / 20 || cycle > P + P / 20)) return false;
        if (fast) return false;
        if (last && now - last < (uint64_t)P * 4) {   /* pausa e carregamento não contam */
            sum += now - last;
            if (++n == 60) { fast = sum < (uint64_t)P * 60 * 93 / 100; sum = 0; n = 0; }
        }
        last = now;
        return !fast;
    }
};
