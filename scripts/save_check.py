#!/usr/bin/env python3
"""Two builds must write the same memory card file and load each other's.

Each build plays the same steps (regions left and entered, items held) and saves. Then each build
loads each file, by dying with gameplay.reload_on_death on, and must stand where the save was made.

    scripts/save_check.py BINARY_A BINARY_B --disc "<image>.cue"      (or KF_DISC)
"""

import argparse
import os
import shutil
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import drive

PORT = 27914
SETTINGS = {"display": {"resolution_scale": 1}, "gameplay": {"reload_on_death": True}}
ITEMS = ((5, 1), (70, 3), (71, 2))
PLACE = ("pos", "region", "hp", "mp")


def save(game):
    """Drives the save point's menu to a new file; returns its path."""
    card = game.folder / "card"
    before = set(card.iterdir())
    game.command("savemenu")
    # Cross opens the row, confirms, and dismisses what follows; the file appears once written.
    game.wait_until(lambda s: set(card.iterdir()) - before, "no save file appeared",
                    lambda s: game.command("press cross 100"))
    game.wait_ms(1500)
    (path,) = set(card.iterdir()) - before
    return path


def write_save(binary, disc, folder):
    with drive.Game(binary, disc, port=PORT, settings=SETTINGS, folder=folder) as game:
        game.reach_area()
        for item, count in ITEMS:
            game.command(f"give {item} {count}")
        for region in (1, 2):  # leaving a region stores its state in the saved arena
            game.warp(region)
            game.wait_ms(1000)
        path = save(game)
        place = game.state()
        game.quit()
        return path, {key: place[key] for key in PLACE}


def load_save(binary, disc, folder, saved):
    """The place the player stands after the load."""
    with drive.Game(binary, disc, port=PORT, settings=SETTINGS, folder=folder) as game:
        game.reach_area()
        own = save(game)  # the slot a death reloads
        shutil.copyfile(saved, own)
        region = game.state()["region"]
        game.command("kill")
        game.wait_until(lambda s: s["inArea"] and s.get("region") != region and s.get("hp", 0) > 0,
                        "the save did not load")
        now = game.wait_ms(1000)
        game.quit()
        return {key: now[key] for key in PLACE}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("binaries", nargs=2)
    parser.add_argument("--disc", default=os.environ.get("KF_DISC"), help="the game's .cue (or KF_DISC)")
    args = parser.parse_args()
    if not args.disc:
        parser.error("--disc or KF_DISC is required")

    with TemporaryDirectory() as temporary:
        root = Path(temporary)
        written = [write_save(binary, args.disc, root / f"write{i}") for i, binary in enumerate(args.binaries)]
        (path_a, _), (path_b, _) = written
        data_a, data_b = path_a.read_bytes(), path_b.read_bytes()
        different = [i for i, (a, b) in enumerate(zip(data_a, data_b)) if a != b]
        print(f"files: {len(data_a)} and {len(data_b)} bytes, {len(different)} differ at {different[:200]}")
        failed = len(data_a) != len(data_b) or bool(different)
        for w, (path, place) in enumerate(written):
            for l, binary in enumerate(args.binaries):
                found = load_save(binary, args.disc, root / f"load{w}{l}", path)
                print(f"written by {'AB'[w]}, loaded by {'AB'[l]}: {found}")
                if found != place:
                    print(f"  expected {place}")
                    failed = True
    print(f"save check: {'FAILED' if failed else 'passed'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
