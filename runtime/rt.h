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
uint32_t rt_realloc(uint32_t p, uint32_t size);
uint32_t rt_msize(uint32_t p);
uint32_t rt_guest_call(CPU *c, uint32_t fn, int nargs, const uint32_t *args);
void rt_callback_return(CPU *c, uint32_t t);
void rt_cpu_init(CPU *c, uint32_t stack_size);
void rt_set_game_dir(const char *dir);

typedef void (*ImpFn)(CPU *c);
void imp_init(void);
/* registra uma função do host com um dado extra (ex.: nº de argumentos) */
uint32_t imp_register_host(const char *dll, const char *name, ImpFn fn, uint32_t data);
uint32_t imp_cur_data(void);
extern int g_trace;
/* Direct3D 9 / D3DX */
ImpFn d3d_lookup(const char *name);
uint32_t imp_register(const char *dll, const char *name);
void imp_dispatch(CPU *c, uint32_t idx);

extern uint32_t g_image_base, g_entry;
