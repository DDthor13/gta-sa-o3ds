#!/usr/bin/env python3
"""The Windows exes' renderer sources that are written from lists and headers rather than by hand (#4688, #4724), and
the check that the committed ones are current. Nothing here runs at build time: tools/windows.py and ide/vs2025's
solution compile what's committed in port/windows/renderer/, so neither needs Python's help for the renderers.

usage: windowsrender.py          writes them
       windowsrender.py --check  exits 1 naming any committed one that differs from what this would write (CI's
                                 spirv job, on Linux)

The Windows exes link PC's Direct3D 9 driver and RWMBR's (port/linux/renderer: OpenGL on WGL, Vulkan), both
RenderWare drivers, so both define the same names (_rwDeviceGetHandle, RwD3D9SetRenderState, the custom pipelines'
classes...). Each set is compiled with those names made its own in the source: render_set_names.h, forced ahead of
every unit of a set, turns each into <prefix><name> (d3d9_ for the D3D9 units, mbr_ for RWMBR's), and the dispatcher
defines the names themselves, each a jump through a table that the start-up dialog's choice fills (osw.cpp's
PortRenderSetSelect, the D3D9 set's until then). Within RWMBR's set, the render queue's backends (GL ES 2 and Vulkan)
are told apart the same way, by rq/RQBackendNames.h, as on Linux.

From render-sets.txt (the names both sets define: `rename NAME` for each name made a set's own, C names, C++ free
functions, the custom pipelines' classes, CClouds' RenderHorizon; `function X86 X64` for each function dispatched, its
symbol in the x86 and x64 objects; the rest are data, each set's own, but `shared X86 X64`'s, data of a renamed class
that the game sets: one copy, the D3D9 set's):
- render_set_names.h: the renames;
- render_sets_x86.asm, render_sets_x64.asm (MASM: ml, ml64): the dispatcher, a jump through PortRenderSetSlots for
  each function, and each set's row (PortRenderSet_d3d9, PortRenderSet_mbr);
- render_sets.cpp: the renderers osw.cpp's dialog offers (d3d9, opengl, vulkan) and their selection, and the shared
  data's other names (link's /alternatename).
A name both sets define that the list hasn't got stops the link (a duplicate definition); a function the list has that
a set no longer defines, too (an unresolved <prefix>name). The link is the check that the list is complete.

From the committed headers:
- gl_win32.cpp: each function of GLES2/gl2.h (thirdparty/khronos), looked up in the current WGL context on its first
  call (window_win32.cpp's PortWindowGLGetProcAddress);
- vk_win32.cpp: each function of vulkan_core.h and vulkan_win32.h (thirdparty/vulkan-headers-1.4.357), looked up in
  the Vulkan loader on its first call (window_win32.cpp's PortVulkanProcAddress): nothing of vulkan-1.dll is
  imported, so a start on D3D9 or OpenGL never loads it;
- rq_backends.h: the render queue backends linked in (rq/RQBackend.cpp's GTASA_RQ_BACKENDS).

Vulkan's SPIR-V table, vk_spirv_table.cpp, is tools/vkspirv.py's (glslc's), committed beside these.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = os.path.join(ROOT, "port", "windows", "renderer")
LIST = os.path.join(FOLDER, "render-sets.txt")
GL_HEADER = os.path.join(ROOT, "thirdparty", "khronos", "GLES2", "gl2.h")
VULKAN_HEADERS = os.path.join(ROOT, "thirdparty", "vulkan-headers-1.4.357", "vulkan")
SETS = (("d3d9", "d3d9_"), ("mbr", "mbr_"))
# the renderers as osw.cpp's dialog names them (its rendererOptions), and the render queue backend each selects
RENDERERS = (("opengl", "gles2"), ("vulkan", "vulkan"))
BACKENDS = (("gles2", "gles2_"), ("vulkan", "vk_"))


def read_list():
    renames, functions, shared = [], [], []
    with open(LIST) as f:
        for line in f:
            fields = line.split()
            if not fields or fields[0].startswith("#"):
                continue
            if fields[0] == "rename" and len(fields) == 2:
                renames.append(fields[1])
            elif fields[0] == "function" and len(fields) == 3:
                functions.append((fields[1], fields[2]))
            elif fields[0] == "shared" and len(fields) == 3:
                shared.append((fields[1], fields[2]))
            else:
                sys.exit(f"render-sets.txt: can't read {line.strip()!r}")
    return renames, functions, shared


def prefixed(symbol, prefix, renames, x64):
    """A dispatched function's symbol as its set's objects have it: the name of renames in it with the set's prefix.
    A C name has it after x86's underscore; a C++ name, at each renamed name in it (a function's, a class's)."""
    if not symbol.startswith("?"):
        name = symbol if x64 else symbol[1:]
        if name not in renames:
            sys.exit(f"render-sets.txt: {symbol} is no renamed name's")
        return prefix + name if x64 else "_" + prefix + name
    out, count = symbol, 0
    for name in sorted(renames, key=len, reverse=True):
        out, n = re.subn(r"(?<=[?@0-9])" + re.escape(name) + "@", prefix + name + "@", out)
        count += n
    if not count:
        sys.exit(f"render-sets.txt: {symbol} has no renamed name")
    return out


def names_header(renames):
    lines = ["// written by tools/windowsrender.py from render-sets.txt (#4688): the names both renderer sets of the Windows",
             "// exes define (PC's D3D9 driver and RWMBR's), each made the set's own: forced ahead of every unit of a set,",
             "// with GTASA_RENDER_SET_PREFIX its prefix (d3d9_, mbr_), it turns each into <prefix><name>, in the set's",
             "// definitions and its own calls. The names themselves are the dispatcher's (render_sets_x86.asm,",
             "// render_sets_x64.asm), a jump to the selected set's. Without GTASA_RENDER_SET_PREFIX it does nothing.",
             "#pragma once", "", "#if defined(GTASA_RENDER_SET_PREFIX)",
             "#define GTASA_RENDER_SET_CONCAT_(a, b) a##b",
             "#define GTASA_RENDER_SET_CONCAT(a, b) GTASA_RENDER_SET_CONCAT_(a, b)",
             "#define GTASA_RENDER_SET_NAME(name) GTASA_RENDER_SET_CONCAT(GTASA_RENDER_SET_PREFIX, name)", ""]
    lines += [f"#define {name} GTASA_RENDER_SET_NAME({name})" for name in renames]
    lines += ["#endif", ""]
    return "\n".join(lines)


def dispatcher(functions, renames, x64):
    names = sorted(symbol for symbol in (pair[1] if x64 else pair[0] for pair in functions))
    asm = ["; written by tools/windowsrender.py from render-sets.txt (#4688): the functions both renderer sets of the",
           "; Windows exes define, dispatched: each a jump through its slot of PortRenderSetSlots, which holds the D3D9",
           "; set's until render_sets.cpp's PortRenderSetSelect copies another set's row in"]
    if not x64:
        asm += [".686", ".model flat"]
    asm += ["option casemap:none", ""]
    slots = "PortRenderSetSlots" if x64 else "_PortRenderSetSlots"
    size, word, ptr = (8, "dq", "qword") if x64 else (4, "dd", "dword")
    for _, prefix in SETS:
        asm += [f"EXTERN {prefixed(name, prefix, renames, x64)}:PROC" for name in names]
    asm += [f"PUBLIC {name}" for name in names]
    asm += [f"PUBLIC {slots}"] + [f"PUBLIC {'' if x64 else '_'}PortRenderSet_{set_name}" for set_name, _ in SETS]
    asm += ["", ".data", "ALIGN 16", f"{slots} LABEL {ptr}"]
    asm += [f"\t{word} {prefixed(name, SETS[0][1], renames, x64)}" for name in names]
    asm += ["", ".const"]
    for set_name, prefix in SETS:
        asm += ["ALIGN 16", f"{'' if x64 else '_'}PortRenderSet_{set_name} LABEL {ptr}"]
        asm += [f"\t{word} {prefixed(name, prefix, renames, x64)}" for name in names]
    asm += ["", ".code"]
    for i, name in enumerate(names):
        asm += ["ALIGN 16", f"{name} PROC", f"\tjmp {ptr} ptr [{slots} + {size * i}]", f"{name} ENDP"]
    asm += ["", "END", ""]
    return "\n".join(asm)


def selection(count, shared, renames):
    cpp = ["// written by tools/windowsrender.py (#4688): the renderer sets the Windows exes link (PC's D3D9 driver and",
           "// RWMBR's, render_sets_x86.asm's and render_sets_x64.asm's tables), and the choice of one, which osw.cpp's",
           "// device selection makes before RenderWare starts",
           "#include <stdio.h>", "#include <stdlib.h>", "#include <string.h>", ""]
    # the renamed classes' data both sets use (render-sets.txt's shared): the D3D9 set's copy, under every name
    cpp += ["// the data of a renamed class that both sets use (render-sets.txt's shared): one copy, the D3D9 set's, which",
            "// the plain name and RWMBR's (whose units leave it out) are then",
            "#if defined(_M_IX86)"]
    for x64 in (False, True):
        if x64:
            cpp.append("#else")
        for pair in shared:
            symbol = pair[1] if x64 else pair[0]
            target = prefixed(symbol, SETS[0][1], renames, x64)
            for name in (symbol, prefixed(symbol, SETS[1][1], renames, x64)):
                cpp.append(f'#pragma comment(linker, "/alternatename:{name}={target}")')
    cpp += ["#endif", "",
           f"enum {{ SLOTS = {count} }};",
           'extern "C" void *PortRenderSetSlots[SLOTS];']
    cpp += [f'extern "C" void *const PortRenderSet_{set_name}[SLOTS];' for set_name, _ in SETS]
    cpp += ["bool RQSelectBackend(const char *name);", "bool RQBackendWantsVulkanWindow();",
            "void PortWindowUseVulkan(bool vulkan);", "const char *PortRendererFailure();",
            "", "namespace {", "struct Renderer", "{",
            "    const char *name;  // osw.cpp's (its rendererOptions)", "    void *const *row;",
            "    const char *backend;  // the render queue's, for RWMBR's", "};", "const Renderer renderers[] = {",
            '    {"d3d9", PortRenderSet_d3d9, NULL},']
    cpp += [f'    {{"{name}", PortRenderSet_mbr, "{backend}"}},' for name, backend in RENDERERS]
    cpp += ["};", "const Renderer *selected;", "", "const Renderer *Find(const char *name)", "{",
            "    for (unsigned i = 0; i < sizeof(renderers) / sizeof(renderers[0]); i++)",
            "        if (name && strcmp(renderers[i].name, name) == 0)", "            return &renderers[i];",
            "    return NULL;", "}", "}  // namespace", "",
            "// whether this exe has the renderer osw.cpp names (d3d9, opengl, vulkan)",
            'extern "C" int PortRenderSetLinked(const char *name) { return Find(name) != NULL; }', "",
            "// before RwEngineInit: the renderer's set is the one RenderWare's device and the game's D3D9 calls go to",
            'extern "C" int PortRenderSetSelect(const char *name)', "{",
            "    // a window program's stderr goes nowhere: $GTASA_PORT_LOG names a file for the renderers' traces",
            "    static bool logOpened;", '    if (!logOpened && getenv("GTASA_PORT_LOG")) {', "        logOpened = true;",
            '        freopen(getenv("GTASA_PORT_LOG"), "a", stderr);', "        setvbuf(stderr, NULL, _IONBF, 0);",
            "    }",
            "    const Renderer *renderer = Find(name);", "    if (!renderer)", "        return 0;",
            "    if (renderer->backend && !RQSelectBackend(renderer->backend))", "        return 0;",
            "    // the window layer's full-screen window is Vulkan's or GL's (window_win32.cpp's CoverMonitor, #4766)",
            "    if (renderer->backend)", "        PortWindowUseVulkan(RQBackendWantsVulkanWindow());",
            "    memcpy(PortRenderSetSlots, renderer->row, sizeof(PortRenderSetSlots));",
            "    selected = renderer;", '    if (getenv("GTASA_PORT_TRACE"))',
            f'        fprintf(stderr, "renderer: %s ({count} functions dispatched)\\n", name);',
            "    return 1;", "}", "",
            'extern "C" const char *PortRenderSetSelected() { return selected ? selected->name : "d3d9"; }', "",
            "// why RWMBR's renderer didn't start (glue/rwmbr_os.cpp's, #4745), for osw.cpp's note in the dialog; D3D9 "
            "says nothing",
            'extern "C" const char *PortRenderSetFailure()', "{",
            '    return selected && selected->backend ? PortRendererFailure() : "";', "}", ""]
    return "\n".join(cpp)


GL_PROTOTYPE = re.compile(r"^GL_APICALL\s+(.+?)\s*GL_APIENTRY\s+(gl\w+)\s*\((.*?)\);", re.M | re.S)


def gl_stubs():
    """gl_win32.cpp: each function of GLES2/gl2.h, looked up in the current WGL context on its first call.
    glShaderSource gives a GL ES shader without #version a "#version 100" line, which a desktop GL context needs to read
    GLSL ES 1.00 (GL 4.1's ES2_compatibility)."""
    with open(GL_HEADER, encoding="utf-8", errors="replace") as f:
        text = f.read()
    lines = ["// written by tools/windowsrender.py from GLES2/gl2.h (#4688): GL ES 2's functions on a desktop GL context",
             "#include <GLES2/gl2.h>", "#include <stdlib.h>", "#include <string.h>", "",
             "void *PortWindowGLGetProcAddress(const char *name);", "",
             "namespace {", "template <typename Function> Function Look(Function &cached, const char *name)", "{",
             "    if (!cached)", "        cached = (Function)PortWindowGLGetProcAddress(name);", "    return cached;",
             "}", "}  // namespace", "", 'extern "C" {']
    for returns, name, params in GL_PROTOTYPE.findall(text):
        params = " ".join(params.split())
        args = [] if params in ("", "void") else [re.split(r"[\s*]+", p.strip())[-1] for p in params.split(",")]
        call = f"Look(function, \"{name}\")({', '.join(args)})"
        body = f"return {call};" if returns.strip() != "void" else f"{call};"
        if name == "glShaderSource":
            body = ("if (count == 1 && string[0] && strncmp(string[0], \"#version\", 8) != 0) {\n"
                    "        int size = length && length[0] >= 0 ? length[0] : (int)strlen(string[0]);\n"
                    "        char *source = (char *)malloc(size + 14);\n"
                    "        memcpy(source, \"#version 100\\n\", 13);\n"
                    "        memcpy(source + 13, string[0], size);\n"
                    "        source[13 + size] = '\\0';\n"
                    "        const GLchar *sources[1] = {source};\n"
                    "        Look(function, \"glShaderSource\")(shader, 1, sources, NULL);\n"
                    "        free(source);\n"
                    "        return;\n"
                    "    }\n    " + body)
        lines += [f"{returns} GL_APIENTRY {name}({params})", "{",
                  f"    static {returns}(GL_APIENTRY * function)({params});", f"    {body}", "}"]
    lines += ["}", ""]
    return "\n".join(lines)


VK_PROTOTYPE = re.compile(r"^VKAPI_ATTR\s+(.+?)\s+VKAPI_CALL\s+(vk\w+)\s*\((.*?)\);", re.M | re.S)


def vk_stubs():
    """vk_win32.cpp: each Vulkan function of vulkan_core.h and vulkan_win32.h, looked up in vulkan-1.dll on its first
    call."""
    text = ""
    for name in ("vulkan_core.h", "vulkan_win32.h"):
        with open(os.path.join(VULKAN_HEADERS, name), encoding="utf-8", errors="replace") as f:
            text += f.read()
    lines = ["// written by tools/windowsrender.py from vulkan_core.h and vulkan_win32.h (#4724): the Vulkan functions,",
             "// each looked up in the Vulkan loader on its first call: nothing of vulkan-1.dll is imported",
             "#include <windows.h>", "#define VK_USE_PLATFORM_WIN32_KHR", "#include <vulkan/vulkan.h>", "",
             "void *PortVulkanProcAddress(const char *name);", "", 'extern "C" {']
    found = set()
    for returns, name, params in VK_PROTOTYPE.findall(text):
        if name in found:
            continue
        found.add(name)
        params = " ".join(params.split())
        args = [] if params in ("", "void") else [re.split(r"[\s*]+", p.split("[")[0].strip())[-1]
                                                  for p in params.split(",")]
        # the loader's function: not "function", a parameter's name (vkDestroyCuFunctionNVX's)
        call = f"loaded({', '.join(args)})"
        lines += [f"{returns} VKAPI_CALL {name}({params})", "{", f"    static PFN_{name} loaded;",
                  "    if (!loaded)", f'        loaded = (PFN_{name})PortVulkanProcAddress("{name}");',
                  f"    {'return ' if returns.strip() != 'void' else ''}{call};", "}"]
    lines += ["}", ""]
    return "\n".join(lines)


def backends_header():
    listed = " ".join(f'RQ_BACKEND("{name}", {prefix})' for name, prefix in BACKENDS)
    return ("// written by tools/windowsrender.py: the render queue backends the Windows exes link (rq/RQBackend.cpp; on\n"
            "// Linux port/linux/CMakeLists.txt writes its own)\n"
            f"#define GTASA_RQ_BACKENDS {listed}\n")


def outputs():
    renames, functions, shared = read_list()
    if len(set(renames)) != len(renames):
        sys.exit("render-sets.txt: a name renamed twice")
    return {
        "render_set_names.h": names_header(renames),
        "render_sets_x86.asm": dispatcher(functions, renames, False),
        "render_sets_x64.asm": dispatcher(functions, renames, True),
        "render_sets.cpp": selection(len(functions), shared, renames),
        "gl_win32.cpp": gl_stubs(),
        "vk_win32.cpp": vk_stubs(),
        "rq_backends.h": backends_header(),
    }


def main():
    check = "--check" in sys.argv[1:]
    stale = []
    for name, text in outputs().items():
        path = os.path.join(FOLDER, name)
        data = text.encode("utf-8")
        current = open(path, "rb").read() if os.path.isfile(path) else None
        if current == data:
            continue
        if check:
            stale.append(name)
        else:
            with open(path, "wb") as f:
                f.write(data)
            print(f"wrote port/windows/renderer/{name}")
    if stale:
        print("not current (python3 tools/windowsrender.py writes them): " + " ".join(stale))
        return 1
    if check:
        print("port/windows/renderer: the written sources are current")
    return 0


if __name__ == "__main__":
    sys.exit(main())
