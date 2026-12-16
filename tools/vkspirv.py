#!/usr/bin/env python3
"""The Vulkan renderer's SPIR-V for the Windows exes (#4724) and the Linux builds (#5663), compiled on the build's host.

usage: vkspirv.py [--out FILE]
       vkspirv.py --merge LOG [LOG ...]
       vkspirv.py --check LOG [LOG ...]

The Vulkan backend (port/linux/renderer/RWMBR/SDK/rq/vulkan) makes its shaders' Vulkan GLSL from the shader flags
RWMBR's emulation asks for (RQES2ShaderBuilder.cpp, then RQVKGLSL.cpp), and looks each source's SPIR-V up in a table
compiled here, keyed by the same hash of the source (SPIRVKey). The Windows exe has no shaderc (the user's choice,
2026-12-01: nothing of glslang is built for Windows); the Linux builds don't link it either (#5663: its library's name
differs between distributions), and compile a source the table lacks with shaderc loaded at run time, if it's there.

The flag sets are reachable()'s (#4728): every set the port's renderer can ask for, derived from what sets each flag
(which flags nothing on PC sets, which a pipeline sets, which follow the scene's state), about 2,300 sets; and
port/windows/renderer/vulkan-shaders.txt's, sets met outside that model (empty while none is), widened by expand()
along the flags that change with the scene (--merge adds a log's: $GTASA_PORT_VULKAN_SHADER_LOG, which every Vulkan
build writes, or the Windows exe's vulkan/missing-shaders.txt). The post effects' four custom shaders and the swap's
pass are always in. The 2,857 modules (16 MiB) are packed by pack(), an LZ77 over whole words that RQVKDevice.cpp
unpacks at the first lookup, into about 0.75 MiB.

How: port/windows/tools/spirv-sources.cpp, built with the host's C++ compiler ($GTASA_HOST_CXX, else host_compilers()'s)
together with RQES2ShaderBuilder.cpp and RQVKGLSL.cpp, writes each set's sources; the host's glslc (shaderc's:
$GTASA_GLSLC, else the PATH's; `nix-shell nix/linux-port-shell.nix` has it) compiles each source once, into a cache
(build/vkspirv/spv/, by key and glslc's version); the table, a C++ file, is written to --out (default
port/windows/renderer/vk_spirv_table.cpp, which is committed: the Windows builds compile it, so neither the solution
nor tools/windows.py needs glslc, and CI's spirv job checks it's what this writes). The build fails if any listed set's source doesn't compile, so the table always
holds every set: that, and --check, are the completeness checks. A set the exe meets that isn't in it gets
no shader (its draws are skipped), said in the renderer's log with its flags and kept in the cache folder's
vulkan/missing-shaders.txt, a log --merge reads.

--check: whether every set in the logs is in the table's sets (NEUTRAL's flags aside); exits 1 naming the missing ones.

Run it after a change to the shader builders (RQES2ShaderBuilder.cpp, RQVKGLSL.cpp) or vulkan-shaders.txt, in
`nix-shell nix/ci-shell.nix` (CI's glslc, so the committed table is the one CI makes). On Windows (#4713) glslc is the
Vulkan SDK's (the PATH's, or %VULKAN_SDK%\\Bin), and spirv-sources is built by MSVC's cl (msvc_generator, in a
Developer Command Prompt's environment); another glslc's SPIR-V may differ in bytes from CI's.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDERER = os.path.join(ROOT, "port", "linux", "renderer")
RQ = os.path.join(RENDERER, "RWMBR", "SDK", "rq")
LIST = os.path.join(ROOT, "port", "windows", "renderer", "vulkan-shaders.txt")
GENERATOR = os.path.join(ROOT, "port", "windows", "tools", "spirv-sources.cpp")
GENERATOR_UNITS = [GENERATOR, os.path.join(RQ, "es2", "RQES2ShaderBuilder.cpp"),
                   os.path.join(RQ, "vulkan", "RQVKGLSL.cpp")]
OUTPUT = os.path.join(ROOT, "build", "vkspirv")
TABLE = os.path.join(ROOT, "port", "windows", "renderer", "vk_spirv_table.cpp")

# rq/RQShader.h's SHADERFLAG_* that the port can set (reachable()'s, expand()'s)
ALPHATEST = 0x1
LIGHTING = 0x2
COLORMATERIAL = 0x8
VERTEXCOLOR = 0x10
TEXTURE = 0x20
SKIN3WEIGHTS = 0x80
SKIN4WEIGHTS = 0x100
FOG = 0x400
DIRLIGHTS = 0xE000
DIRLIGHTSHIFT = 13
DIRLIGHTMAX = 7
GLOBALCOLOR = 0x200000
BYTENORMALS = 0x400000
TEXMATRIX = 0x2000000
PCENVMAP = 0x8000000
PCENVMAP2 = 0x10000000
PCSPECULAR = 0x20000000
PCMATERIALCOLOR = 0x40000000
COLORMATERIALAMBIENT = 0x80000000
# flags no source reads (RQES2ShaderBuilder.cpp tests neither): they only say how the vertices come, so a set and the
# set without them have the same two shaders
NEUTRAL = GLOBALCOLOR | BYTENORMALS

# reachable()'s pipelines: the flags a draw's pipeline sets, whatever the scene's state
PIPELINES = [
    0, SKIN3WEIGHTS, SKIN4WEIGHTS,  # the default atomic, world sector, im2d and im3d ones; skin2's (skinmbr.cpp)
    PCENVMAP, PCENVMAP2, TEXMATRIX, TEXMATRIX | PCENVMAP, TEXMATRIX | PCENVMAP2,  # matfx's (effectPipesMBR.cpp)
    PCSPECULAR, PCSPECULAR | PCENVMAP, PCSPECULAR | PCENVMAP2,  # the cars' (pipes/CustomCarEnvMapPipeline.cpp)
]


def reachable():
    """Every flag set the port's renderer can ask for (EmuShader::AssignShader's, after EvaluateRenderFlags), from what
    sets each flag (#4728):
     - never set on PC: ALPHAMODULATE, ENVMAP, REFLECTION, RENDERSPHERE, COLOR2 (nothing calls their emu_ setters),
       BACKLIGHT (GetMobileEffectSetting() is 0), CAMERANORMALS (rwRASTERCAMERANORMALS is 0), ENHANCEDDETAIL,
       DETAILTEXTURE, WATER and GAMMA (no setter), TEXCOORDFIXED (RwHackNoCompressedTexCoords stays 1: every texture
       coordinate is a float) and TEXCOORDPROJECTED (every one has two components);
     - the pipeline's (PIPELINES): the bone weights, matfx's env maps and UV transform, the cars' specular light and env
       maps, the buildings' env map (PCENVMAP);
     - the scene's, with any pipeline: the texture (or none), the alpha test, the fog, the lighting: unlit (with
       PCMATERIALCOLOR or not: _rxOpenGLRenderMeshPC sets it only unlit), or lit with the vertex colour, or with it as
       the emissive or the ambient term (COLORMATERIAL, COLORMATERIALAMBIENT), under 0 to 7 directional lights
       (ReevaluateLightingFlags; the game has pDirect and pExtraDirectionals[6]);
     - NEUTRAL's flags left out (no source reads them)."""
    out = set()
    for pipeline in PIPELINES:
        for texture in (0, TEXTURE):
            for alpha in (0, ALPHATEST):
                for fog in (0, FOG):
                    base = pipeline | texture | alpha | fog
                    out.add(base | VERTEXCOLOR)
                    out.add(base | VERTEXCOLOR | PCMATERIALCOLOR)
                    for colour in (VERTEXCOLOR, COLORMATERIAL, COLORMATERIAL | COLORMATERIALAMBIENT):
                        for lights in range(DIRLIGHTMAX + 1):
                            out.add(base | LIGHTING | colour | (lights << DIRLIGHTSHIFT))
    return out


def expand(flags):
    """The sets a listed set stands for: the same mesh and material drawn under another scene's state. With and
    without fog (interiors, the front end), with and without the alpha test (its reference is a render state), and, lit,
    under every number of directional lights from none to seven (EmuShader::ReevaluateLightingFlags: the lights that
    are on)."""
    out = set()
    flags &= ~NEUTRAL
    for fog in (0, FOG):
        for alpha in (0, ALPHATEST):
            base = (flags & ~(FOG | ALPHATEST)) | fog | alpha
            if base & LIGHTING:
                for lights in range(DIRLIGHTMAX + 1):
                    out.add((base & ~DIRLIGHTS) | (lights << DIRLIGHTSHIFT))
            else:
                out.add(base)
    return out


def read_flags(path):
    """The hexadecimal numbers of a list or a log, a line each ('#' starts a comment)."""
    found = []
    with open(path) as f:
        for line in f:
            text = line.split("#", 1)[0].strip()
            if text:
                found.append(int(text, 16))
    return found


def listed():
    return sorted(set(read_flags(LIST)))


def wanted():
    """Every set the table is made for: reachable()'s, and the list's (sets met outside it), expanded."""
    out = reachable()
    for flags in listed():
        out |= expand(flags)
    return sorted(out)


def find_glslc():
    """$GTASA_GLSLC, the PATH's glslc, or the Vulkan SDK's (its Windows installer sets VULKAN_SDK, and puts its Bin on
    the PATH, glslc.exe among it)."""
    given = os.environ.get("GTASA_GLSLC")
    if given:
        return given if os.path.isfile(given) else None
    found = shutil.which("glslc")
    if not found and os.environ.get("VULKAN_SDK"):
        for name in ("glslc.exe", "glslc"):
            for folder in ("Bin", "bin"):
                path = os.path.join(os.environ["VULKAN_SDK"], folder, name)
                if os.path.isfile(path):
                    return path
    return found


def host_compilers():
    """The host's C++ compiler command lines to try, in order: $GTASA_HOST_CXX; clang++ linking with lld and its own
    C++ runtime inside the program (the devenv's unprefixed ld was mingw's binutils until #4478, which a host link
    couldn't use); then clang++, c++ and g++ as they are. On Windows, MSVC's cl (msvc_generator) comes before
    those."""
    given = os.environ.get("GTASA_HOST_CXX")
    if given:
        return [[given]]
    out = []
    clang = shutil.which("clang++")
    lld = shutil.which("ld.lld")
    for linker in (os.environ.get("GTASA_LLD_LINK"), shutil.which("lld-link")):
        if not lld and linker and os.path.isfile(os.path.join(os.path.dirname(linker), "ld.lld")):
            lld = os.path.join(os.path.dirname(linker), "ld.lld")
    if clang and lld and os.name != "nt":
        out.append([clang, f"--ld-path={lld}", "-static-libstdc++", "-static-libgcc"])
    for name in ("clang++", "c++", "g++"):
        if shutil.which(name):
            out.append([shutil.which(name)])
    return out


def msvc_generator(gl_include, exe):
    """spirv-sources built by MSVC's cl, on Windows in a Developer Command Prompt (cl on the PATH, as tools/windows.py
    runs it): gives the exe, or None without cl or when it doesn't build."""
    cl = shutil.which("cl")
    if os.name != "nt" or not cl:
        return None
    folder = os.path.dirname(exe)
    command = [cl, "/nologo", "/EHsc", "/O1", "/w", f"/I{RENDERER}",
               "/FI" + os.path.join(ROOT, "port", "windows", "renderer", "win32_compat.h")]
    command += [f"/I{gl_include}"] if gl_include else []
    command += GENERATOR_UNITS + [f"/Fe{exe}", f"/Fo{folder}{os.sep}"]
    return exe if subprocess.run(command, capture_output=True).returncode == 0 else None


def host_command(exe):
    """How to run a program generator() built."""
    return [exe]


def run(command, what):
    result = subprocess.run(command, capture_output=True, text=True, errors="replace")
    if result.returncode:
        sys.exit(f"vkspirv.py: {what} failed:\n{result.stdout}{result.stderr}")
    return result.stdout


def generator(gl_include, folder):
    """spirv-sources, built for the host (again only when its sources changed), or None with no host compiler that
    builds it."""
    digest = hashlib.sha256()
    headers = [os.path.join(RQ, "vulkan", "RQVKGLSL.h"), os.path.join(RQ, "RQShader.h")]
    for path in GENERATOR_UNITS + headers:
        with open(path, "rb") as f:
            digest.update(f.read())
    exe = os.path.join(folder, "spirv-sources" + (".exe" if os.name == "nt" else ""))
    stamp = exe + ".sha256"
    if os.path.isfile(exe) and os.path.isfile(stamp) and open(stamp).read() == digest.hexdigest():
        return exe

    def runs():
        # a program that runs: it prints its usage and exits 2 without arguments
        if subprocess.run(host_command(exe), capture_output=True).returncode == 2:
            with open(stamp, "w") as f:
                f.write(digest.hexdigest())
            return True
        return False

    if msvc_generator(gl_include, exe) and runs():
        return exe
    flags = ["-std=c++14", "-O1", "-w", f"-I{RENDERER}"] + ([f"-I{gl_include}"] if gl_include else [])
    for compiler in host_compilers():
        try:
            built = subprocess.run(compiler + flags + GENERATOR_UNITS + ["-o", exe], capture_output=True)
        except OSError:
            continue  # a $GTASA_HOST_CXX that isn't there
        if built.returncode == 0 and runs():
            return exe
    return None


def compile_sources(glslc, sources, cache):
    """{key: SPIR-V bytes} of each <key>.vert/.frag in sources, through the cache. A failure names the flags."""
    version = run([glslc, "--version"], "glslc --version").splitlines()[0].strip().replace(" ", "-")
    os.makedirs(cache, exist_ok=True)
    jobs = []
    for name in sorted(os.listdir(sources)):
        if not name.endswith((".vert", ".frag")):
            continue
        key, stage = name.split(".")
        target = os.path.join(cache, f"{key}.{stage}.{version}.spv")
        jobs.append((key, os.path.join(sources, name), target, stage))

    def one(job):
        key, source, target, stage = job
        if os.path.isfile(target):
            return None
        partial = target + f".{os.getpid()}"
        result = subprocess.run([glslc, "--target-env=vulkan1.3", f"-fshader-stage={stage}", "-o", partial, source],
                                capture_output=True, text=True, errors="replace")
        if result.returncode:
            return f"{os.path.basename(source)}: {result.stderr.strip()}"
        os.replace(partial, target)
        return None

    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        failures = [failure for failure in pool.map(one, jobs) if failure]
    out = {}
    for key, _, target, _ in jobs:
        if os.path.isfile(target):
            with open(target, "rb") as f:
                out[key] = f.read()
    return out, failures


def pack(words):
    """RQVKGLSL.h's tokens for the words: an LZ77 over whole words with the whole stream as its window. The modules
    repeat each other's declarations and functions at any distance, which zlib's 32 KiB window misses: 2,857 modules,
    16.4 MiB, pack into 0.75 MiB (#4728)."""
    minimum, candidates = 4, 16
    seen = {}
    out, literals = [], []
    count = len(words)

    def note(at):
        if at + minimum <= count:
            chain = seen.setdefault(tuple(words[at:at + minimum]), [])
            chain.append(at)
            if len(chain) > candidates:
                del chain[0]

    at = 0
    while at < count:
        best, source = 0, 0
        for start in reversed(seen.get(tuple(words[at:at + minimum]), ())):
            length = 0
            while at + length < count and words[start + length] == words[at + length]:
                length += 1
            if length > best:
                best, source = length, start
        if best >= minimum:
            if literals:
                out += [len(literals) << 1] + literals
                literals = []
            out += [(best << 1) | 1, at - source]
            for i in range(at, at + best):
                note(i)
            at += best
        else:
            literals.append(words[at])
            note(at)
            at += 1
    if literals:
        out += [len(literals) << 1] + literals
    return out


def unpack(tokens):
    """RQVKDevice.cpp's SPIRVStream, for pack()'s check."""
    stream, at = [], 0
    while at < len(tokens):
        token = tokens[at]
        at += 1
        if token & 1:
            start = len(stream) - tokens[at]
            at += 1
            for i in range(token >> 1):
                stream.append(stream[start + i])
        else:
            stream += tokens[at:at + (token >> 1)]
            at += token >> 1
    return stream


def write_table(path, spirv):
    """The table's C++ file: the entries by key, and the modules' stream packed. Written again only when the modules
    change (the file's .sha256). Returns the packed stream's words."""
    keys = sorted(spirv, key=lambda key: int(key, 16))
    digest = hashlib.sha256()
    for key in keys:
        digest.update(bytes.fromhex(key) + spirv[key])
    # the stamp is kept in build/vkspirv/, by the table's path, not beside a committed table
    stamp = os.path.join(OUTPUT, hashlib.sha256(os.path.abspath(path).encode()).hexdigest()[:16] + ".sha256")
    if os.path.isfile(path) and os.path.isfile(stamp):
        with open(stamp) as f:
            saved = f.read().split()
        if len(saved) == 2 and saved[0] == digest.hexdigest():
            return int(saved[1])
    stream, entries = [], []
    for key in keys:
        data = spirv[key]
        entries.append((key, len(stream), len(data) // 4))
        stream += [int.from_bytes(data[at:at + 4], "little") for at in range(0, len(data), 4)]
    packed = pack(stream)
    if unpack(packed) != stream:
        sys.exit("vkspirv.py: the packed SPIR-V doesn't unpack to the modules")
    lines = ["// written by tools/vkspirv.py (#4724, #4728): the Vulkan backend's precompiled SPIR-V, by its SPIRVKey",
             '#include "RWMBR/SDK/rq/vulkan/RQVKGLSL.h"', "", "namespace vk {", "",
             "extern const SPIRVEntry spirvTable[] = {"]
    lines += [f"    {{0x{key}ull, {offset}, {words}}}," for key, offset, words in entries]
    lines += ["};", f"extern const unsigned spirvTableSize = {len(entries)};", "",
              "extern const uint32_t spirvPacked[] = {"]
    for at in range(0, len(packed), 8):
        lines.append("    " + ", ".join(f"0x{word:x}" for word in packed[at:at + 8]) + ",")
    lines += ["};", f"extern const unsigned spirvPackedWords = {len(packed)};",
              f"extern const unsigned spirvStreamWords = {len(stream)};", "", "}  // namespace vk", ""]
    partial = path + ".tmp"
    with open(partial, "w") as f:
        f.write("\n".join(lines))
    os.replace(partial, path)
    with open(stamp, "w") as f:
        f.write(f"{digest.hexdigest()} {len(packed)}\n")
    return len(packed)


TABLE_ENTRY = re.compile(r"^\s*\{0x([0-9a-f]+)ull, \d+, \d+\},$", re.M)


def shown(path):
    """A path as it's printed: from the repository, or whole on another drive (Windows' relpath can't cross one)."""
    try:
        return os.path.relpath(path, ROOT)
    except ValueError:
        return path


def table(out=None, gl_include=None, quiet=False):
    """Writes the table (out, else port/windows/renderer/vk_spirv_table.cpp): (its path, a line saying what's in it),
    or (None, why there's none) when the host has no glslc or C++ compiler."""
    glslc = find_glslc()
    if not glslc:
        return None, "no glslc (shaderc's: $GTASA_GLSLC, the Vulkan SDK's, or nix-shell nix/ci-shell.nix)"
    os.makedirs(OUTPUT, exist_ok=True)
    out = out or TABLE
    exe = generator(gl_include, OUTPUT)
    if not exe:
        return None, "no C++ compiler for the host that builds port/windows/tools/spirv-sources.cpp ($GTASA_HOST_CXX)"
    sources = os.path.join(OUTPUT, "src")
    shutil.rmtree(sources, ignore_errors=True)
    os.makedirs(sources)
    sets = wanted()
    flags_file = os.path.join(OUTPUT, "flags.txt")
    with open(flags_file, "w") as f:
        f.write("".join(f"{flags:08x}\n" for flags in sets))
    run(host_command(exe) + [flags_file, sources], "spirv-sources")
    spirv, failures = compile_sources(glslc, sources, os.path.join(OUTPUT, "spv"))
    if failures:
        by_key = {}
        with open(os.path.join(sources, "manifest.tsv")) as f:
            for line in f:
                flags, stage, key = line.split()
                by_key.setdefault(f"{key}.{stage}", []).append(flags)
        report = []
        for failure in failures:
            name = failure.split(":", 1)[0]
            report.append(f"shader flags {', '.join(sorted(set(by_key.get(name, ['?']))))}: {failure}")
        sys.exit("vkspirv.py: shaders that don't compile:\n" + "\n".join(report))
    packed = write_table(out, spirv)
    size = sum(len(data) for data in spirv.values())
    summary = (f"{len(sets)} flag sets ({len(reachable())} reachable, {len(listed())} listed), {len(spirv)} SPIR-V "
               f"modules ({size / 1024:.0f} KiB, {packed * 4 / 1024:.0f} KiB packed)")
    if not quiet:
        print(f"vkspirv.py: {summary} in {shown(out)}")
    return out, summary


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", help="the table's C++ file (default port/windows/renderer/vk_spirv_table.cpp)")
    parser.add_argument("--gl-include", default=os.path.join(ROOT, "thirdparty", "khronos"),
                        help="a folder with GLES2/gl2.h (RQES2.h's); default thirdparty/khronos, the Khronos registry's")
    parser.add_argument("--merge", nargs="+", metavar="LOG", help="add the logs' flag sets to the list")
    parser.add_argument("--check", nargs="+", metavar="LOG", help="whether the table covers the logs' flag sets")
    args = parser.parse_args()
    if args.merge or args.check:
        covered = set(wanted())
        logged = set()
        for log in args.merge or args.check:
            logged |= set(read_flags(log))
        missing = sorted(flags for flags in logged if flags & ~NEUTRAL not in covered and flags != 0xFFFFFFFF)
        if args.check:
            for flags in missing:
                print(f"{flags:08x} not in the table")
            print(f"{len(logged)} flag sets logged, {len(missing)} not in the table")
            sys.exit(1 if missing else 0)
        if missing:
            with open(LIST, "a") as f:
                f.write("".join(f"{flags:08x}\n" for flags in missing))
        print(f"{len(missing)} flag sets added to {os.path.relpath(LIST, ROOT)}")
        return
    path, summary = table(args.out, args.gl_include)
    if not path:
        sys.exit(f"vkspirv.py: {summary}")


if __name__ == "__main__":
    main()
