# tools/

Every tool is run from the repository's root as `python3 tools/<name>`. Only the first group is needed to build the
game: the rest are for working on the code and for the project's upkeep.

`tools/check-build-tools.py` checks that every file here is in one group below, and that no tool of "The build" imports
or runs a tool outside it (`--list` prints that group), so the build keeps needing only these. Run it after adding a
tool, or an import or a run between tools.

## The build

What `windows.py` (the Windows exes) and the ports' CMake (`port/linux/CMakeLists.txt`, Linux and macOS) run, and
everything those import or run in turn. Besides these the Windows builds need Python 3.8 or later and Visual Studio
(2019 or later, its C++ workload and a Windows 10/11 SDK).

| Tool | What it does |
|---|---|
| `windows.py` | The Windows exes, x86 and x64: ide/vs2025's Normal units compiled by MSVC's cl and linked by link with the Windows SDK, the renderers and the resources, into `build/windows-<arch>/gta_sa.exe` with its PDB, symbols file and DLLs ([ide/README.md](../ide/README.md)) |
| `windows_libs.py` | The Windows builds' prebuilt libraries (D3DX, OpenAL Soft, FFmpeg), downloaded from their publishers and checked against their sha256s into `build/windows-libs/`; the IDE build reads them there too |
| `windowsrender.py` | Writes the Windows renderers' committed sources (port/windows/renderer: the names both renderer sets define, made each set's own by `render_set_names.h`; the MASM dispatcher; the GL and Vulkan loaders) from `render-sets.txt` and the committed headers; `--check` is CI's (#4688, #4724). Nothing runs it at build time |
| `vkspirv.py` | The Vulkan renderer's committed SPIR-V table for the Windows exes (`port/windows/renderer/vk_spirv_table.cpp`), compiled on the host with glslc for every shader flag set the port can ask for (`reachable()`, #4728) and those `port/windows/renderer/vulkan-shaders.txt` adds (`--merge`, `--check`) |
| `project.py` | Reads the Visual Studio projects, `ide/vs2025/*.vcxproj`: every unit and its settings (`--units`) |
| `libsource.py` | zlib, libpng and libjpeg from their releases in `thirdparty/`; writes the patched copies in `thirdparty/prepared/` (`--check`) |
| `linksymbols.py` | Each build's symbols file next to its exe, `address name` lines from its own map or ELF (`build/windows-*/gta_sa.symbols.txt`, the Linux port's `gta_sa.symbols.txt`) (#4750) |

## Working on the code

| Tool | What it does |
|---|---|
| `check-build-tools.py` | Checks this file's groups (above) |
| `playtest.py` | Plays a Windows build under wine with scripted keys (`tools/playtest/`: the default script and the ALSA settings) |
| `cheat-keys.py` | Writes `src/Game/Control/CheatKeys.h` |
| `model-ids.py` | Writes `src/Game/Core/ModelIds.h` from the game's data files |
| `vendor-thirdparty.py` | Re-creates a library of `thirdparty/` from its release, or diffs it |
| `bare-literals.py` | Counts the bare numeric literals left in `src/` by #4452's categories, per directory or file (`--per-file`, `--list`), for its named constants |

## The project's upkeep

| Tool | What it does |
|---|---|
| `build-scm.py` | The game's scripts from source (#5055): builds `scm/compiler` (sa_script_compiler's Linux command line) and compiles `scm/sources` (sa_scm_sources) into `build/scm/main.scm` and `script.img`; `--check` holds the base (`scm/base-commit`) to the 1.0 files |
| `data-files.py` | The game's text data files with their fixes: `--check` holds `datafiles/sources`' base (sa_data_files, `datafiles/base-commit`, tag `pc-1.0`) to PC 1.0's files (its `originals.sha256`), `--stage DIR` copies the fixed files at their game paths for the releases, `--fixes` lists the fixes; the texts' base (`datafiles/text-base-commit`, tag `pc-1.0-text`) has to compile to PC 1.0's `.gxt` files, and `--stage` compiles the texts into `text/` |
| `pad-glyphs.py` | The pads' button glyphs (#5634), drawn from shapes and a stroke font of its own: `--txd` writes them as `assets/models/padbtns.txd`, which the releases ship (one texture per pad family), `--sheets` and `--mock` the review images; also the PS2 menu style's controller diagrams (#5680, one per pad kind, in the same file; `--diagram-mock`); needs Pillow |
| `missing-textures.py` | The models in a game folder whose materials name a texture their TXD (and its `txdp` parents, or vehicle.txd for vehicles and upgrades) doesn't have, which the game draws untextured, as a Markdown table with where each name is if anywhere (#5731) |
| `gxt.py` | The game's GXT texts: `decompile` a PC `.gxt` into one UTF-8 source per table, `compile` / `build` them back (byte for byte for PC 1.0's), `hash` a key's name; written from `src/Game/Text` |
| `test_gxt.py` | `gxt.py`'s tests (`python3 -m unittest discover -s tools -p test_gxt.py`; the real files' round trip only with `deps/game/text`) |
| `release-notes.py` | A release's notes from git's history and `gh`: the fixes, the script fixes (`scm/sources`' commits after its base), the data fixes (`datafiles/sources`' after its base), the ports' changes, the build's and tools' since the previous tag, each with its pull request |
