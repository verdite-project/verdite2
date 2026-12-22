#!/usr/bin/env bash
# Run the nix-built game on a non-NixOS host. It needs the host's Mesa EGL driver: nix's libglvnd
# finds it only through the vendor files, and the loader only through the host's library folder.
# Pass the disc: scripts/run-linux.sh --disc "<image>.cue". KF_PRESET=linux32 runs the 32-bit build.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
preset="${KF_PRESET:-linux}"
case "$preset" in
    *32) libraries=/usr/lib ;;
    *) libraries=/usr/lib64 ;;
esac
export __EGL_VENDOR_LIBRARY_DIRS="${__EGL_VENDOR_LIBRARY_DIRS:-/usr/share/glvnd/egl_vendor.d}"
export LD_LIBRARY_PATH="$libraries${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$root/build/$preset/verdite2" "$@"
