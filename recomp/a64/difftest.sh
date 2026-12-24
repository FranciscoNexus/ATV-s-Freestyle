#!/bin/sh
# Fase 3: teste diferencial de uma parte gerada (C) contra a tradução A64.
# Uso: recomp/a64/difftest.sh <Pure.exe> <analysis2.json> <pasta gen> <parte, ex. 00400000> [tentativas]
# DLL: BASE=<endereço em hex> (DT_BASE é passado ao teste); XL_TSO=1 para testar como no FMOD.
# Precisa: NDK (NDK=...), qemu-aarch64, Capstone compilado para arm64 (CS=.../libcapstone.a, CSINC=.../include)
set -e
EXE=$1; AN=$2; GEN=$3; PART=$4; TR=${5:-2}
R=$(cd "$(dirname "$0")/../.." && pwd); A=$R/recomp/a64
W=${WORK:-/tmp/p3}; mkdir -p "$W"; cd "$W"
B=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin; CC="$B/clang --target=aarch64-linux-android30"
# imagem e lista de funções: iguais para todas as partes (SHARE=pasta para reaproveitar)
S=${SHARE:-$W}; mkdir -p "$S"
if [ ! -s "$S/fset.txt" ]; then (cd "$S"
python3 - "$EXE" "$AN" $BASE <<'P'
import struct, json, sys
exe = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', exe, 0x3c)[0]; ns = struct.unpack_from('<H', exe, pe + 6)[0]; so = struct.unpack_from('<H', exe, pe + 20)[0]
secs = [struct.unpack_from('<IIII', exe, pe + 24 + so + i * 40 + 8) for i in range(ns)]
hi = max(va + max(vs, rs) for vs, va, rs, rp in secs)
img = bytearray(hi); img[0:0x1000] = exe[0:0x1000]
for vs, va, rs, rp in secs: img[va:va + rs] = exe[rp:rp + rs]
if len(sys.argv) > 3:      # DLL: aplica as relocações para o endereço em que o jogo a carrega
    import pefile
    p = pefile.PE(data=exe); p.relocate_image(int(sys.argv[3], 16)); m = p.get_memory_mapped_image()[:hi]
    img = bytearray(m) + bytearray(hi - len(m))
open('image.bin', 'wb').write(img)
jt = json.load(open(sys.argv[2]))['jump_tables']
with open('jt.txt', 'w') as f:
    for k, v in jt.items(): f.write('%x %d %s\n' % (int(k, 16), len(v), ' '.join('%x' % t for t in v)))
P
ATV_DUMP_FSET=$S/fset.tmp python3 "$R/recomp/gen.py" "$EXE" "$AN" "$S/gen_tmp" ${BASE:+--base $BASE} >/dev/null 2>&1 || true
mv fset.tmp fset.txt); fi
# strict: sem juntar conversões float->double->float, para o NaN sair igual ao do x87
$CC -O1 -ffp-exception-behavior=strict -fno-strict-aliasing -fwrapv -w -I"$R/runtime" -c "$GEN/part_$PART.c" -o part.o
$B/llvm-nm -u part.o | awk '$2 ~ /^F_/ {print $2}' | python3 -c "
import sys
print('#include \"cpu.h\"')
for l in sys.stdin:
    s = l.strip(); print(f'void {s}(CPU *c) {{ rt_call(c, 0x{s[2:]}u); }}')" > stubs.c
grep -o "^void F_[0-9a-f]*(CPU \*restrict c) {" "$GEN/part_$PART.c" | sed 's/void F_//; s/(.*//' | python3 -c "
import sys
L = sorted(set(int(x, 16) for x in sys.stdin.read().split()))
print('#include \"cpu.h\"')
for a in L: print(f'void F_{a:x}(CPU *c);')
print('const FuncEntry g_part[] = {' + ','.join(f'{{0x{a:x}u,F_{a:x}}}' for a in L) + '};')
print(f'const unsigned g_npart = {len(L)};')" > partfuncs.c
echo 'void dbg_one(void) {}' > one.c
$CC -O2 -w -I"$R/runtime" -I"$CSINC" -c stubs.c partfuncs.c one.c "$A/xl.c" "$A/xl_link.c" "$A/helpers.c" "$A/x87_helpers.c" "$A/misc_helpers.c" "$A/difftest.c"
$CC -static -O2 part.o stubs.o partfuncs.o one.o xl.o xl_link.o helpers.o x87_helpers.o misc_helpers.o difftest.o "$CS" -lm -o difftest
${BASE:+env DT_BASE=$BASE} qemu-aarch64 ./difftest "$S/image.bin" "$S/fset.txt" "$S/jt.txt" "$TR"
