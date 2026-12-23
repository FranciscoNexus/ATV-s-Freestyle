/* Codificador mínimo de instruções AArch64 (A64) para o tradutor da Fase 3.
   Cada função grava uma instrução de 32 bits no buffer. */
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t *p; size_t n, cap; } Code;

static inline void a64(Code *c, uint32_t ins) {
    if (c->n == c->cap) { c->cap = c->cap ? c->cap * 2 : 4096; c->p = (uint32_t *)realloc(c->p, c->cap * 4); }
    c->p[c->n++] = ins;
}
/* registradores: 0..30, 31 = sp/zr conforme a instrução */
enum { XZR = 31, SP = 31 };
enum { CC_EQ, CC_NE, CC_HS, CC_LO, CC_MI, CC_PL, CC_VS, CC_VC, CC_HI, CC_LS, CC_GE, CC_LT, CC_GT, CC_LE, CC_AL };

/* mov imediato de 32 bits (movz + movk, ou uma só quando dá) */
static inline void a_movw(Code *c, int rd, uint32_t v) {
    if (v && !(v & 0xFFFF)) { a64(c, 0x52A00000u | (v >> 16) << 5 | rd); return; }     /* movz wd, hi, lsl 16 */
    if (!(~v >> 16)) { a64(c, 0x12800000u | (~v & 0xFFFF) << 5 | rd); return; }         /* movn */
    a64(c, 0x52800000u | ((v & 0xFFFF) << 5) | rd);                 /* movz wd, lo */
    if (v >> 16) a64(c, 0x72A00000u | ((v >> 16) << 5) | rd);        /* movk wd, hi, lsl 16 */
}
static inline void a_movx64(Code *c, int rd, uint64_t v) {
    a64(c, 0xD2800000u | ((uint32_t)(v & 0xFFFF) << 5) | rd);
    for (int s = 1; s < 4; s++) if ((v >> (16 * s)) & 0xFFFF)
        a64(c, 0xF2800000u | (uint32_t)s << 21 | (uint32_t)((v >> (16 * s)) & 0xFFFF) << 5 | rd);
}
/* registrador-registrador (32 bits) */
static inline void a_addw(Code *c, int d, int n, int m)  { a64(c, 0x0B000000u | m << 16 | n << 5 | d); }
static inline void a_subw(Code *c, int d, int n, int m)  { a64(c, 0x4B000000u | m << 16 | n << 5 | d); }
static inline void a_addsw(Code *c, int d, int n, int m) { a64(c, 0x2B000000u | m << 16 | n << 5 | d); }
static inline void a_subsw(Code *c, int d, int n, int m) { a64(c, 0x6B000000u | m << 16 | n << 5 | d); }
static inline void a_andw(Code *c, int d, int n, int m)  { a64(c, 0x0A000000u | m << 16 | n << 5 | d); }
static inline void a_andsw(Code *c, int d, int n, int m) { a64(c, 0x6A000000u | m << 16 | n << 5 | d); }
static inline void a_orrw(Code *c, int d, int n, int m)  { a64(c, 0x2A000000u | m << 16 | n << 5 | d); }
static inline void a_eorw(Code *c, int d, int n, int m)  { a64(c, 0x4A000000u | m << 16 | n << 5 | d); }
static inline void a_mvnw(Code *c, int d, int m)         { a64(c, 0x2A200000u | m << 16 | XZR << 5 | d); }
static inline void a_movrw(Code *c, int d, int m)        { a_orrw(c, d, XZR, m); }
static inline void a_movrx(Code *c, int d, int m)        { a64(c, 0xAA000000u | m << 16 | XZR << 5 | d); }
/* add wd, wn, wm, lsl #sh */
static inline void a_addw_lsl(Code *c, int d, int n, int m, int sh) { a64(c, 0x0B000000u | m << 16 | sh << 10 | n << 5 | d); }
/* add/sub imediato de 12 bits */
static inline void a_addwi(Code *c, int d, int n, uint32_t i) { a64(c, 0x11000000u | (i & 0xFFF) << 10 | n << 5 | d); }
static inline void a_subwi(Code *c, int d, int n, uint32_t i) { a64(c, 0x51000000u | (i & 0xFFF) << 10 | n << 5 | d); }
static inline void a_addxi(Code *c, int d, int n, uint32_t i) { a64(c, 0x91000000u | (i & 0xFFF) << 10 | n << 5 | d); }
static inline void a_subxi(Code *c, int d, int n, uint32_t i) { a64(c, 0xD1000000u | (i & 0xFFF) << 10 | n << 5 | d); }
/* deslocamentos variáveis */
static inline void a_lslvw(Code *c, int d, int n, int m) { a64(c, 0x1AC02000u | m << 16 | n << 5 | d); }
static inline void a_lsrvw(Code *c, int d, int n, int m) { a64(c, 0x1AC02400u | m << 16 | n << 5 | d); }
static inline void a_asrvw(Code *c, int d, int n, int m) { a64(c, 0x1AC02800u | m << 16 | n << 5 | d); }
/* ubfm/sbfm (lsl/lsr/asr imediatos, extensões) */
static inline void a_ubfmw(Code *c, int d, int n, int r, int s) { a64(c, 0x53000000u | r << 16 | s << 10 | n << 5 | d); }
static inline void a_sbfmw(Code *c, int d, int n, int r, int s) { a64(c, 0x13000000u | r << 16 | s << 10 | n << 5 | d); }
static inline void a_lslwi(Code *c, int d, int n, int k) { a_ubfmw(c, d, n, (32 - k) & 31, 31 - k); }
static inline void a_lsrwi(Code *c, int d, int n, int k) { a_ubfmw(c, d, n, k, 31); }
static inline void a_asrwi(Code *c, int d, int n, int k) { a_sbfmw(c, d, n, k, 31); }
static inline void a_uxtb(Code *c, int d, int n) { a_ubfmw(c, d, n, 0, 7); }
static inline void a_uxth(Code *c, int d, int n) { a_ubfmw(c, d, n, 0, 15); }
static inline void a_sxtb(Code *c, int d, int n) { a_sbfmw(c, d, n, 0, 7); }
static inline void a_sxth(Code *c, int d, int n) { a_sbfmw(c, d, n, 0, 15); }
/* bfi wd, wn, #lsb, #width  (bfm wd, wn, #(-lsb%32), #(width-1)) */
static inline void a_bfiw(Code *c, int d, int n, int lsb, int w) { a64(c, 0x33000000u | ((32 - lsb) & 31) << 16 | (w - 1) << 10 | n << 5 | d); }
static inline void a_mulw(Code *c, int d, int n, int m) { a64(c, 0x1B007C00u | m << 16 | n << 5 | d); }
static inline void a_csetw(Code *c, int d, int cc) { a64(c, 0x1A9F07E0u | (uint32_t)(cc ^ 1) << 12 | d); }
static inline void a_cselw(Code *c, int d, int n, int m, int cc) { a64(c, 0x1A800000u | m << 16 | (uint32_t)cc << 12 | n << 5 | d); }
static inline void a_cmpwi(Code *c, int n, uint32_t i) { a64(c, 0x71000000u | (i & 0xFFF) << 10 | n << 5 | XZR); }
static inline void a_cmpw(Code *c, int n, int m) { a_subsw(c, XZR, n, m); }
/* memória: [xn + imediato escalado] */
static inline void a_ldrw_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xB9400000u | (off / 4) << 10 | n << 5 | t); }
static inline void a_strw_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xB9000000u | (off / 4) << 10 | n << 5 | t); }
static inline void a_ldrx_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xF9400000u | (off / 8) << 10 | n << 5 | t); }
static inline void a_strx_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xF9000000u | (off / 8) << 10 | n << 5 | t); }
/* memória do jogo: [x20 + wm, uxtw] */
static inline void a_ldr_g(Code *c, int size, int t, int base, int m) {
    static const uint32_t op[9] = { 0, 0x38604800u, 0x78604800u, 0, 0xB8604800u, 0, 0, 0, 0xF8604800u };
    a64(c, op[size] | m << 16 | base << 5 | t);
}
static inline void a_str_g(Code *c, int size, int t, int base, int m) {
    static const uint32_t op[9] = { 0, 0x38204800u, 0x78204800u, 0, 0xB8204800u, 0, 0, 0, 0xF8204800u };
    a64(c, op[size] | m << 16 | base << 5 | t);
}
/* pilha do host */
static inline void a_stp_pre(Code *c, int t1, int t2, int n, int imm) { a64(c, 0xA9800000u | ((imm / 8) & 0x7F) << 15 | t2 << 10 | n << 5 | t1); }
static inline void a_ldp_post(Code *c, int t1, int t2, int n, int imm) { a64(c, 0xA8C00000u | ((imm / 8) & 0x7F) << 15 | t2 << 10 | n << 5 | t1); }
static inline void a_stp(Code *c, int t1, int t2, int n, int imm) { a64(c, 0xA9000000u | ((imm / 8) & 0x7F) << 15 | t2 << 10 | n << 5 | t1); }
static inline void a_ldp(Code *c, int t1, int t2, int n, int imm) { a64(c, 0xA9400000u | ((imm / 8) & 0x7F) << 15 | t2 << 10 | n << 5 | t1); }
static inline void a_stpw(Code *c, int t1, int t2, int n, uint32_t off) { a64(c, 0x29000000u | (off / 4) << 15 | t2 << 10 | n << 5 | t1); }
static inline void a_ldpw(Code *c, int t1, int t2, int n, uint32_t off) { a64(c, 0x29400000u | (off / 4) << 15 | t2 << 10 | n << 5 | t1); }
/* desvios (deslocamentos em instruções, resolvidos depois) */
static inline void a_ret(Code *c) { a64(c, 0xD65F03C0u); }
static inline void a_blr(Code *c, int n) { a64(c, 0xD63F0000u | n << 5); }
static inline void a_br(Code *c, int n) { a64(c, 0xD61F0000u | n << 5); }
static inline uint32_t enc_b(int32_t d) { return 0x14000000u | ((uint32_t)d & 0x3FFFFFF); }
static inline uint32_t enc_bl(int32_t d) { return 0x94000000u | ((uint32_t)d & 0x3FFFFFF); }
static inline uint32_t enc_bcond(int32_t d, int cc) { return 0x54000000u | ((uint32_t)d & 0x7FFFF) << 5 | cc; }
static inline uint32_t enc_cbz(int32_t d, int t) { return 0x34000000u | ((uint32_t)d & 0x7FFFF) << 5 | t; }
static inline uint32_t enc_cbnz(int32_t d, int t) { return 0x35000000u | ((uint32_t)d & 0x7FFFF) << 5 | t; }
/* adrp + ldr (tabela de ponteiros no início do bloco de código) */
static inline uint32_t enc_adrp(int d, int64_t pages) { return 0x90000000u | (uint32_t)(pages & 3) << 29 | (uint32_t)((pages >> 2) & 0x7FFFF) << 5 | d; }

/* ponto flutuante (x87 inline) */
static inline void a_ldrs_r(Code *c, int t, int n, int wm) { a64(c, 0xBC604800u | wm << 16 | n << 5 | t); }   /* ldr s, [xn, wm, uxtw] */
static inline void a_ldrd_r(Code *c, int t, int n, int wm) { a64(c, 0xFC604800u | wm << 16 | n << 5 | t); }
static inline void a_strs_r(Code *c, int t, int n, int wm) { a64(c, 0xBC204800u | wm << 16 | n << 5 | t); }
static inline void a_strd_r(Code *c, int t, int n, int wm) { a64(c, 0xFC204800u | wm << 16 | n << 5 | t); }
static inline void a_ldrd_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xFD400000u | (off / 8) << 10 | n << 5 | t); }
static inline void a_strd_i(Code *c, int t, int n, uint32_t off) { a64(c, 0xFD000000u | (off / 8) << 10 | n << 5 | t); }
static inline void a_fcvt_ds(Code *c, int d, int n) { a64(c, 0x1E22C000u | n << 5 | d); }
static inline void a_fcvt_sd(Code *c, int d, int n) { a64(c, 0x1E624000u | n << 5 | d); }
static inline void a_fop_d(Code *c, uint32_t op, int d, int n, int m) { a64(c, op | m << 16 | n << 5 | d); }
static inline void a_fneg_d(Code *c, int d, int n) { a64(c, 0x1E614000u | n << 5 | d); }
static inline void a_fabs_d(Code *c, int d, int n) { a64(c, 0x1E60C000u | n << 5 | d); }
static inline void a_fsqrt_d(Code *c, int d, int n) { a64(c, 0x1E61C000u | n << 5 | d); }
static inline void a_fmov_d1(Code *c, int d) { a64(c, 0x1E6E1000u | d); }          /* fmov dd, #1.0 */
static inline void a_fmov_d0(Code *c, int d) { a64(c, 0x9E6703E0u | d); }          /* fmov dd, xzr */
static inline void a_fcmp_d(Code *c, int n, int m) { a64(c, 0x1E602000u | m << 16 | n << 5); }
static inline void a_scvtf_dw(Code *c, int d, int n) { a64(c, 0x1E620000u | n << 5 | d); }
static inline void a_ldrhw_i(Code *c, int t, int n, uint32_t off) { a64(c, 0x79400000u | (off / 2) << 10 | n << 5 | t); }
static inline void a_strhw_i(Code *c, int t, int n, uint32_t off) { a64(c, 0x79000000u | (off / 2) << 10 | n << 5 | t); }
enum { FR_N = 0x1E644000u, FR_P = 0x1E64C000u, FR_M = 0x1E654000u, FR_Z = 0x1E65C000u };
static inline void a_frint_d(Code *c, uint32_t op, int d, int n) { a64(c, op | n << 5 | d); }
static inline void a_fcsel_d(Code *c, int d, int n, int m, int cc) { a64(c, 0x1E600C00u | m << 16 | (uint32_t)cc << 12 | n << 5 | d); }
static inline void a_fcvtzs_xd(Code *c, int d, int n) { a64(c, 0x9E780000u | n << 5 | d); }
static inline void a_cmp_x_wsxtw(Code *c, int n, int m) { a64(c, 0xEB20C01Fu | m << 16 | n << 5); }  /* cmp xn, wm, sxtw */
enum { F_ADD = 0x1E602800u, F_SUB = 0x1E603800u, F_MUL = 0x1E600800u, F_DIV = 0x1E601800u };
static inline void a_add_uxtw3(Code *c, int d, int n, int wm) { a64(c, 0x8B204C00u | wm << 16 | n << 5 | d); } /* add xd, xn, wm, uxtw #3 */
static inline void a_and7w(Code *c, int d, int n) { a64(c, 0x12000800u | n << 5 | d); }                        /* and wd, wn, #7 */
