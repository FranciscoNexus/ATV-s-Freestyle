/* Rotinas pesadas do jogo reescritas à mão: animação (ossos), poeira/partículas
   e a busca na árvore do mapa. São as que mais aparecem no perfil da corrida e
   foram compiladas no original sem otimização, ou chamam muitas funções
   minúsculas. O resultado é igual bit a bit: contas em double, como a pilha x87
   do tradutor, e arredondamento para float só onde o original grava um float.
   tools/anim_test.c compara com o original. */
#include <math.h>
#include <string.h>
#include "cpu.h"
#include "rt.h"
#pragma STDC FP_CONTRACT OFF
#define HOT static inline __attribute__((always_inline))

HOT double LF(uint32_t a) { float f; memcpy(&f, M + a, 4); return (double)f; }
HOT void SF(uint32_t a, double v) { float f = (float)v; memcpy(M + a, &f, 4); }
HOT void CP(uint32_t d, uint32_t s, int n) { for (int i = 0; i < n; i++) WR32(d + 4 * i, RD32(s + 4 * i)); }

/* ---------- animação ---------- */
/* 0x72c7f0: quaternion guardado em 6 bytes (x, y, z; o sinal de w no bit alto do x) */
HOT void quat6(uint32_t s, uint32_t b, uint32_t p, uint32_t o) {
    uint32_t x = RD16(p), y = RD16(p + 2), z = RD16(p + 4);
    SF(o, (double)(x & 0x7fff) * LF(s) + LF(b));
    SF(o + 4, (double)y * LF(s + 4) + LF(b + 4));
    SF(o + 8, (double)z * LF(s + 8) + LF(b + 8));
    WR32(o + 12, (x & 0x8000) << 16 | 0x3f800000);
    double a = LF(o), e = LF(o + 4), i = LF(o + 8), k; memcpy(&k, M + 0x7f5040, 8);
    float r = (float)(1.0 - a * a - e * e - i * i);
    if ((double)r < k) WR32(o + 12, 0); else SF(o + 12, sqrt((double)r) * LF(o + 12));
}
/* 0x72cb50: posição em 4 bytes (11, 11 e 10 bits) */
HOT void pos4(uint32_t s, uint32_t b, uint32_t p, uint32_t o) {
    uint32_t v = RD32(p);
    SF(o, (double)(v >> 21) * LF(s) + LF(b));
    SF(o + 4, (double)(v >> 10 & 0x7ff) * LF(s + 4) + LF(b + 4));
    SF(o + 8, (double)(v & 0x3ff) * LF(s + 8) + LF(b + 8));
}
/* 0x580ed0 */
HOT double dot4(uint32_t a, uint32_t b) {
    return LF(a + 12) * LF(b + 12) + LF(a + 8) * LF(b + 8) + LF(a + 4) * LF(b + 4) + LF(a) * LF(b);
}
/* 0x580f00: mistura de dois quaternions (polinômios no lugar de seno) */
HOT void slerp(uint32_t o, uint32_t a, uint32_t b, double t, double d) {
#define K(x) LF(0x836200u + (x))
    double q = 1.0 / (d + 1.0);
    double A = ((d * K(0xec) - K(0xe8)) * d + K(0xe4)) * d + K(0xe0);
    double B = (double)(float)(((K(0xd8) - d * K(0xdc)) * d + K(0xd4)) * d - K(0xd0));
    double C = (double)(float)(((K(0xc8) - d * K(0xcc)) * d - K(0xc4)) * d + K(0xc0));
    double E = ((d * K(0xbc) - K(0xb8)) * d + K(0xb4)) * d - K(0xb0), Ef = (double)(float)E;
#undef K
    double u = 1.0 - t, tt = t * t, uu = u * u;
    double U = (((E * uu + C) * uu + B) * uu + A) * u * q;
    double W = (((tt * Ef + C) * tt + B) * tt + A) * q * t;
    SF(o, LF(a) * U + LF(b) * W);
    SF(o + 4, LF(b + 4) * W + LF(a + 4) * U);
    SF(o + 8, LF(b + 8) * W + LF(a + 8) * U);
    SF(o + 12, W * LF(b + 12) + LF(a + 12) * U);
}
/* 0x580e70 */
HOT void lerp3(uint32_t o, uint32_t a, uint32_t b, double t) {
    for (int i = 0; i < 12; i += 4) SF(o + i, (LF(b + i) - LF(a + i)) * t + LF(a + i));
}
/* 0x581620: zera os bits "osso presente" */
HOT void bits_clear(uint32_t p) { for (uint32_t i = 0; i < RD32(p + 4); i++) WR32(p + 8 + 4 * i, 0); }
HOT int bit_get(uint32_t p, uint32_t i) { return (RD32(p + 0x1c + 4 * (i >> 5)) & 0x80000000u >> (i & 31)) != 0; }
HOT void bit_set(uint32_t p, uint32_t i) { uint32_t a = p + 0x1c + 4 * (i >> 5); WR32(a, RD32(a) | 0x80000000u >> (i & 31)); }

/* 0x72cd90 (thiscall, 7 argumentos): a pose de uma animação num instante. Para
   cada osso: duas amostras vizinhas da rotação e da posição, misturadas. */
extern int rt_walk_on; void rt_walk_pose(uint32_t pose);
void F_72cd90(CPU *c) {
    const uint32_t E = c->esp, T = c->ecx, trk = RD32(E + 4), n = RD32(E + 12), ids = RD32(E + 16), fr = RD32(E + 20), pose = RD32(E + 28);
    const double t = LF(E + 24);
    const uint32_t bp = (E - 12) & ~15u, q = bp - 0x20, p = bp - 0x30, q0 = bp - 0x60, q1 = bp - 0x70;   /* na pilha do jogo, como o original */
    bits_clear(pose + 0x14);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t b = RD16(ids + 2 * i), k = b - 1, tr = trk + k * 0x30, ch = RD32(T + 4) + k * 16;
        uint32_t m = RD32(ch), s = RD32(ch + 4);
        if (m == 1 || fr + 2 > m) quat6(tr + 0x18, tr + 0x24, s + (m - 1) * 6, q);
        else {
            quat6(tr + 0x18, tr + 0x24, s + fr * 6, q0);
            quat6(tr + 0x18, tr + 0x24, s + (fr + 1) * 6, q1);
            slerp(q, q0, q1, t, (double)(float)dot4(q1, q0));
        }
        m = RD32(ch + 8); s = RD32(ch + 12);
        if (!m) CP(p, tr + 12, 3);
        else if (m == 1 || fr + 2 > m) pos4(tr, tr + 12, s + m * 4 - 4, p);
        else {
            pos4(tr, tr + 12, s + fr * 4, q0);
            pos4(tr, tr + 12, s + fr * 4 + 4, q1);
            lerp3(p, q0, q1, t);
        }
        const uint32_t r = RD32(pose + 0x10);
        CP(RD32(r) + b * 16, p, 4);
        CP(RD32(r + 4) + b * 16, q, 4);
        bit_set(pose, b);
    }
    if (rt_walk_on) rt_walk_pose(pose);   /* piloto a pé (andar.h) */
    c->esp = E + 4 + 0x1c;
}

/* 0x725230 (cdecl; saída, a, b, t): mistura duas poses, osso a osso (0x7255e0) */
void F_725230(CPU *c) {
    const uint32_t E = c->esp, O = RD32(E + 4), A = RD32(E + 8), B = RD32(E + 12), n = RD32(O + 4);
    const double t = LF(E + 16);
#define ARR(o, k) (RD32(RD32((o) + 0x10) + 4 * (k)) + 16 * i)
    bits_clear(O + 0x14);
    for (uint32_t i = 0; i < n; i++) {
        const int a = bit_get(A, i), b = bit_get(B, i);
        if (a && b) {
            lerp3(ARR(O, 0), ARR(A, 0), ARR(B, 0), t);
            const uint32_t qa = ARR(A, 1), qb = ARR(B, 1);
            float d = (float)dot4(qb, qa); double k; memcpy(&k, M + 0x7f5040, 8);
            if ((double)d < k) { for (int j = 0; j < 16; j += 4) WR32(qb + j, RD32(qb + j) ^ 0x80000000u); d = -d; }
            slerp(ARR(O, 1), qa, qb, t, (double)d);
        } else if (a || b) {
            const uint32_t s = a ? A : B;
            CP(ARR(O, 0), ARR(s, 0), 4);
            CP(ARR(O, 1), ARR(s, 1), 4);
        } else continue;
        bit_set(O, i);
    }
#undef ARR
    c->esp = E + 4;
}

/* 0x721cd0 (cdecl): lista dos itens cuja dona ainda aponta para eles (0x723e30) */
void F_721cd0(CPU *c) {
    const uint32_t E = c->esp, o = RD32(E + 4), g = RD32(o + 0x20);
    c->esp = E - 16;
    rt_guest_call(c, RD32(RD32(g + 8) + 0x24), 1, &g);
    WR32(o + 0x3c, 0);
    const uint32_t v = RD32(o + 0x30), l = RD32(o + 0x38);
    uint32_t n = 0;
    for (uint32_t i = 0; i < RD32(o + 0x2c); i++) {
        const uint32_t p = RD32(v + 4 * i);
        if (p && RD32(p) == RD32(RD32(p + 12) + 0x1c)) { WR32(l + 4 * n++, i); WR32(o + 0x3c, n); }
    }
    c->esp = E + 4;
}

/* ---------- poeira ---------- */
/* 0x4b4710: curva de três pontos ao longo da vida */
HOT double curve(uint32_t k, double x) {
    if (x < 0.0) return LF(k);
    if (x < LF(k + 0xc)) return x * ((LF(k + 4) - LF(k)) / LF(k + 0xc)) + LF(k);
    if (x < LF(k + 0x10)) return LF(k + 4);
    if (x < LF(k + 0x14)) return (LF(k + 8) - LF(k + 4)) * ((x - LF(k + 0x10)) / (LF(k + 0x14) - LF(k + 0x10))) + LF(k + 4);
    return LF(k + 8);
}
/* 0x4b5b30: anda uma partícula (forças, arrasto, posição) */
HOT void particle(CPU *c, uint32_t D, double dt, uint32_t P) {
    const uint32_t v = P + 0x10;
    double x = dt + LF(P + 0x60);
    SF(P + 0x60, x); x *= LF(P + 0x68); SF(P + 0x6c, x);
    const double v0 = LF(v), v1 = LF(v + 4), v2 = LF(v + 8), xf = (double)(float)x;
    const double speed = (double)(float)sqrt(v0 * v0 + v1 * v1 + v2 * v2);
    if (RD32(D + 0x7c) != 3) SF(P + 0x50, curve(D + 0x128, xf) * LF(0x7f2f6c) * dt + LF(P + 0x50));
    SF(P + 0x28, curve(D + 0xa4, xf) * LF(P + 0x20));
    SF(P + 0x2c, curve(D + 0xbc, xf) * LF(P + 0x24));
    const uint32_t C = D + 0xec;
    if (RD32(D + 0x17c)) {                        /* cor com variação própria: rara, segue no original */
        const uint32_t E = c->esp, tmp = E - 16;
        const uint32_t a[3] = { tmp, D, P };
        c->esp = E - 32; rt_guest_call(c, 0x4b58e0, 3, a); c->esp = E;
        CP(P + 0x30, tmp, 3);
    } else if (xf < 0.0) CP(P + 0x30, C, 3);      /* 0x4b4ad0 */
    else if (xf < LF(C + 0x30)) {
        const double k = xf / LF(C + 0x30);
        for (int i = 0; i < 12; i += 4) SF(P + 0x30 + i, (LF(C + 0x10 + i) - LF(C + i)) * k + LF(C + i));
    } else if (xf < LF(C + 0x34)) CP(P + 0x30, C + 0x10, 3);
    else if (xf < LF(C + 0x38)) {                 /* 0x490a50 */
        const double k = (double)(float)((xf - LF(C + 0x34)) / (LF(C + 0x38) - LF(C + 0x34)));
        for (int i = 0; i < 12; i += 4) SF(P + 0x30 + i, (LF(C + 0x20 + i) - LF(C + 0x10 + i)) * k + LF(C + 0x10 + i));
    } else CP(P + 0x30, C + 0x20, 3);
    SF(P + 0x3c, curve(D + 0xd4, LF(P + 0x6c)));
    const double len = sqrt(v0 * v0 + v1 * v1 + v2 * v2), k = len == 0.0 ? 0.0 : 1.0 / len;     /* 0x4a5dd0 */
    const double g = LF(D + 0xa0) * speed, n[3] = { v0, v1, v2 };
    for (int i = 0; i < 3; i++) {
        const uint32_t q = v + 4 * i, p = P + 4 * i;
        double w = (double)(float)((double)(float)(n[i] * k) * g + n[i]);
        w = (double)(float)(dt * LF(D + 0x80 + 4 * i) + w);
        SF(q, w);
        SF(p, LF(D + 0x90 + 4 * i) * dt + (double)(float)(w * dt + LF(p)));
    }
}
/* 0x4b6420 (thiscall; dt, caixa): todas as partículas de um emissor, a caixa que
   as contém (0x4b3cf0) e a lista das que continuam vivas */
void F_4b6420(CPU *c) {
    const uint32_t E = c->esp, T = c->ecx, h = RD32(T + 4), D = RD32(T + 12), o = RD32(T);
    uint32_t alive = 0, dead = 0;
    if (!h || !D) { c->eax = 0; c->esp = E + 12; return; }
    c->esp = E - 0x40;
    if (RD32(o + 8) == h) { const uint32_t a = o + 12; c->ecx = T + 0x30; rt_guest_call(c, 0x408c30, 1, &a); }
    const uint32_t B0 = RD32(E + 8), lo = RD32(0x7eb264), hi = RD32(0x7f5644);
    WR32(B0, lo); WR32(B0 + 0x10, hi); WR32(B0 + 0x14, hi); WR32(B0 + 0x18, hi); WR32(B0 + 4, lo); WR32(B0 + 8, lo);
    const double dt = LF(E + 4), half = LF(0x7eb268);
    const uint32_t B = T + 0x10, L = T + 0x2c40;
    for (uint32_t i = 0; i < RD32(T + 0x2c30); i++) {
        const uint32_t id = RD32(L + 4 * i), P = T + (id + 1) * 0x70;
        particle(c, D, dt, P);
        if (!(LF(P + 0x64) > LF(P + 0x60))) { dead++; continue; }
        alive++;
        const double x = LF(P + 0x6c), s = (double)(float)curve(h + 0xa8, x);
        const double r = (double)(float)((curve(h + 0xc0, x) + s) * half);
        for (int k = 0; k < 12; k += 4) {
            const double p = LF(P + k), a = p - r, b = p + r;
            if (LF(B + k) > a) SF(B + k, a);
            if (b > LF(B + 0x10 + k)) SF(B + 0x10 + k, b);
        }
        if (dead) WR32(L + 4 * (i - dead), id);
    }
    if (dead) {
        const uint32_t a[2] = { RD32(T + 0x2c30) - dead, E + 8 };
        WR32(E + 8, 0); c->ecx = T + 0x2c30; rt_guest_call(c, 0x4b4f90, 2, a);
    }
    c->eax = alive; c->esp = E + 12;
}

/* ---------- busca na árvore do mapa ----------
   0x4aa260 (thiscall; x, y, centro x, centro y, metade): o original chama a si
   mesmo a cada nível. Nó: 4 filhos; filho ímpar = folha com o número * 2 + 1. */
void F_4aa260(CPU *c) {
    const uint32_t E = c->esp;
    const double x = LF(E + 4), y = LF(E + 8), k = LF(0x7eb268);
    double cx = LF(E + 12), cy = LF(E + 16), h = LF(E + 20);
    uint32_t n = c->ecx;
    for (;;) {
        const int l = x < cx, u = y > cy;
        n = RD32(n + (u ? 0 : 8) + (l ? 0 : 4));
        if (n & 1) break;
        cy = (double)(float)(u ? cy + h : cy - h);
        cx = (double)(float)(l ? cx - h : cx + h);
        h = (double)(float)(k * h);
    }
    c->eax = c->ecx = n >> 1;
    c->esp = E + 24;
}
