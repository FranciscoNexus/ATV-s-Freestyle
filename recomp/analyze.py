"""Fase de análise: descobre funções, blocos e tabelas de salto do Pure.exe.

Uso: python analyze.py <Pure.exe|dll> <saida.json> [--base 0xENDERECO]

DLLs são analisadas já realocadas para o endereço em que o runtime as
carrega (--base), para os endereços baterem com o código gerado.

A saída contém apenas endereços (metadados), nunca bytes do jogo.
"""
import hashlib
import json
import sys
import time

import angr

EXPECTED_SHA256 = "32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a"


def open_pe(path, base=None):
    """Abre o PE, realocado para `base` se pedido."""
    import pefile
    pe = pefile.PE(path)
    if base is not None and base != pe.OPTIONAL_HEADER.ImageBase:
        pe.relocate_image(base)
        pe.OPTIONAL_HEADER.ImageBase = base
    return pe


def export_addrs(pe):
    base = pe.OPTIONAL_HEADER.ImageBase
    out = []
    if hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
        for e in pe.DIRECTORY_ENTRY_EXPORT.symbols:
            if e.address and not e.forwarder:
                out.append(base + e.address)
    return out


def find_seeds(exe, base=None):
    """Inícios de função que o angr não acha sozinho: métodos virtuais e
    callbacks só aparecem como ponteiros em tabelas (.rdata/.data)."""
    import struct
    pe = open_pe(exe, base)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    code = []
    for s in pe.sections:
        if s.Characteristics & 0x20000000:  # executável
            code.append((base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize))
    def in_code(v):
        return any(lo <= v < hi for lo, hi in code)
    seeds = set()
    for s in pe.sections:
        name = s.Name.rstrip(b"\0")
        if name not in (b".rdata", b".data"):
            continue
        d = s.get_data()
        for i in range(0, len(d) - 3, 4):
            v = struct.unpack_from("<I", d, i)[0]
            if in_code(v):
                prev = img[v - base - 1]
                if v % 16 == 0 or prev in (0xCC, 0xC3, 0xC2, 0x90):
                    seeds.add(v)
    # código alinhado depois de preenchimento int3
    for lo, hi in code:
        for v in range(lo + 16, hi, 16):
            o = v - base
            if img[o - 1] == 0xCC and img[o] != 0xCC:
                seeds.add(v)
    seeds.update(v for v in export_addrs(pe) if in_code(v))
    return sorted(seeds)


def main(exe, out, base=None):
    sha = hashlib.sha256(open(exe, "rb").read()).hexdigest()
    if exe.lower().endswith(".exe") and sha != EXPECTED_SHA256:
        print(f"aviso: SHA-256 inesperado {sha}", file=sys.stderr)
    t = time.time()
    seeds = find_seeds(exe, base)
    print(f"{len(seeds)} candidatos a início de função", file=sys.stderr)
    opts = {"base_addr": base} if base is not None else {}
    proj = angr.Project(exe, auto_load_libs=False, main_opts=opts)
    cfg = proj.analyses.CFGFast(
        function_starts=seeds,
        normalize=True,
        resolve_indirect_jumps=True,
        data_references=True,
        show_progressbar=False,
    )
    print(f"CFG em {time.time() - t:.0f}s", file=sys.stderr)
    funcs = []
    for f in cfg.kb.functions.values():
        if f.is_simprocedure or f.is_plt or f.is_syscall:
            continue
        blocks = sorted((b.addr, b.size) for b in f.blocks if b.size)
        if not blocks:
            continue
        funcs.append({"addr": f.addr, "blocks": blocks})
    jumps = {}
    for addr, j in cfg.indirect_jumps.items():
        if j.resolved_targets and str(j.jumpkind) == "Ijk_Boring":
            jumps[hex(addr)] = sorted(j.resolved_targets)
    json.dump(
        {"sha256": sha, "functions": funcs, "jump_tables": jumps},
        open(out, "w"),
    )
    print(f"{len(funcs)} funções, {len(jumps)} tabelas de salto", file=sys.stderr)


if __name__ == "__main__":
    b = None
    if "--base" in sys.argv:
        b = int(sys.argv[sys.argv.index("--base") + 1], 16)
    main(sys.argv[1], sys.argv[2], b)
