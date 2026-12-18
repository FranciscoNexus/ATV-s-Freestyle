#!/usr/bin/env python3
"""Fase 3: gera recomp/a64/x87_helpers.c a partir do emissor x87 do gen.py.
Cada forma (opcode D8..DF; memória por campo reg, registrador por modrm)
vira uma função C com a mesma semântica do código gerado; o código A64
calcula o endereço e chama a função."""
import os, sys, types
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import gen
from capstone.x86 import X86_OP_MEM

class Op:  # operando de memória falso
    type = X86_OP_MEM

class Ins:
    def __init__(self, op0, modrm):
        self.opcode = [op0, 0, 0, 0]
        self.modrm = modrm
        self.operands = [Op()] if (modrm >> 6) != 3 else []
        self.mnemonic = "f?"
        self.address = 0

class FG:
    def __init__(self):
        self.out = []
    def addr(self, o):
        return "A"
    def e(self, s):
        self.out.append(s)

x87 = gen.X87.__new__(gen.X87)
if hasattr(gen.X87, "__init__"):
    try:
        gen.X87.__init__(x87)
    except TypeError:
        gen.X87.__init__(x87, None)
lines = ['/* Gerado por recomp/a64/mkx87.py a partir do gen.py: não editar. */',
         '#include "../../runtime/x86ops.h"', '']
table = []
for op0 in range(0xD8, 0xE0):
    for slot in range(72):
        modrm = (slot << 3) if slot < 8 else 0xC0 + (slot - 8)
        fg = FG()
        try:
            x87.emit(fg, Ins(op0, modrm))
        except gen.Unsupported:
            table.append("0")
            continue
        name = f"x87_{op0:02x}_{slot}"
        body = " ".join(fg.out)
        lines.append(f"static void {name}(CPU *restrict c, uint32_t A) {{ (void)A; {body} }}")
        table.append(f"(void *){name}")
lines.append("void *const XL_X87[8 * 72] = {")
for i in range(0, len(table), 8):
    lines.append("    " + ", ".join(table[i:i + 8]) + ",")
lines.append("};")
open(os.path.join(os.path.dirname(__file__), "x87_helpers.c"), "w").write("\n".join(lines) + "\n")
print(sum(1 for t in table if t != "0"), "formas x87")
