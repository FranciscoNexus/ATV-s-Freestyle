#pragma once
#include "cpu.h"

/* Mapa da memória do convidado (32 bits) */
#define EXIT_ADDR      0xFFFFFFF0u
#define THUNK_BASE     0xF0000000u   /* endereços falsos das funções importadas */
#define MAX_IMPORTS    4096
#define CALLBACK_BASE  0xEF000000u   /* endereço de retorno de chamadas host->convidado */
#define PEB_ADDR       0x7FFDF000u
#define HEAP_BASE      0x10000000u
#define HEAP_END       0x7F000000u

/* Argumentos de funções importadas (stdcall/cdecl): [esp] é o retorno */
#define ARG(n) RD32(c->esp + 4u + 4u * (n))
#define STR(a) ((char *)(M + (a)))
#define RET_STD(nargs, v) do { c->eax = (uint32_t)(v); c->esp += 4u + 4u * (nargs); } while (0)
#define RET_C(v) do { c->eax = (uint32_t)(v); c->esp += 4u; } while (0)

uint32_t rt_valloc(uint32_t size);
uint32_t rt_malloc(uint32_t size);
void rt_free(uint32_t p);
void rt_free_note(CPU *c, uint32_t p);
int rt_free_who(uint32_t addr, char *out, size_t n);
void rt_heap_report(char *out, size_t n);
uint32_t rt_realloc(uint32_t p, uint32_t size);
uint32_t rt_msize(uint32_t p);
uint32_t rt_guest_call(CPU *c, uint32_t fn, int nargs, const uint32_t *args);
CPU *rt_cur_cpu(void);   /* CPU do jogo da thread atual; NULL nas threads que não são dele */
void rt_callback_return(CPU *c, uint32_t t);
void rt_cpu_init(CPU *c, uint32_t stack_size);
void rt_cpu_done(CPU *c);
void rt_set_game_dir(const char *dir);

typedef void (*ImpFn)(CPU *c);
void imp_init(void);
/* registra uma função do host com um dado extra (ex.: nº de argumentos) */
uint32_t imp_register_host(const char *dll, const char *name, ImpFn fn, uint32_t data);
static inline uint32_t imp_cur_data(const CPU *c) { return c->imp_data; }
extern int g_trace;
/* Direct3D 9 / D3DX */
ImpFn d3d_lookup(const char *name);
uint32_t imp_register(const char *dll, const char *name);
void imp_dispatch(CPU *c, uint32_t idx);

extern uint32_t g_image_base, g_entry;

/* esperas da thread que desenha (veja rt.c) */
enum { RT_W_CS, RT_W_FMODLOCK, RT_W_FMODCALL, RT_W_WAIT, RT_W_SLEEP, RT_W_PRESENT, RT_W_DISK, RT_WAIT_N };
extern uint64_t rt_wait_ns[RT_WAIT_N];
uint64_t rt_mono_ns(void);
void rt_heap_brief(char *out, size_t n);
void rt_huge(void *p, size_t n);               /* pede páginas de 2 MB para o trecho */
void rt_page_open(uint32_t a, uint32_t len);   /* antes de o sistema escrever na memória do jogo */
#define RT_WAIT_ADD(k, ns) __atomic_fetch_add(&rt_wait_ns[k], (uint64_t)(ns), __ATOMIC_RELAXED)
