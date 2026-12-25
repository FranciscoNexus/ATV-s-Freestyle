/* Dublagem do narrador (0.57).

   O jogo guarda todas as falas num arquivo só (Speech.fsb, formato FSB4), que o
   FMOD abre uma ou duas vezes e deixa aberto; cada fala é escolhida pelo número
   dela no arquivo. O arquivo do jogo não é alterado: ao ler, ele aparece com as
   falas em português no fim da lista, vindas do nosso pacote. Na hora de tocar,
   se a dublagem estiver ligada, o número da fala em inglês é trocado pelo da fala
   em português (voz_map). Por isso ligar e desligar vale já na próxima fala.

   A última posição da lista é um silêncio curto: a fala que manda usar o
   controle do PS3 vai sempre para ela.

   Pacote (tools/voz.py): "VOZ1", nº de gravações, nº de nomes, tamanho do áudio,
   gravações {amostras, bytes, taxa, posição}, nomes {nome no FSB [32], gravação},
   áudio no mesmo formato do jogo (IMA ADPCM, blocos de 36 bytes). */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "rt.h"
#include "diag.h"
#include "voz.h"

#define FSB_HEAD 48
#define SMP_HEAD 80
#define MUTE_BYTES 1152   /* 2048 amostras zeradas */

typedef struct { uint32_t samples, bytes, rate, off; } Rec;
typedef struct { char name[32]; uint32_t rec; } Name;

static int pk_fd = -1;
static int64_t pk_data;            /* onde começa o áudio dentro do pacote */
static Rec *pk_rec; static Name *pk_name;
static uint32_t pk_nrec, pk_nname, pk_bytes;

volatile int g_voz_on = -1;        /* 1 = narrador em português; -1 = ainda não lido de ATV_DUBLAGEM */

static uint8_t *v_head; static uint32_t v_headn;   /* cabeçalho novo inteiro */
static int64_t v_src, v_srcn;                      /* áudio original: posição no arquivo do jogo e tamanho */
static uint32_t v_n; static int32_t *v_map;        /* fala em inglês -> em português (-1 = não tem) */
static int32_t v_mute = -1;                        /* fala do PS3 */

static uint32_t g32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void p32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int rd_all(int fd, void *b, size_t n, int64_t off) {
    for (size_t k = 0; k < n; ) { ssize_t r = pread(fd, (char *)b + k, n - k, (off_t)(off + (int64_t)k)); if (r <= 0) return 0; k += (size_t)r; }
    return 1;
}

static void pack_load(void) {
    static int done;
    if (done) return;
    done = 1;
    const char *p = getenv("ATV_VOZ"), *o = getenv("ATV_VOZ_OFF"), *on = getenv("ATV_DUBLAGEM");
    if (g_voz_on < 0) g_voz_on = on && *on == '1';
    if (!p || !*p) return;
    int64_t base = o ? atoll(o) : 0;
    uint8_t h[16];
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { diag("dublagem", "não abriu o pacote de vozes"); return; }
    if (rd_all(fd, h, 16, base) && !memcmp(h, "VOZ1", 4) && g32(h + 4) < 4096 && g32(h + 8) < 4096) {
        uint32_t nr = g32(h + 4), nn = g32(h + 8);
        pk_rec = calloc(nr + 1, sizeof *pk_rec); pk_name = calloc(nn + 1, sizeof *pk_name);
        pk_data = base + 16 + (int64_t)nr * 16 + (int64_t)nn * 36;
        if (pk_rec && pk_name && rd_all(fd, pk_rec, nr * sizeof *pk_rec, base + 16) && rd_all(fd, pk_name, nn * sizeof *pk_name, base + 16 + (int64_t)nr * 16)) {
            uint32_t at = 0, ok = 1;   /* as gravações vêm em sequência, como o FSB exige */
            for (uint32_t i = 0; i < nr; i++) { if (pk_rec[i].off != at || pk_rec[i].bytes % 32) ok = 0; at += pk_rec[i].bytes; }
            for (uint32_t i = 0; i < nn; i++) { pk_name[i].name[31] = 0; if (pk_name[i].rec >= nr) ok = 0; }
            if (ok && at == g32(h + 12)) { pk_nrec = nr; pk_nname = nn; pk_bytes = at; pk_fd = fd; return; }
        }
    }
    diag("dublagem", "pacote de vozes inválido");
    close(fd);
}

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
        if (i < pk_nrec) p32(b + p + 52, pk_rec[i].rate);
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
        else if ((p -= v_srcn) < pk_bytes) { PART(pk_bytes - p); if (!rd_all(pk_fd, o, m, pk_data + p)) memset(o, 0, m); }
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
