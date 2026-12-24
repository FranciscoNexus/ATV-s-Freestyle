/* Runtime: memória do convidado, carregador do exe, despacho de chamadas. */
#define _GNU_SOURCE
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <pthread.h>
#include "rt.h"
#include "fmod_safe.h"
#include "diag.h"

uint8_t *M;

/* Tabelas de funções recompiladas, uma por módulo (o exe e as DLLs do
   próprio jogo). Módulos não gerados ficam com símbolo fraco nulo. */
extern const FuncTable g_table_pure __attribute__((weak));
int rt_xl_module(int m, const char *gamedir, FuncEntry **out, unsigned *n);
extern const FuncTable g_table_fmodex __attribute__((weak));
extern const FuncTable g_table_fmod_event __attribute__((weak));
extern const FuncTable g_table_binkw32 __attribute__((weak));
static FuncEntry *g_funcs;
static unsigned g_nfuncs;

static int fe_cmp(const void *a, const void *b) {
    uint32_t x = ((const FuncEntry *)a)->addr, y = ((const FuncEntry *)b)->addr;
    return x < y ? -1 : x > y;
}
static void merge_tables(const char *gamedir) {
    const FuncTable *t[] = { &g_table_pure, &g_table_fmodex, &g_table_fmod_event, &g_table_binkw32 };
    unsigned n = 0;
    FuncEntry *xf[4] = { 0 }; unsigned nx[4] = { 0 };
#ifdef ATV_XL
    /* módulo sem o C gerado: tradução A64 feita no aparelho */
    for (int i = 0; i < 4; i++)
        if (!t[i] && rt_xl_module(i, gamedir, &xf[i], &nx[i])) { fprintf(stderr, "[rt] tradução do módulo %d falhou\n", i); exit(6); }
#else
    (void)gamedir;
#endif
    for (size_t i = 0; i < 4; i++) n += t[i] ? t[i]->n : nx[i];
    g_funcs = malloc(n * sizeof *g_funcs);
    for (int i = 0; i < 4; i++) if (nx[i]) { memcpy(g_funcs + g_nfuncs, xf[i], nx[i] * sizeof *g_funcs); g_nfuncs += nx[i]; free(xf[i]); }
    for (size_t i = 0; i < 4; i++) if (t[i]) { memcpy(g_funcs + g_nfuncs, t[i]->funcs, t[i]->n * sizeof *g_funcs); g_nfuncs += t[i]->n; }
    qsort(g_funcs, g_nfuncs, sizeof *g_funcs, fe_cmp);
}

/* ---------- memória ---------- */

/* Páginas de 64 KB (a granularidade do VirtualAlloc do Windows) entre
   HEAP_BASE e HEAP_END, com primeiro-encaixe e devolução de verdade. */
#define PG_SHIFT 16
#define PG_N ((HEAP_END - HEAP_BASE) >> PG_SHIFT)
static uint8_t pg_used[PG_N];
static uint8_t pg_owner[PG_N]; /* diagnóstico: 1 fatia, 2 bloco grande, 3 VirtualAlloc */
static uint32_t pg_gen[PG_N];   /* quantas vezes a região foi entregue */
static uint32_t pg_len[PG_N]; /* em páginas, no índice inicial de cada região */
static uint32_t pg_ra[PG_N][3]; /* quem pediu cada região (retornos na pilha), para rt_heap_report */
static uint32_t cls_live[16];   /* blocos pequenos em uso, por classe */
static void who_asked(uint32_t ra[3]);
static uint32_t pg_hint, pg_inuse, pg_peak;
static pthread_mutex_t heap_mu = PTHREAD_MUTEX_INITIALIZER;

/* ---- memória devolvida (quarentena) ----
   Regiões devolvidas ficam um tempo de quarentena antes de voltar ao uso. No
   Windows o espaço liberado raramente é reaproveitado na hora; aqui era, e um
   acesso tardio do jogo a um bloco grande já liberado zerava objetos novos
   colocados nas mesmas páginas (ex.: texturas do Direct3D, sons do FMOD). As
   mais novas guardam o conteúdo; das mais antigas só o endereço fica reservado
   (a memória volta para o sistema). */
#define PQ_N 8192
#define PQ_HOT_PAGES 2048u  /* 128 MB com o conteúdo */
#define PQ_MAX_PAGES 6144u  /* 384 MB de endereços */
static uint32_t pq_st[PQ_N], pq_head, pq_count, pq_pages, pq_hot, pq_hot_pages;   /* as pq_hot mais novas ainda têm conteúdo */
static void pg_trap(uint32_t a, uint32_t len, int on);
static void pg_release_locked(uint32_t st) {
    uint32_t n = pg_len[st];
    memset(pg_used + st, 0, n);
    pg_len[st] = 0;
    pg_inuse -= n;
    if (st < pg_hint) pg_hint = st;
}
static void pq_cool_locked(void) {      /* a mais velha com conteúdo perde o conteúdo */
    uint32_t o = pq_st[(pq_head + PQ_N - pq_hot) % PQ_N];
    pq_hot--; pq_hot_pages -= pg_len[o];
    madvise(M + HEAP_BASE + ((size_t)o << PG_SHIFT), (size_t)pg_len[o] << PG_SHIFT, MADV_DONTNEED);
}
static void pq_drop_locked(void) {      /* a mais velha volta ao uso */
    uint32_t o = pq_st[(pq_head + PQ_N - pq_count) % PQ_N];
    if (pq_hot == pq_count) { pq_hot--; pq_hot_pages -= pg_len[o]; }
    pq_count--; pq_pages -= pg_len[o];
    pg_trap(HEAP_BASE + (o << PG_SHIFT), pg_len[o] << PG_SHIFT, 0);
    pg_release_locked(o);
}

/* ---- páginas de 2 MB ----
   O processador guarda poucos milhares de traduções de endereço; com páginas de
   4 KB, dados espalhados por centenas de MB passam o tempo todo refazendo essa
   conta. Onde o jogo mais lê, pedimos páginas de 2 MB. Se o sistema não tiver
   ou não aceitar, ficam as normais. */
#define HUGE_SHIFT 21
void rt_huge(void *p, size_t n) {
#ifdef MADV_HUGEPAGE
    static int off = -1;
    if (off < 0) off = getenv("ATV_NO_HUGE") != NULL;
    const uintptr_t m = ((uintptr_t)1 << HUGE_SHIFT) - 1, a = ((uintptr_t)p + m) & ~m, e = ((uintptr_t)p + n) & ~m;
    if (!off && e > a) madvise((void *)a, e - a, MADV_HUGEPAGE);
#endif
}

/* n regiões seguidas a partir de um múltiplo de "al" (potência de 2); 0 = não há */
static uint32_t pg_find_locked(uint32_t n, uint32_t al) {
    for (uint32_t st = 0; st + n <= PG_N; st += al) {
        uint32_t k = 0;
        while (k < n && !pg_used[st + k]) k++;
        if (k < n) continue;
        memset(pg_used + st, 1, n);
        pg_len[st] = n;
        pg_inuse += n; if (pg_inuse > pg_peak) pg_peak = pg_inuse;
        return HEAP_BASE + (st << PG_SHIFT);
    }
    return 0;
}
static uint32_t pg_alloc_locked(uint32_t size) {
    uint32_t n = (size + (1u << PG_SHIFT) - 1) >> PG_SHIFT;
    if (!n) n = 1;
    for (int pass = 0; pass < 2; pass++) {
        uint32_t i = pass ? 0 : pg_hint, end = pass ? pg_hint : PG_N, run = 0;
        for (; i < end; i++) {
            if (pg_used[i]) { run = 0; continue; }
            if (++run == n) {
                uint32_t st = i + 1 - n;
                memset(pg_used + st, 1, n);
                pg_len[st] = n;
                pg_hint = st + n;
                pg_inuse += n; if (pg_inuse > pg_peak) pg_peak = pg_inuse;
                return HEAP_BASE + (st << PG_SHIFT);
            }
        }
    }
    if (pq_count) { while (pq_count) pq_drop_locked(); return pg_alloc_locked(size); }
    fprintf(stderr, "sem memória do convidado (pedido %u KB, em uso %u MB, pico %u MB)\n",
            size >> 10, pg_inuse >> 4, pg_peak >> 4);
    exit(3);
}
uint32_t rt_valloc(uint32_t size) {
    pthread_mutex_lock(&heap_mu);
    uint32_t a = pg_alloc_locked(size);
    pg_owner[(a - HEAP_BASE) >> PG_SHIFT] = 3; pg_gen[(a - HEAP_BASE) >> PG_SHIFT]++;
    who_asked(pg_ra[(a - HEAP_BASE) >> PG_SHIFT]);
    pthread_mutex_unlock(&heap_mu);
    rt_huge(M + a, size);
    memset(M + a, 0, (size_t)pg_len[(a - HEAP_BASE) >> PG_SHIFT] << PG_SHIFT);
    return a;
}
static uint32_t vf_n, vf_pages;          /* regiões devolvidas desde o último resumo */
void rt_vfree(uint32_t a) {
    if (a < HEAP_BASE || a >= HEAP_END || (a & ((1u << PG_SHIFT) - 1))) return;
    uint32_t st = (a - HEAP_BASE) >> PG_SHIFT;
    pthread_mutex_lock(&heap_mu);
    uint32_t n = pg_len[st];
    if (n && pg_used[st] == 1) {
        vf_n++; vf_pages += n;
        pg_used[st] = 2; /* em quarentena: ainda ocupada, não libera de novo */
        while (pq_count == PQ_N || (pq_count && pq_pages + n > PQ_MAX_PAGES)) pq_drop_locked();
        while (pq_hot && pq_hot_pages + n > PQ_HOT_PAGES) pq_cool_locked();
        pq_st[pq_head] = st; pq_head = (pq_head + 1) % PQ_N; pq_count++; pq_pages += n; pq_hot++; pq_hot_pages += n;
        pg_trap(a, n << PG_SHIFT, 1);
    }
    pthread_mutex_unlock(&heap_mu);
}

/* ---- quem escreve em memória já devolvida? ----
   Enquanto um bloco de 32 KB ou mais está na quarentena (os objetos do som
   zerados estavam sempre no lugar de um desses), as páginas dele ficam
   só para leitura. Uma escrita tardia cai em rt_page_trap (chamado pelo
   tratador de falhas do diag): anota quem foi e quem tinha devolvido, solta as
   páginas e a escrita segue, sem prejuízo, porque o bloco ainda está parado. É
   assim que se acha quem zera os objetos do som. No máximo 512 proteções a cada
   0,25 s, para um pico de liberações não custar quadro. */
#define TRAP_CLS 15   /* 2^15 = 32 KB */
static _Atomic unsigned trap_n;
static uint8_t trap_map[((HEAP_END - HEAP_BASE) >> 12) / 8];   /* 1 bit por página de 4 KB protegida */
static int trap_ok = -1, trap_live;
static void trap_bits(uint32_t p, uint32_t n, int on) {
    for (uint32_t i = p; i < p + n; i++) if (on) __atomic_fetch_or(&trap_map[i >> 3], 1u << (i & 7), __ATOMIC_RELAXED);
                                         else __atomic_fetch_and(&trap_map[i >> 3], (uint8_t)~(1u << (i & 7)), __ATOMIC_RELAXED);
}
static int trap_on(uint32_t p) { return __atomic_load_n(&trap_map[p >> 3], __ATOMIC_RELAXED) >> (p & 7) & 1; }
static void pg_trap(uint32_t a, uint32_t len, int on) {
    if (trap_ok < 0) trap_ok = sysconf(_SC_PAGESIZE) == 4096 && !getenv("ATV_NO_PGTRAP");
    if (!trap_ok || !M || a < HEAP_BASE || a >= HEAP_END) return;
    uint32_t p = (a - HEAP_BASE) >> 12, n = len >> 12;
    if (on) {
        static uint64_t t0; static unsigned used;
        uint64_t t = rt_mono_ns();
        if (t - t0 > 250000000u) { t0 = t; used = 0; }
        if (used >= 512 || trap_live >= 6000) return;     /* cada proteção divide o mapa de memória; o sistema aceita 65 mil pedaços */
        used++; trap_live++;
        trap_bits(p, n, 1);
        mprotect(M + a, len, PROT_READ);
    } else {
        int any = 0; for (uint32_t i = p; i < p + n && !any; i++) any = trap_on(i);
        if (!any) return;                                 /* nunca protegido, ou já solto por inteiro */
        mprotect(M + a, len, PROT_READ | PROT_WRITE);
        trap_bits(p, n, 0); if (trap_live) trap_live--;
    }
}
/* o sistema também não escreve nessas páginas: solta antes de um fread */
void rt_page_open(uint32_t a, uint32_t len) {
    if (a < HEAP_BASE || a >= HEAP_END || len > HEAP_END - a) return;
    for (uint32_t p = (a - HEAP_BASE) >> 12, e = (a - HEAP_BASE + len + 4095) >> 12; p < e; p++)
        if (trap_on(p)) { mprotect(M + HEAP_BASE + ((size_t)p << 12), 4096, PROT_READ | PROT_WRITE); trap_bits(p, 1, 0); }
}
int rt_xl_describe(uintptr_t pc, char *out, size_t n) __attribute__((weak));
void rt_stack_brief(uint32_t esp, char *out, size_t n);
int rt_page_trap(void *addr, uint64_t pc, uint64_t lr, const uint64_t *x) {
    uint64_t g = (uint64_t)((uint8_t *)addr - M);
    if (!M || g < HEAP_BASE || g >= HEAP_END) return 0;
    uint32_t a = (uint32_t)g, p = (a - HEAP_BASE) >> 12;
    static _Atomic unsigned races;
    if (!trap_on(p)) return races++ < 100000 && mprotect(M + (a & ~4095u), 4096, PROT_READ | PROT_WRITE) == 0;   /* outra thread acabou de soltar */
    mprotect(M + (a & ~4095u), 4096, PROT_READ | PROT_WRITE);
    trap_bits(p, 1, 0);
    unsigned k = trap_n++;
    if (k < 40 || (k & (k - 1)) == 0) {
        char st[128], who[256], fn[160]; st[0] = who[0] = fn[0] = 0;
        uint32_t start = a & ~4095u;
        if (rt_xl_describe) rt_xl_describe((uintptr_t)pc, fn, sizeof fn);
        CPU *c = rt_cur_cpu();
        if (fn[0] && x) rt_stack_brief((uint32_t)x[27], st, sizeof st);      /* esp do jogo fica em w27 */
        else if (c) {   /* cópia feita pelo runtime a pedido do jogo: o retorno está no topo da pilha */
            int k0 = snprintf(st, sizeof st, " [%08x]", RD32(c->esp));
            rt_stack_brief(c->esp, st + k0, sizeof st - (size_t)k0);
        }
        for (int i = 0; i < 16 && !rt_free_who(start + 8, who, sizeof who) && !rt_free_who(start + 16, who, sizeof who); i++) start -= 4096;
        diag("memória", "escrita em memória já devolvida: 0x%08x, de %s (host %llx, volta %llx) | pilha:%s%s | vez %u", a, fn[0] ? fn : "runtime",
             (unsigned long long)pc, (unsigned long long)lr, st, who, k + 1);
    }
    return 1;
}

void rt_heap_brief(char *out, size_t n) {
    pthread_mutex_lock(&heap_mu);
    snprintf(out, n, "em uso %u MB (pico %u), devolvidos desde o último aviso: %u blocos grandes, %u MB; escritas tardias até agora: %u",
             (pg_inuse - pq_pages) >> 4, pg_peak >> 4, vf_n, vf_pages >> 4, trap_n);
    vf_n = vf_pages = 0;
    pthread_mutex_unlock(&heap_mu);
}

/* Blocos pequenos (até 32 KB): classes de potência de 2 tiradas de fatias. As
   de até 16 KB saem de fatias de 2 MB só delas, que nunca são devolvidas: ficam
   juntas (página grande) e nunca no endereço de um bloco grande já liberado,
   que alguém ainda possa escrever. As de 32 KB usam fatias de 64 KB. Blocos grandes: páginas próprias, devolvidas no free. Cabeçalho de
   8 bytes antes do ponteiro: [classe][tamanho]; classe 0xFF = bloco grande.
   Liberação tolerante, como o heap do Windows na prática: o elo da lista livre
   fica no cabeçalho (não apaga o vtable de um objeto recém-liberado), blocos
   pequenos passam por uma quarentena antes de serem reaproveitados e liberar
   duas vezes é ignorado. */
#define BIG 0xFFu
static uint32_t freelist[16];
static struct { uint32_t cur, end; } slab[2];   /* 0: até 16 KB; 1: 32 KB */
static void slab_new_locked(int k) {
    uint32_t n = k ? 0 : 1u << HUGE_SHIFT, a = n ? pg_find_locked(n >> PG_SHIFT, n >> PG_SHIFT) : 0;
    if (a) rt_huge(M + a, n);
    else a = pg_alloc_locked(n = 1u << PG_SHIFT);
    slab[k].cur = a; slab[k].end = a + n;
    pg_owner[(a - HEAP_BASE) >> PG_SHIFT] = 1; pg_gen[(a - HEAP_BASE) >> PG_SHIFT]++;
}
uint32_t rt_malloc(uint32_t size) {
    if (size == 0) size = 1;
    if (size + 8 > (1u << 15)) {
        pthread_mutex_lock(&heap_mu);
        uint32_t base = pg_alloc_locked(size + 16);
        pg_owner[(base - HEAP_BASE) >> PG_SHIFT] = 2; pg_gen[(base - HEAP_BASE) >> PG_SHIFT]++;
        who_asked(pg_ra[(base - HEAP_BASE) >> PG_SHIFT]);
        pthread_mutex_unlock(&heap_mu);
        rt_huge(M + base, size + 16);
        WR32(base + 8, BIG); WR32(base + 12, size);
        return base + 16;
    }
    int cls = 4;
    while ((1u << cls) < size + 8) cls++;
    pthread_mutex_lock(&heap_mu);
    uint32_t blk = freelist[cls];
    if (blk) freelist[cls] = RD32(blk + 4);
    else {
        uint32_t sz = 1u << cls; int k = cls == 15;
        if (slab[k].end - slab[k].cur < sz) slab_new_locked(k);
        blk = slab[k].cur; slab[k].cur += sz;
    }
    cls_live[cls]++;
    pthread_mutex_unlock(&heap_mu);
    WR32(blk, (uint32_t)cls);
    WR32(blk + 4, size);
    return blk + 8;
}
#define QUAR 4096
static uint32_t quar[QUAR], quar_pos;
/* os de 32 KB têm fila própria: são os que recebem escrita tardia, e na fila
   comum os blocos pequenos os empurravam de volta ao uso em pouco tempo */
#define QUAR_BIG 512   /* 16 MB */
static uint32_t quar_b[QUAR_BIG], quar_b_pos;
void rt_free(uint32_t p) {
    if (!p) return;
    uint32_t blk = p - 8, cls = RD32(blk);
    if (cls == BIG) { WR32(blk, BIG | 0x100); rt_vfree(p - 16); return; }
    if (cls < 4 || cls > 15) return; /* já liberado (cls | 0x100) ou não é nosso */
    pthread_mutex_lock(&heap_mu);
    WR32(blk, cls | 0x100); cls_live[cls]--;
    uint32_t old;
    if (cls >= TRAP_CLS) {
        old = quar_b[quar_b_pos]; quar_b[quar_b_pos] = blk; quar_b_pos = (quar_b_pos + 1) % QUAR_BIG;
        pg_trap(blk, 1u << cls, 1);
    } else { old = quar[quar_pos]; quar[quar_pos] = blk; quar_pos = (quar_pos + 1) % QUAR; }
    if (old) {
        uint32_t oc = RD32(old) & 0xFF;
        if (oc >= TRAP_CLS) pg_trap(old, 1u << oc, 0);
        WR32(old + 4, freelist[oc]);
        freelist[oc] = old;
    }
    pthread_mutex_unlock(&heap_mu);
}
/* A memória em uso crescia uns 43 MB a cada corrida (teste de 23/12) e o total
   não dizia de quem. Uma vez por corrida: quanto há em blocos pequenos, em
   blocos grandes e em VirtualAlloc, e quem pediu os maiores grupos de regiões. */
static int is_ret(uint32_t v) {
    return ((v >= 0x401000u && v < 0x7e6000u) || (v >= 0x03001000u && v < 0x030b0000u) || (v >= 0x03201000u && v < 0x03225000u))
        && (RD8(v - 5) == 0xE8 || RD8(v - 6) == 0xFF || RD8(v - 3) == 0xFF || RD8(v - 2) == 0xFF);
}
static void who_asked(uint32_t ra[3]) {
    CPU *c = rt_cur_cpu();
    int k = 0;
    if (c) for (int i = 0; i < 64 && k < 3; i++) { uint32_t v = RD32(c->esp + 4 * i); if (is_ret(v)) ra[k++] = v; }
    while (k < 3) ra[k++] = 0;
}
void rt_heap_report(char *out, size_t n) {
    static struct { uint32_t ra[3], pages, count; } g[512];
    uint32_t ng = 0, own[4] = {0}; uint64_t small = 0;
    pthread_mutex_lock(&heap_mu);
    for (uint32_t i = 0; i < PG_N; i += pg_len[i] ? pg_len[i] : 1) {
        if (!pg_len[i] || pg_used[i] != 1) continue;
        own[pg_owner[i] & 3] += pg_len[i];
        if (pg_owner[i] < 2) continue;
        uint32_t j = 0;
        while (j < ng && memcmp(g[j].ra, pg_ra[i], 12)) j++;
        if (j == ng) { if (ng == 512) continue; memcpy(g[ng].ra, pg_ra[i], 12); g[ng].pages = g[ng].count = 0; ng++; }
        g[j].pages += pg_len[i]; g[j].count++;
    }
    for (int k = 4; k < 16; k++) small += (uint64_t)cls_live[k] << k;
    pthread_mutex_unlock(&heap_mu);
    size_t o = (size_t)snprintf(out, n, "pequenos %u MB em %u MB de fatias, grandes %u MB, VirtualAlloc %u MB | quem mais pediu:",
                                (unsigned)(small >> 20), own[1] >> 4, own[2] >> 4, own[3] >> 4);
    for (int t = 0; t < 10 && o + 64 < n; t++) {
        uint32_t b = 0;
        for (uint32_t j = 1; j < ng; j++) if (g[j].pages > g[b].pages) b = j;
        if (!ng || !g[b].pages) break;
        o += (size_t)snprintf(out + o, n - o, " %.1f MB x%u %x<%x<%x", g[b].pages / 16.0, g[b].count, g[b].ra[0], g[b].ra[1], g[b].ra[2]);
        g[b].pages = 0;
    }
}
uint32_t rt_msize(uint32_t p) { return p ? RD32(p - 4) : 0; }
uint32_t rt_realloc(uint32_t p, uint32_t size) {
    if (!p) return rt_malloc(size);
    uint32_t old = rt_msize(p);
    uint32_t n = rt_malloc(size);
    memcpy(M + n, M + p, old < size ? old : size);
    rt_free(p);
    return n;
}

/* ---------- despacho ---------- */

/* cache direto das chamadas indiretas (vtables, ponteiros de função): cada
   vaga guarda endereço<<32 | índice+1 num único uint64, lido/gravado de forma
   atômica, então threads diferentes nunca veem uma vaga pela metade */
#define FCACHE_BITS 15
static uint64_t fcache[1u << FCACHE_BITS];
static GuestFn find_func_slow(uint32_t a, unsigned *idx);
static inline GuestFn find_func(uint32_t a) {
    uint32_t h = ((a >> 2) ^ (a >> 15)) & ((1u << FCACHE_BITS) - 1);
    uint64_t v = __atomic_load_n(&fcache[h], __ATOMIC_RELAXED);
    if ((uint32_t)(v >> 32) == a && (uint32_t)v) return g_funcs[(uint32_t)v - 1].fn;
    unsigned idx;
    GuestFn f = find_func_slow(a, &idx);
    if (f) __atomic_store_n(&fcache[h], ((uint64_t)a << 32) | (idx + 1), __ATOMIC_RELAXED);
    return f;
}
static GuestFn find_func_slow(uint32_t a, unsigned *idx) {
    unsigned lo = 0, hi = g_nfuncs;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (g_funcs[mid].addr < a) lo = mid + 1; else hi = mid;
    }
    if (lo < g_nfuncs && g_funcs[lo].addr == a) { *idx = lo; return g_funcs[lo].fn; }
    return NULL;
}

/* Contas de espera da thread que desenha (a que chama Present): quanto do
   quadro ela passa parada em travas, no FMOD, em esperas e em Sleep. Vai para
   o diag.log a cada 5 s ("[espera]"). */
uint64_t rt_wait_ns[RT_WAIT_N];
static uint64_t clock_mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
#ifdef __aarch64__
/* O jogo e o FMOD perguntam a hora milhares de vezes por quadro. Em vez de
   ir ao sistema a cada vez, lê o contador do processador e soma a uma hora de
   referência, renovada a cada 0,25 s (e depois de o celular dormir, quando o
   contador anda e o relógio não). clk_seq fica ímpar durante a troca. */
static uint64_t clk_cnt, clk_ns; static uint32_t clk_seq; static uint64_t clk_mult, clk_span;
static inline uint64_t cntvct(void) { uint64_t v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v; }
static __attribute__((noinline)) uint64_t clk_renew(void) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    if (pthread_mutex_trylock(&mu)) return clock_mono();
    uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f));
    if (f < 1000000u || f > 4000000000ull) { pthread_mutex_unlock(&mu); return clock_mono(); }
    uint64_t mult = (1000000000ull << 32) / f, n = 0, v = 0, gap = ~0ull;
    for (int i = 0; i < 8 && gap > f / 200000; i++) {   /* a thread pode ser interrompida entre as duas leituras: fica com o par mais justo */
        uint64_t v0 = cntvct(), t = clock_mono(), v1 = cntvct();
        if (v1 - v0 < gap) { gap = v1 - v0; n = t; v = v0 + gap / 2; }
    }
    uint64_t d = v - clk_cnt;
    if (clk_mult && d < f) {   /* não deixa a hora voltar por causa do arredondamento */
        uint64_t p = clk_ns + ((d * clk_mult) >> 32);
        if (p > n && p - n < 1000000u) n = p;
    }
    __atomic_store_n(&clk_seq, clk_seq + 1, __ATOMIC_RELAXED); __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&clk_cnt, v, __ATOMIC_RELAXED); __atomic_store_n(&clk_ns, n, __ATOMIC_RELAXED);
    __atomic_store_n(&clk_mult, mult, __ATOMIC_RELAXED); __atomic_store_n(&clk_span, f / 4, __ATOMIC_RELAXED);
    __atomic_store_n(&clk_seq, clk_seq + 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&mu);
    return n;
}
uint64_t rt_mono_ns(void) {
    uint32_t s = __atomic_load_n(&clk_seq, __ATOMIC_ACQUIRE);
    uint64_t c = __atomic_load_n(&clk_cnt, __ATOMIC_RELAXED), n = __atomic_load_n(&clk_ns, __ATOMIC_RELAXED);
    uint64_t m = __atomic_load_n(&clk_mult, __ATOMIC_RELAXED), sp = __atomic_load_n(&clk_span, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint64_t d = cntvct() - c;
    if (__builtin_expect((s & 1) || s != __atomic_load_n(&clk_seq, __ATOMIC_RELAXED) || d >= sp, 0)) return clk_renew();
    return n + ((d * m) >> 32);
}
#else
uint64_t rt_mono_ns(void) { return clock_mono(); }
#endif
static pthread_mutex_t fmod_mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static int g_fmod_nolock = -1;
static int fmod_lock(void) {
    if (pthread_mutex_trylock(&fmod_mu) == 0) return 1;
    struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_nsec += 250000000; if (dl.tv_nsec >= 1000000000) { dl.tv_sec++; dl.tv_nsec -= 1000000000; }
    if (pthread_mutex_timedlock(&fmod_mu, &dl) == 0) return 1;
    static int n; if (n++ < 20) diag("som", "trava do FMOD demorou mais de 250 ms; chamada segue sem ela");
    return 0;
}

/* Possíveis endereços de retorno na pilha (jogo e FMOD), para saber quem
   chamou quando algo falha lá dentro: até 10, procurando em 2 KB. */
void rt_stack_brief(uint32_t esp, char *out, size_t n) {
    size_t o = 0; int found = 0;
    out[0] = 0;
    for (int i = 1; i < 512 && found < 10 && o + 16 < n; i++) {
        uint32_t v = RD32(esp + 4 * i);
        if ((v >= 0x401000u && v < 0x7e6000u) || (v >= 0x9d3000u && v < 0xa1a000u) ||
            (v >= 0x03001000u && v < 0x030b0000u) || (v >= 0x03201000u && v < 0x03225000u)) {
            uint8_t b5 = RD8(v - 5), b6 = RD8(v - 6), b3 = RD8(v - 3), b2 = RD8(v - 2);
            /* só conta se o byte antes parece uma instrução call */
            if (b5 == 0xE8 || b6 == 0xFF || b3 == 0xFF || b2 == 0xFF) {
                o += (size_t)snprintf(out + o, n - o, " %08x", v);
                found++;
            }
        }
    }
}

/* Rastreador de "quem apagou": cada free feito de dentro do FMOD guarda numa
   tabela (por endereço) a thread, o quadro e os retornos na pilha. Quando um
   objeto do FMOD apagado é usado (SAFE, grupo de canais morto, falha), o diag
   mostra quem apagou, para a correção ir na causa. Só frees chamados do FMOD
   (o resto do jogo não paga nada); a varredura da pilha é curta (64 palavras). */
#define FW_N (1u << 15)
typedef struct { uint32_t p, tid, ra[5]; uint32_t ms; } FreeWho;
static FreeWho fw_tab[FW_N];
static uint32_t fw_hash(uint32_t p) { return ((p >> 3) * 0x9E3779B1u) >> 17; }
void rt_free_note(CPU *c, uint32_t p) {
    if (!p) return;
    uint32_t ra0 = RD32(c->esp);
    if ((ra0 < 0x03000000u || ra0 >= 0x03300000u) && RD32(p - 4) < 4000) return;   /* do jogo, só blocos grandes */
    static int off = -1;
    if (__builtin_expect(off < 0, 0)) off = getenv("ATV_NO_FREEWHO") != NULL;
    if (off) return;
    FreeWho w = { p, (uint32_t)c->thread_id, { ra0, 0, 0, 0, 0 }, (uint32_t)(rt_mono_ns() / 1000000u) };
    int k = 1;
    for (int i = 1; i < 64 && k < 5; i++) {
        uint32_t v = RD32(c->esp + 4 * i);
        if ((v >= 0x401000u && v < 0x7e6000u) || (v >= 0x03001000u && v < 0x030b0000u) || (v >= 0x03201000u && v < 0x03225000u)) {
            uint8_t b5 = RD8(v - 5), b6 = RD8(v - 6), b3 = RD8(v - 3), b2 = RD8(v - 2);
            if (b5 == 0xE8 || b6 == 0xFF || b3 == 0xFF || b2 == 0xFF) w.ra[k++] = v;
        }
    }
    fw_tab[fw_hash(p)] = w;   /* corrida entre threads aqui só perde um registro */
}
/* Procura o free do bloco que contém addr (objeto no começo ou até 64 bytes
   depois do início do bloco). Devolve 1 e escreve o texto se achar. */
int rt_free_who(uint32_t addr, char *out, size_t n) {
    out[0] = 0;
    if (addr < 0x10000u) return 0;
    for (uint32_t d = 0; d <= 64; d += 4) {
        const FreeWho *w = &fw_tab[fw_hash(addr - d)];
        if (w->p != addr - d) continue;
        uint32_t now = (uint32_t)(rt_mono_ns() / 1000000u);
        snprintf(out, n, " | apagado pela thread %u há %u ms (bloco 0x%08x) via %08x %08x %08x %08x %08x",
                 w->tid, now - w->ms, w->p, w->ra[0], w->ra[1], w->ra[2], w->ra[3], w->ra[4]);
        return 1;
    }
    return 0;
}

int g_trace_calls;
/* topo da pilha x87 longe do meio da faixa (valores deixados na pilha ou
   tirados a mais): traz de volta, com os 8 registradores juntos */
static __attribute__((noinline, cold)) void fpu_recenter(CPU *c) {
    double v[8];
    static _Atomic unsigned n; unsigned k = n++;
    if (k < 5 || (k & (k - 1)) == 0) diag("fpu", "topo da pilha x87 em %u (thread %d); recolocado no meio, vez %u", c->top, c->thread_id, k + 1);
    if (c->top <= sizeof c->st / sizeof *c->st - 8) memcpy(v, &c->st[c->top], sizeof v); else memset(v, 0, sizeof v);
    memcpy(&c->st[FPU_TOP0], v, sizeof v);
    c->top = FPU_TOP0;
}
/* tudo o que não é uma importação nem uma função comum do jogo */
static __attribute__((noinline)) void rt_call_slow(CPU *c, uint32_t t) {
    if (__builtin_expect(c->top - 24u > 80u, 0)) fpu_recenter(c);
    if (__builtin_expect(g_fmod_nolock < 0, 0)) g_fmod_nolock = getenv("ATV_FMOD_NOLOCK") != NULL;
    if (g_trace_calls) fprintf(stderr, "[call] %08x esp=%08x\n", t, c->esp);
    if (t >= THUNK_BASE && t < THUNK_BASE + 4 * MAX_IMPORTS) {
        imp_dispatch(c, (t - THUNK_BASE) / 4);
        return;
    }
    if (t >= CALLBACK_BASE && t < CALLBACK_BASE + 0x1000) {
        rt_callback_return(c, t);
        return;
    }
    int fmod_locked = 0; uint64_t fmod_t0 = 0;
    if (t >= 0x03000000u && t < 0x03300000u && !g_fmod_nolock) {
        /* O jogo chama o FMOD de duas threads (principal e a de áudio) sem
           trava própria. No PC isso quase nunca colide; no celular a lista de
           grupos de canais do FMOD ficava corrompida e a thread principal
           girava para sempre. Serializa as chamadas jogo -> FMOD. Se a trava
           demorar (algum retorno de chamada do FMOD esperando outra thread),
           segue sem ela em vez de travar. */
        uint32_t ra = RD32(c->esp);
        if (ra >= 0x00400000u && ra < 0x00c00000u) {
            fmod_t0 = c->wait_main ? rt_mono_ns() : 0;
            fmod_locked = __builtin_expect(pthread_mutex_trylock(&fmod_mu) == 0, 1);
            if (!fmod_locked) {
                fmod_locked = fmod_lock();
                if (fmod_t0) { uint64_t t1 = rt_mono_ns(); RT_WAIT_ADD(RT_W_FMODLOCK, t1 - fmod_t0); fmod_t0 = t1; }
            }
        }
    }
    GuestFn f = find_func(t);
    if (!f && RD8(t) == 0xFF && RD8(t + 1) == 0x25) {
        /* thunk "jmp dword ptr [IAT]" que a análise não listou como função */
        rt_call(c, RD32(RD32(t + 2)));
        return;
    }
    if (!f) {
        /* Pontos do mixer do FMOD que podem achar um efeito de som já apagado
           por outra thread (objeto zerado). Em vez de fechar o jogo, a chamada
           volta com erro e o FMOD pula esse efeito neste bloco de áudio
           (no máximo um trecho de som mudo). ret, bytes de argumentos, eax. */
        static const uint32_t SAFE[][3] = {
            { 0x030482d5u, 24, 0x24u },   /* DSP: leitura das entradas (vtbl[1]) */
            { 0x032085f1u, 8, 0x24u },    /* eventos: lista de instâncias com item já apagado (saída da Garagem) */
            /* 0.44: mesma lista de instâncias, mais adiante: o FMOD vai parar a
               instância mais antiga para reaproveitar (EventI vtbl[2], stdcall
               2 args) e ela já foi apagada. Volta com erro: só esse som não toca. */
            { 0x0320886eu, 8, 0x24u },
            /* 0.44: ChannelGroupI::release soltando o DSP do grupo (vtbl[5],
               thiscall 1 arg) que já tinha sido apagado (objeto zerado). O
               retorno é ignorado pelo FMOD; pular é o mesmo que já estar solto. */
            { 0x03009b0du, 4, 0u },
            { 0x03009b1eu, 4, 0u },
            /* 0.50: fmod_event percorrendo os sons de um evento (F_3213f30,
               vtbl[37]) com um deles já apagado. 0x36 é o que o próprio FMOD
               devolve quando a vaga está vazia, e quem chamou já trata. */
            { 0x03214235u, 4, 0x36u },
        };
        uint32_t ra = RD32(c->esp), args = 0, res = 0; int safe = 0;
        for (unsigned i = 0; i < sizeof SAFE / sizeof SAFE[0]; i++) if (SAFE[i][0] == ra) { safe = 1; args = SAFE[i][1]; res = SAFE[i][2]; }
        if (!safe && ra >= 0x03000000u && ra < 0x03300000u) {
            /* os outros pontos do FMOD com a mesma forma (tabela em ordem) */
            int lo = 0, hi = (int)(sizeof FMOD_SAFE / sizeof FMOD_SAFE[0]);
            while (lo < hi) { int m = (lo + hi) / 2; if (FMOD_SAFE[m].ra < ra) lo = m + 1; else hi = m; }
            if (lo < (int)(sizeof FMOD_SAFE / sizeof FMOD_SAFE[0]) && FMOD_SAFE[lo].ra == ra) { safe = 1; args = FMOD_SAFE[lo].args; res = FMOD_SAFE[lo].eax; }
        }
        if (safe) {
            static _Atomic unsigned nsafe;
            unsigned k = nsafe++;
            if (k < 5 || (k & (k - 1)) == 0)
            {
                char st[160]; rt_stack_brief(c->esp, st, sizeof st);
                char w1[200], w2[200], hd[200];
                void rt_heap_describe(uint32_t a, char *out, size_t n);
                rt_heap_describe(c->ecx, hd, sizeof hd);
                rt_free_who(c->ecx, w1, sizeof w1); rt_free_who(RD32(c->esp + 4), w2, sizeof w2);
                diag("som", "efeito de som já apagado no mixer (alvo 0x%08x, ret 0x%08x, objeto 0x%08x, [esp+4] 0x%08x, thread %d); pulado, vez %u | pilha:%s%s%s | heap: %s",
                     t, ra, c->ecx, RD32(c->esp + 4), c->thread_id, k + 1, st, w1, w2, hd);
            }
            c->esp += 4 + args;
            c->eax = res;
            return;
        }
        fprintf(stderr, "[rt] sem função no endereço 0x%08x (esp=0x%08x, ret=0x%08x)\n",
                t, c->esp, RD32(c->esp));
        fprintf(stderr, "[rt] eax=%08x ecx=%08x edx=%08x ebx=%08x esi=%08x edi=%08x\n", c->eax, c->ecx, c->edx, c->ebx, c->esi, c->edi);
        {
            char st[160]; rt_stack_brief(c->esp, st, sizeof st);
            fprintf(stderr, "[rt] pilha:%s\n", st);
            diag("falha", "sem função no endereço 0x%08x (ret=0x%08x) | pilha:%s", t, RD32(c->esp), st);
        }
        {   /* chamada virtual: objeto em [esp+4] ou ecx; mostra a vtable */
            uint32_t o1 = RD32(c->esp + 4), o2 = c->ecx;
            uint32_t objs[2] = { o1, o2 };
            for (int k = 0; k < 2; k++) {
                uint32_t o = objs[k];
                if (o < 0x10000 || o >= 0xF0000000u) continue;
                { char w[200]; if (rt_free_who(o, w, sizeof w)) diag("falha", "  objeto 0x%08x%s", o, w); }
                uint32_t vt = RD32(o);
                diag("falha", "  objeto %s 0x%08x: vtable 0x%08x [%08x %08x %08x %08x] campos %08x %08x %08x",
                     k ? "ecx" : "[esp+4]", o, vt,
                     vt >= 0x10000 ? RD32(vt) : 0, vt >= 0x10000 ? RD32(vt + 4) : 0, vt >= 0x10000 ? RD32(vt + 8) : 0, vt >= 0x10000 ? RD32(vt + 12) : 0,
                     RD32(o + 4), RD32(o + 8), RD32(o + 12));
            }
        }
        {
            void rt_heap_describe(uint32_t a, char *out, size_t n);
            int rt_d3d_guest_state(uint32_t g);
            char h[256]; uint32_t o1 = RD32(c->esp + 4);
            rt_heap_describe(o1, h, sizeof h);
            diag("falha", "  heap: %s; embrulho D3D: %d", h, rt_d3d_guest_state(o1));
            rt_heap_describe(c->ecx, h, sizeof h);
            diag("falha", "  heap de ecx 0x%08x: %s", c->ecx, h);
        }
        /* fecha sem rodar os destrutores (com as outras threads ainda vivas
           eles travavam em mutex já destruído) e tira o app dos recentes */
        fflush(NULL);
        {
            extern int android_quit_task(void) __attribute__((weak));
            if (android_quit_task && android_quit_task()) usleep(1500000);
        }
        _exit(4);
    }
    f(c);
    if (fmod_locked) pthread_mutex_unlock(&fmod_mu);
    if (fmod_t0) RT_WAIT_ADD(RT_W_FMODCALL, rt_mono_ns() - fmod_t0);
}

/* Porta de saída do código traduzido: milhares de vezes por quadro. Fica curta
   (sem quadro de pilha grande); o resto está em rt_call_slow. */
void rt_call(CPU *c, uint32_t t) {
    if (__builtin_expect(c->top - 24u <= 80u && !g_trace_calls, 1)) {
        if (t - THUNK_BASE < 4 * MAX_IMPORTS) { imp_dispatch(c, (t - THUNK_BASE) / 4); return; }
        if (t < 0x03000000u) { GuestFn f = find_func(t); if (f) { f(c); return; } }
    }
    rt_call_slow(c, t);
}

void rt_unimpl(CPU *c, uint32_t addr, const char *what) {
    fprintf(stderr, "[rt] instrução não suportada em 0x%08x: %s (eax=%08x esp=%08x)\n",
            addr, what, c->eax, c->esp);
    fprintf(stderr, "[rt] pilha:");
    for (int i = 0; i < 64; i++) {
        uint32_t v = RD32(c->esp + 4 * i);
        if (v >= 0x401000 && v < 0xa1a000) fprintf(stderr, " [%d]=%08x", i, v);
    }
    fprintf(stderr, "\n");
    diag("falha", "instrução não suportada em 0x%08x: %s", addr, what);
    exit(5);
}

/* Chama uma função do convidado a partir do host (callbacks, threads).
   Empilha um endereço de retorno especial e roda até ele ser alcançado. */
void rt_callback_return(CPU *c, uint32_t t) { (void)c; (void)t; }

uint32_t rt_guest_call(CPU *c, uint32_t fn, int nargs, const uint32_t *args) {
    for (int i = nargs - 1; i >= 0; i--) PUSH(c, args[i]);
    PUSH(c, CALLBACK_BASE);
    uint32_t sp_after = c->esp + 4;
    rt_call(c, fn);
    /* stdcall já removeu os argumentos; cdecl não: restaura de qualquer jeito */
    if (c->esp != sp_after + 4u * nargs) c->esp = sp_after + 4u * nargs;
    return c->eax;
}

/* ---------- carregador do PE ---------- */

static uint32_t rd32f(const uint8_t *b, uint32_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint16_t rd16f(const uint8_t *b, uint32_t o) { uint16_t v; memcpy(&v, b + o, 2); return v; }

uint32_t g_image_base, g_entry;

/* DLLs do jogo recompiladas junto com o exe. Ficam em endereços fixos
   (os mesmos passados ao recomp/gen.py com --base). */
typedef struct { const char *name; uint32_t base; const FuncTable *table; uint32_t entry, size; int loaded; } Module;
static Module mods[] = {
    { "fmodex.dll",     0x03000000u, &g_table_fmodex,     0, 0, 0 },
    { "fmod_event.dll", 0x03200000u, &g_table_fmod_event, 0, 0, 0 },
    { "binkw32.dll",    0x03300000u, &g_table_binkw32,    0, 0, 0 },
};
#define NMODS (sizeof mods / sizeof mods[0])

static Module *mod_by_name(const char *dll) {
    const char *b = strrchr(dll, '\\'); if (b) dll = b + 1;
    for (size_t i = 0; i < NMODS; i++) {
        size_t n = strlen(mods[i].name) - 4; /* sem ".dll" */
        if (mods[i].loaded && !strncasecmp(dll, mods[i].name, n) && (!dll[n] || !strcasecmp(dll + n, ".dll")))
            return &mods[i];
    }
    return NULL;
}
uint32_t rt_module_handle(const char *dll) { Module *m = mod_by_name(dll); return m ? m->base : 0; }
const char *rt_module_name(uint32_t base) {
    for (size_t i = 0; i < NMODS; i++) if (mods[i].loaded && mods[i].base == base) return mods[i].name;
    return NULL;
}
uint32_t rt_find_export(const char *dll, const char *name) {
    Module *m = mod_by_name(dll);
    if (!m) return 0;
    uint32_t b = m->base, pe = b + RD32(b + 0x3C);
    uint32_t ed = RD32(pe + 24 + 96);
    if (!ed) return 0;
    ed += b;
    uint32_t nfun = RD32(ed + 20), nnames = RD32(ed + 24);
    uint32_t funs = b + RD32(ed + 28), names = b + RD32(ed + 32), ords = b + RD32(ed + 36);
    uint32_t idx = 0xFFFFFFFFu;
    if (name[0] == '#') idx = (uint32_t)atoi(name + 1) - RD32(ed + 16);
    else for (uint32_t i = 0; i < nnames; i++)
        if (!strcmp(STR(b + RD32(names + 4 * i)), name)) { idx = RD16(ords + 2 * i); break; }
    if (idx >= nfun) return 0;
    return b + RD32(funs + 4 * idx);
}

static void load_pe(const char *path, uint32_t base) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f);
    uint32_t pe = rd32f(b, 0x3C);
    uint16_t nsec = rd16f(b, pe + 6);
    uint16_t optsz = rd16f(b, pe + 20);
    uint32_t opt = pe + 24;
    uint32_t pref = rd32f(b, opt + 28);
    if (!base) base = pref;
    g_image_base = base;
    g_entry = g_image_base + rd32f(b, opt + 16);
    uint32_t hdrsize = rd32f(b, opt + 60);
    memcpy(M + g_image_base, b, hdrsize);
    uint32_t sec = opt + optsz;
    for (int i = 0; i < nsec; i++, sec += 40) {
        uint32_t vsize = rd32f(b, sec + 8), va = rd32f(b, sec + 12);
        uint32_t rawsz = rd32f(b, sec + 16), rawptr = rd32f(b, sec + 20);
        uint32_t cp = rawsz < vsize ? rawsz : vsize;
        if (!vsize) cp = rawsz;
        memcpy(M + g_image_base + va, b + rawptr, cp);
    }
    /* realocações (DLLs fora do endereço preferido) */
    uint32_t delta = base - pref, rel = rd32f(b, opt + 96 + 5 * 8), relsz = rd32f(b, opt + 96 + 5 * 8 + 4);
    if (delta && rel) {
        for (uint32_t p = base + rel; p < base + rel + relsz;) {
            uint32_t page = RD32(p), bs = RD32(p + 4);
            if (bs < 8) break;
            for (uint32_t k = 8; k < bs; k += 2) {
                uint16_t e = RD16(p + k);
                if ((e >> 12) == 3) { uint32_t a = base + page + (e & 0xFFF); WR32(a, RD32(a) + delta); }
            }
            p += bs;
        }
    }
    WR32(base + rd32f(b, 0x3C) + 24 + 28, base);
    /* imports: cada entrada da IAT aponta para um thunk mágico */
    uint32_t imp_rva = rd32f(b, opt + 96 + 8);
    for (uint32_t d = g_image_base + imp_rva; RD32(d + 12); d += 20) {
        const char *dll = (const char *)(M + g_image_base + RD32(d + 12));
        uint32_t ilt = RD32(d) ? RD32(d) : RD32(d + 16);
        uint32_t iat = g_image_base + RD32(d + 16);
        for (uint32_t k = 0;; k++) {
            uint32_t ent = RD32(g_image_base + ilt + 4 * k);
            if (!ent) break;
            char ord[16];
            const char *name;
            if (ent & 0x80000000u) { snprintf(ord, sizeof ord, "#%u", ent & 0xFFFF); name = ord; }
            else name = (const char *)(M + g_image_base + ent + 2);
            WR32(iat + 4 * k, imp_register(dll, name));
        }
    }
    free(b);
}

/* ---------- threads e TEB ---------- */

static int next_tid = 1;
static pthread_mutex_t tid_mu = PTHREAD_MUTEX_INITIALIZER;

void rt_cpu_init(CPU *c, uint32_t stack_size) {
    memset(c, 0, sizeof *c);
    pthread_mutex_lock(&tid_mu);
    c->thread_id = next_tid++;
    pthread_mutex_unlock(&tid_mu);
    uint32_t stack = rt_valloc(stack_size);
    uint32_t teb = rt_valloc(0x1000);
    WR32(teb + 0x00, 0xFFFFFFFFu);          /* cadeia SEH vazia */
    WR32(teb + 0x04, stack + stack_size);   /* topo da pilha */
    WR32(teb + 0x08, stack);                /* limite da pilha */
    WR32(teb + 0x18, teb);                  /* ponteiro para si mesmo */
    WR32(teb + 0x24, (uint32_t)c->thread_id * 4);
    WR32(teb + 0x30, PEB_ADDR);
    WR32(teb + 0x2C, rt_valloc(0x1000));   /* array TLS */
    c->fs_base = teb;
    c->esp = stack + stack_size - 16;
    c->fcw = 0x27F; /* precisão dupla, como o CRT do MSVC */
    c->top = FPU_TOP0;
}

/* A thread terminou: pilha, TEB e array TLS voltam para o alocador, como no
   Windows (passam pela quarentena). Sem isto cada thread encerrada deixava
   mais de 1 MB preso, e o jogo cria umas 20 por corrida. */
void rt_cpu_done(CPU *c) {
    const uint32_t teb = c->fs_base;
    if (!teb) return;
    rt_vfree(RD32(teb + 0x2C)); rt_vfree(RD32(teb + 0x08)); rt_vfree(teb);
    c->fs_base = 0;
}

/* Memória do jogo: 4 GB, com 64 KB a mais em cada ponta espelhando a outra
   ponta. O código traduzido soma deslocamentos pequenos em 64 bits (sem dar a
   volta nos 4 GB); com o espelho, um ponteiro inválido perto da borda lê e
   escreve no mesmo lugar em que daria a volta. */
#define EDGE 65536u
static uint8_t *guest_map(void) {
    /* começa num múltiplo de 4 GB: o código traduzido guarda M + esp num registrador
       só, e a metade de baixo dele continua sendo o esp do jogo */
    const size_t al = (size_t)1 << 32, all = (1ull << 32) + 2 * EDGE + al;
    uint8_t *b = mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (b == MAP_FAILED) return NULL;
    uint8_t *lo = (uint8_t *)(((uintptr_t)b + EDGE + al - 1) & ~(al - 1)), *hi = lo + (1ull << 32);
    if (lo - EDGE > b) munmap(b, (size_t)(lo - EDGE - b));                       /* devolve o que sobrou nas pontas */
    if (hi + EDGE < b + all) munmap(hi + EDGE, (size_t)(b + all - (hi + EDGE)));
    /* começo e fim dos 4 GB, cada um visto dos dois lados */
    const struct { uint8_t *at; off_t off; } V[4] = { { lo, 0 }, { hi, 0 }, { hi - EDGE, EDGE }, { lo - EDGE, EDGE } };
    int fd = (int)syscall(__NR_memfd_create, "atv-borda", 0), ok = fd >= 0 && ftruncate(fd, 2 * EDGE) == 0;
    for (int i = 0; i < 4 && ok; i++)
        ok = mmap(V[i].at, EDGE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, V[i].off) != MAP_FAILED;
    if (!ok) diag("aviso", "borda da memória sem espelho");
    if (fd >= 0) close(fd);
    rt_huge(lo + 0x400000, 0x800000);                      /* programa e variáveis fixas do jogo */
    return lo;
}

#if defined(__ANDROID__) && !defined(ATV_HEADLESS)
/* No Android o SDL chama SDL_main. A pasta do jogo fica no armazenamento do
   app (Android/data/<pacote>/files/Pure), o save em .../files/userdata e o
   log em .../files/atv.log. */
#include <SDL2/SDL.h>
#include <SDL2/SDL_main.h>
#include <unistd.h>
#endif
int main(int argc, char **argv) {
#if defined(__ANDROID__) && !defined(ATV_HEADLESS)
    static char gdir[1024], udir[1024], logp[1024];
    const char *ext = SDL_AndroidGetExternalStoragePath();
    if (!ext) ext = "/sdcard/Android/data/com.atvsfreestyle/files";
    /* logs em ATVsFreestyle/logs (visível no gerenciador de arquivos), se a
       MainActivity conseguiu criar; senão na pasta do app */
    const char *logdir = getenv("ATV_LOG_DIR");
    if (!logdir || !*logdir) logdir = ext;
    /* pasta Save escolhida pelo usuário (ou o padrão dentro da pasta do app) */
    const char *sd = getenv("ATV_SAVE_DIR");
    if (sd && *sd) snprintf(udir, sizeof udir, "%s", sd);
    else snprintf(udir, sizeof udir, "%s/userdata", ext);
    snprintf(logp, sizeof logp, "%s/atv.log", logdir);
    freopen(logp, "w", stderr); setvbuf(stderr, NULL, _IOLBF, 0);
    diag_open(logdir);
    setenv("ATV_USER_DIR", udir, 1);
    setenv("DXVK_WSI_DRIVER", "SDL2", 1);
    setenv("DXVK_LOG_PATH", logdir, 1);
    setenv("DXVK_STATE_CACHE_PATH", ext, 0);
    /* ritmo dos quadros (menu "Ritmo estável", desligado por padrão: na 0.29
       ligado derrubou o FPS): a DXVK segura o começo de cada quadro para que
       eles saiam espaçados por igual. Pode ser trocado com o jogo aberto. */
    { extern void atv_dxvk_set_pacing(int); const char *pc = getenv("ATV_PACING"); int on = pc && *pc == '1';
      atv_dxvk_set_pacing(on);
      diag("ritmo", "ritmo estável: %s", on ? "ligado" : "desligado"); }
    /* pasta escolhida pelo usuário na LauncherActivity */
    const char *gd = getenv("ATV_GAME_DIR");
    snprintf(gdir, sizeof gdir, "%s", gd && *gd ? gd : "/storage/emulated/0/ATVsFreestyle/Pure");
    fprintf(stderr, "pasta do jogo: %s\n", gdir);
    static char *aargv[3]; aargv[0] = argv[0]; aargv[1] = gdir; aargv[2] = NULL;
    argv = aargv; argc = 2;
    if (access(gdir, R_OK) != 0) {
        char msg[1400];
        snprintf(msg, sizeof msg, "Não consegui ler a pasta do jogo:\n%s\n\nToque e segure o ícone do app e use \"Trocar pasta do jogo\".", gdir);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ATV's Freestyle", msg, NULL);
        return 1;
    }
#endif
    if (argc < 2) {
        fprintf(stderr, "uso: %s <pasta do Pure>\n", argv[0]);
        return 1;
    }
    diag_open(NULL);
    M = guest_map();
    if (!M) { perror("mmap"); return 1; }
    rt_set_game_dir(argv[1]);
    g_trace_calls = getenv("ATV_TRACE_CALLS") != NULL;
    char exe[4096];
    snprintf(exe, sizeof exe, "%s/Pure.exe", argv[1]);
    merge_tables(argv[1]);
    imp_init();
    /* DLLs do jogo: carregadas na ordem de dependência */
    for (size_t i = 0; i < NMODS; i++) {
#ifndef ATV_XL   /* com o tradutor, toda DLL do jogo é traduzida */
        if (!mods[i].table) continue;
#endif
        char p[4096];
        snprintf(p, sizeof p, "%s/%s", argv[1], mods[i].name);
        load_pe(p, mods[i].base);
        mods[i].entry = g_entry;
        mods[i].loaded = 1;
        fprintf(stderr, "[rt] %s carregada em 0x%08x\n", mods[i].name, mods[i].base);
    }
    load_pe(exe, 0);
    uint32_t exe_entry = g_entry;
    memset(M + PEB_ADDR, 0, 0x1000);
    CPU *c = calloc(1, sizeof(CPU));
    rt_cpu_init(c, 4u << 20);
    for (size_t i = 0; i < NMODS; i++) {
        if (!mods[i].loaded) continue;
        uint32_t args[3] = { mods[i].base, 1 /* DLL_PROCESS_ATTACH */, 0 };
        uint32_t r = rt_guest_call(c, mods[i].entry, 3, args);
        fprintf(stderr, "[rt] DllMain(%s) = %u\n", mods[i].name, r);
    }
    g_entry = exe_entry;
    fprintf(stderr, "[rt] Pure.exe carregado em 0x%08x, entrada 0x%08x, %u funções\n",
            g_image_base, g_entry, g_nfuncs);
    PUSH(c, EXIT_ADDR);
    rt_call(c, g_entry);
    fprintf(stderr, "[rt] a entrada retornou eax=%u\n", c->eax);
    return (int)c->eax;
}

/* diagnóstico: de onde veio a página de um endereço do heap */
void rt_heap_describe(uint32_t a, char *out, size_t n) {
    if (a < HEAP_BASE || a >= HEAP_END) { snprintf(out, n, "fora do heap"); return; }
    uint32_t st = (a - HEAP_BASE) >> PG_SHIFT, s0 = st;
    while (s0 > 0 && pg_used[s0] && !pg_len[s0]) s0--;
    snprintf(out, n, "página %u usada=%u início=%u len=%u dono=%u vezes=%u cabeçalho_bloco=%08x",
             st, pg_used[st], s0, pg_len[s0], pg_owner[s0], pg_gen[s0], a >= 8 ? RD32(a - 8) : 0);
}
