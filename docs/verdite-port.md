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
decomp/        submodule: Voicedrew11/kings-field-2-decomp, branch us-port-native, pinned at a6f65f2; read-only
patches/       Verdite2's edits to the generated game code, one diff per copied directory
               (patches/src/game.patch, ...); patches/BASE names the export they are relative to
port/          platform layer, renderer, audio, the PlayStation library runtime, the library headers:
               ours, edited in place
cmake/         program_unit.cpp.in, the wrapper that compiles one original unit
scripts/       run-linux.sh
tools/         patches.py: apply and save the patches
```

- **The generated game code is not in this repo.** The four original programs (`src/{psx,open,game,end,lib}`
  and `include/kf/{game,open,end,lib}` in the decomp) come from `decomp/`. Configure exports them from the
  commit in `patches/BASE` (`3c29a37`, the decomp's generated export, before the port's edits), applies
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
- **The patches** (13 files, 37 insertions, 17 deletions, all the decomp's `Port:` edits to generated
  files, per its `docs/port-notes.md`): `src/game/{actor_runtime,effect_magic_impact,floor_item_find_free,main,map_object_pool,memory_arena,resource_startup}.cpp`,
  `src/open/{main,movie}.cpp`, `include/kf/game/{card,cd,menu}.h`, `include/kf/lib/overlay.h`.
- **Configure refuses a dirty `decomp/`** (checked 2026-12-01 by editing `decomp/README.md`).
- **Not carried from the decomp**: its wasm build and launcher package, and the decomp's `port-notes.md`
  is read in place rather than copied. `tools/patches.py upgrade` is also not carried: moving the pin
  means changing `patches/BASE` and redoing the patches by hand.
- **libverdite is not carried.** Verdite1's `libverdite/` names Verdite1 directly (its `places.h`,
  `content_ids.h`, `pickup_feed.h` and mods read King's Field 1 structures) and needs RmlUi, FreeType,
  libchdr and Lua vendored, none of which this first step builds. It comes over when the first Verdite2
  feature needs a piece of it, with the KF1-specific parts left behind.
- **No `third_party/`**: SDL3 and GLESv2 come from the nix shell.

## Remotes

| where | remote | repo | role |
|---|---|---|---|
| this repo | `origin` | Voicedrew11/verdite2 | `main` (RecompOne, shipping) and `decomp` (this branch, orphan, not pushed) |
| `decomp/` | `origin` | Voicedrew11/kings-field-2-decomp | the decomp's fork; branch `us-port-native` |

**The pin needs `us-port-native` pushed first.** The submodule is pinned at `a6f65f2`, which is
local-only until `us-port-native` goes to GitHub. A fresh clone of this branch fails on
`git submodule update --init decomp` until then. `.gitmodules` already names the GitHub URL and branch.
The base `3c29a37` is an ancestor of the pin, so the same push covers it.

## Build and run (Linux)

```bash
git submodule update --init decomp
nix develop -c cmake --preset linux
nix develop -c cmake --build --preset linux
scripts/run-linux.sh --disc "/path/to/King's Field (USA).cue"
```

The binary is `build/linux/verdite2` and is i686 (the decomp's sources assume 32-bit pointers and
longs). `scripts/run-linux.sh` adds the host's 32-bit Mesa EGL vendor files and `/usr/lib` to the
loader path, which nix's libglvnd needs on Fedora. Options: `--disc IMAGE.cue|bin|iso`, `--saves DIR`
(the memory card files), `KF_DISC` in place of `--disc`.

The sanitizer build: `nix develop -c cmake --preset sanitize`, then the same run with
`build/sanitize/verdite2` (the script runs the `linux` build only).

Headless diagnostics, from the decomp's `port-notes.md`: `KF_CAPTURE=DIR` writes every
`KF_CAPTURE_INTERVAL`-th presented frame (default 60) as a PPM; `KF_PAD_SCRIPT="TICK:MASK,..."` holds
pad masks by 60 Hz host tick (Cross is `40`, Start is `800`); `SDL_VIDEO_DRIVER=offscreen` runs with no
window. `KF_WATCHDOG=SECONDS` prints the stack when a stall is hit.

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

Not reached: the FDAT region code modules (the decomp's no-op callback table is used, so no enemies or
scripted events), movie decoding (`DecDCTvlc` is not implemented, so the intro movies are black), CD-DA
audio (serial), END.EXE (linked, not run), and memory card writes.

## Not yet carried from Verdite2 (`main`)

Read from `main`'s `README.md` and `NOTES.md`. Each needs its own design against the decomp, not a
port of the RecompOne patch.

- **Rendering**: widescreen (16:9, 16:10, 21:9) with changed culling, perspective-correct textures and
  the corrected vertex wobble, anisotropic filtering, ambient occlusion, the Z-buffer, 24-bit colour,
  per-pixel lighting, fancy water, reflections, smooth fog, UI scaling. These are RecompOne patches on
  `main` (`GPU_RENDERER.md`, `RENDERING.md`); here each needs a design against the port's renderer.
- **Frame rate and timing**: 60+ fps, consistent game speed, frame pacing and smoothing.
- **Audio**: enhanced audio quality, positional audio.
- **Input**: keyboard and mouse, the twin-stick FPS controls, analog tuning, gyro.
- **Gameplay**: automatic save reload after death, the gear comparison on the equip and buy prompts,
  NPC dialogue, area warp and map keys (`main`'s `NpcDialogue`, `AreaWarp`, `MapKey` patches).
- **Mods**: `main`'s mod support (`patches/` as C# hooks, `mods/`, `packaging/`). Not carried.
- **Tools and launcher**: the agent beacon and command server, the fuzzer, the crash dumps, the
  Verdite2.Launcher, the MCP server (`mcp/`), packaging and releases (`docs/PACKAGING.md`).
- **Text**: Japanese text and the retranslation (`docs/JAPANESE.md`, `patches/japanese`, `patches/text`).
- **Remaster**: the authoring tools (`docs/REMASTER.md`).

## Order

1. Push `us-port-native` to GitHub, so that a fresh clone of this branch can fetch the pin.
2. Reconstruct the FDAT area modules in the decomp (its `port-notes.md`, "Region code modules"): without
   them, areas have no enemies or events. This is decomp work, done in `decomp/`'s branch and pinned here.
3. Movie decoding and CD-DA audio, then END.EXE.
4. Carry Verdite2's features from the list above, one at a time, each as its own commit on this branch,
   starting with the rendering features that the port's renderer can take.
5. Decide whether `libverdite/` comes over for the agent channel and the settings menu, once a feature
   needs it.
