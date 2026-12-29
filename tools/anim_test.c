/* Compara as rotinas de runtime/ovr_anim.c com as originais (C gerado a partir
   do Pure.exe, que não vai para o repositório) em casos sorteados.
   anim_test <imagem do exe em 0x400000> <casos>; ref.c traz F_<end> e g_t. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/mman.h>
#include "cpu.h"
uint8_t *M;
int rt_walk_on; void rt_walk_pose(uint32_t pose) { (void)pose; }   /* semlimites.c */
extern const FuncEntry g_t[]; extern const int g_nt;
void rt_unimpl(CPU *c, uint32_t a, const char *w) { printf("UNIMPL %x %s\n", a, w); abort(); }
void rt_call(CPU *c, uint32_t t) {
    if (t == 0x700000) { c->eax = c->ecx = c->edx = 5; WR32(0x10000ff0, RD32(c->esp + 4)); c->esp += 4; return; }
    for (int i = 0; i < g_nt; i++) if (g_t[i].addr == t) { g_t[i].fn(c); return; }
    printf("sem função %x\n", t); abort();
}
uint32_t rt_guest_call(CPU *c, uint32_t f, int n, const uint32_t *a) {
    uint32_t sp = c->esp; for (int i = n - 1; i >= 0; i--) PUSH(c, a[i]); PUSH(c, 1); rt_call(c, f); c->esp = sp; return c->eax;
}
#define D(f) void F_##f(CPU *c); void N_##f(CPU *c);
D(72cd90) D(725230) D(721cd0) D(4b6420) D(4aa260)
static uint32_t rs = 1; static uint32_t R(uint32_t n) { rs = rs * 1664525u + 1013904223u; return (uint32_t)(((uint64_t)rs * n) >> 32); }
static float RF(float a, float b) { return a + (b - a) * (R(1 << 24) / 16777216.f); }
static void F(uint32_t a, float v) { memcpy(M + a, &v, 4); }
#define H 0x10000000u
#define HN 0x40000u
#define ST 0x13000000u
static void bits(uint32_t p, uint32_t n) { WR32(p + 0x18, 4); for (int i = 0; i < 4; i++) WR32(p + 0x1c + 4 * i, R(3) ? 0xffffffffu : R(1u << 31) * 2); }
static void quat(uint32_t a) { float q[4], s = 0; for (int i = 0; i < 4; i++) { q[i] = RF(-1, 1); s += q[i] * q[i]; } s = 1 / __builtin_sqrtf(s); for (int i = 0; i < 4; i++) F(a + 4 * i, q[i] * s); }
static void pose(uint32_t p, uint32_t arr, uint32_t n) {
    WR32(p + 4, n); WR32(p + 0x10, arr); WR32(arr, arr + 0x20); WR32(arr + 4, arr + 0x820); bits(p, n);
    for (uint32_t i = 0; i < 128; i++) { for (int k = 0; k < 4; k++) F(arr + 0x20 + 16 * i + 4 * k, RF(-3, 3)); quat(arr + 0x820 + 16 * i); }
}
static void crv(uint32_t k) { for (int i = 0; i < 3; i++) F(k + 4 * i, RF(-2, 2)); float a = RF(0, .5f), b = a + RF(0, .3f); F(k + 12, a); F(k + 16, b); F(k + 20, b + RF(0, .4f)); }
static void setup(int k, CPU *c) {
    const uint32_t E = ST; c->esp = E; WR32(E, 0x401000);
    if (k == 0) {
        uint32_t n = 1 + R(40), trk = H, ch = H + 0x4000, d = H + 0x6000; c->ecx = H + 0x3000; WR32(c->ecx + 4, ch);
        for (uint32_t i = 0; i < n; i++) {
            for (int q = 0; q < 12; q++) F(trk + 0x30 * i + 4 * q, q % 6 >= 3 ? RF(-1, .3f) : RF(0, q >= 6 ? 4e-5f : 2e-3f));
            uint32_t a = 1 + R(20), b = R(6) ? 1 + R(20) : 0; WR32(ch + 16 * i, a); WR32(ch + 16 * i + 4, d); for (uint32_t q = 0; q < a * 6; q += 2) WR16(d + q, R(65536)); d += a * 6 + 6;
            WR32(ch + 16 * i + 8, b); WR32(ch + 16 * i + 12, d); for (uint32_t q = 0; q < b; q++) WR32(d + 4 * q, R(1u << 31) * 2 + R(2)); d += 4 * b;
            WR16(H + 0x5000 + 2 * i, 1 + R(n));
        }
        WR32(E + 4, trk); WR32(E + 8, H); WR32(E + 12, n); WR32(E + 16, H + 0x5000); WR32(E + 20, R(20)); F(E + 24, RF(0, 1)); WR32(E + 28, H + 0x20000); pose(H + 0x20000, H + 0x21000, n);
    } else if (k == 1) {
        uint32_t n = R(100); for (int i = 0; i < 3; i++) { pose(H + 0x1000 * i, H + 0x4000 + 0x2000 * i, n); WR32(E + 4 + 4 * i, H + 0x1000 * i); } F(E + 16, RF(0, 1));
    } else if (k == 2) {
        uint32_t n = R(200), o = H; WR32(E + 4, o); WR32(o + 0x20, H + 0x100); WR32(H + 0x108, H + 0x200); WR32(H + 0x224, 0x700000); WR32(o + 0x2c, n); WR32(o + 0x30, H + 0x1000); WR32(o + 0x38, H + 0x2000);
        for (uint32_t i = 0; i < n; i++) { uint32_t p = H + 0x3000 + 32 * i; WR32(H + 0x1000 + 4 * i, R(5) ? p : 0); WR32(p, R(2)); WR32(p + 12, H + 0x8000 + 32 * i); WR32(H + 0x8000 + 32 * i + 0x1c, R(2)); }
    } else if (k == 3) {
        uint32_t T = H, h = H + 0x10000, o = H + 0x11000, dd = R(9) ? h : 0; for (int q = 0; q < 256; q++) F(h + 4 * q, RF(-1, 1)), F(o + 4 * q, RF(-1, 1));
        c->ecx = T; WR32(T, o); WR32(T + 4, h); WR32(T + 12, dd); WR32(o + 8, R(4) ? h : 0); for (int q = 4; q < 28; q++) F(T + 4 * q, RF(-1, 1));
        WR32(h + 0x7c, R(5)); WR32(h + 0x17c, R(6) ? 0 : R(6)); crv(h + 0x128); crv(h + 0xa4); crv(h + 0xa8 + 0x18 * 9); crv(h + 0xbc); crv(h + 0xd4); crv(h + 0x180); { float a = RF(0, .5f), b = a + RF(0, .3f); F(h + 0xec + 0x30, a); F(h + 0xec + 0x34, b); F(h + 0xec + 0x38, b + RF(0, .3f)); }
        WR32(0x91bba8, 0);
        uint32_t n = R(90); WR32(T + 0x2c30, n); F(E + 4, RF(0, .05f)); WR32(E + 8, R(3) ? T + 0x10 : H + 0x12000);
        for (uint32_t i = 0; i < 100; i++) { uint32_t P = T + 0x70 * (i + 1); WR32(T + 0x2c40 + 4 * i, 99 - i); for (int q = 0; q < 28; q++) F(P + 4 * q, RF(-2, 2)); if (!R(9)) for (int q = 4; q < 7; q++) F(P + 4 * q, 0); float l = RF(.2f, 2); F(P + 0x64, l); F(P + 0x60, RF(-.05f, l + .03f)); F(P + 0x68, 1 / l); }
    } else {
        uint32_t nn = 1; WR32(H, 3); uint32_t lim = 1 + R(400); for (uint32_t i = 0; i < nn; i++) for (int q = 0; q < 4; q++) if (nn < lim && R(3)) WR32(H + 16 * i + 4 * q, H + 16 * nn++); else WR32(H + 16 * i + 4 * q, R(1000) * 2 + 1);
        c->ecx = H; F(E + 4, RF(-512, 512)); F(E + 8, RF(-512, 512)); if (!R(50)) WR32(E + 4, 0x7fc00000); F(E + 12, 0); F(E + 16, 0); F(E + 20, 256);
    }
}
int main(int ac, char **av) {
    M = mmap(0, 1ull << 32, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); M[0] = 0;
    FILE *f = fopen(av[1], "rb"); if (!f || !fread(M + 0x400000, 1, 8 << 20, f)) return 2;
    int n = ac > 2 ? atoi(av[2]) : 20000, bad = 0; static uint8_t s0[HN], s1[HN], g1[64];
    void (*fo[])(CPU *) = { F_72cd90, F_725230, F_721cd0, F_4b6420, F_4aa260 }, (*fn[])(CPU *) = { N_72cd90, N_725230, N_721cd0, N_4b6420, N_4aa260 };
    double tm[5][2] = { { 0 } };
    for (int it = 0; it < n; it++) {
        int k = it % 5; static CPU a, b; memset(&a, 0, sizeof a); for (int q = 0; q < 8; q++) (&a.eax)[q] = R(1u << 31); a.top = 64; a.fcw = 0x27f;
        setup(k, &a); uint8_t args[64]; memcpy(args, M + ST, 64); b = a; memcpy(s0, M + H, HN);
        struct timespec t0, t1, t2; clock_gettime(CLOCK_MONOTONIC, &t0); fo[k](&b); clock_gettime(CLOCK_MONOTONIC, &t1);
        memcpy(s1, M + H, HN); memcpy(g1, M + 0x91bb88, 48); memcpy(M + H, s0, HN); memcpy(M + ST, args, 64); if (k == 3) WR32(0x91bba8, 0);
        struct timespec t3; clock_gettime(CLOCK_MONOTONIC, &t3); fn[k](&a); clock_gettime(CLOCK_MONOTONIC, &t2);
        tm[k][0] += (t1.tv_sec - t0.tv_sec) * 1e9 + t1.tv_nsec - t0.tv_nsec; tm[k][1] += (t2.tv_sec - t3.tv_sec) * 1e9 + t2.tv_nsec - t3.tv_nsec;
        int m = memcmp(M + H, s1, HN), ig = 0;
        /* o w da posição é lixo da pilha no original: ignora */
        if (m && k == 0) { m = 0; for (uint32_t q = 0; q < HN; q += 4) if (memcmp(M + H + q, s1 + q, 4)) { if (q >= 0x21020 && q < 0x21820 && q % 16 == 12 + 0) { ig++; continue; } m = 1; break; } }
        int eax = (k == 3 || k == 4) && a.eax != b.eax;
        if (m || eax || a.esp != b.esp || a.ebx != b.ebx || a.esi != b.esi || a.edi != b.edi || a.ebp != b.ebp || a.top != b.top) {
            if (bad++ < 12) { uint32_t q = 0; while (q < HN && !memcmp(M + H + q, s1 + q, 4)) q += 4; float x, y; memcpy(&x, s1 + q, 4); memcpy(&y, M + H + q, 4); printf("DIF k=%d it=%d em %x (%g %g) esp %x %x eax %x %x top %u %u\n", k, it, q, x, y, b.esp, a.esp, b.eax, a.eax, b.top, a.top); }
        }
    }
    printf("%d casos, %d diferentes\n", n, bad);
    for (int k = 0; k < 5; k++) printf("rotina %d: original %.0f ns, nova %.0f ns por chamada\n", k, tm[k][0] / (n / 5), tm[k][1] / (n / 5));
    return bad != 0;
}
