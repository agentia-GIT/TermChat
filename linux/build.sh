#!/usr/bin/env bash
# Compile TermChat pour Linux x64 (Kali) et prépare le paquet. Paquets : build-essential cmake ninja-build zip git
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
OUT="${OUT:-$ROOT/build-linux}"
TAG="$(cat "$ROOT/build-tools/LLAMA_TAG")"
VERSION="$(tr -d ' \r\n' < "$ROOT/VERSION")"
LLAMA="${LLAMA:-$OUT/llama.cpp}"
B="${B:-$OUT/llama-linux}"
JOBS="${JOBS:-$(nproc)}"
mkdir -p "$OUT/obj" "$OUT/pkg"
[ -d "$LLAMA" ] || git clone --depth 1 --branch "$TAG" https://github.com/ggml-org/llama.cpp "$LLAMA"
if [ ! -f "$B/build.ninja" ]; then
  cmake -S "$LLAMA" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF \
    -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON -DGGML_VULKAN=OFF -DGGML_CUDA=OFF \
    -DLLAMA_BUILD_COMMON=ON -DLLAMA_BUILD_TOOLS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_TESTS=OFF \
    -DLLAMA_BUILD_SERVER=OFF -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF -DLLAMA_CURL=OFF
fi
ninja -C "$B" -j"$JOBS"
FLAGS=(-std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter "-DTC_VERSION=\"$VERSION\"" "-DTC_LLAMA_TAG=\"$TAG\""
       -I"$HERE" -isystem "$LLAMA/include" -isystem "$LLAMA/ggml/include" -isystem "$LLAMA/common" -isystem "$LLAMA/vendor")
for f in engine mj; do g++ "${FLAGS[@]}" -c "$HERE/$f.cpp" -o "$OUT/obj/$f.o"; done
mapfile -t LIBS < <(find "$B" -name '*.a' | sort)
g++ -static-libstdc++ -static-libgcc "$OUT/obj/mj.o" "$OUT/obj/engine.o" -Wl,--start-group "${LIBS[@]}" -Wl,--end-group \
  -lpthread -ldl -lm -o "$OUT/mj-linux-x64"
strip "$OUT/mj-linux-x64"
# paquet complet : exécutable + installation + documentation
rm -rf "$OUT/pkg"/* "$OUT/TermChat-linux-x64.zip"
cp "$OUT/mj-linux-x64" "$OUT/pkg/mj"
cp "$HERE/install.sh" "$HERE/termchat.sh" "$HERE/termchat-gui" "$HERE/LISEZMOI.txt" "$OUT/pkg/"
cp "$LLAMA/LICENSE" "$OUT/pkg/LICENSE-llama.cpp.txt"
cp "$ROOT/composants.json" "$OUT/pkg/composants.json"
chmod 755 "$OUT/pkg/mj" "$OUT/pkg/install.sh" "$OUT/pkg/termchat-gui"
(cd "$OUT/pkg" && zip -q -9 ../TermChat-linux-x64.zip mj termchat-gui install.sh termchat.sh LISEZMOI.txt LICENSE-llama.cpp.txt composants.json)
echo "Linux : $OUT/mj-linux-x64 et $OUT/TermChat-linux-x64.zip (version $VERSION)"
