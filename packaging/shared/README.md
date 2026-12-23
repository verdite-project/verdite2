# Packaging assets

`verdite2.desktop` is the entry the AppImage carries; `package.env` one level up names the port to
the package scripts.

There is no mark here, on purpose. On `main` the port's icon is the game's own memory-card icon,
read off the player's disc, which a release cannot carry. So the program has no icon resource and
the AppImage gets a transparent square (appimagetool refuses an AppDir without an icon). This port
reads it off the disc as the game starts ("The icon" in `docs/verdite-port.md`), and on Linux puts it
in the player's icon theme under the name the entry asks for, `verdite2`.
