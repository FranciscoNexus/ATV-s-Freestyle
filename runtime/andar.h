/* Depois de uma queda, com "Restauração automática" em Não: o piloto se levanta e
   caminha até o quadriciclo. (parte de semlimites.c)

   O jogo já faz o piloto se levantar: 0x540270 simula o boneco e, quando ele para,
   toca uma das animações GETUP e o deixa em pé. Isso quase nunca aparecia, porque a volta à pista
   vem antes. Aqui a volta espera (walk_bail). Não existe animação de andar nem de
   montar: os passos são feitos em cima da pose em pé (walk_pose), girando coxa, canela,
   pé e braços em volta do eixo do quadril, e o boneco é levado até o quadriciclo
   (F_540270). Chegando lá, o jogo recoloca os dois no lugar em que o quadriciclo ficou. */
enum { B_ROOT = 2, B_BACK = 3, B_CHEST = 4, B_HEAD = 6, B_ARM_L = 12, B_FARM_L = 15, B_ARM_R = 25, B_FARM_R = 28,
       B_THIGH_L = 53, B_CALF_L, B_FOOT_L, B_TOE_L, B_THIGH_R = 61, B_CALF_R, B_FOOT_R, B_TOE_R, B_MAX = 71 };
enum { W_NONE, W_DOWN, W_WALK, W_DONE };
static struct {
    int on, st, lost, bike_ok, up, moved;   /* up = a pose deste quadro está em pé; moved = já saiu andando */
    float t, tup, tstuck, dt;            /* desde a queda; seguido em pé */
    float bike[3], bdir[3];              /* o quadriciclo agora */
    float p[3], yaw0[2], yaw[2];         /* quadril no mundo; direção (x, z) para onde ele olha */
    float face[2], root[3];              /* na pose: para onde olha, e onde fica o quadril */
    float ph, k, v;                      /* passo, força do passo (0 a 1), velocidade */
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
static float feet_y(const Fk *f) { return fminf(fminf(f->T[B_FOOT_L][1] - .09f, f->T[B_TOE_L][1]), fminf(f->T[B_FOOT_R][1] - .09f, f->T[B_TOE_R][1])); }
/* o passo conforme a velocidade: 0 = andando, 1 = correndo */
static float walk_run(float v) { return fminf(fmaxf((v - 1.4f) / 2, 0), 1); }
static float walk_amp(float run) { return .38f + .20f * run; }      /* até onde a coxa vai, em radianos */
static float walk_duty(float run) { return .60f - .12f * run; }     /* parte do ciclo com o pé no chão */
int rt_walk_on;   /* 1 = o piloto está caído, levantando ou andando */
void rt_walk_pose(uint32_t pose) {
    Fk f;
    static const uint32_t NEED[3] = { 0x7e1900c8, 0x00000787, 0x80000000 };   /* os ossos de fk_all, um bit por osso */
    if (RD32(pose + 0x18) < 3) return;
    for (int i = 0; i < 3; i++) if ((RD32(pose + 0x1c + 4 * i) & NEED[i]) != NEED[i]) return;
    const uint32_t r = RD32(pose + 0x10);
    f.p = RD32(r); f.q = RD32(r + 4);
    fk_all(&f);
    const float low = feet_y(&f), hx = f.T[B_THIGH_L][0] - f.T[B_THIGH_R][0], hz = f.T[B_THIGH_L][2] - f.T[B_THIGH_R][2], n2 = sqrtf(hx * hx + hz * hz);
    if (f.T[B_HEAD][1] - low < 1.45f || n2 < .1f) return;
    walk.up = 1;
    float ax[3] = { hx / n2, 0, hz / n2 };          /* eixo do quadril, da direita para a esquerda */
    walk.face[0] = ax[2]; walk.face[1] = -ax[0];    /* (0,1,0) x eixo = para a frente */
    for (int i = 0; i < 3; i++) walk.root[i] = f.T[B_ROOT][i];
    if (walk.k <= 0) return;
    /* ângulo total de cada osso em volta do eixo; positivo leva a ponta para a frente */
    const float k = walk.k, run = walk_run(walk.v), A = walk_amp(run) * k, D = walk_duty(run), lean = -(.05f + .10f * run) * k;
    float a[B_MAX] = { 0 };
    for (int s = 0; s < 2; s++) {
        const float u = fmodf(walk.ph + s * .5f, 1), w = u < D ? 0 : (u - D) / (1 - D), b = sinf((float)M_PI * w);
        const int th = s ? B_THIGH_R : B_THIGH_L, ar = s ? B_ARM_R : B_ARM_L, fa = s ? B_FARM_R : B_FARM_L;
        /* pé no chão (u < D): vai para trás na velocidade do piloto; depois a perna dobra e volta para a frente */
        const float x = u < D ? 1 - 2 * u / D : -cosf((float)M_PI * w), hip = asinf(sinf(A) * x) + (.04f + .10f * b) * k, knee = (.10f + (.80f + .55f * run) * b * b) * k;
        a[th] = hip; a[th + 1] = hip - knee;
        a[th + 2] = a[th + 3] = (hip - knee) * .45f * b;
        const float ph = 2 * (float)M_PI * (u - D / 2) + (float)M_PI;   /* seno > 0 com a perna na frente */
        a[ar] = -(.32f + .25f * run) * k * sinf(ph); a[fa] = a[ar] + (.18f + .9f * run) * k;
    }
    a[B_BACK] = a[B_CHEST] = lean; a[5] = a[B_HEAD] = 0; a[11] = a[24] = lean;
    static const uint8_t J[] = { 3, 5, 12, 15, 25, 28, 53, 54, 55, 61, 62, 63 };   /* onde o ângulo muda em relação ao pai */
    for (unsigned i = 0; i < sizeof J; i++) {
        const int b = J[i], p = walk_par(b); const float d = a[b] - a[p]; float l[3];
        const Qt W = f.W[p], inv = { -W.x, -W.y, -W.z, W.w };
        q_rot(inv, ax, l);
        const Qt q = q_mul(q_axis(l, d), q_ld(f.q + 16 * b));
        stf(f.q + 16 * b, q.x); stf(f.q + 16 * b + 4, q.y); stf(f.q + 16 * b + 8, q.z); stf(f.q + 16 * b + 12, q.w);
    }
    fk_all(&f);
    /* o pé mais baixo continua no chão: sobe ou desce o quadril (osso ROOT, filho de MAIN_CONTROL) */
    float dy[3] = { 0, low - feet_y(&f), 0 }, l[3]; const Qt W = f.W[1], inv = { -W.x, -W.y, -W.z, W.w };
    q_rot(inv, dy, l);
    for (int i = 0; i < 3; i++) stf(f.p + 16 * B_ROOT + 4 * i, ldf(f.p + 16 * B_ROOT + 4 * i) + l[i]);
}

/* ---------- o caminho ---------- */
extern uint32_t rt_race_obj; int rt_ground(CPU *c, uint32_t game, float x, float z, float *y);   /* overrides.c */
static int walk_ground(CPU *c, float x, float z, float *y) {
    if (!rt_race_obj) return 0;
    CPU keep = *c;
    const int ok = rt_ground(c, RD32(rt_race_obj + 4), x, z, y) && isfinite(*y);
    *c = keep;
    return ok;
}
/* a cada quadro do piloto, antes de o jogo decidir (F_4e51e0) */
static void walk_bail(uint32_t in, uint32_t out, uint32_t o, float dt) {
    const uint32_t why = RD32(out);
    if (walk.on && RD32(out + 0x14) >= 4) { rt_walk_on = 1; walk.dt += dt; return; }   /* tela da volta: ele fica onde chegou */
    if (!sl_walk || RD32(out + 0x14) != 1 || why < 1 || why > 9) { rt_walk_on = 0; return; }
    if (!walk.on) { memset(&walk, 0, sizeof walk); walk.on = 1; walk.st = W_DOWN; diag("corrida", "queda (motivo %d): o piloto volta andando", why); }
    rt_walk_on = 1; walk.t += dt; walk.dt += dt;
    for (int i = 0; i < 3; i++) walk.bike[i] = ldf(in + 4 * i);
    const float x = ldf(in + 0x30), z = ldf(in + 0x38), n = sqrtf(x * x + z * z);
    if (n > .3f) { walk.bdir[0] = x / n; walk.bdir[2] = z / n; } else if (!walk.bike_ok) memcpy(walk.bdir, ride_dir, 12);
    walk.bdir[1] = 0; walk.bike_ok = 1;
    if (RD8(in + 0x9c)) walk.lost = 1;                                   /* o quadriciclo caiu do mapa */
    const int skip = RD8(in + 0xa1) != 0;                                /* "Voltar à pista": não espera */
    if (walk.st != W_DONE && (skip || walk.lost || walk.t > (walk.st == W_DOWN ? 12 : 40))) {
        diag("corrida", "piloto a pé: %s depois de %.1f s", walk.lost ? "quadriciclo perdido" : skip ? "pulado" : "não chegou", walk.t); walk.st = W_DONE;
    }
    WR8(in + 0xcb, 0);
    stf(o, 0);                                                           /* o tempo da queda não passa... */
    if (walk.st == W_DONE) { stf(o, 1000); WR8(in + 0x50, 0); }          /* ...até ele chegar */
}
/* 0x540270 (thiscall(boneco); quadriciclo, saída, dt, 4 poses): o boneco do piloto.
   Saída: +0x18 a +0x50 a matriz dele no mundo (uma linha por eixo, e a posição).
   boneco+0x4dc8 > 0 = já está se levantando, com a matriz parada. */
void F_540270_gen(CPU *c);
void F_540270(CPU *c) {
    const uint32_t o = c->ecx, m = RD32(c->esp + 8) + 0x18;
    F_540270_gen(c);
    if (!rt_walk_on || walk.st == W_NONE || !RD32(o + 0x4cc0) || !RD8(o) || !RD16(o + 0x4dc8)) return;
    const float dt = walk.dt; walk.dt = 0;      /* pode ser chamada mais de uma vez por quadro */
    if (dt > 0) { walk.tup = walk.up ? walk.tup + dt : 0; walk.up = 0; }
    if (walk.st == W_DOWN) {
        if (walk.tup < .6f) return;
        float fx, fz;
        for (int i = 0; i < 3; i++) walk.p[i] = ldf(m + 0x30 + 4 * i) + walk.root[0] * ldf(m + 4 * i) + walk.root[2] * ldf(m + 0x20 + 4 * i);
        fx = walk.face[0] * ldf(m) + walk.face[1] * ldf(m + 0x20); fz = walk.face[0] * ldf(m + 8) + walk.face[1] * ldf(m + 0x28);
        const float n = sqrtf(fx * fx + fz * fz); if (!(n > .1f)) { walk.st = W_DONE; return; }
        walk.yaw[0] = fx / n; walk.yaw[1] = fz / n; walk.st = W_WALK; walk.moved = 1;
        diag("corrida", "piloto em pé depois de %.1f s, a %.1f m do quadriciclo", walk.t, hypotf(walk.bike[0] - walk.p[0], walk.bike[2] - walk.p[2]));
    }
    const float dx = walk.bike[0] - walk.p[0], dz = walk.bike[2] - walk.p[2], d = sqrtf(dx * dx + dz * dz);
    if (walk.st == W_WALK && d < 1.1f) { walk.st = W_DONE; diag("corrida", "piloto chegou ao quadriciclo depois de %.1f s", walk.t); }
    if (walk.st == W_WALK && dt > 0) {
        /* vira devagar para o quadriciclo; anda quando já está quase de frente */
        const float ux = dx / d, uz = dz / d, cr = walk.yaw[1] * ux - walk.yaw[0] * uz, dt4 = fminf(4 * dt, .5f);
        float a = atan2f(cr, walk.yaw[0] * ux + walk.yaw[1] * uz), s = fmaxf(-dt4, fminf(dt4, a)), cs = cosf(s), sn = sinf(s), y0 = walk.yaw[0], y1 = walk.yaw[1];
        walk.yaw[0] = y0 * cs + y1 * sn; walk.yaw[1] = y1 * cs - y0 * sn;
        const float want = (d > 12 ? 3.4f : d > 5 ? 2.4f : 1.5f) * fmaxf(0, 1 - fabsf(a));
        walk.v += fmaxf(-4 * dt, fminf(3 * dt, want - walk.v));
        walk.k = fminf(1, walk.k + 3 * dt);
        const float run = walk_run(walk.v);
        walk.ph = fmodf(walk.ph + fmaxf(walk.v, .5f) * dt * walk_duty(run) / (2 * .82f * sinf(walk_amp(run))), 1);
        const float go = fminf(walk.v * dt, d);
        walk.p[0] += walk.yaw[0] * go; walk.p[2] += walk.yaw[1] * go;
        float y;
        if (walk_ground(c, walk.p[0], walk.p[2], &y)) { if (fabsf(y - walk.p[1]) < 6) walk.p[1] += (y - walk.p[1]) * fminf(1, 10 * dt); }
        else walk.p[1] += (walk.bike[1] - .5f - walk.p[1]) * fminf(1, go / d);
    }
    if (!walk.moved) return;
    if (walk.st == W_DONE) walk.k = fmaxf(0, walk.k - 4 * dt);
    /* matriz em pé, olhando para yaw: leva a frente da pose para a direção do mundo */
    const float fx = walk.face[0], fz = walk.face[1], gx = walk.yaw[0], gz = walk.yaw[1];
    const float cs = fx * gx + fz * gz, sn = fz * gx - fx * gz;    /* giro em volta de y */
    const float R[3][3] = { { cs, 0, -sn }, { 0, 1, 0 }, { sn, 0, cs } };
    for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) stf(m + 16 * r + 4 * i, R[r][i]);
    for (int i = 0; i < 3; i++) stf(m + 0x30 + 4 * i, walk.p[i] - (i == 1 ? 0 : walk.root[0] * R[0][i] + walk.root[2] * R[2][i]));
}
