"""Recompilador estático x86-32 -> C.

Uso: python gen.py <Pure.exe> <analysis.json> <pasta_saida> [--per-file N]

Lê o executável do próprio usuário e a análise gerada por analyze.py e
escreve arquivos C em <pasta_saida>. Esses arquivos são derivados do jogo
e NUNCA devem ser versionados.
"""
import argparse
import collections
import json
import os

import pefile
from capstone import CS_ARCH_X86, CS_MODE_32, Cs
from capstone.x86 import (
    X86_OP_IMM,
    X86_OP_MEM,
    X86_OP_REG,
    X86_REG_FS,
    X86_REG_GS,
    X86_REG_INVALID,
)

REG32 = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"]
REG16 = {"ax": "eax", "cx": "ecx", "dx": "edx", "bx": "ebx", "sp": "esp",
         "bp": "ebp", "si": "esi", "di": "edi"}
REG8L = {"al": "eax", "cl": "ecx", "dl": "edx", "bl": "ebx"}
REG8H = {"ah": "eax", "ch": "ecx", "dh": "edx", "bh": "ebx"}
MASK = {1: "0xFFu", 2: "0xFFFFu", 4: "0xFFFFFFFFu"}
CTYPE = {1: "uint8_t", 2: "uint16_t", 4: "uint32_t"}
STYPE = {1: "int8_t", 2: "int16_t", 4: "int32_t"}

CC = {
    "o": "c->of", "no": "!c->of",
    "b": "c->cf", "ae": "!c->cf",
    "e": "c->zf", "ne": "!c->zf",
    "be": "(c->cf|c->zf)", "a": "!(c->cf|c->zf)",
    "s": "c->sf", "ns": "!c->sf",
    "p": "PF(c)", "np": "!PF(c)",
    "l": "(c->sf!=c->of)", "ge": "(c->sf==c->of)",
    "le": "(c->zf|(c->sf!=c->of))", "g": "!(c->zf|(c->sf!=c->of))",
}


class Unsupported(Exception):
    pass


class FuncGen:
    def __init__(self, g, faddr, blocks, extra=()):
        self.g = g
        self.faddr = faddr
        self.extra = sorted(extra)
        self.blocks = blocks
        self.starts = {a for a, _ in blocks}
        self.out = []
        self.ins = None

    # ---------- operandos ----------
    def addr(self, op):
        m = op.mem
        parts = []
        if m.base != X86_REG_INVALID:
            parts.append("c->" + self.g.md.reg_name(m.base))
        if m.index != X86_REG_INVALID:
            r = "c->" + self.g.md.reg_name(m.index)
            parts.append(f"{r}*{m.scale}u" if m.scale != 1 else r)
        if m.disp or not parts:
            parts.append(f"0x{m.disp & 0xFFFFFFFF:x}u")
        e = "+".join(parts)
        if m.segment == X86_REG_FS:
            e = f"c->fs_base+{e}"
        elif m.segment == X86_REG_GS:
            raise Unsupported("gs")
        return f"(uint32_t)({e})"

    def rd(self, op, size=None):
        size = size or op.size
        if op.type == X86_OP_IMM:
            return f"0x{op.imm & ((1 << (8 * size)) - 1):x}u"
        if op.type == X86_OP_REG:
            n = self.g.md.reg_name(op.reg)
            if n in REG32:
                return f"c->{n}"
            if n in REG16:
                return f"(c->{REG16[n]}&0xFFFFu)"
            if n in REG8L:
                return f"(c->{REG8L[n]}&0xFFu)"
            if n in REG8H:
                return f"((c->{REG8H[n]}>>8)&0xFFu)"
            raise Unsupported("reg " + n)
        if op.type == X86_OP_MEM:
            return f"RD{8 * size}({self.addr(op)})"
        raise Unsupported("op")

    def wr(self, op, val, size=None):
        size = size or op.size
        if op.type == X86_OP_REG:
            n = self.g.md.reg_name(op.reg)
            if n in REG32:
                return f"c->{n}=(uint32_t)({val});"
            if n in REG16:
                r = REG16[n]
                return f"c->{r}=(c->{r}&0xFFFF0000u)|((uint32_t)({val})&0xFFFFu);"
            if n in REG8L:
                r = REG8L[n]
                return f"c->{r}=(c->{r}&0xFFFFFF00u)|((uint32_t)({val})&0xFFu);"
            if n in REG8H:
                r = REG8H[n]
                return f"c->{r}=(c->{r}&0xFFFF00FFu)|(((uint32_t)({val})&0xFFu)<<8);"
            raise Unsupported("reg " + n)
        if op.type == X86_OP_MEM:
            return f"WR{8 * size}({self.addr(op)},{val});"
        raise Unsupported("wr")

    def rw(self, op, expr_fn):
        """Lê/modifica/escreve o operando, calculando o endereço uma vez."""
        size = op.size
        if op.type == X86_OP_MEM:
            a = self.addr(op)
            return (f"{{uint32_t A={a}; uint32_t v=RD{8*size}(A); "
                    f"WR{8*size}(A,{expr_fn('v')});}}")
        return self.wr(op, expr_fn(self.rd(op)))

    # ---------- emissão ----------
    def e(self, s):
        self.out.append("  " + s)

    def goto_or_tail(self, target):
        if target in self.starts:
            return f"goto L_{target:x};"
        return self.g.tail(target)

    def gen(self):
        if self.extra:
            # corpo único com várias entradas, escolhidas por um switch
            self.out.append(f"static void B_{self.faddr:x}(CPU *c, uint32_t entry) {{")
            cases = " ".join(f"case 0x{t:x}u: goto L_{t:x};" for t in self.extra)
            self.e(f"switch (entry) {{ {cases} default: break; }}")
        else:
            self.out.append(f"void F_{self.faddr:x}(CPU *c) {{")
        if self.faddr != self.blocks[0][0]:
            self.e(f"goto L_{self.faddr:x};")
        for i, (baddr, bsize) in enumerate(self.blocks):
            self.out.append(f" L_{baddr:x}:;")
            insns = self.decode_block(baddr, bsize)
            ended = False
            for ins in insns:
                self.ins = ins
                ended = False
                try:
                    ended = self.insn(ins)
                except Unsupported as ex:
                    self.g.unsup[ins.mnemonic] += 1
                    self.e(f'UNIMPL(c,0x{ins.address:x}u,"{ins.mnemonic} {ins.op_str} ({ex})");')
                    ended = True
            if not ended:
                nxt = baddr + bsize
                if insns:
                    last = insns[-1]
                    nxt = last.address + last.size
                follow = self.blocks[i + 1][0] if i + 1 < len(self.blocks) else None
                if follow != nxt:
                    self.e(self.goto_or_tail(nxt))
        self.out.append("}")
        if self.extra:
            for t in [self.faddr] + self.extra:
                self.out.append(f"void F_{t:x}(CPU *c) {{ B_{self.faddr:x}(c, 0x{t:x}u); }}")
        return "\n".join(self.out)

    def decode_block(self, baddr, bsize):
        """Decodifica o bloco sem confiar cegamente no tamanho do angr: se ele
        cortou uma instrução ao meio, segue até um limite válido."""
        out = []
        a = baddr
        end = baddr + bsize
        while True:
            ins = next(self.g.md.disasm(self.g.code(a, 16), a, 1), None)
            if ins is None:
                break
            out.append(ins)
            a += ins.size
            m = ins.mnemonic
            if m in ("ret", "jmp", "hlt", "int3", "repz ret", "rep ret", "iretd", "ljmp") or m.startswith("j"):
                break
            if a >= end and (a in self.starts or a == end):
                break
            if len(out) > 4000:
                break
        return out

    # ---------- instruções ----------
    def insn(self, ins):
        """Emite C para uma instrução. Retorna True se ela encerra o fluxo."""
        m = ins.mnemonic
        ops = ins.operands
        nxt = ins.address + ins.size
        e = self.e

        if m.startswith("f") and ins.opcode[0] in (0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF):
            return self.g.x87.emit(self, ins)
        if m in ("wait", "fwait", "nop", "pause", "int3") and m != "int3":
            return False
        if m == "int3":
            e(f'UNIMPL(c,0x{ins.address:x}u,"int3");')
            return True

        if m in ("repz ret", "rep ret", "bnd ret"):
            m = "ret"
        if m.startswith("lock "):
            m = m[5:]
            return self.atomic(m, ops)

        if m == "mov":
            e(self.wr(ops[0], self.rd(ops[1])))
        elif m in ("movzx",):
            e(self.wr(ops[0], self.rd(ops[1])))
        elif m == "movsx":
            s = ops[1].size
            e(self.wr(ops[0], f"(uint32_t)(int32_t)({STYPE[s]})({self.rd(ops[1])})"))
        elif m == "lea":
            e(self.wr(ops[0], self.addr(ops[1]).replace("c->fs_base+", "")))
        elif m == "push":
            v = self.rd(ops[0])
            if ops[0].size == 2:
                e(f"{{uint32_t v={v}; c->esp-=2; WR16(c->esp,v);}}")
            else:
                e(f"{{uint32_t v={v}; c->esp-=4; WR32(c->esp,v);}}")
        elif m == "pop":
            if ops[0].size == 2:
                e(f"{{uint32_t v=RD16(c->esp); c->esp+=2; {self.wr(ops[0], 'v')}}}")
            else:
                # pop esp / pop [esp+x] usam o esp já incrementado
                e(f"{{uint32_t v=RD32(c->esp); c->esp+=4; {self.wr(ops[0], 'v')}}}")
        elif m == "pushal":
            e("PUSHAD(c);")
        elif m == "popal":
            e("POPAD(c);")
        elif m == "pushfd":
            e("{uint32_t v=GETFLAGS(c); c->esp-=4; WR32(c->esp,v);}")
        elif m == "popfd":
            e("{uint32_t v=RD32(c->esp); c->esp+=4; SETFLAGS(c,v);}")
        elif m in ("add", "sub", "adc", "sbb", "and", "or", "xor", "cmp", "test"):
            s = ops[0].size
            b = self.rd(ops[1], s)
            if ops[1].type == X86_OP_IMM:
                b = f"0x{ops[1].imm & ((1 << (8 * s)) - 1):x}u"
            fn = {"add": "ADD", "sub": "SUB", "adc": "ADC", "sbb": "SBB",
                  "and": "AND", "or": "OR", "xor": "XOR", "cmp": "SUB", "test": "AND"}[m]
            if (m in ("xor", "sub")) and ops[0].type == X86_OP_REG and ops[1].type == X86_OP_REG \
                    and ops[0].reg == ops[1].reg:
                e(self.wr(ops[0], "0"))
                e(f"c->cf=0;c->of=0;c->zf=1;c->sf=0;c->pfres=0;")
            elif m in ("cmp", "test"):
                e(f"{fn}{8*s}(c,{self.rd(ops[0])},{b});")
            else:
                e(self.rw(ops[0], lambda v: f"{fn}{8*s}(c,{v},{b})"))
        elif m in ("inc", "dec", "neg", "not"):
            s = ops[0].size
            fn = {"inc": "INC", "dec": "DEC", "neg": "NEG", "not": "NOT"}[m]
            if m == "not":
                e(self.rw(ops[0], lambda v: f"(~({v}))"))
            else:
                e(self.rw(ops[0], lambda v: f"{fn}{8*s}(c,{v})"))
        elif m in ("shl", "sal", "shr", "sar", "rol", "ror", "rcl", "rcr"):
            s = ops[0].size
            cnt = self.rd(ops[1], 1) if len(ops) > 1 else "1u"
            fn = {"shl": "SHL", "sal": "SHL", "shr": "SHR", "sar": "SAR",
                  "rol": "ROL", "ror": "ROR", "rcl": "RCL", "rcr": "RCR"}[m]
            e(self.rw(ops[0], lambda v: f"{fn}{8*s}(c,{v},{cnt})"))
        elif m in ("shld", "shrd"):
            s = ops[0].size
            if s != 4:
                raise Unsupported("shxd16")
            cnt = self.rd(ops[2], 1)
            fn = m.upper()
            e(self.rw(ops[0], lambda v: f"{fn}32(c,{v},{self.rd(ops[1])},{cnt})"))
        elif m == "imul":
            if len(ops) == 1:
                s = ops[0].size
                e(f"IMUL1_{8*s}(c,{self.rd(ops[0])});")
            elif len(ops) == 2:
                s = ops[0].size
                e(self.wr(ops[0], f"IMUL{8*s}(c,{self.rd(ops[0])},{self.rd(ops[1])})"))
            else:
                s = ops[0].size
                e(self.wr(ops[0], f"IMUL{8*s}(c,{self.rd(ops[1])},{self.rd(ops[2], s)})"))
        elif m == "mul":
            e(f"MUL1_{8*ops[0].size}(c,{self.rd(ops[0])});")
        elif m == "div":
            e(f"DIV_{8*ops[0].size}(c,{self.rd(ops[0])});")
        elif m == "idiv":
            e(f"IDIV_{8*ops[0].size}(c,{self.rd(ops[0])});")
        elif m == "cdq":
            e("c->edx=((int32_t)c->eax<0)?0xFFFFFFFFu:0;")
        elif m == "cwde":
            e("c->eax=(uint32_t)(int32_t)(int16_t)c->eax;")
        elif m == "cbw":
            e("c->eax=(c->eax&0xFFFF0000u)|((uint32_t)(int16_t)(int8_t)c->eax&0xFFFFu);")
        elif m == "cwd":
            e("c->edx=(c->edx&0xFFFF0000u)|(((int16_t)c->eax<0)?0xFFFFu:0);")
        elif m == "xchg":
            if ops[0].type == X86_OP_MEM or ops[1].type == X86_OP_MEM:
                mo, ro = (ops[0], ops[1]) if ops[0].type == X86_OP_MEM else (ops[1], ops[0])
                s = mo.size
                e(f"{{uint32_t A={self.addr(mo)}; uint32_t v=XCHG{8*s}(A,{self.rd(ro)}); {self.wr(ro, 'v')}}}")
            else:
                e(f"{{uint32_t t={self.rd(ops[0])}; {self.wr(ops[0], self.rd(ops[1]))} {self.wr(ops[1], 't')}}}")
        elif m == "xadd":
            return self.atomic("xadd", ops, locked=False)
        elif m == "cmpxchg":
            return self.atomic("cmpxchg", ops, locked=False)
        elif m == "bswap":
            e(self.wr(ops[0], f"__builtin_bswap32({self.rd(ops[0])})"))
        elif m in ("bt", "bts", "btr", "btc"):
            s = ops[0].size
            if ops[0].type == X86_OP_MEM and ops[1].type == X86_OP_REG:
                raise Unsupported("bt mem,reg")
            bit = f"(({self.rd(ops[1], s)})&{8*s-1}u)"
            e(f"c->cf=(({self.rd(ops[0])})>>{bit})&1u;")
            if m != "bt":
                op = {"bts": "|(1u<<B)", "btr": "&~(1u<<B)", "btc": "^(1u<<B)"}[m]
                e(f"{{uint32_t B={bit}; " + self.rw(ops[0], lambda v: f"({v}){op}") + "}")
        elif m in ("bsf", "bsr"):
            v = self.rd(ops[1])
            fn = "__builtin_ctz" if m == "bsf" else "31-__builtin_clz"
            e(f"{{uint32_t v={v}; c->zf=(v==0); if(v) {{ {self.wr(ops[0], f'{fn}(v)')} }}}}")
        elif m.startswith("set"):
            e(self.wr(ops[0], f"({CC[m[3:]]})?1u:0u"))
        elif m.startswith("cmov"):
            e(f"if({CC[m[4:]]}) {{ {self.wr(ops[0], self.rd(ops[1]))} }}")
        elif m == "leave":
            e("c->esp=c->ebp; c->ebp=RD32(c->esp); c->esp+=4;")
        elif m == "sahf":
            e("SAHF(c);")
        elif m == "lahf":
            e("LAHF(c);")
        elif m in ("clc", "stc", "cmc", "cld", "std"):
            e({"clc": "c->cf=0;", "stc": "c->cf=1;", "cmc": "c->cf^=1;",
               "cld": "c->df=0;", "std": "c->df=1;"}[m])
        elif m == "cpuid":
            e("CPUID(c);")
        elif m == "rdtsc":
            e("RDTSC(c);")
        elif self.strop(ins):
            pass
        elif m == "ret":
            n = ops[0].imm if ops else 0
            e(f"c->esp+={4 + n}u; return;")
            return True
        elif m == "call":
            if ops[0].type == X86_OP_IMM:
                t = ops[0].imm & 0xFFFFFFFF
                e(f"PUSH(c,0x{nxt:x}u); {self.g.call(t)}")
            else:
                e(f"{{uint32_t t={self.rd(ops[0])}; PUSH(c,0x{nxt:x}u); CALL_IND(c,t);}}")
            return False
        elif m == "jmp":
            if ops[0].type == X86_OP_IMM:
                e(self.goto_or_tail(ops[0].imm & 0xFFFFFFFF))
            else:
                tbl = self.g.jt.get(ins.address)
                inner = [t for t in (tbl or []) if t in self.starts]
                if inner:
                    cases = " ".join(f"case 0x{t:x}u: goto L_{t:x};" for t in sorted(set(inner)))
                    e(f"{{uint32_t t={self.rd(ops[0])}; switch(t) {{ {cases} default: CALL_IND(c,t); return; }}}}")
                else:
                    e(f"{{uint32_t t={self.rd(ops[0])}; CALL_IND(c,t); return;}}")
            return True
        elif m.startswith("j"):
            cc = m[1:]
            t = ops[0].imm & 0xFFFFFFFF
            if cc in CC:
                e(f"if({CC[cc]}) {self.goto_or_tail(t)}")
            elif cc == "ecxz":
                e(f"if(c->ecx==0) {self.goto_or_tail(t)}")
            elif cc == "cxz":
                e(f"if((c->ecx&0xFFFF)==0) {self.goto_or_tail(t)}")
            else:
                raise Unsupported("jcc")
        elif m in ("loop", "loope", "loopne"):
            t = ops[0].imm & 0xFFFFFFFF
            cond = {"loop": "c->ecx", "loope": "c->ecx&&c->zf", "loopne": "c->ecx&&!c->zf"}[m]
            e(f"c->ecx--; if({cond}) {self.goto_or_tail(t)}")
        else:
            raise Unsupported("mnemonic")
        return False

    def atomic(self, m, ops, locked=True):
        e = self.e
        s = ops[0].size
        if ops[0].type != X86_OP_MEM:
            if m == "xadd":
                e(f"{{uint32_t a={self.rd(ops[0])}, b={self.rd(ops[1])}; {self.wr(ops[1], 'a')} {self.wr(ops[0], f'ADD{8*s}(c,a,b)')}}}")
                return False
            if m == "cmpxchg":
                acc = {1: "(c->eax&0xFFu)", 2: "(c->eax&0xFFFFu)", 4: "c->eax"}[s]
                e(f"{{uint32_t d={self.rd(ops[0])}; SUB{8*s}(c,{acc},d); if(c->zf) {{ {self.wr(ops[0], self.rd(ops[1]))} }} else {{ c->eax=d; }}}}")
                return False
            return self.insn_plain(m, ops)
        a = self.addr(ops[0])
        if m == "xadd":
            e(f"{{uint32_t A={a}; uint32_t b={self.rd(ops[1])}; uint32_t old=XADD{8*s}(A,b); ADD{8*s}(c,old,b); {self.wr(ops[1], 'old')}}}")
        elif m == "cmpxchg":
            e(f"{{uint32_t A={a}; CMPXCHG{8*s}(c,A,{self.rd(ops[1])});}}")
        elif m in ("inc", "dec", "add", "sub", "or", "and", "xor"):
            b = "1u" if m in ("inc", "dec") else self.rd(ops[1], s)
            op = {"inc": "ADD", "dec": "SUB", "add": "ADD", "sub": "SUB",
                  "or": "OR", "and": "AND", "xor": "XOR"}[m]
            keepcf = "uint32_t cf=c->cf; " if m in ("inc", "dec") else ""
            restore = " c->cf=cf;" if m in ("inc", "dec") else ""
            e(f"{{uint32_t A={a}; {keepcf}ATOMIC_RMW{8*s}(c,A,{op},{b});{restore}}}")
        elif m == "xchg":
            e(f"{{uint32_t A={a}; uint32_t v=XCHG{8*s}(A,{self.rd(ops[1])}); {self.wr(ops[1], 'v')}}}")
        else:
            raise Unsupported("lock " + m)
        return False

    def insn_plain(self, m, ops):
        raise Unsupported("lock reg")

    def strop(self, ins):
        m = ins.mnemonic
        rep = ""
        for p in ("rep ", "repe ", "repne ", "repz ", "repnz "):
            if m.startswith(p):
                rep = p.strip()
                m = m[len(p):]
        if ins.opcode[0] == 0x0F:
            return False
        if m.startswith(("movs", "stos", "lods", "cmps", "scas")) and m not in ("movsx", "movss", "movsd_sse"):
            if m in ("movsd",) and ins.opcode[0] != 0xA5:
                return False  # movsd SSE
            if m.startswith("movsx"):
                return False
            sz = {"b": 1, "w": 2, "d": 4}[m[-1]]
            kind = m[:4]
            r = {"": "0", "rep": "1", "repe": "2", "repz": "2", "repne": "3", "repnz": "3"}[rep]
            self.e(f"STR_{kind.upper()}(c,{sz},{r});")
            return True
        return False


class X87:
    """Tradução da FPU x87 pela codificação de opcode, sem ambiguidades."""

    ARITH = ["ADD", "MUL", "COM", "COMP", "SUB", "SUBR", "DIV", "DIVR"]

    def emit(self, fg, ins):
        e = fg.e
        op0 = ins.opcode[0]
        modrm = ins.modrm
        mod = modrm >> 6
        reg = (modrm >> 3) & 7
        rm = modrm & 7
        mem = None
        for o in ins.operands:
            if o.type == X86_OP_MEM:
                mem = fg.addr(o)
        if mod != 3 and mem is None:
            raise Unsupported("x87 mem")
        if mod != 3:
            A = mem
            if op0 in (0xD8, 0xDC, 0xDA, 0xDE):
                load = {0xD8: f"LDF32({A})", 0xDC: f"LDF64({A})",
                        0xDA: f"(double)(int32_t)RD32({A})", 0xDE: f"(double)(int16_t)RD16({A})"}[op0]
                e(f"FARITH_{self.ARITH[reg]}(c,{load});")
                return False
            tbl = {
                (0xD9, 0): f"FPUSH(c,LDF32({A}));",
                (0xD9, 2): f"STF32({A},ST(0));",
                (0xD9, 3): f"STF32({A},ST(0)); FPOP(c);",
                (0xD9, 5): f"FLDCW(c,RD16({A}));",
                (0xD9, 7): f"WR16({A},c->fcw);",
                (0xD9, 4): "/* fldenv ignorado */",
                (0xD9, 6): f"FSTENV(c,{A});",
                (0xDD, 0): f"FPUSH(c,LDF64({A}));",
                (0xDD, 2): f"STF64({A},ST(0));",
                (0xDD, 3): f"STF64({A},ST(0)); FPOP(c);",
                (0xDD, 7): f"WR16({A},FSW(c));",
                (0xDB, 0): f"FPUSH(c,(double)(int32_t)RD32({A}));",
                (0xDB, 1): f"WR32({A},(uint32_t)(int32_t)ST(0)); FPOP(c);",
                (0xDB, 2): f"WR32({A},FIST32(c,ST(0)));",
                (0xDB, 3): f"WR32({A},FIST32(c,ST(0))); FPOP(c);",
                (0xDB, 5): f"FPUSH(c,LDF80({A}));",
                (0xDB, 7): f"STF80({A},ST(0)); FPOP(c);",
                (0xDF, 0): f"FPUSH(c,(double)(int16_t)RD16({A}));",
                (0xDF, 2): f"WR16({A},FIST16(c,ST(0)));",
                (0xDF, 3): f"WR16({A},FIST16(c,ST(0))); FPOP(c);",
                (0xDF, 5): f"FPUSH(c,(double)(int64_t)RD64({A}));",
                (0xDF, 7): f"WR64({A},FIST64(c,ST(0))); FPOP(c);",
                (0xDD, 1): f"WR64({A},(uint64_t)(int64_t)ST(0)); FPOP(c);",
            }
            s = tbl.get((op0, reg))
            if s is None:
                raise Unsupported("x87 mem form")
            e(s)
            return False
        i = rm
        if op0 == 0xD8:
            e(f"FARITH_{self.ARITH[reg]}(c,ST({i}));")
        elif op0 == 0xDC:
            # destino ST(i): add, mul, (com), (comp), subr, sub, divr, div
            opn = {0: "ADD", 1: "MUL", 2: "COM", 3: "COMP", 4: "SUBR", 5: "SUB", 6: "DIVR", 7: "DIV"}[reg]
            if opn in ("COM", "COMP"):
                e(f"FARITH_{opn}(c,ST({i}));")
            else:
                e(f"FSTI_{opn}(c,{i});")
        elif op0 == 0xDE:
            if reg == 3 and i == 1:
                e("FCOM(c,ST(0),ST(1)); FPOP(c); FPOP(c);")
            else:
                opn = {0: "ADD", 1: "MUL", 4: "SUBR", 5: "SUB", 6: "DIVR", 7: "DIV"}.get(reg)
                if not opn:
                    raise Unsupported("x87 DE")
                e(f"FSTI_{opn}(c,{i}); FPOP(c);")
        elif op0 == 0xD9:
            if reg == 0:
                e(f"{{double v=ST({i}); FPUSH(c,v);}}")
            elif reg == 1:
                e(f"{{double t=ST(0); ST(0)=ST({i}); ST({i})=t;}}")
            elif modrm == 0xD0:
                pass  # fnop
            else:
                single = {
                    0xE0: "ST(0)=-ST(0);", 0xE1: "ST(0)=fabs(ST(0));",
                    0xE4: "FCOM(c,ST(0),0.0);", 0xE5: "FXAM(c);",
                    0xE8: "FPUSH(c,1.0);", 0xE9: "FPUSH(c,3.321928094887362347870);",
                    0xEA: "FPUSH(c,1.442695040888963407360);", 0xEB: "FPUSH(c,3.141592653589793238463);",
                    0xEC: "FPUSH(c,0.301029995663981195214);", 0xED: "FPUSH(c,0.693147180559945309417);",
                    0xEE: "FPUSH(c,0.0);",
                    0xF0: "ST(0)=exp2(ST(0))-1.0;",
                    0xF1: "ST(1)=ST(1)*log2(ST(0)); FPOP(c);",
                    0xF2: "ST(0)=tan(ST(0)); FPUSH(c,1.0);",
                    0xF3: "ST(1)=atan2(ST(1),ST(0)); FPOP(c);",
                    0xF8: "FPREM(c);", 0xF5: "FPREM(c);",
                    0xFA: "ST(0)=sqrt(ST(0));",
                    0xFB: "{double v=ST(0); ST(0)=sin(v); FPUSH(c,cos(v));}",
                    0xFC: "ST(0)=FRND(c,ST(0));",
                    0xFD: "ST(0)=ldexp(ST(0),(int)trunc(ST(1)));",
                    0xFE: "ST(0)=sin(ST(0));", 0xFF: "ST(0)=cos(ST(0));",
                }.get(modrm)
                if single is None:
                    raise Unsupported("x87 D9")
                e(single)
        elif op0 == 0xDD:
            if reg == 0:
                pass  # ffree
            elif reg == 2:
                e(f"ST({i})=ST(0);")
            elif reg == 3:
                e(f"ST({i})=ST(0); FPOP(c);")
            elif reg == 4:
                e(f"FCOM(c,ST(0),ST({i}));")
            elif reg == 5:
                e(f"FCOM(c,ST(0),ST({i})); FPOP(c);")
            else:
                raise Unsupported("x87 DD")
        elif op0 == 0xDA:
            if modrm == 0xE9:
                e("FCOM(c,ST(0),ST(1)); FPOP(c); FPOP(c);")
            else:
                cond = {0: "c->cf", 1: "c->zf", 2: "(c->cf|c->zf)", 3: "PF(c)"}.get(reg)
                if cond is None:
                    raise Unsupported("x87 DA")
                e(f"if({cond}) ST(0)=ST({i});")
        elif op0 == 0xDB:
            if modrm in (0xE2, 0xE3):
                e("FNINIT(c);" if modrm == 0xE3 else "c->fsw_cc=0;")
            elif reg in (5, 6):
                e(f"FCOMI(c,ST(0),ST({i}));")
            else:
                cond = {0: "!c->cf", 1: "!c->zf", 2: "!(c->cf|c->zf)", 3: "!PF(c)"}.get(reg)
                if cond is None:
                    raise Unsupported("x87 DB")
                e(f"if({cond}) ST(0)=ST({i});")
        elif op0 == 0xDF:
            if modrm == 0xE0:
                e("c->eax=(c->eax&0xFFFF0000u)|FSW(c);")
            elif reg in (5, 6):
                e(f"FCOMI(c,ST(0),ST({i})); FPOP(c);")
            else:
                raise Unsupported("x87 DF")
        else:
            raise Unsupported("x87")
        return False


class Gen:
    def __init__(self, exe, analysis):
        self.pe = pefile.PE(exe)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.img = self.pe.get_memory_mapped_image()
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        a = json.load(open(analysis))
        self.funcs = sorted(a["functions"], key=lambda f: f["addr"])
        self.fset = {f["addr"] for f in self.funcs}
        self.jt = {int(k, 16): v for k, v in a["jump_tables"].items()}
        self.x87 = X87()
        self.unsup = collections.Counter()
        self.find_extra_entries()

    def find_extra_entries(self):
        """Destinos de jmp/call que caem no meio de outra função (comum no
        código mutado da seção .yourmom) viram pontos de entrada extras."""
        md = Cs(CS_ARCH_X86, CS_MODE_32)
        starts = {}
        for f in self.funcs:
            for a, sz in f["blocks"]:
                starts.setdefault(a, f["addr"])
        ranges = sorted((a, a + sz, f["addr"]) for f in self.funcs for a, sz in f["blocks"])
        import bisect
        los = [r[0] for r in ranges]
        targets = set()
        for f in self.funcs:
            for a, sz in f["blocks"]:
                for _, _, m, op in md.disasm_lite(self.code(a, sz), a):
                    if (m == "call" or m.startswith("j")) and op.startswith("0x"):
                        targets.add(int(op, 16))
        self.extra = collections.defaultdict(set)
        for t in targets:
            if t in self.fset:
                continue
            k = bisect.bisect_right(los, t) - 1
            if k >= 0 and ranges[k][0] <= t < ranges[k][1]:
                fa = ranges[k][2]
                # só conta se o salto vem de fora da função
                self.extra[fa].add(t)
        # um alvo dentro da própria função já é rótulo; filtra depois em split
        self.all_entries = set(self.fset)
        for fa, ts in self.extra.items():
            self.all_entries |= ts

    def split_blocks(self, blocks, cuts):
        out = []
        for a, sz in blocks:
            inner = sorted(t for t in cuts if a < t < a + sz)
            if not inner:
                out.append((a, sz))
                continue
            # corta respeitando os limites de instrução
            pts = [a]
            ins_starts = {i[0] for i in Cs(CS_ARCH_X86, CS_MODE_32).disasm_lite(self.code(a, sz), a)}
            for t in inner:
                if t in ins_starts:
                    pts.append(t)
            pts.append(a + sz)
            for x, y in zip(pts, pts[1:]):
                out.append((x, y - x))
        return out

    def code(self, addr, size):
        off = addr - self.base
        return self.img[off:off + size]

    def call(self, t):
        if t in self.all_entries:
            return f"F_{t:x}(c);"
        return f"CALL_ADDR(c,0x{t:x}u);"

    def tail(self, t):
        if t in self.all_entries:
            return f"{{ F_{t:x}(c); return; }}"
        return f"{{ CALL_ADDR(c,0x{t:x}u); return; }}"

    def run(self, outdir, per_file):
        os.makedirs(outdir, exist_ok=True)
        work = []  # (função, blocos, entradas extras)
        entries = []
        for f in self.funcs:
            blocks = [tuple(b) for b in f["blocks"]]
            ex = self.extra.get(f["addr"], set())
            if ex:
                blocks = self.split_blocks(blocks, ex)
            starts = {b[0] for b in blocks}
            ex = sorted(t for t in ex if t in starts and t != f["addr"])
            work.append((f["addr"], blocks, ex))
            entries.append(f["addr"])
            entries.extend(ex)
        entries = sorted(set(entries))
        self.all_entries = set(entries)
        decls = [f"void F_{e:x}(CPU *c);" for e in entries]
        with open(os.path.join(outdir, "funcs.h"), "w") as h:
            h.write("#pragma once\n#include \"cpu.h\"\n" + "\n".join(decls) + "\n")
        with open(os.path.join(outdir, "table.c"), "w") as t:
            t.write("#include \"funcs.h\"\nconst FuncEntry g_funcs[] = {\n")
            for e in entries:
                t.write(f"  {{0x{e:x}u, F_{e:x}}},\n")
            t.write(f"}};\nconst unsigned g_nfuncs = {len(entries)};\n")
        n = 0
        for k in range(0, len(work), per_file):
            chunk = work[k:k + per_file]
            with open(os.path.join(outdir, f"part_{n:04d}.c"), "w") as fo:
                fo.write("#include \"funcs.h\"\n#include \"x86ops.h\"\n\n")
                for fa, blocks, ex in chunk:
                    fo.write(FuncGen(self, fa, blocks, ex).gen())
                    fo.write("\n\n")
            n += 1
        print(f"{len(self.funcs)} funções, {len(entries)} pontos de entrada, em {n} arquivos")
        print("instruções não suportadas:", self.unsup.most_common(40))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("analysis")
    ap.add_argument("outdir")
    ap.add_argument("--per-file", type=int, default=400)
    a = ap.parse_args()
    Gen(a.exe, a.analysis).run(a.outdir, a.per_file)


if __name__ == "__main__":
    main()
