#!/bin/bash
# Monta o APK público (versão final, sem nada do jogo) do zero: baixa e compila
# SDL2, DXVK 2.6.2 (com o patch do Android) e Capstone, depois libmain (XL=1) e o APK.
# Uso: android/ci_build.sh <pasta de trabalho> <saída.apk>
# Precisa: NDK (NDK=...), Android SDK com build-tools (BT=...) e plataforma (PLAT=.../android.jar),
#          cmake, ninja, meson, glslangValidator, python3, java.
set -euo pipefail
W=$1; OUTAPK=$2
R=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$W"; W=$(cd "$W" && pwd)
TC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin

# SDL2
if [ ! -d "$W/SDL2" ]; then git clone -q --depth 1 -b release-2.30.12 https://github.com/libsdl-org/SDL.git "$W/SDL2"; fi
if [ ! -f "$W/sdl-build/libSDL2.so" ]; then
  cmake -S "$W/SDL2" -B "$W/sdl-build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DCMAKE_BUILD_TYPE=Release -DSDL_STATIC=OFF -DSDL_TEST=OFF >/dev/null
  ninja -C "$W/sdl-build" >/dev/null
fi
mkdir -p "$W/pc"
cat > "$W/pc/sdl2.pc" <<PC
prefix=$W
Name: sdl2
Description: SDL2
Version: 2.30.12
Libs: -L$W/sdl-build -lSDL2
Cflags: -I$W/SDL2/include -I$W/sdl-build/include -I$W/sdl-build/include-config-release -D_REENTRANT
PC

# DXVK 2.6.2 + patch
if [ ! -d "$W/dxvk262" ]; then
  git clone -q --depth 1 -b v2.6.2 --recurse-submodules --shallow-submodules https://github.com/doitsujin/dxvk.git "$W/dxvk262"
  # gplasync (montagem de efeitos em paralelo, opção no menu) e depois o nosso patch do Android
  (cd "$W/dxvk262" && git apply "$R/android/dxvk-gplasync-2.6.2-1.patch" && git apply "$R/android/dxvk-2.6.2-android.patch")
fi
cat > "$W/android-arm64.txt" <<CROSS
[binaries]
c = '$TC/aarch64-linux-android29-clang'
cpp = '$TC/aarch64-linux-android29-clang++'
ar = '$TC/llvm-ar'
strip = '$TC/llvm-strip'
pkg-config = 'pkg-config'
[properties]
pkg_config_libdir = '$W/pc'
[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
CROSS
if [ ! -f "$W/dxvk-build/src/d3d9/libdxvk_d3d9.so" ]; then
  # mesmo processador mínimo do runtime (android/build_native.sh); sem as verificações de depuração
  DXFLAGS="-march=armv8.2-a -mtune=cortex-x4"
  meson setup "$W/dxvk-build" "$W/dxvk262" -Dbuildtype=release -Db_ndebug=true -Dc_args="$DXFLAGS" -Dcpp_args="$DXFLAGS" \
    -Denable_dxgi=false -Denable_d3d8=false -Denable_d3d10=false -Denable_d3d11=false \
    -Denable_d3d9=true -Dnative_glfw=disabled -Dnative_sdl3=disabled -Dnative_sdl2=enabled --cross-file="$W/android-arm64.txt" >/dev/null
  ninja -C "$W/dxvk-build" >/dev/null
fi

# Capstone (só x86, -fPIC)
if [ ! -d "$W/capstone" ]; then git clone -q --depth 1 -b 5.0.7 https://github.com/capstone-engine/capstone.git "$W/capstone"; fi
if [ ! -f "$W/cs-pic/libcapstone.a" ]; then
  cmake -S "$W/capstone" -B "$W/cs-pic" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DCAPSTONE_ARCHITECTURE_DEFAULT=OFF -DCAPSTONE_X86_SUPPORT=ON -DCAPSTONE_BUILD_TESTS=OFF -DCAPSTONE_BUILD_CSTOOL=OFF >/dev/null
  ninja -C "$W/cs-pic" >/dev/null
fi

# libadrenotools (driver de vídeo importado pelo usuário)
if [ ! -d "$W/libadrenotools" ]; then
  git clone -q https://github.com/bylaws/libadrenotools.git "$W/libadrenotools"
  (cd "$W/libadrenotools" && git checkout -q 8fae8ce && git submodule update -q --init --recursive)
fi
if [ ! -f "$W/libadrenotools/build/libadrenotools.a" ]; then
  cmake -S "$W/libadrenotools" -B "$W/libadrenotools/build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DCMAKE_BUILD_TYPE=Release >/dev/null
  ninja -C "$W/libadrenotools/build" >/dev/null
fi
export ADT="$W/libadrenotools"

# libmain (tradutor no aparelho) e APK
export NDK SDL_SRC="$W/SDL2" SDL_BUILD="$W/sdl-build" DXVK_SRC="$W/dxvk262" DXVK_BUILD="$W/dxvk-build"
XL=1 CS="$W/cs-pic/libcapstone.a" CSINC="$W/capstone/include" "$R/android/build_native.sh" /nonexistent "$W/native"
KS=${KS:-$W/chave.keystore}
XL_AN="$R/android/xl" "$R/android/build_apk.sh" "$W/native" "$OUTAPK" "$KS"
rm -f "$OUTAPK.idsig"
