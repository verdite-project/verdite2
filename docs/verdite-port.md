# Verdite2 on the decomp

Branch `decomp` of `Voicedrew11/verdite2`: King's Field (US, `SLUS-00158`) built from the King's
Field II decompilation's US branch, starting the port of Verdite2's features onto it. Started
2026-12-01.

`main` is the RecompOne recompilation (`KingsField2Recomp.csproj`, `patches/`, `NOTES.md`) and shares
no files with this branch. Nothing from `main` is merged. Features are carried over later, rewritten
in C/C++ against the decomp.

## Direction: every Verdite port becomes a decomp

Every Verdite port is built on a decompilation, not on RecompOne: a source port has the least
overhead. There is nothing to emulate, and each new platform costs only a renderer backend, an audio
output and a platform layer. Verdite1 made this move first (its `decomp` branch, on sushi-shi's
decomp of the Japanese disc). This branch does the same for Verdite2, on the US branch of the decomp
(`us-port-native`, the owner's fork of `kings-field-2-decomp`).

Until this branch carries Verdite2's features, `main` stays the shipping build.

## Layout

```
decomp/        submodule: Voicedrew11/kings-field-2-decomp, branch us-port-native, pinned at 7decba6; read-only
patches/       Verdite2's edits to the generated game code, one diff per copied directory
               (patches/src/game.patch, ...); patches/BASE names the export they are relative to
port/          platform layer, renderer, audio, the PlayStation library runtime, the library headers:
               ours, edited in place
cmake/         program_unit.cpp.in, the wrapper that compiles one original unit
scripts/       run-linux.sh, fuzz.py; check.sh (before a push), lint.py (clang-tidy), smoke.py
tools/         patches.py: apply and save the patches
```

- **The generated game code is not in this repo.** The four original programs (`src/{psx,open,game,end,lib}`
  and `include/kf/{game,open,end,lib}` in the decomp) come from `decomp/`. Configure exports them from the
  commit in `patches/BASE` (`9fd216d`, the decomp's generated export, before the port's edits), applies
  `patches/`, and compiles the copy in `build/<preset>/decomp_src/`. The decomp's own checkout at the pin
  already carries the port's edits, so the copy is not taken from the checkout. The copy and the pin agree
  exactly for those directories (`diff -r` shows nothing), which is the check that the patches reproduce
  the pin.
- **Which files came from where.** `port/` takes the decomp's port-owned directories at the pin:
  `src/{platform,renderer,audio,runtime}`, `include/kf/{platform,renderer,audio,psx}`, `include/psx-sdk`.
  `cmake/program_unit.cpp.in` is the decomp's wrapper. The decomp's `build.json` (the four programs'
  units and per-unit defines) is read from `decomp/` at configure time.
- **Game-code edits**: `python3 tools/patches.py apply`, edit `work/`, `python3 tools/patches.py save`,
  commit `patches/`. `apply` then `save` with no edits changes nothing (checked 2026-12-01).
- **The patches** (`patches/src/game.patch`, `patches/src/fdat14.patch`,
  `patches/include/kf/{game,lib}.patch`): the decomp's `Port:` edits to generated files, per its
  `docs/port-notes.md`, re-derived on 2026-12-02 as the difference between `patches/BASE` and the pin.
  The `fdat14` patch is a prototype fix made in the decomp after the export.
- **Region code modules.** `src/fdatNN` and `include/kf/area` are copied like the programs. Each module
  is compiled inside GAME (`cmake/area_unit.cpp.in`, namespace `kf_game::fdatNN`), and the runtime's
  `kf_psx_load_area_module` (`port/src/runtime/area_modules.cpp`) resets the module and hands GAME its
  dispatch table when a region loads.
- **Configure refuses a dirty `decomp/`** (checked 2026-12-01 by editing `decomp/README.md`).
- **Not carried from the decomp**: its wasm build and launcher package, and the decomp's `port-notes.md`
  is read in place rather than copied. `tools/patches.py upgrade` is also not carried: moving the pin
  means changing `patches/BASE` and redoing the patches by hand.
- **`libverdite/`** holds what is not about King's Field II, piece by piece from Verdite1's as a feature needs it:
  the agent channel, the option table and its menu, the interface layer, save state files.
- **`third_party/`**: RmlUi 6.3, FreeType 2.14.3, cJSON and the keys' letters (Barlow), each with its licence and
  where it came from. SDL3, the Vulkan headers, volk, VMA, vk-bootstrap and glslang come from the nix shell.

## Remotes

| where | remote | repo | role |
|---|---|---|---|
| this repo | `origin` | Voicedrew11/verdite2 | `main` (RecompOne, shipping) and `decomp` (this branch, orphan; pushed 2026-12-22) |
| `decomp/` | `origin` | Voicedrew11/kings-field-2-decomp | the decomp's fork; branch `us-port-native` |

`us-port-native` was pushed on 2026-12-22 (`7decba6`), so a fresh clone can fetch the pin.

## Build and run (Linux)

```bash
git submodule update --init decomp
nix develop -c cmake --preset linux
nix develop -c cmake --build --preset linux
scripts/run-linux.sh --disc "/path/to/King's Field (USA).cue"
```

The binary is `build/linux/verdite2`, 64-bit. `scripts/run-linux.sh` adds the host's
library folder, `/usr/lib64` (`/usr/lib` for `KF_PRESET=linux32`), to the loader path: the Vulkan loader and
drivers are the host's. Options: `--disc IMAGE.cue|bin|iso`, `--saves DIR`
(the memory card files), `KF_DISC` in place of `--disc`.

The sanitizer build: `nix develop -c cmake --preset sanitize`, then the same run with
`build/sanitize/verdite2` (or `KF_PRESET=sanitize` with the script).

Headless diagnostics, from the decomp's `port-notes.md` (and `KF_START_PROGRAM=END.EXE`, added here): `KF_CAPTURE=DIR` writes every
`KF_CAPTURE_INTERVAL`-th presented frame (default 60) as a PPM; `KF_PAD_SCRIPT="TICK:MASK,..."` holds
pad masks by 60 Hz host tick (Cross is `40`, Start is `800`); `SDL_VIDEO_DRIVER=offscreen` runs with no
window. `KF_WATCHDOG=SECONDS` prints the stack when a stall is hit.

### Windows

```bash
scripts/build-windows.sh        # the windows preset, in a container: build/windows/Verdite2.exe
```

Cross-compiled with llvm-mingw in the builder image (`packaging/windows/Containerfile`); outside it, set
`KF_WINDOWS_LIBRARIES` and have llvm-mingw on the path. The exe needs only `SDL3.dll` beside it.

What Windows needed:

- **Finding a program's globals** (`port/src/runtime/linked_section.h`). The runtime resets a program's
  globals between two addresses the linker gives on Linux. A Windows link gives none, so the start is read
  from the exe's own section table and the end is a marker that sorts last in the section.
- **UTF-8 everywhere** by the exe's manifest, so a folder with any name works (Windows 10 1903 or later).
- **Unwind tables** (`-funwind-tables`). `-fno-exceptions` drops them, and without them a fault under the
  game's code cannot be reported: Windows faulted again while looking for a handler until the stack ran out.
- `EnterCriticalSection` is also a Windows function, which the C++ runtime calls, so the PlayStation's one
  has another name in the link.

Checked 2026-12-22 under Wine 11.21 on a virtual display, the Vulkan renderer on llvmpipe (Wine could not show
the real GPU's picture there: that needs DRI3, which the display lacks): the unit tests that build without
doctest; with the real disc, the movies, title and first area, the window's own picture looked at, warps
through five areas, the save menu (the card file was written), an option saved, `crash` (a whole report) and
`quit` (exit 0). A folder named `Vérdite 魔` worked, before the Vulkan renderer. Not checked: Windows itself, a
real GPU there, sound, real pads, the file dialog, the Vulkan and renderer tests (they need doctest).

### 64-bit and 32-bit

The decomp's sources assume 32-bit pointers and longs. The default build is 64-bit; the 32-bit one stays
as the reference (`nix develop .#ilp32 -c cmake --preset linux32`, then `--build --preset linux32`;
`sanitize32` likewise). How the game code runs on both:

- The console's `long` is `int` everywhere (`kf/lib/types.h`, `kf/psx/sdk.h`).
- A record read from the disc or written to a save keeps its retail layout: its pointers are
  `ImagePointer` (`kf/lib/image_pointer.h`), 32 bits measured from the program's own data. These are the
  creatures' target lists and the memory block headers, which are inside the save.
- Other records grow with their pointers; their layout checks carry `KF_HOST_LAYOUT ||` and hold on
  32-bit only. The three disc payloads copied over a whole state (objects, effects, voices) end exactly
  where its pointer-free part ends (0x1e00, 0x680, 0xa00 bytes).
- Variable arguments are read as pointer-wide slots (`VariadicWords`).

Checked 2026-12-22: seven recordings replayed in both builds with equal traces (92,839 updates), 1,167
captured pictures of four of them identical, and `scripts/save_check.py build/linux32/verdite2
build/linux/verdite2`: identical save files, each loaded by both. The pictures matter: a missed 8-byte
write dropped the HUD's numbers and some models while the trace stayed equal. To repeat it, record with
`fuzz.py --preset linux32`, replay the run directory with each `--preset`, with `KF_CAPTURE` set.

Bytes the game leaves unset (a ripple's direction, a save header's unused bytes) are now zero, so the
two builds' files and traces compare.

## What reached

Checked 2026-12-01 on this branch, headless, the user's US disc, with a Cross press every 90 ticks
from tick 300 (the decomp's pad script):

| milestone | evidence |
|---|---|
| OPEN starts | log: `kf2: running OPEN.EXE` |
| Title | capture `frame00009.ppm` (640x240): KING'S FIELD logo and START, 129,556 of 153,600 pixels non-black |
| GAME starts | log: `kf2: running GAME.EXE`; `kf2: FDAT region callback module is not implemented yet` |
| First map renders | captures 19 to 179 (320x240): HP/MP panel, compass and terrain, 59,620 to 59,660 non-black pixels each |

A GAME frame, as a PNG: `/tmp/claude-1000/verdite2-scratch/game-us-frame100.png` (the PPM is
`boot-us/frame00100.ppm` in the same scratch folder).

Sanitizer build (`--preset sanitize`), same script: the title and the first map render with the same
pixel counts. UBSan reports the two known retail edge cases, `collision_query.cpp:44`
(`map_cell_add_layer_occupancy`, row -1) and `map_object_action_update.cpp:925` (`map_object_update_actions`,
index 635). No AddressSanitizer errors. LeakSanitizer reports one 128-byte allocation whose frames are
in an uninstrumented library (the port has no `realloc` call), not investigated further.

2026-12-02, after the region modules were linked: the same script reaches GAME with the first
region's module (FDAT02) active and no "FDAT region" warning; 58 captures, no crash in 120 s. The
sanitizer build (decomp's `us-port-native`) reports only the two known UBSan cases above.

Movies, 2026-12-02: `port/src/runtime/mdec.{h,cpp}` decodes STR frames in software (bitstream
versions 2 and 3, the MDEC's dequantization, inverse DCT and colour conversion), and `StGetNext`
assembles each frame from its own chunks, skipping the audio sectors interleaved with them. The
opening's ASCII Entertainment and FromSoftware movies play in full (captures checked by eye).
`tests/mdec_test.cpp` (target `mdec_test`, run by `ctest`) covers the decoding.

Movie sound, 2026-12-02: the disc has one data track and no CD-DA; the only CD audio is the XA ADPCM
interleaved with the movies. `kf/audio/xa.h` decodes it (4-bit, mono or stereo, 37800 or 18900 Hz;
`tests/xa_test.cpp`), `StGetNext` sends the audio sectors to the mixer's CD input in real-time mode,
and `SsSetSerialAttr`/`SsSetSerialVol` set that input's mix and volume. The CD input is mixed with
the voices (`kf/audio/cd_input.h`; it was its own SDL device until 2026-12-22), under the master
volume, so the movies' fades apply. Stream reads are paced at the drive's speed (150 sectors
a second at double speed), so video and sound follow the disc; without this the movies ran at the
loop's 60 Hz. Measured: about 15 video frames a second, and 4 seconds of decoded sound per 4 seconds.
Not checked by ear. VRAM writes that do not wrap are one texture upload (they were one per row, which
held the movies to 12 frames a second on Mesa's software GL).

END.EXE, 2026-12-02: `KF_START_PROGRAM=END.EXE` makes the runtime load END in place of PSX.EXE's
first program (OPEN), so the ending runs without playing through. Headless, 400 s: the ending movie
with its story text, the spell gallery, the in-engine scenes and the credits render (captures checked
by eye); the run ended at the 400 s watchdog still in the credits, so the hand back to OPEN is not yet
seen.

Agent channel and regions, 2026-12-02: libverdite's agent channel is carried (`libverdite/`, from
verdite1-decomp, unchanged) with a KF2 adapter (`port/src/platform/agent.cpp`): `KF_SHELL=1` opens
the command channel on 127.0.0.1:27900, `KF_AGENT=1` prints a state line a second. Commands:
`state`, `press`, `release`, `warp <region 0..7>`, `quit`. The adapter reads GAME through
`port/game/bridge.cpp`, compiled as a GAME unit (`kf/platform/game_bridge.h`), and the warp runs from
a hook at the top of GAME's main loop (`kf/platform/game_hooks.h`, one line in `patches/`). The warp
frees effects as the reload after death does, reloads through `player_reload_map_resources` (the
menu's load path) and stands the player on open floor (a cell whose floor probe gives exactly its
elevation, as do its four neighbours) nearest the region's objects.

A warp tour (regions 1 to 7, then 0) runs all eight region modules: each region renders, its enemies
act, and a level-1 player dies in regions 3 and 5 (the game then restarts, as it does). Under the
sanitizer build the tour finishes with no AddressSanitizer errors after these port fixes in
`patches/`:

- **Variable arguments.** `actor_dispatch_group_effect`, `effect_construct_record`,
  `effect_spawn_motion` and `player_dispatch_magic_effect` read their variable arguments as words
  from the last named parameter's address, as they lie in the MIPS argument area. That is undefined
  in C and read a sanitizer redzone. They now read through `va_arg`
  (`kf/platform/variadic_words.h`, which keeps the word-array view and fetches each word on first
  use); words `actor_dispatch_group_effect` reads past those passed read as 0.
- **Damage reactions** passed a 6-byte `EulerAngles` where an 8-byte `SVECTOR` is copied; they now
  pass an `SVECTOR` with a zero pad.
- **Region data copying cells at 255** (a door with no cells) wrote far past the 80x80 grid in retail;
  copies that leave the grid are skipped.
- **A model drawn before its read lands** (an effect in region 7 after region 6) read through a NULL
  registry entry; the model is not drawn until it is loaded.
- **FDAT17** read `event_item_counters_table[159]`, past the table: the address is `_svm_vab_pg + 0x27`
  (VAB 9's program table, as FDAT11 tests). Fixed in the decomp (`7decba6`, and `82abf0f` on
  `us/fdat-modules`), carried here as `patches/src/fdat17.patch` until the next export.

Known UBSan reports, all retail behaviour with no memory error: `collision_query.cpp:44` (row -1),
`map_object_action_update.cpp:925` and `:954` (index 635), `effect_pool_sweep.cpp:35` (the magic
record pointer formed for effect kinds 64 and up, not read for them).

Memory card, 2026-12-02: saving and loading round-trip. The agent's `savemenu` opens the save menu
as using a save point does (`event_world_state_save_slot`, then `menu_card_save_browser`); NEW, then
Cross through its prompts, writes `BASLUS-001581` (16384 bytes: `SC`, a three-frame icon, two blocks,
title "KING'S FIELD 2-1 EXP 0 LV 1", the name RecompOne's build writes). Booting with that card, the
start screen offers NEW and LOAD; LOAD, DATA1, YES resumes in the region the save was made in
(region 2, captures checked by eye). Two port fixes in `patches/`:

- **The card buffer** is 0x3f00 bytes in retail, the end of GAME's BSS, and the card code clears and
  transfers 0x4000: retail spilled into unused RAM, the port into the buffer's own pointer (the save
  crashed). The port's buffer is the full 0x4000.
- **Saved arena owners** are made relative by subtracting the arena's address; that is now integer
  arithmetic (UBSan: pointer overflow).

Not reached: the hand back from END to OPEN, and walking to a save point in play (the menu it opens is
the one tested).

## Fuzzing

`scripts/fuzz.py` plays the game many times at once, headless, seeded and under turbo, and sorts what
went wrong by where it went wrong: Verdite1's fuzzer (its `docs/verdite-port.md`, "Fuzzing"), carried
2026-12-02.

```bash
python3 scripts/fuzz.py --disc GAME.cue --runs 16                      # 20 game minutes each
python3 scripts/fuzz.py --disc GAME.cue --preset sanitize --runs 12 \
    --known collision_query.cpp:44 --known effect_pool_sweep.cpp:35 --known map_object_action_update.cpp:9
python3 scripts/fuzz.py --disc GAME.cue --replay fuzz/runs/000007      # the recording, pressed back
python3 scripts/fuzz.py --disc GAME.cue --check-determinism --runs 4
```

- **The pieces.** libverdite's `verdite/fuzz.h` (the policy, macros, invariants, recording) and
  `verdite/state_trace.h` (a hash of named state per update), copied unchanged from Verdite1 with their
  tests. KF2's half is `port/src/platform/fuzz.cpp`: GAME's default pad masks as presses, a `warp`
  macro (the agent's), and the invariants `vitals`, `region` and `position` (inside the 80-tile map).
  Until an area is up the policy uses the menu presses, which get it through the title and NEW/LOAD.
  The switches are in `port/include/kf/platform/fuzz.h`.
- **Turbo** (`host_set_turbo`): the host clock moves only when the game waits and nothing sleeps. The
  drive's pacing and the pad loop's idle wait use the host clock for this (they used the wall clock).
- **Exact replay.** Checked 2026-12-02: seed 7 run twice, and its recording replayed, gave equal traces
  for all 2,684 updates. The trace is pointer-free (the player's state and the C library's rand) so far.
- **Speed**: 20 game minutes in about 125 s, eight at a time; a run plays, dies, starts again.

What it found, 2026-12-02: nothing new. 16 runs of 20 game minutes (all eight regions reached) and 12
runs of 10 under ASan and UBSan; the only sanitizer reports were the three known ones above.

## Analog sticks

Twin stick, carried 2026-12-02 after Verdite1's `analog.h`: the left stick walks and strafes, the right
turns and looks; tank mode puts walk and turn on the left. GAME's `player_update_camera_rotation` and
`player_update_horizontal_motion` each ask `kf_hook_player_axis` first, one line per axis in
`patches/`, and run their own D-pad branches when it says the stick is centred, so a released walk
decays as a released button's does. Full deflection is the D-pad's rate; a small one
carries its fraction from update to update (libverdite's `verdite/stick.h`, copied unchanged). While
the player update is asking (it stops in menus and loading), the left stick is not also the D-pad.

The agent's `stick <lx> <ly> <rx> <ry> [holdMs]` holds the sticks. Checked 2026-12-02: full forward
moved exactly as far as the D-pad's Up in 1.5 s (9,452), half about 40%, back the opposite way; the
right stick turned 630 angle units in 0.6 s, as D-pad right does, and looked up and down.
`tests/analog_test.cpp` covers the signs, easing, carry, tank mode and the off switch.

**As `main`'s sticks**, 2026-12-22. Until then every axis was eased by the D-pad's step, which `main`
turned off by default because the view lagged the thumb. Now the walk and the look are the stick's at
once and a released look stops dead; `look_ease` gives the ease back, `look_stops` stops an eased look
when it is let go. The stick is full at 77% of its travel (`main`'s gain of 1.3). The walk never passes
the game's own speed. On one stick (3D) the left stick's axes have a deadzone of 0.3 each, the turn is
squared and eased as the D-pad's, and the right stick is not read. `look` and `move` switch either stick
off, and `invert_strafe` and `invert_forward` join the other two. In play, plain and sanitized: a held
turn of 0.6 s moved 315 units and nothing after the release, eased 315 with some of it after the
release, eased and stopping 255; 3D's right stick did nothing, and a stick a little off forward walked
straight. Not checked: a real pad.

**Look acceleration** (`controls.analog.look_acceleration`, off), 2026-12-22: `main`'s "2D with
acceleration". The right stick held past 0.8 speeds the look up to 2.2 times over half a second and falls
back three times as fast (libverdite's `LookAcceleration`). Checked 2026-12-22: a held stick turned 1,213
units in half a second against 551 with it off.

## Mouse look

Carried 2026-12-02 (`kf/platform/mouse_look.h`). While the player update is steering, the window
captures the mouse (relative mode); menus, loading and a lost focus release it. The motion between two
updates becomes that update's turn and pitch through `kf_hook_player_axis`, ahead of the sticks, with
no easing; the update after the mouse stops answers 0 once, so the game's D-pad decay carries nothing.
With mouse look on, A and D strafe (L1, R1) and the arrows still turn; the mouse's left button is
Square (attack), right Triangle (cast), middle Cross (use), as `main` has them. Settings `controls.mouse.look` (on),
`turn_per_pixel` and `pitch_per_pixel` (1.5 angle units, 4096 a turn), `invert_pitch`.

**Up was down until 2026-12-22**, for the mouse, the right stick and the bow's gyro: a positive pitch looks down in GAME, and the port
took it for up, so the inverted settings were the plain ones. Now up looks up with them off, as on `main`. The decomp's names
`pad_look_up_mask` and `pad_look_down_mask` are the wrong way round; L2 looks up. Checked by the picture: the mouse up shows the sky.

**The capture key** (`controls.mouse.capture_key`, none), 2026-12-22, lets the pointer go while the player walks and takes
it back; `main`'s choices are Escape, Tab, `` ` ``, F9, F10 and F12. A click on the picture takes the pointer back too, without
attacking, and so does closing the game's menu. In menus the key keeps its meaning there. Checked with F9 and Escape on a
private KWin, by the agent's `state`, which now has `mouseCaptured`. Not checked: a real mouse, Windows.

The agent's `mouse <dx> <dy>` feeds the same motion. Checked 2026-12-02: 100 pixels right turned 150
and stopped there, back again returned to the same yaw, 50 up and down pitched 75 and back.
`tests/mouse_look_test.cpp` covers the signs, the stop, the carry and the off switch. Not checked:
the capture itself with a real mouse (the runs are headless).

## Reload on death

Verdite2's AutoReload, carried 2026-12-02 (`kf/platform/death_reload.h`). King's Field II has no
retry: a death without the full-restore item starts a new game in region 0. One line in
`patches/` holds the death sequence at frame 31, after the animation and the game's own fall-survival
check and before the fade, and asks `kf_hook_player_death_hold`; 2 s of host-clock time later the
port reloads, between updates, the slot last saved to or loaded this session
(`memory_card_loaded_slot`), through the in-game menu's load: `memory_card_read_slot`,
`player_restore_equipment_effects`, a reload of the save's region, `player_clear_motion`. With no
save this session, with the full-restore item (the game revives the player itself), or when the read
fails, the death goes on as the game has it. Setting `gameplay.reload_on_death` (on).
`gameplay.reload_slot` (0) pins one of the slots 1 to 3; pinned, it goes before a save state and needs no
save this session, as on `main`.

The agent's `kill` kills the player as a last hit does (`player_death_begin`). Checked 2026-12-02,
also under ASan and UBSan: saved in region 2, died in region 4, back at the saved position and HP in
region 2 after 2 s (the note `{"deathReload":"reloaded slot 1 after a death"}`); without a save the
game's own new game in region 0.

With save states on, a death goes back to the state made or loaded this session when that is newer than
the memory card's last use (`kf_hook_card_used`).

## Save states

F2 saves the whole running game to the chosen slot (`gameplay.state_slot`, 0 to 9), F4 loads it, as on
`main` (its `docs/SAVE_STATES.md`). Files are `states/slot0.state` to `slot9.state` and `states/history/`
in the user folder; `verdite/quick_history.h` thins the history. A save is refused after a second in a
menu, sign or conversation; a load waits for it to close; on the title or in the ending a load starts
GAME itself. `KF_STATES=0` turns them off. The switches and the calls are in
`kf/platform/save_states.h`; the agent has `savestate`, `loadstate` and `states`.

- **The whole machine, at one place.** `kf/platform/machine_state.h`: GAME's sections, its eight region
  modules', the heap, and every part of the runtime that keeps something for the game
  (`port/src/runtime/machine_part.h` lists them). Made and put back only at the top of GAME's main loop,
  first of all in `kf_hook_game_between_updates`, where nothing of the game is on the stack.
- **Pointers** (`port/src/runtime/state_memory.h`): every aligned word whose value lies in the program or
  the heap is saved as what it points at: a region and offset, something the linker already pointed a
  variable at, or a routine by name (`port/game/state_routines.cpp`). A pointer into the program that is
  none of these refuses the save and names the place: add the routine to the list. 64-bit builds only.
- **Which builds a state loads in**: those with the same layout of GAME's variables. The build hashes
  their names, places and sizes (`cmake/state_layout.cmake`); a patch that adds a variable to GAME makes
  older states refused. Raise `blocks_version` in `machine_state.cpp` when a block's content changes.
- **The console clock** (`kf/platform/console_clock.h`) is what the vertical blanks, the drive and the
  mixer run on. A load moves it. What belongs to the window or the player stays on the host clock.
- **Pictures.** The two display buffers' lists, what frame smoothing carries over and the pictures kept for
  menus are not in a state. A load holds what is on the screen (`renderer_keep_picture`) for the one update
  until the loaded game has drawn its first world picture, which is whole and blends with nothing before it.
  No state is made in a menu, so none needs a picture kept for one.
- **Sound.** Voices, scores and what is heard from a place go on to the sample. Echoes start from silence and
  a movie's sound stops.
- **New state of the port's own**: something kept for the game in the runtime goes into its
  `MachinePart`; something remembered from one update to the next is dropped in
  `forget_the_update_before`; the player's own data is a `StateCompanion`, a block of its own.
- **Bad files**: a hash covers the file, and every count, index, address and number the runtime uses is
  checked before anything changes. GAME's own memory is not checked for sense: a file made on purpose,
  with its hash right, can still hold values the game cannot play with.

`scripts/state_check.py` saves a fuzzer's run, loads it in a fresh process with the same inputs, and
compares the traces and a later save byte for byte, but for a list of bytes the original copies unset
from its stack (`UNSET_PADS`); `--damaged` offers cut, changed and crafted files.
Windows finds the regions through its own section table (`linked_section.h`) and its object files give no sizes, so
the layout there is the variables' names and places. Checked under Wine: a load in the same game, and from the
title in a new process, put the player on the same spot, and what followed was the same.
Two places where the original passes an unset direction to an effect now pass zero: they made two runs
of a seed differ.

## Renderer

Verdite1's Vulkan renderer (`kf/renderer/frontend.h`), since 2026-12-22, in place of the first OpenGL ES one.
Vulkan 1.1; without it the game says why and does not start. `KF_RENDERER=null` draws nothing.

- **No frame buffer.** The console's two display buffers are lists of what was drawn in them since they were
  last cleared (`port/src/runtime/display_picture.h`), and showing one hands its list to the renderer. The
  runtime (`gpu.cpp`) turns packets, fills, uploads and copies into changes to those lists.
- **Copies of the screen.** The menus read the screen back, then put it behind every frame of theirs. The
  renderer keeps such a picture on the GPU (`renderer_keep_picture`), and the words the game puts back only name
  it, so what is behind a menu keeps its resolution and its wide sides. Pixels the runtime does not
  know are drawn as a texture.
- **The world behind a menu** is that picture until an option changes while the menu is open. GAME then draws its world
  once more (`port/game/world_redraw.cpp`) and the kept picture is replaced (`redraw_behind_menu`). GAME's memory, the
  geometry library's state and the water's time are put back after it; it plays no sound and asks for no loads.
  `main` draws the world again every menu frame, since its menus put back a copy 320 columns wide.
- **Textures.** Video memory is 16-bit words (`TextureStore`); each update takes a snapshot, a thread batches
  the update, and only the pages whose words changed are decoded again.
- **Frontend and backend.** `frontend.h` is what the runtime calls; `backend.h` is what draws. Interpolation,
  fog, light per pixel, occlusion and the screen filters are in the backend but not reached yet: they need each
  face's place in the world, which the packets do not have.
- **Tools.** `KF_VK_VALIDATION=1` turns the validation layers on (from the nix shell; the smoke run does, and
  fails on an error), `KF_VK_DEVICE=llvmpipe` picks a device by name.

Left behind from Verdite1: the tiers, point lights, world occluders and restoring a picture from a file.

Checked 2026-12-22 against the OpenGL ES renderer at 1x, 4:3 and 15 bits: seed 7's turbo run gave the same
state trace; of 198 pictures 34 are the same and 138 more differ by over 8 of 255 in at most 1% of their pixels. The
rest differ by one 15-bit step, except the title in its fade: it is drawn 320 columns wide per unit of scale
now, where the display buffer had 640. By eye at 16:9: the company movies, the title, the main menu and play. Under
ASan, UBSan and the validation layers: no report but the known ones. The Vulkan tests run on the GPU and on llvmpipe.
Not checked: another vendor's GPU, the 32-bit build.

## The world in the picture

Since 2026-12-22, for perspective textures, sub-pixel corners, the depth buffer, mipmaps with anisotropic
filtering, per-pixel light, ambient occlusion and fog per pixel. All are on by default, as on `main`; the keys are
`graphics.*` and the rows are on the GRAPHICS and WORLD pages.

- A PlayStation packet holds whole pixels and finished colours. `port/src/runtime/scene_recorder.h` keeps what it
  leaves out: the geometry library reports each point and colour by the address it writes it to, GAME reports by
  hooks what it is drawing and which points each packet took, and the runtime joins them as it draws the packet.
- A packet nobody told of (menus, OPEN, END) is drawn as it is. The HUD's models are placed without a projection;
  they keep their fractions and are carried between updates, and are lit at their corners as before. With every option off nothing is recorded.
- A polygon the library cuts at the view's edges is drawn whole, for the GPU to cut.
- Which way a face looks is judged by its true corners (`kf_hook_face_away`), as on `main`: on whole pixels, the game's
  way, about one face in twelve that faces the eye was dropped, the thin ones, and small parts of models went missing.
  A face near the eye's own plane is judged by the plane, and a face that faces the eye at only one of the last two
  updates is kept for its front side (`DrawFace::one_sided`).
- With the depth buffer, see-through faces wait for the solid ones (`SolidFirst`, `main`'s BlendOrder): they write no depth,
  so a piece of sea floor or a fish that the game's order put after the water was drawn over it.
- The sky is a `Backdrop`: it turns with the view and is not depth tested, as it is a small box round the camera.
  The weapon stays put on the screen and is drawn in the game's order.
- Fog belongs to each light set (`Fog`): the library's cue, bent as `tmd_project_vertices_with_fog` bends it. Its colour is black.
- The game's yaw matrix turns the other way from Verdite1's: `exact_view_rotation` differs from that repo's.

Checked 2026-12-22: with every option off, seed 7's 198 pictures are identical to those of the build before
and so is the state trace. With the defaults, runs of seeds 3, 5, 11 and 21 were looked at in contact sheets: corners fall
where the game's do. Not checked: a real window, and the look against `main`'s side by side.

## Frame rate

Since 2026-12-22 (`display.frame_rate`, FRAME RATE on the DISPLAY page; 60, as on `main`; 15 is ORIGINAL, 0 uncapped).

- **The world updates 15 times a second**, four vertical blanks an update (`kf_hook_update_vblanks`), as `main` settled on:
  the game's code allows two, which the console never kept up with and this port did, so until now the port
  played twice as fast as `main`. `KF_UPDATE_VBLANKS=2` is the old rate, to compare.
- The blank's interrupt is counted for the blanks the game worked through as well (up to four), so a slow picture
  does not slow the world.
- **The game is not asked for more pictures.** While it waits for a blank (`wait_until_ns`), the host shows the last update's
  faces again from a camera, and with models, between the last two updates (`ViewSmoothing`, `VertexCarry`). Every
  loop of the game's that draws the world waits there, so none needs its own patch, as `main`'s do.
- A world picture goes to the renderer as soon as it is drawn (`ahead` in `gpu.cpp`), not when the game flips to it an update later.
- **Textures the game scrolls** (water, lava, fire, some creatures' skins: its eight floor items) are shown part of the way
  between their last two places (`runtime/scrolling_textures.h`, `main`'s FluidSmoothing): the two whole rows on either side, blended.
- **The view can turn to anything before the next update**, so while pictures are drawn between updates GAME draws all
  that stands around the eye, not only what its own view takes in (`FarCells::turned`, `kf_hook_model_depth`). It is for
  the picture alone: what the game loads, and what it counts as seen, still goes by its own view. A thing whose
  model is not loaded yet appears when the game has loaded it.
- The mouse's turn shows at once (`kf/platform/look_lead.h`); sticks and walking are an update behind, as on `main`.
- The weapon, the compass and the gauges go from place to place on the screen.
- A turbo run shows the updates' pictures alone; `KF_BETWEEN_FRAMES=1` draws and captures the rest too.

`scripts/frame_rate_check.py` plays the same input in real time at several rates. 2026-12-22: 15, 30, 60, 144,
355 (of 360) and 1,105 (uncapped) pictures a second, all four ticks an update. In a turbo run of 1,680 updates the state trace
is the same with and without the frames between. The motion from picture to picture is even across an update.
Not checked: the feel of the mouse.

The spin, 2026-12-22, 60 pictures a second in region 1: before, up to 97% of the picture's right sixth was black in a fast
mouse turn; after, 0.1%. The compass moved in 99 of 103 pictures of it, where it had moved in 25 of 104. The state trace of seeds 7
and 11 is the same as before. The game's packet buffer was at most 42% full over seven
regions, and 53% over four at render distance 15.
In frame_rate_check a run now and then matches none of the first run's updates; it was seen with other heavy work
running beside it, and not alone. The speed was right in those too.

## Resolution scale

`display.resolution_scale` (1-8, 4 by default) times the console's 240 lines. Every coordinate the game passes
stays a console pixel; textures are sampled at the picture's resolution, and the dither pattern stays on the
console's pixels. Vertices are still the GTE's whole pixels, so edges are sharper but do not move; sub-pixel
precision is a separate step. `KF_CAPTURE` writes the picture as drawn, at its own resolution.

## Display mode

Windowed, fullscreen or borderless: DISPLAY on the settings page, and **F11** to cover the screen or go back,
saved at once. Two keys, as in `main`: `display.fullscreen` (on by default, as `main` starts) and `display.borderless` (off).
The window opens small and covers the screen once it has the focus: KWin gives no keyboard, and SDL then no pad, to
one that covers it sooner (seen 2026-12-22 on Wayland). Windowed leaves `borderless` as it was, so F11 covers the screen the way it last was. Borderless is a window
over the desktop; fullscreen asks for the display at the desktop's own size and rate. Both stay on the
monitor the window is on. `apply_window_mode` in `port/src/platform/host.cpp`; the agent's `window` says
what the window system made of it. F11 is taken before the pad's keys, so `controls.keys` cannot bind it.

Checked 2026-12-22 under a virtual KWin (Wayland, 1600x900): F11 on and off, borderless by its option, F11
back to borderless, the size each time (960x720 and 1600x900) and the keys in the file. Not checked: a real
display, X11, Windows, two monitors.

**Water waves** (`graphics.waves`, part of the WATER row, on by default; `main`'s Waves, its judged sizes): the water GAME draws as
one repeated 64 x 64 texture on tiles of 2048 units.

- *Water* is a see-through averaging face whose texture GAME scrolls, through a palette with at least as much blue as red
  (the lava is the same texture through a warm one), on the map or on a level model (`runtime/water.h`). The texture is on
  slimes and crystals too, which are not water.
- *The swell* lifts and lowers the map's water corners by three long waves, up to 338 units. Only a corner with water all
  round it moves; one on the rim, or shared with any other face, stays (`runtime/water_field.h`). It is worked out from the
  whole map (`port/game/map_faces.cpp`) when the map changes: 1 to 9 ms. GAME draws near tiles in quarters, and the corners
  that adds go with the ends of the line they halve, so near and far tiles meet. Between updates it moves like everything else.
- *The ripples* (`world.frag`) push the texture and shade it at each pixel by four short waves in the world.
- Both run on the world's time, a step a world picture, so they stop with it; the count is in the save states.

**Reflections and murk** (`graphics.reflections`, on; `graphics.murk`, off; with the waves, the WATER row: ENHANCED is the
waves and the murk, FULL adds the reflections; the defaults are none of its looks and read CUSTOM, as on `main`).

- *The plane* is the height, at rest, of the level water that takes up most of the picture (`runtime/mirror_plane.h`). One
  pool mirrors at a time. The picture after is recorded for it, and shows it.
- *The mirror* is the update's faces drawn a second time, each corner taken to its image below the plane in the vertex
  shader (`vulkan_water.h`). From the same eye, a thing's image stands on the very pixel of the water that shows it, so the
  water reads the mirror at its own place, moved up to 4 game pixels by the ripples. The share is Schlick's, 0.12 to 0.6.
- *What only the water sees* is recorded too: faces that show their front to the eye's image below the water (the underside
  of a pier), and, with the depth buffer on, the cells ahead that walls hide from the eye (`far_cells.h`, `main`'s own rule).
  They are drawn in the view as well, behind what hides them. The state trace is the same with and without.
- *The fog* in the mirror is worked out at each pixel, by no less than the depth looking level, or the map's end would show.
- *The murk* covers what is under level water by how far the look runs through it, 63% at 1,886 units, from the surface
  buffer. Water with no floor under it is all murk: `main` tried filling it and went back to this look.
- The sky is not reflected, as on `main`; nor is it a surface now, for the murk or for ambient occlusion: its dome stands
  nearer than what it is behind.

2026-12-22, resolution 720p: 6 to 19% fewer pictures a second uncapped (3,300 or more either way); the packet buffer at
most 48% full at render distance 15, from 45%.

**Glowing spells** (`graphics.glowing_spells`, on by default; `main`'s projectile lights, its judged sizes):

- *What glows* is what GAME itself draws as light: an effect whose model is mostly added to the picture
  (`runtime/effect_glow.h`). Its light has the mean colour of the texels added. Arrows, smoke and darkenings give none.
- *A light* stands for all effects of one colour within a tile, a bolt and its trail (`runtime/effect_lights.h`). There are
  six at most. It moves with its effect between updates, flickers by a fifth, and goes out over 0.35 s once that is gone.
- *At each pixel* it adds to what the game lit, before the fog, over 5,120 units (`world.frag`). It casts no shadow, and
  passes over the sky. In the water, it stands where its image does. It needs light per pixel.

**Even fog** (`graphics.even_fog`, on by default): GAME lights and fogs each map tile by its own record, so
neighbours differed at their edge, most plainly on water. A tile's `LightSet` names the sets of the eight around it, and
the pixel shader blends light and fog from tile centre to tile centre. Light only blends with light per pixel on.
Checked 2026-12-22 at 16:9 by eye, with the same state trace over 4,000 ticks with it on and off.

**Render distance** (`graphics.render_distance`, 10.5 map cells as the original, up to 15; RENDER DISTANCE on the WORLD
page): GAME's window of cells is only read; `kf/platform/far_cells.h` finds the cells a longer or wider view adds, and
they are drawn after the window's. A wide picture always gets the cells at its sides. The packet buffers are four times
as large for it. Both layers of a found cell are drawn by the game's own rule, where `main` draws the eye's only. At
4:3 and the original distance the pictures and the trace are the same as before.

## Widescreen

Carried 2026-12-02. `display.aspect` ("16:9" by default as on `main`, "4:3", "16:10", "21:9") adds console columns
either side of the original 320 (32, 53, 120). The renderer's target is that much
wider (`renderer_set_target`), and a movie or a loading screen has black there. The runtime's `InitClip` window takes in the
margins, so GAME's polygon clipping keeps the faces there. GAME's four full-screen overlays (the fade,
the damage and magic tints, the two sliding panels in `render_color_overlay.cpp`) reach the margins
through `kf_hook_picture_margin`, one patched line each. Projection is unchanged, so the 4:3 view is
the same and the sides are new.

Checked 2026-12-02 at 16:9 by eye, turning through three regions: the 3D fills the margins with no
gaps; the damage tint and the fades cover them; movies and the loading screen have black margins.
Under ASan and UBSan, only the known reports. Not yet: the title's art is wider than 320 and shows
more of itself, off centre.

**The HUD at the edges** (`display.hud_at_edges`, off by default as on `main`): GAME draws its HUD models (the compass and the
gauge pieces, `render_active_model_rows`) without perspective (`RotTrans`), so a row's x translation is
a screen column; one patched line adds `kf_hook_hud_shift`, the margin away from column 160. At 16:9
the HP/MP panel and the compass sit against the picture's edges as they do against the 4:3 ones
(checked by eye, and under the sanitizers).

## True colour

Carried 2026-12-02 (`display.true_color`, on). The console rounds every pixel to 5 bits a channel
and dithers; the renderer's shader did the same. With true colour the texel is its 8-bit expansion,
modulation is by 128ths and blending works at 8 bits, with no dither (`PictureOptions::true_color`); off,
the console's arithmetic is kept exactly. Reads back to the game are still 15-bit words. Checked
2026-12-02: the first area's capture went from 363 distinct colours (every pixel on the 15-bit grid)
to 9,790; the title, its fade and the HUD unchanged by eye.

## Enemy turn speed

Verdite2's EnemyTurn, carried 2026-12-02 without its tracking while standing
(`kf/platform/enemy_turn.h`, `gameplay.enemy_turn`, 1-8; 1, the default as on `main`, is
the game's own). Every creature turn goes through `actor_turn_toward_angle`; the patch there checks
whether the target is within 16 angle units of the player's bearing (a chase: Verdite2 measured the
chase's heading within 3 of it, and wander headings are random), and if so asks
`kf_hook_enemy_turn_speed` and `kf_hook_enemy_turn_acceleration`: the top speed times the multiplier,
the acceleration times its square, so any turn takes 1/k the time, a step capped at a quarter turn.
Checked 2026-12-02: standing in region 1, the creatures' chase turns came through scaled (11 to 17 at
x1.5); `tests/enemy_turn_test.cpp`; 6 fuzz runs of 5 game minutes under the sanitizers.

**Tracking while standing** (`gameplay.enemy_track`, on; inert at x1), carried 2026-12-02. A creature
turns only in the actions that call the turn, so one that chased and then stands holds its facing for
seconds. Every turn is now reported to `port/game/enemy_track.cpp` (`kf_game_enemy_turned`): a turn at
the player engages the creature, a turn elsewhere (a wander) releases it. Between updates, each active,
living, engaged creature that neither turned nor moved in the update is turned at the player through
`actor_turn_toward_angle` at speed 16 (between the slowest chase Verdite2 measured, 11, and the player's
walking turn) and its group's `turn_acceleration`, so the multiplier's scaling applies.
Checked 2026-12-02: standing in region 1, about 440 tracking turns in 20 s across the three creatures
that had chased; 3 sanitizer fuzz runs clean and each replayed identically.

## The mouse in the menus

`port/include/kf/platform/menu_mouse.h`, 2026-12-02. While the player is not being steered (the menus,
loading) the mouse is not the view, and its own controls apply: the left button confirms as Cross, the
right backs out as Circle, and each wheel notch is a 100 ms Up or Down press followed by a 60 ms gap,
since the game's list steppers do not edge-detect (Verdite2's finding). A trackpad's fractions of a
notch add up, at most four notches queue, and a turn the other way drops the queue. In play the
buttons stay mouse look's. Since 2026-12-22 this is only for screens with no rows to point at (the title, a
message, a map); where there are rows, the pointer has the buttons and the wheel (next section).

`tests/menu_mouse_test.cpp`. The agent's `click <left|right|wheelup|wheeldown>` pushes the SDL events.
Checked 2026-12-02: left clicks passed the title; in the menu two notches down went Use Item, Use Magic,
Equipment, a left click opened it, a right click backed out, a notch up went to Use Magic; under the
sanitizers only the known reports.

## The menu pointer

`main`'s MenuMouse: the cursor goes to the row the mouse is over, a left click confirms that row, a right
click anywhere over the picture backs out, and so does a left click more than 8 pixels clear of the widget.
Between two rows, or on a page's values or title, a click does nothing. The wheel turns a scrolling list's
page a row a notch, the selection keeping its place in the window; other menus have no page, and it does
nothing there. Whichever device moved last has the cursor: a mouse left alone for 2 s, or a pad press, lets
go of it.

- `MenuPointer` (`kf/platform/menu_pointer.h`) knows only rectangles, time and what the mouse did. The
  menus report each row's rectangle as they draw it (`kf_hook_menu_*` in `menu_draw_window`,
  `menu_render_list`, `menu_draw_two_option`, and the settings page), so a page with a new layout needs
  nothing more. The last widget drawn has the pointer: a prompt over its list.
- GAME's side is `port/game/menu_pointer.cpp`. A click is the game's own confirm or cancel button in the
  menu's one pad read (`input_read_mark_active`); each menu's cursor takes the row in one patched line after
  it. An answer, from any device, forgets the rows until the next frame, so a prompt is never moved by the
  rows of the list that opened it.
- Window to game pixels is `kf/renderer/picture_rect.h`, which presents the picture too: whatever replaces
  the renderer keeps using it, or the pointer drifts from the picture.
- Pages `main` leaves without hover have it here: OPTION and the memory card's first menu.
- The agent's `point <x> <y>` moves the mouse through SDL's events, in the game's pixels; `click` then
  clicks there.

Checked 2026-12-22: `tests/menu_pointer_test.cpp`, `tests/picture_rect_test.cpp`; in the game by pictures, at
4:3 and 21:9: hover and click in the system menu, the settings page and its question, USE ITEM with the wheel,
OPTION, the weapon list with its models, and YES and NO (a sword equipped by mouse alone); a click off a list
backing out; a pad press taking the cursor back. Not checked: the shops, the save menu, a real mouse, a
display with scaling.

## Key bindings

`main`'s layout (its `patches/KeyLayout.cs`), since 2026-12-22: W and S walk, A and D strafe, the arrows walk and turn,
Space or the left button attacks (Square), F or the middle button uses (Cross), Q or the right button casts (Triangle),
Tab or Escape opens the menu and backs out (Circle), Enter is Start, right Shift Select. Nothing on the keyboard looks up
or down: that is the mouse's. Before that date the port had a layout of its own in which a left click was Cross, so it
used doors and never swung.

`controls.keys` in `settings.json` names a pad button and its keys and mouse buttons ("Mouse Left", "Mouse Middle",
"Mouse Right", "Mouse Back", "Mouse Forward"), which replace that button's defaults, e.g.
`{"cross": ["E", "Mouse Middle"]}` (`kf/platform/key_bindings.h`). Letters are places on a QWERTY keyboard in every
layout. `controls.buttons` is the same for the gamepad, by SDL's names (`a` is the bottom face button, `b`, `x`, `y`,
`dpup`, `leftshoulder`, `back`...; `lefttrigger` and `righttrigger` are the trigger axes). An unknown button or a value
that is not a list of names is reported and ignored; a name SDL does not know is reported when it is bound. The settings
window changes all of these (`kf/platform/binding_rows.h`), and a change is in force at once.

The agent's `key <name> [holdMs]` pushes SDL key events and `padbutton <name> [holdMs]` presses a button of an SDL virtual
gamepad, attached on first use, so both go the way a player's do.

## Map key

Verdite2's MapKey, carried 2026-12-02 (`kf/platform/map_key.h`). M (`controls.map_key`, an SDL key
name, `""` for none), or the touchpad of a DualShock 4 or DualSense, opens the first map item held
(items 67-69) as the ITEM page does: `kf_game_open_map` wraps `menu_show_map_preview` in the root
menu's `menu_enter_display_state(1)` and `menu_exit_display_state(FALSE)`, with the page's
`menu_release_item_model` before and its cancel sound after. It runs between updates, where the
in-game menu opens from too. The viewer returns on any pad button, so a press while the map is up holds
Circle for 100 ms (`map_key_buttons`, ORed into `PadRead`). With no map held it says so on stderr.
Checked 2026-12-02: no map, a message; after `give 67` (a new agent command), M showed the area's map
with the player's marker for 3.5 s and a second M closed it, the world moving again after; under the
sanitizers only the known reports. `tests/map_key_test.cpp`.

## The map of the area

`main`'s map mod, built in and off by default: "Map" on the settings window's Gameplay page, Off, Whole area or Fill in
as you go. G or R3 (the Gamepad page has the button) opens the whole area over the picture, and the world stands still;
G, the button, Escape or Circle closes it. N shows the tiles around the player in the top right corner until N again or
the game is quit. Save points are an S. It is drawn as `main` draws it, after the game's own map item.

- **The plan** (`kf/platform/area_plan.h`) is the game's grid of 80 by 80 tiles, two layers each. The player's layer is
  outlined; what only the other layer has is a darker patch.
- **What was seen** (`kf/platform/map_seen.h`) comes from the 24 by 24 window of tiles the game picks to draw, which
  reaches through walls, so a tile counts only if a line of sight on the plan gets there too (`PlanSight`). It is noted
  while the setting is on, whichever choice it has.
- **Kept** in `map.fog` beside the memory card, for each slot and area. What a new game saw goes to the slot it is first
  saved to. Save states carry their slot's tiles; loading one adds them and forgets nothing.
- **Not as `main`**: a tile is marked seen on one layer, not on both, as `main`'s single mark drew rooms seen from the
  other floor. `main`'s file is read, with both layers marked. The game's sound stops under the full map. The small map
  slides between the game's updates. Left out: `main`'s other drawing styles and its tile readout, which its settings
  do not offer.
- **For testing**, `KF_MAP_MARKERS=1` marks what stands in the area in `main`'s shapes: creatures and people as red
  triangles, objects as squares, effects as diamonds, flat pictures (flames) as dots. While the map fills in, what moves
  shows only where the player sees now. A save point's object is marked beside its letter, which `main` leaves out.

Checked 2026-12-22: `tests/area_map_test.cpp`; in the game: both maps by key and pad, areas 0, 3 and 5, the world still
under one and moving under the other, tiles filling in on turning, the tiles after a restart, a save state, a save to
the card and a reload after death; save points found in areas 0 to 6. Not checked: beside `main`, a real pad.

## The text's fonts

`main`'s fonts: menus, names and short messages in upper and lower case, and every sign, line of dialogue, description
and place card lettered again, spaced by the letters' shapes. `text.font` chooses modern (the default) or classic, the
disc's own letters; the finer switches are under Text on the settings window's Video page.

- **The words come from the player's disc.** `main` has the whole US script as a table. This repository must not carry
  game content, so `picture_reader.h` reads the words out of the disc's pictures as they are shown (3 ms at most), by a
  code for the shape of each letter (`disc_letters.cpp`). A letter with one or two wrong pixels is still read. A picture
  that cannot be read stays as it is. **Do not add a table of the game's text here.**
- **Letter case** is a rule (`letter_case.h`), not `main`'s table of labels.
- **No renderer change**: the letters go in the pages of video memory the game draws from, after each area's load
  (`kf_hook_text_pages_uploaded`) and at once when an option changes. Labels are recognised as they are drawn
  (`kf_hook_menu_label`), so the game's strings are never changed.
- **The fonts are files** (`port/fonts/`, built into the program), written to `fonts/` beside settings.json, where a
  player can redraw them; they are read at the start. One that cannot be read falls back to the port's own. "Restore the
  port's fonts" on the Video page writes the port's over them, and they are in use at once.
- **"Rebuild the fonts from the disc"** (`kf/text/disc_fonts.h`) writes maps of the game's own letters instead, each cut
  from the picture on the US disc that shows it best (`main`'s FontData). Letters the disc lacks are drawn, in
  `port/fonts/*_drawn.png`: maps like the others. The spacing stays. Refused, with nothing written, in a Japanese run or
  when a letter is not where the US disc has it. Checked 2026-12-22: pixel for pixel what `main`'s own code writes.
- The agent's `message <archive> <entry>` and `notice <id> [amount]` show any picture or short message.

Checked 2026-12-22: all 655 pictures and 36 short messages of the US disc read, against `main`'s table: every
difference left is the disc's own text where the table has a slip (lost full stops, "Hage's" for "Mage's"). All 204 of
its labels come out the same by the rule. `tests/text_test.cpp`. In the game: dialogue, a sign, two messages, the menu
in both fonts and with shadows. Not checked: beside `main`, state traces in both fonts.

## The Retranslation

A new English translation made from the Japanese release, by PerdueEgg
(https://github.com/PerdueEgg/verdite2-mods), as on `main` at its `12df02b`: 655 pictures, 203 labels and names and the 36
short messages (`retranslation.h`; the tables are the only game script in this repository, by the owner's decision of
2026-12-22). Off by default: `text.language`, LANGUAGE on the GAMEPLAY page, Language on the settings window's Gameplay
page, `KF_LANGUAGE=retranslation` for a run. Its parts, pictures and labels, switch apart on the Video page.

- **Always in the modern font**: FONT shows MODERN, dark, and the player's own choice comes back with English.
- **A label is translated as it is drawn**, by its US words; `main` rewrites the game's strings in memory. Four items
  the US release all names "A" cannot be told apart that way and keep that name.
- **It changes at once**, the menu that is open included.
- **A translator's workbook** (`workbook.h`): the Mod EN column of `KF2_retranslation.ods`, in a `retranslation` folder
  beside settings.json, over the built-in words. Read at the first text of a run (`text.workbook_at_start`, on) and from
  the Video page, where "Use the built-in Retranslation" goes back. What was not taken is in `notes.txt` beside it.
  It names a menu's words by their address in the US GAME.EXE, so they are read off the player's disc there. The `.ods`
  is unpacked by libchdr's zlib and its XML read by `spreadsheet.h`; both may be anyone's file, so both are bounded.
  The Movies and Encyclopedia sheets are not read. Checked 2026-12-22 with a workbook made in LibreOffice from `main`'s
  tables, with mistakes in it: 909 of 914 entries as `main`'s own reader has them, the others being the four "A"s and
  DATA, twice on the disc, where the first row counts. Not checked: PerdueEgg's own file, which is not public.

Checked 2026-12-22: `tests/text_test.cpp`, with every text inside its picture at the widest spacing; in the game: two
lines of dialogue, a sign, a place card, a message, the menu, and English and back with the menu open. Not checked:
beside `main`, a shop, the wording.

## Japanese

`text.language` `japanese` (LANGUAGE's JAPANESE, RESTART; `KF_LANGUAGE=japanese` for a run), read when the game starts, as
on `main` (its docs/JAPANESE.md has the research). The Japanese King's Field II is laid over the US disc: signs, dialogue,
descriptions, the messages in play, the menus' words, the title and the two movies with their songs. The US program and
all it plays with stay. Nothing of either disc is in this repository or written to disk: the tables hold addresses.

- **The disc** (SLPS-00069 or SLPS-91003, all three pressings) is `text.japanese_disc`, else one found beside the US disc
  or in its `japanese` or `Japanese discs` folder (`japanese_disc.h`). Without one the game is in English and the log says so.
- **`.chd` images** are read by libchdr (`third_party/libchdr`, `chd_source.h`), one group of sectors kept at a time.
  Checked 2026-12-22: all 109,772 sectors of the US disc against its `.bin`, from chdman's LZMA, zlib, FLAC and
  Zstandard images and an older mixed one.
- **The layer** (`runtime/disc_layer.h`) replaces sectors as they are read. `disc_image.h` reads any image, the US one too.
- **The menus** (`japanese_script.h`): 251 labels, read by following the Japanese GAME.EXE's own code to each one
  (`program_reader.h`). A program whose hash is not known keeps English menus.
- **The port's own words** are `main`'s, in `japanese_words.cpp`. A new row or value on the settings pages needs its words
  there: `settings_rows_test` fails without them.
- **Circle and Cross change places** on a gamepad, as in the Japanese release. The keys and the mouse keep their meaning.
- The first start asks for the language and the Japanese disc ("Choosing the disc"). The settings window and the setup are
  in English.

Checked 2026-12-22: `tests/japanese_text_test.cpp`, `tests/disc_image_test.cpp`; in the game with the Best Rev 1 disc:
dialogue, a sign, a message, the menu, settings pages, a shop, equipment and the comparison, the strength page, saving
with its message, the pad's two buttons, the title, the opening and the ending with their songs. The 1995 disc: the
same labels, and the menu's picture the same to the pixel. Not checked: beside `main`, by a reader of Japanese.

## The End stays up

Verdite2's EndingHold, carried 2026-12-02 (`patches/src/end.patch`). END.EXE's `main` plays the two
ending movies and finishes in an empty `for (;;)`; the console keeps scanning out the last picture,
but here a picture reaches the window only when the program waits for a frame, so the spin left the
window dead on "The End". The patch calls `kf_hook_program_idle` (a `VSync(0)`) in the spin. Checked
2026-12-02: `KF_START_PROGRAM=END.EXE` in turbo, the last 40 captures (12,000 presented frames) were
the same "The End" picture, and the run exited cleanly; under the sanitizers, no reports.
At 16:9, 2026-12-22 (the agent's `turbo on`, 30 minutes of game time in one): the side bars are black from the first
movie to "The End", but for the first pictures, white all over as END.EXE clears both buffers before the movie, which
starts white.

## Cursor memory

Verdite2's CursorMemory, carried 2026-12-02 for the Items, Magic and Equipment pages (`kf/platform/cursor_memory.h`,
`gameplay.cursor_memory`, off by default as in Verdite2). Each page sets its list up with
`menu_list_init`, which puts the cursor on entry 0; the patch then asks `kf_hook_menu_cursor_place`
to put it on the remembered item or spell, or, if that is gone, on the same row (the next entry), the
cursor as low in the window as the list's own wrap leaves it. After each step of the list
`kf_hook_menu_cursor_record` remembers the highlighted id. The Items page loads its preview after the
placement, so the preview matches. Checked 2026-12-02: five items given, the Items page opened on the
first, moved down two and left; reopened, it highlighted the third (Earth Herb) with its model shown;
under the sanitizers only the known reports. `tests/cursor_memory_test.cpp`. Its parts can be off on their own,
as on `main`: `gameplay.cursor_items`, `cursor_magic`, `cursor_equipped` (all on).

The gear pages (`menu_equipment_category_controller`) and the Cast button's spell page
(`menu_choose_primary_magic_shortcut`) open on what is equipped, through
`kf_hook_menu_cursor_place_on`; an empty slot leaves the game's first row. Checked 2026-12-02: five
weapons given, Morning Star equipped from the Weapon page; reopened, the page highlighted it (entry 3)
with its model shown; under the sanitizers only the known reports. The second slot's page
(`menu_item_magic_controller`, the "= BUTTON" row: items and spells in one list, each with its own ids
beside the rows) opens on the item or spell equipped there. Checked 2026-12-02: three items given, the
third equipped there; reopened, the page highlighted it (Earth Herb) with its model shown.

## The model heap keeps its end

Verdite2's HeapGuard, carried 2026-12-02 as a fix in the source (`memory_arena_compact`, in
`patches/src/game.patch`). When an allocation finds no free block it compacts the heap, then writes
one free header after the blocks still in use. With nothing reclaimable the blocks already reach the
end marker, and the header replaced it with a size of -12: the next allocation landed past the heap and
a walk of the blocks looped on itself. Verdite2 saw both in play, as the HUD builder faulting and as a
hang. Now a packed heap is left as it is, and the allocation answers NULL, which its callers already
handle by retrying later. Checked 2026-12-02: `tests/memory_arena_test.cpp` compiles the patched
`memory_arena.cpp` as GAME compiles it and fills a heap; the extra allocation answers NULL with the end
marker intact, and a reclaimable block is reused. Against the unpatched source the same test never
finished, so it has a 30 s timeout. 4 sanitizer fuzz runs of 5 game minutes were clean.

## Room for a wider view

GAME's tables were sized for what the console drew. The port draws more: a wide picture, up to 15 cells, and, for the
frames between updates, all that stands around the eye. What asked a full table went without. Since 2026-12-22, in `patches/`:

| table | original | now | when it was full |
|---|---|---|---|
| posed models (`ANIMATION_CACHE_CAPACITY`) | 12 | 896, one for all there can be | **the weapon's arm was not drawn**, creatures stood still |
| their vertices (`KF_GAME_HEAP_BYTES`) | 120 KB | 512 KB | all were dropped and posed again |
| models (`GAME_RESOURCE_ARENA_CAPACITY`) | 380 KB | 1 MB | a creature or object was missing |
| creatures' sound banks (`AUDIO_VAB_STREAM_POOL_COUNT`) | 5 | 12 | a creature was silent |
| effects (`EFFECT_CAPACITY`) | 128 | 255 | a spell did not start |
| packets (`GAME_PRIMITIVE_BUFFER_BYTES`) | 100 KB, then 400 | 800 KB | the last things drawn were missing |

Verdite1 had the first of these (its `ab41b434`). Left as they were: the ten voices for sound effects, where the least important
gives way and more would pile up repeated sounds; the disc's queue of 16, never past 4; and the distance at which creatures wake
and appear, which is the game's difficulty, so at a long render distance they still appear nearer than the view reaches.

The agent's `pools` says how full each is, and `scripts/pool_check.py` tours the regions at 21:9 and 15 cells and fails if one
fills. Checked 2026-12-22, 320 views: at most 18 posed models, 51 KB of vertices, 305 KB of models, 5 banks, 108 effects, 391 KB
of packets. In eight of the busiest views (16 to 21 posed models) of regions 0 and 7, the old build drew no whole arm in six and
the new one drew it in all.

**A sound bank could freeze the game.** Bank 41, a creature's in region 3, has leftover bytes in a sample, past where the console stops
playing. The port's decoder refused the bank, and GAME's loader (`cd_request_service_vab`) tried a refused one again for ever. The
decoder now reads a block's flags and filter as the console does, and a bank that fails is silent. `tests/codec_test.cpp`.

These change the layout of GAME's variables, so save states made before are refused; memory card saves are not affected.

## The final blow does not crash

Verdite2's HitGuard, carried 2026-12-02 as a fix in the source (`actor_select_target_type_in_own_group`,
in `patches/src/game.patch`). Verdite2 traced a crash after the final boss dies: `actor_apply_magic_to_actor`
calls the area's damage hook part-way through resolving the hit, fdat23's hook runs the ending, which
sets `group_index = 255` on the boss and actors 6-10 (`src/fdat23/area.cpp`), and the death reaction
then indexes `actor_status.target_groups[255]` (40 entries) and follows the bytes it finds there as
pointers. The console read open bus and carried on; a native read of those bytes faults. Now an actor
whose group is past the table gets no target (`actor_set_target(actor, NULL)`). Not reproduced in play
here (that needs the final boss); checked by the build, the tests and 4 sanitizer fuzz runs. Not
carried: Verdite2's reports of the other three impossible inputs it watched for, which never fired.

## Crash reports

Verdite2's CrashDump, carried 2026-12-02 (`kf/platform/crash_report.h`). On a fatal signal (SIGSEGV,
SIGBUS, SIGILL, SIGFPE, SIGABRT) the port writes `crash-<seconds>.txt` to the user folder (beside
`settings.json`) and the same text to stderr: the signal, the fault address and, on x86, the
instruction and the stack's top two words; the program running; the player's region, position, HP, MP
and view; and a backtrace. Then it dies of the same signal. The state text is formatted between GAME's
updates into one of two buffers, so the handler only writes bytes; it runs on its own stack, so a stack
overflow is reported too. It replaces `entry.cpp`'s old fault printer (whose address lines it keeps);
`KF_WATCHDOG` stays. Off under the sanitizers, which report crashes themselves. The report opens with the
build's version. On Windows (`crash_handler_windows.cpp`) it is the exception code in place of the signal,
and the stack is offsets into each module, which `llvm-symbolizer` reads against the build's own exe. The
agent's `crash` runs an illegal instruction to test it. Checked 2026-12-02: in the first area, `crash` left a report whose state
matched the agent's last `state`, and the exit status was a segfault's (139).
`tests/crash_report_test.cpp`.

## NPC conversations

Verdite2's NpcDialogue, carried 2026-12-02 (`kf/platform/conversation.h`, `gameplay.npc_dialogue`, off
by default as in Verdite2). King's Field III style: while an NPC's line is up, Interact
(`pad_action_mask`) goes straight to the next line and Cancel (`pad_menu_mask`) ends the conversation;
at the end Interact repeats the last line, as talking again does. GAME's talk routine
(`event_target_stream_execute`) shows one line a call and keeps its place, so when the line viewer
(`menu_show_transition_image`, which now reports its closing buttons) was closed with Interact and the
NPC opens no menu after talking (`post_stream_menu_action` above `EVENT_POST_STREAM_INVENTORY_CHOICE`),
the routine runs its script again from the cursor, as a new talk would, without the talk and return
animations in between. A conversation ended with Cancel keeps Cancel in both pad words while it is
held, so it does not open the menu. Checked 2026-12-02 with the fisherman in the first area: one talk,
three Interacts each going straight to the next line, Cancel ending it with no menu after.
`tests/conversation_test.cpp`. As on `main`, `gameplay.dialogue_keep_pose` off plays the return and talk
animations between the lines after all, and `gameplay.dialogue_guard_menu` off lets the menu open (both on). The agent gains `npcs` and `teleport x z yaw` for tests like this one.

**Message fade** (`gameplay.message_fade`, 1 to 4, on the settings window; `main`'s MenuWorld has the same
length). Each step of `menu_fade_transition` is held for that many vertical blanks. Measured 2026-12-22 with the
fisherman's line: 17, 33 and 67 ms between steps at 1, 2 and 4.

## Turning the item preview

Verdite2's ItemTurn, carried 2026-12-02 and finished 2026-12-22 (`kf/platform/item_turn.h`,
`controls.item_turn`, on), for the menu's item preview (`menu_update_item_preview`) and the item held up on
pickup (`event_map_object_interact`). The right stick, shaped, scaled and inverted as the look is, the
gyroscope and, on a pickup, the captured mouse turn the item in place of the game's spin and tip it up to a
quarter turn. Moving right brings the side nearest the eye to the right, down brings it down. It stays
where it was left; the spin is back 1.5 s after the last turn.

- **The signs were wrong until 2026-12-22**: the preview tipped the other way from `main` for the stick and
  the gyro, and the pickup turned the other way, since a map object's yaw turns against `RotMatrix`'s.
- **The pickup's tip** is about the camera's right, outside the object's own rotation
  (`item_angles_tipped`), and only drawn: the object keeps the game's angles. It eases off on the way back.
- **The held item's middle** is drawn at the centre of the view, `main`'s ItemEye (`port/game/held_item.cpp`):
  the game puts its origin there, which is its foot. Blended in with the fly-in and out with the fly-back.
- **The mouse** stays captured while an item is held up, and is dropped after, so the view does not jump.

Checked 2026-12-22 with the agent's `hold <item>`, in pictures: a sword and a map scroll held at the centre
of the picture, turned by mouse and stick and tipped by the mouse, the near end going the way it was
pushed; in the menu the scroll's near end going down with the stick. A herb in region 1 picked up with Cross flew
in, was put back with Triangle and then taken, the view where it had been. `tests/item_turn_test.cpp`. Not checked: a real mouse and pad.

**Dragging the preview with the mouse** (`kf/platform/preview_drag.h`), 2026-12-22: a left press on the model, or in the
square as large as it has been and 6 pixels round it, holds it until the button comes up; 128 of the game's pixels are
a half turn. The box is the projected vertices' (`port/game/preview_box.cpp`). While it is held nothing under the mouse
is pointed at. A list row the square reaches over keeps its click, where `main` takes hold of the model. Checked with
the agent's `click left MS` and `point`: a dagger in the Equipment list held still, turned, tipped and drawn across the
rows, spinning on 1.5 s after; the first row clicked under the square. `tests/preview_drag_test.cpp`.

The gyroscope turns both, 2026-12-02 (`port/include/kf/platform/gyro.h`): the host streams a pad's
gyroscope if it has one, integrates its rates into angle units (under 0.05 rad/s is a still hand, as
Verdite2's), and the turner adds the turn since the last draw to the stick's, one to one: the pad
turned left brings the near side right, tipped back brings it down. Motion nobody took for 200 ms is
dropped, so a turn made in play does not arrive when a turning screen opens. `tests/gyro_test.cpp`
and `tests/item_turn_test.cpp`. The agent's virtual gamepad has a gyroscope and `padgyro <pitch> <yaw>
<ms>` streams it. Checked 2026-12-02: the herb picked up with the virtual pad turning right at 3 rad/s
for 2.5 s turned 65 units a draw (3 rad/s at about 30 draws a second) and the spin resumed after;
under the sanitizers only the known reports. Not tried with a real pad, so which way reads as natural
in the hand is not judged.

**Gyro aim with a drawn bow** (`controls.gyro_aim`, on), 2026-12-02: while the Bow or the Arbalest is
drawn (`kf_game_bow_drawn`: the weapon 16 or 17, `weapon_attack_phase` 0 or more and
`weapon_attack_mode` 0, the drawn state Verdite2 found at `0x801994A4`/`0x801994AE`), the pad's turn
steers the view one to one on top of the stick or the mouse (`GyroAim` in `gyro.h`; tipping takes the
mouse's pitch inversion). Otherwise the gyro's turn is spent on nothing. The agent's `equip <weapon id>`
equips a held weapon through `player_equip_weapon`, and `bow` reports the drawn state. Checked
2026-12-02: the bow equipped with five arrows; the virtual pad turning 1 rad/s for 1.5 s left the view
alone with the bow lowered and turned it 1,062 units with Square held (1.5 rad is 978; the stream's own
timing); under the sanitizers only the known reports. Not tried with a real pad.

**Rumble with the bow** (`controls.rumble`, on; `kf/platform/bow_rumble.h`), `main`'s waves (`verdite-core`'s
`Rumble.cs`): a click as the arrow is nocked, a creak in 28 ms grains that rises in pitch and strength with the
tension, a strain trembling seven times a second at full draw (the clock holding at `0x0FFF`), and a twang on the
loose, dying in 200 ms. The bow is read once a world update (`kf_game_bow`), the wave worked out at every
`host_poll`; 150 ms without an update (a menu) stills it, and so does the settings window.

**HD rumble** (`controls.rumble_hd`, on; `kf/platform/pad_rumble.h`, the encodings in `rumble_wave.h`) plays both
bands at their own pitch where the pad can: a Switch Pro Controller or single Joy-Con by output report `0x10`,
written beside SDL's handle on the HID device; a DualSense over USB by its sound card, whose channels 3 and 4 are
its actuators, in a stream named apart from the game's sound. Anything else, a DualSense over Bluetooth or one
whose card is set to two channels keeps the two motors. The card is opened as the pad arrives (20 ms).

Checked 2026-12-22, plain and sanitized: the bow drawn and loosed on the agent's virtual pad (`rumble` says what
the motors were asked), and on a virtual DualSense (`plugpad NAME dualsense`) beside a private PipeWire with a
four-channel sink of that name, recorded: the wave on channels 3 and 4 alone and no motor asked; HD off, the motors
and no sound. The Switch report is unit tested only (its neutral report and the table's top). Not felt in a hand.

## Gear comparison

Verdite2's GearCompare, carried 2026-12-02 (`kf/platform/gear_compare.h`, `port/game/gear_compare.cpp`,
`gameplay.gear_compare`, on). Beside the equip prompt (`menu_preview_choice`) on the equipment page and
a shop's buy page, the combat stats the item would change, now and after: STR and MAG POWER, then the
OFFENSE and DEFENSE stats that change, each group with the total of all its stats, in the game's font,
number style and window. "After" is the game's own `player_recalculate_combat_stats` run with the
candidate in its slot; the slot and the 19 stats it rebuilds are put back, and no equip call is made.
The slot comes from the equipment page's category (`kf_game_gear_compare_category`), or in a shop from
the item's range, a ring taking an empty ring slot first. The rows are chosen by
`kf_gear_compare_rows`, plain C so GAME's freestanding side can call it. The layouts are `main`'s
(2026-12-22): NOW and NEW over the columns, NO CHANGE when nothing would, and in the shops (buying, trading
for crystals, the made-to-order stock) two columns of three-letter names under GOLD and NUMBER.
`menu_draw_nine_slice_panel` stretches its middle by (height - 94), and a shorter window folds over itself, so
a shorter one is put together from the ends of the same pictures. Its thin tile seams are the game's own; its status windows show them too. Checked 2026-12-02:
Morning Star against the equipped Dagger showed SLASH 39 to 0, CHOP 6 to 33, STAB 14 to 68 and
the total 59 to 101; under the sanitizers only the known reports. `tests/gear_compare_test.cpp`. Checked
2026-12-22, the pictures, in English in both fonts, the Retranslation and Japanese: three weapons on the equipment
page; a sword, two helms and a shield in two shops. Not checked: the trading and made-to-order pages.

## Sound quality

Verdite2's AudioQuality, 2026-12-22, and the mixer brought to the console's arithmetic. The game's
sequencer and voices are the port's own (`port/src/audio/sound.cpp`); each part below is its own module.

**What was wrong here.** The mixer had a generic comb reverb in place of the console's, linear
interpolation, and pitches and volumes of its own design.

- **Pitch and volume** (`kf/audio/note.h`) follow the sound library's code in GAME.EXE
  (`SpuVmKeyOn`, `SsUtKeyOn`): 16ths of a semitone, whole-number volumes, pans in series, each side
  squared. A sequence's volume is taken at key-on. A volume register of 0x3fff is full scale; the old
  mixer had it at half, so the whole mix was 6 dB low against the hardware.
- **Interpolation** (`kf/audio/interpolation.h`): the console's Gaussian table, Catmull-Rom, or an
  8-tap sinc band-limited by the pitch. `sound.interpolation` "gaussian", "cubic", "sinc" (the default),
  or `KF_SPU_INTERP`.
- **Reverb** (`kf/audio/reverb.h`): the console's network with the two rooms the programs ask for
  (studio C and the hall, their registers read from GAME.EXE), and main's enhanced network sized from the
  same registers. `sound.reverb` "enhanced" (the default) or "original"; "hardware" is the console's with
  its half-band filters, which "original" leaves out, as on `main`. `KF_REVERB` overrides.
- **Movies** go through the mixer at 44.1 kHz with the same interpolation ("gaussian" is a straight
  line there, as on `main`), instead of SDL's own.
- **Host output**: `sound.volume`, 1 as `main` starts with, and `sound.muted`; neither is in captures.
  `sound.game_volume` and `sound.movie_volume` are in the mix, and in captures. SDL resamples to the device.
  Measured from 44.1 to 48 kHz: flat to 15 kHz, images 80 dB down for sounds up to 12 kHz, 40 dB at
  15 kHz and 20 dB at 18 kHz. `main` asks OpenAL for its best resampler; SDL has no such choice.
- **`KF_CAPTURE_AUDIO=mix.wav`** writes the mix, and the reverb's return beside it as `mix-wet.wav`.
  `scripts/audio_spectrum.py` measures them (main's, with the left/right balance added).

Measured 2026-12-22, the first area, standing, 25 s, against `main`'s numbers (another save's room,
so levels are not expected to match):

| | RMS | >11 kHz | >16 kHz | `main` >11 / >16 kHz |
|---|---|---|---|---|
| wet, legacy | -37.3 | -28.9 dB | -29.0 dB | -28.4 / -29.1 |
| wet, hardware | -37.3 | -59.5 dB | -68.3 dB | -52.1 / -66.7 |
| wet, enhanced | -37.7 | -58.7 dB | -68.8 dB | -52.2 / not given |
| mix, hardware, gaussian | -28.0 | -51.5 dB | -62.9 dB | -45.3 / -55.8 |
| mix, hardware, cubic | -27.8 | -47.9 dB | -56.7 dB | -40.0 / -47.2 |
| mix, hardware, sinc | -27.8 | -48.6 dB | -60.5 dB | -40.6 / -56.4 |

The same order as on `main`: the filters keep the level and remove the image, the enhanced reverb is as
loud as the console's, and sinc opens 11 to 16 kHz with less above than cubic. In the opening movies,
sinc against gaussian (eight 5 s windows with sound): the same level, 0.6 to 2.1 dB more above 11 kHz.
The process uses the same CPU as before (14% of a core, the whole game).

Two fuzz seeds of 4 game minutes gave the same trace as the mixer before this change.
`tests/sound_dsp_test.cpp` covers each part. **Nobody has listened to any of it.** Not carried: `main`'s
probe line (clamps, underruns). Vibrato is not played, and is not
missed: the library starts it from a tone flag, and none of the 281 tones in the disc's 55 banks sets it.

## Positional audio

Verdite2's PositionalAudio, 2026-12-22 (`kf/audio/positional.h`). `sound.positional` "headphones" (the
default), "speakers" or "original"; `KF_POSAUDIO` overrides. The game pans a sound effect once, when
it starts, and folds the angle, so behind sounds like in front. Here a creature, door or spell sound keeps
its place for as long as it plays, and is re-aimed each world update from the camera.

- **The hooks**, all in `audio_voices.cpp`: `audio_play_spatial` says where the sound it keys on is, and
  `audio_update_listener` where the player is. `SsUtKeyOn` ties the place to the mixer's voice. Voice ids
  are never reused, so a voice taken for something else loses its place by itself. Music and sounds with no
  place are untouched, and so are the object ambients, as on `main`.
- **The aim** (`kf/audio/spatial_aim.h`) is the game's distance law and `main`'s geometry and head model;
  **the rendering** (`kf/audio/spatial_voice.h`) is `main`'s chain: a low-pass for behind, then a delay, a
  shelf and a level for each ear, smoothed over 15 ms. The reverb hears the placed sound, as on `main`.
- As on `main`, the pan is wider than the game's for near sounds, which it narrows toward the centre.
- **For testing**: `KF_POSAUDIO_PROBE=1` prints each placed sound beside the game's own pan; the agent's
  `soundat <sound> <x> <z>` plays one and `stopmusic` leaves it alone in the capture.

Measured 2026-12-22 in the first area, music off, sound 37 played 3,000 units to one side while the right
stick turned the player a full circle. Left minus right in the mix, reverb included, over 100 ms:

| bearing | original | speakers | headphones |
|---|---|---|---|
| right (-95) | -3.3 dB | -7.1 dB | -4.4 dB |
| ahead (+3) | -4.9 dB | 0.0 dB | -0.3 dB |
| left (+83 to +86) | -5.8 dB | +6.0 dB | +3.8 dB |
| behind (-175 to -178) | -3.6 dB | 0.0 dB | -0.3 dB |

Moved from 3,000 to about 9,000 units away as it played, the sound was 2 to 4 dB quieter than in
Original over the next second (the law gives 2.9). In two fuzz seeds 142 sounds were placed, and the
side agreed with the game's on all 126 that had one. Those seeds' traces are identical with it on, with it
off, and in the build before the audio work.
`tests/spatial_sound_test.cpp` covers the aim and the rendering. **Nobody has listened**, on headphones
or speakers. Not checked: more than a few placed voices at once, by measurement.
## Debug tools

`main`'s kf2debug mod, built in 2026-12-22, off unless `debug.enabled` (`kf/platform/debug_tools.h`: the
one interface for the hotkeys, the agent and the panel). Switches: `invincible`, `infinite_mp`,
`peaceful`, `speed`, `noclip`, `cinematic`, `lock_ratings`. Actions: four bookmarks (kept in
`debug-bookmarks.json` in the user folder), move to a place, snap to the floor, back to where the flight
began, heal, cure, level up by the game's own routine, every field of the character, and the items by the
game's own names and categories. The keys are `main`'s: F3 noclip, Shift+F4 invincible, F5 and F6 keep and
restore bookmark 1, F7 snap, Shift+F8 back (F8 alone is the flash recorder's), V (or the pad's mute button) film mode; in flight Space, Left Ctrl
and Left Shift are up, down and fast (R1, L1, L3 on a pad).

**The panel**, `main`'s KF2 Debug, is on Shift+F2: Cheats, Attributes, Items, Warp (bookmarks, coordinates, the
area), State and Keys. It is for the mouse; the game plays on behind it with the keys and the pad, and only a
number or the search being typed takes the keys (Enter sets it, Escape leaves it as it was). It is moved by its
title. "Debug tools" on the settings window's Interface page turns all of it on and off at once.
`port/src/interface/debug_pages.h` is what each page shows and does, `debug_panel.cpp` the panel around it.
What a control does shows at the foot of the panel, not beside the pointer. `main` warns that items from 112 up
may not be saved; the save holds all 120 counts (`CardSavePayload::game_counters`), so there is no such warning.
What the tools did is also a notice on the screen, but in film mode.

- **One place to act.** `kf_hook_player_updated` runs in `player_update_frame` once the player has moved
  and the view is composed, and before the map counts them into the cells they stand in, so a flight or a
  bookmark leaves those counts balanced. Everything that moves the player or runs a game routine is queued
  for it; `port/game/debug_tools.cpp` is GAME's side (`kf/platform/debug_bridge.h`).
- **Invincible** is a hook on the three HP routines and one on `player_death_begin`, the only way into the
  death, plus HP refilled each update for whatever else lowers it. Flight refuses the death as well.
- **Peaceful** tells `actor_select_best_target` the player is 0x20000 away, past every 16-bit range, so a
  creature picks what it does when nobody is near. Tracking while standing stops too.
- **Inside a slanted wall** the walk (`player_move_horizontal`) looked for a free axis for ever, which a
  flight into one reaches and retail does not. It now leaves the player where they are.
- **Flight** (`kf/platform/noclip.h`) keeps its own position, in units a second. It is held a tile inside the
  80x80 map: on `main` flying out of the map crashed. If something else moves the player (a load, a warp)
  the flight goes on from there.
- **Ratings** (STR and MAG POWER, offense, defense) are the game's to work out, so holding them is a hook at
  the end of `player_recalculate_combat_stats`.

The agent: `debug`, `debugset <switch> <on|off>`, `debugdo <action>`, `stats`, `setstat`, `items`; `key`
takes `shift+`. Checked 2026-12-22, plain and under the sanitizers, driven by keys and commands: a flight
of 7,000 units in a second, up with Space, F5 to F8, film mode's glide and trailing view; poison and
`kill` with and without invincibility; level 1 to 4 with the game's gains; a held rating against a
recalculation; items given by the game's routine; the turn doubled by `speed`. In region 3 a level-1 player
stood 30 s at full HP with `peaceful` and died without it. `tests/noclip_test.cpp`,
`tests/debug_data_test.cpp`. The panel, 2026-12-22: `tests/debug_pages_test.cpp`, and in play by mouse and keys: every
page, numbers typed and stepped, a bookmark, a warp to area 1, dragging, and walking behind it. Not checked: the panel
against `main`'s side by side, a real pad's buttons, and how the cinematic camera looks.

## Enemies flash red when hit

`main`'s HitFlash, 2026-12-22, `gameplay.hit_flash`, off (`kf/platform/hit_flash.h`). The scene's creature
loop reports each slot's HP; a fall in it since the last frame, on a creature awake both times, is a hit,
and for 300 ms of the host clock that creature's light colours (the GTE's colour matrix, set in
`render_world_model`) go toward King's Field's damage red, all of it at the blow. A heal, a creature
waking and a new area do not flash. Only the struck creature's own draw is touched.

Checked 2026-12-22 in region 4 with the agent's `wound` (HP taken off the nearest live creature): 60 ms on,
the struck soldier is red and the ones beside him are not; by 210 ms it had about gone and at 810 ms the
picture's mean is the plain run's; switched off, nothing changes. `tests/hit_flash_test.cpp`. Not checked:
a real sword blow, and whether the red reads well in play.

## Gold without a press

`main`'s GoldLoot, 2026-12-22, `gameplay.gold_pickup`, off (`port/game/gold_pickup.cpp`). At the end of the
player's update every free pile in Interact's reach, whichever way the player faces, goes to the game's
own pickup, so the message and the purse are its own. A chest is still opened by hand; its gold comes as the
lid does. The chest is asked as well as the gold, since a chest disarms its gold only from its own first
update after a load.

Checked 2026-12-22 (the agent's `gold` lists the piles): beside region 0's shut chest nothing is taken; one
Cross opens it and the purse goes 0 to 35, where switched off a second Cross is needed; beside region 2's
loose 75 it is taken facing toward or away, and left lying when off. Not checked: every region's chests.

## Shortcuts: hands, hotkeys and the cross

`main`'s Shortcuts, 2026-12-22, `gameplay.shortcuts`, off. The right hand holds two weapons, the left two attack
spells, and five hotkeys hold an item or a spell each. What a hand has out is always the game's own equipment, and
hotkey 1 is the game's own Select shortcut; the port keeps only the rest (`kf/platform/loadout.h`).

- **Filling the places**: the equipment pages. After the game's Yes, a page asks which place the pick goes in
  (`kf_game_shortcut_assign`, called by three patches in `menu_root.cpp`). A pick for the place that is out runs
  the game's own setter; any other is only kept. Circle changes nothing.
- **The gamepad** (`gameplay.shortcuts_pad`; `kf/platform/pad_layout.h`): D-pad Right and Left swap the weapon and
  the spell, Down and Up step the hotkey, Select uses it. `modern`: R1 swings, L1 casts, Square uses the hotkey.
  `modern_triggers`: R2 swings, L2 casts, R1 is Cross, L1 uses the hotkey. Only a real gamepad's buttons, only in
  the world, and the two modern schemes hold the sticks at twin. SHORTCUTS on the CONTROLS page picks one.
- **The keyboard** (`controls.shortcut_keys`, lists by name; `kf/platform/shortcut_keys.h`): 1 or R the weapon, 2 or
  T the spell, 3 and 4 the hotkey, Backspace uses it; `hotkey1` to `hotkey5` have no key until given one. In the
  world such a key is no pad button's.
- **Using one** lends it to the game's Select shortcut for that one update (`port/game/shortcuts.cpp`), at the start
  of the player's actions, and puts the player's own back after. A weapon swap waits for a swing to end.
- **The cards** (`gameplay.shortcuts_fade`; `port/game/shortcut_cards.cpp`): spell, hotkey and weapon, bottom left
  under the HP panel, in the panel's own frame with its vertices moved, each item its own model. A spell has no
  model, so it shows its element's crystal and its rank by cost. They fade after 4 s without a press, pulse when
  they change, and flash red for a press that did nothing. The console cannot crop to a card or fade a packet, so
  the runtime does both to the packets the cards mark (`runtime/card_packets.h`).
- **Kept** beside each memory card save, in `main`'s own files (`shortcuts_slotN.txt`, `hands_slotN.txt`), and in
  save states. A new game empties them.

One difference from `main`, on purpose: it finds a weapon's guard by comparing the two end fifths, which misses the
guard of the dagger and several swords and draws those point down. Here the broadest place anywhere decides.

Checked 2026-12-22: `tests/shortcuts_test.cpp`. In the game with a virtual gamepad and keys, in each scheme and in
the sanitizer build: swaps, steps, one use a press, the game's own shortcut untouched, a swing holding a swap back,
the triggers, a weapon and hotkeys assigned through the pages, a card save and a save state bringing it all back. Pictures of
all 16 weapons and 16 items, 4:3 and 16:9. Not checked: side by side with `main`, the sounds by ear, assigning a
spell to a hand through the pages, a real gamepad. The fade steps with the game's 15 updates a second.

## Pause in the background

The window losing the focus stops the clock and the sound, unless `gameplay.pause_in_background` (on by
default) is false. The pad and the keys are ignored without the focus either way. Checked 2026-12-22 with the
agent's `focus off`: the game's clock moves 0 ms in 2 s paused and 2,000 ms with the switch off, and play
goes on after `focus on`. Not checked: a real desktop's focus, and that the sound is heard.

## The user folder, and a portable install

One module decides where everything the port writes goes (`kf/platform/user_folder.h`): the settings, the
memory card, the bookmarks and the crash reports. `VERDITE2_DATA` names the folder; else a `portable.txt`
beside the game, or beside the `.AppImage`, puts it in `data/` there; else it is the profile's, as before
(`~/.local/share/KingsField2/SLUS00158`, `%APPDATA%\KingsField2\SLUS00158`). These are `main`'s rules, but
not its profile folder: `main` keeps a `settings.json` of another form in `verdite2/`, and saves made with
this build are already in the other one. A portable run never asks SDL for the profile's folder, since
asking makes it. `--saves` and `--settings` still win for a run.

Checked 2026-12-22: a copy of the game with a `portable.txt` beside it, played to the first area, an option
changed and `crash` sent: `settings.json` and the crash report were in `data/`, and nothing of ours in the
home folder (Mesa keeps its shader cache there). `tests/user_folder_test.cpp` covers the order. Not checked:
Windows with a real profile.

## Choosing the disc

What `main`'s launcher does before the game starts, in the game itself: there is nothing to recompile, so
no separate program. The disc is the one named (`--disc`, a bare path, `KF_DISC`), else the one chosen
before (`disc.image` in `settings.json`), else the player is asked: a message box, then the desktop's file
dialog, until an image opens or they quit (`kf/platform/disc_choice.h`). A disc named for one run is not
remembered, as on `main`.

`disc_open` (`port/src/runtime/runtime.h`) now checks the disc and says what is wrong in the player's
words. SYSTEM.CNF must boot `SLUS_001.58`; King's Field II (`SLUS-00255`) and the Japanese disc get
`main`'s messages; and each file the port reads must end inside the image, so a dump cut short is refused at
once. The Japanese disc used to be let through with a warning at most.

Before a new player is asked for the disc they are asked for the language, as by `main`'s launcher
(`kf/platform/language_choice.h`): English, the Retranslation or Japanese, and for Japanese its disc, which must be
SLPS-00069 or SLPS-91003. It is asked once (`interface.language_asked`) and never of someone whose disc opens;
`KF_SETUP=1` asks again when no disc is named. The boxes are the desktop's (`desktop_dialog.h`), in English only, where
`main`'s launcher also has Portuguese and Spanish. Checked 2026-12-22: `tests/language_choice_test.cpp`, and the game on a
virtual display with a stand-in for `zenity`: quitting, a wrong Japanese disc, the right one, the US disc, a second start
that asks nothing, going back. Not checked: the real boxes, Windows.

The first run's setup comes after both, over the game's window
("The first run's setup").

Checked 2026-12-22: `tests/disc_test.cpp` (images made in the test: each refusal, a damaged directory, the
asking). With no disc and a stand-in for `zenity`: a wrong file, asked again, the right one, the title; the
next start went straight there. The message box was looked at under Xvfb. Not checked: a real desktop's
file dialog.

## Packages

`scripts/package-linux.sh` makes `dist/Verdite2-<version>-x86_64.AppImage` and `scripts/package-windows.sh`
the Windows zip, each in a container (`packaging/`). `packaging/windows/make-installer.ps1` makes the
installer from the zip, with `main`'s installer id. The version is the newest `vMAJOR.MINOR.PATCH` tag
(`scripts/version.sh`), so 0.0.0 here; `--version` adds the commit. `scripts/release.sh` tags and never
pushes; `scripts/prerelease.sh` and `.github/workflows/` publish, and are `main`'s cut to this build.

The owner's rule (2026-12-22): the compiled decomp code may be distributed, and copyrighted game content may not. A
package holds no disc data; the only bytes it shares with the disc are the decomp's own code tables. Publishing a
release is still the owner's step.

`CMAKE_BUILD_PARALLEL_LEVEL` limits the jobs of a package build, for a machine that is in use.

Each package carries the licences of what it links: SDL3, cJSON, volk, VMA, vk-bootstrap, the Vulkan headers,
and on Windows the mingw-w64 runtime. The Vulkan loader and driver are the player's own.

Neither may name the folder it was built from; the build fails if one does.

Checked 2026-12-22: the AppImage with a `portable.txt` beside it, on a Radeon, to an area and a warp, a picture, a
crash report in `data/`; the Windows zip under Wine, to an area and quit. Not run: the installer, the workflows,
`prerelease.sh`, and `release.sh` past its refusal of a bad version.

## The MCP server

`scripts/mcp_server.py` (Python's standard library) gives an MCP host `main`'s tools under the same names: the agent's
`state`, `nearby`, `load`, `warp`, `press` and `kill`. `KF2_MCP_ENDPOINT` is the game's HOST:PORT.

- `nearby [radius]` lists what GAME updates around the player, in `main`'s JSON. `main`'s numbers for area 0 agree (139
  objects).
- `load <slot>` loads a save for a living or a dead player before the next update. The agent answers `pending`, and
  `load` alone says how it went; the MCP tool waits for that.

Checked 2026-12-22 against a running game: each tool, bad arguments, a slot with no save, and no game.

## Settings

`settings.json` in the user folder (beside `card/`), or `--settings FILE`, read at start
(`kf/platform/settings.h`): a missing file, key or a bad value is the default, and each bad value is a
`kf2:` line on stderr. A new option is a field in `Settings` and a row in
`port/src/platform/settings.cpp`'s tables. cJSON is vendored in `third_party/` as Verdite1
has it. The options so far:

```json
{"display": {"resolution_scale": 4, "aspect": "16:9", "frame_rate": 60, "hud_at_edges": false,
             "true_color": true, "dither": false, "downsample": false, "crt": false},
 "graphics": {"mipmaps": true, "anisotropy": 16, "pixel_lighting": true, "ambient_occlusion": "medium",
              "fog": "distance", "perspective": true, "subpixel": true, "depth_buffer": true},
 "gameplay": {"reload_on_death": true, "enemy_turn": 1.0, "enemy_track": true,
              "cursor_memory": false, "npc_dialogue": false, "gear_compare": true,
              "hit_flash": false, "gold_pickup": false, "pause_in_background": true,
              "shortcuts": false, "shortcuts_pad": "original", "shortcuts_labels": "keyboard",
              "shortcuts_fade": true},
 "sound": {"interpolation": "sinc", "reverb": "enhanced", "positional": "headphones", "volume": 1, "muted": false, "game_volume": 1, "movie_volume": 1},
 "controls": {"analog": {"enabled": true, "sticks": "twin", "turn_sensitivity": 1.0,
  "pitch_sensitivity": 1.0, "move_sensitivity": 1.0, "look_deadzone": 0.15, "move_deadzone": 0.15,
  "look_curve": 1.35, "move_curve": 1.0, "invert_turn": false, "invert_pitch": false,
  "look_acceleration": false, "look_acceleration_max": 2.2, "look_acceleration_s": 0.5},
 "mouse": {"look": true, "turn_per_pixel": 1.5, "pitch_per_pixel": 1.5, "invert_pitch": false, "capture_key": "none"},
 "keys": {"cross": ["E", "Mouse Middle"]}, "buttons": {"cross": ["a"]}, "map_key": "M", "gyro_aim": true, "rumble": true,
  "item_turn": true, "shortcut_keys": {"hotkey2": ["F"]}},
 "debug": {"enabled": false, "hotkeys": true, "noclip_speed": 7000, "noclip_fast": 4,
  "noclip_invert_vertical": false, "noclip_invert_strafe": false,
  "noclip_glide_s": 0.35, "noclip_trail_s": 0.25, "speed_multiplier": 2},
 "interface": {"scale": 1.0, "show_fps": false}}
```

**Saving**, 2026-12-22 (`main`'s rules, `docs/SETTINGS.md` there). `settings.h` holds what the game runs
with and what the file says, apart. A page tries values live (`settings_try`) and then keeps them or puts
them back; a key such as F11 changes and saves one option at once (`settings_change`), without saving what a
page is trying. Saving writes the options that differ from the file and nothing else: an option back at its
default loses its key, and keys this build does not know, other options and the order of the file stay
(`settings_file.h`; the layout is cJSON's). The file is read again for each write, written beside itself as
`.tmp` and renamed over. One that is not JSON is kept as `settings.json.broken` first. A write that fails
says so on stderr and leaves the change live and unsaved.

After every change `apply_settings` (`settings_apply.cpp`) hands the options to their features, so a new
feature's `..._set_options` goes there. The renderer remakes its target for a new resolution or aspect
(`renderer_set_target`), and GAME's clipping window reads the margin when it clips. The bindings are made
again when they change. The agent's `option <key> <JSON value>` changes any option live and saves it.

Checked 2026-12-22: `tests/settings_test.cpp` (unknown keys, defaults, a broken file, a folder that cannot be
written, every kind read back). In the first area, 1x at 4:3 changed to 2x at 21:9 live gave the same
picture as a start with those settings, no channel of any pixel more than 24 of 255 apart; the right
stick's turn doubled with its sensitivity; the file held only the changed keys. Not checked: Windows'
rename.

Checked 2026-12-02: with `turn_sensitivity` 2 the right stick turned 1,260 in 0.6 s against the
D-pad's 630, and `"sticks": "both"` was reported and left at twin. Fuzz runs get their own
(absent) settings file.

## The settings page

**PORT SETTINGS** in the game's system menu, in RETURN's place (Circle and Start still close the menu), is
`main`'s settings page (its `SettingsPage`): a page a topic, the title in the header's box ("DISPLAY 1/4"),
rows and values where OPTION has them, all drawn with the game's menu routines. Up and Down move, Left,
Right and Cross change a value going round its steps, L1 and R1 turn the page, Circle and Start leave, with
the menu's own sounds. A row that cannot change now is dark (HUD AT EDGES at 4/3, INVERTED CAMERA with 3D
controls). Changes are live at once; leaving with any asks SAVE CHANGES, DISCARD CHANGES or RETURN.

- **Adding a row** is one entry in `port/src/platform/settings_rows.cpp`: topic, label, steps, their text,
  a getter, a setter and when it is usable, over the `Settings` struct (interface: `settings_rows.h`). The
  file's key is a row in `settings.cpp`, apart, because `main`'s combined rows (GYRO, STICK SENS, MOUSE
  SENS) stand for several keys and most keys have no row. A pair the file set apart shows CUSTOM.
- A topic with no rows is not shown: WORLD is empty today, so there are five pages of `main`'s
  six. `docs/PARITY.md` lists `main`'s rows whose feature is not here.
- GAME's side is `port/game/settings_page.cpp` (loop and drawing, through `settings_page.h`), called from
  `menu_run_root_controller`. The question uses the game's own chooser, `menu_poll_choice_input`.
- MOUSE SENS X1 is this port's default, 1.5 angle units a pixel.
- New here with it: `controls.item_turn_gyro`, and `gameplay.enemy_turn` to x8.

Checked 2026-12-22: `tests/settings_rows_test.cpp` (every label and value fits and is in the menu font, every
default is a step, stepping, wrapping, dark rows). In the game, by pad presses and pictures: all four pages,
a value changed on three of them with nothing written until SAVE CHANGES, then only those three keys;
RETURN back to the page; DISCARD CHANGES leaving the file as it was; Circle closing the menu after. Not
checked: the sounds by ear.

## The settings window

F1 opens `main`'s settings window: Gameplay (save states with it), Video, Audio, Keyboard and mouse, Gamepad, Interface,
with `main`'s order, labels and tooltips. Mouse, keys (arrows or W A S D, Enter, Delete to empty a slot, Q and E for the
pages, Escape) and pad all move about it. Every change is live and saved at once.

- **A setting** is a row in `port/src/interface/settings_options.cpp`, an option table (`verdite/options.h`) over
  `Settings`; its id is its key in `settings.json`, which `tests/settings_options_test.cpp` checks, with its range.
- **The game stands still behind it**, which `main`'s does not: its runs on. When a setting changes the game goes on,
  silent and with no input, for as long as it takes to give the picture that shows it (one update in play, three
  pictures in a menu, a quarter of a second at most: `update_pause` in `host.cpp`). The Video page stands to the right,
  with the picture beside it. What a sound setting does is heard once the window closes.
- **The windows' language** (`interface.language`: `en`, `pt-BR`, `es-419`) covers these windows, the setup, the update
  notice, the map and the notices, and changes at once. The code writes English; `Words` (`words.h`) looks each text up in
  `res/words.txt`, where `{}` stands for what a text holds, and libverdite's `Screen::translate` asks it for every text a
  document sets. The words are `main`'s where it has the text, else written here and read by no native speaker yet. A
  text without words shows in English, and `tests/words_test.cpp` fails for a row, choice or setup page without them.
  The debug panel, the game's own menu pages and the save states' messages are English.
- **The Gamepad page** ends with where the sticks are now, before any deadzone, to set a deadzone by.
- **Controls** are rows of slots, three to a pad button. A slot listens for five seconds (`binding_capture.h`); a
  control given to one button leaves the one it was on. F1, F2, F4, F8 and F11 are the port's and cannot be bound.
- **Save and Load** close the window first, as both need the game to go on.
- **The layer**: RmlUi documents in `port/src/interface/res/`, carried in the binary, drawn by libverdite's
  `verdite/ui.h` as triangles the Vulkan backend puts over the picture. A window is a class (`window.h`) and two
  entries in `windows.cpp`. `interface_notice` puts a line at the top right; save states use it where the game has no
  messages (the title, the movies). Show FPS is drawn there too.
- **The agent**: `ui` says what is open and focused; `ui open|close <window>`, `ui point <x> <y>` (then `click left`),
  `ui type <text>`, `ui snap <path>` for the whole window, which `snap` does not show.

Checked 2026-12-22 in the game, by keys, by pad and by mouse: every page's picture; a key and a trigger rebound, used in
play and in the file; a slot left to give up; every Video row changed over the game's own open menu, which stays drawn;
a state saved and loaded from the rows; the window over the title; scale 1.5. In a real window on a private virtual
Wayland display: mouse look, a left click swinging the sword, a click in the window not reaching the game, fullscreen.
The Windows build under Wine: the window opened, a key rebound and saved. Not checked: a real pad, real Windows.

- **Colours** (`interface.accent`, `interface.background`; `port/src/interface/theme.h`): `main`'s seven accents and
  four backgrounds, after the port's own gold on navy, the default. The style sheet is written in one palette and read
  through the theme, which moves text until it stands out 4.5 to 1. `main`'s free colour pickers are left out.

- **Gamepad** (`controls.gamepad`, on the Gamepad page): Automatic, the first found, or one of those plugged in, kept by
  its model (SDL's GUID), so two of one model are one entry. While the chosen one is unplugged no other plays, as on
  `main`. The list is read as the window opens. Checked 2026-12-22 with two virtual pads (the agent's `plugpad`): only the
  chosen one turned the player, and a change while a button was held let it go. Not checked: real pads.

To do, from `main`'s: a language.

## The first run's setup

Before the first game the setup opens over a black picture, with `main`'s pages and words: a welcome with four
starting points (Modern, Balanced, Original, Custom), then Display, Controls, Presentation, Gameplay, and Turning and
difficulty, then every answer on one page. Nothing changes until Finish, which makes it all as one change; Skip only
marks it seen (`interface.setup_seen`). RUN SETUP, the last row of the menu's DISPLAY page, runs it again.
`KF_SETUP=1` shows it whatever was seen and `KF_SETUP=0` never does; `scripts/drive.py` and `scripts/fuzz.py` set 0.

- `port/src/interface/setup_spec.cpp` is all of its content: the pages, the words, what each choice writes. Every
  value is one of the settings window's options, so a choice only writes ordinary settings. `setup_version` raised
  asks everyone again.
- On a first run with the display never set, Modern, Balanced and Custom start from the monitor: its shape, the most
  lines it holds whole, the rate nearest its own. Original is always 240 lines, 4:3 and 15 pictures a second.
- `libverdite`'s `setup.h` is the walk through it, carried from Verdite1 with one addition, `SetupChoice::suggests`:
  values set with a choice that the player may still change (the enemy turn speed that suits the controls).

Checked 2026-12-22: `tests/setup_spec_test.cpp`; a first run by keys, and by pad in a fullscreen window on a virtual
Wayland display, whose size it took up; then from the game's menu, left with Escape and finished as Original, seen
in the menu's picture at once.

The turning page follows the Gameplay page (`SetupPage::follows`): a style given to that one is given to it too, until
the player changes something on it.

Not as `main`: a re-run left at Custom keeps its own turning unless the Gameplay page is changed; the enemy turn speed for
accelerated turning is x2.25, a step of its row, where `main` writes x2.2; there is no Motion row, as the frame rate is
the one switch for it here; English only.

## Checking a feature

[PARITY.md](PARITY.md) lists `main`'s features and where each stands here. The pieces, 2026-12-22:

- **`scripts/drive.py`** starts the game with no window on its own folder and drives it: `reach_area`,
  `warp`, `command`, `wait_ms`. `smoke.py` uses it, and so can a feature's check. Runs side by side take
  different `--port`s.
- **`inArea`** in the agent's `state` is true only once GAME updates in the area. The player has HP and a place
  before that, in the load screen a save on the card brings up and during the first area's load; a drive that
  took that for play had its warp wait for ever, or its walk end before it began.
- **`snap <path>`** (agent) writes the picture on display as a PPM; `drive.read_picture` reads it.
- **The state trace** (`KF_TRACE`) now covers the player, creatures, map objects, effects, held items,
  script control and the map cells (`port/game/trace.cpp`), with no pointers in it, so a 32-bit and a
  64-bit run compare. `scripts/trace_diff.py` names the first update each region differs at. Left out:
  the object tail and action scratch and the effect payload (unions that can hold pointers), and the
  effect vectors' pad words, which the game copies unset from its stack: that was the only difference
  between two runs of a seed (checked with three seeds, 19,600 updates).
- **`scripts/check.sh`** runs its tests, smoke runs and lint side by side.

## The profiler

`main`'s Shift+P, 2026-12-23 (`kf/platform/profiler.h`; the recording is `verdite/frame_profile.h`, which knows no
game). A frame is one picture shown, from the end of the last present to the end of its own. Each section has its
self time, without what ran inside it, and its time with that; the self times add up to the frame. Work is the frame
less waiting for the GPU and display and less sleeping until the next picture is due.

- **The panel** (`port/src/interface/profiler_panel.h`): the frames of the last 0.5 to 12 s as columns, by kind of
  time, the GPU's below; a red mark over a spike (automatic: work past twice the median and 2 ms, or a number set).
  Point at a column to read its picture, press it to see it alone. The table sorts by its headings. It records while
  it is open, or with "Record while closed". Save CSV writes to `captures/` in the user folder.
- **What is timed**: GAME's update by stage (`kf_hook_stage`, lines in its main loop), the port between updates,
  events, sound mixing, the draw list, the present, the interface. A new section is a line in `ProfileSpot` and its
  row in `profiler.cpp`. The GPU's passes are timestamps read once the frame's fence is through, so timing waits for
  nothing. The thread that batches faces is not seen, and the panel's own drawing is part of "interface".
- **Without the panel**: `KF_PROFILE=1` prints a summary every 5 s, `KF_PROFILE=panel` opens the panel at the start,
  `KF_PROFILE_OUT=<file.csv>` writes every frame, `KF_PROFILE_SPIKE=<ms>`. `scripts/profile_report.py <file.csv>` ranks
  the sections and breaks down the worst frames. The agent has `profile [on|off|clear|save <path>]`.
- **A frame's number** is the same in the CSV, in the panel and in the flash recorder's `pictures.txt`.

## The flash recorder

Holyland's F8, 2026-12-23 (`kf/platform/flash_recorder.h`). The last two seconds of the window are always kept on the
GPU, scaled to at most 540 rows; F8 writes them to `captures/flash_<picture>_<time>/` in the user folder as PNGs, with
`pictures.txt` (each picture's number, the update it shows, how long after it) and `slot0.state`, a save state of the
game just after. `scripts/flash_find.py <folder>` names the pictures that differ from both sides and makes a contact
sheet of them (needs Pillow and numpy).

- **The save state**: `KF_STATES_DIR=<folder> KF_STATE_LOAD=0` starts there. There is none if a menu was open.
- **Memory**: a sixteenth of the GPU's, 64 to 512 MB, at most 128 MB where it shares the system's. Past that the
  pictures are kept smaller, then fewer (`port/src/renderer/picture_ring_size.h`). `KF_FLASH_RECORDER=0` takes none.
- **While it writes**, a few seconds, the ring stands still until the pictures are read back. A second press meanwhile
  is refused.
- **A new window size or frame rate** forgets what was kept; the ring is made again once the size has held for 30
  pictures. Holyland's `--frames` comparison is left out: it needs pictures exactly on an update, which are rare here.
- F8 works over any window. The debug tools' "back to where the flight began" had F8 and is now Shift+F8.
- The agent: `flash`, and `flash state` for the folder and whether it is done.

Checked at 60 and 144 pictures a second: the picture count and its notes agree, the save state starts where the player
stood, and `flash_find.py` found a square painted into one picture and a settings window that had been open.

## The check for a newer release

`main`'s UpdateCheck, 2026-12-22 (`kf/platform/update_check.h`; `interface.update_check`, on). As the game starts, a
thread of its own asks `api.github.com/repos/verdite-project/verdite2/releases/latest`, which leaves out drafts and
prereleases, at most once an hour. It only says what it found: nothing is downloaded.

- **The system's `curl`** asks (`port/src/platform/web_page.h`), rather than a TLS library of our own: Windows 10 and 11
  bring one, and nearly every Linux. Without it the log says so and there is no check. https only, ten seconds, a megabyte.
- **`update.json`** in the user folder keeps the last answer and a skipped version. It stands while GitHub cannot be
  reached. Only a plain tag and a page on `https://github.com/` are taken, from the answer or the file, since the page is
  handed to the browser.
- **The notice** (`update_window.h`) opens once a run, before play and when no other window is open: the download page,
  skip this version, or later. The settings' Interface page has the switch and, with a newer release known, its page.
- A build from no release (0.0.0) never asks. `KF_UPDATE_CHECK=0` turns it off, `=force` asks at once, whatever the build.

Checked with a stand-in `curl` and browser on the `PATH`: the notice by keys, skipped and then quiet, offline with and
without an earlier answer, and quitting during a request (0.2 s); once against GitHub. `tests/update_news_test.cpp`. A test
that opens the page must have no desktop bus: SDL asks the desktop's portal before `xdg-open`. Not checked: Windows.

## The icon

`main`'s CardIcon, 2026-12-22 (`kf/platform/card_icon.h`, `window_icon.h`). The window wears the icon a save shows in the
console's memory card browser, read off the player's disc at each start; the port ships no picture.

- **Where it is:** 16x16 in sixteen colours in `CD/COM/FDAT.T` at `0x14D210`, the palette, then at `0x30` past it three
  frames a row at a time. `GAME.EXE` has the palette again at `0x56DB4`. The archive is searched for that one when the
  usual place does not hold it. The first colour is the background, so clear.
- **The window** gets 16, 32, 48, 64, 128 and 256 pixels, whole multiples, through SDL. That works on Wayland too where the
  desktop has `xdg_toplevel_icon_v1`, which `main`'s window library did not speak.
- **The icon theme** (Linux) gets the same six as `$XDG_DATA_HOME/icons/hicolor/NxN/apps/verdite2.png`, the name the
  AppImage's entry asks for. A file that already shows the same picture is left alone. An entry,
  `applications/verdite2.desktop`, is written only for an AppImage and only when none is known; `main` writes one for a
  checkout too.
- **Windows' shortcuts** (`shortcut_icon_windows.cpp`): Explorer draws a shortcut with its program's icon, and ours has
  none. The icon goes into `icon.ico` in the user folder, and each shortcut to this program on the desktop, in the Start
  menu or pinned to the taskbar is pointed at it, on a thread of its own. One that has it already is not written again.
  `icon.ico` holds 16, 32, 48 and 256 pixels, all uncompressed; `main`'s largest is a PNG.
- `KF_ICON=0`, `1` or `2` picks the frame, `off` none; `KF_ICON_INSTALL=0` keeps it out of the theme and the shortcuts.

Checked: all six sizes are `main`'s pixel for pixel; a second start writes nothing; on a private KWin the window hands over
its icon. `tests/card_icon_test.cpp`. Under Wine: two shortcuts to the game changed, one of them with an accent in its
name, another program's left alone, nothing written by a second start, a read-only one reported. Not checked: a real
taskbar, X11, Windows itself.

## Not yet carried from Verdite2 (`main`)

`docs/PARITY.md` has the whole list.

- **Mods** and the **remaster** tools: not wanted here. `main`'s debug and map mods are built in as features.

## Order

1. Done 2026-12-22: `us-port-native` is on GitHub.
2. Done 2026-12-02: the FDAT area modules are reconstructed in the decomp and linked here, and the
   agent's warp runs all eight.
3. Done 2026-12-02: movie decoding, movie sound (there is no CD-DA), END.EXE runs.
4. Carry Verdite2's features from the list above, one at a time, each as its own commit on this branch,
   starting with the rendering features that the port's renderer can take.
5. Done 2026-12-02: `libverdite/` came over with the agent channel, then the fuzzer and state trace.
