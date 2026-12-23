#!/usr/bin/env python3
"""Checks save states: a game that is saved and goes on, and a fresh process that
loads the state and is given the same inputs, must stay the same game.

    state_check.py --disc IMAGE.cue                 three seeds, linux preset
    state_check.py --disc IMAGE.cue --seeds 1 2 3 4 --save-at 900 --run-on 2400
    state_check.py --disc IMAGE.cue --preset sanitize --damaged

For each seed, run A plays the fuzzer's inputs and warps, saving at one update and
again run-on updates later. Run B starts anew, loads the first save from the title
and presses A's recording back, saving at the same later update. Their state traces
must agree on every update after the save, and the two later saves must be the same
bytes: that covers what the trace does not (sound, video memory, the heap).

The only bytes left out are those the original game leaves over from its stack: vectors'
pads and one dead pointer (UNSET_PADS).

--damaged gives the running game files cut short, with bytes changed, of another
version and of another kind: each must be refused with a message, and the game go on.
"""

import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import drive

ROOT = Path(__file__).resolve().parent.parent


def read_state(path):
    """A state's label and blocks (libverdite/include/verdite/state_file.h)."""
    data = Path(path).read_bytes()
    at = 12
    size, = struct.unpack_from("<I", data, at)
    label = dict(line.split("=", 1) for line in data[at + 4:at + 4 + size].decode().splitlines())
    at += 4 + size
    count, = struct.unpack_from("<I", data, at)
    at += 4
    blocks = {}
    for _ in range(count):
        size, = struct.unpack_from("<I", data, at)
        name = data[at + 4:at + 4 + size].decode()
        at += 4 + size
        size, = struct.unpack_from("<Q", data, at)
        blocks[name] = data[at + 8:at + 8 + size]
        at += 8 + size
    return label, blocks


def trace_rows(path):
    """The trace's lines by update."""
    lines = (line for line in Path(path).read_text().splitlines() if line.strip())
    return {int(line.split()[0]): line for line in lines if line.split()[0].isdigit()}


def play(binary, disc, folder, env, timeout_s=600):
    # A death goes on as the game would have it: a reload would leave the recording behind.
    settings = {"display": {"resolution_scale": 1}, "gameplay": {"reload_on_death": False}}
    with drive.Game(binary, disc, port=0, folder=folder, settings=settings, env={"KF_SHELL": "0", **env}) as game:
        game.process.wait(timeout=timeout_s)
        return game.process.returncode, game.output()


def symbol_places(binary):
    """name -> address, of the program's symbols (GAME's demangled)."""
    text = subprocess.run(["nm", "-C", str(binary)], check=True, capture_output=True, text=True).stdout
    return {name: int(address, 16) for address, _, name in
            (line.split(None, 2) for line in text.splitlines() if not line.startswith(" "))}


def unset_in_memory(binary, memory):
    """The byte places in the memory block of vector pads the original game copies unset from
    its stack: nothing reads them, and every process has its own there."""
    data_size, links = struct.unpack_from("<QI", memory, 0)
    at = 12 + links * 16 + data_size  # GAME's BSS is the second region (state_memory.cpp)
    _, links = struct.unpack_from("<QI", memory, at)
    at += 12 + links * 16
    symbols = symbol_places(binary)
    base = at - symbols["__start_kf_game_bss"]
    places = set()
    for name, pads in UNSET_PADS.items():
        places.update(base + symbols[f"kf_game::{name}"] + pad + byte for pad, size in pads for byte in range(size))
    return places


# Where in each of GAME's variables: (offset, bytes).
UNSET_PADS = {
    # reaction.damage's rotation.pad and motion.pad: the callers' vectors, their pads never set
    "cur_avatar_status": [(388 + 6, 2), (388 + 8 + 6, 2)],
    "sound_status": [(20 + 12, 4)],  # listener_position.pad
    # render_state.view_position.pad; and current_tmd_vertices, which can be left pointing at a stack
    # frame that has ended (as a real pointer it is in the region's links, which are compared)
    "scene_display_sys": [(116424 + 12, 4), (70488, 8)],
    # each EffectRecord's position.pad, rotation.pad and direction.pad
    "effect_status": [(1664 + 88 * record + offset, size) for record in range(255)
                      for offset, size in ((20 + 12, 4), (36 + 6, 2), (52 + 6, 2))],
}
# The geometry block's three matrices (gte.cpp): the bytes that round each one's 3x3 up, and the
# translations of the light and colour ones, which no command reads.
UNSET_GEOMETRY = {*range(18, 20), *range(32 + 18, 64), *range(64 + 18, 96)}


def compare_blocks(binary, one, loaded):
    """Where the loaded run's later save differs from A's."""
    problems = []
    unset = {"memory": unset_in_memory(binary, one["memory"]), "geometry": UNSET_GEOMETRY}
    for name in sorted(one.keys() | loaded.keys()):
        a, b = one.get(name, b""), loaded.get(name, b"")
        if len(a) != len(b):
            problems.append(f"block {name}: sizes {len(a)} and {len(b)}")
            continue
        apart = [at for at, (x, y) in enumerate(zip(a, b)) if x != y and at not in unset.get(name, ())]
        if apart:
            problems.append(f"block {name}: {len(apart)} bytes differ, first at {apart[0]:#x}")
    return problems


def check_seed(options, seed, scratch):
    folder = Path(scratch) / f"seed{seed}"
    states = folder / "states"
    save, later = options.save_at, options.save_at + options.run_on
    ticks = str(options.ticks or later * 6)

    def run(name, env):
        (folder / name).mkdir(parents=True)
        code, text = play(options.binary, options.disc, folder / name, {
            "KF_FUZZ_TICKS": ticks, "KF_TRACE": str(folder / name / "trace"),
            "KF_STATES_DIR": str(states), **env})
        return "" if code == 0 else f"seed {seed}: run {name} ended {code}\n{text[-1500:]}"

    if problem := run("a", {"KF_FUZZ": str(seed), "KF_FUZZ_OUT": str(folder / "a" / "input.log"),
                            "KF_FUZZ_MACRORATE": str(options.warp_rate), "KF_STATE_SAVE": f"{save}:0,{later}:1"}):
        return problem
    if not (states / "slot1.state").exists():
        return f"seed {seed}: run A never reached update {later} (more --ticks?)"
    recording = folder / "a" / "input.log"
    if problem := run("b", {"KF_FUZZ_REPLAY": str(recording), "KF_STATE_LOAD": "0",
                            "KF_STATE_SAVE": f"{later}:2"}):
        return problem
    if not (states / "slot2.state").exists():
        return f"seed {seed}: run B never reached update {later}"

    rows_a, rows_b = trace_rows(folder / "a" / "trace"), trace_rows(folder / "b" / "trace")
    both = sorted(update for update in rows_a if update > save and update in rows_b)
    label, one = read_state(states / "slot1.state")
    problems = compare_blocks(options.binary, one, read_state(states / "slot2.state")[1])
    if wrong := next((update for update in both if rows_a[update] != rows_b[update]), None):
        problems.append(f"traces part at update {wrong}\n  A {rows_a[wrong]}\n  B {rows_b[wrong]}")
    if len(both) < options.run_on:
        problems.append(f"only {len(both)} updates in both traces")
    warps = [int(m[1]) for m in re.finditer(r"^m (\d+) warp", recording.read_text(), re.M)]
    print(f"seed {seed}: saved in area {read_state(states / 'slot0.state')[0]['map']}, ran on {len(both)} updates "
          f"over {sum(warp > save for warp in warps)} warps, to area {label['map']} at the second save: "
          + ("the same" if not problems else "DIFFERENT"), flush=True)
    return "\n".join(f"seed {seed}: {problem}" for problem in problems)


def rehashed(data):
    """The file with its hash made right: changed by someone who knows the format."""
    value = 0xcbf29ce484222325
    for byte in data[:-8]:
        value = (value ^ byte) * 0x100000001b3 & 0xffffffffffffffff
    return data[:-8] + struct.pack("<Q", value)


def crafted_files(good):
    """Files whose hash is right and whose blocks say what cannot be."""
    def block_at(name):
        return good.index(struct.pack("<I", len(name)) + name.encode()) + 4 + len(name) + 8

    def patched(at, data):
        return rehashed(good[:at] + data + good[at + len(data):])

    links = block_at("memory") + 12  # after the first region's size and its count of pointers
    return {
        "a pointer past its region": (patched(links + 12, struct.pack("<I", 0x7fffffff)), "damaged"),
        "a pointer to no region": (patched(links + 10, struct.pack("<H", 500)), "damaged"),
        "a pointer of no kind": (patched(links + 8, struct.pack("<H", 9)), "damaged"),
        "a pointer kept outside": (patched(links, struct.pack("<I", 0x7ffffff8)), "damaged"),
        "four billion pointers": (patched(links - 4, struct.pack("<I", 0xffffffff)), "damaged"),
        "four billion banks": (patched(block_at("sound"), struct.pack("<I", 0xffffffff)), "damaged"),
        "a clock past any session": (patched(block_at("clock"), struct.pack("<Q", 1 << 62)), "damaged"),
        "no sound at all": (rehashed(good.replace(b"\x05\0\0\0sound", b"\x05\0\0\0sOund")), "damaged"),
        "another build's layout": (rehashed(good.replace(b"layout=", b"layoot=", 1)), "another version"),
        "another disc": (rehashed(good.replace(b"disc=", b"disk=", 1)), "different disc"),
        "another game": (rehashed(good.replace(b"game=kings-field-us", b"game=kings-field-jp", 1)), "another game"),
    }


def damaged_files(good):
    """name -> (bytes, words its message must have)."""
    middle = len(good) // 2
    files = {
        "cut to nothing": (b"", "not a save state"),
        "cut in its label": (good[:40], "damaged"),
        "cut in half": (good[:middle], "damaged"),
        "a byte short": (good[:-1], "damaged"),
        "a longer file": (good + b"\0", "damaged"),
        "another format": (good[:8] + struct.pack("<I", 99) + good[12:], "another version"),
        "a picture": (b"P6\n320 240\n255\n" + good[:5000], "not a save state"),
    }
    files.update(crafted_files(good))
    for at in (13, 30, 400, 5000, middle, len(good) - 4):
        changed = bytearray(good)
        changed[at] ^= 0x41
        files[f"byte {at} changed"] = (bytes(changed), "damaged")
    return files


def check_damaged(options, scratch):
    folder = Path(scratch) / "damaged"
    states = folder / "states"
    problems = []
    with drive.Game(options.binary, options.disc, port=options.port, folder=folder, timeout_s=600,
                    env={"KF_STATES_DIR": str(states)}) as game:
        game.reach_area()
        while game.command("states")["message"] != "Saved to slot 0.":  # the area is still fading in
            game.command("savestate 0")
            game.wait_ms(1500)
        good = (states / "slot0.state").read_bytes()
        reports_before = game.output().count("runtime error")  # the original game's own, already known
        files = damaged_files(good)
        tried = len(files)
        for name, (data, words) in files.items():
            (states / "slot5.state").write_bytes(data)
            game.command("loadstate 5")
            game.wait_ms(200)  # the blocks are read at the next update, and the game goes on
            message = game.command("states")["message"]
            if "was not loaded" not in message or words not in message:
                problems.append(f"{name}: said {message!r}, not {words!r}")
        game.command("loadstate 0")
        game.wait_ms(500)
        message = game.command("states")["message"]
        if message != "Slot 0 loaded.":
            problems.append(f"the good file: said {message!r}")
        code = game.quit()
        output = game.output()
    if code != 0 or output.count("runtime error") > reports_before or "AddressSanitizer" in output:
        problems.append(f"ended {code}\n{output[-3000:]}")
    print(f"damaged files: {tried} refused, the good one loaded" if not problems else
          "damaged files: WRONG", flush=True)
    return "\n".join(problems)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--preset", default="linux")
    parser.add_argument("--seeds", type=int, nargs="+", default=[1, 2, 3])
    parser.add_argument("--save-at", type=int, default=900, help="the update A saves at")
    parser.add_argument("--run-on", type=int, default=2000, help="updates played after it")
    parser.add_argument("--ticks", type=int, help="A's length in 60 Hz ticks (default: from the updates)")
    parser.add_argument("--warp-rate", type=int, default=1000, help="KF_FUZZ_MACRORATE")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--port", type=int, default=27953, help="the agent's, for --damaged")
    parser.add_argument("--damaged", action="store_true", help="the damaged files instead of the seeds")
    parser.add_argument("--keep", help="a folder for the runs, kept")
    options = parser.parse_args()
    options.binary = ROOT / "build" / options.preset / "verdite2"
    scratch = options.keep or tempfile.mkdtemp(prefix="state-check-", dir=ROOT / "build")  # some 100 MB
    try:
        if options.damaged:
            problems = [check_damaged(options, scratch)]
        else:
            with ThreadPoolExecutor(options.jobs) as pool:
                problems = list(pool.map(lambda seed: check_seed(options, seed, scratch), options.seeds))
    finally:
        if not options.keep:
            shutil.rmtree(scratch, ignore_errors=True)
    failed = [problem for problem in problems if problem]
    print("\n".join(failed) if failed else "save states: ok")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
