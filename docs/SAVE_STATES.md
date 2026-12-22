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
| Cost | a save holds the game about 30 ms, a load about 65 to 100 ms plus one frame of catching up |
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
the history rule, and that older states still load ("When what a state holds changes").
Shown to fail with one mark removed, with a field added to the machine and nothing said, and
with a new layout that has no step.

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
Then states an older build would have written, which must play on the same; a file cut
short, altered, from another disc or a newer version, which must be refused with the game
going on untouched; and a death, which must go back to the state.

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

**An update keeps older states.** A state is refused when it was made with a different
disc image (it holds absolute disc addresses), by a *newer* build, or while code was
resident that this build does not have; and when an update could give it no true value for
something the game depends on, which is a decision someone has to have made (below).

### When what a state holds changes

The machine's block holds every field under its name, with its shape as text beside it
(`StateShape`: `UInt32`, `Int16[]`, `{Item1:Int16;Item2:Int16}`, an enum as the integer it
is kept in), so a build reads what another wrote without knowing its types. The block says
which **layout** it is in, and `StateUpgrades` brings an older one up a step at a time
before this build's fields are looked up in it by name:

| the change | what to write in the step |
|---|---|
| a field removed | nothing: nobody asks for it |
| renamed | `m.Rename("Interrupts._old", "_new")` |
| retyped, or the same type meaning something else, or an enum renumbered | `m.Convert("CpuContext.HI", v => ...)` |
| added | `m.Add("LibPad._new", () => value)`: what the older build behaved as if it had |
| added, and no value would be true | raise `Oldest`: states before it are refused, and say so |

A path goes through arrays and lists (`Spu._v.Phase` is every voice's). **A field no step
accounts for refuses the state.** It is never left as the running game has it, which would
mix two moments, and the boot value is not assumed: someone writes the value down.

So, for a change to a class in `MachineState.Parts`: raise `StateUpgrades.Version` to N,
write `KF2_STATE_AUDIT=layout`'s output (its `[KF2]` lines left out) to
`State/layouts/N.txt`, and add the step. The audit fails until all of it is done: the
newest layout file must be exactly what the build writes, and an empty state of every
earlier one must come through the steps. The files hold names and types only, so they are
safe to commit. Never edit one that a release has written states in.

**The port's own memory above 2 MB** (`PrimBuffer`) may move freely. The header says how it
was laid out; when that differs, `PrimBuffer.Fit` drops all of it and lays the game's two
buffer descriptors out as here. That is only right while **nothing up there matters to a
state**: packets, tables and copies the port makes again. Anything else rides in a block.
Those descriptors are the only pointers into it that are read before they are written: the
copies at `0x8006EB24` are made when a menu opens, and the frame head clears the ordering
table before anything is drawn.

**A companion's block** has a version of its own (`IStateCompanion.Version`), and `Upgrade`
turns an older one's bytes into this one's; without it the state loads as one that has no
such block. Changing the bytes and not the version is the one mistake nothing catches.

`config/state_port.txt` lists the port's side (memory, code, blocks), and the audit fails
when it is no longer so.

`state_check.py older` proves the mechanism on real loads: a state rewritten as layout 0, a
layout no build had, with a field renamed, retyped, added and gone, and states saved after
play under other `KF2_PRIMBUF`s, each played on against the same state from this build's
own file. `refusals` has the ones that must not load.

The history keeps the newest 3, the newest of each of the last 6 ten-minute stretches,
and the last on each of the last 4 areas left (`StateHistory`).

## Measured, 2026-12-21

* `state_check.py -n 40`: all 18 cases pass, `older` among them.
* Reading and checking a state holds the game another 40 to 75 ms before a load.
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
