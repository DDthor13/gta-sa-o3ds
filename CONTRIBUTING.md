# Contributing

This repository is a downstream fork of [Almamu/sa_modern](https://github.com/Almamu/sa_modern) carrying the New Nintendo 3DS port of _Grand Theft Auto: San Andreas_ 1.0 alongside the Windows (x86 and x64), Linux, and macOS desktop builds from the decompiled source.

Contributions belong:

- New Nintendo 3DS port - use `main` branch
- Fixes of PC bugs, Mac and Linux ports, renderers, scripts, data files, and shared tools - submit upstream in [Almamu/sa_modern](https://github.com/Almamu/sa_modern)
- Bugs in the game's data (an `.ide` flag, an `.ipl` placement, or `handling.cfg`) - submit to [sa_data_files](https://github.com/Almamu/sa_data_files).
- Matching build tools belong in [gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching), upstream of `Almamu/sa_modern`.

## Rules

- **PC's behaviour and visuals.** Prefer PC's own code over a thin platform layer, and keep New Nintendo 3DS platform code under `port/3ds/`.
- **Fixes are plain code.** There is no `GTA_FIXES` or `GTA_PORT` switch: a fix replaces PC's code, with a comment stating what PC did and why it changed. Platform-specific code goes behind its platform define (`PLATFORM_3DS`, `PLATFORM_LINUX`, `_WIN64`, `__APPLE__`).
- **Times go through `CTimer`'s helpers.** A comparison of a time with a clock (`HasPassed`, `HasReached`, `IsAhead`, `GetTimeSince`) or a step of the clock (`IsNewStep`, `GetStepsElapsed`) uses the helpers in `Timer.h`, which remain valid across the clock's 32-bit wrap.
- **Every platform builds.** Changes must keep the New Nintendo 3DS build (`port/3ds/`) and the upstream desktop builds (Windows x86 and x64, Linux, and macOS) building; the upstream `gates` check (`verify.yml`) builds all desktop targets.
- **Use original names.** Use the original name wherever Android's source, `libGTASA`'s DWARF, or the RenderWare SDK provides one. Where none is known, give it a name matching the surrounding conventions with a comment such as `// real name unknown: named from its use in CFoo::Bar (was unk_8a1234)`.
- **Saves stay PC compatible.** Ports read and write PC's 32-bit save format so saves move freely between builds and PC.

## Pull requests

Work on a branch from `main` (or a fork), with one pull request per change. State how the change was verified, including which builds were compiled and what host tests, emulator runs, or hardware checks were performed.

## Upstream merges

`Almamu/sa_modern` is tracked on `upstream` (and `gtasa-windows-matching` upstream of `sa_modern`) and brought forward with merge commits:

```sh
git fetch upstream && git checkout main && git merge upstream/main
```

Because `src/` contains port and fix changes without global switches, keep this fork's fix or port logic while integrating upstream changes on conflict, and leave matching-only directories (`asm/`, `link/`, matching tools, and matching IDE projects) excluded.

## AI-assisted contributions

- A change written with an AI tool follows every rule of this document, as any other change does.
- The contributor reviews and understands every line submitted and answers the review.
- The person who submits a contribution is its sole author and answers for it, whatever tools they used.
