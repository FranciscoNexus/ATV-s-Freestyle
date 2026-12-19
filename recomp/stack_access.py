#!/usr/bin/env python3
"""Troca, num arquivo C gerado, os acessos à pilha (endereço só com esp ou ebp
mais deslocamento) pelas versões sem ordem de memória (RDS/WRS/LDFS/STFS).
Só muda algo quando compilado com ATV_TSO. Uso: stack_access.py arquivo.c..."""
import re, sys
PAT = re.compile(r'\b(RD|WR|LDF|STF)(8|16|32|64)\(\(uint32_t\)\(c->(esp|ebp)(\+0x[0-9a-f]+u)?\)')
PAT2 = re.compile(r'\b(RD|WR)(32)\(c->esp([,)])')
def sub(m):
    k = m.group(1); n = m.group(2)
    if k in ('LDF', 'STF') and n not in ('32', '64'): return m.group(0)
    return f"{k}S{n}((uint32_t)(c->{m.group(3)}{m.group(4) or ''})"
for f in sys.argv[1:]:
    s = open(f).read()
    t = PAT.sub(sub, s)
    t = PAT2.sub(lambda m: f"{m.group(1)}S{m.group(2)}(c->esp{m.group(3)}", t)
    if t != s: open(f, 'w').write(t)
