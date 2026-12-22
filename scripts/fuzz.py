#!/usr/bin/env python3
"""Plays King's Field II many times at once, headless, seeded and under turbo, and sorts
what went wrong by where it went wrong. The game's side is port/src/platform/fuzz.cpp
(switches in port/include/kf/platform/fuzz.h); see "Fuzzing" in docs/verdite-port.md.

    python3 scripts/fuzz.py --disc GAME.cue --runs 16
    python3 scripts/fuzz.py --disc GAME.cue --preset sanitize --runs 8
    python3 scripts/fuzz.py --disc GAME.cue --replay fuzz/runs/000007
    python3 scripts/fuzz.py --disc GAME.cue --check-determinism --runs 4

Writes fuzz/report.md and fuzz/report.json (gitignored).
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from drive import driver_folder

ROOT = Path(__file__).resolve().parent.parent
FUZZ_LINE = re.compile(r"^\[KF2-FUZZ\] (\{.*\})$")
SANITIZER = re.compile(r"(runtime error: .*|ERROR: AddressSanitizer: [\w-]+)")
SOURCE_PLACE = re.compile(r"(src/[\w/]+\.(?:cpp|c|h)):(\d+)")
FRAME = re.compile(r"\((\+0x[0-9a-f]+)\)")


def binary(preset):
    return ROOT / "build" / preset / "verdite2"


def environment(exe, seed, run_dir, ticks, extra):
    env = dict(os.environ)
    env.update({
        "SDL_VIDEO_DRIVER": "offscreen",
        "SDL_AUDIO_DRIVER": "dummy",
        "KF_FUZZ_TICKS": str(ticks),
        "KF_FUZZ_OUT": str(run_dir / "fuzz-input.log"),
        "KF_TRACE": str(run_dir / "trace.txt"),
        "ASAN_OPTIONS": "detect_leaks=0",
        "UBSAN_OPTIONS": "print_stacktrace=1",
        "__EGL_VENDOR_LIBRARY_DIRS": env.get("__EGL_VENDOR_LIBRARY_DIRS", "/usr/share/glvnd/egl_vendor.d"),
        "LD_LIBRARY_PATH": driver_folder(exe) + (":" + env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else ""),
    })
    if seed is not None:
        env["KF_FUZZ"] = str(seed)
    env.update(extra)
    return env


def resolve_frames(exe, offsets):
    if not offsets:
        return []
    try:
        out = subprocess.run(["addr2line", "-f", "-C", "-e", str(exe), *offsets],
                             capture_output=True, text=True, timeout=60).stdout.splitlines()
    except (OSError, subprocess.SubprocessError):
        return offsets
    names = out[0::2]
    return [name for name in names if name and not name.startswith("kf_psx_note")]


def classify(exe, code, log_text, known):
    """The outcome and its signature."""
    events = [json.loads(m.group(1)) for line in log_text.splitlines() if (m := FUZZ_LINE.match(line))]
    end = next((e for e in reversed(events) if e.get("event") == "end"), None)
    sanitizer = []
    for line in log_text.splitlines():
        m = SANITIZER.search(line)
        if not m:
            continue
        place = SOURCE_PLACE.search(line)
        signature = (f"{place.group(1)}:{place.group(2)} " if place else "") + re.sub(r"0x[0-9a-f]+", "0x?", m.group(1))
        signature = re.sub(r"index -?\d+", "index N", signature)
        if not any(k in signature for k in known):
            sanitizer.append(signature[:200])
    if "fatal signal" in log_text or code < 0 or code in (134, 139) or "AddressSanitizer" in log_text:
        frames = resolve_frames(exe, FRAME.findall(log_text.split("fatal signal", 1)[-1])[:8])
        top = " < ".join(frames[:3]) if frames else (sanitizer[0] if sanitizer else f"exit {code}")
        return "crash", top, events
    if code == 124:
        return "timeout", "timeout", events
    if sanitizer:
        return "sanitizer", sanitizer[0], events
    if end and end.get("violations"):
        return "violation", ",".join(sorted(end.get("kinds", {}))), events
    if code != 0 or end is None:
        return "fail", f"exit {code}", events
    return "ok", "", events


def run_one(args, seed, run_dir, extra=None):
    run_dir.mkdir(parents=True, exist_ok=True)
    card = run_dir / "card"
    shutil.rmtree(card, ignore_errors=True)
    card.mkdir()
    exe = binary(args.preset)
    env = environment(exe, seed, run_dir, args.ticks, extra or {})
    # The run's own settings: the console's resolution, since nobody watches.
    (run_dir / "settings.json").write_text('{"display": {"resolution_scale": 1}}')
    started = time.time()
    with open(run_dir / "run.log", "w") as log:
        try:
            code = subprocess.run([str(exe), "--saves", str(card), "--settings", str(run_dir / "settings.json"), "--disc", args.disc], env=env,
                                  stdout=log, stderr=subprocess.STDOUT, timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            code = 124
    log_text = (run_dir / "run.log").read_text(errors="replace")
    outcome, signature, events = classify(exe, code, log_text, args.known)
    regions = sorted({e.get("region") for e in events if e.get("event") == "status" and e.get("inArea")})
    return {"seed": seed, "dir": str(run_dir), "outcome": outcome, "signature": signature, "code": code,
            "seconds": round(time.time() - started, 1), "regions": regions}


def write_report(results, out_dir):
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "report.json").write_text(json.dumps(results, indent=1))
    counts = {}
    for r in results:
        counts[r["outcome"]] = counts.get(r["outcome"], 0) + 1
    lines = ["# Fuzz report", "", ", ".join(f"{k}: {v}" for k, v in sorted(counts.items())), ""]
    groups = {}
    for r in results:
        if r["outcome"] != "ok":
            groups.setdefault((r["outcome"], r["signature"]), []).append(r)
    for (outcome, signature), runs in sorted(groups.items(), key=lambda g: -len(g[1])):
        lines += [f"## {outcome}: {signature}", "", "seeds: " + ", ".join(str(r["seed"]) for r in runs),
                  f"replay: `python3 scripts/fuzz.py --disc DISC --replay {runs[0]['dir']}`", ""]
    reached = sorted({region for r in results for region in r["regions"]})
    lines += [f"regions reached: {reached}", ""]
    (out_dir / "report.md").write_text("\n".join(lines))
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--disc", default=os.environ.get("KF_DISC"), help="the game's .cue (or KF_DISC)")
    parser.add_argument("--preset", default="linux", help="the build: linux or sanitize")
    parser.add_argument("--runs", type=int, default=8)
    parser.add_argument("--first-seed", type=int, default=1)
    parser.add_argument("--ticks", type=int, default=72000, help="game-clock ticks per run (60 a second)")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    parser.add_argument("--timeout", type=int, default=900, help="wall seconds per run")
    parser.add_argument("--out", default=str(ROOT / "fuzz"))
    parser.add_argument("--replay", help="a run directory to play back with its recording")
    parser.add_argument("--check-determinism", action="store_true", help="run each seed twice; traces must match")
    parser.add_argument("--known", action="append", default=[],
                        help="a sanitizer report to leave out (substring); repeatable")
    args = parser.parse_args()
    if not args.disc:
        parser.error("--disc or KF_DISC is required")
    if not binary(args.preset).exists():
        parser.error(f"no build at {binary(args.preset)}")
    out_dir = Path(args.out)

    if args.replay:
        source = Path(args.replay)
        target = source.parent / (source.name + "-replay")
        result = run_one(args, None, target, {"KF_FUZZ_REPLAY": str(source / "fuzz-input.log")})
        same = (source / "trace.txt").exists() and (source / "trace.txt").read_bytes() == (target / "trace.txt").read_bytes()
        print(json.dumps(result), "trace equal" if same else "trace differs")
        return 0

    seeds = list(range(args.first_seed, args.first_seed + args.runs))
    jobs = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for seed in seeds:
            jobs.append(pool.submit(run_one, args, seed, out_dir / "runs" / f"{seed:06d}"))
            if args.check_determinism:
                jobs.append(pool.submit(run_one, args, seed, out_dir / "runs" / f"{seed:06d}-again"))
        results = []
        for job in concurrent.futures.as_completed(jobs):
            r = job.result()
            results.append(r)
            print(f"seed {r['seed']:>6} {r['outcome']:<9} {r['seconds']:>6}s {r['signature']}", flush=True)
    results.sort(key=lambda r: (r["seed"], r["dir"]))

    if args.check_determinism:
        differing = []
        for seed in seeds:
            a = out_dir / "runs" / f"{seed:06d}" / "trace.txt"
            b = out_dir / "runs" / f"{seed:06d}-again" / "trace.txt"
            if not a.exists() or not b.exists() or a.read_bytes() != b.read_bytes():
                differing.append(seed)
        print("determinism:", "all equal" if not differing else f"differ for seeds {differing}")

    counts = write_report([r for r in results if not r["dir"].endswith("-again")], out_dir)
    print(counts, "->", out_dir / "report.md")
    return 0 if set(counts) <= {"ok"} else 1


if __name__ == "__main__":
    sys.exit(main())
