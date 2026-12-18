/* Fase 3: interface do tradutor x86 -> A64 */
#pragma once
#include <stdint.h>
#include <capstone/capstone.h>
#include "a64.h"

/* tabela de ponteiros no início do bloco gerado */
enum { XL_GOT_M = 0, XL_GOT_CALL = 1, XL_GOT_UNIMPL = 2, XL_GOT_PF = 3, XL_GOT_HELPERS = 4,
       XL_GOT_X87 = XL_GOT_HELPERS + 16 * 3, XL_GOT_N = XL_GOT_X87 + 8 * 72 };
extern void *const XL_X87[8 * 72];   /* x87_helpers.c (gerado do gen.py) */

typedef struct Xl Xl;
struct Xl {
    const uint8_t *mem;          /* memória do jogo (exe carregado) */
    csh cs;
    Code code;
    int (*is_func)(Xl *, uint32_t);
    int (*jt)(Xl *, uint32_t jmp_addr, const uint32_t **targets);   /* tabela de salto conhecida */
    uint32_t code_lo, code_hi, img_lo, img_hi;                        /* seção de código e imagem inteira */
    void *user;
    struct { uint32_t addr, off; } *funcs; int nfuncs, capfuncs;
    struct { uint32_t at, kind; } *gfix; int ngfix, capgfix;
    const char *err; uint32_t err_addr;
};

int xl_init(Xl *x, const uint8_t *mem);
int xl_func(Xl *x, uint32_t addr, uint32_t maxlen);
void xl_add_func(Xl *x, uint32_t addr, uint32_t off);
void xl_add_got_fix(Xl *x, uint32_t at, uint32_t kind);
/* monta o bloco final: [GOT][código]; devolve o tamanho; got preenchida com ptrs */
size_t xl_link(Xl *x, uint8_t *out, size_t cap, const uint64_t *got);
size_t xl_size(const Xl *x);
/* nomes dos helpers na ordem dos slots (para o runtime preencher a GOT) */
extern const char *const XL_HELPER_NAMES[16];
