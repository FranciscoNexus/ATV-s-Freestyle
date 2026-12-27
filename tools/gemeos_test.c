/* Teste de runtime/gemeos.c com uma pasta de mentira.
   gcc -Iruntime tools/gemeos_test.c runtime/gemeos.c -lpthread -o /tmp/gt
   /tmp/gt <pasta do jogo> <pasta de dados> < lista
   Cada linha da entrada é um caminho; a saída é "caminho<TAB>arquivo aberto (ou -)". */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "gemeos.h"
void diag(const char *cat, const char *fmt, ...) { va_list a; va_start(a, fmt); fprintf(stderr, "[%s] ", cat); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a); }
int main(int argc, char **argv) {
    char l[4096], o[4096];
    if (argc < 3) return 2;
    while (fgets(l, sizeof l, stdin)) {
        l[strcspn(l, "\n")] = 0;
        int ok = rt_twin(argv[1], l, o, sizeof o) || rt_empty_template(l, argv[2], o, sizeof o);
        printf("%s\t%s\n", l, ok ? o : "-");
    }
    return 0;
}
