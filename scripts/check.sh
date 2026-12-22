#!/usr/bin/env bash
# Before a push: build plain and under ASan and UBSan, then, side by side, the tests, the smoke run
# (scripts/smoke.py: boot, walk, warp, quit) of each build, and the lint of our code.
#   scripts/check.sh [--quick] [--base REF] [--disc IMAGE.cue] [--port N]
#   --quick     skip the sanitizer build
#   --base REF  lint port/ and tests/ on the lines changed since REF (default HEAD: the uncommitted ones)
#   --disc      the game's disc for the smoke runs (default KF_DISC); without one they are skipped
#   --port N    the smoke runs' agent ports, N and N + 1 (default KF_CHECK_PORT, else 27911)
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
if [ -z "${IN_NIX_SHELL:-}" ]; then
    exec nix develop -c "$0" "$@"
fi

quick=0
base=HEAD
disc="${KF_DISC:-}"
port="${KF_CHECK_PORT:-27911}"
while [ $# -gt 0 ]; do
    case "$1" in
        --quick) quick=1 ;;
        --base) base="$2"; shift ;;
        --disc) disc="$2"; shift ;;
        --port) port="$2"; shift ;;
        *) echo "usage: scripts/check.sh [--quick] [--base REF] [--disc IMAGE.cue] [--port N]" >&2; exit 2 ;;
    esac
    shift
done

step() { printf '\n== %s\n' "$1"; }
presets=(linux)
[ "$quick" = 1 ] || presets+=(sanitize)

for preset in "${presets[@]}"; do
    step "build $preset"
    cmake --preset "$preset" >/dev/null
    cmake --build --preset "$preset"
done

# The checks do not depend on each other: they run side by side, each into its own log.
logs="$(mktemp -d)"
trap 'rm -rf "$logs"' EXIT
names=()
pids=()
start() { # NAME COMMAND...
    local name="$1"
    shift
    "$@" >"$logs/$name" 2>&1 &
    names+=("$name")
    pids+=($!)
}
for preset in "${presets[@]}"; do
    start "tests-$preset" ctest --test-dir "build/$preset" --output-on-failure
    if [ -n "$disc" ]; then
        start "smoke-$preset" python3 scripts/smoke.py "build/$preset/verdite2" --disc "$disc" --port "$port"
    fi
    port=$((port + 1))
done
# Lint uses every core; the smoke runs come first.
start lint nice -n 10 python3 scripts/lint.py --base "$base"

failed=0
for i in "${!pids[@]}"; do
    if wait "${pids[$i]}"; then result=passed; else result=FAILED; failed=1; fi
    step "${names[$i]}: $result"
    if [ "$result" = FAILED ]; then cat "$logs/${names[$i]}"; else tail -n 1 "$logs/${names[$i]}"; fi
done
[ -n "$disc" ] || printf '\nsmoke skipped: no disc (--disc or KF_DISC)\n'
[ "$quick" = 0 ] || printf '\nquick: no sanitizer build\n'
[ "$failed" = 0 ] || { printf '\ncheck: FAILED\n'; exit 1; }
printf '\ncheck: passed\n'
