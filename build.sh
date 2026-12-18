#!/usr/bin/env bash
# Compile TermChat pour Windows x64 depuis Ubuntu 24.04 (MinGW).
# Paquets : g++-mingw-w64-x86-64-posix cmake ninja-build glslc libvulkan-dev spirv-headers zip git
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="${OUT:-$ROOT/build}"
TAG="$(cat "$ROOT/build-tools/LLAMA_TAG")"
VERSION="$(tr -d ' \r\n' < "$ROOT/VERSION")"
LLAMA="$OUT/llama.cpp"
B="$OUT/llama-static"
DEPS="$OUT/deps"
JOBS="${JOBS:-$(nproc)}"

mkdir -p "$DEPS/inc" "$DEPS/lib" "$OUT/obj"
[ -d "$LLAMA" ] || git clone --depth 1 --branch "$TAG" https://github.com/ggml-org/llama.cpp "$LLAMA"

cp -r /usr/include/vulkan /usr/include/vk_video /usr/include/spirv "$DEPS/inc/"
{ echo "LIBRARY vulkan-1.dll"; echo EXPORTS
  nm -D --defined-only /usr/lib/x86_64-linux-gnu/libvulkan.so.1 | awk '$3 ~ /^vk/{sub(/@.*/,"",$3); print $3}'
} > "$DEPS/lib/vulkan-1.def"
x86_64-w64-mingw32-dlltool -d "$DEPS/lib/vulkan-1.def" -l "$DEPS/lib/libvulkan-1.a"
x86_64-w64-mingw32-dlltool -d "$DEPS/lib/vulkan-1.def" -y "$DEPS/lib/libvulkan-delay.a"

cat > "$OUT/mingw.cmake" <<EOT
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_C_FLAGS_INIT "-D_WIN32_WINNT=0x0A00 -include $ROOT/build-tools/compat.h")
set(CMAKE_CXX_FLAGS_INIT "-D_WIN32_WINNT=0x0A00")
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
EOT

cmake -S "$LLAMA" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$OUT/mingw.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=OFF -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF \
  -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON \
  -DGGML_VULKAN=ON -DVulkan_INCLUDE_DIR="$DEPS/inc" -DVulkan_LIBRARY="$DEPS/lib/libvulkan-1.a" \
  -DVulkan_GLSLC_EXECUTABLE=/usr/bin/glslc -DSPIRV-Headers_DIR="$ROOT/build-tools" -DTERMCHAT_DEPS="$DEPS" \
  -DLLAMA_BUILD_COMMON=ON -DLLAMA_BUILD_TOOLS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_TESTS=OFF \
  -DLLAMA_BUILD_SERVER=OFF -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF
ninja -C "$B" -j"$JOBS"

CXX=x86_64-w64-mingw32-g++-posix
FLAGS=(-std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter
       -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE "-DTC_VERSION=\"$VERSION\"" "-DTC_LLAMA_TAG=\"$TAG\""
       -isystem "$LLAMA/include" -isystem "$LLAMA/ggml/include" -isystem "$LLAMA/common" -isystem "$LLAMA/vendor")
(cd "$ROOT/src" && x86_64-w64-mingw32-windres app.rc "$OUT/obj/app.o")
for f in engine mj gui devices; do
  $CXX "${FLAGS[@]}" -c "$ROOT/src/$f.cpp" -o "$OUT/obj/$f.o"
done
# Un seul exécutable, entièrement statique ; vulkan-1.dll est chargée seulement si présente.
mapfile -t LIBS < <(find "$B" -name '*.a' ! -name '*.dll.a' | sort)
$CXX -municode -mconsole -static "$OUT/obj/mj.o" "$OUT/obj/engine.o" "$OUT/obj/gui.o" "$OUT/obj/devices.o" "$OUT/obj/app.o" \
  -Wl,--start-group "${LIBS[@]}" -Wl,--end-group "$DEPS/lib/libvulkan-delay.a" \
  -ldxguid -lcomctl32 -lcomdlg32 -lgdi32 -ladvapi32 -lshell32 -lole32 -luuid -lwinhttp -lcrypt32 -lbcrypt -lws2_32 \
  -o "$OUT/TermChat.exe" -s

rm -f -- "$OUT/TermChat-windows-x64.zip"
cp "$ROOT/README.md" "$OUT/LISEZMOI.txt"
cp "$LLAMA/LICENSE" "$OUT/LICENSE-llama.cpp.txt"
cp "$ROOT/composants.json" "$OUT/composants.json"
(cd "$OUT" && zip -q -9 TermChat-windows-x64.zip TermChat.exe LISEZMOI.txt LICENSE-llama.cpp.txt composants.json)
echo "Exécutable : $OUT/TermChat.exe (version $VERSION)"
