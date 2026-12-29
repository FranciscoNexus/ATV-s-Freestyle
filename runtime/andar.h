/* Depois de uma queda, com "Restauração automática" em Não: o piloto se levanta,
   caminha até o quadriciclo e sobe nele. (parte de semlimites.c)

   O jogo já faz o piloto se levantar: 0x540270 simula o boneco e, quando ele para,
   toca uma das animações GETUP (levanta e se limpa) e o deixa em pé. Isso quase nunca aparecia, porque
   a volta à pista vem antes. Aqui a volta espera (walk_bail). Enquanto isso o quadriciclo segue
   capotando, e a câmera mostra os dois (rt_walk_cam). Quando a animação termina, no mesmo quadro em
   que ele começa a andar, o quadriciclo é posto em pé atrás da câmera (walk_place).
   Só o acelerador corta tudo isso (apertado de novo depois da queda, ou 2 s sem soltar desde ela):
   tela da volta, e na pista.
   Quando a animação de levantar acaba, o jogo larga o boneco e para de chamar 0x540270: daí em
   diante quem anda com ele é F_5397f0, que o jogo chama em todo quadro.
   Não existe animação de andar: os passos são feitos em cima da pose em pé
   (rt_walk_pose), girando coxa, canela, pé e braços em volta do eixo do quadril, e o
   boneco é levado até o lado do quadriciclo (F_540270). Para subir vale a animação do próprio
   jogo: cada personagem tem comemorações em que desce e sobe do quadriciclo, e o fim de
   uma delas é tocado aqui (F_7228d0). Sem ela, o jogo recoloca os dois, com a tela da volta. */
enum { B_ROOT = 2, B_BACK = 3, B_CHEST = 4, B_HEAD = 6, B_ARM_L = 12, B_FARM_L = 15, B_ARM_R = 25, B_FARM_R = 28,
       B_THIGH_L = 53, B_CALF_L, B_FOOT_L, B_TOE_L, B_THIGH_R = 61, B_CALF_R, B_FOOT_R, B_TOE_R, B_MAX = 71 };
enum { W_NONE, W_DOWN, W_WALK, W_TURN, W_MOUNT, W_END, W_DONE };   /* W_END = montado; W_DONE = o jogo recoloca */
static struct {
    int on, st, lost, bike_ok, up, moved;   /* up = a pose deste quadro está em pé; moved = já saiu andando */
    float t, tup, tot, dt;               /* desde a queda; parado em pé, já limpo; desde que começou a se levantar */
    float bike[3], bdir[3];              /* o quadriciclo agora */
    float p[3], yaw0[2], yaw[2];         /* quadril no mundo; direção (x, z) para onde ele olha */
    float face[2], root[3];              /* na pose: para onde olha, e onde fica o quadril */
    float ph, k, v;                      /* passo, força do passo (0 a 1), velocidade */
    int gu, busy, ready, near, hold;           /* começou a se levantar; a animação disso ainda não acabou; acabou; quadriciclo já em pé */
    int gas, cut;                        /* acelerador já solto depois da queda; apertado: volta à pista */
    float rg[3], cdt; int seen;          /* o corpo na queda; tempo para a câmera */
    uint32_t clip;                       /* uma animação do piloto, para achar a de subir do mesmo personagem */
    int put; float pp[3], pd[3];         /* pedido: pôr o quadriciclo em pp, virado para pd */
    float tgas, tlog; int gone, still, freed;   /* acelerador apertado sem soltar desde a queda; para o relato; o jogo já largou o boneco; quadros sem pose; já recolocado no quadriciclo pela tela da volta */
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
static float feet_y(const Fk *f) { return fminf(fminf(f->T[B_FOOT_L][1] - .09f, f->T[B_TOE_L][1]), fminf(f->T[B_FOOT_R][1] - .09f, f->T[B_TOE_R][1])); }
/* o passo conforme a velocidade: 0 = andando, 1 = correndo */
static float walk_run(float v) { return fminf(fmaxf((v - 1.4f) / 2, 0), 1); }
static float walk_amp(float run) { return .38f + .20f * run; }      /* até onde a coxa vai, em radianos */
static float walk_duty(float run) { return .60f - .12f * run; }     /* parte do ciclo com o pé no chão */
int rt_walk_on;   /* 1 = o piloto está caído, levantando ou andando */
static int pose_up, pose_mute;   /* a última pose vista estava em pé; não mexer na próxima */
static struct { int on; float p[B_MAX][4], q[B_MAX][4]; } stand;   /* a última pose em pé, antes dos passos */
void rt_walk_pose(uint32_t pose) {
    Fk f;
    if (pose_mute || walk.freed || !full_pose(pose)) return;
    const uint32_t r = RD32(pose + 0x10);
    f.p = RD32(r); f.q = RD32(r + 4);
    fk_all(&f);
    const float low = feet_y(&f), hx = f.T[B_THIGH_L][0] - f.T[B_THIGH_R][0], hz = f.T[B_THIGH_L][2] - f.T[B_THIGH_R][2], n2 = sqrtf(hx * hx + hz * hz);
    if (f.T[B_HEAD][1] - low < 1.45f || n2 < .1f) return;
    walk.up = pose_up = 1;
    float ax[3] = { hx / n2, 0, hz / n2 };          /* eixo do quadril, da direita para a esquerda */
    walk.face[0] = ax[2]; walk.face[1] = -ax[0];    /* (0,1,0) x eixo = para a frente */
    for (int i = 0; i < 3; i++) walk.root[i] = f.T[B_ROOT][i];
    if (!walk.busy && walk.k <= 0) {
        for (int b = 0; b < B_MAX; b++) for (int i = 0; i < 4; i++) { stand.p[b][i] = ldf(f.p + 16 * b + 4 * i); stand.q[b][i] = ldf(f.q + 16 * b + 4 * i); }
        stand.on = 1;
    }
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
static struct { int on, e, conv; uint32_t clip; float t, w, M[4][3]; } mnt;   /* w = quanto vale a animação de subir; M = o piloto a pé no mundo */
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
    Qt q; const float tr = A[0][0] + A[1][1] + A[2][2];
    if (tr > 0) { const float s = 2 * sqrtf(tr + 1); q = (Qt){ (A[2][1] - A[1][2]) / s, (A[0][2] - A[2][0]) / s, (A[1][0] - A[0][1]) / s, s / 4 }; }
    else {
        const int i = A[1][1] > A[0][0] ? (A[2][2] > A[1][1] ? 2 : 1) : A[2][2] > A[0][0] ? 2 : 0, j = (i + 1) % 3, k = (i + 2) % 3;
        const float s = 2 * sqrtf(fmaxf(1e-6f, 1 + A[i][i] - A[j][j] - A[k][k])); float v[3];
        v[i] = s / 4; v[j] = (A[j][i] + A[i][j]) / s; v[k] = (A[k][i] + A[i][k]) / s;
        q = (Qt){ v[0], v[1], v[2], (A[k][j] - A[j][k]) / s };
    }
    q_rot(q, f.T[B_ROOT], t);
    for (int i = 0; i < 3; i++) t[i] += d[i] - f.T[1][i];
    const Qt inv = { -f.W[1].x, -f.W[1].y, -f.W[1].z, f.W[1].w }, n = q_mul(inv, q_mul(q, f.W[B_ROOT]));
    q_rot(inv, t, l);
    for (int i = 0; i < 3; i++) stf(f.p + 16 * B_ROOT + 4 * i, l[i]);
    stf(f.q + 16 * B_ROOT, n.x); stf(f.q + 16 * B_ROOT + 4, n.y); stf(f.q + 16 * B_ROOT + 8, n.z); stf(f.q + 16 * B_ROOT + 12, n.w);
}
/* 0x7228d0 (cdecl; animação, segundo, ?, quantos ossos, lista de ossos, pose): a pose de
   uma animação, por 0x72cd90 ou, sem a lista de ossos, por 0x72cee0. Subindo, a pose em pé dá lugar à da animação de subir. */
void F_7228d0_gen(CPU *c);
void F_7228d0(CPU *c) {
    const uint32_t E = c->esp, clip = RD32(E + 4), n = RD32(E + 16), pose = RD32(E + 24);
    if (!(rt_walk_on || mnt.on)) { F_7228d0_gen(c); return; }
    if (rt_walk_on && RD32(clip + 0x18) == 70 && !pose_mute) {
        walk.clip = clip;
        const float at = ldf(E + 8), len = ldf(clip + 4);      /* as de levantar são as únicas compridas nessa hora: 4,5 a 5,2 s */
        if (len > 4 && len < 6 && at > 0 && at < len - .12f) walk.busy = 1;
    }
    pose_up = 0; int n1 = 0;
    F_7228d0_gen(c);
    if (rt_walk_on && walk.moved && stand.on && !pose_mute && !pose_up && full_pose(pose)) {   /* a pé, mas o jogo já passou para outra animação: vale a pose em pé guardada */
        const uint32_t r = RD32(pose + 0x10), p = RD32(r), q = RD32(r + 4);
        for (int b = 1; b < B_MAX; b++) for (int i = 0; i < 4; i++) { stf(p + 16 * b + 4 * i, stand.p[b][i]); stf(q + 16 * b + 4 * i, stand.q[b][i]); }
        rt_walk_pose(pose); n1 = 1;
    }
    if (!n && !n1 && rt_walk_on) rt_walk_pose(pose);   /* sem lista de ossos (todos, como em pé), o jogo usa 0x72cee0 e não passa por 0x72cd90 */
    if (!mnt.on || pose_mute || mnt.w <= 0 || !full_pose(pose) || (mnt.conv && !pose_up) || llabs((int64_t)clip - mnt.clip) > 16 << 20) return;
    if (mnt.conv) pose_to_bike(pose);
    float P[B_MAX][3]; Qt Q[B_MAX];
    const uint32_t r = RD32(pose + 0x10), p = RD32(r), q = RD32(r + 4), a1 = RD32(E + 8), eax = c->eax, esp = c->esp;
    for (int b = 0; b < B_MAX; b++) { for (int i = 0; i < 3; i++) P[b][i] = ldf(p + 16 * b + 4 * i); Q[b] = q_ld(q + 16 * b); }
    WR32(E + 4, mnt.clip); stf(E + 8, mnt.t);
    c->esp = E; pose_mute = 1; F_7228d0_gen(c); pose_mute = 0;
    WR32(E + 4, clip); WR32(E + 8, a1); c->eax = eax; c->esp = esp;
    const float w = mnt.w * mnt.w * (3 - 2 * mnt.w);
    for (int b = 1; w < 1 && b < B_MAX; b++) {
        const Qt B = q_ld(q + 16 * b), A = Q[b]; const float s = A.x * B.x + A.y * B.y + A.z * B.z + A.w * B.w < 0 ? -w : w;
        Qt m = { A.x * (1 - w) + B.x * s, A.y * (1 - w) + B.y * s, A.z * (1 - w) + B.z * s, A.w * (1 - w) + B.w * s };
        const float l = sqrtf(m.x * m.x + m.y * m.y + m.z * m.z + m.w * m.w); if (!(l > 1e-4f)) continue;
        stf(q + 16 * b, m.x / l); stf(q + 16 * b + 4, m.y / l); stf(q + 16 * b + 8, m.z / l); stf(q + 16 * b + 12, m.w / l);
        for (int i = 0; i < 3; i++) stf(p + 16 * b + 4 * i, P[b][i] + (ldf(p + 16 * b + 4 * i) - P[b][i]) * w);
    }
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
static float cam_far;   /* a que distância do piloto a câmera está, na horizontal */
/* a cada quadro do piloto, antes de o jogo decidir (F_4e51e0). 1 = ele já está montado: acabou a queda */
static int walk_bail(CPU *c, uint32_t in, uint32_t out, uint32_t o, float dt) {
    const uint32_t why = RD32(out);
    walk.cdt += dt;
    if (mnt.on && !mnt.conv) { mnt.w -= dt / .35f; if (mnt.w <= 0 || (RD32(out + 0x14) && !walk.on)) mnt.on = 0; }   /* já dirigindo: a pose de subir some aos poucos */
    if (walk.on && RD32(out + 0x14) >= 4) { rt_walk_on = 1; walk.dt += dt; return 0; }   /* tela da volta: ele fica onde chegou */
    if (!sl_walk || RD32(out + 0x14) != 1 || why < 1 || why > 9) { rt_walk_on = 0; return 0; }
    if (!walk.on) { memset(&walk, 0, sizeof walk); mnt.on = 0; walk.on = 1; walk.st = W_DOWN; diag("corrida", "queda (motivo %d): o piloto volta andando", why); }
    rt_walk_on = 1; walk.t += dt; walk.dt += dt;
    for (int i = 0; i < 3; i++) walk.bike[i] = ldf(in + 4 * i);
    const float x = ldf(in + 0x30), z = ldf(in + 0x38), n = sqrtf(x * x + z * z);
    if (n > .3f) { walk.bdir[0] = x / n; walk.bdir[2] = z / n; } else if (!walk.bike_ok) memcpy(walk.bdir, ride_dir, 12);
    walk.bdir[1] = 0; walk.bike_ok = 1;
    if (RD8(in + 0x9c) && walk.st > W_DOWN) walk.lost = 1;               /* o quadriciclo caiu do mapa */
    if (walk.st == W_DOWN && walk.ready && walk.seen) {                  /* levantou e se limpou: o quadriciclo aparece em pé e ele sai andando, juntos */
        if (walk_place(c, fmaxf(4.6f, cam_far + 2.2f))) {
            walk.st = W_WALK; walk.near = 1; walk.hold = 2;
            diag("corrida", "piloto em pé depois de %.1f s; quadriciclo em pé a %.1f m dele; animação de subir: %d", walk.t, hypotf(walk.pp[0] - walk.rg[0], walk.pp[2] - walk.rg[2]), mnt.e + 1);
        } else { walk.st = W_DONE; walk.cut = 1; diag("corrida", "sem lugar plano para o quadriciclo: volta à pista"); }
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
static void walk_step(CPU *c, uint32_t o, uint32_t bk, uint32_t m);
void F_540270(CPU *c) {
    const uint32_t o = c->ecx, bk = RD32(c->esp + 4), m = RD32(c->esp + 8) + 0x18;
    F_540270_gen(c);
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
        walk.gu = 1; diag("corrida", "piloto começou a se levantar, %.1f s depois da queda", walk.t);
    }
    walk_step(c, o, bk, m);
}
/* 0x5397f0 (thiscall(animação do piloto); quadriciclo, saída, dt; ret 0xc): o fim do quadro do
   piloto, chamado sempre, esteja ele no quadriciclo, caindo ou em pé. +4 = o boneco. Na saída,
   +0x58 = 1 manda usar a matriz de +0x18; 0, a do quadriciclo. Nenhum dos dois muda
   sozinho depois que o jogo larga o boneco: por isso o piloto congelava no meio do passo. */
void F_5397f0_gen(CPU *c);
void F_5397f0(CPU *c) {
    const uint32_t o = RD32(c->ecx + 4), bk = RD32(c->esp + 4), out = RD32(c->esp + 8);
    if ((rt_walk_on || doll_own) && RD32(o + 0x4cc0) && me_bike(bk)) {
        /* tela da volta: o jogo já pôs o quadriciclo no lugar (+0x27c = 0), e o piloto vai junto */
        if (rt_walk_on && walk.gu && walk.st == W_DONE && !RD32(bk + 0x27c)) { walk.freed = 1; walk.moved = 0; walk.k = 0; }
        const int foot = rt_walk_on && !walk.freed;
        if (foot && walk.gu) {
            if (!doll_ran) {
                if (!walk.gone) { walk.gone = 1; diag("corrida", "o jogo largou o boneco %.1f s depois da queda; o app continua com ele (passo %d)", walk.t, walk.st); }
                walk_step(c, o, bk, out + 0x18);
                doll_own = o;
            }
            if (walk.moved || walk.gone) WR32(out + 0x58, 1);
        } else if (!foot && doll_own) {   /* montou, ou voltou à pista: solta o boneco, como o jogo faz no fim de 0x540270 */
            if (!doll_ran && doll_own == o) {
                const uint32_t ecx = c->ecx, esp = c->esp;
                c->ecx = o; rt_guest_call(c, 0x53eb80, 0, NULL); c->ecx = ecx; c->esp = esp;
                WR32(out + 0x138, 0); WR32(out + 0x58, 0);
                for (int i = 0; i < 0x40; i += 4) WR32(out + 0x18 + i, RD32(bk + 0x1e0 + i));
                diag("corrida", "piloto de volta ao quadriciclo");
            }
            doll_own = 0;
        }
        doll_ran = 0;
    }
    F_5397f0_gen(c);
}
/* um quadro do piloto depois da queda; m = a matriz dele no mundo */
static void walk_step(CPU *c, uint32_t o, uint32_t bk, uint32_t m) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) bikeM[i][j] = ldf(bk + 0x1e0 + 16 * i + 4 * j);
    const float dt = walk.dt; walk.dt = 0;      /* pode ser chamada mais de uma vez por quadro */
    if (dt > 0) {
        walk.still = walk.up || walk.busy ? 0 : walk.still + 1;
        walk.tup = walk.up && !walk.busy ? walk.tup + dt : 0; walk.tot += dt; walk.up = walk.busy = 0;
        if (walk.still == 60) diag("corrida", "piloto a pé há 60 quadros sem pose em pé (passo %d)", walk.st);
    }
    if (walk.st == W_DOWN) {
        if (walk.ready || (walk.tup < .15f && walk.tot < 9)) return;
        float fx, fz;
        for (int i = 0; i < 3; i++) walk.p[i] = ldf(m + 0x30 + 4 * i) + walk.root[0] * ldf(m + 4 * i) + walk.root[2] * ldf(m + 0x20 + 4 * i);
        fx = walk.face[0] * ldf(m) + walk.face[1] * ldf(m + 0x20); fz = walk.face[0] * ldf(m + 8) + walk.face[1] * ldf(m + 0x28);
        const float n = sqrtf(fx * fx + fz * fz); if (!(n > .1f)) { walk.st = W_DONE; diag("corrida", "piloto sem pose em pé"); return; }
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
        const float a = turn_to(dx / d, dz / d, fminf((d < 1 ? 7 : 4) * dt, .5f));
        const float want = fminf(d > 12 ? 3.4f : d > 5 ? 2.4f : 1.5f, ride ? .35f + 1.6f * d : 9) * fmaxf(0, 1 - a);
        walk.v += fmaxf(-4 * dt, fminf(3 * dt, want - walk.v));
        walk.k = fminf(1, walk.k + 3 * dt);
        const float run = walk_run(walk.v);
        walk.ph = fmodf(walk.ph + fmaxf(walk.v, .5f) * dt * walk_duty(run) / (2 * .82f * sinf(walk_amp(run))), 1);
        const float go = fminf(walk.v * dt, d);
        walk.p[0] += walk.yaw[0] * go; walk.p[2] += walk.yaw[1] * go;
        float y;
        if (walk_ground(c, walk.p[0], walk.p[2], &y)) { if (fabsf(y - walk.p[1]) < 6) walk.p[1] += (y - walk.p[1]) * fminf(1, 10 * dt); }
        else walk.p[1] += (to[1] - walk.p[1]) * fminf(1, go / d);
    }
    if (walk.st == W_MOUNT) {
        mnt.t += dt; mnt.w = fminf(1, mnt.w + dt / .35f);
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
        for (int i = 0; i < 3; i += 2) walk.p[i] += (to[i] - walk.p[i]) * fminf(1, 5 * dt);
    } else if (walk.st == W_TURN) walk.st = W_DONE;  /* tombou nesse meio tempo */
    if (walk.st == W_TURN || walk.st == W_DONE) walk.k = fmaxf(0, walk.k - 4 * dt);
    /* matriz em pé, olhando para yaw: leva a frente da pose para a direção do mundo */
    const float fx = walk.face[0], fz = walk.face[1], gx = walk.yaw[0], gz = walk.yaw[1];
    const float cs = fx * gx + fz * gz, sn = fz * gx - fx * gz;    /* giro em volta de y */
    const float R[3][3] = { { cs, 0, -sn }, { 0, 1, 0 }, { sn, 0, cs } };
    for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) stf(m + 16 * r + 4 * i, R[r][i]);
    for (int i = 0; i < 3; i++) stf(m + 0x30 + 4 * i, walk.p[i] - (i == 1 ? 0 : walk.root[0] * R[0][i] + walk.root[2] * R[2][i]));
    if (walk.st == W_TURN && walk.k <= 0 && left < .2f) {   /* a partir do próximo quadro a pose vem no eixo do quadriciclo */
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) mnt.M[i][j] = ldf(m + 16 * i + 4 * j);
        mnt.on = mnt.conv = 1; mnt.t = MNT[e].t0; mnt.w = .01f; walk.st = W_MOUNT; diag("corrida", "piloto subindo no quadriciclo");
    }
}

/* ---------- a câmera ----------
   Chamado antes de 0x422460 (overrides.c), que monta a vista a partir de `m`: posição e, em
   +0x10, as linhas direita, cima e frente. Na queda ela mostra o piloto e o quadriciclo
   capotando, do lado em que a câmera do jogo estava; se os dois se afastam muito, dá a volta
   até ficar na frente do piloto, com o quadriciclo ao fundo. Andando, vai para o lado. */
static struct { int on, turn; float w, tgt[3], dist, up, sf, h, last[3], G[4][3], az; } wc;
/* distância para caber na imagem, vendo do lado `az`, quem está em a e em b, com a câmera apontada para t */
static float cam_fit(const float *t, const float *a, const float *b, float az, float room) {
    float D = 0;
    for (int i = 0; i < 2; i++) {
        const float *p = i ? b : a, x = p[0] - t[0], z = p[2] - t[2];
        D = fmaxf(D, x * sinf(az) + z * cosf(az) + fabsf(x * cosf(az) - z * sinf(az)) / .6f + room);
    }
    return D;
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
        wc.az = cam_az = atan2f(-L[0], -L[2]); wc.dist = fmaxf(3.4f, fminf(8, hypotf(L[0], L[2]))); wc.up = 1.4f; wc.w = 0; wc.on = 1; wc.turn = 0;
        wc.sf = g[3][0] * L[0] + g[3][1] * L[1] + g[3][2] * L[2] < 0 ? -1 : 1;
        const float *a = g[2], *b = g[3];
        wc.h = (a[1] * b[2] - a[2] * b[1]) * g[1][0] + (a[2] * b[0] - a[0] * b[2]) * g[1][1] + (a[0] * b[1] - a[1] * b[0]) * g[1][2] < 0 ? -1 : 1;
    }
    wc.w += act ? dt / .35f : -dt / .8f;
    if (wc.w <= 0 && !act) { wc.on = 0; return; }
    wc.w = fmaxf(0, fminf(1, wc.w));
    const int st = act ? walk.st : W_END, two = st == W_WALK || st == W_TURN, dn = st <= W_DOWN || (st == W_DONE && !walk.near);
    float D = 3.4f, U = 1.4f, az = cam_az, rate = 12, turn = 2, T[3], A[3], B[3];
    for (int i = 0; i < 3; i++) { A[i] = (dn ? walk.rg : walk.p)[i] + (i == 1 ? dn ? .6f * walk.gu : .9f : 0); B[i] = (walk.put ? walk.pp : walk.bike)[i] + (i == 1 ? .5f : 0); }
    if (!dn && walk.near) {                      /* de lado, do lado da frente do quadriciclo */
        const float a = cam_az + 1.25f, b = cam_az - 1.25f;
        az = sinf(a) * walk.pd[0] + cosf(a) * walk.pd[2] > sinf(b) * walk.pd[0] + cosf(b) * walk.pd[2] ? a : b;
    }
    if (!act) az = wc.az;
    if (dn && act) {
        const float sx = A[0] - B[0], sz = A[2] - B[2], sep = hypotf(sx, sz), q = fminf(1, fmaxf(0, (sep - 5) / 3)), k = .5f + q * (1 / fmaxf(sep, 5) - .5f);   /* longe um do outro: aponta para perto do piloto */
        for (int i = 0; i < 3; i++) T[i] = A[i] + (B[i] - A[i]) * k;
        const float pa = (A[0] - T[0]) * sinf(wc.az) + (A[2] - T[2]) * cosf(wc.az);
        D = fmaxf(fmaxf(3.8f, pa + 4.4f), cam_fit(T, A, B, wc.az, 3)); U = 1.2f + .12f * fminf(D, 12); rate = 5; az = wc.az; turn = 1.1f;
        const float near = D - pa;   /* do piloto à câmera */
        if (near > 8 && sep > 3) az = atan2f(sx, sz);
        else if (cam_clear(c, T, wc.az, D, U) > T[1] + U + 1.5f) {   /* um barranco no meio: vai para o lado mais livre */
            if (!wc.turn) wc.turn = cam_clear(c, T, wc.az + .7f, D, U) < cam_clear(c, T, wc.az - .7f, D, U) ? 1 : -1;
            az = wc.az + wc.turn;
        } else wc.turn = 0;
        D = fminf(D, 14);
    } else {
        for (int i = 0; i < 3; i++) T[i] = two ? .5f * (A[i] + B[i]) : (act ? walk.bike : ride_pos)[i] + (i == 1 ? .5f : 0);
        D = two ? fmaxf(4.8f, cam_fit(T, A, B, wc.az, 2.2f)) : 4; U = 1.2f; rate = 3;
    }
    for (int i = 0; i < 3; i++) wc.tgt[i] += (T[i] - wc.tgt[i]) * fminf(1, rate * dt);
    const float da = remainderf(az - wc.az, 2 * (float)M_PI);
    wc.az += dn && act ? fmaxf(-turn * dt, fminf(turn * dt, da)) : da * fminf(1, 2 * dt);
    wc.dist += (D - wc.dist) * fminf(1, (D > wc.dist ? 6 : 2.5f) * dt); wc.up += (U - wc.up) * fminf(1, 3 * dt);
    P[0] = wc.tgt[0] + sinf(wc.az) * wc.dist; P[2] = wc.tgt[2] + cosf(wc.az) * wc.dist;
    P[1] = fminf(cam_clear(c, wc.tgt, wc.az, wc.dist, wc.up), wc.tgt[1] + 1.4f * wc.dist);
    { float y; if (walk_ground(c, P[0], P[2], &y)) P[1] = fmaxf(P[1], y + .6f); }   /* não entra no chão */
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
