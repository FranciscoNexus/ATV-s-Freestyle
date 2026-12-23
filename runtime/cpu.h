/* Estado da CPU x86-32 emulada pelo código recompilado. */
#pragma once
#include <stdint.h>
#include <string.h>

#define XL_IC_BITS 9
typedef struct CPU {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    /* flags separadas (0 ou 1); pfres guarda o byte baixo do último
       resultado, para calcular a paridade só quando ela é lida */
    uint32_t cf, zf, sf, of, df, pfres;
    /* FPU x87. A pilha de 8 registradores (guardados como double) anda numa
       faixa maior, sem dar a volta: ST(i) = st[top + i], e o topo vazio é
       FPU_TOP0. Assim o código traduzido chega em ST(i) com uma instrução só.
       O rt_call traz o topo de volta para o meio se ele se afastar demais. */
    uint32_t top;
    uint16_t fcw, fsw_cc;
    uint32_t fs_base;
    int thread_id;
    double st[128];
    /* dados do runtime da própria thread (evitam variáveis por thread, que no
       Android passam pelo linker a cada leitura). O tradutor não usa. */
    uint32_t imp_data;   /* dado extra da função importada em andamento */
    int32_t wait_main;   /* 1 = thread que desenha (chama o Present): conta as esperas dela */
    int32_t wd_slot;     /* vaga no vigia + 1; 0 = ainda sem vaga */
    /* últimos alvos de chamada indireta (tabelas virtuais) desta thread:
       endereço | posição do código << 32. Só o código traduzido do Pure.exe usa;
       a tabela completa tem 2 MB e quase toda consulta nela sai do cache. */
    uint64_t icall[1u << XL_IC_BITS];
} CPU;
#define FPU_TOP0 64u

typedef void (*GuestFn)(CPU *c);
typedef struct { uint32_t addr; GuestFn fn; } FuncEntry;
typedef struct { const FuncEntry *funcs; unsigned n; } FuncTable;

extern uint8_t *M; /* base da memória do convidado (4 GB reservados) */

#ifdef ATV_TSO
/* Ordem de memória do x86 (TSO) para código com threads que dependem dela
   (FMOD): no ARM as leituras viram "acquire" e as escritas "release", então
   nenhuma thread vê escritas de outra fora de ordem. Endereço desalinhado
   não pode usar ldar/stlr: cópia comum com barreira. */
#define TSO_LD(T, a) do { if (!((a) & (sizeof(T) - 1))) return __atomic_load_n((T *)(M + (a)), __ATOMIC_ACQUIRE); \
    T v; memcpy(&v, M + (a), sizeof(T)); __atomic_thread_fence(__ATOMIC_ACQUIRE); return v; } while (0)
#define TSO_ST(T, a, x) do { T v_ = (T)(x); if (!((a) & (sizeof(T) - 1))) { __atomic_store_n((T *)(M + (a)), v_, __ATOMIC_RELEASE); return; } \
    __atomic_thread_fence(__ATOMIC_RELEASE); memcpy(M + (a), &v_, sizeof(T)); } while (0)
static inline uint8_t  RD8 (uint32_t a) { return __atomic_load_n(M + a, __ATOMIC_ACQUIRE); }
static inline uint16_t RD16(uint32_t a) { TSO_LD(uint16_t, a); }
static inline uint32_t RD32(uint32_t a) { TSO_LD(uint32_t, a); }
static inline uint64_t RD64(uint32_t a) { TSO_LD(uint64_t, a); }
static inline void WR8 (uint32_t a, uint32_t v) { __atomic_store_n(M + a, (uint8_t)v, __ATOMIC_RELEASE); }
static inline void WR16(uint32_t a, uint32_t v) { TSO_ST(uint16_t, a, v); }
static inline void WR32(uint32_t a, uint32_t v) { TSO_ST(uint32_t, a, v); }
static inline void WR64(uint32_t a, uint64_t v) { TSO_ST(uint64_t, a, v); }
#else
static inline uint8_t  RD8 (uint32_t a) { return M[a]; }
static inline uint16_t RD16(uint32_t a) { uint16_t v; memcpy(&v, M + a, 2); return v; }
static inline uint32_t RD32(uint32_t a) { uint32_t v; memcpy(&v, M + a, 4); return v; }
static inline uint64_t RD64(uint32_t a) { uint64_t v; memcpy(&v, M + a, 8); return v; }
static inline void WR8 (uint32_t a, uint32_t v) { M[a] = (uint8_t)v; }
static inline void WR16(uint32_t a, uint32_t v) { uint16_t x = (uint16_t)v; memcpy(M + a, &x, 2); }
static inline void WR32(uint32_t a, uint32_t v) { memcpy(M + a, &v, 4); }
static inline void WR64(uint32_t a, uint64_t v) { memcpy(M + a, &v, 8); }
#endif

/* Pilha (endereço por esp/ebp): memória da própria thread, não precisa da
   ordem do x86 nem com ATV_TSO. Sem ATV_TSO são iguais a RD/WR. */
static inline uint8_t  RDS8 (uint32_t a) { return M[a]; }
static inline uint16_t RDS16(uint32_t a) { uint16_t v; memcpy(&v, M + a, 2); return v; }
static inline uint32_t RDS32(uint32_t a) { uint32_t v; memcpy(&v, M + a, 4); return v; }
static inline uint64_t RDS64(uint32_t a) { uint64_t v; memcpy(&v, M + a, 8); return v; }
static inline void WRS8 (uint32_t a, uint32_t v) { M[a] = (uint8_t)v; }
static inline void WRS16(uint32_t a, uint32_t v) { uint16_t x = (uint16_t)v; memcpy(M + a, &x, 2); }
static inline void WRS32(uint32_t a, uint32_t v) { memcpy(M + a, &v, 4); }
static inline void WRS64(uint32_t a, uint64_t v) { memcpy(M + a, &v, 8); }

static inline void PUSH(CPU *c, uint32_t v) { c->esp -= 4; WRS32(c->esp, v); }
static inline uint32_t POP(CPU *c) { uint32_t v = RDS32(c->esp); c->esp += 4; return v; }

/* serviços do runtime */
void rt_call(CPU *c, uint32_t target);
void rt_unimpl(CPU *c, uint32_t addr, const char *what) __attribute__((noreturn));
uint32_t rt_host_to_guest(void *p);
