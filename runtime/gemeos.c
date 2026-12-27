/* Cópia do jogo sem os arquivos repetidos.

   O jogo guarda milhares de arquivos idênticos em pastas diferentes (cada fase
   tem os seus, mesmo quando são iguais aos da outra). Aplicativos de limpeza
   apagam essas "duplicatas" e deixam uma só: o Pure.exe não acha o que procura e
   fecha logo na abertura (faltava o Bootup.gfx, com o Bootup_ORG.gfx idêntico
   ao lado). Aqui, quando falta um arquivo da pasta Data, é aberto o idêntico
   que sobrou. Nada é gravado na pasta do jogo.

   gemeos_tab.h (tools/gemeos.py) diz quais caminhos são cópias uns dos outros. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "diag.h"
#include "gemeos.h"
#include "gemeos_tab.h"

#define NTWIN (sizeof TWIN / sizeof TWIN[0])
#define NGROUP (sizeof TWIN_SIZE / sizeof TWIN_SIZE[0])

static char *found[NGROUP];           /* caminho do primeiro arquivo inteiro de cada grupo */
static char root[4096];
static unsigned present;
static pthread_once_t once = PTHREAD_ONCE_INIT;

static int twin_index(const char *rel) {
    uint64_t h = 0xcbf29ce484222325u;
    for (const char *p = rel; *p; p++) h = (h ^ (uint8_t)tolower((unsigned char)*p)) * 0x100000001b3u;
    size_t lo = 0, hi = NTWIN;
    while (lo < hi) { size_t m = (lo + hi) / 2; if (TWIN[m].path < h) lo = m + 1; else hi = m; }
    return lo < NTWIN && TWIN[lo].path == h ? (int)lo : -1;
}

/* full: caminho no aparelho; rel: a parte dele a partir da pasta do jogo */
static void scan(char *full, size_t rel, int depth) {
    DIR *d = depth < 16 ? opendir(full) : NULL;
    if (!d) return;
    size_t len = strlen(full);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' && (!e->d_name[1] || !strcmp(e->d_name, ".."))) continue;
        if (len + 1 + strlen(e->d_name) >= 4096) continue;
        full[len] = '/'; strcpy(full + len + 1, e->d_name);
        struct stat st;
        int isdir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN) isdir = !stat(full, &st) && S_ISDIR(st.st_mode);
        if (isdir) scan(full, rel, depth + 1);
        else {
            int i = twin_index(full + rel);
            if (i >= 0 && !stat(full, &st) && S_ISREG(st.st_mode) && (uint64_t)st.st_size == TWIN_SIZE[TWIN[i].group]) {
                present++;
                if (!found[TWIN[i].group]) found[TWIN[i].group] = strdup(full);
            }
        }
        full[len] = 0;
    }
    closedir(d);
}
static void scan_all(void) {
    char p[4096];
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) if (!strcasecmp(e->d_name, "Data")) {
        if (snprintf(p, sizeof p, "%s/%s", root, e->d_name) < (int)sizeof p) scan(p, strlen(root) + 1, 0);
    }
    closedir(d);
    unsigned lost = 0;
    for (size_t i = 0; i < NTWIN; i++) if (!found[TWIN[i].group]) lost++;
    diag("arquivo", "CÓPIA INCOMPLETA DO JOGO: dos %u arquivos repetidos, faltam %u; %u têm um idêntico para abrir no lugar, %u não",
         (unsigned)NTWIN, (unsigned)NTWIN - present, (unsigned)NTWIN - present - lost, lost);
}

/* "Data/A/../B/x" -> "Data/B/x"; 0 se sair da pasta do jogo */
static int normalize(const char *in, char *out, size_t n) {
    size_t o = 0;
    while (*in) {
        while (*in == '/') in++;
        size_t l = strcspn(in, "/");
        if (!l) break;
        if (l == 2 && in[0] == '.' && in[1] == '.') {
            if (!o) return 0;
            while (o && out[--o] != '/') ;
        } else if (!(l == 1 && in[0] == '.')) {
            if (o + l + 2 > n) return 0;
            if (o) out[o++] = '/';
            memcpy(out + o, in, l); o += l;
        }
        in += l;
    }
    out[o] = 0;
    return o > 0;
}

int rt_twin(const char *game_dir, const char *rel, char *out, size_t n) {
    char r[4096];
    if (!normalize(rel, r, sizeof r)) return 0;
    int i = twin_index(r);
    if (i < 0) return 0;
    if (!root[0]) snprintf(root, sizeof root, "%s", game_dir);
    pthread_once(&once, scan_all);
    const char *f = found[TWIN[i].group];
    if (!f) return 0;
    static _Atomic unsigned used;
    if (used++ < 40) diag("arquivo", "falta %s; abrindo o idêntico %s", r, f + strlen(root) + 1);
    snprintf(out, n, "%s", f);
    return 1;
}

/* A poeira das rodas (VehicleParticles.template) não tem cópia. O jogo abre esse
   arquivo sem conferir se existe, mas aceita um de versão desconhecida: fica sem
   essas partículas. Os EnvironmentParticles.template ele mesmo confere. */
int rt_empty_template(const char *rel, const char *cache_dir, char *out, size_t n) {
    char r[4096], p[4096];
    if (!normalize(rel, r, sizeof r) || strcasecmp(r, "Data/Vehicles/Particles/VehicleParticles.template")) return 0;
    snprintf(p, sizeof p, "%s/gfxcache", cache_dir); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/gfxcache/vazio.template", cache_dir);
    static const uint8_t zero[64];
    FILE *f = fopen(p, "wb");
    if (!f) return 0;
    size_t w = fwrite(zero, 1, sizeof zero, f);
    if (fclose(f) || w != sizeof zero) return 0;
    diag("arquivo", "falta %s, sem cópia idêntica: o jogo segue sem a poeira das rodas", r);
    snprintf(out, n, "%s", p);
    return 1;
}
