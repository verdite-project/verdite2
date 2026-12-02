#!/usr/bin/env bash
# Run the nix-built game on a non-NixOS host. The game is i686, so it needs the host's 32-bit
# Mesa EGL driver: nix's libglvnd finds it only through the vendor files, and the loader only
# through /usr/lib. Pass the disc: scripts/run-linux.sh --disc "<image>.cue".
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
export __EGL_VENDOR_LIBRARY_DIRS="${__EGL_VENDOR_LIBRARY_DIRS:-/usr/share/glvnd/egl_vendor.d}"
export LD_LIBRARY_PATH="/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$root/build/linux/verdite2" "$@"
