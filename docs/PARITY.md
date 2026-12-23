# Parity with main

What `main` has at `1a03aa0` (2026-12-22) and where this branch stands. The target is the same
features, defaults and behaviour; enhanced graphics are not matched pixel for pixel. A row is **in**
once it works here and its check has passed; the write-up is in [verdite-port.md](verdite-port.md).
Defaults are `main`'s, from `patches/PortSettings.cs`.

## Left out on purpose

| what | why |
|---|---|
| the remaster editor and packs (`patches/remaster`) | dropped by the owner, 2026-12-22 |
| the mod system (C# mods, `ModCompiler`) | no mod system here, by the owner, 2026-12-22; `main`'s own two mods are built in as features |
| crash and race guards the recompilation needs (`StreamGuard`, `DiscRace`, `WallGuard`, `PrimBuffer`) | each is checked against this build's own code; a real defect is a fix in `patches/` |
| `PolyAssembler*`, `ModelWalk`, `TileWalk`, `PacketMatch`, `Pgxp`, `MoPose`, `RetainedMap/Models`, `GpuWorld` | ways round the emulated GPU; here the renderer is given the real vertices |

## Foundation

| feature | status | check |
|---|---|---|
| recorded inputs replay to an identical state (player, creatures, objects, effects, events, map) | in | `scripts/fuzz.py --check-determinism`, `scripts/trace_diff.py` |
| 64-bit build | in, the default | `verdite-port.md`, "64-bit and 32-bit": same traces, same pictures, same save files |
| settings saved: only what changed, defaults leave no key, unknown keys stay, written whole; applied live | in | `tests/settings_test.cpp`; a live change's picture against a start's |
| Vulkan renderer (from Verdite1) | done | pictures and state trace against the OpenGL ES renderer's; Vulkan tests on the GPU and llvmpipe |
| Windows build | in; built and played under Wine, not on Windows | `verdite-port.md`, "Windows" |

## Display

| main's setting | default | status |
|---|---|---|
| Display mode: windowed, fullscreen, borderless; F11 | fullscreen | in |
| Resolution 240P to 1920P | 960P (x4) | in |
| Screen filter: downsample, CRT | off | in; the CRT is Lottes' shader as Verdite1 has it; not seen in a real window |
| Aspect 4/3, 16/10, 16/9, 21/9 | 16/9 | in |
| HUD at edges | off | in |
| Frame rate: original, 30 to 360, uncapped | 60 | in |
| Smooth motion (view, objects, animation, fluids, menus, loading figure, flames, compass, gauges) | on | in (the row above). Flames, menus and the loading figure keep the game's own clock at every rate |
| UI scale | 1 | in, on the settings window's Interface page (`interface.scale`) |

## Graphics

| main's setting | default | status |
|---|---|---|
| Mipmaps; anisotropic filtering to 16x | on; 16x | in; samples need the mipmaps |
| Per-pixel lighting | on | in |
| Ambient occlusion: low, medium, high | on, medium | in |
| No dither; 24-bit colour | on; on | in |
| Perspective-correct textures | on | in |
| Sub-pixel vertices | on | in |
| Z-buffer, with see-through surfaces after solid ones | on | in; needs perspective |
| Render distance | original | in; also draws the cells a wide picture shows at its sides |
| Enhancement distance | everywhere | in, settings.json only (`graphics.enhancement_distance`); does not fade in over the tile before it as `main`'s does |
| Fog: corners, pixel depth, distance; even fog | distance | in; with light per pixel off, colours at the corners are not blended between tiles |
| Water waves (swell and ripples) | on | in, ripples on level water only |
| Murky water, planar reflections | off, on | in; both at `main`'s judged strengths, without its sliders; with the waves off the reflection is not bent |
| Projectile lights | on | in, on the settings window as on `main`; needs light per pixel, as on `main`; also seen in the water; the weapon in the hand is not lit |

## Gameplay

| main's setting | default | status |
|---|---|---|
| Reload on death | on | in |
| Compare gear | on | in, with `main`'s two layouts; the trading and made-to-order pages are not checked |
| Cursor memory | off | in |
| NPC dialogue | off | in |
| Enemy turn speed, tracking while standing | original | in, to x8 |
| Enemies flash when hit | off | in |
| Gold picked up without a press | off | in |
| Pause in the background | on | in |
| Message fade length | x1 | in, on the settings window as on `main` |
| Save states: F2, F4, ten slots, history | on | in, on the settings window's Gameplay page as `main`'s; files are not compressed; a state of an older layout is refused, not upgraded |
| Shortcuts: hands, hotkeys, the cross on the HUD | off | in, with `main`'s files, schemes and keys; every blade is drawn guard down, which `main` misses for some |
| Menus and messages draw the world live | on | in: a kept picture at full size, drawn again when a setting changes; the dimming behind a message is the game's own |

## Controls

| main's setting | default | status |
|---|---|---|
| 2D, 2D with acceleration, 3D | 2D | in; "2D with acceleration" is `controls.analog.look_acceleration` |
| Inverted camera; stick and mouse sensitivity | off; x1 | in |
| Stick turns at once; its ease, dead stop, either stick off, four inverts | on; the rest off | in, on the Gamepad page, with `main`'s live readout of the sticks |
| Capture key: lets the pointer go in play and takes it back | none | in, `main`'s seven choices |
| Keyboard and mouse layout: W A S D, Space attacks, F uses, Q casts, Tab and Escape the menu | | in since 2026-12-22; before that a layout of its own, in which a left click did not attack |
| Gyro: held item, drawn bow | on | in |
| Rumble; HD rumble | on; on | in; HD not felt on a real pad |
| Item turned by hand on pickup and in the preview | on | in |
| Menu pointer: pointing at a row, clicks, the wheel | on | in |
| Rebinding from a page | | in, the settings window's, where the gamepad is chosen too |
| Map key | M | in |

## Sound

| main's setting | default | status |
|---|---|---|
| Positional audio: original, speakers, headphones | headphones | in; nobody has listened. Save states carry the placed voices, as `main`'s do |
| Reverb: original, enhanced | enhanced | in; nobody has listened |
| Voice interpolation: gaussian, cubic, sinc; the movies' sound resampled the same way | sinc | in; nobody has listened |
| Master volume | 1 | in |
| Mute; separate volumes for the game and the movies | off; 1 | in |

## Menus, text, language

| feature | status |
|---|---|
| The port's settings in the game's own menu (six pages) | in, the five pages that have rows: `main`'s rows, values, buttons and question |
| The settings window | in, F1 (`verdite-port.md`, "The settings window"); the game stands still behind it, which `main`'s does not. `main`'s colour presets, without its free colour pickers. |
| Show FPS | in, off |
| The windows' language: English, Brazilian Portuguese, Latin American Spanish | in, English by default, on the Interface page; the whole window and the setup, where `main` has the setup and part of its pages. `main`'s framework menus also in Japanese, Chinese and French: not carried, the port has none of those menus |
| First-run setup with its tiers | in ("The first run's setup" in the port doc says what differs) |
| Fonts: classic, modern (menus, signs, dialogue, HUD messages) | in, modern by default, with `main`'s finer switches ("The text's fonts" in the port doc), and its button that rebuilds them from the disc's letters |
| Languages: English, Retranslation, Japanese | in, English by default; Japanese from the player's own disc, at the next start ("Japanese" in the port doc). The Retranslation's workbook can be imported, and setup asks for the language and the Japanese disc |

## main's own mods, as features

| feature | default | status |
|---|---|---|
| Map: full map, minimap, fog of war, save points | off | in ("The map of the area" in the port doc); `main`'s creature and object markers with `KF_MAP_MARKERS=1`, a test switch there too |
| Frame profiler (Shift+P), `KF2_PROFILE*` | off | in as `KF_PROFILE*` ("The profiler" in the port doc). Not carried: function probes and the GC and JIT rows, which belong to the recompiled code and .NET, and the table's filter |
| Debug: character, items, warp, noclip, invincibility | off | in, with the panel on Shift+F2 ("Debug tools" in the port doc) |

## Around the game

| feature | status |
|---|---|
| Launcher | in, inside the game: it asks for the disc, checks it and remembers it; it asks a new player for the language too; the check for a newer release; the icon off the disc, on Windows shortcuts too |
| Packages: Linux, Windows; the release scripts | in: both were built from this branch and played, the Windows zip under Wine without a window; the installer and the workflows have never been run (`verdite-port.md`, "Packages") |
| Portable install (`portable.txt`) | in |
| MCP server over the command channel | in (`scripts/mcp_server.py`), all of `main`'s tools |
| Disc images: `.cue`/`.bin`, `.iso`, `.chd` | in; every compression chdman offers, `main` all but zstd |

## Only a person can judge

Real pads (gyro direction, rumble's feel), sound by ear, NVIDIA cards, and whether an enhanced
picture looks right.
