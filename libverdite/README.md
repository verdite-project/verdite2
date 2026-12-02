# libverdite

The game-agnostic C++ library the Verdite ports share. Its home is Verdite1's `libverdite/`
(`../verdite1-decomp`); files are carried from there unchanged when a Verdite2 feature needs them,
and changes go there first. Nothing here includes a `kf/` or decomp header.

Carried so far: the agent channel (`agent.h`, `src/agent.cpp`, `tests/agent.cpp`), from
verdite1-decomp `b37783de`.
