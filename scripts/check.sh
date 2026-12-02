#!/usr/bin/env bash
# Before a push: build, run the tests, lint our code, boot the game and walk (scripts/smoke.py),
# then the same build, tests and smoke run under ASan and UBSan. Stops at the first failure.
#   scripts/check.sh [--quick] [--base REF] [--disc IMAGE.cue]
#   --quick     skip the sanitizer build
#   --base REF  lint port/ and tests/ on the lines changed since REF (default HEAD: the uncommitted ones)
#   --disc      the game's disc for the smoke runs (default KF_DISC); without one they are skipped
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
if [ -z "${IN_NIX_SHELL:-}" ]; then
    exec nix develop -c "$0" "$@"
fi

quick=0
base=HEAD
disc="${KF_DISC:-}"
while [ $# -gt 0 ]; do
    case "$1" in
        --quick) quick=1 ;;
        --base) base="$2"; shift ;;
        --disc) disc="$2"; shift ;;
        *) echo "usage: scripts/check.sh [--quick] [--base REF] [--disc IMAGE.cue]" >&2; exit 2 ;;
    esac
    shift
done

step() { printf '\n== %s\n' "$1"; }
smoke() {
    if [ -n "$disc" ]; then
        python3 scripts/smoke.py "build/$1/verdite2" --disc "$disc"
    else
        echo "skipped: no disc (--disc or KF_DISC)"
    fi
}

step "build"
cmake --preset linux >/dev/null
cmake --build --preset linux
step "tests"
ctest --test-dir build/linux --output-on-failure
step "lint"
python3 scripts/lint.py --base "$base"
step "smoke"
smoke linux

if [ "$quick" = 1 ]; then
    printf '\ncheck: passed (quick: no sanitizer build)\n'
    exit 0
fi
step "sanitize build"
cmake --preset sanitize >/dev/null
cmake --build --preset sanitize
step "sanitize tests"
ctest --test-dir build/sanitize --output-on-failure
step "sanitize smoke"
smoke sanitize
printf '\ncheck: passed\n'
