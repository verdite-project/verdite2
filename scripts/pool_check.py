#!/usr/bin/env python3
"""Checks that no place in the game fills one of the game's fixed pools: visits every region with the
furthest view, stopping among its things, and reads the agent's pools at each stop. What asks
a full pool goes without: the weapon is not drawn, a creature stands still or is silent.

    nix develop -c python3 scripts/pool_check.py BINARY --disc IMAGE.cue [--stops 12] [--regions 0,1,2]

Two games run side by side, half the regions each. Fails if a pool was full at any stop.
"""

import argparse
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

from drive import Game

CELL = 2048
SETTINGS = {"display": {"resolution_scale": 1, "frame_rate": 120, "aspect": "21:9"}, "graphics": {"render_distance": 15},
            "debug": {"enabled": True}}
ENV = {"KF_BETWEEN_FRAMES": "1"}  # turbo draws what a player's frame rate does
YAWS = (0, 1024, 2048, 3072)
SHARED = ("voices",)  # full is ordinary: the least important sound gives way
SETTLE_MS = 700  # the models come off the disc


class Tour:
    """Stops spread over a region: each time the unvisited thing nearest the start of the list of
    those seen so far, far from every stop before it. The agent lists only what is nearest."""

    APART = 5 * CELL

    def __init__(self, game):
        self.game, self.seen, self.been = game, [], []

    def look(self):
        near = self.game.command("nearby 65536")
        self.seen += [thing["pos"] for table in ("entities", "objects", "effects") for thing in near[table]["items"]]

    def next_stop(self):
        self.seen = [at for at in self.seen
                     if all(max(abs(at[0] - x), abs(at[2] - z)) >= self.APART for x, z in self.been)]
        if not self.seen:
            return None
        x, _, z = self.seen.pop(0)
        self.been.append((x, z))
        return x, z


def visit(binary, disc, regions, stops, port):
    """The most of each pool used, by region, and how many stops found it full."""
    out = {}
    with Game(binary, disc, port=port, settings=SETTINGS, env=ENV) as game:
        game.command("turbo on")
        game.reach_area()
        game.command("debugset invincible on")
        for region in regions:
            game.warp(region)
            most, room, full, looked = Counter(), {}, Counter(), 0
            tour = Tour(game)
            for _ in range(stops):
                tour.look()
                if (stop := tour.next_stop()) is None:
                    break
                x, z = stop
                for yaw in YAWS:
                    try:
                        game.command(f"teleport {x} {z} {yaw}")
                    except RuntimeError:
                        continue  # no floor there
                    game.command("press select 60")  # closes a message the place shows
                    game.wait_ms(SETTLE_MS)
                    looked += 1
                    for name, value in game.command("pools").items():
                        if not isinstance(value, list):
                            continue
                        used, room[name] = value
                        most[name] = max(most[name], used)
                        full[name] += used >= room[name] and name not in SHARED
            out[region] = (looked, most, room, full)
        game.quit()
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("binary")
    parser.add_argument("--disc", required=True)
    parser.add_argument("--stops", type=int, default=12)
    parser.add_argument("--regions", default="0,1,2,3,4,5,6,7")
    parser.add_argument("--port", type=int, default=27930)
    args = parser.parse_args()
    regions = [int(region) for region in args.regions.split(",")]
    halves = [half for half in (regions[0::2], regions[1::2]) if half]
    with ThreadPoolExecutor(2) as pool:
        runs = pool.map(lambda job: visit(args.binary, args.disc, job[1], args.stops, args.port + job[0]), enumerate(halves))
        found = {region: result for run in runs for region, result in run.items()}
    failed = False
    for region, (looked, most, room, full) in sorted(found.items()):
        print(f"region {region}, {looked} views: " + ", ".join(
            f"{name} {most[name]}/{room[name]}" + (f" FULL in {full[name]}" if full[name] else "") for name in room))
        failed |= looked == 0 or any(full.values())
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
