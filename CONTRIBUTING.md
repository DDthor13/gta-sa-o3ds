# Contributing

sa_modern is *Grand Theft Auto: San Andreas* 1.0 for PC as a modern game on Windows (x86 and x64), Linux and macOS,
built from the decompiled source. Anyone, person or AI agent, can contribute: fixes of PC's own bugs, the ports, the
renderers, the scripts ([README](README.md#the-scripts-mainscm-and-scriptimg)), the data files
([README](README.md#the-data-files)) and the tools. A bug in the game's data (an `.ide` flag, an `.ipl` placement,
`handling.cfg`) is fixed in [sa_data_files](https://github.com/Almamu/sa_data_files), one pull request per fix, not in
the game's code.

**Matching work goes elsewhere.** Making a function byte-match the original, FAKEMATCH cleanup and the matching
build's tools are [gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching)'s, this repository's
upstream. Its changes reach sa_modern as merges ([below](#upstream-merges)).

## Rules

- **Sources.** Code and data may only be copied from the Android decompilation and its migrated IDA database.
  SilentPatch for GTA San Andreas (MIT, by Silent) may be used for fixes of PC's own bugs: translate it into plain
  source (no hooking, no byte patching), check the cause in our own `src/`, and credit it with a `// Fix from
  SilentPatch (MIT, by Silent): <what>` comment at the fix and "from SilentPatch" in the pull request. Don't look at
  other GTA decompilations or reimplementations.
- **PC's behaviour and visuals.** The ports keep PC's code and look: Android's renderer and audio are taken where the
  platform needs them, never its visual changes (docs/linux-port.md lists them). Prefer PC's own code over a thin
  platform layer.
- **Fixes are plain code.** There's no `GTA_FIXES` or `GTA_PORT` switch any more: a fix replaces PC's code, with a
  comment at it saying what PC did and why it changed. Platform code goes behind its platform's define
  (`PLATFORM_LINUX`, `_WIN64`, `__APPLE__`...), not a project-wide switch.
- **Times go through CTimer's helpers.** A comparison of a time with a clock (`HasPassed`, `HasReached`, `IsAhead`,
  `GetTimeSince`) or a step of the clock (`IsNewStep`, `GetStepsElapsed`) uses the helpers in `Timer.h`, which stay
  right across the clock's 32-bit wrap, with any sentinel tested at the call: [docs/timers.md](docs/timers.md), which
  also says how to test one.
- **Every platform builds.** A change must build on Windows x86 and x64, Linux and macOS; the `gates` check
  (`verify.yml`) builds them all.
- **Names stay honest.** Use the original's name wherever Android's source, libGTASA's DWARF or the RenderWare SDK has
  one. Where none is known, give it a name that fits the code's conventions, with a comment such as `// real name
  unknown: named from its use in CFoo::Bar (was unk_8a1234)`.
- **Saves stay PC's.** The ports read and write PC's 32-bit save format, so saves move between every build and PC's.
- **Show what changed: screenshots or a video, before and after.** Every change a player can see or feel (rendering,
  HUD and menus, camera, physics, timing, audio you can show in a capture, a mission's behaviour) carries images or a
  short video of the game before and after it, embedded in its issue and in its pull request (and in its wiki entry), so
  that what changed is obvious without reading the code:
  - each image, or each cell of a grid, has a large **BEFORE** / **AFTER** caption burned into the picture (with the
    setting, resolution or frame rate where it matters), BEFORE on the left or on top and AFTER on the right or below,
    the same way every time;
  - motion and timing (a camera, a car, an animation, a frame-rate fix) get a short video or a frame grid of the whole
    sequence, not a single frame; for a change with no picture (a crash, a hang), a labelled card or log excerpt of
    the before, then the after;
  - **the `evidence` check requires it:** a pull request that changes code fails it unless its description embeds the
    images or the video, or, when nothing a player can see or feel changes (a crash guard, an uninitialised read with
    no visible effect, a build or tool change), has a line `No visible change: <why>`. The pull request template has
    the section; editing the description re-runs the check;
  - host them in the wiki repository (`git@github.com:Almamu/sa_modern.wiki.git`, `images/<issue number>/...`, pushed
    to its `master`) and embed them with
    `https://raw.githubusercontent.com/wiki/Almamu/sa_modern/images/<issue number>/<file>` (GitHub's API can't attach
    files to issues). Keep each file under about 10 MB.
- **Test runs never touch a player's own files.** A headless or scripted run of the game sets `HOME`, `XDG_DATA_HOME`,
  `XDG_CONFIG_HOME` and `XDG_CACHE_HOME` (or `GTASA_USER_DIR`) to a scratch folder, and hides input devices (e.g.
  `bwrap` without `/dev/input` and `/run/udev`), so it can't overwrite the real `gta_sa.set`, `settings.ini` or saves,
  or read a connected pad.

## Building

Nothing needs an old SDK or a download from this project: the README's [Building](README.md#building) has each
platform, in short:

- **Windows (x86 and x64):** Visual Studio 2019 or later with its C++ workload and a Windows 10/11 SDK, and Python 3.
  `python tools/windows.py --arch x86` (or `x64`) builds what the releases ship into `build/windows-<arch>/` (the three
  renderers, the PDB and the DLLs); in Visual Studio, `python tools/windows_libs.py` once, then `ide/vs2025/gtasa.sln`,
  Normal, Win32 or x64 (D3D9 only). Both fetch D3DX9, OpenAL Soft, FFmpeg and SDL2 from their publishers into
  `build/windows-libs/`.
- **Linux (i386, x86-64, aarch64):** `nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux &&
  cmake --build build/linux'`, or CMake with your distribution's packages ([docs/linux-port.md](docs/linux-port.md#dependencies)).
- **macOS (arm64, x86_64):** CMake with Homebrew's libraries ([docs/macos-port.md](docs/macos-port.md#building)).

## Adding, moving or removing a file

The Linux and macOS port's CMake compiles every `.cpp` and `.c` of `src/` it finds, so a new file needs nothing there,
unless it belongs to one platform (the D3D9 units the ports leave out are listed in `port/linux/platform-units.cmake`).
Add it to `ide/vs2025/`'s project too (`gtasa.vcxproj` for the game, `renderware.vcxproj` for RenderWare, and their
`.filters`): the Windows exes (`tools/windows.py` and Visual Studio) compile that project's units.

## Pull requests

Work on a branch from `main` (or a fork), with one pull request per change. The `gates` check builds every platform on
GitHub's machines. Say how the change was checked: which builds were played, and on what. Each piece of work adds an
entry to [docs/journal/](docs/journal/README.md), the log of what was done and decided (kept from before the split
too: the matching decompilation's history is there).

A pull request that adds or changes a fix also updates the wiki's
[Fixes](https://github.com/Almamu/sa_modern/wiki/Fixes) (a bug of PC's own) or
[Port fixes](https://github.com/Almamu/sa_modern/wiki/Port-fixes) (a port behaving like PC) page: the symptom, the
cause, the fix, where it is, the pull request and issue, and how it was checked. Both are indexes now: add the entry to
the section page it belongs to (e.g. Fixes-Visuals, Fixes-Timing-Vehicles, Port-fixes-Rendering) and update the index's
count. The entry carries the change's before/after images or video too ([Rules](#rules): "Show what changed").

[tools/README.md](tools/README.md) says what each tool is for. The build's own are its first group, which
`tools/check-build-tools.py` keeps from importing or running the others: run it if you add a tool or change what one
imports or runs.

Comments and commit subjects of the New 3DS port carry ids such as `task-6.128` and `decision-23`. They refer to a
private tracker kept outside this repository; each comment and commit message states the change itself.

## Upstream merges

gtasa-windows-matching is the `upstream` remote (`git remote add upstream git@github.com:Almamu/gtasa-windows-matching.git`).
Its `main` is merged into sa_modern's with a merge commit, pushed over SSH (the pull request UI only squashes):

```sh
git fetch upstream && git checkout main && git merge upstream/main
git push git@github.com:Almamu/sa_modern.git main
```

Upstream's `src/` has no fixes or port changes, which sa_modern has without switches, so a merge conflicts where
upstream changes code sa_modern changed: keep sa_modern's fix or port form, with upstream's change carried into it.
Upstream's matching-only files (`asm/`, `link/`, its tools and IDE projects) aren't here: a merge that adds or
changes one is resolved by leaving it out (`git rm` it).
