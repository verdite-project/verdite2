# libchdr

[libchdr](https://github.com/rtissera/libchdr) at commit `07a7dad23378b001f4ab174ef51bd6553f883edd`, copied as it is.
BSD 3-clause: see `LICENSE.txt`. `include/dr_libs/dr_flac.h` (David Reid) is in the public domain or MIT No Attribution.

It reads `.chd` disc images (`port/src/platform/chd_source.cpp`). Built by `cmake/libchdr.cmake`.

Kept: `src/`, `include/`, and of its `deps/` only what reading needs:

- `deps/lzma`: the LZMA SDK 24.05 (public domain), its decoder and the encoder's settings, which name a decoder's.
- `deps/zlib`: zlib 1.3.1 (zlib licence), inflating only.
- `deps/zstd`: Zstandard 1.5.6 (BSD), `common` and `decompress`, without threads or assembly.

Left out: its build systems, tests and tools. To update: copy the same files from a newer commit, change the versions
above and open a `.chd` disc.
