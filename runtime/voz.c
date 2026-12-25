/* Dublagem do narrador (0.57).

   O jogo guarda todas as falas num arquivo só (Speech.fsb, formato FSB4), que o
   FMOD abre uma ou duas vezes e deixa aberto; cada fala é escolhida pelo número
   dela no arquivo. O arquivo do jogo não é alterado: ao ler, ele aparece com as
   falas em português no fim da lista, vindas do nosso pacote. Na hora de tocar,
   se a dublagem estiver ligada, o número da fala em inglês é trocado pelo da fala
   em português (voz_map). Por isso ligar e desligar vale já na próxima fala.

   A última posição da lista é um silêncio curto: a fala que manda usar o
   controle do PS3 vai sempre para ela.

   Pacote (tools/voz.py): "VOZ2", nº de gravações, nº de nomes, tamanho do áudio,
   gravações {amostras, bytes em ADPCM, bytes em Opus, posição, amostras a pular},
   nomes {nome no FSB [32], gravação}, áudio em Opus (pacotes de 20 ms com o
   tamanho em 2 bytes na frente). As falas dos vídeos vêm no fim, com o nome
   "@attract.bik 5120" (vídeo e início em milésimos). */
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ATV_OPUS
#include <opus.h>
#endif
#include <pthread.h>
#include "rt.h"
#include "diag.h"
#include "voz.h"

#define FSB_HEAD 48
#define SMP_HEAD 80
#define MUTE_BYTES 1152   /* 2048 amostras zeradas */

typedef struct { uint32_t samples, bytes, packed, off, skip; } Rec;   /* bytes: em ADPCM; packed: em Opus, a partir de off */
typedef struct { char name[32]; uint32_t rec; } Name;

static int rd_all(int fd, void *b, size_t n, int64_t off) {
    for (size_t k = 0; k < n; ) { ssize_t r = pread(fd, (char *)b + k, n - k, (off_t)(off + (int64_t)k)); if (r <= 0) return 0; k += (size_t)r; }
    return 1;
}
static int pk_fd = -1;
static int64_t pk_data;            /* onde começa o áudio dentro do pacote */
static Rec *pk_rec; static Name *pk_name;
static uint32_t pk_nrec, pk_nname, pk_bytes, pk_nvid;   /* pk_nrec e pk_bytes: só as falas do Speech.fsb */
static uint32_t *pk_at;            /* onde cada gravação começa na lista vista pelo jogo */

/* As gravações ficam em Opus (48 kHz) e viram IMA ADPCM, o formato das falas do
   jogo, só quando ele lê, e só até onde ele leu. As últimas abertas ficam
   guardadas; ler de novo ou voltar no meio não refaz nada. */
#define PKT 960                    /* 20 ms */
#ifdef ATV_OPUS
typedef struct { int32_t rec; uint32_t use, in, inn, out, outn, skip, fill; int pred, idx; uint8_t *src, *dst; OpusDecoder *dec; int16_t pcm[PKT + 64]; } Tape;
static Tape tapes[6]; static uint32_t tape_use;
static pthread_mutex_t tape_mx = PTHREAD_MUTEX_INITIALIZER;
static const uint16_t STEP[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int8_t MOVE[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

/* 64 amostras -> 36 bytes: valor inicial, índice do passo e 64 códigos de 4 bits */
static void ima_block(Tape *t, const int16_t *x, uint8_t *o) {
    int p = t->pred, k = t->idx;
    o[0] = (uint8_t)p; o[1] = (uint8_t)(p >> 8); o[2] = (uint8_t)k; o[3] = 0;
    for (int i = 0; i < 64; i++) {
        int s = STEP[k], d = x[i] - p, neg = d < 0, a = neg ? -d : d, q = a * 4 / s;
        if (q > 7) q = 7;
        int v = (s >> 3) + (q & 1 ? s >> 2 : 0) + (q & 2 ? s >> 1 : 0) + (q & 4 ? s : 0);
        p += neg ? -v : v; p = p < -32768 ? -32768 : p > 32767 ? 32767 : p;
        k += MOVE[q]; k = k < 0 ? 0 : k > 88 ? 88 : k;
        q |= neg << 3;
        if (i & 1) o[4 + i / 2] |= (uint8_t)(q << 4); else o[4 + i / 2] = (uint8_t)q;
    }
    t->pred = p; t->idx = k;
}
static Tape *tape_get(uint32_t rec) {
    Tape *t = &tapes[0];
    for (int i = 0; i < 6; i++) {
        if (tapes[i].src && tapes[i].rec == (int32_t)rec) { tapes[i].use = ++tape_use; return &tapes[i]; }
        if (tapes[i].use < t->use) t = &tapes[i];
    }
    OpusDecoder *dec = t->dec; free(t->src); free(t->dst); memset(t, 0, sizeof *t);
    const Rec *r = &pk_rec[rec];
    if (!dec) { int e; dec = opus_decoder_create(48000, 1, &e); if (!dec) return NULL; }
    t->dec = dec; opus_decoder_ctl(dec, OPUS_RESET_STATE);
    t->rec = (int32_t)rec; t->use = ++tape_use; t->inn = r->packed; t->outn = r->bytes; t->skip = r->skip;
    t->src = malloc(t->inn + 1); t->dst = calloc(1, t->outn);
    if (!t->src || !t->dst || !rd_all(pk_fd, t->src, t->inn, pk_data + r->off)) { free(t->src); free(t->dst); t->src = t->dst = NULL; t->use = 0; return NULL; }
    return t;
}
static void tape_run(Tape *t, uint32_t end) {   /* prepara até o byte end */
    while (t->out < end && t->out + 36 <= t->outn) {
        if (t->in + 2 > t->inn) memset(t->pcm + t->fill, 0, 64 * sizeof(int16_t)), t->fill += 64;   /* fim: completa o bloco com silêncio */
        else {
            uint32_t n = t->src[t->in] | t->src[t->in + 1] << 8; t->in += 2;
            if (t->in + n > t->inn) { t->in = t->inn; continue; }
            int g = opus_decode(t->dec, t->src + t->in, (int)n, t->pcm + t->fill, PKT, 0);
            t->in += n;
            if (g < 0) { memset(t->pcm + t->fill, 0, PKT * sizeof(int16_t)); g = PKT; }
            if (t->skip) { uint32_t c = t->skip < (uint32_t)g ? t->skip : (uint32_t)g; g -= (int)c; t->skip -= c; memmove(t->pcm + t->fill, t->pcm + t->fill + c, (size_t)g * sizeof(int16_t)); }
            t->fill += (uint32_t)g;
        }
        uint32_t b = 0;
        for (; b + 64 <= t->fill && t->out + 36 <= t->outn; b += 64, t->out += 36) ima_block(t, t->pcm + b, t->dst + t->out);
        t->fill -= b; memmove(t->pcm, t->pcm + b, t->fill * sizeof(int16_t));
    }
}
#endif
/* p: posição dentro da lista das gravações; devolve quanto entregou */
static size_t tape_read(int64_t p, uint8_t *o, size_t m) {
    uint32_t lo = 0, hi = pk_nrec - 1;
    while (lo < hi) { uint32_t k = (lo + hi + 1) / 2; if (pk_at[k] <= p) lo = k; else hi = k - 1; }
    uint32_t in = (uint32_t)(p - pk_at[lo]);
    if (m > pk_rec[lo].bytes - in) m = pk_rec[lo].bytes - in;
#ifdef ATV_OPUS
    pthread_mutex_lock(&tape_mx);
    Tape *t = tape_get(lo);
    if (t) { tape_run(t, in + (uint32_t)m); memcpy(o, t->dst + in, m); } else memset(o, 0, m);
    pthread_mutex_unlock(&tape_mx);
#else
    memset(o, 0, m);
#endif
    return m;
}

volatile int g_voz_on = -1;        /* 1 = narrador em português; -1 = ainda não lido de ATV_DUBLAGEM */

static uint8_t *v_head; static uint32_t v_headn;   /* cabeçalho novo inteiro */
static int64_t v_src, v_srcn;                      /* áudio original: posição no arquivo do jogo e tamanho */
static uint32_t v_n; static int32_t *v_map;        /* fala em inglês -> em português (-1 = não tem) */
static int32_t v_mute = -1;                        /* fala do PS3 */

static uint32_t g32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void p32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void pack_load_once(void) {
    const char *p = getenv("ATV_VOZ"), *o = getenv("ATV_VOZ_OFF"), *on = getenv("ATV_DUBLAGEM");
    if (g_voz_on < 0) g_voz_on = on && *on == '1';
    if (!p || !*p) return;
#ifndef ATV_OPUS
    diag("dublagem", "app montado sem o Opus: falas originais"); return;
#endif
    int64_t base = o ? atoll(o) : 0;
    uint8_t h[16];
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { diag("dublagem", "não abriu o pacote de vozes"); return; }
    if (rd_all(fd, h, 16, base) && !memcmp(h, "VOZ2", 4) && g32(h + 4) < 4096 && g32(h + 8) < 4096) {
        uint32_t nr = g32(h + 4), nn = g32(h + 8);
        pk_rec = calloc(nr + 1, sizeof *pk_rec); pk_name = calloc(nn + 1, sizeof *pk_name);
        pk_data = base + 16 + (int64_t)nr * 20 + (int64_t)nn * 36;
        if (pk_rec && pk_name && rd_all(fd, pk_rec, nr * sizeof *pk_rec, base + 16) && rd_all(fd, pk_name, nn * sizeof *pk_name, base + 16 + (int64_t)nr * 20)) {
            uint32_t at = 0, in = 0, ok = nr && (pk_at = malloc(nr * sizeof *pk_at)) != NULL;   /* as gravações vêm em sequência, como o FSB exige */
            for (uint32_t i = 0; ok && i < nr; i++) {
                if (pk_rec[i].off != in || pk_rec[i].bytes % 32 || pk_rec[i].bytes < pk_rec[i].samples / 64 * 36 || pk_rec[i].bytes > 16u << 20) ok = 0;
                pk_at[i] = at; at += pk_rec[i].bytes; in += pk_rec[i].packed;
            }
            for (uint32_t i = 0; i < nn; i++) { pk_name[i].name[31] = 0; if (pk_name[i].rec >= nr) ok = 0; }
            uint32_t fsb = nr;             /* as dos vídeos ficam fora do Speech.fsb */
            for (uint32_t i = 0; ok && i < nn; i++) if (pk_name[i].name[0] == '@' && pk_name[i].rec < fsb) fsb = pk_name[i].rec;
            for (uint32_t i = 0; ok && i < nn; i++) if (pk_name[i].name[0] != '@' && pk_name[i].rec >= fsb) ok = 0;
            if (ok && fsb < nr) at = pk_at[fsb];
            if (ok && in == g32(h + 12)) { pk_nrec = fsb; pk_nvid = nr - fsb; pk_nname = nn; pk_bytes = at; pk_fd = fd; return; }
        }
    }
    diag("dublagem", "pacote de vozes inválido");
    close(fd);
}

static void pack_load(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, pack_load_once); }

/* monta o cabeçalho novo na primeira abertura; 0 = não é o arquivo que conhecemos */
static int head_build(FILE *f) {
    uint8_t h[FSB_HEAD];
    int fd = fileno(f);
    struct stat st;
    if (fstat(fd, &st) || !rd_all(fd, h, FSB_HEAD, 0) || memcmp(h, "FSB4", 4)) return 0;
    uint32_t n = g32(h + 4), sh = g32(h + 8), ds = g32(h + 12);
    /* algumas falas têm pontos de sincronia, e o cabeçalho delas é um pouco maior */
    if (!n || n > 20000 || sh < n * SMP_HEAD || sh > n * SMP_HEAD + 65536 || (int64_t)FSB_HEAD + sh + ds != st.st_size) return 0;
    pack_load();
    uint32_t add = pk_nrec + 1, hn = FSB_HEAD + sh + add * SMP_HEAD;
    uint8_t *b = calloc(1, hn);
    int32_t *map = malloc(n * sizeof *map);
    if (!b || !map || !rd_all(fd, b, FSB_HEAD + sh, 0)) { free(b); free(map); return 0; }
    uint32_t found = 0; int32_t mute = -1;
    const uint8_t *model = NULL;
    uint32_t p = FSB_HEAD;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t sz = b[p] | b[p + 1] << 8;
        if (sz < SMP_HEAD || p + sz > FSB_HEAD + sh) { free(b); free(map); return 0; }
        char nm[31]; memcpy(nm, b + p + 2, 30); nm[30] = 0;
        map[i] = -1;
        for (uint32_t k = 0; k < pk_nname; k++) if (!strcasecmp(nm, pk_name[k].name)) { map[i] = (int32_t)(n + pk_name[k].rec); found++; break; }
        if (!strncasecmp(nm, "EN_SYSTEM_PS3", 13)) mute = (int32_t)i;
        if (!model && sz == SMP_HEAD && g32(b + p + 48) == 0x400020u) model = b + p;
        p += sz;
    }
    if (!model) { free(b); free(map); return 0; }
    for (uint32_t i = 0; i < add; i++, p += SMP_HEAD) {
        uint32_t smp = i < pk_nrec ? pk_rec[i].samples : MUTE_BYTES / 36 * 64, by = i < pk_nrec ? pk_rec[i].bytes : MUTE_BYTES;
        memcpy(b + p, model, SMP_HEAD);
        memset(b + p + 2, 0, 30); snprintf((char *)b + p + 2, 30, "PT_%u", i);
        p32(b + p + 32, smp); p32(b + p + 36, by); p32(b + p + 40, 0); p32(b + p + 44, smp - 1);
        if (i < pk_nrec) p32(b + p + 52, 48000);
    }
    p32(b + 4, n + add); p32(b + 8, sh + add * SMP_HEAD); p32(b + 12, ds + pk_bytes + MUTE_BYTES);
    v_src = FSB_HEAD + sh; v_srcn = ds; v_headn = hn; v_n = n; v_map = map; v_mute = mute; v_head = b;
    diag("dublagem", "falas do jogo: %u | em português: %u gravações para %u falas | narrador %s | fala do PS3 %s",
         n, pk_nrec, found, g_voz_on > 0 && pk_nrec ? "em português" : "original", mute >= 0 ? "retirada" : "não achada");
    return 1;
}

int voz_is_speech(const char *path) {
    const char *s = path;
    for (const char *q = path; *q; q++) if (*q == '/' || *q == '\\') s = q + 1;
    return !strcasecmp(s, "Speech.fsb");
}
int voz_open(const char *path, FILE *f) {
    if (!voz_is_speech(path)) return 0;
    if (v_head) {   /* aberto de novo: tem de ser o mesmo arquivo */
        struct stat st; return !fstat(fileno(f), &st) && st.st_size == v_src + v_srcn;
    }
    int ok = head_build(f);
    if (!ok) diag("dublagem", "Speech.fsb diferente do conhecido: falas originais");
    return ok;
}
int64_t voz_size(void) { return v_headn + v_srcn + pk_bytes + MUTE_BYTES; }

size_t voz_read(FILE *f, int64_t at, void *out, size_t n) {
    size_t k = 0;
    while (k < n) {
        int64_t p = at + (int64_t)k; size_t m = n - k;
        uint8_t *o = (uint8_t *)out + k;
#define PART(end) do { if ((int64_t)m > (end)) m = (size_t)(end); } while (0)
        if (p < 0) break;
        if (p < v_headn) { PART(v_headn - p); memcpy(o, v_head + p, m); }
        else if ((p -= v_headn) < v_srcn) { PART(v_srcn - p); if (!rd_all(fileno(f), o, m, v_src + p)) break; }
        else if ((p -= v_srcn) < pk_bytes) m = tape_read(p, o, m);
        else if ((p -= pk_bytes) < MUTE_BYTES) { PART(MUTE_BYTES - p); memset(o, 0, m); }
        else break;
#undef PART
        k += m;
    }
    return k;
}

/* número da fala que deve tocar no lugar da pedida */
int32_t voz_map(int32_t i) {
    if (!v_head || i < 0 || (uint32_t)i >= v_n) return i;
    if (i == v_mute) return (int32_t)(v_n + pk_nrec);
    return g_voz_on > 0 && v_map[i] >= 0 ? v_map[i] : i;
}
/* menu lateral, com o jogo aberto */
void rt_voz_set(int on) { g_voz_on = on != 0; diag("dublagem", "narrador %s", on ? "em português" : "original"); }

/* ---------- narrador dos vídeos (0.58) ----------
   A voz dos vídeos é uma faixa separada dentro do .bik (a de número 7, só o
   narrador), que o Bink descomprime em blocos. O vídeo do jogo não é alterado:
   depois que o Bink prepara um bloco dessa faixa, as amostras são trocadas pelas
   da nossa gravação, no mesmo ponto do vídeo (F_3313790, em overrides.c). A
   música e os efeitos estão em outra faixa e não mudam. As falas do vídeo são
   preparadas por uma thread quando ele abre. */
#ifdef ATV_OPUS
#define VV_FRAMES 4096
typedef struct { uint32_t rec, ms; int16_t *pcm; uint32_t n; _Atomic int ready; } VLine;   /* n: amostras na taxa da faixa */
typedef struct { _Atomic uint32_t bink; uint32_t rate, last, n, said; uint64_t pos; int started; pthread_t th; VLine l[16]; char nm[32]; uint32_t at[VV_FRAMES]; } VVid;   /* at: som já preparado antes de cada quadro */
static VVid vv[4];
static pthread_mutex_t vv_mx = PTHREAD_MUTEX_INITIALIZER;

static int16_t *line_48k(const Rec *r) {
    int e; OpusDecoder *d = opus_decoder_create(48000, 1, &e);
    uint8_t *s = malloc(r->packed + 1); int16_t *o = calloc(r->samples + 1, 2), b[PKT];
    if (d && s && o && rd_all(pk_fd, s, r->packed, pk_data + r->off)) {
        uint32_t at = 0, skip = r->skip;
        for (uint32_t i = 0; i + 2 <= r->packed && at < r->samples; ) {
            uint32_t n = s[i] | s[i + 1] << 8; i += 2;
            if (i + n > r->packed) break;
            int g = opus_decode(d, s + i, (int)n, b, PKT, 0); i += n;
            if (g < 0) { memset(b, 0, sizeof b); g = PKT; }
            uint32_t c = skip < (uint32_t)g ? skip : (uint32_t)g, m = (uint32_t)g - c; skip -= c;
            if (m > r->samples - at) m = r->samples - at;
            memcpy(o + at, b + c, m * 2); at += m;
        }
    } else { free(o); o = NULL; }
    if (d) opus_decoder_destroy(d);
    free(s);
    return o;
}
/* 48 kHz -> taxa da faixa (a abertura usa 44,1 kHz) */
#define TAPS 32
static int16_t *resample(const int16_t *x, uint32_t n, uint32_t rate, uint32_t *outn) {
    uint32_t a = 48000, b = rate; while (b) { uint32_t t = a % b; a = b; b = t; }
    const uint32_t P = 48000 / a, Q = rate / a, m = (uint32_t)((uint64_t)n * Q / P);
    const double cut = rate < 48000 ? rate / 48000.0 : 1;
    float *w = malloc(sizeof(float) * TAPS * Q); int16_t *o = malloc(2 * (size_t)m + 2);
    if (!w || !o) { free(w); free(o); return NULL; }
    for (uint32_t q = 0; q < Q; q++) {
        double sum = 0;
        for (int k = 0; k < TAPS; k++) {
            double t = k - (TAPS / 2 - 1) - (double)q / Q, v = M_PI * t * cut;
            double h = (fabs(v) < 1e-9 ? 1 : sin(v) / v) * (0.5 + 0.5 * cos(M_PI * t / (TAPS / 2)));
            w[q * TAPS + k] = (float)h; sum += h;
        }
        for (int k = 0; k < TAPS; k++) w[q * TAPS + k] = (float)(w[q * TAPS + k] / sum);
    }
    for (uint32_t i = 0; i < m; i++) {
        uint64_t t = (uint64_t)i * P; int64_t at = (int64_t)(t / Q) - (TAPS / 2 - 1); const float *h = w + (t % Q) * TAPS;
        float s = 0;
        for (int k = 0; k < TAPS; k++) if (at + k >= 0 && at + k < n) s += h[k] * x[at + k];
        o[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : lrintf(s));
    }
    free(w); *outn = m;
    return o;
}
static void *vv_thread(void *p) {
    VVid *v = p;
    for (uint32_t i = 0; i < v->n; i++) {
        VLine *l = &v->l[i]; const Rec *r = &pk_rec[l->rec];
        l->pcm = line_48k(r); l->n = l->pcm ? r->samples : 0;
        if (l->pcm && v->rate != 48000) { int16_t *y = resample(l->pcm, l->n, v->rate, &l->n); free(l->pcm); l->pcm = y; if (!y) l->n = 0; }
        l->ready = 1;
    }
    return NULL;
}
static VVid *vv_of(uint32_t bink) { if (bink) for (int i = 0; i < 4; i++) if (vv[i].bink == bink) return &vv[i]; return NULL; }
uint32_t voz_video_has(uint32_t bink) { return vv_of(bink) != NULL; }
void voz_video_open(const char *nm, uint32_t bink) {
    pack_load();
    if (!bink || !pk_nvid) return;
    voz_video_close(bink);
    pthread_mutex_lock(&vv_mx);
    VVid *v = NULL;
    for (int i = 0; i < 4 && !v; i++) if (!vv[i].bink) v = &vv[i];
    if (v) {
        memset(v, 0, sizeof *v);
        size_t k = strlen(nm);
        for (uint32_t i = 0; i < pk_nname && v->n < 16; i++)
            if (pk_name[i].name[0] == '@' && !strncasecmp(pk_name[i].name + 1, nm, k) && pk_name[i].name[1 + k] == ' ') {
                v->l[v->n].rec = pk_name[i].rec; v->l[v->n++].ms = (uint32_t)atoi(pk_name[i].name + 2 + k);
            }
        snprintf(v->nm, sizeof v->nm, "%s", nm);
        if (v->n) v->bink = bink;
    }
    pthread_mutex_unlock(&vv_mx);
}
void voz_video_close(uint32_t bink) {
    pthread_mutex_lock(&vv_mx);
    VVid *v = vv_of(bink);
    if (v) {
        if (v->started) pthread_join(v->th, NULL);
        for (uint32_t i = 0; i < v->n; i++) free(v->l[i].pcm);
        memset(v, 0, sizeof *v);
    }
    pthread_mutex_unlock(&vv_mx);
}
/* x: n amostras que o Bink acabou de preparar da faixa do narrador */
void voz_video_pcm(uint32_t bink, uint32_t frame, uint32_t rate, int16_t *x, uint32_t n) {
    pthread_mutex_lock(&vv_mx);
    VVid *v = vv_of(bink);
    if (!v || rate < 8000 || rate > 48000) { pthread_mutex_unlock(&vv_mx); return; }
    if (!v->started) { v->rate = rate; v->started = !pthread_create(&v->th, NULL, vv_thread, v); }
    /* nem todo quadro traz som. Se o vídeo recomeça ou volta, a contagem volta para
       onde estava naquele quadro */
    if (frame != v->last) {
        if (frame <= 1) v->pos = 0;
        else if (frame < v->last && frame < VV_FRAMES) v->pos = v->at[frame];
        else for (uint32_t k = v->last + 1; k <= frame && k < VV_FRAMES; k++) v->at[k] = (uint32_t)v->pos;
        v->last = frame;
    }
    const uint64_t p = v->pos; v->pos += n;
    if (g_voz_on > 0 && v->started) {
        if (!v->said) { v->said = 1; diag("dublagem", "%s: narrador em português (%u falas, faixa a %u Hz)", v->nm, v->n, rate); }
        memset(x, 0, n * 2);
        for (uint32_t i = 0; i < v->n; i++) {
            VLine *l = &v->l[i]; const uint64_t a = (uint64_t)l->ms * rate / 1000;
            if (a >= p + n || a + (uint64_t)pk_rec[l->rec].samples * rate / 48000 <= p) continue;
            for (int w = 0; !l->ready && w < 250; w++) usleep(2000);   /* a primeira fala pode vir antes de estar pronta */
            if (!l->ready || !l->pcm) continue;
            for (uint32_t k = 0; k < n; k++) if (p + k >= a && p + k - a < l->n) x[k] = l->pcm[p + k - a];
        }
    }
    pthread_mutex_unlock(&vv_mx);
}
#else
void voz_video_open(const char *nm, uint32_t bink) { (void)nm; (void)bink; }
void voz_video_close(uint32_t bink) { (void)bink; }
uint32_t voz_video_has(uint32_t bink) { (void)bink; return 0; }
void voz_video_pcm(uint32_t b, uint32_t f, uint32_t r, int16_t *x, uint32_t n) { (void)b; (void)f; (void)r; (void)x; (void)n; }
#endif
