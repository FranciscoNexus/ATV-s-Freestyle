/* Gerado por recomp/a64/mkx87.py a partir do gen.py: não editar. */
#include "../../runtime/x86ops.h"

static void x87_d8_0(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,LDF32(A)); }
static void x87_d8_1(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,LDF32(A)); }
static void x87_d8_2(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,LDF32(A)); }
static void x87_d8_3(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,LDF32(A)); }
static void x87_d8_4(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,LDF32(A)); }
static void x87_d8_5(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,LDF32(A)); }
static void x87_d8_6(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,LDF32(A)); }
static void x87_d8_7(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,LDF32(A)); }
static void x87_d8_8(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(0)); }
static void x87_d8_9(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(1)); }
static void x87_d8_10(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(2)); }
static void x87_d8_11(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(3)); }
static void x87_d8_12(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(4)); }
static void x87_d8_13(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(5)); }
static void x87_d8_14(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(6)); }
static void x87_d8_15(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,ST(7)); }
static void x87_d8_16(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(0)); }
static void x87_d8_17(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(1)); }
static void x87_d8_18(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(2)); }
static void x87_d8_19(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(3)); }
static void x87_d8_20(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(4)); }
static void x87_d8_21(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(5)); }
static void x87_d8_22(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(6)); }
static void x87_d8_23(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,ST(7)); }
static void x87_d8_24(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(0)); }
static void x87_d8_25(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(1)); }
static void x87_d8_26(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(2)); }
static void x87_d8_27(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(3)); }
static void x87_d8_28(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(4)); }
static void x87_d8_29(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(5)); }
static void x87_d8_30(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(6)); }
static void x87_d8_31(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(7)); }
static void x87_d8_32(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(0)); }
static void x87_d8_33(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(1)); }
static void x87_d8_34(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(2)); }
static void x87_d8_35(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(3)); }
static void x87_d8_36(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(4)); }
static void x87_d8_37(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(5)); }
static void x87_d8_38(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(6)); }
static void x87_d8_39(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(7)); }
static void x87_d8_40(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(0)); }
static void x87_d8_41(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(1)); }
static void x87_d8_42(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(2)); }
static void x87_d8_43(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(3)); }
static void x87_d8_44(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(4)); }
static void x87_d8_45(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(5)); }
static void x87_d8_46(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(6)); }
static void x87_d8_47(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,ST(7)); }
static void x87_d8_48(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(0)); }
static void x87_d8_49(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(1)); }
static void x87_d8_50(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(2)); }
static void x87_d8_51(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(3)); }
static void x87_d8_52(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(4)); }
static void x87_d8_53(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(5)); }
static void x87_d8_54(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(6)); }
static void x87_d8_55(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,ST(7)); }
static void x87_d8_56(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(0)); }
static void x87_d8_57(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(1)); }
static void x87_d8_58(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(2)); }
static void x87_d8_59(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(3)); }
static void x87_d8_60(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(4)); }
static void x87_d8_61(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(5)); }
static void x87_d8_62(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(6)); }
static void x87_d8_63(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,ST(7)); }
static void x87_d8_64(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(0)); }
static void x87_d8_65(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(1)); }
static void x87_d8_66(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(2)); }
static void x87_d8_67(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(3)); }
static void x87_d8_68(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(4)); }
static void x87_d8_69(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(5)); }
static void x87_d8_70(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(6)); }
static void x87_d8_71(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,ST(7)); }
static void x87_d9_0(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,LDF32(A)); }
static void x87_d9_2(CPU *restrict c, uint32_t A) { (void)A; STF32(A,ST(0)); }
static void x87_d9_3(CPU *restrict c, uint32_t A) { (void)A; STF32(A,ST(0)); FPOP(c); }
static void x87_d9_4(CPU *restrict c, uint32_t A) { (void)A; /* fldenv ignorado */ }
static void x87_d9_5(CPU *restrict c, uint32_t A) { (void)A; FLDCW(c,RD16(A)); }
static void x87_d9_6(CPU *restrict c, uint32_t A) { (void)A; FSTENV(c,A); }
static void x87_d9_7(CPU *restrict c, uint32_t A) { (void)A; WR16(A,c->fcw); }
static void x87_d9_8(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(0); FPUSH(c,v);} }
static void x87_d9_9(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(1); FPUSH(c,v);} }
static void x87_d9_10(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(2); FPUSH(c,v);} }
static void x87_d9_11(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(3); FPUSH(c,v);} }
static void x87_d9_12(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(4); FPUSH(c,v);} }
static void x87_d9_13(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(5); FPUSH(c,v);} }
static void x87_d9_14(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(6); FPUSH(c,v);} }
static void x87_d9_15(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(7); FPUSH(c,v);} }
static void x87_d9_16(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(0); ST(0)=t;} }
static void x87_d9_17(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(1); ST(1)=t;} }
static void x87_d9_18(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(2); ST(2)=t;} }
static void x87_d9_19(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(3); ST(3)=t;} }
static void x87_d9_20(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(4); ST(4)=t;} }
static void x87_d9_21(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(5); ST(5)=t;} }
static void x87_d9_22(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(6); ST(6)=t;} }
static void x87_d9_23(CPU *restrict c, uint32_t A) { (void)A; {double t=ST(0); ST(0)=ST(7); ST(7)=t;} }
static void x87_d9_24(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_d9_40(CPU *restrict c, uint32_t A) { (void)A; ST(0)=-ST(0); }
static void x87_d9_41(CPU *restrict c, uint32_t A) { (void)A; ST(0)=fabs(ST(0)); }
static void x87_d9_44(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),0.0); }
static void x87_d9_45(CPU *restrict c, uint32_t A) { (void)A; FXAM(c); }
static void x87_d9_48(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,1.0); }
static void x87_d9_49(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,3.321928094887362347870); }
static void x87_d9_50(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,1.442695040888963407360); }
static void x87_d9_51(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,3.141592653589793238463); }
static void x87_d9_52(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,0.301029995663981195214); }
static void x87_d9_53(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,0.693147180559945309417); }
static void x87_d9_54(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,0.0); }
static void x87_d9_56(CPU *restrict c, uint32_t A) { (void)A; ST(0)=exp2(ST(0))-1.0; }
static void x87_d9_57(CPU *restrict c, uint32_t A) { (void)A; ST(1)=ST(1)*log2(ST(0)); FPOP(c); }
static void x87_d9_58(CPU *restrict c, uint32_t A) { (void)A; ST(0)=tan(ST(0)); FPUSH(c,1.0); }
static void x87_d9_59(CPU *restrict c, uint32_t A) { (void)A; ST(1)=atan2(ST(1),ST(0)); FPOP(c); }
static void x87_d9_61(CPU *restrict c, uint32_t A) { (void)A; FPREM(c); }
static void x87_d9_64(CPU *restrict c, uint32_t A) { (void)A; FPREM(c); }
static void x87_d9_66(CPU *restrict c, uint32_t A) { (void)A; ST(0)=sqrt(ST(0)); }
static void x87_d9_67(CPU *restrict c, uint32_t A) { (void)A; {double v=ST(0); ST(0)=sin(v); FPUSH(c,cos(v));} }
static void x87_d9_68(CPU *restrict c, uint32_t A) { (void)A; ST(0)=FRND(c,ST(0)); }
static void x87_d9_69(CPU *restrict c, uint32_t A) { (void)A; ST(0)=ldexp(ST(0),(int)trunc(ST(1))); }
static void x87_d9_70(CPU *restrict c, uint32_t A) { (void)A; ST(0)=sin(ST(0)); }
static void x87_d9_71(CPU *restrict c, uint32_t A) { (void)A; ST(0)=cos(ST(0)); }
static void x87_da_0(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,(double)(int32_t)RD32(A)); }
static void x87_da_1(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,(double)(int32_t)RD32(A)); }
static void x87_da_2(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,(double)(int32_t)RD32(A)); }
static void x87_da_3(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,(double)(int32_t)RD32(A)); }
static void x87_da_4(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,(double)(int32_t)RD32(A)); }
static void x87_da_5(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,(double)(int32_t)RD32(A)); }
static void x87_da_6(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,(double)(int32_t)RD32(A)); }
static void x87_da_7(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,(double)(int32_t)RD32(A)); }
static void x87_da_8(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(0); }
static void x87_da_9(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(1); }
static void x87_da_10(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(2); }
static void x87_da_11(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(3); }
static void x87_da_12(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(4); }
static void x87_da_13(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(5); }
static void x87_da_14(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(6); }
static void x87_da_15(CPU *restrict c, uint32_t A) { (void)A; if(c->cf) ST(0)=ST(7); }
static void x87_da_16(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(0); }
static void x87_da_17(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(1); }
static void x87_da_18(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(2); }
static void x87_da_19(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(3); }
static void x87_da_20(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(4); }
static void x87_da_21(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(5); }
static void x87_da_22(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(6); }
static void x87_da_23(CPU *restrict c, uint32_t A) { (void)A; if(c->zf) ST(0)=ST(7); }
static void x87_da_24(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(0); }
static void x87_da_25(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(1); }
static void x87_da_26(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(2); }
static void x87_da_27(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(3); }
static void x87_da_28(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(4); }
static void x87_da_29(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(5); }
static void x87_da_30(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(6); }
static void x87_da_31(CPU *restrict c, uint32_t A) { (void)A; if((c->cf|c->zf)) ST(0)=ST(7); }
static void x87_da_32(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(0); }
static void x87_da_33(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(1); }
static void x87_da_34(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(2); }
static void x87_da_35(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(3); }
static void x87_da_36(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(4); }
static void x87_da_37(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(5); }
static void x87_da_38(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(6); }
static void x87_da_39(CPU *restrict c, uint32_t A) { (void)A; if(PF(c)) ST(0)=ST(7); }
static void x87_da_49(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(1)); FPOP(c); FPOP(c); }
static void x87_db_0(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,(double)(int32_t)RD32(A)); }
static void x87_db_1(CPU *restrict c, uint32_t A) { (void)A; WR32(A,(uint32_t)(int32_t)ST(0)); FPOP(c); }
static void x87_db_2(CPU *restrict c, uint32_t A) { (void)A; WR32(A,FIST32(c,ST(0))); }
static void x87_db_3(CPU *restrict c, uint32_t A) { (void)A; WR32(A,FIST32(c,ST(0))); FPOP(c); }
static void x87_db_5(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,LDF80(A)); }
static void x87_db_7(CPU *restrict c, uint32_t A) { (void)A; STF80(A,ST(0)); FPOP(c); }
static void x87_db_8(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(0); }
static void x87_db_9(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(1); }
static void x87_db_10(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(2); }
static void x87_db_11(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(3); }
static void x87_db_12(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(4); }
static void x87_db_13(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(5); }
static void x87_db_14(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(6); }
static void x87_db_15(CPU *restrict c, uint32_t A) { (void)A; if(!c->cf) ST(0)=ST(7); }
static void x87_db_16(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(0); }
static void x87_db_17(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(1); }
static void x87_db_18(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(2); }
static void x87_db_19(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(3); }
static void x87_db_20(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(4); }
static void x87_db_21(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(5); }
static void x87_db_22(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(6); }
static void x87_db_23(CPU *restrict c, uint32_t A) { (void)A; if(!c->zf) ST(0)=ST(7); }
static void x87_db_24(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(0); }
static void x87_db_25(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(1); }
static void x87_db_26(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(2); }
static void x87_db_27(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(3); }
static void x87_db_28(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(4); }
static void x87_db_29(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(5); }
static void x87_db_30(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(6); }
static void x87_db_31(CPU *restrict c, uint32_t A) { (void)A; if(!(c->cf|c->zf)) ST(0)=ST(7); }
static void x87_db_32(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(0); }
static void x87_db_33(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(1); }
static void x87_db_34(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(2); }
static void x87_db_35(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(3); }
static void x87_db_36(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(4); }
static void x87_db_37(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(5); }
static void x87_db_38(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(6); }
static void x87_db_39(CPU *restrict c, uint32_t A) { (void)A; if(!PF(c)) ST(0)=ST(7); }
static void x87_db_42(CPU *restrict c, uint32_t A) { (void)A; c->fsw_cc=0; }
static void x87_db_43(CPU *restrict c, uint32_t A) { (void)A; FNINIT(c); }
static void x87_db_48(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(0)); }
static void x87_db_49(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(1)); }
static void x87_db_50(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(2)); }
static void x87_db_51(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(3)); }
static void x87_db_52(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(4)); }
static void x87_db_53(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(5)); }
static void x87_db_54(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(6)); }
static void x87_db_55(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(7)); }
static void x87_db_56(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(0)); }
static void x87_db_57(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(1)); }
static void x87_db_58(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(2)); }
static void x87_db_59(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(3)); }
static void x87_db_60(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(4)); }
static void x87_db_61(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(5)); }
static void x87_db_62(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(6)); }
static void x87_db_63(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(7)); }
static void x87_dc_0(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,LDF64(A)); }
static void x87_dc_1(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,LDF64(A)); }
static void x87_dc_2(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,LDF64(A)); }
static void x87_dc_3(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,LDF64(A)); }
static void x87_dc_4(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,LDF64(A)); }
static void x87_dc_5(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,LDF64(A)); }
static void x87_dc_6(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,LDF64(A)); }
static void x87_dc_7(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,LDF64(A)); }
static void x87_dc_8(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,0); }
static void x87_dc_9(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,1); }
static void x87_dc_10(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,2); }
static void x87_dc_11(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,3); }
static void x87_dc_12(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,4); }
static void x87_dc_13(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,5); }
static void x87_dc_14(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,6); }
static void x87_dc_15(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,7); }
static void x87_dc_16(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,0); }
static void x87_dc_17(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,1); }
static void x87_dc_18(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,2); }
static void x87_dc_19(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,3); }
static void x87_dc_20(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,4); }
static void x87_dc_21(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,5); }
static void x87_dc_22(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,6); }
static void x87_dc_23(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,7); }
static void x87_dc_24(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(0)); }
static void x87_dc_25(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(1)); }
static void x87_dc_26(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(2)); }
static void x87_dc_27(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(3)); }
static void x87_dc_28(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(4)); }
static void x87_dc_29(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(5)); }
static void x87_dc_30(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(6)); }
static void x87_dc_31(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,ST(7)); }
static void x87_dc_32(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(0)); }
static void x87_dc_33(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(1)); }
static void x87_dc_34(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(2)); }
static void x87_dc_35(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(3)); }
static void x87_dc_36(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(4)); }
static void x87_dc_37(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(5)); }
static void x87_dc_38(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(6)); }
static void x87_dc_39(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,ST(7)); }
static void x87_dc_40(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,0); }
static void x87_dc_41(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,1); }
static void x87_dc_42(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,2); }
static void x87_dc_43(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,3); }
static void x87_dc_44(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,4); }
static void x87_dc_45(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,5); }
static void x87_dc_46(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,6); }
static void x87_dc_47(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,7); }
static void x87_dc_48(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,0); }
static void x87_dc_49(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,1); }
static void x87_dc_50(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,2); }
static void x87_dc_51(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,3); }
static void x87_dc_52(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,4); }
static void x87_dc_53(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,5); }
static void x87_dc_54(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,6); }
static void x87_dc_55(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,7); }
static void x87_dc_56(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,0); }
static void x87_dc_57(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,1); }
static void x87_dc_58(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,2); }
static void x87_dc_59(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,3); }
static void x87_dc_60(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,4); }
static void x87_dc_61(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,5); }
static void x87_dc_62(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,6); }
static void x87_dc_63(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,7); }
static void x87_dc_64(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,0); }
static void x87_dc_65(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,1); }
static void x87_dc_66(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,2); }
static void x87_dc_67(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,3); }
static void x87_dc_68(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,4); }
static void x87_dc_69(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,5); }
static void x87_dc_70(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,6); }
static void x87_dc_71(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,7); }
static void x87_dd_0(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,LDF64(A)); }
static void x87_dd_1(CPU *restrict c, uint32_t A) { (void)A; WR64(A,(uint64_t)(int64_t)ST(0)); FPOP(c); }
static void x87_dd_2(CPU *restrict c, uint32_t A) { (void)A; STF64(A,ST(0)); }
static void x87_dd_3(CPU *restrict c, uint32_t A) { (void)A; STF64(A,ST(0)); FPOP(c); }
static void x87_dd_7(CPU *restrict c, uint32_t A) { (void)A; WR16(A,FSW(c)); }
static void x87_dd_8(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_9(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_10(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_11(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_12(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_13(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_14(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_15(CPU *restrict c, uint32_t A) { (void)A;  }
static void x87_dd_24(CPU *restrict c, uint32_t A) { (void)A; ST(0)=ST(0); }
static void x87_dd_25(CPU *restrict c, uint32_t A) { (void)A; ST(1)=ST(0); }
static void x87_dd_26(CPU *restrict c, uint32_t A) { (void)A; ST(2)=ST(0); }
static void x87_dd_27(CPU *restrict c, uint32_t A) { (void)A; ST(3)=ST(0); }
static void x87_dd_28(CPU *restrict c, uint32_t A) { (void)A; ST(4)=ST(0); }
static void x87_dd_29(CPU *restrict c, uint32_t A) { (void)A; ST(5)=ST(0); }
static void x87_dd_30(CPU *restrict c, uint32_t A) { (void)A; ST(6)=ST(0); }
static void x87_dd_31(CPU *restrict c, uint32_t A) { (void)A; ST(7)=ST(0); }
static void x87_dd_32(CPU *restrict c, uint32_t A) { (void)A; ST(0)=ST(0); FPOP(c); }
static void x87_dd_33(CPU *restrict c, uint32_t A) { (void)A; ST(1)=ST(0); FPOP(c); }
static void x87_dd_34(CPU *restrict c, uint32_t A) { (void)A; ST(2)=ST(0); FPOP(c); }
static void x87_dd_35(CPU *restrict c, uint32_t A) { (void)A; ST(3)=ST(0); FPOP(c); }
static void x87_dd_36(CPU *restrict c, uint32_t A) { (void)A; ST(4)=ST(0); FPOP(c); }
static void x87_dd_37(CPU *restrict c, uint32_t A) { (void)A; ST(5)=ST(0); FPOP(c); }
static void x87_dd_38(CPU *restrict c, uint32_t A) { (void)A; ST(6)=ST(0); FPOP(c); }
static void x87_dd_39(CPU *restrict c, uint32_t A) { (void)A; ST(7)=ST(0); FPOP(c); }
static void x87_dd_40(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(0)); }
static void x87_dd_41(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(1)); }
static void x87_dd_42(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(2)); }
static void x87_dd_43(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(3)); }
static void x87_dd_44(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(4)); }
static void x87_dd_45(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(5)); }
static void x87_dd_46(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(6)); }
static void x87_dd_47(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(7)); }
static void x87_dd_48(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(0)); FPOP(c); }
static void x87_dd_49(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(1)); FPOP(c); }
static void x87_dd_50(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(2)); FPOP(c); }
static void x87_dd_51(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(3)); FPOP(c); }
static void x87_dd_52(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(4)); FPOP(c); }
static void x87_dd_53(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(5)); FPOP(c); }
static void x87_dd_54(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(6)); FPOP(c); }
static void x87_dd_55(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(7)); FPOP(c); }
static void x87_de_0(CPU *restrict c, uint32_t A) { (void)A; FARITH_ADD(c,(double)(int16_t)RD16(A)); }
static void x87_de_1(CPU *restrict c, uint32_t A) { (void)A; FARITH_MUL(c,(double)(int16_t)RD16(A)); }
static void x87_de_2(CPU *restrict c, uint32_t A) { (void)A; FARITH_COM(c,(double)(int16_t)RD16(A)); }
static void x87_de_3(CPU *restrict c, uint32_t A) { (void)A; FARITH_COMP(c,(double)(int16_t)RD16(A)); }
static void x87_de_4(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUB(c,(double)(int16_t)RD16(A)); }
static void x87_de_5(CPU *restrict c, uint32_t A) { (void)A; FARITH_SUBR(c,(double)(int16_t)RD16(A)); }
static void x87_de_6(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIV(c,(double)(int16_t)RD16(A)); }
static void x87_de_7(CPU *restrict c, uint32_t A) { (void)A; FARITH_DIVR(c,(double)(int16_t)RD16(A)); }
static void x87_de_8(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,0); FPOP(c); }
static void x87_de_9(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,1); FPOP(c); }
static void x87_de_10(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,2); FPOP(c); }
static void x87_de_11(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,3); FPOP(c); }
static void x87_de_12(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,4); FPOP(c); }
static void x87_de_13(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,5); FPOP(c); }
static void x87_de_14(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,6); FPOP(c); }
static void x87_de_15(CPU *restrict c, uint32_t A) { (void)A; FSTI_ADD(c,7); FPOP(c); }
static void x87_de_16(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,0); FPOP(c); }
static void x87_de_17(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,1); FPOP(c); }
static void x87_de_18(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,2); FPOP(c); }
static void x87_de_19(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,3); FPOP(c); }
static void x87_de_20(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,4); FPOP(c); }
static void x87_de_21(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,5); FPOP(c); }
static void x87_de_22(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,6); FPOP(c); }
static void x87_de_23(CPU *restrict c, uint32_t A) { (void)A; FSTI_MUL(c,7); FPOP(c); }
static void x87_de_33(CPU *restrict c, uint32_t A) { (void)A; FCOM(c,ST(0),ST(1)); FPOP(c); FPOP(c); }
static void x87_de_40(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,0); FPOP(c); }
static void x87_de_41(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,1); FPOP(c); }
static void x87_de_42(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,2); FPOP(c); }
static void x87_de_43(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,3); FPOP(c); }
static void x87_de_44(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,4); FPOP(c); }
static void x87_de_45(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,5); FPOP(c); }
static void x87_de_46(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,6); FPOP(c); }
static void x87_de_47(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUBR(c,7); FPOP(c); }
static void x87_de_48(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,0); FPOP(c); }
static void x87_de_49(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,1); FPOP(c); }
static void x87_de_50(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,2); FPOP(c); }
static void x87_de_51(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,3); FPOP(c); }
static void x87_de_52(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,4); FPOP(c); }
static void x87_de_53(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,5); FPOP(c); }
static void x87_de_54(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,6); FPOP(c); }
static void x87_de_55(CPU *restrict c, uint32_t A) { (void)A; FSTI_SUB(c,7); FPOP(c); }
static void x87_de_56(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,0); FPOP(c); }
static void x87_de_57(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,1); FPOP(c); }
static void x87_de_58(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,2); FPOP(c); }
static void x87_de_59(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,3); FPOP(c); }
static void x87_de_60(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,4); FPOP(c); }
static void x87_de_61(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,5); FPOP(c); }
static void x87_de_62(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,6); FPOP(c); }
static void x87_de_63(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIVR(c,7); FPOP(c); }
static void x87_de_64(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,0); FPOP(c); }
static void x87_de_65(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,1); FPOP(c); }
static void x87_de_66(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,2); FPOP(c); }
static void x87_de_67(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,3); FPOP(c); }
static void x87_de_68(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,4); FPOP(c); }
static void x87_de_69(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,5); FPOP(c); }
static void x87_de_70(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,6); FPOP(c); }
static void x87_de_71(CPU *restrict c, uint32_t A) { (void)A; FSTI_DIV(c,7); FPOP(c); }
static void x87_df_0(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,(double)(int16_t)RD16(A)); }
static void x87_df_2(CPU *restrict c, uint32_t A) { (void)A; WR16(A,FIST16(c,ST(0))); }
static void x87_df_3(CPU *restrict c, uint32_t A) { (void)A; WR16(A,FIST16(c,ST(0))); FPOP(c); }
static void x87_df_5(CPU *restrict c, uint32_t A) { (void)A; FPUSH(c,(double)(int64_t)RD64(A)); }
static void x87_df_7(CPU *restrict c, uint32_t A) { (void)A; WR64(A,FIST64(c,ST(0))); FPOP(c); }
static void x87_df_40(CPU *restrict c, uint32_t A) { (void)A; c->eax=(c->eax&0xFFFF0000u)|FSW(c); }
static void x87_df_48(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(0)); FPOP(c); }
static void x87_df_49(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(1)); FPOP(c); }
static void x87_df_50(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(2)); FPOP(c); }
static void x87_df_51(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(3)); FPOP(c); }
static void x87_df_52(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(4)); FPOP(c); }
static void x87_df_53(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(5)); FPOP(c); }
static void x87_df_54(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(6)); FPOP(c); }
static void x87_df_55(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(7)); FPOP(c); }
static void x87_df_56(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(0)); FPOP(c); }
static void x87_df_57(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(1)); FPOP(c); }
static void x87_df_58(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(2)); FPOP(c); }
static void x87_df_59(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(3)); FPOP(c); }
static void x87_df_60(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(4)); FPOP(c); }
static void x87_df_61(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(5)); FPOP(c); }
static void x87_df_62(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(6)); FPOP(c); }
static void x87_df_63(CPU *restrict c, uint32_t A) { (void)A; FCOMI(c,ST(0),ST(7)); FPOP(c); }
void *const XL_X87[8 * 72] = {
    (void *)x87_d8_0, (void *)x87_d8_1, (void *)x87_d8_2, (void *)x87_d8_3, (void *)x87_d8_4, (void *)x87_d8_5, (void *)x87_d8_6, (void *)x87_d8_7,
    (void *)x87_d8_8, (void *)x87_d8_9, (void *)x87_d8_10, (void *)x87_d8_11, (void *)x87_d8_12, (void *)x87_d8_13, (void *)x87_d8_14, (void *)x87_d8_15,
    (void *)x87_d8_16, (void *)x87_d8_17, (void *)x87_d8_18, (void *)x87_d8_19, (void *)x87_d8_20, (void *)x87_d8_21, (void *)x87_d8_22, (void *)x87_d8_23,
    (void *)x87_d8_24, (void *)x87_d8_25, (void *)x87_d8_26, (void *)x87_d8_27, (void *)x87_d8_28, (void *)x87_d8_29, (void *)x87_d8_30, (void *)x87_d8_31,
    (void *)x87_d8_32, (void *)x87_d8_33, (void *)x87_d8_34, (void *)x87_d8_35, (void *)x87_d8_36, (void *)x87_d8_37, (void *)x87_d8_38, (void *)x87_d8_39,
    (void *)x87_d8_40, (void *)x87_d8_41, (void *)x87_d8_42, (void *)x87_d8_43, (void *)x87_d8_44, (void *)x87_d8_45, (void *)x87_d8_46, (void *)x87_d8_47,
    (void *)x87_d8_48, (void *)x87_d8_49, (void *)x87_d8_50, (void *)x87_d8_51, (void *)x87_d8_52, (void *)x87_d8_53, (void *)x87_d8_54, (void *)x87_d8_55,
    (void *)x87_d8_56, (void *)x87_d8_57, (void *)x87_d8_58, (void *)x87_d8_59, (void *)x87_d8_60, (void *)x87_d8_61, (void *)x87_d8_62, (void *)x87_d8_63,
    (void *)x87_d8_64, (void *)x87_d8_65, (void *)x87_d8_66, (void *)x87_d8_67, (void *)x87_d8_68, (void *)x87_d8_69, (void *)x87_d8_70, (void *)x87_d8_71,
    (void *)x87_d9_0, 0, (void *)x87_d9_2, (void *)x87_d9_3, (void *)x87_d9_4, (void *)x87_d9_5, (void *)x87_d9_6, (void *)x87_d9_7,
    (void *)x87_d9_8, (void *)x87_d9_9, (void *)x87_d9_10, (void *)x87_d9_11, (void *)x87_d9_12, (void *)x87_d9_13, (void *)x87_d9_14, (void *)x87_d9_15,
    (void *)x87_d9_16, (void *)x87_d9_17, (void *)x87_d9_18, (void *)x87_d9_19, (void *)x87_d9_20, (void *)x87_d9_21, (void *)x87_d9_22, (void *)x87_d9_23,
    (void *)x87_d9_24, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_d9_40, (void *)x87_d9_41, 0, 0, (void *)x87_d9_44, (void *)x87_d9_45, 0, 0,
    (void *)x87_d9_48, (void *)x87_d9_49, (void *)x87_d9_50, (void *)x87_d9_51, (void *)x87_d9_52, (void *)x87_d9_53, (void *)x87_d9_54, 0,
    (void *)x87_d9_56, (void *)x87_d9_57, (void *)x87_d9_58, (void *)x87_d9_59, 0, (void *)x87_d9_61, 0, 0,
    (void *)x87_d9_64, 0, (void *)x87_d9_66, (void *)x87_d9_67, (void *)x87_d9_68, (void *)x87_d9_69, (void *)x87_d9_70, (void *)x87_d9_71,
    (void *)x87_da_0, (void *)x87_da_1, (void *)x87_da_2, (void *)x87_da_3, (void *)x87_da_4, (void *)x87_da_5, (void *)x87_da_6, (void *)x87_da_7,
    (void *)x87_da_8, (void *)x87_da_9, (void *)x87_da_10, (void *)x87_da_11, (void *)x87_da_12, (void *)x87_da_13, (void *)x87_da_14, (void *)x87_da_15,
    (void *)x87_da_16, (void *)x87_da_17, (void *)x87_da_18, (void *)x87_da_19, (void *)x87_da_20, (void *)x87_da_21, (void *)x87_da_22, (void *)x87_da_23,
    (void *)x87_da_24, (void *)x87_da_25, (void *)x87_da_26, (void *)x87_da_27, (void *)x87_da_28, (void *)x87_da_29, (void *)x87_da_30, (void *)x87_da_31,
    (void *)x87_da_32, (void *)x87_da_33, (void *)x87_da_34, (void *)x87_da_35, (void *)x87_da_36, (void *)x87_da_37, (void *)x87_da_38, (void *)x87_da_39,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, (void *)x87_da_49, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_db_0, (void *)x87_db_1, (void *)x87_db_2, (void *)x87_db_3, 0, (void *)x87_db_5, 0, (void *)x87_db_7,
    (void *)x87_db_8, (void *)x87_db_9, (void *)x87_db_10, (void *)x87_db_11, (void *)x87_db_12, (void *)x87_db_13, (void *)x87_db_14, (void *)x87_db_15,
    (void *)x87_db_16, (void *)x87_db_17, (void *)x87_db_18, (void *)x87_db_19, (void *)x87_db_20, (void *)x87_db_21, (void *)x87_db_22, (void *)x87_db_23,
    (void *)x87_db_24, (void *)x87_db_25, (void *)x87_db_26, (void *)x87_db_27, (void *)x87_db_28, (void *)x87_db_29, (void *)x87_db_30, (void *)x87_db_31,
    (void *)x87_db_32, (void *)x87_db_33, (void *)x87_db_34, (void *)x87_db_35, (void *)x87_db_36, (void *)x87_db_37, (void *)x87_db_38, (void *)x87_db_39,
    0, 0, (void *)x87_db_42, (void *)x87_db_43, 0, 0, 0, 0,
    (void *)x87_db_48, (void *)x87_db_49, (void *)x87_db_50, (void *)x87_db_51, (void *)x87_db_52, (void *)x87_db_53, (void *)x87_db_54, (void *)x87_db_55,
    (void *)x87_db_56, (void *)x87_db_57, (void *)x87_db_58, (void *)x87_db_59, (void *)x87_db_60, (void *)x87_db_61, (void *)x87_db_62, (void *)x87_db_63,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_dc_0, (void *)x87_dc_1, (void *)x87_dc_2, (void *)x87_dc_3, (void *)x87_dc_4, (void *)x87_dc_5, (void *)x87_dc_6, (void *)x87_dc_7,
    (void *)x87_dc_8, (void *)x87_dc_9, (void *)x87_dc_10, (void *)x87_dc_11, (void *)x87_dc_12, (void *)x87_dc_13, (void *)x87_dc_14, (void *)x87_dc_15,
    (void *)x87_dc_16, (void *)x87_dc_17, (void *)x87_dc_18, (void *)x87_dc_19, (void *)x87_dc_20, (void *)x87_dc_21, (void *)x87_dc_22, (void *)x87_dc_23,
    (void *)x87_dc_24, (void *)x87_dc_25, (void *)x87_dc_26, (void *)x87_dc_27, (void *)x87_dc_28, (void *)x87_dc_29, (void *)x87_dc_30, (void *)x87_dc_31,
    (void *)x87_dc_32, (void *)x87_dc_33, (void *)x87_dc_34, (void *)x87_dc_35, (void *)x87_dc_36, (void *)x87_dc_37, (void *)x87_dc_38, (void *)x87_dc_39,
    (void *)x87_dc_40, (void *)x87_dc_41, (void *)x87_dc_42, (void *)x87_dc_43, (void *)x87_dc_44, (void *)x87_dc_45, (void *)x87_dc_46, (void *)x87_dc_47,
    (void *)x87_dc_48, (void *)x87_dc_49, (void *)x87_dc_50, (void *)x87_dc_51, (void *)x87_dc_52, (void *)x87_dc_53, (void *)x87_dc_54, (void *)x87_dc_55,
    (void *)x87_dc_56, (void *)x87_dc_57, (void *)x87_dc_58, (void *)x87_dc_59, (void *)x87_dc_60, (void *)x87_dc_61, (void *)x87_dc_62, (void *)x87_dc_63,
    (void *)x87_dc_64, (void *)x87_dc_65, (void *)x87_dc_66, (void *)x87_dc_67, (void *)x87_dc_68, (void *)x87_dc_69, (void *)x87_dc_70, (void *)x87_dc_71,
    (void *)x87_dd_0, (void *)x87_dd_1, (void *)x87_dd_2, (void *)x87_dd_3, 0, 0, 0, (void *)x87_dd_7,
    (void *)x87_dd_8, (void *)x87_dd_9, (void *)x87_dd_10, (void *)x87_dd_11, (void *)x87_dd_12, (void *)x87_dd_13, (void *)x87_dd_14, (void *)x87_dd_15,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_dd_24, (void *)x87_dd_25, (void *)x87_dd_26, (void *)x87_dd_27, (void *)x87_dd_28, (void *)x87_dd_29, (void *)x87_dd_30, (void *)x87_dd_31,
    (void *)x87_dd_32, (void *)x87_dd_33, (void *)x87_dd_34, (void *)x87_dd_35, (void *)x87_dd_36, (void *)x87_dd_37, (void *)x87_dd_38, (void *)x87_dd_39,
    (void *)x87_dd_40, (void *)x87_dd_41, (void *)x87_dd_42, (void *)x87_dd_43, (void *)x87_dd_44, (void *)x87_dd_45, (void *)x87_dd_46, (void *)x87_dd_47,
    (void *)x87_dd_48, (void *)x87_dd_49, (void *)x87_dd_50, (void *)x87_dd_51, (void *)x87_dd_52, (void *)x87_dd_53, (void *)x87_dd_54, (void *)x87_dd_55,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_de_0, (void *)x87_de_1, (void *)x87_de_2, (void *)x87_de_3, (void *)x87_de_4, (void *)x87_de_5, (void *)x87_de_6, (void *)x87_de_7,
    (void *)x87_de_8, (void *)x87_de_9, (void *)x87_de_10, (void *)x87_de_11, (void *)x87_de_12, (void *)x87_de_13, (void *)x87_de_14, (void *)x87_de_15,
    (void *)x87_de_16, (void *)x87_de_17, (void *)x87_de_18, (void *)x87_de_19, (void *)x87_de_20, (void *)x87_de_21, (void *)x87_de_22, (void *)x87_de_23,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, (void *)x87_de_33, 0, 0, 0, 0, 0, 0,
    (void *)x87_de_40, (void *)x87_de_41, (void *)x87_de_42, (void *)x87_de_43, (void *)x87_de_44, (void *)x87_de_45, (void *)x87_de_46, (void *)x87_de_47,
    (void *)x87_de_48, (void *)x87_de_49, (void *)x87_de_50, (void *)x87_de_51, (void *)x87_de_52, (void *)x87_de_53, (void *)x87_de_54, (void *)x87_de_55,
    (void *)x87_de_56, (void *)x87_de_57, (void *)x87_de_58, (void *)x87_de_59, (void *)x87_de_60, (void *)x87_de_61, (void *)x87_de_62, (void *)x87_de_63,
    (void *)x87_de_64, (void *)x87_de_65, (void *)x87_de_66, (void *)x87_de_67, (void *)x87_de_68, (void *)x87_de_69, (void *)x87_de_70, (void *)x87_de_71,
    (void *)x87_df_0, 0, (void *)x87_df_2, (void *)x87_df_3, 0, (void *)x87_df_5, 0, (void *)x87_df_7,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_df_40, 0, 0, 0, 0, 0, 0, 0,
    (void *)x87_df_48, (void *)x87_df_49, (void *)x87_df_50, (void *)x87_df_51, (void *)x87_df_52, (void *)x87_df_53, (void *)x87_df_54, (void *)x87_df_55,
    (void *)x87_df_56, (void *)x87_df_57, (void *)x87_df_58, (void *)x87_df_59, (void *)x87_df_60, (void *)x87_df_61, (void *)x87_df_62, (void *)x87_df_63,
    0, 0, 0, 0, 0, 0, 0, 0,
};
