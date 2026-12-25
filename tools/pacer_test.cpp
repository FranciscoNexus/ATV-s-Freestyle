/* Testa android/…/atv_pacer.h com tempos de quadro de verdade (logs/quadros.bin)
   e um modelo da tela: volta de 8,33 ms, compositor que pega o quadro pronto 1,3
   volta antes e só o mostra na hora marcada.
   uso: pacer_test quadros.bin inicio_s fim_s [placa_ms] [volta que o driver diz, ns] [% que o sistema atrasa sozinho] */
#include "atv_pacer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); if (!f || c < 4) return 1;
    fseek(f, 8, SEEK_SET);
    unsigned char r[14]; std::vector<double> ft; double a = atof(v[2]), b = atof(v[3]), gpu = c > 4 ? atof(v[4]) : 14, nominal = c > 5 ? atof(v[5]) : 8333333, sysp = c > 6 ? atof(v[6]) / 100 : 0;
    while (fread(r, 14, 1, f) == 1) { uint32_t t; uint16_t d; memcpy(&t, r, 4); memcpy(&d, r + 4, 2); if (t > a * 1e3 && t < b * 1e3) ft.push_back(d / 100.0); }
    const double V = 1e9 / 120.004; int worst = 0;
    for (int on = 0; on < 2; on++) {
        double sum = 0, mx = 0, delay = 0; int late = 0, seen = 0, lsys = 0; double lead = 0, cyc = 0; int st = 0;
        for (int ph = 0; ph < 10; ph++) {
            AtvPacer p; p.setCycle(nominal); std::mt19937 g(ph); std::normal_distribution<double> n(0, 1.0);
            double t = 1e14 + ph * 0.83e6, prev = 0; std::vector<double> disp; std::vector<double> call; std::vector<double> marg, early; std::mt19937 gs(ph + 99); std::uniform_real_distribution<double> us(0, 1); size_t told = 0;
            for (double d : ft) {
                t += d * 1e6;
                uint64_t want = p.frame((uint64_t)t, 25000000); if (!on) want = 0;
                double ready = t + (gpu + n(g)) * 1e6, x = std::max(ready + 1.3 * V, (double)want);
                double k = std::max(std::ceil((x - 1e14) / V) * V + 1e14, prev + V);
                early.push_back(k); if (us(gs) < sysp) k += V;
                disp.push_back(k); call.push_back(t); prev = k;
                marg.push_back(std::max(0.0, early.back() - 1.3 * V - ready));
                while (told + 4 < disp.size()) { p.past(told + 1, (uint64_t)disp[told], (uint64_t)marg[told], (uint64_t)early[told]); told++; }
            }
            int bad = 0; for (size_t i = 200; i < disp.size(); i++) { bad += std::fabs(disp[i] - disp[i - 1] - 25e6) > 2e6; delay += (disp[i] - call[i]) / 1e6 / (disp.size() - 200) / 10; }
            double pc = 100.0 * bad / (disp.size() - 200); sum += pc / 10; mx = std::max(mx, pc);
            late += p.sLate; lsys += p.sLateSys; seen += p.sSeen; cyc = p.cycle(); lead = p.lead / 1e6; st = p.state;
        }
        printf("%s: fora do ritmo na tela %.1f%% (pior %.1f%%), entrega->tela %.1f ms, atrasados %d/%d (%d pelo sistema), folga %.1f ms, estado %d, volta medida %.0f ns\n", on ? "marcada" : "hoje   ", sum, mx, delay, late, seen, lsys, lead, st, cyc);
        if (on) worst = mx > 8;
    }
    return worst;
}
