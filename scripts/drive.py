"""Starts the game with no window and drives it through the agent channel
(port/src/platform/agent.cpp). The memory card, settings and user folder are a
fresh folder's, never the player's. Used by smoke.py and the feature checks.

    with drive.Game(binary, disc, port=27911) as game:
        game.reach_area()
        game.command("warp 1")
"""

import json
import os
import socket
import subprocess
import tempfile
import time
from pathlib import Path


def driver_folder(binary):
    """The host's library folder with the graphics driver of the binary's word size."""
    with open(binary, "rb") as program:
        elf_class = program.read(5)[4]
    return "/usr/lib64" if elf_class == 2 else "/usr/lib"


class Game:
    """One run; leaving the block stops it. output() is what it printed."""

    def __init__(self, binary, disc, port=27911, timeout_s=180, settings=None, env=None, folder=None):
        self.deadline = time.monotonic() + timeout_s
        self.port = port
        self._own_folder = None if folder else tempfile.TemporaryDirectory()
        self.folder = Path(folder or self._own_folder.name)
        card = self.folder / "card"
        card.mkdir(parents=True, exist_ok=True)
        settings_path = self.folder / "settings.json"
        settings = dict(settings or {"display": {"resolution_scale": 1}})
        settings["display"] = {"fullscreen": False} | settings.get("display", {})
        settings_path.write_text(json.dumps(settings))
        self._log = open(self.folder / "game.log", "w+")
        self._socket = self._reader = None
        self.binary = binary
        self.process = subprocess.Popen(
            [str(binary), "--disc", str(disc), "--saves", str(card), "--settings", str(settings_path)],
            env=self._environment(env or {}), stdout=self._log, stderr=subprocess.STDOUT)

    def _environment(self, extra):
        env = dict(os.environ)
        env.update({
            "KF_SHELL": str(self.port),
            "XDG_DATA_HOME": str(self.folder),  # SDL's pref path: the user folder
            "SDL_VIDEO_DRIVER": "offscreen",
            "SDL_AUDIO_DRIVER": "dummy",
            "KF_SETUP": "0",  # the first run's setup would hold the game
            # LeakSanitizer reports one allocation from an uninstrumented library (docs/verdite-port.md).
            "ASAN_OPTIONS": "abort_on_error=0:detect_leaks=0",
            "UBSAN_OPTIONS": "print_stacktrace=1",
            # Overlays and frame generators the host inserts stay out; the validation layers come from
            # the nix shell (VK_LAYER_PATH), and what they report fails the smoke run.
            "VK_LOADER_LAYERS_DISABLE": "~implicit~",
            "KF_VK_VALIDATION": "1" if env.get("VK_LAYER_PATH") else "0",
            "LD_LIBRARY_PATH": driver_folder(self.binary) + (":" + env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else ""),
        })
        env.update(extra)
        return env

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self._socket:
            self._reader.close()
            self._socket.close()
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        self._log.close()
        if self._own_folder:
            self._own_folder.cleanup()

    def _connect(self):
        while True:
            try:
                self._socket = socket.create_connection(("127.0.0.1", self.port), timeout=30)
                self._reader = self._socket.makefile("r")
                return
            except OSError:
                if time.monotonic() > self.deadline or self.process.poll() is not None:
                    raise RuntimeError("the command channel never opened") from None
                time.sleep(0.1)

    def command(self, line):
        if not self._socket:
            self._connect()
        self._socket.sendall((line + "\n").encode())
        line_back = self._reader.readline()
        if not line_back:
            raise RuntimeError(f"{line}: the game closed the channel")
        reply = json.loads(line_back)
        if not reply.get("ok"):
            raise RuntimeError(f"{line}: {reply}")
        return reply

    def state(self):
        return self.command("state")["state"]

    def wait_until(self, test, what, between=None):
        """Polls state until test(state) holds; between(state) runs on each miss."""
        while not test(now := self.state()):
            if time.monotonic() > self.deadline:
                raise RuntimeError(f"{what}; last state {now}")
            if between:
                between(now)
            time.sleep(0.25)
        return now

    def wait_ms(self, game_ms):
        start = self.state()["clockMs"]
        return self.wait_until(lambda s: s["clockMs"] >= start + game_ms, "the game clock stopped")

    def reach_area(self):
        """The opening movies, the title, NEW: Cross takes each, as a player would."""
        # The player has HP before the area has placed them: until then the position is zero.
        self.wait_until(lambda s: s["inArea"] and any(s["pos"]), "the game never reached an area",
                        lambda s: self.command("press cross 100"))
        self.command("release")

    def warp(self, region):
        self.command(f"warp {region}")
        self.wait_until(lambda s: s["inArea"] and s.get("region") == region,
                        f"the warp to region {region} did not land")

    def quit(self, timeout_s=30):
        self.command("quit")
        return self.process.wait(timeout=timeout_s)

    def output(self):
        self._log.flush()
        return (self.folder / "game.log").read_text(errors="replace")


def read_picture(path):
    """A snap's (width, height, RGB bytes)."""
    data = Path(path).read_bytes()
    magic, size, _, pixels = data.split(b"\n", 3)
    if magic != b"P6":
        raise ValueError(f"{path} is not a PPM")
    width, height = map(int, size.split())
    return width, height, pixels
