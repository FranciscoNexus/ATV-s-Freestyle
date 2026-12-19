#!/usr/bin/env python3
"""Troca, num arquivo C gerado, os acessos à pilha (endereço só com esp mais
deslocamento) pelas versões sem ordem de memória (RDS/WRS/LDFS/STFS).
Só muda algo quando compilado com ATV_TSO. Uso: stack_access.py arquivo.c...

O ebp NÃO entra: o código do FMOD (compilado sem ponteiro de quadro) usa o
ebp como registrador comum, apontando para objetos divididos entre threads.
Na 0.32 o ebp entrava e isso causou o crash ao sair da Garagem; por isso o
script também desfaz trocas antigas feitas no ebp."""
import re, sys
PAT = re.compile(r'\b(RD|WR|LDF|STF)(8|16|32|64)\(\(uint32_t\)\(c->esp(\+0x[0-9a-f]+u)?\)')
PAT2 = re.compile(r'\b(RD|WR)(32)\(c->esp([,)])')
UNDO = re.compile(r'\b(RD|WR|LDF|STF)S(8|16|32|64)\(\(uint32_t\)\(c->ebp')
def sub(m):
    k = m.group(1); n = m.group(2)
    if k in ('LDF', 'STF') and n not in ('32', '64'): return m.group(0)
    return f"{k}S{n}((uint32_t)(c->esp{m.group(3) or ''})"
for f in sys.argv[1:]:
    s = open(f).read()
    t = UNDO.sub(lambda m: f"{m.group(1)}{m.group(2)}((uint32_t)(c->ebp", s)
    t = PAT.sub(sub, t)
    t = PAT2.sub(lambda m: f"{m.group(1)}S{m.group(2)}(c->esp{m.group(3)}", t)
    if t != s: open(f, 'w').write(t)
