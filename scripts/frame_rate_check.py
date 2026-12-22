#!/usr/bin/env python3
"""Checks that the frame rate leaves the game's speed alone: the same scripted
play, in real time, at each frame rate, compared by the clock tick each world
update came at and by the game's state (KF_TRACE).

    nix develop -c python3 scripts/frame_rate_check.py BINARY --disc IMAGE.cue [--rates 15,60,144,0]
"""

import argparse
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from drive import Game

CROSS, FORWARD, RIGHT, LEFT = 0x40, 0x1000, 0x2000, 0x8000
PLAY_FROM = 1800  # ticks: the opening, the title and NEW are done
MEASURE_MS = 15000


def pad_script():
    taps = [(tick + held, mask) for tick in range(300, PLAY_FROM - 200, 90) for held, mask in ((0, CROSS), (10, 0))]
    play = [(PLAY_FROM + step * 60, mask)
            for step, mask in enumerate([FORWARD, FORWARD | RIGHT, FORWARD, LEFT, FORWARD, CROSS, 0] * 6)]
    return ",".join(f"{tick}:{mask:x}" for tick, mask in taps + play)


def run(binary, disc, rate, port):
    with tempfile.TemporaryDirectory() as folder:
        trace = Path(folder) / "trace"
        settings = {"display": {"resolution_scale": 2, "frame_rate": rate}}
        env = {"KF_PAD_SCRIPT": pad_script(), "KF_TRACE": str(trace)}
        with Game(binary, disc, port=port, settings=settings, env=env, folder=folder) as game:
            game.wait_until(lambda s: s["clockMs"] * 60 // 1000 > PLAY_FROM, "never came to the play")
            before = game.state()
            after = game.wait_ms(MEASURE_MS)
            game.quit()
        shown = (after["picturesShown"] - before["picturesShown"]) * 1000 / (after["clockMs"] - before["clockMs"])
        first, last = before["clockMs"] * 60 // 1000, after["clockMs"] * 60 // 1000
        updates = [line.split() for line in trace.read_text().splitlines()[2:]]
        return {"rate": rate, "shown": shown, "end": after,
                "updates": [(int(u[1]), u[2:]) for u in updates if first <= int(u[1]) <= last]}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("binary")
    parser.add_argument("--disc", required=True)
    parser.add_argument("--rates", default="15,30,60,144,360,0")
    parser.add_argument("--port", type=int, default=27920)
    args = parser.parse_args()
    rates = [int(rate) for rate in args.rates.split(",")]
    with ThreadPoolExecutor(3) as pool:
        runs = list(pool.map(lambda job: run(args.binary, args.disc, job[1], args.port + job[0]), enumerate(rates)))
    failed = False
    original = {tick: state for tick, state in runs[0]["updates"]}
    for result in runs:
        ticks = [tick for tick, _ in result["updates"]]
        steps = Counter(b - a for a, b in zip(ticks, ticks[1:]))
        a_second = (len(ticks) - 1) * 60 / (ticks[-1] - ticks[0])
        same = sum(original.get(tick) == state for tick, state in result["updates"])
        print(f"{result['rate'] or 'uncapped':>8}: {result['shown']:7.1f} pictures a second, {a_second:.2f} updates a second, "
              f"ticks between updates {dict(steps)}, {same} of {len(ticks)} updates in the first run's state, at {result['end']['pos']}")
        failed |= any(step != 4 for step, count in steps.items() if count > 2)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
