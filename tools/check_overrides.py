#!/usr/bin/env python3
# Confere se as três listas de funções trocadas pelo runtime são iguais:
# recomp/gen.py (OVERRIDES), runtime/xlrt.c (OVR_LIST) e recomp/a64/xl_build.c (XL_OVR).
import re, sys, os
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
rd = lambda p: open(os.path.join(R, p)).read()
a = {int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]+)', re.search(r'^OVERRIDES = \{([^}]*)\}', rd('recomp/gen.py'), re.M).group(1))}
b = {int(x, 16) for x in re.findall(r'X\(([0-9a-fA-F]+)\)', re.search(r'#define OVR_LIST\(X\)(.*)', rd('runtime/xlrt.c')).group(1))}
c = {int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]+)', re.search(r'XL_OVR\[\] = \{([^}]*)\}', rd('recomp/a64/xl_build.c')).group(1))}
if a == b == c: sys.exit(0)
print('listas de overrides diferentes:', 'gen.py', sorted(map(hex, a ^ b)), 'xl_build', sorted(map(hex, a ^ c)))
sys.exit(1)
