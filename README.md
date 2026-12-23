# Verdite2

A PC port of King's Field (US, `SLUS-00158`), built on the King's Field II
decompilation. This branch (`decomp`) is in development: it builds and boots
from your own disc, and it does not yet carry the features of the
RecompOne-based `main` branch.

You need your own copy of the North American disc (`.cue` with its `.bin`, or
`.iso` or `.chd`). No game data is in this repository.

```sh
git submodule update --init decomp
nix develop -c cmake --preset linux
nix develop -c cmake --build --preset linux
scripts/run-linux.sh --disc "/path/to/King's Field (USA).cue"
```

Without `--disc` the game asks for the image and remembers it.

| | keyboard and mouse | gamepad |
|---|---|---|
| Walk, strafe | W A S D | left stick |
| Turn and look | mouse (the arrows walk and turn) | right stick |
| Attack | left button or Space | X |
| Cast | right button or Q | Y |
| Use, open, confirm | middle button or F | A |
| Menu, back | Tab or Escape | B |
| Settings, with the controls to change | F1 | |
| Save and load a state | F2, F4 | |
| Full screen | F11 | |
| Write out the last two seconds of pictures, to look at something that flashed by | F8 | |
| Frame profiler | Shift+P | |

See [AGENTS.md](AGENTS.md) for the layout and [docs/verdite-port.md](docs/verdite-port.md)
for what works, what does not, and what comes next.

Built on the [King's Field II decompilation](https://github.com/Voicedrew11/kings-field-2-decomp).
The Retranslation, an optional new English text, is by
[PerdueEgg](https://github.com/PerdueEgg/verdite2-mods).
Licensed under the [MIT License](LICENSE). The decomp is CC0; King's Field is the
property of FromSoftware.
