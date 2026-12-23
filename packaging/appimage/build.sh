#!/bin/sh
# Builds the AppImage inside the builder image (scripts/package-linux.sh runs it):
#   build.sh REPO VERSION
#   REPO   this repository, read-only, at its own path (git finds a worktree's and the
#          submodule's repositories by absolute path)
#   /out   the build directory and the finished AppImage
set -eu
repo=$1
version=$2
. "$repo/packaging/package.env"
build=/out/build
appdir=/out/AppDir
file="$NAME-$version-x86_64.AppImage"

# Line tables stay in, so a crash report can be read. The C++ runtime is linked in: the game needs
# only glibc and the libraries every desktop has. libstdc++ 12's stable_sort calls a function clang
# 21 calls deprecated, which is the header's matter, not the code's.
# The builder's own folders are nobody's business.
short_paths="-ffile-prefix-map=$build=build -ffile-prefix-map=$repo=verdite2"
cmake -S "$repo" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/opt/deps \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DCMAKE_C_FLAGS="$short_paths" \
  -DCMAKE_CXX_FLAGS="$short_paths -gline-tables-only -Wno-error=deprecated-declarations" \
  -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -fuse-ld=lld-21" \
  -DCMAKE_INSTALL_RPATH='$ORIGIN/../lib'
cmake --build "$build" --target verdite2

rm -rf "$appdir"
cmake --install "$build" --prefix "$appdir/usr"
licenses="$appdir/usr/share/doc/$APP_ID/licenses"
mkdir -p "$appdir/usr/lib" "$licenses"
cp -L /opt/deps/lib/libSDL3.so.0 "$appdir/usr/lib/"
cp "$repo/packaging/appimage/AppRun" "$appdir/AppRun"
{ cat "$repo/packaging/shared/$APP_ID.desktop"; echo "X-AppImage-Version=$version"; } > "$appdir/$APP_ID.desktop"
# A transparent square: packaging/shared/README.md.
base64 -d > "$appdir/$APP_ID.png" <<'PNG'
iVBORw0KGgoAAAANSUhEUgAAAQAAAAEACAYAAABccqhmAAABFUlEQVR42u3BMQEAAADCoPVP7WsIoAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAeAMBPAAB2ClDBAAAAABJRU5ErkJggg==
PNG
cp "$repo/LICENSE" "$licenses/$NAME.txt"
cp "$repo/third_party/cjson/LICENSE" "$licenses/cJSON.txt"
cp "$repo/third_party/rmlui/LICENSE.txt" "$licenses/RmlUi.txt"
cp "$repo/third_party/rmlui/Include/RmlUi/Core/Containers/LICENSE.txt" "$licenses/RmlUi-containers.txt"
cp "$repo/third_party/freetype/FTL.TXT" "$licenses/FreeType.txt"
cp "$repo/third_party/libchdr/LICENSE.txt" "$licenses/libchdr.txt"
cp "$repo/third_party/libchdr/deps/lzma/LICENSE" "$licenses/LZMA-SDK.txt"
cp "$repo/third_party/libchdr/deps/zlib/LICENSE" "$licenses/zlib.txt"
cp "$repo/third_party/libchdr/deps/zstd/LICENSE" "$licenses/zstd.txt"
cp "$repo/third_party/barlow/OFL.txt" "$licenses/Barlow.txt"
cp "$repo/libverdite/res/fonts/Cabin-OFL.txt" "$licenses/Cabin.txt"
cp "$repo/libverdite/res/fonts/CC0-Kenney-Input-Prompts.txt" "$licenses/Kenney-Input-Prompts.txt"
cp /opt/deps/share/licenses/SDL3/LICENSE.txt "$licenses/SDL3.txt"
for library in vulkan-headers volk vma vk-bootstrap; do
  cp -r "/opt/deps/licenses/$library" "$licenses/"
done

# Nothing from the build image but glibc and the system's own libraries may be needed.
if LD_LIBRARY_PATH='' ldd "$appdir/usr/bin/verdite2" | grep -E 'not found|/opt/deps|libstdc\+\+|libgcc_s'; then
  echo "verdite2 links a library the AppImage does not carry" >&2
  exit 1
fi

if grep -rqaF "$repo" "$appdir"; then
  echo "the package names the folder it was built from: $repo" >&2
  exit 1
fi

# -no-xattrs: SELinux labels from a Fedora host make symlink inodes some unpackers refuse.
appimagetool --no-appstream --mksquashfs-opt -no-xattrs --runtime-file /opt/appimage-runtime "$appdir" "/out/$file"
echo "Created $file"
