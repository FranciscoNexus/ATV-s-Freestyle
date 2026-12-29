/* Depois de uma queda, com "Restauração automática" em Não: o piloto se levanta,
   caminha até o quadriciclo e sobe nele. (parte de semlimites.c)

   O jogo já faz o piloto se levantar: 0x540270 simula o boneco e, quando ele para,
   toca uma das animações GETUP (4,5 a 5,2 s: levanta e se limpa) e o deixa em pé. Isso quase nunca
   aparecia, porque a volta à pista vem antes. Aqui a volta espera (walk_bail). A câmera segue o
   piloto de perto (rt_walk_cam) e, quando o quadriciclo capotado está fora da imagem, ele é posto em pé
   atrás dela (walk_place); se já está em pé e parado, fica onde está. Só depois de a animação acabar ele anda.
   O acelerador corta tudo isso (apertado de novo depois da queda, ou 2 s sem soltar desde ela), e
   também o quadriciclo parado em cima do piloto: tela da volta, e na pista. Desde a queda ele não
   acelera o quadriciclo (rt_gas_block), e quando o piloto começa a subir não corta mais nada: volta
   a valer quando a animação termina. Quem rola ladeira abaixo é freado na terceira volta (roll_stop).
   Tudo acontece em F_5397f0, no fim do quadro do piloto, sobre a pose final dele: a rede de
   animação do jogo às vezes espelha a pose (nós "SingleFrameMirror"), e quem mexesse nela antes disso
   via o piloto trocar de lado.
   Não existe animação de andar: os passos são calculados (gait), e o boneco é levado até o lado do
   quadriciclo (walk_step). Para subir vale a animação do próprio jogo: cada personagem tem
   comemorações em que desce e sobe do quadriciclo, e o fim de uma delas é tocado aqui (final_pose).
   Sem ela, o jogo recoloca os dois, com a tela da volta. */
#include <time.h>
enum { B_ROOT = 2, B_BACK = 3, B_CHEST = 4, B_HEAD = 6, B_ARM_L = 12, B_FARM_L = 15, B_ARM_R = 25, B_FARM_R = 28,
       B_THIGH_L = 53, B_CALF_L, B_FOOT_L, B_TOE_L, B_THIGH_R = 61, B_CALF_R, B_FOOT_R, B_TOE_R, B_MAX = 71 };
enum { W_NONE, W_DOWN, W_WALK, W_TURN, W_MOUNT, W_END, W_DONE };   /* W_END = montado; W_DONE = o jogo recoloca */
static struct {
    int on, st, lost, bike_ok, up, moved;   /* up = a pose deste quadro está em pé; moved = já saiu andando */
    float t, tup, tot, dt;               /* desde a queda; parado em pé, já limpo; desde que começou a se levantar */
    float bike[3], bdir[3];              /* o quadriciclo agora */
    float p[3], yaw0[2], yaw[2];         /* quadril no mundo; direção (x, z) para onde ele olha */
    float face[2], root[3];              /* na pose: para onde olha, e onde fica o quadril */
    float ph, k, v, amp;                      /* passo, força do passo (0 a 1), velocidade */
    int gu, busy, was, ready, near, hold;      /* was = a animação de levantar já apareceu */
    float tg, tw, over, slow, rv, last[3];           /* começou a se levantar; a animação disso ainda não acabou; acabou; quadriciclo já em pé */
    int gas, cut;                        /* acelerador já solto depois da queda; apertado: volta à pista */
    float rg[3], cdt; int seen;          /* o corpo na queda; tempo para a câmera */
    uint32_t clip;                       /* uma animação do piloto, para achar a de subir do mesmo personagem */
    int put; float pp[3], pd[3];         /* pedido: pôr o quadriciclo em pp, virado para pd */
    float tgas, tlog; int gone, still, freed;   /* acelerador apertado sem soltar desde a queda; para o relato; o jogo já largou o boneco; quadros sem pose; já recolocado no quadriciclo pela tela da volta */
    float tstand, pb[3]; int kept;             /* há quanto tempo o quadriciclo está em pé e parado; onde estava; fica onde caiu */
    float turns, tland, brk, hq[4]; int hqn;   /* voltas que o corpo deu rolando; desde que tocou o chão; desde que está sendo freado; orientação dele no quadro anterior */
} walk;

/* ---------- contas ---------- */
typedef struct { float x, y, z, w; } Qt;
static Qt q_mul(Qt a, Qt b) {
    return (Qt){ a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                 a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
static void q_rot(Qt q, const float *v, float *o) {
    float tx = 2 * (q.y * v[2] - q.z * v[1]), ty = 2 * (q.z * v[0] - q.x * v[2]), tz = 2 * (q.x * v[1] - q.y * v[0]);
    o[0] = v[0] + q.w * tx + q.y * tz - q.z * ty; o[1] = v[1] + q.w * ty + q.z * tx - q.x * tz; o[2] = v[2] + q.w * tz + q.x * ty - q.y * tx;
}
static Qt q_axis(const float *a, float t) { float s = sinf(t / 2); return (Qt){ a[0] * s, a[1] * s, a[2] * s, cosf(t / 2) }; }

/* ---------- a pose ----------
   Chamado depois de 0x72cd90 (ovr_anim.c), que põe em `pose` a pose de uma animação:
   posição e rotação de cada osso, em relação ao osso pai. */
static int walk_par(int b) {
    switch (b) {
    case B_ARM_L: return 11; case 11: case 24: return B_CHEST; case B_FARM_L: return B_ARM_L;
    case B_ARM_R: return 24; case B_FARM_R: return B_ARM_R; case B_HEAD: return 5; case B_THIGH_L: case B_THIGH_R: return B_ROOT;
    }
    return b - 1;
}
static int full_pose(uint32_t pose) {   /* tem os ossos de fk_all? (um bit por osso) */
    static const uint32_t NEED[3] = { 0x7e1900c8, 0x00000787, 0x80000000 };
    if (RD32(pose + 0x18) < 3) return 0;
    for (int i = 0; i < 3; i++) if ((RD32(pose + 0x1c + 4 * i) & NEED[i]) != NEED[i]) return 0;
    return 1;
}
typedef struct { uint32_t p, q; Qt W[B_MAX]; float T[B_MAX][3]; } Fk;
static Qt q_ld(uint32_t a) { return (Qt){ ldf(a), ldf(a + 4), ldf(a + 8), ldf(a + 12) }; }
static void fk_bone(Fk *f, int b) {
    if (b == 0) { f->W[0] = (Qt){ 0, 0, 0, 1 }; f->T[0][0] = f->T[0][1] = f->T[0][2] = 0; return; }
    const int p = walk_par(b); float l[3] = { ldf(f->p + 16 * b), ldf(f->p + 16 * b + 4), ldf(f->p + 16 * b + 8) }, o[3];
    q_rot(f->W[p], l, o);
    for (int i = 0; i < 3; i++) f->T[b][i] = f->T[p][i] + o[i];
    f->W[b] = q_mul(f->W[p], q_ld(f->q + 16 * b));
}
static void fk_all(Fk *f) {
    static const uint8_t L[] = { 0, 1, 2, 3, 4, 5, 6, 11, 12, 15, 24, 25, 28, 53, 54, 55, 56, 61, 62, 63, 64 };
    for (unsigned i = 0; i < sizeof L; i++) fk_bone(f, L[i]);
}
int rt_walk_on;   /* 1 = o piloto está caído, levantando ou andando */
typedef struct { float p[B_MAX][3]; Qt q[B_MAX]; } Ps;
static void ps_get(uint32_t pose, Ps *s) {
    const uint32_t r = RD32(pose + 0x10), p = RD32(r), q = RD32(r + 4);
    for (int b = 0; b < B_MAX; b++) { for (int i = 0; i < 3; i++) s->p[b][i] = ldf(p + 16 * b + 4 * i); s->q[b] = q_ld(q + 16 * b); }
}
static void q_st(uint32_t a, Qt q) { stf(a, q.x); stf(a + 4, q.y); stf(a + 8, q.z); stf(a + 12, q.w); }
static void ps_put(uint32_t pose, const Ps *s) {
    const uint32_t r = RD32(pose + 0x10), p = RD32(r), q = RD32(r + 4);
    for (int b = 1; b < B_MAX; b++) { for (int i = 0; i < 3; i++) stf(p + 16 * b + 4 * i, s->p[b][i]); q_st(q + 16 * b, s->q[b]); }
}
static Qt q_mix(Qt a, Qt b, float w) {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -w : w;
    Qt m = { a.x * (1 - w) + b.x * s, a.y * (1 - w) + b.y * s, a.z * (1 - w) + b.z * s, a.w * (1 - w) + b.w * s };
    const float l = sqrtf(m.x * m.x + m.y * m.y + m.z * m.z + m.w * m.w);
    if (!(l > 1e-4f)) return b;
    m.x /= l; m.y /= l; m.z /= l; m.w /= l;
    return m;
}
static void ps_mix(Ps *a, const Ps *b, float w) {   /* a = a caminho de b */
    for (int k = 1; k < B_MAX; k++) { a->q[k] = q_mix(a->q[k], b->q[k], w); for (int i = 0; i < 3; i++) a->p[k][i] += (b->p[k][i] - a->p[k][i]) * w; }
}
static Qt q_inv(Qt q) { return (Qt){ -q.x, -q.y, -q.z, q.w }; }
static Qt q_mat(float A[3][3]) {   /* A[linha][coluna] */
    const float tr = A[0][0] + A[1][1] + A[2][2];
    if (tr > 0) { const float s = 2 * sqrtf(tr + 1); return (Qt){ (A[2][1] - A[1][2]) / s, (A[0][2] - A[2][0]) / s, (A[1][0] - A[0][1]) / s, s / 4 }; }
    const int i = A[1][1] > A[0][0] ? (A[2][2] > A[1][1] ? 2 : 1) : A[2][2] > A[0][0] ? 2 : 0, j = (i + 1) % 3, k = (i + 2) % 3;
    const float s = 2 * sqrtf(fmaxf(1e-6f, 1 + A[i][i] - A[j][j] - A[k][k])); float v[3];
    v[i] = s / 4; v[j] = (A[j][i] + A[i][j]) / s; v[k] = (A[k][i] + A[i][k]) / s;
    return (Qt){ v[0], v[1], v[2], (A[k][j] - A[j][k]) / s };
}
static void v_cross(const float *a, const float *b, float *o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float v_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float v_unit(float *a) { const float n = sqrtf(v_dot(a, a)); if (n > 1e-6f) for (int i = 0; i < 3; i++) a[i] /= n; return n; }
static void v_sub(const float *a, const float *b, float *o) { for (int i = 0; i < 3; i++) o[i] = a[i] - b[i]; }
/* a orientação de quem tem o comprido em u e o eixo da dobra perto de v */
static Qt q_frame(const float *u, const float *v) {
    float a[3], b[3], n[3], A[3][3]; memcpy(a, u, 12); v_unit(a);
    const float d = v_dot(a, v);
    for (int i = 0; i < 3; i++) b[i] = v[i] - d * a[i];
    v_unit(b); v_cross(a, b, n);
    for (int i = 0; i < 3; i++) { A[i][0] = a[i]; A[i][1] = b[i]; A[i][2] = n[i]; }
    return q_mat(A);
}
static int pose_look(uint32_t pose) {   /* em pé? de que lado está a frente, e onde está o quadril */
    if (!full_pose(pose)) return 0;
    Fk f; const uint32_t r = RD32(pose + 0x10); f.p = RD32(r); f.q = RD32(r + 4); fk_all(&f);
    const float low = fminf(f.T[B_FOOT_L][1], f.T[B_FOOT_R][1]) - .09f, hx = f.T[B_THIGH_L][0] - f.T[B_THIGH_R][0], hz = f.T[B_THIGH_L][2] - f.T[B_THIGH_R][2], n = sqrtf(hx * hx + hz * hz);
    if (f.T[B_HEAD][1] - low < 1.4f || n < .1f) return 0;
    walk.face[0] = hz / n; walk.face[1] = -hx / n;   /* (0,1,0) x eixo do quadril = para a frente */
    for (int i = 0; i < 3; i++) walk.root[i] = f.T[B_ROOT][i];
    return 1;
}
/* os ângulos de quem anda (graus), a cada 5% da passada, a partir do calcanhar tocando o chão:
   coxa para a frente, joelho dobrado e ponta do pé para cima */
static const int8_t HIP[21] = { 22, 22, 20, 17, 13, 9, 5, 1, -3, -7, -9, -9, -5, 1, 8, 15, 20, 23, 24, 23, 22 };
static const int8_t KNE[21] = { 4, 9, 15, 17, 16, 14, 10, 7, 6, 8, 14, 25, 40, 55, 62, 60, 49, 33, 17, 6, 4 };
static const int8_t ANK[21] = { 0, -4, -4, 0, 3, 5, 7, 9, 10, 9, 4, -8, -17, -15, -8, -2, 1, 2, 1, 0, 0 };
static float curve(const int8_t *t, float u) {   /* suave entre os pontos (Catmull-Rom), em radianos */
    u = (u - floorf(u)) * 20; const int i = (int)u % 20; const float x = u - (int)u;
    const float a = t[(i + 19) % 20], b = t[i], c = t[i + 1], d = t[(i + 2) % 20];
    return (b + .5f * x * (c - a + x * (2 * a - 5 * b + 4 * c - d + x * (3 * (b - c) + d - a)))) * (float)M_PI / 180;
}
static Ps wbase; static float gfoot[4]; static int glow;   /* a pose em que ele parou de se limpar; quanto cada calcanhar e ponta de pé está à frente do quadril, e qual está no chão */
/* a pose de quem anda: `u` = ponto da passada, `amp` = tamanho do passo (0 = em pé, reto), `k` = quanto já deixou a pose `wbase` */
static void gait(uint32_t pose, float u, float amp, float k) {
    if (!pose) return;
    static const uint8_t ORD[] = { 2, 3, 4, 5, 6, 11, 12, 15, 24, 25, 28, 53, 54, 55, 56, 61, 62, 63, 64 };
    const float rad = (float)M_PI / 180, dn[3] = { 0, -1, 0 }, up[3] = { 0, 1, 0 };
    Fk f; const uint32_t r = RD32(pose + 0x10); f.p = RD32(r); f.q = RD32(r + 4);
    ps_put(pose, &wbase); fk_all(&f); fk_bone(&f, 16); fk_bone(&f, 29);
    float ax[3], fw[3], a[3], b[3], h[3], t[3], D[3]; Qt R[B_MAX], W[B_MAX];
    v_sub(f.T[B_THIGH_L], f.T[B_THIGH_R], ax); ax[1] = 0; v_unit(ax); v_cross(up, ax, fw);
    const float low = fminf(fminf(f.T[B_FOOT_L][1] - .09f, f.T[B_TOE_L][1]), fminf(f.T[B_FOOT_R][1] - .09f, f.T[B_TOE_R][1]));
    const float c1 = cosf(2 * (float)M_PI * u), s1 = sinf(2 * (float)M_PI * u);
    /* tronco: a bacia gira com a perna da frente, os ombros ao contrário; o peso vai para a perna de apoio */
    const Qt lean = q_axis(ax, -(.02f + .04f * amp)), py = q_axis(up, -4 * rad * amp * c1), sy = q_axis(up, 5 * rad * amp * c1), roll = q_axis(fw, 2.5f * rad * amp * s1);
    v_sub(f.T[B_CHEST], f.T[B_ROOT], a); v_sub(f.T[B_THIGH_L], f.T[B_THIGH_R], b);
    const Qt Bh = q_frame(b, a), Th = q_frame(ax, up);
    R[2] = q_mul(q_mul(py, roll), q_mul(Th, q_inv(Bh)));
    v_sub(f.T[5], f.T[B_CHEST], a); v_sub(f.T[B_ARM_L], f.T[B_ARM_R], b);
    const Qt Rs = q_mul(Th, q_inv(q_frame(b, up)));   /* ombros retos; a curva das costas continua */
    R[4] = q_mul(sy, q_mul(lean, Rs)); R[3] = q_mix(R[2], R[4], .5f); R[5] = R[6] = Rs; R[11] = R[24] = R[4];
    for (int s = 0; s < 2; s++) {
        const float sg = s ? -1 : 1, uu = u + s * .5f, g = .25f + .75f * amp;
        /* braço: ao contrário da perna do mesmo lado */
        const int ar = s ? B_ARM_R : B_ARM_L, fa = s ? B_FARM_R : B_FARM_L;
        const float sw = -(17 * rad * cosf(2 * (float)M_PI * (uu - .02f)) + 2 * rad) * amp + 3 * rad, el = (14 + 12 * amp) * rad - 9 * rad * amp * cosf(2 * (float)M_PI * (uu - .04f));
        v_sub(f.T[fa], f.T[ar], a); v_sub(f.T[fa + 1], f.T[fa], b); v_cross(a, b, h);
        { float n = v_unit(h); if (n < .03f || v_dot(h, ax) < -.3f) memcpy(h, ax, 12); }
        Qt H = q_axis(up, sg * 20 * rad); float hx[3]; q_rot(H, ax, hx);           /* o cotovelo aponta um pouco para fora */
        Qt ab = q_axis(fw, sg * 9 * rad); q_rot(ab, dn, D); if (v_dot(D, ax) * sg < 0) { ab = q_inv(ab); q_rot(ab, dn, D); }
        q_rot(q_axis(ax, sw), D, t); R[ar] = q_mul(q_frame(t, hx), q_inv(q_frame(a, h)));
        { float tt[3]; q_rot(q_axis(hx, el), t, tt); R[fa] = q_mul(q_frame(tt, hx), q_inv(q_frame(b, h))); }
        /* perna */
        const int th = s ? B_THIGH_R : B_THIGH_L; const float hip = curve(HIP, uu) * amp + 2 * rad * (1 - amp), kn = curve(KNE, uu) * g + 4 * rad * (1 - amp), an = curve(ANK, uu) * amp, pit = (hip - kn + an) * amp;
        float c[3], ft[3]; v_sub(f.T[th + 1], f.T[th], a); v_sub(f.T[th + 2], f.T[th + 1], c); v_sub(f.T[th + 3], f.T[th + 2], ft);
        v_cross(c, ft, h); v_unit(h);
        H = q_axis(up, 6 * rad); q_rot(H, ax, hx); { float o2[3]; q_rot(H, fw, o2); if (v_dot(o2, ax) * sg < 0) q_rot(q_inv(H), ax, hx); }   /* pontas dos pés um pouco para fora */
        ab = q_axis(fw, 1.2f * rad); q_rot(ab, dn, D); if (v_dot(D, ax) * sg < 0) q_rot(q_inv(ab), dn, D);
        q_rot(q_axis(ax, hip), D, t); R[th] = q_mul(q_frame(t, hx), q_inv(q_frame(a, h)));
        q_rot(q_axis(ax, hip - kn), D, t); R[th + 1] = q_mul(q_frame(t, hx), q_inv(q_frame(c, h)));
        { float ff[3], hz = hypotf(ft[0], ft[2]), o2[3]; v_cross(hx, up, o2); if (v_dot(o2, fw) < 0) for (int i = 0; i < 3; i++) o2[i] = -o2[i];
          for (int i = 0; i < 3; i++) ff[i] = o2[i] * hz; ff[1] = ft[1];           /* parado, o pé fica como está no chão */
          q_rot(q_axis(hx, pit), ff, t); R[th + 2] = q_mul(q_frame(t, hx), q_inv(q_frame(ft, h))); }
        const float bend = uu - floorf(uu) > .3f && uu - floorf(uu) < .68f ? fminf(.6f, fmaxf(0, -pit) * .8f) : 0;
        R[th + 3] = q_mul(q_axis(hx, bend), R[th + 2]);
    }
    for (unsigned i = 0; i < sizeof ORD; i++) {
        const int j = ORD[i], p = walk_par(j); W[j] = q_mul(R[j], f.W[j]);
        q_st(f.q + 16 * j, q_mix(wbase.q[j], q_mul(q_inv(j == 2 ? f.W[1] : W[p]), W[j]), k));
    }
    /* pés: calcanhar e ponta, para saber qual está no chão */
    float base[4][3]; const Fk g0 = f;
    for (int s = 0; s < 2; s++) {
        const int fo = s ? B_FOOT_R : B_FOOT_L; float ft[3]; v_sub(f.T[fo + 1], f.T[fo], ft); ft[1] = 0; v_unit(ft);
        for (int i = 0; i < 3; i++) { base[2 * s][i] = -.05f * ft[i]; base[2 * s + 1][i] = .06f * ft[i]; }
        base[2 * s][1] = low - f.T[fo][1]; base[2 * s + 1][1] = low - f.T[fo + 1][1];
        if (base[2 * s][1] < -.12f) base[2 * s][1] = -.12f;
        if (base[2 * s + 1][1] < -.05f) base[2 * s + 1][1] = -.05f;
    }
    fk_all(&f);
    float y = 1e9f;
    for (int i = 0; i < 4; i++) {
        const int bo = (i > 1 ? B_FOOT_R : B_FOOT_L) + (i & 1); float l[3], o[3];
        q_rot(q_inv(g0.W[bo]), base[i], l); q_rot(f.W[bo], l, o);
        for (int j = 0; j < 3; j++) o[j] += f.T[bo][j] - (j == 1 ? 0 : f.T[B_ROOT][j]);
        gfoot[i] = v_dot(o, fw); if (o[1] < y) { y = o[1]; glow = i; }
    }
    /* o ponto mais baixo fica no chão, e o quadril balança de leve para o lado do apoio */
    float d[3] = { 0, low - y, 0 }, l[3]; for (int i = 0; i < 3; i += 2) d[i] = -ax[i] * -.018f * amp * k * s1;
    q_rot(q_inv(f.W[1]), d, l);
    for (int i = 0; i < 3; i++) stf(f.p + 16 * B_ROOT + 4 * i, ldf(f.p + 16 * B_ROOT + 4 * i) + l[i]);
}

/* ---------- subir no quadriciclo ----------
   O arquivo de cada personagem (rider_01 a rider_07.ark) traz as comemorações dele. Aqui
   ficam só os números para achar, em cada um, a animação que termina com o piloto
   subindo: uma soma dos dados de compressão dela, de que segundo a que segundo ele sobe, onde
   está o quadril no começo (x para a direita e z para a frente do quadriciclo) e para onde olha. */
static const struct { uint32_t sum; float t0, t1, x, z, fx, fz; } MNT[7] = {
    { 0x86ad8354,  2.97f,  4.50f,  .71f, -.38f, -.14f,  .99f },
    { 0x6008213b,  8.13f,  9.75f,  .62f, -.29f, -.83f,  .55f },
    { 0x0ccd1b08,  9.97f, 11.20f, -.56f, -.23f,  .80f,  .59f },
    { 0xbb0f38fe,  8.17f,  9.60f,  .63f, -.27f, -.99f,  .16f },
    { 0xf472a649,  0.00f,  1.90f, -.65f, -.14f,  .43f, -.90f },
    { 0x8e2d243c,  7.57f,  8.95f,  .84f, -.07f, -1.0f,  .03f },
    { 0xce1ff7e5,  0.00f,  1.90f, -.65f, -.14f,  .43f, -.90f },
};
static uint32_t mnt_at[7];
static uint32_t clip_sum(uint32_t clip) {
    uint32_t h = 0x811c9dc5, t = RD32(clip + 0x1c);
    if (t < 0x10000 || RD32(clip + 0x18) != 70) return 0;
    for (int i = 0; i < 840; i++) h = (h ^ RD32(t + 4 * i)) * 0x01000193;
    return h;
}
/* 0x722ae0 (thiscall(animação)): acerta os ponteiros de uma animação recém-carregada.
   +4 duração, +8 quadros por segundo, +0x18 ossos, +0x1c dados de compressão (12 floats por osso). */
void F_722ae0_gen(CPU *c);
void F_722ae0(CPU *c) {
    const uint32_t clip = c->ecx;
    F_722ae0_gen(c);
    const uint32_t h = clip_sum(clip);
    for (int i = 0; h && i < 7; i++) if (MNT[i].sum == h) mnt_at[i] = clip;
}
/* a animação de subir do mesmo arquivo em que está `clip`: a mais próxima na memória */
static int mnt_find(uint32_t clip) {
    int best = -1; int64_t bd = 16 << 20;
    for (int i = 0; clip && i < 7; i++) {
        if (!mnt_at[i]) continue;
        const int64_t d = llabs((int64_t)mnt_at[i] - clip);
        if (d < bd && RD32(mnt_at[i]) == RD32(clip) && clip_sum(mnt_at[i]) == MNT[i].sum) { bd = d; best = i; }
    }
    return best;
}
static struct { int on, e, conv, go; uint32_t clip; float t, w, th, sat, M[4][3]; } mnt;   /* w = quanto vale a animação de subir; M = o piloto a pé no mundo; go = o jogo já o tem sentado; th = há quanto tempo montou */
static float bikeM[4][3];   /* o quadriciclo: direita, cima, frente e posição */
/* leva a pose a pé para o eixo do quadriciclo, mexendo só no quadril */
static void pose_to_bike(uint32_t pose) {
    Fk f; const uint32_t r = RD32(pose + 0x10); float A[3][3], d[3], t[3], l[3];
    f.p = RD32(r); f.q = RD32(r + 4); fk_all(&f);
    for (int i = 0; i < 3; i++) {
        d[i] = 0;
        for (int k = 0; k < 3; k++) d[i] += (mnt.M[3][k] - bikeM[3][k]) * bikeM[i][k];
        for (int j = 0; j < 3; j++) { A[i][j] = 0; for (int k = 0; k < 3; k++) A[i][j] += bikeM[i][k] * mnt.M[j][k]; }
    }
    const Qt q = q_mat(A), inv = q_inv(f.W[1]);
    q_rot(q, f.T[B_ROOT], t);
    for (int i = 0; i < 3; i++) t[i] += d[i] - f.T[1][i];
    q_rot(inv, t, l);
    for (int i = 0; i < 3; i++) stf(f.p + 16 * B_ROOT + 4 * i, l[i]);
    q_st(f.q + 16 * B_ROOT, q_mul(inv, q_mul(q, f.W[B_ROOT])));
}
/* 0x7228d0 (cdecl; animação, segundo, mapa, quantos ossos, lista de ossos, pose): a pose de
   uma animação. Aqui só se anota o que a rede do piloto está tocando; quem usa é F_5397f0, no fim do quadro dele. */
static int up_busy, clip_mute; static uint32_t up_clip;
void F_7228d0_gen(CPU *c);
void F_7228d0(CPU *c) {
    const uint32_t E = c->esp, clip = RD32(E + 4);
    if (rt_walk_on && !clip_mute && RD32(clip + 0x18) == 70) {
        up_clip = clip;
        const float at = ldf(E + 8), len = ldf(clip + 4);      /* as de levantar são as únicas compridas nessa hora: 4,5 a 5,2 s */
        if (len > 4 && len < 6 && at > 0 && at < len - .12f) up_busy = 1;
    }
    F_7228d0_gen(c);
}
/* a pose da animação de subir no segundo t, pelo código do jogo */
static int mnt_pose(CPU *c, float t, Ps *o) {
    static uint32_t po, id;
    if (!po) {
        const uint32_t a = rt_malloc(0x1000); if (!a) return 0;
        const uint32_t b = (a + 15) & ~15u; memset(M + b, 0, 0xc00);
        po = b; id = b + 0x60; WR32(po + 0x10, b + 0x40); WR32(b + 0x40, b + 0x100); WR32(b + 0x44, b + 0x600);
        WR32(po + 4, B_MAX); WR32(po + 0x14, B_MAX); WR32(po + 0x18, 3);
        for (int i = 0; i < 70; i++) WR16(id + 2 * i, i + 1);
    }
    for (int i = 0; i < 3; i++) WR32(po + 0x1c + 4 * i, 0);
    CPU keep = *c; uint32_t tf; memcpy(&tf, &t, 4);
    const uint32_t a[6] = { mnt.clip, tf, 0, 70, id, po };
    clip_mute = 1; rt_guest_call(c, 0x7228d0, 6, a); clip_mute = 0; *c = keep;
    if (!full_pose(po)) return 0;
    ps_get(po, o);
    return 1;
}

/* ---------- o quadriciclo ---------- */
extern uint32_t rt_race_obj; int rt_ground(CPU *c, uint32_t game, float x, float z, float *y);   /* overrides.c */
static int walk_ground(CPU *c, float x, float z, float *y) {
    if (!rt_race_obj) return 0;
    CPU keep = *c;
    const int ok = rt_ground(c, RD32(rt_race_obj + 4), x, z, y) && isfinite(*y);
    *c = keep;
    return ok;
}
static uint32_t me_idx(uint32_t game) { return RD32(RD32(game + 0xe4) + 0x50); }
/* os dados de queda e volta do piloto do aparelho; a saída de 0x4e51e0 fica em +4 */
static uint32_t me_info(void) {
    const uint32_t g = rt_race_obj ? RD32(rt_race_obj + 4) : 0, a = g ? RD32(g + 0x160) : 0;
    return a ? RD32(RD32(a + 0xc) + 4 * me_idx(g)) : 0;
}
/* 0x411ff0 (thiscall(corrida), uma vez por quadro): põe no chão, parado e em pé, quem tem +0x2d
   ligado nos dados de volta, em +0x30, virado para +0x40, com a velocidade de +0x50. É o
   que a tela da volta usa; aqui serve para levar o quadriciclo sem tela nenhuma. */
void F_411ff0_gen(CPU *c);
void F_411ff0(CPU *c) {
    const uint32_t I = walk.on && walk.put ? me_info() : 0;
    uint32_t sv[9]; uint8_t on = 0;
    if (I) {
        for (int i = 0; i < 9; i++) sv[i] = RD32(I + 0x30 + 4 * i);
        on = RD8(I + 0x2d); WR8(I + 0x2d, 1); stf(I + 0x50, 0);
        for (int i = 0; i < 3; i++) { stf(I + 0x30 + 4 * i, walk.pp[i]); stf(I + 0x40 + 4 * i, walk.pd[i]); }
    }
    F_411ff0_gen(c);
    if (I) { WR8(I + 0x2d, on); for (int i = 0; i < 9; i++) WR32(I + 0x30 + 4 * i, sv[i]); }
    walk.put = 0;
}
static float ride_pos[3];   /* onde está o quadriciclo do piloto do aparelho */
static float cam_az;   /* de que lado do piloto a câmera está: (sen, cos) = (x, z) */
/* quanto o chão sobe ou desce a 1 m de (x, z); < 0 = sem chão */
static float walk_slope(CPU *c, float x, float z, float *y) {
    float s = 0, h;
    if (!walk_ground(c, x, z, y)) return -1;
    for (int j = 0; j < 4; j++) { if (!walk_ground(c, x + (j == 0) - (j == 1), z + (j == 2) - (j == 3), &h)) return -1; s = fmaxf(s, fabsf(h - *y)); }
    return s;
}
/* procura um lugar plano a partir de `d` metros do piloto, atrás da câmera, e leva o quadriciclo para lá.
   Numa ladeira procura mais longe e, por fim, em toda a volta. 0 = nenhum lugar onde ele pare em pé. */
static int walk_place(CPU *c, float d) {
    float best = 1e9f, y0 = walk.rg[1];
    walk_ground(c, walk.rg[0], walk.rg[2], &y0);
    for (int k = 0; k < 4 * 17 && !(best < 1.2f && k % 17 == 0); k++) {
        const int j = k % 17; const float a = cam_az + .37f * ((j + 1) / 2) * (j & 1 ? 1 : -1), D = d + 2.5f * (k / 17), x = walk.rg[0] + sinf(a) * D, z = walk.rg[2] + cosf(a) * D;
        float y; const float s = walk_slope(c, x, z, &y);
        if (s < 0 || s > .7f || fabsf(y - y0) > .8f * D) continue;
        const float v = .3f * fabsf(y - y0) + 2 * s + .12f * j + (j > 6 ? 1 : 0) + .4f * (k / 17);
        if (v < best) { best = v; walk.pp[0] = x; walk.pp[1] = y; walk.pp[2] = z; }
    }
    if (best > 1e8f) return 0;
    /* de lado para o piloto, com o lado por onde ele sobe virado para ele; o resto do giro vai para a direção em que ele andava */
    const int e = mnt_find(walk.clip); const float sd = e >= 0 && MNT[e].x < 0 ? -1 : 1;
    float ux = walk.rg[0] - walk.pp[0], uz = walk.rg[2] - walk.pp[2]; const float n = sqrtf(ux * ux + uz * uz); if (!(n > .1f)) return 0;
    ux *= sd / n; uz *= sd / n;                      /* a direita do quadriciclo: (frente z, -frente x) */
    const float fx = -uz, fz = ux, g = fmaxf(-.6f, fminf(.6f, atan2f(fz * ride_dir[0] - fx * ride_dir[2], fx * ride_dir[0] + fz * ride_dir[2])));
    walk.pd[0] = fx * cosf(g) + fz * sinf(g); walk.pd[1] = 0; walk.pd[2] = fz * cosf(g) - fx * sinf(g);
    walk.put = 1;
    return 1;
}
int rt_gas_held(void) __attribute__((weak));   /* input_pad.c */
static int cam_sees(const float *p);
static float cam_far;   /* a que distância do piloto a câmera está, na horizontal */
/* a cada quadro do piloto, antes de o jogo decidir (F_4e51e0). 1 = ele já está montado: acabou a queda */
/* até quando o acelerador fica sem efeito e o quadriciclo mudo. É um prazo curto, renovado a cada
   quadro: se a corrida acaba ou o jogo sai dali no meio, os dois voltam sozinhos */
static double gas_off, bike_mute;
static double wall_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int rt_gas_block(void) { return gas_off && wall_s() < gas_off; }     /* input_pad.c */
int rt_bike_mute(void) { return bike_mute && wall_s() < bike_mute; } /* overrides.c, Event::start */
void rt_bike_hush(CPU *c);
static void walk_locks(CPU *c) {   /* no fim de F_4e51e0 */
    static int was;
    const int on = rt_walk_on || mnt.on, mute = (rt_walk_on && walk.near) || mnt.on;
    gas_off = on ? wall_s() + .4 : 0;
    if (mute && !bike_mute) rt_bike_hush(c);
    bike_mute = mute ? wall_s() + .4 : 0;
    if (was && !on) diag("corrida", "acelerador liberado%s", rt_gas_held && rt_gas_held() ? ", já apertado" : "");
    was = on;
}
static int walk_bail(CPU *c, uint32_t in, uint32_t out, uint32_t o, float dt) {
    const uint32_t why = RD32(out);
    walk.cdt += dt;
    if (mnt.on && !mnt.conv) { mnt.th += dt; if (mnt.go || mnt.th > 1.2f) mnt.w -= dt / .35f; if (mnt.w <= 0 || (RD32(out + 0x14) && !walk.on)) mnt.on = 0; }   /* já dirigindo: a pose de subir some aos poucos */
    if (walk.on && RD32(out + 0x14) >= 4) { rt_walk_on = 1; walk.dt += dt; return 0; }   /* tela da volta: ele fica onde chegou */
    if (!sl_walk || RD32(out + 0x14) != 1 || why < 1 || why > 9) { rt_walk_on = 0; return 0; }
    if (!walk.on) { memset(&walk, 0, sizeof walk); mnt.on = 0; walk.on = 1; walk.st = W_DOWN; diag("corrida", "queda (motivo %d): o piloto volta andando", why); }
    rt_walk_on = 1; walk.t += dt; walk.dt += dt;
    for (int i = 0; i < 3; i++) walk.bike[i] = ldf(in + 4 * i);
    const float x = ldf(in + 0x30), z = ldf(in + 0x38), n = sqrtf(x * x + z * z);
    if (n > .3f) { walk.bdir[0] = x / n; walk.bdir[2] = z / n; } else if (!walk.bike_ok) memcpy(walk.bdir, ride_dir, 12);
    walk.bdir[1] = 0; walk.bike_ok = 1;
    if (RD8(in + 0x9c) && walk.st > W_DOWN) walk.lost = 1;               /* o quadriciclo caiu do mapa */
    /* o quadriciclo parado em cima dele (o boneco não consegue levantar), ou ele preso em algum lugar: volta sozinho */
    if (walk.st == W_DOWN && walk.seen && !walk.gu && dt > 0) {
        float b = 0, v = 0, d = 0; static float pb[3];
        for (int i = 0; i < 3; i++) { const float x1 = walk.bike[i] - pb[i], x2 = walk.rg[i] - walk.last[i], x3 = walk.bike[i] - walk.rg[i]; b += x1 * x1; v += x2 * x2; d += x3 * x3; pb[i] = walk.bike[i]; walk.last[i] = walk.rg[i]; }
        b = sqrtf(b) / dt; v = sqrtf(v) / dt; d = sqrtf(d); walk.rv += (fminf(v, 30) - walk.rv) * fminf(1, 6 * dt);
        walk.over = d < 1.3f && b < 1.5f && walk.rv < 1.5f ? walk.over + dt : fmaxf(0, walk.over - dt);
        walk.slow = walk.rv < .8f ? walk.slow + dt : fmaxf(0, walk.slow - 2 * dt);
        if (!walk.cut && (walk.over >= 2 || walk.slow >= 6)) {
            walk.cut = 1; walk.st = W_DONE;
            diag("corrida", "%s, %.1f s depois da queda (a %.1f m): volta à pista", walk.over >= 2 ? "quadriciclo em cima do piloto" : "piloto preso", walk.t, d);
        }
    }
    if (dt > 0) {
        float d = 0; for (int i = 0; i < 3; i++) { const float x1 = walk.bike[i] - walk.pb[i]; d += x1 * x1; walk.pb[i] = walk.bike[i]; }
        walk.tstand = ldf(in + 0x24) > .8f && sqrtf(d) < .5f * dt ? walk.tstand + dt : 0;
    }
    /* em pé e parado, à vista ou perto: não sai do lugar, e o piloto vai até ele */
    if (walk.st == W_DOWN && walk.gu && !walk.near && walk.tstand > .5f && walk.tg > .3f) {
        const float d = hypotf(walk.bike[0] - walk.rg[0], walk.bike[2] - walk.rg[2]); const int seen = cam_sees(walk.bike);
        if (d < (seen ? 25 : 12) && fabsf(walk.bike[1] - walk.rg[1]) < 1 + .8f * d) {
            walk.near = walk.kept = 1;
            diag("corrida", "quadriciclo já em pé a %.1f m do piloto, %.1f s depois da queda, %s da imagem: fica onde está", d, walk.t, seen ? "dentro" : "fora");
        }
    }
    if (walk.st == W_DOWN && walk.gu && !walk.near) {                    /* levantando: o quadriciclo é posto em pé atrás da câmera, com o caído fora da imagem */
        walk.tg += dt; if (walk.ready) walk.tw += dt;
        const int seen = cam_sees(walk.bike);
        if (walk.tg > .5f && (!seen || walk.tw > 1.5f) && walk_place(c, fmaxf(4.6f, cam_far + 2.2f))) {
            walk.near = 1;
            diag("corrida", "quadriciclo em pé a %.1f m do piloto, %.1f s depois da queda, o caído %s da imagem", hypotf(walk.pp[0] - walk.rg[0], walk.pp[2] - walk.rg[2]), walk.t, seen ? "dentro" : "fora");
        } else if (walk.tw > 1.5f) { walk.st = W_DONE; walk.cut = 1; diag("corrida", "sem lugar plano para o quadriciclo: volta à pista"); }
    }
    if (walk.st == W_DOWN && walk.ready && walk.near) {                  /* levantou e se limpou: sai andando */
        {
            walk.st = W_WALK; walk.hold = 2;
            diag("corrida", "piloto em pé e limpo depois de %.1f s; animação de subir: %d", walk.t, mnt.e + 1);
        }
    }
    /* o dedo no acelerador da tela ou o gatilho do controle, direto (o valor do jogo, +0x94, não chega
       nessa hora, e com AUTO ligado estaria sempre apertado). Aperto novo vale na hora; quem
       caiu acelerando e não soltou, depois de 2 s */
    const int gas = rt_gas_held ? rt_gas_held() : ldf(in + 0x94) > .3f;
    if (!gas && !walk.gas) { walk.gas = 1; diag("corrida", "acelerador solto %.1f s depois da queda", walk.t); }
    walk.tgas = gas ? walk.tgas + dt : 0;
    if (gas && walk.st < W_MOUNT && !walk.cut && (walk.gas || walk.tgas >= 2)) {
        walk.cut = 1; walk.st = W_DONE; diag("corrida", "acelerador %s, %.1f s depois da queda: volta à pista", walk.gas ? "apertado" : "sem soltar", walk.t);
    }
    const int skip = RD8(in + 0xa1) != 0;                                /* "Voltar à pista", no menu de pausa */
    if (walk.st < W_MOUNT && (skip || walk.lost || walk.t > (walk.st == W_DOWN ? 25 : 70))) {
        diag("corrida", "piloto a pé: %s depois de %.1f s", walk.lost ? "quadriciclo perdido" : skip ? "pulado" : walk.gu ? "não chegou" : "não parou de cair", walk.t);
        if (walk.st == W_DOWN) walk.cut = 1;
        walk.st = W_DONE;
    }
    if (walk.st == W_END) return 1;
    WR8(in + 0xcb, 0);                                                   /* o botão com que o jogo pula a queda não vale */
    stf(o, 0);                                                           /* o tempo da queda não passa... */
    if (walk.st == W_DONE) { stf(o, 1000); WR8(in + 0x50, 0); }          /* ...até ele chegar */
    return 0;
}
static float turn_to(float ux, float uz, float mx) {   /* gira o piloto até `mx` radianos para (ux, uz); devolve o que faltava */
    const float y0 = walk.yaw[0], y1 = walk.yaw[1], a = atan2f(y1 * ux - y0 * uz, y0 * ux + y1 * uz), s = fmaxf(-mx, fminf(mx, a)), cs = cosf(s), sn = sinf(s);
    walk.yaw[0] = y0 * cs + y1 * sn; walk.yaw[1] = y1 * cs - y0 * sn;
    return fabsf(a);
}
/* 0x540270 (thiscall(boneco); quadriciclo, saída, dt, 4 poses): o boneco do piloto.
   Saída: +0x18 a +0x50 a matriz dele no mundo (uma linha por eixo, e a posição).
   boneco+0x4c4c = onde está o corpo; +0x4dc8 > 0 = já está se levantando, com a matriz
   parada. A matriz do quadriciclo fica em +0x1e0. */
void F_540270_gen(CPU *c);
static int doll_ran;               /* 0x540270 cuidou do piloto do aparelho neste quadro */
static uint32_t doll_own;          /* boneco que andou com F_5397f0: é preciso soltá-lo depois */
static int me_bike(uint32_t bk) { const uint32_t g = rt_race_obj ? RD32(rt_race_obj + 4) : 0; return !g || bk == RD32(RD32(g + 0xbc) + 0x20 + 4 * me_idx(g)); }
static void walk_step(CPU *c, uint32_t bk, uint32_t m, uint32_t pose);
static void final_pose(CPU *c, uint32_t bk, uint32_t pose);
/* Ladeira abaixo o corpo rolava até o fim dela: 0x540270 só escolhe a pose de levantar quando a
   energia do corpo cai abaixo de [0x8ca618]. Depois de umas três voltas (ou 6 s) no chão, o corpo é
   freado aos poucos e aquele limite deixa de valer. As velocidades estão no motor de física, em
   [[0x97efd0]+0xcc] + 0x80 * corpo (+0x10 linear, +0x20 angular), e os 15 corpos em boneco+0x4c70.
   boneco+0x3f2c = orientação da bacia; [boneco+0x4cc0]+0x9e = quadros desde a última batida.
   Devolve 1 para levantar já. */
static int roll_stop(CPU *c, uint32_t o, float dt) {
    if (!rt_walk_on || walk.st != W_DOWN || walk.gu || !walk.seen || !(dt > 0) || dt > .2f) return 0;
    const uint32_t w = RD32(0x97efd0), b = w ? RD32(w + 0xcc) : 0; if (!b) return 0;
    float y, q[4], d = 0; for (int i = 0; i < 4; i++) { q[i] = ldf(o + 0x3f2c + 4 * i); d += q[i] * walk.hq[i]; }
    const int low = RD16(RD32(o + 0x4cc0) + 0x9e + 2 * RD16(o + 0x4e3e)) < 10 || (walk_ground(c, walk.rg[0], walk.rg[2], &y) && fabsf(walk.rg[1] - y) < 1.2f);
    if (low || walk.tland > 0) walk.tland += dt;
    if (walk.hqn && low && isfinite(d)) { const float a = 2 * acosf(fminf(1, fabsf(d))); if (a > 2 * dt) walk.turns += a / (2 * (float)M_PI); }
    memcpy(walk.hq, q, sizeof q); walk.hqn = 1;
    if (walk.brk <= 0 && !(low && (walk.turns >= 2.2f || walk.tland > 6))) return 0;
    if (walk.brk <= 0) diag("corrida", "piloto rolando: %.1f voltas em %.1f s no chão; freado", walk.turns, walk.tland);
    walk.brk += dt;
    const float g = fminf(1, walk.brk / .3f), kv = expf(-5 * g * dt), kw = expf(-6 * g * dt); float vy = 0;
    for (int i = 0; i < 15; i++) {
        const uint32_t v = b + 0x80 * RD16(o + 0x4c70 + 2 * i) + 0x10;
        stf(v, ldf(v) * kv); stf(v + 8, ldf(v + 8) * kv); if (ldf(v + 4) > 0) stf(v + 4, ldf(v + 4) * kv);
        for (int j = 0; j < 3; j++) stf(v + 0x10 + 4 * j, ldf(v + 0x10 + 4 * j) * kw);
        vy += ldf(v + 4) / 15;
    }
    return low && walk.brk > .6f && fabsf(vy) < 4;
}
void F_540270(CPU *c) {
    const uint32_t o = c->ecx, bk = RD32(c->esp + 4), m = RD32(c->esp + 8) + 0x18;
    if (rt_walk_on && RD32(o + 0x4cc0) && RD16(o + 0x3e38) > 1 && me_bike(bk) && roll_stop(c, o, ldf(c->esp + 0xc))) {
        const uint32_t e = RD32(0x8ca618); stf(0x8ca618, 1e9f);
        F_540270_gen(c);
        WR32(0x8ca618, e);
    } else F_540270_gen(c);
    if (!(rt_walk_on || mnt.on || doll_own) || !RD32(o + 0x4cc0) || !me_bike(bk)) return;
    doll_ran = 1;
    if (mnt.on && !mnt.conv) {
        if (RD8(o)) for (int i = 0; i < 0x40; i += 4) WR32(m + i, RD32(bk + 0x1e0 + i));   /* acabou de montar, e o jogo ainda não soltou o boneco */
        return;
    }
    if (!rt_walk_on || walk.freed || walk.st == W_NONE) return;
    float g[3]; for (int i = 0; i < 3; i++) g[i] = ldf(o + 0x4c4c + 4 * i);
    if (isfinite(g[0]) && isfinite(g[1]) && isfinite(g[2]) && fabsf(g[0]) + fabsf(g[2]) > .01f) { if (!walk.gu) memcpy(walk.rg, g, 12); walk.seen = 1; }
    if (!walk.gu) {
        if (!RD8(o) || !RD16(o + 0x4dc8)) return;
        walk.gu = 1; walk.dt = 0; walk.tup = walk.tot = 0; diag("corrida", "piloto começou a se levantar, %.1f s depois da queda (%.1f voltas, %.1f s no chão)", walk.t, walk.turns, walk.tland);
    }
}
/* 0x5397f0 (thiscall(animação do piloto); quadriciclo, saída, dt; ret 0xc): o fim do quadro do
   piloto, chamado sempre, esteja ele no quadriciclo, caindo ou em pé. +4 = o boneco. Na saída,
   +0x58 = 1 manda usar a matriz de +0x18; 0, a do quadriciclo. Nenhum dos dois muda
   sozinho depois que o jogo larga o boneco: por isso o piloto congelava no meio do passo. */
void F_5397f0_gen(CPU *c);
/* a pose final da rede de animação (0x721860: resultado 0 da rede, +0x10), que o jogo converte em
   matrizes dentro de 0x5397f0. É a única que já passou por misturas e espelhamento. */
static uint32_t net_pose(CPU *c, uint32_t net) {
    if (!net) return 0;
    CPU keep = *c; const uint32_t a[1] = { 0 };
    c->ecx = net; const uint32_t at = rt_guest_call(c, 0x580070, 1, a), p = at ? RD32(at + 0x10) : 0;
    *c = keep;
    return p && full_pose(p) ? p : 0;
}
void F_5397f0(CPU *c) {
    const uint32_t o = RD32(c->ecx + 4), bk = RD32(c->esp + 4), out = RD32(c->esp + 8);
    if ((rt_walk_on || doll_own || mnt.on) && RD32(o + 0x4cc0) && me_bike(bk)) {
        const uint32_t pose = net_pose(c, RD32(RD32(c->ecx)));
        static int told; if (!told) { told = 1; diag("corrida", "pose final do piloto: %x, ossos %x %x %x", pose, pose ? RD32(pose + 0x1c) : 0, pose ? RD32(pose + 0x20) : 0, pose ? RD32(pose + 0x24) : 0); }
        /* tela da volta: o jogo já pôs o quadriciclo no lugar (+0x27c = 0), e o piloto vai junto */
        if (rt_walk_on && walk.gu && walk.st == W_DONE && !RD32(bk + 0x27c)) { walk.freed = 1; walk.moved = 0; walk.k = 0; }
        const int foot = rt_walk_on && !walk.freed;
        if (up_clip) walk.clip = up_clip;
        if (foot && walk.gu) {
            walk.busy = up_busy; if (up_busy) walk.was = 1;
            walk.up = pose && !walk.moved && pose_look(pose);
            if (!doll_ran && !walk.gone) { walk.gone = 1; diag("corrida", "o jogo largou o boneco %.1f s depois da queda; o app continua com ele (passo %d)", walk.t, walk.st); }
            walk_step(c, bk, out + 0x18, pose);
            if (!doll_ran) doll_own = o;
            if (walk.moved || walk.gone) WR32(out + 0x58, 1);
        } else if (!foot && doll_own) {   /* montou, ou voltou à pista: solta o boneco, como o jogo faz no fim de 0x540270 */
            if (!doll_ran && doll_own == o) {
                CPU keep = *c;
                c->ecx = o; rt_guest_call(c, 0x53eb80, 0, NULL); *c = keep;
                WR32(out + 0x138, 0); WR32(out + 0x58, 0);
                for (int i = 0; i < 0x40; i += 4) WR32(out + 0x18 + i, RD32(bk + 0x1e0 + i));
                diag("corrida", "piloto de volta ao quadriciclo");
            }
            doll_own = 0;
        }
        if (pose) final_pose(c, bk, pose);
        doll_ran = 0;
    }
    up_busy = 0; up_clip = 0;   /* o próximo piloto toca as dele */
    F_5397f0_gen(c);
}
/* o quadriciclo que ficou onde caiu pode estar com o lado de subir virado para o outro lado: o piloto
   contorna a frente ou a traseira dele, em vez de atravessar. Troca `w` pelo próximo ponto do caminho; 1 = trocou */
static int walk_around(float side, float *w) {
    const float x0 = walk.p[0] - bikeM[3][0], z0 = walk.p[2] - bikeM[3][2];
    const float lx = side * (x0 * bikeM[0][0] + z0 * bikeM[0][2]), lz = x0 * bikeM[2][0] + z0 * bikeM[2][2], e = lz < 0 ? -1 : 1;
    if (lx > .55f) return 0;
    const float x = side * (fabsf(lz) < 1.35f ? -1.05f : 1.05f), z = 1.6f * e;
    for (int i = 0; i < 3; i++) w[i] = bikeM[3][i] + x * bikeM[0][i] + z * bikeM[2][i];
    return 1;
}
/* um quadro do piloto depois da queda; m = a matriz dele no mundo */
static void walk_step(CPU *c, uint32_t bk, uint32_t m, uint32_t pose) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) bikeM[i][j] = ldf(bk + 0x1e0 + 16 * i + 4 * j);
    const float dt = fminf(walk.dt, .1f); walk.dt = 0;      /* pode ser chamada mais de uma vez por quadro */
    if (dt > 0) { walk.tup = walk.up && !walk.busy ? walk.tup + dt : 0; walk.tot += dt; }
    if (walk.st == W_DOWN) {
        if (walk.ready || !pose || ((walk.tup < .2f || !(walk.was || walk.tot > 2)) && walk.tot < 9)) return;   /* espera a animação inteira */
        if (!walk.up) { walk.st = W_DONE; walk.ready = 1; diag("corrida", "piloto não ficou em pé"); return; }
        ps_get(pose, &wbase);
        float fx, fz;
        for (int i = 0; i < 3; i++) walk.p[i] = ldf(m + 0x30 + 4 * i) + walk.root[0] * ldf(m + 4 * i) + walk.root[2] * ldf(m + 0x20 + 4 * i);
        fx = walk.face[0] * ldf(m) + walk.face[1] * ldf(m + 0x20); fz = walk.face[0] * ldf(m + 8) + walk.face[1] * ldf(m + 0x28);
        const float n = sqrtf(fx * fx + fz * fz); if (!(n > .1f)) { walk.st = W_DONE; return; }
        walk.yaw[0] = fx / n; walk.yaw[1] = fz / n;
        mnt.e = mnt_find(walk.clip); mnt.clip = mnt.e >= 0 ? mnt_at[mnt.e] : 0;
        walk.ready = 1; return;          /* walk_bail põe o quadriciclo no lugar no próximo quadro */
    }
    if (walk.st == W_WALK) {
        if (walk.hold > 0) { if (dt > 0 && !walk.put) walk.hold--; return; }   /* a matriz do quadriciclo ainda é a do lugar antigo */
        walk.moved = 1;
    }
    const int e = mnt.e, ride = e >= 0 && bikeM[1][1] > .75f;   /* dá para subir: tem a animação, e o quadriciclo está em pé */
    float to[3]; memcpy(to, walk.bike, 12);
    if (ride) for (int i = 0; i < 3; i++) to[i] = bikeM[3][i] + MNT[e].x * bikeM[0][i] + MNT[e].z * bikeM[2][i];
    const float dx = to[0] - walk.p[0], dz = to[2] - walk.p[2], d = sqrtf(dx * dx + dz * dz);
    if (walk.st == W_WALK && (walk.tlog -= dt) <= 0) { walk.tlog = 2; diag("corrida", "piloto andando: faltam %.1f m, %.1f m/s, posição %.1f %.1f, %s", d, walk.v, walk.p[0], walk.p[2], ride ? "vai subir" : "sem animação de subir"); }
    if (walk.st == W_WALK && d < (ride ? .12f : 1.1f)) { walk.st = ride ? W_TURN : W_DONE; diag("corrida", "piloto chegou ao quadriciclo depois de %.1f s", walk.t); }
    if (walk.st == W_WALK && dt > 0) {
        /* vira devagar para o quadriciclo; anda quando já está quase de frente */
        float wx = dx, wz = dz, wd = d, w[3]; const int round = ride && walk.kept && walk_around(MNT[e].x < 0 ? -1 : 1, w);
        if (round) { wx = w[0] - walk.p[0]; wz = w[2] - walk.p[2]; wd = fmaxf(.05f, hypotf(wx, wz)); }
        const float a = turn_to(wx / wd, wz / wd, fminf((wd < 1 || round ? 6 : 3) * dt, .3f));
        const float want = fminf(d > 4 ? 1.7f : round ? 1.2f : 1.45f, ride && !round ? .4f + 1.5f * d : 9) * fmaxf(0, 1 - a);
        walk.v += fmaxf(-3 * dt, fminf(2 * dt, want - walk.v));
        walk.k = fminf(1, walk.k + dt / .45f);
        const float amp0 = walk.amp, need = fmaxf(walk.v, a > .3f ? .5f : 0);
        walk.amp = fminf(1.08f, .28f + .55f * need) * fminf(1, need / .25f); if (walk.amp > amp0 + 2.5f * dt) walk.amp = amp0 + 2.5f * dt;
        /* o corpo anda o que o pé que está no chão recua: assim nenhum pé escorrega. A passada corre mais ou
           menos conforme o trecho dela, para o corpo ir em velocidade constante */
        float was[4]; const float mean = .08f + 1.24f * walk.amp;
        gait(pose, walk.ph, walk.amp, walk.k); memcpy(was, gfoot, sizeof was);
        gait(pose, walk.ph + .02f, walk.amp, walk.k);
        walk.ph = fmodf(walk.ph + need * dt / fmaxf(.6f * mean, fminf(2.2f * mean, (was[glow] - gfoot[glow]) / .02f)), 1);
        gait(pose, walk.ph, walk.amp, walk.k);
        const float go = fminf(fmaxf(0, fminf(was[glow] - gfoot[glow], 2.6f * dt)) * (need > 0 ? walk.v / need : 0), d) * (pose != 0) + (pose ? 0 : fminf(walk.v * dt, d));
        walk.p[0] += walk.yaw[0] * go; walk.p[2] += walk.yaw[1] * go;
        float y;
        if (walk_ground(c, walk.p[0], walk.p[2], &y)) { if (fabsf(y - walk.p[1]) < 6) walk.p[1] += (y - walk.p[1]) * fminf(1, 10 * dt); }
        else walk.p[1] += (to[1] - walk.p[1]) * fminf(1, go / d);
    }
    if (walk.st == W_MOUNT) {
        mnt.t += dt; mnt.w = fminf(1, mnt.w + dt / .45f);
        if (mnt.t >= MNT[e].t1) { mnt.t = MNT[e].t1; walk.st = W_END; }
    }
    if (walk.st == W_MOUNT || walk.st == W_END) {   /* a pose já vem no eixo do quadriciclo */
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) stf(m + 16 * i + 4 * j, bikeM[i][j]);
        return;
    }
    if (!walk.moved) return;
    float left = 0;
    if (walk.st == W_TURN && ride) {                 /* ao lado dele: para de andar e vira como no começo da animação */
        float hx = MNT[e].fx * bikeM[0][0] + MNT[e].fz * bikeM[2][0], hz = MNT[e].fx * bikeM[0][2] + MNT[e].fz * bikeM[2][2]; const float n = sqrtf(hx * hx + hz * hz);
        left = turn_to(hx / n, hz / n, 5 * dt);
        for (int i = 0; i < 3; i += 2) walk.p[i] += (to[i] - walk.p[i]) * fminf(1, 4 * dt);
    } else if (walk.st == W_TURN) walk.st = W_DONE;  /* tombou nesse meio tempo */
    if (walk.st == W_TURN || walk.st == W_DONE) {   /* junta os pés */
        walk.amp = fmaxf(0, walk.amp - 1.8f * dt); if (walk.amp > .05f) walk.ph = fmodf(walk.ph + .5f * dt, 1);
    }
    /* matriz em pé, olhando para yaw: leva a frente da pose para a direção do mundo */
    const float fx = walk.face[0], fz = walk.face[1], gx = walk.yaw[0], gz = walk.yaw[1];
    const float cs = fx * gx + fz * gz, sn = fz * gx - fx * gz;    /* giro em volta de y */
    const float R[3][3] = { { cs, 0, -sn }, { 0, 1, 0 }, { sn, 0, cs } };
    for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) stf(m + 16 * r + 4 * i, R[r][i]);
    for (int i = 0; i < 3; i++) stf(m + 0x30 + 4 * i, walk.p[i] - (i == 1 ? 0 : walk.root[0] * R[0][i] + walk.root[2] * R[2][i]));
    if (walk.st == W_TURN && walk.amp <= 0 && left < .2f) {   /* daqui em diante a pose vem no eixo do quadriciclo */
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) mnt.M[i][j] = ldf(m + 16 * i + 4 * j);
        mnt.on = mnt.conv = 1; mnt.go = 0; mnt.th = mnt.sat = 0; mnt.t = MNT[e].t0; mnt.w = 0; walk.st = W_MOUNT; diag("corrida", "piloto subindo no quadriciclo");
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) stf(m + 16 * i + 4 * j, bikeM[i][j]);
    }
}

/* a pose com que o piloto aparece neste quadro, por cima da do jogo */
static void final_pose(CPU *c, uint32_t bk, uint32_t pose) {
    if (mnt.on) {
        Ps clip;
        if (!mnt_pose(c, mnt.t, &clip)) { if (!mnt.conv) mnt.on = 0; return; }
        const float w = mnt.w * mnt.w * (3 - 2 * mnt.w); Ps a;
        if (mnt.conv) { gait(pose, walk.ph, 0, 1); pose_to_bike(pose); }   /* em pé ao lado dele, já no eixo do quadriciclo */
        else if (!mnt.go) {   /* montou: espera o jogo ter o piloto sentado; antes disso a pose dele ainda é a de quem está a pé, e ele afundava no quadriciclo */
            Fk f; const uint32_t r = RD32(pose + 0x10); float h[3], b[3]; f.p = RD32(r); f.q = RD32(r + 4); fk_all(&f); memcpy(h, f.T[B_ROOT], 12); memcpy(b, f.T[B_HEAD], 12);
            Ps g; ps_get(pose, &g); ps_put(pose, &clip); fk_all(&f); ps_put(pose, &g);
            v_sub(h, f.T[B_ROOT], h); v_sub(b, f.T[B_HEAD], b);
            if (!(v_dot(h, h) < .0625f && v_dot(b, b) < .16f)) mnt.sat = mnt.th; else if (mnt.th - mnt.sat > .1f) { mnt.go = 1; diag("corrida", "o jogo sentou o piloto %.2f s depois de montar", mnt.th); }
        }
        ps_get(pose, &a); ps_mix(&a, &clip, w); ps_put(pose, &a);
    } else if (rt_walk_on && !walk.freed && walk.moved) gait(pose, walk.ph, walk.amp, walk.k);
}

/* ---------- a câmera ----------
   Chamado antes de 0x422460 (overrides.c), que monta a vista a partir de `m`: posição e, em
   +0x10, as linhas direita, cima e frente. Na queda ela segue o piloto de perto; com ele parado,
   passa para o lado do quadriciclo caído, que fica atrás dela, fora da imagem. Andando, dá a volta
   até ficar atrás do piloto. Montado, contorna o quadriciclo até onde está a câmera do jogo. */
static struct { int on, turn, side; float w, tgt[3], dist, up, sf, h, last[3], G[4][3], az, va, keep, P[3], F[2], out; } wc;
/* o quadriciclo, em p, aparece na imagem? (com folga) */
static int cam_sees(const float *p) {
    if (!wc.on || wc.w < 1) return 1;
    const float x = p[0] - wc.P[0], z = p[2] - wc.P[2], zc = x * wc.F[0] + z * wc.F[1], xc = fabsf(x * wc.F[1] - z * wc.F[0]);
    return zc > -.9f && xc < 1.15f * fmaxf(zc, 0) + 1.2f;
}
/* altura para o chão entre a câmera e o alvo não tapar a vista */
static float cam_clear(CPU *c, const float *t, float az, float D, float up) {
    float P = t[1] + up, y;
    for (int i = 1; i < 5; i++) { const float s = i / 4.f; if (walk_ground(c, t[0] + sinf(az) * D * s, t[2] + cosf(az) * D * s, &y)) P = fmaxf(P, i == 4 ? y + .6f : t[1] + (y + .3f - t[1]) / s); }
    return P;
}
void rt_walk_cam(CPU *c, uint32_t m) {
    const int act = walk.on && walk.seen;
    if (!act && !wc.on) return;
    const float dt = fminf(walk.cdt, .1f); walk.cdt = 0;
    float g[4][3], P[3], L[3], F[3], r0[3], u[3];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) g[i][j] = ldf(m + 16 * i + 4 * j);
    if (wc.on && !memcmp(g[0], wc.last, 12)) memcpy(g, wc.G, sizeof g); else memcpy(wc.G, g, sizeof g);   /* o jogo não refez a dele neste quadro */
    if (!wc.on) {
        for (int i = 0; i < 3; i++) { wc.tgt[i] = walk.rg[i]; L[i] = walk.rg[i] - g[0][i]; }
        wc.az = cam_az = atan2f(-L[0], -L[2]); wc.va = 0; wc.keep = 3.8f; wc.dist = fmaxf(3, fminf(5, hypotf(L[0], L[2]))); wc.up = 1.4f; wc.w = 0; wc.on = 1; wc.turn = 0; wc.out = 0;
        wc.sf = g[3][0] * L[0] + g[3][1] * L[1] + g[3][2] * L[2] < 0 ? -1 : 1;
        const float *a = g[2], *b = g[3];
        wc.h = (a[1] * b[2] - a[2] * b[1]) * g[1][0] + (a[2] * b[0] - a[0] * b[2]) * g[1][1] + (a[0] * b[1] - a[1] * b[0]) * g[1][2] < 0 ? -1 : 1;
    }
    float gx = 0, gd = 0;
    if (!act) {   /* montado: primeiro contorna, depois passa para a câmera do jogo */
        const float x = g[0][0] - ride_pos[0], z = g[0][2] - ride_pos[2]; gx = atan2f(x, z); gd = fmaxf(2.5f, fminf(9, hypotf(x, z))); wc.out += dt;
    } else wc.out = 0;
    wc.w += act ? dt / .35f : fabsf(remainderf(gx - wc.az, 2 * (float)M_PI)) < .3f || wc.out > 2.5f ? -dt / .7f : 0;
    if (wc.w <= 0 && !act) { wc.on = 0; return; }
    wc.w = fmaxf(0, fminf(1, wc.w));
    const int st = act ? walk.st : W_END, dn = st <= W_DOWN || (st == W_DONE && !walk.moved);
    float D = 3.8f, U = .9f, az = wc.az, rate = 12, turn = 1.3f, T[3], A[3], B[3];
    for (int i = 0; i < 3; i++) { A[i] = (dn ? walk.rg : walk.p)[i] + (i == 1 ? dn ? .3f + .3f * fminf(1, walk.tot / 3) : .95f : 0); B[i] = walk.bike[i] + (i == 1 ? .6f : 0); }
    if (dn && act) {
        const float sx = B[0] - A[0], sz = B[2] - A[2], sep = hypotf(sx, sz);
        memcpy(T, A, 12);
        if (walk.near) D = wc.keep;   /* o quadriciclo já está em pé atrás dela: não se mexe */
        else {
            if (walk.gu || (walk.t > 1 && walk.rv < 2)) {
                D = fmaxf(2, fminf(3.8f, sep - 1.3f)); az = atan2f(sx, sz);
                if (sep < 3.4f) az += remainderf(wc.az - az, 2 * (float)M_PI) < 0 ? -.7f : .7f;
            } else if (cam_clear(c, T, wc.az, D, U) > T[1] + U + 1.5f) {   /* um barranco no meio: vai para o lado mais livre */
                if (!wc.turn) wc.turn = cam_clear(c, T, wc.az + .7f, D, U) < cam_clear(c, T, wc.az - .7f, D, U) ? 1 : -1;
                az = wc.az + wc.turn;
            } else wc.turn = 0;
            wc.keep = D;
        }
    } else if (act && st == W_WALK) {            /* começa vendo-o de frente e dá a volta até ficar atrás e ao lado */
        memcpy(T, A, 12); D = 3.5f; U = .8f;
        const float bz = atan2f(-walk.yaw[0], -walk.yaw[1]), l = remainderf(bz + .75f - wc.az, 2 * (float)M_PI), r = remainderf(bz - .75f - wc.az, 2 * (float)M_PI);
        if (walk.moved && !wc.side) wc.side = fabsf(l) < fabsf(r) ? 1 : -1;
        if (walk.moved) az = bz + .75f * wc.side;
        const float d = hypotf(B[0] - A[0], B[2] - A[2]), q = fmaxf(0, fminf(1, (3 - d) / 1.5f)) * .45f;
        for (int i = 0; i < 3; i++) T[i] += (B[i] - T[i]) * q;
    } else {
        for (int i = 0; i < 3; i++) T[i] = (act ? walk.bike : ride_pos)[i] + (i == 1 ? .75f : 0);
        D = 3.8f; U = 1; rate = act ? 4 : 12; turn = 1.6f;
        if (act) { const float bz = atan2f(-bikeM[2][0], -bikeM[2][2]), l = remainderf(bz + .5f - wc.az, 2 * (float)M_PI), r = remainderf(bz - .5f - wc.az, 2 * (float)M_PI); az = wc.az + (fabsf(l) < fabsf(r) ? l : r); }
        else { az = gx; D = gd; U = fmaxf(.6f, fminf(4, g[0][1] - T[1])); turn = 3.5f; }
    }
    if (!(st == W_WALK)) wc.side = 0;
    for (int i = 0; i < 3; i++) wc.tgt[i] += (T[i] - wc.tgt[i]) * fminf(1, rate * dt);
    const float da = remainderf(az - wc.az, 2 * (float)M_PI);
    { const float lim = fminf(turn, 3 * fabsf(da) + .05f); wc.va += (lim - wc.va) * fminf(1, 5 * dt); const float s = fminf(wc.va * dt, fabsf(da)); wc.az += da < 0 ? -s : s; }
    wc.dist += (D - wc.dist) * fminf(1, (act ? 3 : 5) * dt); wc.up += (U - wc.up) * fminf(1, 3 * dt);
    P[0] = wc.tgt[0] + sinf(wc.az) * wc.dist; P[2] = wc.tgt[2] + cosf(wc.az) * wc.dist;
    P[1] = fminf(cam_clear(c, wc.tgt, wc.az, wc.dist, wc.up), wc.tgt[1] + 1.4f * wc.dist);
    { float y; if (walk_ground(c, P[0], P[2], &y)) P[1] = fmaxf(P[1], y + .6f); }   /* não entra no chão */
    { const float n1 = hypotf(wc.tgt[0] - P[0], wc.tgt[2] - P[2]); memcpy(wc.P, P, 12); if (n1 > .1f) { wc.F[0] = (wc.tgt[0] - P[0]) / n1; wc.F[1] = (wc.tgt[2] - P[2]) / n1; } }
    if (dn && act) { cam_az = atan2f(P[0] - walk.rg[0], P[2] - walk.rg[2]); cam_far = hypotf(P[0] - walk.rg[0], P[2] - walk.rg[2]); }
    for (int i = 0; i < 3; i++) L[i] = wc.tgt[i] - P[i];
    float n = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]); const float w = wc.w * wc.w * (3 - 2 * wc.w);
    if (!(n > .2f)) return;
    for (int i = 0; i < 3; i++) { P[i] = g[0][i] + (P[i] - g[0][i]) * w; F[i] = g[3][i] * wc.sf * (1 - w) + L[i] / n * w; }
    n = sqrtf(F[0] * F[0] + F[1] * F[1] + F[2] * F[2]); const float k = hypotf(F[0], F[2]);
    if (!(n > .05f) || !(k > .01f) || !isfinite(P[0] + P[1] + P[2])) return;
    for (int i = 0; i < 3; i++) F[i] /= n;
    r0[0] = F[2] * n / k; r0[1] = 0; r0[2] = -F[0] * n / k;                          /* cima do mundo x frente */
    u[0] = F[1] * r0[2] - F[2] * r0[1]; u[1] = F[2] * r0[0] - F[0] * r0[2]; u[2] = F[0] * r0[1] - F[1] * r0[0];
    /* a cima vai de uma câmera para a outra sem tranco; a direita sai das outras duas */
    float x[3], v[3]; for (int i = 0; i < 3; i++) { F[i] *= wc.sf; v[i] = g[2][i] * (1 - w) + u[i] * w; }
    x[0] = v[1] * F[2] - v[2] * F[1]; x[1] = v[2] * F[0] - v[0] * F[2]; x[2] = v[0] * F[1] - v[1] * F[0];
    n = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]); if (!(n > .01f)) return;
    for (int i = 0; i < 3; i++) x[i] /= n;
    u[0] = F[1] * x[2] - F[2] * x[1]; u[1] = F[2] * x[0] - F[0] * x[2]; u[2] = F[0] * x[1] - F[1] * x[0];
    for (int i = 0; i < 3; i++) {
        stf(m + 4 * i, P[i]); stf(m + 0x10 + 4 * i, x[i] * wc.h); stf(m + 0x20 + 4 * i, u[i]); stf(m + 0x30 + 4 * i, F[i]);
        wc.last[i] = P[i];
    }
}
