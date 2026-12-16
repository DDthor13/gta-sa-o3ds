#!/usr/bin/env python3
"""The Windows exes, x86 and x64, built with MSVC and the Windows SDK: what the releases ship.

usage: windows.py [--arch x86|x64] [--jobs N] [--out FOLDER]

It's ide/vs2025's Normal configuration (Win32 for x86, x64), every project's units as tools/project.py reads them,
compiled by cl with each unit's own settings (MASM's by ml or ml64), and linked by link into build/windows-<arch>/gta_sa.exe,
with its PDB, map and symbols file (linksymbols.py) and the DLLs it loads next to it: D3DX9_43.dll, OpenAL Soft's
OpenAL32.dll and FFmpeg's, from build/windows-libs/ (windows_libs.py, which this runs first).

- **The toolchain** is the installed Visual Studio's (2019 or later, with the C++ workload and a Windows 10/11 SDK):
  run from a Developer Command Prompt (or PowerShell) for the architecture, or from anywhere, and this finds Visual
  Studio with vswhere and takes vcvarsall.bat's environment for --arch. The SDK gives Direct3D 9, DirectInput,
  DirectSound and DirectShow's headers and libraries; D3DX's come from build/windows-libs/.
- **Compiling**: each unit as MSBuild would (its project's PreprocessorDefinitions, AdditionalIncludeDirectories,
  ForcedIncludeFiles, AdditionalOptions' /J, CompileAs), at /O2 with /MT (the static C runtime, the project's
  MultiThreaded), /Z7 debug information and /EHsc.
- **Linking**: the project's AdditionalDependencies, AdditionalLibraryDirectories and DelayLoadDLLs, MSBuild's default
  libraries, the game's resources (src/Game/win/gta_sa.rc, by rc), /DEBUG for the PDB and /MAP for the symbols file.
- **The renderers**: PC's D3D9 driver and RWMBR's (OpenGL, Vulkan), picked in the start-up dialog, are the projects'
  units like any other: each set's shared names are its own in the source (port/windows/renderer/render_set_names.h,
  rq/RQBackendNames.h, set by the projects' defines and forced includes) and the dispatcher is committed MASM
  (render_sets_x86.asm, render_sets_x64.asm), as is Vulkan's SPIR-V table (vk_spirv_table.cpp): see
  tools/windowsrender.py. Nothing is renamed or generated here, so the solution in Visual Studio builds the same exe.

The objects go to <out>/obj/ and <out>/report.tsv has each unit's result.
"""
import argparse
import collections
import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import linksymbols  # noqa: E402
import project  # noqa: E402
import windows_libs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLATFORMS = {"x86": "Win32", "x64": "x64"}
# MSBuild's CoreLibraryDependencies (but odbc's), which a project's AdditionalDependencies add to
DEFAULT_LIBRARIES = ["kernel32.lib", "user32.lib", "gdi32.lib", "winspool.lib", "comdlg32.lib", "advapi32.lib",
                     "shell32.lib", "ole32.lib", "oleaut32.lib", "uuid.lib", "delayimp.lib"]
DIAGNOSTIC = re.compile(r"^(.*?)\((\d+)(?:,\d+)?\)\s*: (warning|error|fatal error) \w+\d*: (.*)$")


def path_of(text):
    """A project's path (backslashes, as Visual Studio writes them) on this host."""
    return os.path.normpath(text.replace("\\", os.sep) if os.sep != "\\" else text)


# ---- the toolchain: MSVC's, from vcvarsall.bat's environment ----

def vswhere():
    path = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft Visual Studio",
                        "Installer", "vswhere.exe")
    return path if os.path.isfile(path) else None


def msvc_environment(arch):
    """The environment cl, link, rc and ml need for arch: this one when it's a Developer prompt's for arch already,
    else vcvarsall.bat's, run in cmd and read back."""
    target = os.environ.get("VSCMD_ARG_TGT_ARCH", "").lower()
    if shutil.which("cl") and target == arch:
        return dict(os.environ)
    finder = vswhere()
    if not finder:
        sys.exit("no Visual Studio: run this from a Developer Command Prompt, or install Visual Studio 2019 or later "
                 "with the C++ workload (vswhere.exe finds it)")
    result = subprocess.run([finder, "-latest", "-products", "*", "-requires",
                             "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                            capture_output=True, text=True)
    install = result.stdout.strip().splitlines()[0] if result.stdout.strip() else ""
    vcvars = os.path.join(install, "VC", "Auxiliary", "Build", "vcvarsall.bat")
    if not os.path.isfile(vcvars):
        sys.exit("no vcvarsall.bat: Visual Studio's C++ workload isn't installed")
    host = "x64" if os.environ.get("PROCESSOR_ARCHITECTURE", "").upper() in ("AMD64", "ARM64") else "x86"
    spec = arch if host == arch else f"{host}_{arch}"
    dump = subprocess.run(f'cmd /s /c ""{vcvars}" {spec} >nul && set"', capture_output=True, text=True, shell=True)
    environment = {}
    for line in dump.stdout.splitlines():
        if "=" in line:
            name, value = line.split("=", 1)
            environment[name] = value
    if dump.returncode or "INCLUDE" not in environment:
        sys.exit(f"vcvarsall.bat {spec} failed:\n{dump.stdout[-2000:]}{dump.stderr[-2000:]}")
    return environment


class Options:
    """How a unit is compiled (cl's switches are made from it)."""

    def __init__(self, cpp):
        self.cpp = cpp
        self.defines = []
        self.includes = []
        self.forced = []
        self.unsigned_char = False
        self.warnings = True
        self.extra = []


class Toolchain:
    def __init__(self, arch, jobs):
        self.arch = arch
        self.jobs = jobs
        self.environment = msvc_environment(arch)
        # and this process's, for what it runs itself (vkspirv.py's spirv-sources, built by cl)
        os.environ.update(self.environment)
        self.tools = {}
        for name in ("cl", "link", "rc", "ml64" if arch == "x64" else "ml"):
            found = shutil.which(name, path=self.environment.get("PATH", self.environment.get("Path")))
            if not found:
                sys.exit(f"no {name}.exe in Visual Studio's environment for {arch}")
            self.tools[name] = found
        version = subprocess.run([self.tools["cl"]], capture_output=True, text=True, env=self.environment)
        self.description = (version.stderr.splitlines() or ["cl"])[0].strip()
        self.sdk = self.environment.get("WindowsSDKVersion", "").strip("\\")

    def options(self, cpp):
        return Options(cpp)

    def command(self, source, target, options):
        line = [self.tools["cl"], "/nologo", "/c", "/O2", "/MT", "/Z7", "/EHsc", "/Gy", "/GF", "/fp:precise",
                "/W1" if options.warnings else "/w", "/TP" if options.cpp else "/TC"]
        if options.unsigned_char:
            line.append("/J")
        line += [f"/D{define}" for define in options.defines]
        line += [f"/I{folder}" for folder in options.includes]
        line += [f"/FI{path}" for path in options.forced]
        line += options.extra
        if self.arch == "x86":
            line.append("/arch:SSE2")
        return line + [f"/Fo{target}", source]

    def compile(self, jobs, report=False):
        """Compiles (source, object, Options) jobs in parallel: [(source, warnings, errors, output)]; stops at the first
        failure unless report."""
        def one(job):
            source, target, options = job
            result = subprocess.run(self.command(source, target, options), capture_output=True, text=True,
                                    errors="replace", env=self.environment)
            text = result.stdout + result.stderr
            warnings, errors = [], []
            for line in text.splitlines():
                match = DIAGNOSTIC.match(line)
                if match:
                    (errors if "error" in match.group(3) else warnings).append(line)
            if result.returncode and not errors:
                errors.append(text.strip().splitlines()[-1] if text.strip() else f"exit {result.returncode}")
            return source, warnings, errors, text

        with concurrent.futures.ThreadPoolExecutor(self.jobs) as pool:
            results = list(pool.map(one, jobs))
        if not report:
            for source, warnings, errors, text in results:
                if errors:
                    print(text[-4000:], end="")
                    sys.exit(f"windows.py: {os.path.relpath(source, ROOT)} didn't compile")
        return results

    def assemble(self, source, target):
        tool = self.tools["ml64" if self.arch == "x64" else "ml"]
        line = [tool, "/nologo", "/c", "/Zi", f"/Fo{target}"] + ([] if self.arch == "x64" else ["/safeseh"]) + [source]
        result = subprocess.run(line, capture_output=True, text=True, errors="replace", env=self.environment)
        if result.returncode:
            print(result.stdout[-4000:] + result.stderr[-2000:])
            sys.exit(f"windows.py: {os.path.relpath(source, ROOT)} didn't assemble")

    def run(self, name, arguments, cwd=None):
        return subprocess.run([self.tools[name]] + arguments, capture_output=True, text=True, errors="replace",
                              env=self.environment, cwd=cwd)


# ---- the build ----

def stem(path):
    """An object's name: the path from the root, its separators made underscores."""
    return os.path.relpath(path, ROOT).replace(os.sep, "_").replace("/", "_").rsplit(".", 1)[0]


def unit_options(toolchain, unit, extra_includes):
    source = os.path.join(ROOT, *unit.path.split("/"))
    settings = unit.settings
    cpp = source.endswith(".cpp") or settings.get("CompileAs") == "CompileAsCpp"
    options = toolchain.options(cpp)
    options.defines = project.split_list(settings.get("PreprocessorDefinitions", ""))
    options.includes = [path_of(folder) for folder in project.split_list(settings.get("AdditionalIncludeDirectories",
                                                                                         ""))] + extra_includes
    options.forced = [path_of(path) for path in project.split_list(settings.get("ForcedIncludeFiles", ""))]
    if settings.get("WarningLevel") == "TurnOffAllWarnings":
        options.warnings = False
    for option in settings.get("AdditionalOptions", "").split():
        if option == "/J":
            options.unsigned_char = True
        elif option.startswith("/"):
            options.extra.append(option)
    return options


def git_text(folder, *arguments):
    result = subprocess.run(["git", "-C", folder] + list(arguments), capture_output=True, text=True)
    return result.stdout.strip() if result.returncode == 0 and result.stdout.strip() else "unknown"


def gtasamf(toolchain, output):
    """gtasamf, the modding framework built into the game (thirdparty/gtasamf, a submodule at a recorded revision):
    its gtasamf_embed library, built by CMake and Ninja with this Visual Studio's cl, static runtime as the game's.
    The game starts and stops it in WinMain (src/Game/win/osw.cpp). Returns the library's path."""
    source = os.path.join(ROOT, "thirdparty", "gtasamf")
    if not os.path.exists(os.path.join(source, "CMakeLists.txt")):
        sys.exit("windows.py: thirdparty/gtasamf is empty: git submodule update --init thirdparty/gtasamf")
    folder = os.path.join(output, "gtasamf")
    for line in (["cmake", "-S", source, "-B", folder, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                  "-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl", "-DGTASAMF_EMBED_ONLY=ON"],
                 ["cmake", "--build", folder]):
        result = subprocess.run(line, capture_output=True, text=True, errors="replace", env=toolchain.environment)
        if result.returncode:
            print(result.stdout[-4000:] + result.stderr[-2000:])
            sys.exit("windows.py: gtasamf didn't build")
    print(f"gtasamf {git_text(source, 'rev-parse', '--short=12', 'HEAD')} (thirdparty/gtasamf), embedded")
    return os.path.join(folder, "core", "gtasamf_embed.lib")


def build(args):
    arch = args.arch
    platform = PLATFORMS[arch]
    windows_libs.ensure()
    toolchain = Toolchain(arch, args.jobs)
    output = os.path.abspath(args.out or os.path.join(ROOT, "build", f"windows-{arch}"))
    obj = os.path.join(output, "obj")
    os.makedirs(obj, exist_ok=True)
    print(f"{arch}: {toolchain.description}, Windows SDK {toolchain.sdk}")

    projects = project.projects("Normal", platform)
    # the project's IncludePath additions (D3DX's headers), which MSBuild searches after the INCLUDE folders
    extra_includes = []
    for part in project.split_list(projects["gtasa"].properties.get("IncludePath", "")):
        if part != "$(IncludePath)":
            extra_includes.append(path_of(part))
    units = project.units("Normal", platform, kinds=("ClCompile",))
    jobs = []
    for unit in units:
        source = os.path.join(ROOT, *unit.path.split("/"))
        # by project too: rq_gles2's and rq_vulkan's RQBackendTable.cpp are two objects
        options = unit_options(toolchain, unit, extra_includes)
        # the unit that starts gtasamf: its header, and the build's version and commit for its declared identity
        if unit.path.endswith("src/Game/win/osw.cpp"):
            options.includes.append(os.path.join(ROOT, "thirdparty", "gtasamf", "include"))
            options.defines += [f'GTASA_VERSION="{git_text(ROOT, "describe", "--tags", "--always", "--dirty")}"',
                                f'GTASA_REVISION="{git_text(ROOT, "rev-parse", "--short=12", "HEAD")}"']
        jobs.append((source, os.path.join(obj, unit.project + "_" + stem(source) + ".obj"), options))
    results = toolchain.compile(jobs, report=True)
    counts = collections.Counter()
    with open(os.path.join(output, "report.tsv"), "w", newline="") as f:
        f.write("file\tresult\twarnings\terrors\tfirst error\n")
        for source, warnings, errors, text in results:
            status = "errors" if errors else "warnings" if warnings else "compiles"
            counts[status] += 1
            first = errors[0].replace("\t", " ") if errors else ""
            f.write(f"{os.path.relpath(source, ROOT)}\t{status}\t{len(warnings)}\t{len(errors)}\t{first}\n")
            if errors:
                print(text[-3000:], end="")
    print(f"{len(results)} files: {counts['compiles']} compile, {counts['warnings']} compile with warnings, "
          f"{counts['errors']} don't compile ({os.path.relpath(os.path.join(output, 'report.tsv'), ROOT)})")
    if counts["errors"]:
        return 1
    objects = [job[1] for job in jobs]
    objects.append(gtasamf(toolchain, output))

    # the dispatcher of the names both renderer sets define (port/windows/renderer's MASM, the platform's)
    for unit in project.units("Normal", platform, kinds=("MASM",)):
        source = os.path.join(ROOT, *unit.path.split("/"))
        target = os.path.join(obj, stem(source) + ".obj")
        toolchain.assemble(source, target)
        objects.append(target)

    # the resources
    resource_units = project.units("Normal", platform, kinds=("ResourceCompile",))
    for unit in resource_units:
        script = os.path.join(ROOT, *unit.path.split("/"))
        target = os.path.join(obj, stem(script) + ".res")
        result = toolchain.run("rc", ["/nologo", f"/fo{target}", os.path.basename(script)], cwd=os.path.dirname(script))
        if result.returncode:
            print(result.stdout[-3000:] + result.stderr[-2000:])
            sys.exit(f"rc failed on {unit.path}")
        objects.append(target)

    definitions = projects["gtasa"].definitions.get("Link", {})
    folders = [path_of(folder) for folder in project.split_list(definitions.get("AdditionalLibraryDirectories", ""))]
    libraries = project.split_list(definitions.get("AdditionalDependencies", "")) + DEFAULT_LIBRARIES
    delayed = project.split_list(definitions.get("DelayLoadDLLs", ""))
    # the project's manifest files (Visual Studio's Manifest AdditionalManifestFiles: gta_sa.manifest, the UTF-8 code
    # page), merged by link into the one it embeds with its own UAC part
    manifests = [path_of(path) for path in project.split_list(
        projects["gtasa"].definitions.get("Manifest", {}).get("AdditionalManifestFiles", ""))]
    exe = os.path.join(output, "gta_sa.exe")
    flags = ["/NOLOGO", f"/MACHINE:{'X64' if arch == 'x64' else 'X86'}", "/SUBSYSTEM:WINDOWS", "/INCREMENTAL:NO",
             "/OPT:REF", "/OPT:ICF", "/DYNAMICBASE", "/NXCOMPAT", "/DEBUG:FULL", f"/PDB:{exe[:-4]}.pdb",
             f"/MAP:{exe[:-4]}.map", f"/OUT:{exe}", "/IGNORE:4217", "/IGNORE:4286"]
    if arch == "x86":
        flags += ["/SAFESEH:NO", "/LARGEADDRESSAWARE"]
    flags += [f"/LIBPATH:{folder}" for folder in folders] + [f"/DELAYLOAD:{name}" for name in delayed]
    flags += ["/MANIFEST:EMBED"] + [f"/MANIFESTINPUT:{path}" for path in manifests]
    rsp = os.path.join(output, "link.rsp")
    with open(rsp, "w", encoding="utf-8", newline="\r\n") as f:
        quoted = [f'{flag.split(":", 1)[0]}:"{flag.split(":", 1)[1]}"'
                  if flag.startswith(("/OUT:", "/MAP:", "/PDB:", "/LIBPATH:", "/MANIFESTINPUT:"))
                  else flag for flag in flags]
        f.write("\n".join(quoted + [f'"{path}"' for path in objects] + libraries) + "\n")
    result = toolchain.run("link", ["@" + rsp])
    log = result.stdout + result.stderr
    with open(os.path.join(output, "link.log"), "w") as f:
        f.write(log)
    if result.returncode:
        print(log[-6000:])
        sys.exit("link failed")
    warnings = [line for line in log.splitlines() if "warning" in line]
    print(f"linked {os.path.relpath(exe, ROOT)} ({len(objects)} objects, {len(warnings)} warnings in link.log)")

    # the DLLs the project copies next to its exe
    for item in project.units("Normal", platform, kinds=("CopyFileToFolders",)):
        source = os.path.join(ROOT, *item.path.split("/"))
        if not os.path.isfile(source):
            sys.exit(f"not there: {item.path} (tools/windows_libs.py)")
        shutil.copy2(source, output)
    if not linksymbols.run(exe):
        return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--arch", choices=sorted(PLATFORMS), default="x64")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--out", help="the output folder (default build/windows-<arch>)")
    args = parser.parse_args()
    if os.name != "nt":
        sys.exit("windows.py builds with MSVC, on Windows")
    return build(args)


if __name__ == "__main__":
    sys.exit(main())
