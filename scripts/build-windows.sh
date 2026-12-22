#!/usr/bin/env bash
# Runs the windows preset in its builder image: build/windows/Verdite2.exe, for trying a change.
#   scripts/build-windows.sh [cmake --build arguments]
#   scripts/build-windows.sh --lint    then clang-tidy on the sources only Windows compiles
# scripts/package-windows.sh makes the package.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
engine="$(command -v podman || command -v docker)" || { echo "Needs podman or docker." >&2; exit 1; }
image="${KF_WINDOWS_BUILDER:-$("$root/scripts/builder-image.sh" windows)}"
mkdir -p "$root/build/windows"
steps='cmake --preset windows && cmake --build --preset windows "$@"'
if [ "${1:-}" = --lint ]; then
  shift
  steps='cmake --preset windows && cmake --build --preset windows &&
    clang-tidy --quiet -p build/windows $(find port -name "*_windows.cpp")'
fi
# The repository and git's own directory at their real paths: a worktree's and the submodule's .git
# files name them that way. Only the build directory can be written to.
common="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)"
"$engine" run --rm --security-opt label=disable -w "$root" -e VERDITE_VERSION -e VERDITE2_BUILD \
  -v "$root:$root:ro" -v "$common:$common:ro" -v "$root/build/windows:$root/build/windows" \
  "$image" sh -c "$steps" sh "$@"
