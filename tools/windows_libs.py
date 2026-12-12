#!/usr/bin/env python3
"""The Windows builds' prebuilt libraries: downloads them from their publishers, checks each against its sha256 and
unpacks what the builds read into build/windows-libs/ (gitignored, like build/). The same on Windows, Linux and
macOS: only Python's standard library.

usage: windows_libs.py [--check]

tools/windows.py runs it. The list of libraries (each one's URL, sha256 and files) is ide/vs2025/windows-libs.targets',
which a Visual Studio or msbuild build of ide/vs2025 runs itself, with MSBuild's DownloadFile, VerifyFileHash and
Unzip: both make the same build/windows-libs/, each one's stamps good for the other. --check only says whether
build/windows-libs/ is complete.

- D3DX9 (Microsoft.DXSDK.D3DX, nuget.org, signed by Microsoft): the June 2010 DirectX SDK's D3DX headers, d3dx9.lib
  and D3DX9_43.dll for x86 and x64. RenderWare's D3D9 driver assembles its vertex shaders with D3DXAssembleShader.
- OpenAL Soft 1.25.2's Windows binaries (openal-soft.org, LGPL-2.1-or-later; the GitHub release's file): headers,
  import libraries and soft_oal.dll, which the game loads as OpenAL32.dll, for x86 and x64. The audio device is
  port/linux/audio/dsound_openal.cpp, DirectSound 8 and EAX 4.0 on OpenAL Soft and EFX.
- SDL 2.32.10's development package for Visual C++ (libsdl.org's release on GitHub, zlib licence): headers,
  SDL2.lib and SDL2.dll for x86 and x64. The pads are SDL's game controllers (port/linux/platform/pads_sdl2.cpp), as on
  the Linux and macOS ports; the exe delay-loads SDL2.dll and reads PC's DirectInput pads without it.
- FFmpeg (LGPL, shared): the user tracks' decoders (port/linux/audio/usertracks_ffmpeg.cpp). x64: FFmpeg 8.1.4 from
  BtbN's FFmpeg-Builds; x86: FFmpeg 6.0 from sudo-nautilus/FFmpeg-Builds-Win32 (BtbN's scripts for 32-bit Windows,
  which BtbN doesn't publish: the last build, of 2023-05-29). Only avformat, avcodec, avutil and swresample.

Each archive's licence files go beside its libraries, for the releases to ship with the DLLs.
"""
import hashlib
import os
import shutil
import sys
import time
import urllib.request
import xml.etree.ElementTree as ElementTree
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "windows-libs")
DOWNLOADS = os.path.join(OUT, "downloads")

# the one list of the libraries: ide/vs2025/windows-libs.targets, which Visual Studio's build of ide/vs2025 runs itself
TARGETS = os.path.join(ROOT, "ide", "vs2025", "windows-libs.targets")


def libraries():
    """{name: (url, sha256, {path in the archive (a folder ends with /): path under OUT/name})} from
    windows-libs.targets' GtasaLibrary, GtasaLibraryFile and GtasaLibraryFolder items."""
    namespace = "{http://schemas.microsoft.com/developer/msbuild/2003}"
    found = {}
    members = []
    for group in ElementTree.parse(TARGETS).getroot().iter(namespace + "ItemGroup"):
        for item in group:
            kind = item.tag[len(namespace):]
            if kind == "GtasaLibrary":
                found[item.get("Include")] = (item.findtext(namespace + "Url").strip(),
                                              item.findtext(namespace + "Sha256").strip().lower(), {})
            elif kind in ("GtasaLibraryFile", "GtasaLibraryFolder"):
                members.append((item.get("Library"), item.get("Include"), item.get("Destination")))
    for name, source, dest in members:
        found[name][2][source] = dest
    return found


LIBRARIES = libraries()
TRIES = 5


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def download(url, wanted, path):
    if os.path.isfile(path) and sha256(path) == wanted:
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    part = path + ".part"
    for attempt in range(1, TRIES + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "sa_modern-windows-libs"})
            with urllib.request.urlopen(request, timeout=120) as response, open(part, "wb") as f:
                shutil.copyfileobj(response, f)
            break
        except OSError as error:
            if attempt == TRIES:
                sys.exit(f"{url}: {error}")
            time.sleep(5 * attempt)
    found = sha256(part)
    if found != wanted:
        os.remove(part)
        sys.exit(f"{url}: its sha256 is {found}, not {wanted}")
    os.replace(part, path)


def stamp(name):
    return os.path.join(OUT, name, ".sha256")


def complete(name):
    path = stamp(name)
    return os.path.isfile(path) and open(path).read().strip() == LIBRARIES[name][1]


def unpack(name):
    url, wanted, members = LIBRARIES[name]
    archive = os.path.join(DOWNLOADS, url.rsplit("/", 1)[1])
    download(url, wanted, archive)
    target = os.path.join(OUT, name)
    shutil.rmtree(target, ignore_errors=True)
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        for source, dest in members.items():
            chosen = [n for n in names if n.startswith(source) and not n.endswith("/")] if source.endswith("/") \
                else [source]
            if not chosen or chosen[0] not in names:
                sys.exit(f"{os.path.basename(archive)} has no {source}")
            for member in chosen:
                out = os.path.join(target, *(dest + member[len(source):] if source.endswith("/") else dest).split("/"))
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with z.open(member) as src, open(out, "wb") as f:
                    shutil.copyfileobj(src, f)
    with open(stamp(name), "w") as f:
        f.write(wanted + "\n")


def ensure(quiet=False):
    """Fetches and unpacks whatever isn't there yet. Gives OUT."""
    for name in LIBRARIES:
        if not complete(name):
            if not quiet:
                print(f"windows-libs: {name}")
            unpack(name)
    return OUT


def main():
    if "--check" in sys.argv[1:]:
        missing = [name for name in LIBRARIES if not complete(name)]
        print("build/windows-libs: " + ("complete" if not missing else "missing " + " ".join(missing)))
        return 1 if missing else 0
    ensure()
    print(f"build/windows-libs: {', '.join(LIBRARIES)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
