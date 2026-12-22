# Save states

**F2 saves, F4 loads**, ten slots, with the last few saves kept by themselves. The
page is Settings ▸ Gameplay ▸ *Save states*. A state is the whole emulated machine at
one moment, as an emulator's is; the game's own memory card saves are separate and
are never touched. Like Holyland's and Verdite1's, and with their history rule.

| | |
|---|---|
| Files | `states/slot0.state` to `slot9.state` and `states/history/` in the data folder |
| Saving | not while a menu, sign, conversation or movie is up: refused after a second, with a message |
| Loading | in a menu or conversation it waits and happens when that closes; from the title or the ending it starts the game itself |
| Dying | *Auto reload* goes back to the newer of the last card save and the last state made or loaded this session |
| Cost | a save holds the game about 30 ms, a load about 25 ms plus one frame of catching up |
| Off | `KF2_STATES=0` |

## The four rules

The reported failures of an earlier attempt (the minecart leaving the player behind,
the player falling through the floor) are what a *partial* or a *mixed* load looks like:
part of the world from the state, part from the game's own loading or from something
the port still remembered. No record of that attempt was found, so this cause is
inferred, but the ride shows how little it takes: on the cart, stage 3 copies the
player's position every tick from an object's record ("Riding the minecart" in
[GAME_INTERNALS.md](GAME_INTERNALS.md)), so a player and an object table from two
different moments part at once.

1. **The whole machine or nothing.** No list of important addresses, and no reload of
   the area on a load. `MachineState` (RecompOne `0134`) holds every field of every
   class that emulates something, and a field is left out only by being named.
2. **One safe point.** Recompiled code runs as C# calls, and a C# stack cannot be saved,
   so a state is made and put back only where nothing of the game is on it: the top of
   GAME.EXE's main loop, before stage 1 (`SafePoint`: `func_8002C944` with
   `RA == 0x80013920`; the routine is also called during setup), on a frame where the
   world ticks, so no smoothed position is in memory, and with `MachineState.Busy()`
   null: no disc read, module load, movie, interrupt or second thread half done.
3. **Nothing from before a load survives it.** The port's patches remember things about
   the game from frame to frame, and some write them back. All of it is dropped before
   any hook runs (below).
4. **Forgetting that fails a check.** See "The audit".

## What a patch has to do

A static field that describes the running game must be one of these:

| what it is | what to do |
|---|---|
| remembered from the game: a position to smooth from, a cached mesh | mark it `[Remembered]`; a load puts it back to its value at boot |
| the same, but needing more than that | listen for `StateRestoredEvent` |
| the player's own data the port keeps outside guest RAM | an `IStateCompanion`, a block of its own in the file: the shortcuts' hands, the map mod's fog, the waves' clock |
| written by the port into guest RAM and left there | `GuestEdits.Register`: withdrawn while a state is made, written again after a load, so a setting changed later finds no stale write in a state |

A time taken from the game's clock must read `GuestClock.NowMs`, which a load moves.
A `[Remembered]` field that is a setting would be reset by every load: do not mark one.

## The audit

`KF2_STATE_AUDIT=1` starts, checks and exits, 0 when it passes. It walks every static
field of the port, Verdite Core and the runtime that can change. One that is not
`[Remembered]`, not in a class a state holds, and not in `config/state_census.txt` fails
it. The list is a judgement, and its notes say why for each class that touches the game;
`KF2_STATE_AUDIT=list` prints what is not on it, to be read before it is added. It also
checks the file format (every byte changed and every length cut short is refused) and
the history rule. Shown to fail with one mark removed.

It cannot see instance fields, nor a judgement that was wrong. The next check does.

## The exactness check

`python3 scripts/state_check.py` (about 90 s) plays the same input from one state four
times, headless, with `KF2_TESTCLOCK=1` making a run repeatable, and compares a hash of
every part of the machine, 4 KB of RAM at a time, at every tick:

* **plain** and **again**: the same run twice. Nothing else means anything until these match.
* **there**: save, walk off, warp to another area, load, play on.
* **fresh**: a new process loads that file from the title.

The cases include the ones that used to break: riding the minecart (the player's offset
from the cart is also asserted to be zero at every tick), climbing into it, a fall, a
door opening, dying, crossing between areas, a spell in the air, a menu just closed.
Then a file cut short, altered, from another disc, version or layout, which must be
refused with the game going on untouched; and a death, which must go back to the state.

`--picture` does the same with the real renderer on a hidden `gamescope` display and
compares the finished picture.

**With the smoothers on, the first few ticks after a load may differ in the picture's own
memory** (packets, the ordering table): there is no earlier tick to carry from, so that
tick is drawn where it is. Everything else must match, and the `smooth` case checks it.

## The file

`Verdite.Core.StateFile`: a magic, a short text header (area, level, HP, time, and the
disc and memory layout it needs), named blocks packed with Deflate, and a SHA-256 of all
of it. A load reads, checks and parses everything before it changes anything. Writing is
on a worker thread, to a `.part` file that is then renamed.

A state is refused when it was made with a different disc image (it holds absolute disc
addresses), different memory settings (`KF2_PRIMBUF`), or **a version of the port whose
emulated hardware has other fields**. The last means an update can retire old states: the
field names are in the file, so a reader for an older layout can be added in
`MachineState.Read` when one is worth keeping. The card saves are the lasting ones.

The history keeps the newest 3, the newest of each of the last 6 ten-minute stretches,
and the last on each of the last 4 areas left (`StateHistory`).

## Measured, 2026-12-21

* `state_check.py -n 40`: all 17 cases pass.
* `--picture`, on the moving minecart: the same picture to the pixel after a load in the
  same process. In a new process 1 or 2 pixels of 1.6 million are off by one step of
  colour, with the GPU world on and off alike.
* 144.0 fps at 15.0 ticks/s before and after loads, every present reaching the screen, in
  the development build and in the packaged launcher's own.
* 48 fuzz runs of 8000 frames with 48 saves and 22 loads among the moves: no finding.

Not judged: how a load looks and sounds to a person (music taking up again, any flash),
and a real ride with a save in the middle. The drawbridge and lifts were not tried by
name; they are stepped by the same routine, in the same table, as the door and the cart.
Not tried either: the Japanese disc with a save, and a remaster pack with level edits.
