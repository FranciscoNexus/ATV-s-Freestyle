#!/usr/bin/env python3
"""Gera android/arquivos.txt: os nomes dos arquivos que uma cópia completa do jogo tem.

Uso: tools/lista_jogo.py <lista de SHA-256 de uma cópia completa do jogo> > android/arquivos.txt
A lista de entrada tem uma linha por arquivo: "sha256 tamanho caminho". A saída não leva
conteúdo, tamanho nem SHA-256 dos arquivos, só o caminho. Cada linha é
    [!][número|]caminho
"!" = essencial (sem ele o app não deixa prosseguir); número = grupo de arquivos idênticos
(se sobrar um do grupo, o jogo abre esse no lugar: runtime/gemeos.c).
Quem confere é android/apk/java/com/atvsfreestyle/Arquivos.java."""
import re, sys
from collections import defaultdict

# o jogo roda sem estes: cópias de segurança dos autores, ícones, leia-me e DLLs do Windows
SKIP = re.compile(r'/backup/|/bak/|\.bak$|\.rra$|^[^/]+\.(ico|txt)$|^microsoft\.vc80\.crt/|^d3d9\.dll$', re.I)
# programa e DLLs, e o que o jogo lê antes de o primeiro menu aparecer (visto no diag.log de dois celulares)
ESSENTIAL = set('''pure.exe fmodex.dll fmod_event.dll binkw32.dll
data/default.global_regs
data/global_shader_combos/global_shader_combos.fxc
data/global_shader_combos/global_shader_combos.shaders
data/fonts/debug.ker data/fonts/debug.bed data/fonts/debug.textures
data/ui/fonts/fonts_latin.gfx
data/ui/bootup/bootup.gfx
data/ui/bootup/textures/bootup.textures
data/ui/bootup/careermodestructure_fast.gfx
data/ui/bootup/unlockables_fast.gfx
data/postprocessdatabase/postprocessdatabase.params
data/characters/riders/riders.fxc
data/characters/riders/riders.shaders
data/characters/riders/riders.textures
data/characters/riders/riderlist.rls'''.split())

files = []
for line in open(sys.argv[1], encoding='utf-8'):
    m = re.match(r'([0-9a-f]{64}) (\d+) (\S.*?)\s*$', line)
    if m and int(m[2]) and not SKIP.search(m[3]):
        files.append((m[3], m[1]))
files.sort(key=lambda f: f[0].lower())
miss = ESSENTIAL - {p.lower() for p, _ in files}
if miss:
    sys.exit('essenciais fora da lista: ' + ', '.join(sorted(miss)))
same = defaultdict(list)
for p, h in files:
    if p.lower().startswith('data/'):
        same[h].append(p)
num = {}
for p, h in files:
    if len(same.get(h, ())) > 1:
        num.setdefault(h, len(num))
sys.stdout.reconfigure(encoding='utf-8', newline='\n')
for p, h in files:
    print(('!' if p.lower() in ESSENTIAL else '') + ('%d|' % num[h] if h in num else '') + p)
