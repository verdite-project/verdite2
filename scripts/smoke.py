#!/usr/bin/env python3
"""Boot the game with no window, press through the title into the first area, walk, warp to another region, quit.

Fails if the game does not start, a command fails, the game never reaches an area, the player does
not move, the warp does not land, the game does not exit cleanly, or a sanitizer reports anything
not listed in KNOWN (retail behaviour, docs/verdite-port.md, "Agent channel and regions"). The
memory card, settings and user folder are a fresh temporary folder's, never the player's.

    scripts/smoke.py BINARY --disc "<image>.cue"      (or KF_DISC)

Drives the game through the agent channel (port/src/platform/agent.cpp) on its own port, on SDL's
offscreen video driver with dummy audio, with the host's 32-bit EGL driver as scripts/run-linux.sh
finds it.
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

PORT = 27911  # not the agent's default 27900, so a running game does not get in the way
TIMEOUT_S = 180
KNOWN = ("collision_query.cpp:44", "map_object_action_update.cpp:925", "map_object_action_update.cpp:954",
         "effect_pool_sweep.cpp:35")
WARP_REGION = 1


class Channel:
    def __init__(self, deadline):
        while True:
            try:
                self.socket = socket.create_connection(("127.0.0.1", PORT), timeout=30)
                break
            except OSError:
                if time.monotonic() > deadline:
                    raise RuntimeError("the command channel never opened")
                time.sleep(0.2)
        self.reader = self.socket.makefile("r")

    def close(self):
        self.reader.close()
        self.socket.close()

    def command(self, line):
        self.socket.sendall((line + "\n").encode())
        line_back = self.reader.readline()
        if not line_back:
            raise RuntimeError(f"{line}: the game closed the channel")
        reply = json.loads(line_back)
        if not reply.get("ok"):
            raise RuntimeError(f"{line}: {reply}")
        return reply

    def state(self):
        return self.command("state")["state"]


def wait_until(channel, deadline, test, what, between=None):
    """Polls state until test(state) holds; between(state) runs on each miss."""
    while not test(now := channel.state()):
        if time.monotonic() > deadline:
            raise RuntimeError(f"{what}; last state {now}")
        if between:
            between(now)
        time.sleep(0.25)
    return now


def drive(deadline):
    """Returns a description of what went wrong, or None."""
    channel = Channel(deadline)
    try:
        # The opening movies, the title, NEW: Cross takes each, as a player would.
        wait_until(channel, deadline, lambda s: s["inArea"], "the game never reached an area",
                   lambda s: channel.command("press cross 100"))
        channel.command("release")
        start = channel.state()
        channel.command("press up 3000")
        now = wait_until(channel, deadline, lambda s: s["clockMs"] >= start["clockMs"] + 3500,
                         "the game clock stopped")
        if now.get("pos") == start.get("pos"):
            return f"the player did not move from {start.get('pos')}"
        channel.command(f"warp {WARP_REGION}")
        wait_until(channel, deadline, lambda s: s["inArea"] and s.get("region") == WARP_REGION,
                   f"the warp to region {WARP_REGION} did not land")
        channel.command("quit")
    finally:
        channel.close()
    return None


def environment(user_folder):
    env = dict(os.environ)
    env.update({
        "KF_SHELL": str(PORT),
        "XDG_DATA_HOME": user_folder,  # SDL's pref path: the user folder
        "SDL_VIDEO_DRIVER": "offscreen",
        "SDL_AUDIO_DRIVER": "dummy",
        # LeakSanitizer reports one allocation from an uninstrumented library (docs/verdite-port.md).
        "ASAN_OPTIONS": "abort_on_error=0:detect_leaks=0",
        "UBSAN_OPTIONS": "print_stacktrace=1",
        "__EGL_VENDOR_LIBRARY_DIRS": env.get("__EGL_VENDOR_LIBRARY_DIRS", "/usr/share/glvnd/egl_vendor.d"),
        "LD_LIBRARY_PATH": "/usr/lib" + (":" + env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else ""),
    })
    return env


def sanitizer_reports(output):
    rows = [row for row in output.splitlines() if "runtime error:" in row or "Sanitizer" in row]
    return [row for row in rows if not any(known in row for known in KNOWN)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("binary")
    parser.add_argument("--disc", default=os.environ.get("KF_DISC"), help="the game's .cue (or KF_DISC)")
    args = parser.parse_args()
    if not args.disc:
        parser.error("--disc or KF_DISC is required")

    started = time.monotonic()
    with tempfile.TemporaryDirectory() as folder:
        card = Path(folder) / "card"
        card.mkdir()
        settings = Path(folder) / "settings.json"
        settings.write_text('{"display": {"resolution_scale": 1}}')
        with open(Path(folder) / "game.log", "w+") as log:
            game = subprocess.Popen(
                [args.binary, "--disc", args.disc, "--saves", str(card), "--settings", str(settings)],
                env=environment(folder), stdout=log, stderr=subprocess.STDOUT)
            try:
                problem = drive(started + TIMEOUT_S)
            except (OSError, RuntimeError, ValueError) as error:
                problem = str(error)
            try:
                game.wait(timeout=30 if problem is None else 5)
            except subprocess.TimeoutExpired:
                game.kill()
                game.wait()
                problem = problem or "the game did not exit after quit"
            log.seek(0)
            output = log.read()

    if problem is None and game.returncode != 0:
        problem = f"the game exited with {game.returncode}"
    if problem is None and (reports := sanitizer_reports(output)):
        problem = "a sanitizer reported:\n" + "\n".join(reports)
    if problem:
        print(output[-4000:])
        print(f"smoke: FAILED: {problem}")
        return 1
    print(f"smoke: booted, walked, warped, quit in {time.monotonic() - started:.0f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
