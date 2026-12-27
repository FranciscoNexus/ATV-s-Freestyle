#!/usr/bin/env python3
"""Gera runtime/gemeos_tab.h: quais arquivos do jogo são cópias idênticas uns dos outros.

Uso: tools/gemeos.py <lista de SHA-256 de uma cópia completa do jogo> > runtime/gemeos_tab.h
A lista tem uma linha por arquivo: "sha256 tamanho caminho". A tabela não leva
nome nem conteúdo de arquivo do jogo: só um número (FNV-1a de 64 bits) do
caminho em minúsculas, o grupo e o tamanho."""
import re, sys
from collections import defaultdict

def fnv(s):
    h = 0xcbf29ce484222325
    for b in s.encode('utf-8'):
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return h

groups = defaultdict(list)
for line in open(sys.argv[1], encoding='utf-8'):
    m = re.match(r'([0-9a-f]{64}) (\d+) (\S.*?)\s*$', line)
    if m and int(m[2]) and m[3].lower().startswith('data/'):
        groups[(m[1], int(m[2]))].append(m[3].lower())
dup = [(size, paths) for (_, size), paths in sorted(groups.items()) if len(paths) > 1]
ent = sorted((fnv(p), g) for g, (_, paths) in enumerate(dup) for p in paths)
if len({h for h, _ in ent}) != len(ent):
    sys.exit('dois caminhos com o mesmo número')

print('/* Gerado por tools/gemeos.py: não editar. Sem nomes nem conteúdo do jogo. */')
print('static const uint32_t TWIN_SIZE[%d] = {' % len(dup))
for i in range(0, len(dup), 12):
    print('    ' + ' '.join('%d,' % s for s, _ in dup[i:i + 12]))
print('};')
print('static const struct { uint64_t path; uint16_t group; } TWIN[%d] = {' % len(ent))
for i in range(0, len(ent), 4):
    print('    ' + ' '.join('{0x%016xu,%d},' % e for e in ent[i:i + 4]))
print('};')
