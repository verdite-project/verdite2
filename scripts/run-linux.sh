#!/usr/bin/env bash
# Run the nix-built game on a non-NixOS host. The Vulkan loader and its drivers are the host's.
# Pass the disc: scripts/run-linux.sh --disc "<image>.cue". KF_PRESET=linux32 runs the 32-bit build.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
preset="${KF_PRESET:-linux}"
case "$preset" in
    *32) libraries=/usr/lib ;;
    *) libraries=/usr/lib64 ;;
esac
export LD_LIBRARY_PATH="$libraries${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$root/build/$preset/verdite2" "$@"
