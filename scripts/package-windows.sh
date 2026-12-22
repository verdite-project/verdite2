#!/usr/bin/env bash
# Cross-builds the Windows release in a container (packaging/windows/), with llvm-mingw.
#   scripts/package-windows.sh [VERSION]    -> dist/Verdite2-VERSION-win-x64.zip
# The installer is made from the zip by packaging/windows/make-installer.ps1.
# VERSION defaults to what scripts/version.sh says.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
version="$(VERDITE_VERSION="${1:-${VERDITE_VERSION:-}}" "$root/scripts/version.sh")"
engine="$(command -v podman || command -v docker)" || { echo "Needs podman or docker." >&2; exit 1; }
out="$root/build/windows-package"
# The compiler cache outlives the build directory; CI keeps it between runs.
ccache="$root/build/ccache/windows"
mkdir -p "$out" "$ccache" "$root/dist"
image="$("$root/scripts/builder-image.sh" windows)"
# The repository and git's own directory at their real paths: a worktree's and the submodule's
# .git files name them that way.
common="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)"
"$engine" run --rm --security-opt label=disable -e "VERDITE_VERSION=$version" -e VERDITE2_BUILD -e CMAKE_BUILD_PARALLEL_LEVEL \
  -v "$root:$root:ro" -v "$common:$common:ro" -v "$out:/out" \
  -v "$ccache:/ccache" -e CCACHE_DIR=/ccache -e CCACHE_MAXSIZE \
  "$image" sh "$root/packaging/windows/build.sh" "$root" "$version"
package="Verdite2-$version-win-x64.zip"
mv "$out/$package" "$root/dist/"
echo "dist/$package"
