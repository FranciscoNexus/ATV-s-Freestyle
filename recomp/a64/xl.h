/* Fase 3: interface do tradutor x86 -> A64 */
#pragma once
#include <stdint.h>
#include <capstone/capstone.h>
#include "a64.h"

/* tabela de ponteiros no início do bloco gerado */
enum { XM_MUL = 0, XM_IMUL1 = 3, XM_DIV = 6, XM_IDIV = 9, XM_RCL = 12, XM_RCR = 15, XM_SHLD = 18, XM_SHRD,
       XM_GETFLAGS, XM_SETFLAGS, XM_SAHF, XM_LAHF, XM_CPUID, XM_RDTSC, XM_STR, XM_XCHG, XM_XADD, XM_CMPXCHG,
       XM_LOCKRMW, XM_BSF, XM_BSR, XM_N };
extern void *const XL_MISC[XM_N];
enum { XL_GOT_M = 0, XL_GOT_CALL = 1, XL_GOT_UNIMPL = 2, XL_GOT_PF = 3, XL_GOT_HELPERS = 4,
       XL_GOT_X87 = XL_GOT_HELPERS + 16 * 3, XL_GOT_MISC = XL_GOT_X87 + 8 * 72, XL_GOT_N = XL_GOT_MISC + XM_N };
extern void *const XL_X87[8 * 72];   /* x87_helpers.c (gerado do gen.py) */

typedef struct Xl Xl;
struct Xl {
    const uint8_t *mem;          /* memória do jogo (exe carregado) */
    csh cs;
    Code code;
    int (*is_func)(Xl *, uint32_t);
    int (*jt)(Xl *, uint32_t jmp_addr, const uint32_t **targets);   /* tabela de salto conhecida */
    uint32_t code_lo[16], code_hi[16]; int ncode;                       /* seções executáveis */
    uint32_t img_lo, img_hi;                                          /* imagem inteira */
    void *user;
    struct { uint32_t addr, off; } *funcs; int nfuncs, capfuncs;
    struct { uint32_t at, target; } *cfix; int ncfix, capcfix;       /* chamadas diretas (bl) e de cauda (b) */
    int (*is_override)(Xl *, uint32_t);                               /* funções trocadas pelo runtime: sempre via rt_call */
    const char *err; uint32_t err_addr;
    int no_flagopt;                               /* 1 = sempre calcula os flags */
    int keep_ra;                                  /* teste: grava o endereço de retorno também nas chamadas embutidas */
    int no_x87inline;                             /* 1 = x87 sempre pelos helpers */
    uint64_t *eaxm;                               /* funções que leem eax na entrada (cache) */
    int done; uint32_t l_enter, l_disp, l_tr, tab_n, tab_at;   /* xl_link: rotinas comuns e tabela de chamadas indiretas */
    int tso;                                      /* 1 = ordem de memória do x86 (FMOD) */
    unsigned n_unimpl; const char *last_unimpl;   /* instruções que viraram aviso (como no gen.py) */
};

int xl_init(Xl *x, const uint8_t *mem);
int xl_func(Xl *x, uint32_t addr, uint32_t maxlen);
void xl_top_out(Code *c); void xl_top_in(Code *c);
void xl_add_func(Xl *x, uint32_t addr, uint32_t off);
/* monta o bloco final: [GOT][código]; devolve o tamanho; got preenchida com ptrs */
size_t xl_link(Xl *x, uint8_t *out, size_t cap, const uint64_t *got);
size_t xl_size(Xl *x);                 /* fecha o bloco: depois disto não entra mais função */
size_t xl_code_offset(void);           /* onde começa o código dentro do bloco */
/* alvos especiais: chamada indireta (alvo em w1) e entrada de fora */
enum { XL_T_DISP = 1, XL_T_ENTER = 2 };
void xl_add_call_fix(Xl *x, uint32_t at, uint32_t target);
/* nomes dos helpers na ordem dos slots (para o runtime preencher a GOT) */
extern const char *const XL_HELPER_NAMES[16];

/* imagem carregada (seções nos endereços virtuais) */
typedef struct { char name[9]; uint32_t va, vsize, rawsize, flags; } XlSec;
typedef struct { const uint8_t *mem; uint32_t base, size, entry; XlSec sec[16]; int nsec; uint32_t *exp; int nexp; } XlImage;
typedef struct { uint32_t *v; int n, cap; } XlSet;
void xl_scan(const XlImage *im, const XlSet *angr, XlSet *fset, XlSet *roots);
void xl_set_sort(XlSet *s);
int xl_set_has(const XlSet *s, uint32_t v);
int xl_pe_load(const char *path, XlImage *im, uint8_t **alloc);

/* módulo inteiro (xl_build.c) */
#define XL_CACHE_VER 1
#define XL_REV "xl-33"   /* mude quando o tradutor mudar: invalida os caches */
typedef struct { uint32_t addr; int n; uint32_t *t; } XlJt;
typedef struct { uint8_t *blob; size_t size; struct { uint32_t addr, off; } *funcs; int nfuncs; unsigned nfail, nunimpl; } XlOut;
int xl_build(const XlImage *im, const XlSet *roots, const XlSet *fset, XlJt *jt, int njt,
             int (*is_override)(uint32_t), void (*progress)(int, int), XlOut *o);
int xl_save(const char *path, const XlOut *o, uint32_t id);
int xl_load(const char *path, XlOut *o, uint32_t id, void *(*alloc_exec)(size_t));
uint32_t xl_hash(const uint8_t *p, size_t n, uint32_t h);
int xl_read_analysis(const char *path, XlSet *angr, XlJt **jt, int *njt);
void xl_fill_got(uint64_t *got, void *mem, void *call, void *unimpl);
uint32_t xl_cache_id(const char *exe, uint32_t base, const char *an);
int xl_is_ovr(uint32_t a);
/* base 0 = endereço preferido do PE */
int xl_make_cache(const char *exe, uint32_t base, const char *an, const char *out, void (*progress)(int, int), XlOut *res);
int xl_pe_load_at(const char *path, uint32_t base, XlImage *im, uint8_t **alloc);
int xl_cache_ok(const char *path, uint32_t id);
