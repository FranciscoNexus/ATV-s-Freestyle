#!/bin/bash
# Compila a biblioteca nativa (libmain.so) do APK de teste para arm64-v8a.
# Uso: android/build_native.sh <GENROOT com gen/ e gen_*> <saída>
# Requer: NDK em $NDK, SDL2 compilado em $SDL_BUILD, DXVK (d3d9) para Android em $DXVK_BUILD.
# DXVK: use a v2.6.2 com android/dxvk-2.6.2-android.patch. As versões 3.x exigem
# VK_KHR_maintenance5/6, que o driver da Adreno (ex.: 735) não tem.
# O código gerado (gen*) vem do Pure.exe do usuário: o resultado é só para uso
# pessoal e nunca vai para o repositório.
set -euo pipefail
GENROOT=$1; OUT=$2
NDK=${NDK:-/tmp/android/android-ndk-r27c}
SDL_SRC=${SDL_SRC:-/tmp/android/SDL2}; SDL_BUILD=${SDL_BUILD:-/tmp/android/sdl-build}
DXVK_SRC=${DXVK_SRC:-/tmp/dxvk262}; DXVK_BUILD=${DXVK_BUILD:-/tmp/android/dxvk262-build}
TC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
CC="$TC/aarch64-linux-android29-clang"; CXX="$TC/aarch64-linux-android29-clang++"
HERE=$(cd "$(dirname "$0")/.." && pwd)
python3 "$HERE/tools/check_overrides.py"
OBJ=$OUT/obj; mkdir -p "$OBJ"
SDLINC="-I$SDL_BUILD/include -I$SDL_BUILD/include-config-release -I$SDL_SRC/include -I$(dirname "$SDL_SRC")/sdlinc"
mkdir -p "$(dirname "$SDL_SRC")/sdlinc"; ln -sfn "$SDL_SRC/include" "$(dirname "$SDL_SRC")/sdlinc/SDL2"
# ARMv8.2: todo celular com Vulkan 1.3 (que a DXVK pede) tem. Sem isso, cada operação
# atômica passa por uma função que antes pergunta qual é o processador.
ARCH="-march=armv8.2-a -mtune=cortex-x4"
CFLAGS="$ARCH -std=gnu11 -fPIC -I$HERE/runtime -fno-strict-aliasing -fwrapv -w"
XLLIB=""
# OPUS=<pasta do código do libopus 1.5.2 compilado em $OPUS_LIB>: necessário só para o narrador em português
if [ -n "${OPUS:-}" ]; then CFLAGS="$CFLAGS -DATV_OPUS -I$OPUS/include"; fi
if [ -n "${XL:-}" ]; then
  # XL=1: versão final. Nada do jogo dentro: o exe e as DLLs são traduzidos no
  # aparelho (recomp/a64). GENROOT é ignorado. CS = Capstone arm64 com -fPIC.
  CS=${CS:-/tmp/p3/cs-pic/libcapstone.a}; CSINC=${CSINC:-/tmp/p3/cs/include}
  OBJ=$OUT/obj-xl; mkdir -p "$OBJ"; rm -f "$OBJ"/*.o
  CFLAGS="$CFLAGS -DATV_XL -DATV_XL_DLLS -I$CSINC"
  for f in xl xl_link xl_scan xl_pe xl_build helpers x87_helpers misc_helpers; do $CC $CFLAGS -O2 -c "$HERE/recomp/a64/$f.c" -o "$OBJ/xl-$f.o" & done
  wait
  XLLIB=$CS
else
# código gerado: em paralelo
ls "$GENROOT"/gen*/part_*.c "$GENROOT"/gen*/table.c | while read -r f; do
  d=$(basename "$(dirname "$f")"); echo "$f $OBJ/$d-$(basename "${f%.c}").o"
done > "$OBJ/list.txt"
# FMOD (fmodex/fmod_event) tem threads que dependem da ordem de memória do x86: ATV_TSO
# (menos a pilha: stack_access.py troca os acessos por esp pelas versões simples; ebp não)
python3 "$HERE/recomp/stack_access.py" "$GENROOT"/gen_fmod*/part_*.c
grep -v '/gen_fmod' "$OBJ/list.txt" | xargs -P "$(nproc)" -L1 sh -c 'test -f "$1" && test "$1" -nt "$0" || '"$CC $CFLAGS"' -O2 -c "$0" -o "$1"'
grep '/gen_fmod' "$OBJ/list.txt" | xargs -P "$(nproc)" -L1 sh -c 'test -f "$1" && test "$1" -nt "$0" && grep -q TSO "$1.flags" 2>/dev/null || { '"$CC $CFLAGS"' -DATV_TSO -O2 -c "$0" -o "$1" && echo TSO > "$1.flags"; }'
fi
for f in rt diag imports gemeos input_null hlsl_mini overrides ovr_anim lan semlimites velocimetro gfxpatch xlrt perf voz net; do $CC $CFLAGS -O2 $SDLINC -c "$HERE/runtime/$f.c" -o "$OBJ/rt-$f.o"; done
$CC $CFLAGS -O2 $SDLINC -c "$HERE/runtime/input_pad.c" -o "$OBJ/rt-input_pad.o"
$CC $CFLAGS -O2 $SDLINC -c "$HERE/runtime/audio_winmm.c" -o "$OBJ/rt-audio_winmm.o"
ADT=${ADT:-/tmp/libadrenotools}
$CXX $ARCH -std=c++17 -fPIC -O2 -w -I"$HERE/runtime" -I"$ADT/include" $SDLINC -I"$DXVK_SRC/include/native/directx" -I"$DXVK_SRC/include/native/windows" \
  -c "$HERE/runtime/d3d9_dxvk.cpp" -o "$OBJ/rt-d3d9_dxvk.o"
$CXX -shared -o "$OUT/libmain.so" "$OBJ"/*.o -L"$SDL_BUILD" -lSDL2 -L"$DXVK_BUILD/src/d3d9" -ldxvk_d3d9 "$ADT/build/libadrenotools.a" "$ADT/build/lib/linkernsbypass/liblinkernsbypass.a" $XLLIB ${OPUS_LIB:-} -lm -llog -landroid -static-libstdc++ -Wl,--gc-sections -Wl,-Bsymbolic -Wl,-z,defs
echo "ok: $OUT/libmain.so"
