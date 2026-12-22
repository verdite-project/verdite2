#!/usr/bin/env python3
"""Boot the game with no window, press through the title into the first area, walk, warp to another region, quit.

Fails if the game does not start, a command fails, the game never reaches an area, the player does
not move, the warp does not land, the picture is one flat colour, the game does not exit cleanly, the
Vulkan validation layers report an error, or a sanitizer reports anything not listed in KNOWN (retail behaviour, docs/verdite-port.md, "Agent channel
and regions"). The memory card, settings and user folder are a fresh temporary folder's, never the player's.

    scripts/smoke.py BINARY --disc "<image>.cue"      (or KF_DISC)
"""

import argparse
import os
import subprocess
import sys
import time

import drive

PORT = 27911  # not the agent's default 27900, so a running game does not get in the way
KNOWN = ("collision_query.cpp:44", "map_object_action_update.cpp:925", "map_object_action_update.cpp:954",
         "effect_pool_sweep.cpp:35")
WARP_REGION = 1


def play(game):
    """Returns a description of what went wrong, or None."""
    game.reach_area()
    start = game.state()
    game.command("press up 3000")
    now = game.wait_ms(3500)
    if now.get("pos") == start.get("pos"):
        return f"the player did not move from {start.get('pos')}"
    game.warp(WARP_REGION)
    picture = game.folder / "snap.ppm"
    game.command(f"snap {picture}")
    _, _, pixels = drive.read_picture(picture)
    if len(set(zip(pixels[0::3], pixels[1::3], pixels[2::3]))) < 16:
        return "the picture has fewer than 16 colours"
    code = game.quit()
    return f"the game exited with {code}" if code != 0 else None


def sanitizer_reports(output):
    rows = [row for row in output.splitlines() if "runtime error:" in row or "Sanitizer" in row]
    return [row for row in rows if not any(known in row for known in KNOWN)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("binary")
    parser.add_argument("--disc", default=os.environ.get("KF_DISC"), help="the game's .cue (or KF_DISC)")
    parser.add_argument("--port", type=int, default=PORT, help="the command channel's, for runs side by side")
    args = parser.parse_args()
    if not args.disc:
        parser.error("--disc or KF_DISC is required")

    started = time.monotonic()
    with drive.Game(args.binary, args.disc, port=args.port) as game:
        try:
            problem = play(game)
        except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
            problem = str(error)
        output = game.output()
    if problem is None and (reports := sanitizer_reports(output)):
        problem = "a sanitizer reported:\n" + "\n".join(reports)
    if problem is None and "[vulkan] error" in output:
        problem = "the Vulkan validation layers reported an error"
    if problem:
        print(output[-4000:])
        print(f"smoke: FAILED: {problem}")
        return 1
    print(f"smoke: booted, walked, warped, quit in {time.monotonic() - started:.0f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
