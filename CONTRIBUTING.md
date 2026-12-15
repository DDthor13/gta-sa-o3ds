# Contributing

This repository is a downstream fork of [Almamu/sa_modern](https://github.com/Almamu/sa_modern) carrying the New Nintendo 3DS port of _Grand Theft Auto: San Andreas_ 1.0 alongside the Windows (x86 and x64), Linux, and macOS desktop builds from the decompiled source. Contributions to the New Nintendo 3DS port target `main`; fixes of PC's own bugs, desktop ports, renderers, scripts, data files, and shared tools belong upstream in [Almamu/sa_modern](https://github.com/Almamu/sa_modern). A bug in the game's data (an `.ide` flag, an `.ipl` placement, or `handling.cfg`) belongs in [sa_data_files](https://github.com/Almamu/sa_data_files), one pull request per fix, not in game code.

**Matching work goes elsewhere.** Making a function byte-match the original, `FAKEMATCH` cleanup, and matching build tools belong in [gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching), upstream of `Almamu/sa_modern`. Its changes reach `sa_modern` and this fork via upstream merges ([below](#upstream-merges)).

## Rules

- **Sources.** Code and data may only be copied from the Android decompilation and its migrated IDA database. SilentPatch for GTA San Andreas (MIT, by Silent) may be used for fixes of PC's own bugs: translate the fix into plain source (no hooking, no byte patching), verify the cause in `src/`, and credit it with a `// Fix from SilentPatch (MIT, by Silent): <what>` comment at the fix and `"from SilentPatch"` in the pull request. Do not consult other GTA decompilations or reimplementations.
- **PC's behaviour and visuals.** Ports keep PC's code and look: Android's renderer and audio are taken where the platform needs them, never its visual changes. Prefer PC's own code over a thin platform layer, and keep New Nintendo 3DS platform code under `port/3ds/`.
- **Fixes are plain code.** There is no `GTA_FIXES` or `GTA_PORT` switch: a fix replaces PC's code, with a comment stating what PC did and why it changed. Platform-specific code goes behind its platform define (`PLATFORM_3DS`, `PLATFORM_LINUX`, `_WIN64`, `__APPLE__`), not a project-wide switch.
- **Times go through `CTimer`'s helpers.** A comparison of a time with a clock (`HasPassed`, `HasReached`, `IsAhead`, `GetTimeSince`) or a step of the clock (`IsNewStep`, `GetStepsElapsed`) uses the helpers in `Timer.h`, which remain valid across the clock's 32-bit wrap, with any sentinel tested at the call site.
- **Every platform builds.** Changes must keep the New Nintendo 3DS build (`port/3ds/`) and the upstream desktop builds (Windows x86 and x64, Linux, and macOS) building; the upstream `gates` check (`verify.yml`) builds all desktop targets.
- **Names stay honest.** Use the original name wherever Android's source, `libGTASA`'s DWARF, or the RenderWare SDK provides one. Where none is known, give it a name matching the surrounding conventions with a comment such as `// real name unknown: named from its use in CFoo::Bar (was unk_8a1234)`.
- **Saves stay PC's.** Ports read and write PC's 32-bit save format so saves move freely between builds and PC.
- **Test runs never touch a player's own files.** Headless or scripted test runs set `HOME`, `XDG_DATA_HOME`, `XDG_CONFIG_HOME`, and `XDG_CACHE_HOME` (or `GTASA_USER_DIR`) to a scratch folder and isolate input devices (for example `bwrap` without `/dev/input` and `/run/udev`) so they cannot overwrite `gta_sa.set`, `settings.ini`, or saves, or read connected controllers.

### Show what changed

Every change a player can see or feel (rendering, HUD and menus, camera, physics, timing, or audio behavior) includes before-and-after images or a short video embedded in its issue and pull request so what changed is clear without reading the code:

- Each image, or each cell of a grid, has a large **BEFORE** / **AFTER** caption burned into the picture (with the setting, resolution, or frame rate where relevant), with BEFORE on the left or top and AFTER on the right or bottom.
- Motion and timing changes (camera, vehicle behavior, animation, frame rate) include a short video or frame grid of the sequence rather than a single frame; changes with no visual output (crashes, hangs) include a labelled capture or log excerpt of before and after.
- The `evidence` check fails any pull request that changes code unless its description embeds before/after images or video, or, when nothing a player can see or feel changes (a crash guard, an uninitialized read with no visible effect, or a build or tool change), includes one line `No visible change: <why>`.
- Keep each media file under 10 MB; for upstream pull requests, host them in the wiki repository (`git@github.com:Almamu/sa_modern.wiki.git`, under `images/<issue number>/...`) and embed them with `https://raw.githubusercontent.com/wiki/Almamu/sa_modern/images/<issue number>/<file>`.

## Building and testing

See [Building from source](README.md#building-from-source) and [Desktop builds](README.md#desktop-builds-windows-linux-macos) in `README.md` for prerequisites, CMake options, and full build commands. In brief:

- **New Nintendo 3DS:** `cmake -S port/3ds -B build/3ds -DCMAKE_TOOLCHAIN_FILE="$PWD/port/3ds/arm11-toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo` followed by `cmake --build build/3ds --target gtasa-3ds-link -j2` (and `gtasa-3ds-cia` for `.cia`). Run host and tool tests via `cmake -S port/3ds/tests -B build/3ds-host-tests -DCMAKE_BUILD_TYPE=Debug`, `ctest --test-dir build/3ds-host-tests --output-on-failure`, and `python3 -m unittest discover -s port/3ds/tests -p 'test_*.py'`.
- **Windows (x86 and x64):** Visual Studio 2019 or later with C++ and a Windows 10/11 SDK, plus Python 3 (`python tools/windows.py --arch x86` or `x64`, or `ide/vs2025/gtasa.sln`).
- **Linux (i386, x86-64, aarch64):** `nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux && cmake --build build/linux'`, or CMake with Clang and distribution packages ([Linux builds](README.md#desktop-builds-windows-linux-macos)).
- **macOS (arm64, x86-64):** CMake with Homebrew packages ([macOS builds](README.md#desktop-builds-windows-linux-macos)).

### New Nintendo 3DS CIA packaging

The 3DS HOME Menu reads CIA banners live from the installed title, but caches title icons by `(Title ID, TMD version)`. `port/3ds/CMakeLists.txt` derives the `makerom` TMD version (`-major`, `-minor`, `-micro`) monotonically from `port/3ds/VERSION` (`major = 2 + SEMVER_MAJOR`, `minor = SEMVER_MINOR`, `micro = SEMVER_PATCH`, with optional `-DGTASA_CIA_VERSION_MICRO=<0..15>` for local icon-iteration builds). Bumping `port/3ds/VERSION` or `GTASA_CIA_VERSION_MICRO` refreshes the HOME Menu icon automatically on install. Reinstalling a same-version CIA after editing `icon.png` leaves the cached icon unchanged until either the package TMD version is bumped or the title is removed in System Settings and the HOME Menu is opened once before reinstalling; user data under `sdmc:/3ds/gtasa/user/` is stored on the SD card outside title save data and is preserved.

## Adding, moving or removing a file

- **New Nintendo 3DS (`port/3ds/`):** Add or remove platform-specific sources in `port/3ds/CMakeLists.txt` (and host test sources in `port/3ds/tests/CMakeLists.txt`).
- **Shared sources (`src/`):** Linux, macOS, and New Nintendo 3DS CMake configurations discover `.cpp` and `.c` units under `src/` automatically; platform-excluded D3D9 units are listed in `port/linux/platform-units.cmake`. Update `ide/vs2025/` (`gtasa.vcxproj` for game code, `renderware.vcxproj` for RenderWare, and their `.filters`) whenever adding, moving, or removing units under `src/`.

## Pull requests

Work on a branch from `main` (or a fork), with one pull request per change. State how the change was verified, including which builds were compiled and what host tests, emulator runs, or hardware checks were performed.

For upstream pull requests to `Almamu/sa_modern`, update the upstream wiki's [Fixes](https://github.com/Almamu/sa_modern/wiki/Fixes) or [Port fixes](https://github.com/Almamu/sa_modern/wiki/Port-fixes) pages with before/after media when fixing a PC or port bug. Run `python3 tools/check-build-tools.py` after changing shared build scripts under `tools/`.

## Upstream merges

`Almamu/sa_modern` is tracked on `upstream` (and `gtasa-windows-matching` upstream of `sa_modern`) and brought forward with merge commits:

```sh
git fetch upstream && git checkout main && git merge upstream/main
```

Because `src/` contains port and fix changes without global switches, keep this fork's fix or port logic while integrating upstream changes on conflict, and leave matching-only directories (`asm/`, `link/`, matching tools, and matching IDE projects) excluded.

## AI-assisted contributions

AI-assisted contributions are welcome.

- Contributors are fully responsible for the code they submit, regardless of the tools used to create it.
- Contributors must be able to explain how their changes work, why the design choices were made, and confirm that no license terms or third-party obligations are violated.
- No AI disclosure statements or waivers are required in pull requests or commit messages.
