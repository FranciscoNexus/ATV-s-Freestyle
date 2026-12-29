#!/bin/bash
# Fase 3: runtime de teste sem tela (D3D nulo) para ARM64, com o exe traduzido
# pelo recomp/a64 na hora (sem o C gerado do exe). As DLLs ainda usam o C gerado.
# Roda no PC com qemu-aarch64. Uso: build_xlrt.sh <objs das DLLs (gen_*-*.o)> <saída>
# Precisa: NDK, Capstone para arm64 (CS=.../libcapstone.a, CSINC=.../include)
set -euo pipefail
DLLOBJ=$1; OUT=$2
NDK=${NDK:-/tmp/android/android-ndk-r27c}
B=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin; CC="$B/clang --target=aarch64-linux-android30"
R=$(cd "$(dirname "$0")/../.." && pwd)
O=$(mktemp -d)
XLDEF=-DATV_XL; EXTRA=""
# REF=1: referência com o C gerado do exe (gen-*.o) em vez do tradutor
if [ -n "${REF:-}" ]; then XLDEF=""; EXTRA=$(ls "$DLLOBJ"/gen-*.o); fi
# DLLS=1: as DLLs também vêm do tradutor (nenhum C gerado)
DLLC="$DLLOBJ/gen_*-*.o"; if [ -n "${DLLS:-}" ]; then XLDEF="$XLDEF -DATV_XL_DLLS"; DLLC=""; fi
CF="-std=gnu11 -O2 -g -fno-strict-aliasing -fwrapv -w -DATV_HEADLESS $XLDEF -I$R/runtime -I$CSINC"
for f in rt diag imports net gemeos perf voz input_null hlsl_mini overrides ovr_anim lan semlimites velocimetro gfxpatch d3d9_null xlrt; do $CC $CF -c "$R/runtime/$f.c" -o "$O/rt_$f.o" & done
for f in xl xl_link xl_scan xl_pe xl_build helpers x87_helpers misc_helpers; do $CC $CF -c "$R/recomp/a64/$f.c" -o "$O/xl_$f.o" & done
wait
$CC -static -o "$OUT" "$O"/*.o $DLLC $EXTRA "$CS" -lm -ldl
rm -rf "$O"
echo "ok: $OUT"
