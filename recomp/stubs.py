"""Descobre para onde vão os trechos de código mutado da seção .yourmom.

Executa cada trecho num emulador (Unicorn) só durante a análise, até ele
sair da seção, e anota o endereço de saída. Esses endereços viram pontos
de entrada extras para o recompilador. Nada disso vai para o jogo final.

Uso: python stubs.py <Pure.exe> <saida.json>
"""
import json
import sys

import pefile
from capstone import CS_ARCH_X86, CS_MODE_32, Cs
from unicorn import UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED, Uc, UcError
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX,
                               UC_X86_REG_EDI, UC_X86_REG_EDX, UC_X86_REG_EIP, UC_X86_REG_ESI,
                               UC_X86_REG_ESP)

STACK = 0x0F000000


def main(exe, out):
    pe = pefile.PE(exe)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    secs = {s.Name.rstrip(b"\0").decode(): s for s in pe.sections}
    ym = secs[".yourmom"]
    ylo = base + ym.VirtualAddress
    yhi = ylo + ym.Misc_VirtualSize
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.skipdata = True
    tx = secs[".text"]
    srcs = {}
    for a, sz, m, op in md.disasm_lite(tx.get_data(), base + tx.VirtualAddress):
        if m in ("jmp", "call") and op.startswith("0x"):
            t = int(op, 16)
            if ylo <= t < yhi:
                srcs.setdefault(t, []).append([a, m])
    size = (len(img) + 0xFFF) & ~0xFFF
    res = {}
    for t, from_ in sorted(srcs.items()):
        uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(base, size)
        uc.mem_write(base, img)
        uc.mem_map(STACK - 0x100000, 0x200000)

        def unmapped(uc, access, addr, sz, val, ud):
            uc.mem_map(addr & ~0xFFF, 0x1000)
            return True
        uc.hook_add(UC_HOOK_MEM_UNMAPPED, unmapped)
        regs = {UC_X86_REG_EAX: 0x1000A000, UC_X86_REG_ECX: 0x1000C000, UC_X86_REG_EDX: 0x1000D000,
                UC_X86_REG_EBX: 0x1000B000, UC_X86_REG_EBP: 0x1000E000, UC_X86_REG_ESI: 0x10005000,
                UC_X86_REG_EDI: 0x10007000, UC_X86_REG_ESP: STACK}
        for r, v in regs.items():
            uc.reg_write(r, v)
        uc.mem_write(STACK, (0xEEEEEEEE).to_bytes(4, "little"))  # endereço de retorno falso
        state = {"exit": None, "n": 0}

        def code(uc, addr, sz, ud):
            state["n"] += 1
            if not (ylo <= addr < yhi):
                state["exit"] = addr
                uc.emu_stop()
            elif state["n"] > 200000:
                uc.emu_stop()
        uc.hook_add(UC_HOOK_CODE, code)
        try:
            uc.emu_start(t, 0xFFFFFFFF, count=250000)
        except UcError as e:
            state["err"] = str(e)
        esp = uc.reg_read(UC_X86_REG_ESP)
        res[hex(t)] = {
            "from": [[hex(a), m] for a, m in from_],
            "exit": hex(state["exit"]) if state["exit"] is not None else None,
            "esp_delta": esp - STACK,
            "insns": state["n"],
            "err": state.get("err"),
        }
    json.dump(res, open(out, "w"), indent=1)
    ok = sum(1 for v in res.values() if v["exit"])
    print(f"{len(res)} trechos, {ok} com saída encontrada")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
