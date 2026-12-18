/* Fase 3: funções de x86ops.h com endereço, para o código A64 chamar (mesma semântica do C). */
#include "../../runtime/x86ops.h"
#include "xl.h"
static uint32_t h_add8(CPU *c, uint32_t a, uint32_t b) { return ADD8(c, a, b); }
static uint32_t h_add16(CPU *c, uint32_t a, uint32_t b) { return ADD16(c, a, b); }
static uint32_t h_add32(CPU *c, uint32_t a, uint32_t b) { return ADD32(c, a, b); }
static uint32_t h_sub8(CPU *c, uint32_t a, uint32_t b) { return SUB8(c, a, b); }
static uint32_t h_sub16(CPU *c, uint32_t a, uint32_t b) { return SUB16(c, a, b); }
static uint32_t h_sub32(CPU *c, uint32_t a, uint32_t b) { return SUB32(c, a, b); }
static uint32_t h_adc8(CPU *c, uint32_t a, uint32_t b) { return ADC8(c, a, b); }
static uint32_t h_adc16(CPU *c, uint32_t a, uint32_t b) { return ADC16(c, a, b); }
static uint32_t h_adc32(CPU *c, uint32_t a, uint32_t b) { return ADC32(c, a, b); }
static uint32_t h_sbb8(CPU *c, uint32_t a, uint32_t b) { return SBB8(c, a, b); }
static uint32_t h_sbb16(CPU *c, uint32_t a, uint32_t b) { return SBB16(c, a, b); }
static uint32_t h_sbb32(CPU *c, uint32_t a, uint32_t b) { return SBB32(c, a, b); }
static uint32_t h_and8(CPU *c, uint32_t a, uint32_t b) { return AND8(c, a, b); }
static uint32_t h_and16(CPU *c, uint32_t a, uint32_t b) { return AND16(c, a, b); }
static uint32_t h_and32(CPU *c, uint32_t a, uint32_t b) { return AND32(c, a, b); }
static uint32_t h_or8(CPU *c, uint32_t a, uint32_t b) { return OR8(c, a, b); }
static uint32_t h_or16(CPU *c, uint32_t a, uint32_t b) { return OR16(c, a, b); }
static uint32_t h_or32(CPU *c, uint32_t a, uint32_t b) { return OR32(c, a, b); }
static uint32_t h_xor8(CPU *c, uint32_t a, uint32_t b) { return XOR8(c, a, b); }
static uint32_t h_xor16(CPU *c, uint32_t a, uint32_t b) { return XOR16(c, a, b); }
static uint32_t h_xor32(CPU *c, uint32_t a, uint32_t b) { return XOR32(c, a, b); }
static uint32_t h_inc8(CPU *c, uint32_t a, uint32_t b) { (void)b; return INC8(c, a); }
static uint32_t h_inc16(CPU *c, uint32_t a, uint32_t b) { (void)b; return INC16(c, a); }
static uint32_t h_inc32(CPU *c, uint32_t a, uint32_t b) { (void)b; return INC32(c, a); }
static uint32_t h_dec8(CPU *c, uint32_t a, uint32_t b) { (void)b; return DEC8(c, a); }
static uint32_t h_dec16(CPU *c, uint32_t a, uint32_t b) { (void)b; return DEC16(c, a); }
static uint32_t h_dec32(CPU *c, uint32_t a, uint32_t b) { (void)b; return DEC32(c, a); }
static uint32_t h_neg8(CPU *c, uint32_t a, uint32_t b) { (void)b; return NEG8(c, a); }
static uint32_t h_neg16(CPU *c, uint32_t a, uint32_t b) { (void)b; return NEG16(c, a); }
static uint32_t h_neg32(CPU *c, uint32_t a, uint32_t b) { (void)b; return NEG32(c, a); }
static uint32_t h_shl8(CPU *c, uint32_t a, uint32_t b) { return SHL8(c, a, b); }
static uint32_t h_shl16(CPU *c, uint32_t a, uint32_t b) { return SHL16(c, a, b); }
static uint32_t h_shl32(CPU *c, uint32_t a, uint32_t b) { return SHL32(c, a, b); }
static uint32_t h_shr8(CPU *c, uint32_t a, uint32_t b) { return SHR8(c, a, b); }
static uint32_t h_shr16(CPU *c, uint32_t a, uint32_t b) { return SHR16(c, a, b); }
static uint32_t h_shr32(CPU *c, uint32_t a, uint32_t b) { return SHR32(c, a, b); }
static uint32_t h_sar8(CPU *c, uint32_t a, uint32_t b) { return SAR8(c, a, b); }
static uint32_t h_sar16(CPU *c, uint32_t a, uint32_t b) { return SAR16(c, a, b); }
static uint32_t h_sar32(CPU *c, uint32_t a, uint32_t b) { return SAR32(c, a, b); }
static uint32_t h_rol8(CPU *c, uint32_t a, uint32_t b) { return ROL8(c, a, b); }
static uint32_t h_rol16(CPU *c, uint32_t a, uint32_t b) { return ROL16(c, a, b); }
static uint32_t h_rol32(CPU *c, uint32_t a, uint32_t b) { return ROL32(c, a, b); }
static uint32_t h_ror8(CPU *c, uint32_t a, uint32_t b) { return ROR8(c, a, b); }
static uint32_t h_ror16(CPU *c, uint32_t a, uint32_t b) { return ROR16(c, a, b); }
static uint32_t h_ror32(CPU *c, uint32_t a, uint32_t b) { return ROR32(c, a, b); }
static uint32_t h_imul8(CPU *c, uint32_t a, uint32_t b) { (void)c; (void)a; (void)b; return 0; }
static uint32_t h_imul16(CPU *c, uint32_t a, uint32_t b) { return IMUL16(c, a, b); }
static uint32_t h_imul32(CPU *c, uint32_t a, uint32_t b) { return IMUL32(c, a, b); }
static uint32_t h_pf(CPU *c) { return (uint32_t)PF(c); }
void xl_fill_got(uint64_t *got, void *mem, void *call, void *unimpl) {
    static void *const H[] = { (void *)h_add8, (void *)h_add16, (void *)h_add32, (void *)h_sub8, (void *)h_sub16, (void *)h_sub32, (void *)h_adc8, (void *)h_adc16, (void *)h_adc32, (void *)h_sbb8, (void *)h_sbb16, (void *)h_sbb32, (void *)h_and8, (void *)h_and16, (void *)h_and32, (void *)h_or8, (void *)h_or16, (void *)h_or32, (void *)h_xor8, (void *)h_xor16, (void *)h_xor32, (void *)h_inc8, (void *)h_inc16, (void *)h_inc32, (void *)h_dec8, (void *)h_dec16, (void *)h_dec32, (void *)h_neg8, (void *)h_neg16, (void *)h_neg32, (void *)h_shl8, (void *)h_shl16, (void *)h_shl32, (void *)h_shr8, (void *)h_shr16, (void *)h_shr32, (void *)h_sar8, (void *)h_sar16, (void *)h_sar32, (void *)h_rol8, (void *)h_rol16, (void *)h_rol32, (void *)h_ror8, (void *)h_ror16, (void *)h_ror32, (void *)h_imul8, (void *)h_imul16, (void *)h_imul32 };
    got[XL_GOT_M] = (uint64_t)mem; got[XL_GOT_CALL] = (uint64_t)call; got[XL_GOT_UNIMPL] = (uint64_t)unimpl;
    got[XL_GOT_PF] = (uint64_t)(void *)h_pf;
    for (int i = 0; i < 48; i++) got[XL_GOT_HELPERS + i] = (uint64_t)H[i];
    for (int i = 0; i < 8 * 72; i++) got[XL_GOT_X87 + i] = (uint64_t)XL_X87[i];
    for (int i = 0; i < XM_N; i++) got[XL_GOT_MISC + i] = (uint64_t)XL_MISC[i];
}
