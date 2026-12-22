# AGENTS.md

**Writing C++?** Follow `docs/cpp-reference.md` (the good/bad rules, and its "Before finishing"
list before calling it done) and `docs/code-style.md` (how this repo's modules look). Both are for
our code (`port/`); patches to the decomp's game code follow the decomp's style.

Branch `decomp` of Verdite2: King's Field (US, `SLUS-00158`) as native C/C++ from the King's Field
II decompilation (`decomp/`, its `us-port-native` branch), with Verdite2's features to be carried
over later. It shares nothing with `main` (the RecompOne recompilation); `main`'s AGENTS.md,
NOTES.md and its switches do not apply here.

Read `docs/verdite-port.md` first: the direction, the layout, build and run, what works and the
order of the next steps. Then `decomp/docs/port-notes.md` (the decomp's own notes on its port).

## The decomp is read-only

- Never edit `decomp/` (the submodule, pinned at a commit on `us-port-native`) or anything under
  `build/<preset>/decomp_src/` (the patched copy that is compiled; compiler errors point into it).
  Configure fails if `decomp/` has local changes.
- The generated game code (`src/{psx,open,game,end,lib}` and `include/kf/{game,open,end,lib}`) is
  not in this repo. Configure exports it from the commit in `patches/BASE` (the decomp's generated
  export, before the port's edits), applies `patches/`, and compiles the result.
- Change game code only through the patches: `python3 tools/patches.py apply`, edit
  `work/src/...` or `work/include/...`, then `python3 tools/patches.py save`, and commit
  `patches/`. The same path below `work/` is the file to edit. `apply` then `save` with no edits
  changes nothing.
- Never hand-edit the `.patch` files; `patches.py save` writes them.
- `tools/patches.py` has no `upgrade` yet. Moving the decomp's pin means changing `patches/BASE`
  as well, and redoing the patches by hand.
- `port/` is ordinary source, edited in place: the platform layer, renderer, audio, the
  transitional PlayStation library runtime (`port/src/runtime`), and the library headers
  (`port/include/kf/psx`, `port/include/psx-sdk`).
- Nothing goes upstream to the decomp's authors: no pull requests, no issues. A fix to the
  reconstruction is a patch here.

## Code quality

- Write new C++ by `docs/code-style.md`; patches to game code follow the decomp's style.
- `scripts/check.sh --disc "<image>.cue"` (or `KF_DISC`) runs the checks: the `linux` build, the
  tests, `scripts/lint.py` (clang-tidy on our code and the patches' lines), `scripts/smoke.py` (boot,
  walk, warp, quit), then the `sanitize` build (ASan and UBSan) with its tests and smoke run.
  `--quick` skips the sanitizer half. Without a disc the smoke runs are skipped: say so when a
  change was not checked this way.
- The port layer is compiled with `-Wall -Wextra -Werror`. Keep it warning-free.

## Build and run

- `git submodule update --init decomp` after cloning.
- Build: `nix develop -c cmake --preset linux && nix develop -c cmake --build --preset linux`.
  The sanitizer build is `--preset sanitize`. Both are 64-bit; the 32-bit reference build is
  `nix develop .#ilp32 -c cmake --preset linux32` (see "64-bit and 32-bit" in the port doc).
- Windows: `scripts/build-windows.sh` cross-compiles in a container ("Windows" in the port doc).
- Run: `scripts/run-linux.sh --disc "<image>.cue"` (the script puts the host's Vulkan driver on
  the path). `--saves DIR` keeps the memory card files elsewhere.
- Never commit disc data or extracted game files (`disc/`, `*.bin`, `*.cue`, `*.iso`, `*.chd`,
  saves). The `.gitignore` covers them; check `git status` before a commit.
- Commit messages: an imperative subject under 72 characters, a blank line, then a short body with
  the finding and the consequence.
