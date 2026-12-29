"""Recompilador estático x86-32 -> C.

Uso: python gen.py <Pure.exe> <analysis.json> <pasta_saida> [--per-file N]

Lê o executável do próprio usuário e a análise gerada por analyze.py e
escreve arquivos C em <pasta_saida>. Esses arquivos são derivados do jogo
e NUNCA devem ser versionados.
"""
import argparse

# ChannelGroupI::updateFinalVolume (fmodex): percorre a árvore de grupos;
# a versão do runtime tem limite contra listas circulares
# Invoke de filmes Flash (Scaleform, 2 variantes): troca nomes conforme o
# estilo de botões (InitPC -> InitXenon ...)
# 0x4e17b0: máquina de estados da corrida (layout dos controles de toque)
# 0x3210d00 (fmod_event): handle de Event -> EventI; o runtime recusa objeto que não é EventI (evento já apagado)
# 0x3209e60, 0x3219c30, 0x3210e40 (fmod_event): getEvent do grupo/sistema e Event::start, só para registrar falhas de som
# 0x32144d0 (fmod_event): parar EventI; recusa objeto já destruído (vtable da base)
# 0x3206b40/0x3205eb0 (fmod_event): listas com item zerado: fecha antes de percorrer (senão gira para sempre)
# 0x41f350, 0x420790, 0x41ff60: camada das animações do controle no treino (só registra no diag)
# 0x6435f0: threads de trabalho que dormiam depois do aviso de encerrar (congelava no fim da corrida)
# 0x641a40: aviso de encerrar dado sem a trava em dois destruidores (a thread podia não ver)
# 0x304049d, 0x303f3a5, 0x303f371 (fmodex): abrir som e escolher a fala dentro do arquivo (dublagem do narrador)
# 0x330ee20, 0x3313790 (binkw32): som dos vídeos, um pacote por faixa e quadro (narrador em português nos vídeos)
# 0x305288f, 0x307c7b0, 0x305c2c0 (fmodex): mudança de taxa das vozes, som comprimido e eco, em C direto
# 0x467640: ajustes de pós-processamento indo para os efeitos (cor, bloom e desfoque do menu)
# 0x7228d0, 0x722ae0, 0x411ff0, 0x540270, 0x5397f0, 0x4c9310, 0x4f9600, 0x4cd220, 0x4dfbc0, 0x4dfbf0, 0x4f23c0, 0x423790, 0x422800, 0x55a6c0, 0x4eae40, 0x4ca730, 0x4f9f30, 0x4e7a80, 0x4e51e0: Sem Limites e Freeride do Treino (runtime/semlimites.c)
# 0x4d8220, 0x4d9530, 0x4d96a0, 0x4d4de0, 0x4d5040, 0x52df70, 0x4e9d20, 0x4e95c0, 0x454f60, 0x4f5500, 0x44f010, 0x45e890, 0x44e0c0, 0x41ce10, 0x40b300, 0x6450b0: rede local (runtime/lan.c)
# 0x4f0180, 0x4f7da0, 0x4f8360: velocímetro (runtime/velocimetro.c)
# 0x4f4260: aviso "Manobra especial" escondido no Sem Limites com a barra cheia (runtime/semlimites.c)
OVERRIDES = {0x5397f0, 0x4f4260, 0x4f0180, 0x4f7da0, 0x4f8360, 0x7228d0, 0x722ae0, 0x411ff0, 0x540270, 0x4c9310, 0x4f9600, 0x4cd220, 0x4dfbc0, 0x4dfbf0, 0x4f23c0, 0x423790, 0x422800, 0x55a6c0, 0x4eae40, 0x40b300, 0x4d8220, 0x4d9530, 0x4d96a0, 0x4d4de0, 0x4d5040, 0x52df70, 0x4e9d20, 0x4e95c0, 0x454f60, 0x4f5500, 0x44f010, 0x45e890, 0x44e0c0, 0x41ce10, 0x6450b0, 0x467640, 0x330ee20, 0x3313790, 0x41f350, 0x420790, 0x41ff60, 0x32144d0, 0x3206b40, 0x3205eb0, 0x3210d00, 0x3209e60, 0x3219c30, 0x3210e40, 0x3008fdb, 0x3009083, 0x6950c0, 0x698960, 0x494520, 0x4ca5a0, 0x646750, 0x6476a0, 0x42a790, 0x4e17b0, 0x42af80, 0x427e10, 0x42c060, 0x629740, 0x59f880, 0x497a40, 0x497df0, 0x46ab10, 0x4f7b40, 0x5f9930, 0x423060, 0x496ef0, 0x624d30, 0x624dc0, 0x624e50, 0x624ed0, 0x5a29b0, 0x6435f0, 0x641a40, 0x305288f, 0x307c7b0, 0x305c2c0, 0x304049d, 0x303f3a5, 0x303f371, 0x61c7c0, 0x63ed90, 0x72cd90, 0x725230, 0x721cd0, 0x4b6420, 0x4aa260, 0x4ca730, 0x4f9f30, 0x4e7a80, 0x4e51e0, 0x411970, 0x422460, 0x41faf0, 0x7485b0}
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
SEGREGS = {"cs": 0x1B, "ss": 0x23, "ds": 0x23, "es": 0x23, "fs": 0x3B, "gs": 0}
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


FLAGOPT_OFF = bool(os.environ.get("ATV_NO_FLAGOPT"))
TERMINATORS = ("ret", "jmp", "hlt", "int3", "iretd", "ljmp", "ud2")


def is_cond_branch(m):
    return (m.startswith("j") and m != "jmp") or m in ("loop", "loope", "loopne")


class FuncGen:
    """Gera C para uma função, descobrindo os blocos por descida recursiva a
    partir da entrada (não depende dos tamanhos de bloco do angr)."""

    def __init__(self, g, faddr):
        self.g = g
        self.faddr = faddr
        self.out = []
        self.ins = None
        self.insns = {}
        self.starts = set()
        self.external = set()  # destinos fora desta função
        self.discover()

    def discover(self):
        g = self.g
        work = [self.faddr]
        self.starts.add(self.faddr)
        while work:
            a = work.pop()
            while a not in self.insns:
                ins = g.decode(a)
                if ins is None:
                    break
                self.insns[a] = ins
                m = ins.mnemonic
                nxt = a + ins.size
                if len(self.insns) > 60000:
                    return
                if is_cond_branch(m) or m == "jmp" or m == "call":
                    op = ins.operands[0] if ins.operands else None
                    if op is not None and op.type == X86_OP_IMM:
                        t = op.imm & 0xFFFFFFFF
                        if m == "call" or (t in g.fset and t != self.faddr):
                            self.external.add(t)
                        else:
                            if t not in self.starts:
                                self.starts.add(t)
                                work.append(t)
                    elif m == "jmp":
                        tbl = g.jt.get(a) or g.guess_table(ins, self.faddr)
                        if tbl and a not in g.jt:
                            g.jt[a] = tbl
                        for t in tbl or []:
                            t = g.follow_jmp(t)
                            if t not in g.fset and t not in self.starts:
                                self.starts.add(t)
                                work.append(t)
                if m == "jmp" or m.endswith("ret") or m in TERMINATORS:
                    break
                if is_cond_branch(m):
                    self.starts.add(nxt)
                a = nxt

    # ---------- vivacidade dos flags ----------
    # Os flags calculados por uma instrução estão mortos se, seguindo o fluxo
    # linear, outra instrução reescreve todos eles (ou há call/ret, que no
    # código compilado não passam flags) antes de qualquer leitura, sem
    # cruzar início de bloco. Só instruções que com certeza não leem nem
    # escrevem flags podem ficar no meio. ATV_NO_FLAGOPT=1 desliga.
    FLAG_KILL = ("add", "sub", "and", "or", "xor", "cmp", "test", "neg", "imul", "mul")
    FLAG_NEUTRAL = ("mov", "movzx", "movsx", "lea", "push", "pop", "nop", "not", "xchg", "bswap",
                    "cdq", "cwde", "cbw", "cwd", "cld", "std", "leave")
    CF, REST = 1, 2   # grupos: CF e o resto (ZF SF OF PF)

    @staticmethod
    def cond_reads(sfx):
        if sfx in ("b", "ae", "c", "nc", "nae", "nb"):
            return 1
        if sfx in ("be", "a", "na", "nbe"):
            return 3
        return 2

    def flags_dead(self, ins, need=3):
        """True se nenhum dos flags em need (CF=1, resto=2) escritos por ins
        pode ser lido depois. Segue o fluxo (inclusive desvios) até achar quem
        reescreve tudo, com orçamento limitado; na dúvida, vivo."""
        if FLAGOPT_OFF:
            return False
        budget = [96]
        return not self._flags_live(ins.address + ins.size, need, budget, set())

    def _flags_live(self, a, need, budget, seen):
        while True:
            if (a, need) in seen:
                return False
            seen.add((a, need))
            budget[0] -= 1
            if budget[0] < 0:
                return True
            n = self.insns.get(a)
            if n is None:
                return True
            m = n.mnemonic
            ops = n.operands
            if m == "call" or m in ("ret", "repz ret", "rep ret", "bnd ret"):
                return False
            if m in ("hlt", "int3", "ud2"):
                return False
            # leitores
            if m.startswith("j") and m != "jmp":
                if m in ("jecxz", "jcxz"):
                    r = 0
                else:
                    r = self.cond_reads(m[1:])
                if r & need:
                    return True
                op = ops[0] if ops else None
                if op is None or op.type != X86_OP_IMM:
                    return True
                t = op.imm & 0xFFFFFFFF
                if not (t in self.g.fset and t != self.faddr):
                    if self._flags_live(t, need, budget, seen):
                        return True
                a += n.size
                continue
            if m in ("loop", "loope", "loopne"):
                r = 0 if m == "loop" else 2
                if r & need:
                    return True
                op = ops[0] if ops else None
                if op is None or op.type != X86_OP_IMM:
                    return True
                if self._flags_live(op.imm & 0xFFFFFFFF, need, budget, seen):
                    return True
                a += n.size
                continue
            if m == "jmp":
                op = ops[0] if ops else None
                if op is None or op.type != X86_OP_IMM:
                    return True
                t = op.imm & 0xFFFFFFFF
                if t in self.g.fset and t != self.faddr:
                    return False   # cauda para outra função: não recebe flags
                a = t
                continue
            if m.startswith("set") or m.startswith("cmov"):
                sfx = m[3:] if m.startswith("set") else m[4:]
                if self.cond_reads(sfx) & need:
                    return True
                a += n.size
                continue
            if m in ("adc", "sbb", "rcl", "rcr", "cmc"):
                if need & 1:
                    return True
                if m in ("adc", "sbb"):
                    return False   # reescrevem todos
                a += n.size
                continue
            if m in ("pushfd", "pushf", "lahf", "into", "salc"):
                return True
            # escritores
            if m in self.FLAG_KILL:
                return False
            if m in ("shl", "sal", "shr", "sar") and len(ops) > 1 and ops[1].type == X86_OP_IMM:
                if ops[1].imm & 0x1F:
                    return False
                a += n.size
                continue
            if m in ("inc", "dec"):
                need &= ~2
                if not need:
                    return False
                a += n.size
                continue
            if m in ("bt", "bts", "btr", "btc", "rol", "ror"):
                # escrevem CF (rol/ror só com contagem fixa diferente de zero);
                # o resto fica como estava ou indefinido
                if m.startswith("bt") or (len(ops) > 1 and ops[1].type == X86_OP_IMM and ops[1].imm & 0x1F):
                    need &= ~1
                if not need:
                    return False
                a += n.size
                continue
            if m in self.FLAG_NEUTRAL or (m.startswith("f") and m not in ("fcomi", "fcomip", "fucomi", "fucomip")):
                a += n.size
                continue
            if m.split(" ")[-1][:4] in ("stos", "movs", "lods"):
                a += n.size
                continue
            return True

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
            if n in SEGREGS:
                return f"0x{SEGREGS[n]:x}u"
            raise Unsupported("reg " + n)
        if op.type == X86_OP_MEM:
            if size not in (1, 2, 4, 8):
                raise Unsupported(f"mem{size}")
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
            if size not in (1, 2, 4, 8):
                raise Unsupported(f"mem{size}")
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
        # funções reescritas à mão no runtime (runtime/overrides.c): a versão
        # gerada fica com outro nome e as chamadas vão para a do runtime
        sfx = "_gen" if self.faddr in OVERRIDES else ""
        self.out.append(f"void F_{self.faddr:x}{sfx}(CPU *restrict c) {{")
        order = sorted(self.starts)
        if not order or order[0] != self.faddr:
            self.e(f"goto L_{self.faddr:x};")
        for i, lead in enumerate(order):
            self.out.append(f" L_{lead:x}:;")
            a = lead
            ended = False
            while True:
                ins = self.insns.get(a)
                if ins is None:
                    self.e(f'UNIMPL(c,0x{a:x}u,"código não decodificado");')
                    ended = True
                    break
                self.ins = ins
                try:
                    ended = self.insn(ins)
                except Unsupported as ex:
                    self.g.unsup[ins.mnemonic] += 1
                    self.e(f'UNIMPL(c,0x{ins.address:x}u,"{ins.mnemonic} {ins.op_str} ({ex})");')
                    ended = True
                a += ins.size
                m = ins.mnemonic
                if ended or m == "jmp" or m.endswith("ret") or m in TERMINATORS:
                    ended = True
                    break
                if a in self.starts:
                    break
            if not ended:
                follow = order[i + 1] if i + 1 < len(order) else None
                if follow != a:
                    self.e(self.goto_or_tail(a))
        self.out.append("}")
        return "\n".join(self.out)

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
            dead = m not in ("adc", "sbb") and self.flags_dead(ins)
            if (m in ("xor", "sub")) and ops[0].type == X86_OP_REG and ops[1].type == X86_OP_REG \
                    and ops[0].reg == ops[1].reg:
                e(self.wr(ops[0], "0"))
                if not dead:
                    e(f"c->cf=0;c->of=0;c->zf=1;c->sf=0;c->pfres=0;")
            elif dead and m in ("cmp", "test"):
                pass
            elif dead:
                op = {"add": "+", "sub": "-", "and": "&", "or": "|", "xor": "^"}[m]
                e(self.rw(ops[0], lambda v: f"({v}){op}({b})"))
            elif m in ("cmp", "test"):
                e(f"{fn}{8*s}(c,{self.rd(ops[0])},{b});")
            else:
                e(self.rw(ops[0], lambda v: f"{fn}{8*s}(c,{v},{b})"))
        elif m in ("inc", "dec", "neg", "not"):
            s = ops[0].size
            fn = {"inc": "INC", "dec": "DEC", "neg": "NEG", "not": "NOT"}[m]
            if m == "not":
                e(self.rw(ops[0], lambda v: f"(~({v}))"))
            elif m in ("inc", "dec") and self.flags_dead(ins, 2):
                e(self.rw(ops[0], lambda v: f"({v}){'+' if m == 'inc' else '-'}1u"))
            else:
                e(self.rw(ops[0], lambda v: f"{fn}{8*s}(c,{v})"))
        elif m in ("shl", "sal", "shr", "sar", "rol", "ror", "rcl", "rcr"):
            s = ops[0].size
            cnt = self.rd(ops[1], 1) if len(ops) > 1 else "1u"
            fn = {"shl": "SHL", "sal": "SHL", "shr": "SHR", "sar": "SAR",
                  "rol": "ROL", "ror": "ROR", "rcl": "RCL", "rcr": "RCR"}[m]
            if s == 4 and m in ("shl", "sal", "shr", "sar") and len(ops) > 1 and ops[1].type == X86_OP_IMM \
                    and (ops[1].imm & 0x1F) and self.flags_dead(ins):
                k = ops[1].imm & 0x1F
                if m in ("shl", "sal"):
                    e(self.rw(ops[0], lambda v: f"(({v})<<{k}u)"))
                elif m == "shr":
                    e(self.rw(ops[0], lambda v: f"(({v})>>{k}u)"))
                else:
                    e(self.rw(ops[0], lambda v: f"(uint32_t)((int32_t)({v})>>{k})"))
            else:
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
                # entradas podem apontar para um "jmp" longe da função (blocos
                # frios separados pelo PGO): o case usa o valor da tabela e salta
                # para o destino final
                inner = [t for t in (tbl or []) if self.g.follow_jmp(t) in self.starts]
                if inner:
                    cases = " ".join(f"case 0x{t:x}u: goto L_{self.g.follow_jmp(t):x};" for t in sorted(set(inner)))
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
    def __init__(self, exe, analysis, base=None, tag="pure"):
        self.pe = pefile.PE(exe)
        if base is not None and base != self.pe.OPTIONAL_HEADER.ImageBase:
            # DLL carregada fora do endereço preferido: constantes já realocadas
            self.pe.relocate_image(base)
            self.pe.OPTIONAL_HEADER.ImageBase = base
        self.tag = tag
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.img = self.pe.get_memory_mapped_image()
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        a = json.load(open(analysis))
        self.jt = {int(k, 16): v for k, v in a["jump_tables"].items()}
        self.x87 = X87()
        self.unsup = collections.Counter()
        self.code_ranges = [(self.base + s.VirtualAddress, self.base + s.VirtualAddress + s.Misc_VirtualSize)
                            for s in self.pe.sections if s.Characteristics & 0x20000000]
        entry = self.base + self.pe.OPTIONAL_HEADER.AddressOfEntryPoint
        angr_funcs = {f["addr"] for f in a["functions"]}
        ptr_seeds = set(self.pointer_seeds())
        self.roots = angr_funcs | ptr_seeds | {entry}
        # "fortes": inícios de função confiáveis. Saltos para eles viram
        # chamadas de cauda; saltos para outros endereços são seguidos.
        exports = set()
        if hasattr(self.pe, "DIRECTORY_ENTRY_EXPORT"):
            for e in self.pe.DIRECTORY_ENTRY_EXPORT.symbols:
                if e.address and not e.forwarder and self.in_code(self.base + e.address):
                    exports.add(self.base + e.address)
        self.fset = ptr_seeds | exports | {entry}
        self.fset |= self.collect_call_targets(self.roots)
        self.roots |= self.fset
        # Fase 3: listas só de endereços, para conferir o tradutor do aparelho
        if os.environ.get("ATV_DUMP_FSET"):
            with open(os.environ["ATV_DUMP_FSET"], "w") as f:
                f.write("\n".join("%x" % v for v in sorted(self.fset)) + "\n")

    def in_code(self, v):
        return any(lo <= v < hi for lo, hi in self.code_ranges)

    def pointer_seeds(self):
        import struct
        out = []
        for s in self.pe.sections:
            name = s.Name.rstrip(b"\0")
            d = s.get_data()
            if name in (b".rdata", b".data"):
                for i in range(0, len(d) - 3, 4):
                    v = struct.unpack_from("<I", d, i)[0]
                    if self.in_code(v):
                        prev = self.img[v - self.base - 1]
                        if v % 16 == 0 or prev in (0xCC, 0xC3, 0xC2, 0x90):
                            out.append(v)
            elif s.Characteristics & 0x20000000:
                # constantes no código (push imm32 / mov reg, imm32) que
                # apontam para início de função: callbacks e threads
                for i in range(len(d) - 4):
                    op = d[i]
                    if op == 0x68 or 0xB8 <= op <= 0xBF:
                        v = struct.unpack_from("<I", d, i + 1)[0]
                        # alinhado em 16, ou logo após preenchimento/retorno
                        if self.in_code(v) and (v % 16 == 0 or self.img[v - self.base - 1] in (0xCC, 0xC3, 0xC2, 0x90)):
                            out.append(v)
        return out

    def collect_call_targets(self, roots):
        md = Cs(CS_ARCH_X86, CS_MODE_32)
        targets = set()
        seen = set()
        for r in roots:
            work = [r]
            while work:
                a = work.pop()
                while a not in seen and self.in_code(a):
                    seen.add(a)
                    ins = next(md.disasm_lite(self.code(a, 16), a, 1), None)
                    if ins is None:
                        break
                    _, sz, m, op = ins
                    nxt = a + sz
                    if op.startswith("0x") and (m == "call" or m.startswith("j") or m.startswith("loop")):
                        t = int(op, 16)
                        if m == "call":
                            if self.in_code(t):
                                targets.add(t)
                        else:
                            work.append(t)
                    if m == "jmp" or m.endswith("ret") or m in TERMINATORS:
                        break
                    a = nxt
        return targets

    def guess_table(self, ins, faddr):
        """jmp dword ptr [reg*4 + TABELA]: lê as entradas enquanto apontarem
        para código perto da função (tabelas que o angr não resolveu)."""
        if not ins.operands or ins.operands[0].type != X86_OP_MEM:
            return None
        mem = ins.operands[0].mem
        if mem.base != X86_REG_INVALID or mem.index == X86_REG_INVALID or mem.scale != 4:
            return None
        tab = mem.disp & 0xFFFFFFFF
        out = []
        for i in range(1024):
            off = tab + 4 * i - self.base
            if off < 0 or off + 4 > len(self.img):
                break
            v = int.from_bytes(self.img[off:off + 4], "little")
            if not self.in_code(v) or abs(self.follow_jmp(v) - ins.address) > 0x20000:
                break
            out.append(v)
        return out or None

    def follow_jmp(self, t):
        """segue "jmp rel32" curtos (ilhas de salto do PGO) até o destino real"""
        for _ in range(4):
            if not self.in_code(t):
                break
            b = self.code(t, 5)
            if len(b) == 5 and b[0] == 0xE9 and t not in self.fset:
                t = (t + 5 + int.from_bytes(b[1:5], "little", signed=True)) & 0xFFFFFFFF
            else:
                break
        return t

    def decode(self, a):
        if not self.in_code(a):
            return None
        return next(self.md.disasm(self.code(a, 16), a, 1), None)

    def code(self, addr, size):
        off = addr - self.base
        return self.img[off:off + size]

    def call(self, t):
        if t in self.roots:
            return f"F_{t:x}(c);"
        return f"CALL_ADDR(c,0x{t:x}u);"

    def tail(self, t):
        if t in self.roots:
            return f"{{ F_{t:x}(c); return; }}"
        return f"{{ CALL_ADDR(c,0x{t:x}u); return; }}"

    def run(self, outdir, per_file):
        """Escreve um arquivo por faixa de 32 KB de endereços. Cada arquivo
        declara só as funções que usa, então uma mudança local recompila
        poucos arquivos."""
        import re
        os.makedirs(outdir, exist_ok=True)
        entries = sorted(self.roots)
        buckets = collections.defaultdict(list)
        for e in entries:
            buckets[e >> 15].append(e)
        total = 0
        written = set()
        ref = re.compile(r"\bF_([0-9a-f]+)\(")
        for bk, chunk in sorted(buckets.items()):
            bodies = []
            for fa in chunk:
                fg = FuncGen(self, fa)
                total += len(fg.insns)
                bodies.append(fg.gen())
            text = "\n\n".join(bodies)
            used = sorted({int(x, 16) for x in ref.findall(text)})
            protos = "\n".join(f"void F_{u:x}(CPU *c);" for u in used)
            name = f"part_{bk << 15:08x}.c"
            written.add(name)
            content = f"#include \"x86ops.h\"\n\n{protos}\n\n{text}\n"
            path = os.path.join(outdir, name)
            if not (os.path.exists(path) and open(path).read() == content):
                with open(path, "w") as fo:
                    fo.write(content)
        for old in os.listdir(outdir):
            if old.startswith("part_") and old not in written:
                os.remove(os.path.join(outdir, old))
        decls = "\n".join(f"void F_{e:x}(CPU *c);" for e in entries)
        t = self.tag
        table = ["#include \"cpu.h\"", decls, f"static const FuncEntry funcs[] = {{"]
        table += [f"  {{0x{e:x}u, F_{e:x}}}," for e in entries]
        table.append(f"}};\nconst FuncTable g_table_{t} = {{funcs, {len(entries)}}};\n")
        content = "\n".join(table)
        path = os.path.join(outdir, "table.c")
        if not (os.path.exists(path) and open(path).read() == content):
            open(path, "w").write(content)
        print(f"{len(entries)} funções ({len(self.fset)} confiáveis), {total} instruções, em {len(written)} arquivos")
        print("instruções não suportadas:", self.unsup.most_common(40))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("analysis")
    ap.add_argument("outdir")
    ap.add_argument("--per-file", type=int, default=400)
    ap.add_argument("--base", type=lambda x: int(x, 16), default=None)
    ap.add_argument("--tag", default="pure")
    a = ap.parse_args()
    Gen(a.exe, a.analysis, a.base, a.tag).run(a.outdir, a.per_file)


if __name__ == "__main__":
    main()
