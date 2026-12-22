/* Fase 3: tradutor em linha de comando (o mesmo código que roda no aparelho).
   Uso: atvrecomp <exe ou dll> <análise> <saída> [base hex, para as DLLs] */
#include <stdio.h>
#include <time.h>
#include "xl.h"
#include <stdlib.h>
uint8_t *M;   /* os helpers referenciam; o tradutor não executa nada */
void rt_call(void *c, uint32_t t) { (void)c; (void)t; abort(); }
void rt_unimpl(void *c, uint32_t a, const char *w) { (void)c; (void)a; (void)w; abort(); }
static void prog(int d, int n) { static int last = -1; int p = n ? d * 100 / n : 100; if (p / 10 != last) { last = p / 10; fprintf(stderr, "\r%d%%", p); } }
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "uso: %s <Pure.exe> <análise> <saída>\n", argv[0]); return 2; }
    clock_t t = clock(); XlOut o;
    int r = xl_make_cache(argv[1], argc > 4 ? (uint32_t)strtoul(argv[4], 0, 16) : 0, argv[2], argv[3], prog, &o);
    { void xl_stats_dump(void); if (getenv("XL_STATS")) xl_stats_dump(); }
    fprintf(stderr, "\n");
    if (r) { fprintf(stderr, "erro %d\n", r); return 1; }
    printf("%d funções, %u recusadas, %u avisos, %zu KB, %.1f s\n", o.nfuncs, o.nfail, o.nunimpl, o.size >> 10, (double)(clock() - t) / CLOCKS_PER_SEC);
    return 0;
}
