# libverdite

The game-agnostic C++ library the Verdite ports share. Its home is Verdite1's `libverdite/`
(`../verdite1-decomp`); files are carried from there unchanged when a Verdite2 feature needs them,
and changes go there first. Nothing here includes a `kf/` or decomp header.

Carried so far: the agent channel (`agent.h`, `src/agent.cpp`, `tests/agent.cpp`), from
verdite1-decomp `b37783de`.

The interface, from verdite1-decomp `1e5226e0`: RmlUi documents and canvases recorded as triangles
(`ui.h`, `ui_canvas.h`, `ui_sdl.h`, `rml_text.h`), keys and mouse buttons as pictures (`ui_keycaps.h`,
lettered in Barlow, `third_party/barlow`), a menu of tabs and rows (`menu_model.h`), the settings as a
table (`options.h`, `option_menu.h`) and the first run's setup (`setup.h`), with their
tests. Changed here: a list's choices have ids, so a page can scroll to one; a row's `describe` that gives
nothing leaves the usual text; `SetupChoice::suggests`. `ui_frame.h` came earlier, with the renderer.

`res/fonts/`: Cabin (SIL OFL 1.1, `Cabin-OFL.txt`) and Kenney's pad glyphs (CC0,
`CC0-Kenney-Input-Prompts.txt`). RmlUi (MIT) and FreeType (FTL) are in `third_party/`, each with its
licence and an `UPSTREAM.md`.
