/* Testa runtime/fps_gate.h com o limitador de verdade (mesma conta de d3d9_dxvk.cpp)
   e um relógio simulado. uso: g++ -O1 -Iruntime tools/fps_gate_test.cpp -o t && ./t */
#include "fps_gate.h"
#include <cstdio>
#include <algorithm>
static double run(int L, float says, double real_hz, int cycle, double work_ms, bool old) {
    FpsGate g; uint64_t now = 1000000000ull, next = 0, period = 1000000000ull / L, t0 = 0; double vs = 1e9 / real_hz;
    for (int i = 0; i < 1500; i++) {
        if (i == 300) t0 = now;
        now += (uint64_t)(work_ms * 1e6);
        bool h = old ? says > L - 1.5f && says < L + 1.5f : g.panel_holds(L, says, cycle, now);
        if (h) next = 0;
        else if (!next || now > next + period) next = now + period;
        else { now = std::max(now, next); next += period; }
        now = (uint64_t)((uint64_t)(now / vs + 1) * vs);   /* a tela só mostra em cada volta */
    }
    return 1200e9 / (double)(now - t0);
}
int main() {
    struct { const char *n; int L; float says; double real; int cyc; double work, want; } T[] = {
        { "diz 40, tela a 120, volta medida", 40, 40, 120, 8347000, 5, 40 },
        { "diz 40, tela a 120, sem medida", 40, 40, 120, 0, 5, 40 },
        { "diz 40, tela a 90", 40, 40, 90, 11050000, 5, 40 },
        { "diz 40 e é 40", 40, 40, 40, 25000000, 5, 40 },
        { "diz 60 e é 60, volta medida", 60, 60, 60, 16666667, 5, 60 },
        { "diz 60 e é 60, sem medida", 60, 60, 60, 0, 5, 60 },
        { "limite 60, tela a 120", 60, 120, 120, 8318000, 5, 60 },
        { "não alcança o limite", 60, 60, 60, 16666667, 20, 30 } };
    int bad = 0;
    for (auto &t : T) {
        double a = run(t.L, t.says, t.real, t.cyc, t.work, true), b = run(t.L, t.says, t.real, t.cyc, t.work, false);
        bool ok = b > t.want * .97 && b < t.want * 1.03; bad += !ok;
        printf("%-36s antes %5.1f  agora %5.1f  esperado %3.0f  %s\n", t.n, a, b, t.want, ok ? "ok" : "ERRO");
    }
    return bad;
}
