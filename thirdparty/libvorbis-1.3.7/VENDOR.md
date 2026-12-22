# libvorbis 1.3.7 (vendored)

The IDE projects' Normal configuration (`ide/README.md`, #4835) links Ogg Vorbis as static libraries of the solution, `libogg` and `libvorbis`, for Win32 and x64: the game's own Ogg Vorbis (the 1.0.1 win32 SDK's `vorbisfile.lib`, in `deps/`) is a 32-bit import library of `vorbisFile.dll`. AEVorbisDecoder.cpp calls seven of `vorbisfile`'s functions (`ov_open_callbacks`, `ov_read`, `ov_info`, `ov_clear`, `ov_time_seek`, `ov_time_tell`, `ov_time_total`), which 1.3.7 has as 1.0.1 had them. Nothing of it is in the matching builds, and the Linux port takes its system's libvorbis instead. See `docs/third-party.md`.

- **Upstream:** <https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz> (Xiph's release of 4 July 2020), sha256 `0e982409a9c3fc82ee06e08205b1355e5c6aa4c36bca58146ef399621b0ce5ab`, as Xiph's `SHA256SUMS` gives it.
- **Our changes** (in `lib/`; the headers in `include/` and every other file are byte for byte upstream's):
  - `block.c`, `codebook.c`, `floor0.c`, `floor1.c`, `info.c`, `mapping0.c`, `mdct.c`, `mdct.h`, `res0.c`, `sharedbook.c`, `synthesis.c`, `vorbisfile.c`: a refused allocation while a stream is opened, read or repositioned gives an error and frees what was taken. Upstream writes to the refused block. Allocations only the encoder makes are as upstream has them.
  - `info.c`, with `PLATFORM_3DS` only: the lengths in a comment header are checked, and its text is not kept. The vendor string is empty and there are no comments.
  - `vorbisfile.c`, with `PLATFORM_3DS` only: the pages of a comment header that outgrows its first page, usually an embedded picture, are not collected in memory.
- **Taken:** the decoder: the 20 sources of upstream's `libvorbis` project but `vorbisenc.c`, with `vorbisfile.c` (its `libvorbisfile`), the 24 headers they include (`lib/*.h`, `include/vorbis/codec.h`, `vorbisfile.h`) and `COPYING` (the licence). `lib/lookup.c` is compiled on its own, as upstream's projects do (`lsp.c` includes it only with `FLOAT_LOOKUP` or `INT_LOOKUP`, which it undefines).
- **Left out:** the encoder (`lib/vorbisenc.c`, `include/vorbis/vorbisenc.h`, and the `lib/modes/` and `lib/books/` tables only it includes), the tools in `lib/` (`barkmel.c`, `psytune.c`, `tone.c`), the build systems (`configure`, `Makefile*`, `CMakeLists.txt`, `win32/`, `macosx/`), the examples, the documentation and the tests.
- **Licence:** BSD-3-Clause (`COPYING`).

`tools/vendor-thirdparty.py` re-creates this directory from the tarball and diffs it.
