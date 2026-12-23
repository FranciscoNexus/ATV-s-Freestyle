#!/usr/bin/env python3
# Monta o pt.bin (textos do jogo em português) a partir de android/textos/pt.tsv.
# pt.tsv: código do texto no dicionário do jogo (hex), tabulação, texto em português
# (\n e \r escritos assim). Nenhum texto original do jogo fica no repositório.
# pt.bin: "ATVT", quantidade, {código, posição} em ordem de código, textos com zero no fim.
# uso: textos.py android/textos/pt.tsv saida/pt.bin
import struct, sys
L = {}
for i, l in enumerate(open(sys.argv[1], encoding='utf8'), 1):
    h, t = l.rstrip('\n').split('\t', 1)
    h = int(h, 16)
    if h in L or not t: sys.exit('linha %d: código repetido ou texto vazio' % i)
    L[h] = t.replace('\\n', '\n').replace('\\r', '\r').encode('utf8') + b'\0'
base, tab, txt, pos = 8 + 8 * len(L), b'', b'', {}
for h in sorted(L):
    if L[h] not in pos: pos[L[h]] = base + len(txt); txt += L[h]
    tab += struct.pack('<II', h, pos[L[h]])
open(sys.argv[2], 'wb').write(b'ATVT' + struct.pack('<I', len(L)) + tab + txt)
