/* Estado da CPU x86-32 emulada pelo código recompilado. */
#pragma once
#include <stdint.h>
#include <string.h>

typedef struct CPU {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    /* flags separadas (0 ou 1); pfres guarda o byte baixo do último
       resultado, para calcular a paridade só quando ela é lida */
    uint32_t cf, zf, sf, of, df, pfres;
    /* FPU x87: pilha de 8 registradores guardada como double */
    double st[8];
    uint32_t top;
    uint16_t fcw, fsw_cc;
    uint32_t fs_base;
    int thread_id;
} CPU;

typedef void (*GuestFn)(CPU *c);
typedef struct { uint32_t addr; GuestFn fn; } FuncEntry;
typedef struct { const FuncEntry *funcs; unsigned n; } FuncTable;

extern uint8_t *M; /* base da memória do convidado (4 GB reservados) */

static inline uint8_t  RD8 (uint32_t a) { return M[a]; }
static inline uint16_t RD16(uint32_t a) { uint16_t v; memcpy(&v, M + a, 2); return v; }
static inline uint32_t RD32(uint32_t a) { uint32_t v; memcpy(&v, M + a, 4); return v; }
static inline uint64_t RD64(uint32_t a) { uint64_t v; memcpy(&v, M + a, 8); return v; }
static inline void WR8 (uint32_t a, uint32_t v) { M[a] = (uint8_t)v; }
static inline void WR16(uint32_t a, uint32_t v) { uint16_t x = (uint16_t)v; memcpy(M + a, &x, 2); }
static inline void WR32(uint32_t a, uint32_t v) { memcpy(M + a, &v, 4); }
static inline void WR64(uint32_t a, uint64_t v) { memcpy(M + a, &v, 8); }

static inline void PUSH(CPU *c, uint32_t v) { c->esp -= 4; WR32(c->esp, v); }
static inline uint32_t POP(CPU *c) { uint32_t v = RD32(c->esp); c->esp += 4; return v; }

/* serviços do runtime */
void rt_call(CPU *c, uint32_t target);
void rt_unimpl(CPU *c, uint32_t addr, const char *what) __attribute__((noreturn));
uint32_t rt_host_to_guest(void *p);
