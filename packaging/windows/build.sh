#!/bin/sh
# Builds the Windows package inside the builder image (scripts/package-windows.sh runs it):
#   build.sh REPO VERSION
#   REPO   this repository, read-only, at its own path
#   /out   the build directory and the finished zip
set -eu
repo=$1
version=$2
. "$repo/packaging/package.env"
build=/out/build
folder="$NAME-$version-win-x64"
stage="/out/$folder"

# Line tables stay in, so a crash report's offsets can be read against the shipped exe.
# The builder's own folders are nobody's business.
short_paths="-ffile-prefix-map=$build=build -ffile-prefix-map=$repo=verdite2"
cmake -S "$repo" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$repo/packaging/windows/toolchain.cmake" \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DCMAKE_C_FLAGS="$short_paths" -DCMAKE_CXX_FLAGS="$short_paths -gline-tables-only"
cmake --build "$build" --target verdite2

rm -rf "$stage"
mkdir -p "$stage/licenses"
cp "$build/$NAME.exe" "$build/SDL3.dll" "$stage/"
cp "$repo/LICENSE" "$stage/licenses/$NAME.txt"
cp "$repo/third_party/cjson/LICENSE" "$stage/licenses/cJSON.txt"
cp "$repo/third_party/rmlui/LICENSE.txt" "$stage/licenses/RmlUi.txt"
cp "$repo/third_party/rmlui/Include/RmlUi/Core/Containers/LICENSE.txt" "$stage/licenses/RmlUi-containers.txt"
cp "$repo/third_party/freetype/FTL.TXT" "$stage/licenses/FreeType.txt"
cp "$repo/third_party/libchdr/LICENSE.txt" "$stage/licenses/libchdr.txt"
cp "$repo/third_party/libchdr/deps/lzma/LICENSE" "$stage/licenses/LZMA-SDK.txt"
cp "$repo/third_party/libchdr/deps/zlib/LICENSE" "$stage/licenses/zlib.txt"
cp "$repo/third_party/libchdr/deps/zstd/LICENSE" "$stage/licenses/zstd.txt"
cp "$repo/third_party/barlow/OFL.txt" "$stage/licenses/Barlow.txt"
cp "$repo/libverdite/res/fonts/Cabin-OFL.txt" "$stage/licenses/Cabin.txt"
cp "$repo/libverdite/res/fonts/CC0-Kenney-Input-Prompts.txt" "$stage/licenses/Kenney-Input-Prompts.txt"
cp /opt/win-deps/SDL3-LICENSE.txt "$stage/licenses/SDL3.txt"
cp -r /opt/win-deps/licenses/* "$stage/licenses/"
# Linked into the exe with the C runtime.
cp /opt/llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt "$stage/licenses/mingw-w64-runtime.txt"

# Nothing but SDL3.dll and Windows' own libraries may be needed.
if x86_64-w64-mingw32-objdump -p "$stage/$NAME.exe" | grep 'DLL Name' \
    | grep -iE 'libc\+\+|libunwind|libwinpthread|libgcc|vulkan'; then
  echo "$NAME.exe links a library the package does not carry" >&2
  exit 1
fi
if grep -rqaF "$repo" "$stage"; then
  echo "the package names the folder it was built from: $repo" >&2
  exit 1
fi
(cd /out && rm -f "$folder.zip" && zip -qr "$folder.zip" "$folder")
echo "Created $folder.zip"
