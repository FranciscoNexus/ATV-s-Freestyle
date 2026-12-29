#!/bin/bash
# Monta e assina o APK de teste a partir da libmain.so (android/build_native.sh).
# Uso: android/build_apk.sh <pasta com libmain.so> <saída.apk> <keystore>
# Chave de teste por padrão. Release: KS_PASS e KS_ALIAS (vêm dos Secrets do GitHub).
set -euo pipefail
NATIVE=$1; OUTAPK=$2; KS=$3
BT=${BT:-/tmp/android/android-14}; PLAT=${PLAT:-/tmp/android/android-34-ext12/android.jar}
SDL_SRC=${SDL_SRC:-/tmp/android/SDL2}; SDL_BUILD=${SDL_BUILD:-/tmp/android/sdl-build}
DXVK_BUILD=${DXVK_BUILD:-/tmp/android/dxvk262-build}
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d)
mkdir -p "$W/res" "$W/classes" "$W/dex" "$W/apk/lib/arm64-v8a"
for d in "$HERE"/icon/mipmap-* "$HERE"/apk/res/*; do cp -r "$d" "$W/res/"; done
# PKG=<pacote> e NOME=<nome na tela>: app separado, instalado ao lado do oficial (PKG=com.atvsfreestyle.teste NOME=teste N=2: a versão aparece como "1.2-teste2").
# As classes continuam em com.atvsfreestyle, por isso os nomes delas ficam completos.
MANIFEST=$W/AndroidManifest.xml; cp "$HERE/apk/AndroidManifest.xml" "$MANIFEST"
if [ -n "${PKG:-}" ]; then
  sed -i -e 's/android:name="\./android:name="com.atvsfreestyle./' -e "s/package=\"com.atvsfreestyle\"/package=\"$PKG\"/" \
    -e "s/android:label=\"[^\"]*\"/android:label=\"${NOME:-teste}\"/" -e "s/android:versionName=\"\([^\"]*\)\"/android:versionName=\"\1-${NOME:-teste}${N:-}\"/" "$MANIFEST"
  sed -i "s/targetPackage=\"com.atvsfreestyle\"/targetPackage=\"$PKG\"/" "$W/res/xml/shortcuts.xml"
fi
"$BT/aapt2" compile --dir "$W/res" -o "$W/res.zip"
# XL_AN=<pasta com *_an.txt>: versão final (tradutor no aparelho); a análise vai em assets/xl
# pt.bin: textos do jogo em português
mkdir -p "$W/assets"; python3 "$HERE/../tools/textos.py" "$HERE/textos/pt.tsv" "$W/assets/pt.bin"
# VOZ=<narrador.voz>: narrador em português (tools/voz.py; a biblioteca precisa ter sido feita com OPUS=); não fica no repositório. Sem compressão: é lido de dentro do APK
if [ -n "${VOZ:-}" ]; then cp "$VOZ" "$W/assets/narrador.voz"; fi
# arquivos.txt: nomes dos arquivos do jogo, para avisar o que falta na pasta (Arquivos.java)
cp "$HERE/arquivos.txt" "$W/assets/"
# ORIGINAIS=<lista "sha256 caminho">: arquivos do jogo que têm o conteúdo conferido (Arquivos.java); não fica no repositório. Sem ela, só os nomes são conferidos
if [ -n "${ORIGINAIS:-}" ]; then cp "$ORIGINAIS" "$W/assets/originais.txt"; else echo "aviso: sem ORIGINAIS, o app não confere o conteúdo de rider_01 a rider_07"; fi
if [ -n "${XL_AN:-}" ]; then mkdir -p "$W/assets/xl"; cp "$XL_AN"/*_an.txt "$W/assets/xl/"; fi
"$BT/aapt2" link -o "$W/base.apk" -I "$PLAT" --manifest "$MANIFEST" "$W/res.zip" --auto-add-overlay -0 .voz -A "$W/assets"
javac -nowarn -source 8 -target 8 -bootclasspath "$PLAT:$BT/core-lambda-stubs.jar" -cp "$PLAT:$BT/core-lambda-stubs.jar" -d "$W/classes" \
  $(find "$SDL_SRC/android-project/app/src/main/java" -name '*.java') $(find "$HERE/apk/java" -name '*.java') > "$W/javac.log" 2>&1 || { cat "$W/javac.log"; echo "javac falhou"; exit 1; }
"$BT/d8" --release --min-api 29 --lib "$PLAT" --classpath "$BT/core-lambda-stubs.jar" --output "$W/dex" $(find "$W/classes" -name '*.class')
cp "$NATIVE/libmain.so" "$SDL_BUILD/libSDL2.so" "$DXVK_BUILD/src/d3d9/libdxvk_d3d9.so" "$W/apk/lib/arm64-v8a/"
# ganchos do libadrenotools (driver de vídeo importado): precisam ficar na pasta nativa do app
ADT=${ADT:-/tmp/libadrenotools}
cp "$ADT"/build/src/hook/lib*.so "$W/apk/lib/arm64-v8a/"
cp "$W/base.apk" "$W/unaligned.apk"
(cd "$W/dex" && zip -q -0 "$W/unaligned.apk" classes.dex)
(cd "$W/apk" && zip -q -9 -r "$W/unaligned.apk" lib) # comprimido: download menor (extractNativeLibs=true)
"$BT/zipalign" -f -p 16 "$W/unaligned.apk" "$W/aligned.apk"
export KS_PASS=${KS_PASS:-atvteste}; KS_ALIAS=${KS_ALIAS:-atv}
if [ ! -f "$KS" ]; then
  keytool -genkeypair -keystore "$KS" -storepass atvteste -keypass atvteste -alias atv \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=ATV's Freestyle teste" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass env:KS_PASS --ks-key-alias "$KS_ALIAS" --out "$OUTAPK" "$W/aligned.apk"
"$BT/apksigner" verify "$OUTAPK" && echo "ok: $OUTAPK"
rm -rf "$W"
