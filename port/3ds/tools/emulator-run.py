#!/usr/bin/env python3
"""Run one 3DSX in an isolated Azahar profile and collect diagnostics.

usage: emulator-run.py --profile AZAHAR_HOME [options] [3DSX]

The default package is build/3ds/gtasa-3ds-citro3d.3dsx and the default
completion marker is "state: GS_FRONTEND". Artifacts are replaced under
build/3ds/emulator/latest. Set DEVKITARM or use --addr2line for fault
resolution. AZAHAR_HOME can supply the profile instead of --profile.

--new-game places the test-new-game marker file in the profile for this run
only and defaults the completion marker to "state: GS_PLAYING_GAME". With the
file present the game also skips cutscenes; --until-control implies --new-game
and waits for "test switch: player control" instead. --hold keeps the run alive
that many seconds after the marker, watching for a guest fault, before the
screenshots. The lock file lives in the main checkout so every worktree shares
it.

--input-script FILE copies FILE to the profile as the test-input script for
this run only and implies --new-game; from the player-control marker on, the
game takes its button and stick states from the script.

--draw-distance SCALE writes SCALE (a decimal number) to the profile as the
draw-distance file for this run only; without it the file is removed, so the
game runs at the desktop draw distance.

The game keeps its log in headless.log and the generation before it in
headless.prev.log. The runner follows both files during the run, so native.log
holds the whole run in order and the marker is found after a rotation.

A scripted run also writes measure.log beside them: a header (build, memory
grant, draw distance, line families), then the script, player control, snap,
start-up table and exit lines, never rotated, at most 2 MiB. The runner removes
a stale copy before the run and saves the file as measure.log next to native.log
when the run wrote one, so a console run and an emulator run of one script give
two files that diff.

A script's soundfile steps write the game's mixed sound to WAV files. The runner
removes stale ones before the run and moves the new ones to sound/ next to
native.log.

--sd-file NAME=HOSTFILE (repeatable) places HOSTFILE as NAME under
sdmc/3ds/gtasa/user/ of the run's profile for this run only; NAME= with no
host file places an empty marker such as flush-explicit. NAME stays inside the
user directory. A file of that name already there is set aside for the run and
put back unchanged afterwards, whatever the game wrote to its replacement.

Every run plays with its own copy of the game's sa.ini, placed like an
--sd-file: the profile's stored file, or the one --sd-file gives, with
Top2DMode set to the mode --top2d names: 0 is 400x240, the default and the
console's own, 1 is 2x anti-aliasing and 2 is 800x240. A profile without the
file gets one that holds only that key. The stored file is put back unchanged,
so nothing the game writes to its settings reaches a later run. summary.json
holds the mode asked and the mode the game logged at boot under "top_screen",
and the run fails when they differ; a script step may change the mode later.
--keep-settings is for a session whose settings are to stay: the game plays
with the stored sa.ini itself and what it writes there is kept, no mode is set
or checked, and the mode logged at boot is only reported. It serves slot 0,
whose stored file the other slots take their settings from.

--repeatable places the repeatable marker (--sd-file repeatable=): the game
seeds its random numbers with fixed values, again at the first frame of a new
game, where the snap counters also restart, so builds whose start-ups differ
in length play alike;
it steps its clock 1/30 s a frame, completes disc reads in the frame and
converts one resource a frame, and each labelled snap of an input script
waits until no model is requested, then freezes the game for 150 frames and
writes its snap line a few frozen frames in, so that
--capture-on 'test input: snap: \\S+ ' captures the same picture whenever the
capture lands in the freeze. The shorter 'snap: \\S+ ' also matches the counter
lines the game writes with each snap, so one snap would give many captures.

--capture-on and --hold-until read every log line that follows the marker's,
also one the game wrote before the hold began, such as a snap a script takes
within a second of player control. Its capture is taken when the hold begins.
The log is read once more when the hold's time is up, so a line of the last
half second counts too. A run passes only when every --capture-on line has its
capture, up to the line that ends the hold. A failed request does not end the
hold: the later lines are still captured and the pictures taken are kept. The
run then fails and names each missing line and its cause: the game had left by
itself, the request failed with no clean exit logged, or the hold ended first.
The last line of the run's output counts the lines matched and captured.
summary.json holds the captures under "log_captures", the count of lines under
"log_captures_matched" and the rest under "log_captures_missing". log-NN is the
position of the line among the matched ones, so a missing capture leaves a gap.
--hold-until REGEX ends the hold at the first such line that
matches, after the --capture-on capture of that line, so a script that ends in
a snap does not wait out the longest --hold. A run whose game leaves by itself,
such as a script's quit step logging "clean exit:", skips the final capture and
passes when its marker was seen, no --capture-on capture is missing and no fault
or other error was found.

--pc-logos places the pc-logos marker (--sd-file pc-logos=): the game shows
the PC's two vendor logos before the title, as the PC game does, about 22 s
more to the menu; without it the game opens on the title.

Up to three runs execute at once, one per slot. A run takes the first free slot
and fails with "holds the lock" when none is free; --wait-lock SECONDS waits for
a slot that long instead, in arrival order: a waiting run registers a ticket
file in build/3ds/.emulator-run.queue and takes a free slot only when no older
live ticket accepts it (--slot N accepts only N). A run without --wait-lock
also leaves a free slot to a live ticket that accepts it. --front sorts a
waiting run before every waiter without it, for a play session started by
hand. The flock on the slot lock files stays the only record of who holds a
slot, so runs of earlier versions, which have no ticket, still work beside
this one. Slot 0 uses the given profile and the lock file of
earlier versions. Slots 1 and 2 use the sibling profiles PROFILE.slot1 and
PROFILE.slot2, created on demand; they link the game data and the texture cache
instead of copying them and have their own user directory. Its settings and
saved games come from a snapshot of slot 0's, kept in PROFILE/slot-seed. A run
of slot 0 takes the snapshot before it places its own files, and a run of
another slot takes it when slot 0 is free and no killed run left files there.
So a slot never gets a file that a run placed in slot 0, nor the settings a
--keep-settings session is changing there. While no snapshot exists yet, a run
of slot 1 or 2 waits for slot 0 to be free, as long as --wait-lock allows, and
fails after that. Azahar binds its
screenshot RPC server to UDP port 45987 with no setting, so slot N moves it to
45987+N with rpc-port-shim.c. Without --output a slot above 0 writes its
artifacts to build/3ds/emulator/latest-slotN.

Each capture writes screens.png, top.png and bottom.png. In the 400-pixel top
screen modes they come from Azahar's screenshot: 400x480, 400x240 and 320x240.
Azahar shows only the left 400 columns of the 800x240 top screen mode, so in
that mode the runner reads the frame the game presented from the game's memory:
top.png is 800x240 and screens.png is 800x480, with the bottom screen centred
below. A pixel of that top screen is half as wide as it is tall on the
console. The read counts only when the game presented no frame during it and
is repeated otherwise, so the capture fails when no such read succeeds.

--present N|auto shows the run for a screen recording, on macOS only. Azahar's
window comes to the front at the left of the free area of the display that
holds the menu bar, its content 40 points below the top of that area, with the
status bar hidden. Both screens are drawn without smoothing at N times their
pixels: the top screen at 0,0 and the bottom screen at 40N,240N, in display
pixels from the top-left corner of the window's content. With --top-only the
window ends below the top screen. auto is the largest N whose window fits the
free area, read when the run starts; a given N that does not fit, or whose
window would be smaller than the 400x480 points Azahar keeps, is refused.
--behind leaves the window behind the others, for a rehearsal. The run is
muted unless --sound is given, and the settings the option changes are put back
after the run. Azahar shows only the left half of the 800x240 top screen mode,
so a presented run needs --top2d 0 and fails unless the game logs that mode at
boot, or when a script step changes it to 800x240. It also needs --slot 1 or
above: a run starting in another slot copies slot 0's emulator settings.

summary.json holds the rectangles under "presentation" and, under "timeline",
the wall-clock time of the launch, the marker, each script step and snap, and
the end. A step's time is the game's own log time moved to the host clock at
the log writes around it, so it is exact while the emulator keeps full speed
and approximate between two writes otherwise. A capture of a presented run
keeps one pixel of each block and so matches other runs.
"""

import argparse
import binascii
import bisect
import contextlib
import ctypes
import datetime
import fcntl
import fnmatch
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
from time import time_ns
import zlib

def main_checkout_root(root):
    # Resolve the main checkout root so worktrees share lock files
    git = root / ".git"
    if git.is_dir():
        return root
    try:
        text = git.read_text(encoding="utf-8").strip()
        if not text.startswith("gitdir:"):
            return root
        gitdir = (root / text[len("gitdir:"):].strip()).resolve()
        common = gitdir / "commondir"
        common_dir = (gitdir / common.read_text(encoding="utf-8").strip()).resolve() if common.is_file() else gitdir
    except OSError:
        return root
    return common_dir.parent if common_dir.name == ".git" else root


ROOT = Path(__file__).resolve().parents[3]
DEFAULT_ROM = ROOT / "build" / "3ds" / "gtasa-3ds-citro3d.3dsx"
DEFAULT_OUTPUT = ROOT / "build" / "3ds" / "emulator" / "latest"
LOCK_PATH = main_checkout_root(ROOT) / "build" / "3ds" / ".emulator-run.lock"
RPC_ADDRESS = ("127.0.0.1", 45987)
# Allow three concurrent slots with separate locks, profiles, and ports
SLOT_COUNT = 3
SLOT_POLL_SECONDS = 1.0
# Order waiting runs via queue ticket files
QUEUE_NAME = ".emulator-run.queue"
TICKET_PATTERN = re.compile(r"^([01])-(\d{20})-(\d+)-(any|\d+)$")
TICKET_TRIES = 8
SHIM_SOURCE = Path(__file__).resolve().with_name("rpc-port-shim.c")
RUN_RECORD = "emulator-run.json"
# Suffix of an original profile file set aside while a run's copy replaces it.
SAVED_SUFFIX = ".before-run"
COPIED_DIRECTORIES = ("config", "sysdata", "nand", "shaders")
COPY_LIMIT = 64 * 1024 * 1024
SEED_FILES = ("sa.ini", "gta_sa.set", "GTASAsf*.b")
# Inside the main profile: its settings and saves as the other slots get them
SEED_SNAPSHOT = "slot-seed"
# A run waiting for the first snapshot holds its slot, so it looks often
SEED_POLL_SECONDS = 0.2
RPC_VERSION = 2
RPC_READ_MEMORY = 1
RPC_PROCESS_LIST = 3
RPC_SELECT_PROCESS = 4
RPC_TAKE_SCREENSHOT = 5
RPC_READ_SCREENSHOT = 6
RPC_RAW_RGB = 2
RPC_MAX_READ = 32 * 1024
# Pages where the game may map the display service's shared memory
DISPLAY_PAGES = range(0x10000000, 0x10008000, 0x1000)
# The top screen's record in it: the slot last presented, then two frame slots
TOP_RECORD = 0x200
TOP_RECORD_BYTES = 60
LINEAR_HEAPS = ((0x14000000, 0x1C000000), (0x30000000, 0x40000000))
WIDE_COLUMNS = 800
WIDE_BYTES = WIDE_COLUMNS * 240 * 3
WIDE_TRIES = 12
# How long a wide read waits for the game's next frame before it starts
PRESENT_WAIT_SECONDS = 0.05
# A slower step of a wide read could hide two presented frames
STEADY_STEP_SECONDS = 0.025
# Points left above the content of a presented window for its title bar
PRESENT_TITLE_ROOM = 40
PRESENT_LARGEST = 16
# Azahar keeps its window at least this large, in points
PRESENT_SMALLEST = (400, 480)
SETTINGS_FILE = "sa.ini"
# The game's names of the top screen modes 0, 1 and 2
TOP_MODES = ("400x240", "2xAA", "800x240")
TOP_MODE_KEY = re.compile(rb"^([ \t]*Top2DMode[ \t]*=)[^\r\n]*", re.MULTILINE)
PORT_SECTION = re.compile(rb"^[ \t]*\[Port\][ \t]*\r?\n", re.MULTILINE)
TOP_MODE_LINE = re.compile(r"^\[\d+\] top2d: mode=(\S+)", re.MULTILINE)
STAMPED_LINE = re.compile(r"^\[(\d+)\] (.*)$")
STEP_LINE = re.compile(r"^test input: step: (\d+) t=(\d+) ")
SNAP_LINE = re.compile(r"^test input: snap: (\S+) ")
USER_DIRECTORY = Path("3ds/gtasa/user")
NATIVE_LOG = Path("3ds/gtasa/user/headless.log")
PREVIOUS_NATIVE_LOG = Path("3ds/gtasa/user/headless.prev.log")
# Unrotated measurement log written by scripted runs
MEASURE_LOG = Path("3ds/gtasa/user/measure.log")
# WAV files written by the soundfile script command
SOUND_DIRECTORY = Path("3ds/gtasa/user/Sound")
LOG_GAP_LINE = b"[runner] native log gap: rotated more than once between reads\n"
CONTROL_MARKER = "test switch: player control"
NEW_GAME_MARKER = Path("3ds/gtasa/user/test-new-game")
INPUT_SCRIPT = Path("3ds/gtasa/user/test-input")
DRAW_DISTANCE_FILE = Path("3ds/gtasa/user/draw-distance")


def is_linux():
    return sys.platform.startswith("linux")


AZAHAR_DATA = Path(".local/share/azahar-emu") if is_linux() else Path("Library/Application Support/Azahar")
AZAHAR_CONFIG = Path(".config/azahar-emu") if is_linux() else AZAHAR_DATA / "config"
_LINUX_LAUNCHERS = {}
FAULT_TYPE = re.compile(r"Exception Type:\s*([^\r\n]+)", re.IGNORECASE)
FAULT_PC = re.compile(r"\bPC\s+0x([0-9a-fA-F]+)(?=\s|$)", re.MULTILINE)
UNMAPPED = re.compile(r"unmapped ((?:Read|Write)\w+)[^@\r\n]*@ 0x([0-9a-fA-F]+)[^\r\n]*? at PC 0x([0-9a-fA-F]+)")
CPU_JIT = re.compile(r"Core_UseCpuJit:\s*(true|false)")


def default_app():
    if not is_linux():
        return Path.home() / "Applications" / "Azahar.app"
    discovered = shutil.which("azahar")
    if discovered:
        return Path(discovered)
    for candidate in (Path.home() / ".local" / "bin" / "azahar", Path("/usr/local/bin/azahar"), Path("/usr/bin/azahar")):
        if candidate.is_file():
            return candidate
    return Path.home() / ".local" / "bin" / "azahar"


def is_valid_app(app):
    if (app / "Contents" / "MacOS" / "azahar").is_file():
        return True
    return is_linux() and app.is_file()


class RunnerError(Exception):
    pass


class RPCError(RunnerError):
    pass


def _linux_exe_name(pid):
    try:
        return os.path.basename(os.readlink(f"/proc/{pid}/exe"))
    except OSError:
        return ""


def azahar_processes():
    output = subprocess.check_output(["ps", "-axo", "pid=,comm="], text=True)
    processes = {}
    linux = is_linux()
    for line in output.splitlines():
        fields = line.strip().split(None, 1)
        if len(fields) != 2:
            continue
        pid = int(fields[0])
        command = fields[1].rstrip()
        if command == "azahar" or command.lower().endswith("/azahar.app/contents/macos/azahar"):
            processes[pid] = command
        elif linux and (os.path.basename(command) == "azahar"
                        or (command == "AppRun.wrapped" and _linux_exe_name(pid) == "azahar")):
            processes[pid] = command
    return processes


def process_environment(pid):
    if is_linux():
        # Read process environment variables from /proc on Linux
        try:
            data = Path(f"/proc/{pid}/environ").read_bytes()
        except OSError:
            return None
        environment = {}
        for field in data.split(b"\0"):
            if not field:
                continue
            key, separator, value = field.decode("utf-8", errors="replace").partition("=")
            if separator:
                environment[key] = value
        return environment
    # Parse KERN_PROCARGS2: argc, executable path, arguments, then environment
    libc = ctypes.CDLL(None, use_errno=True)
    mib = (ctypes.c_int * 3)(1, 49, pid)
    size = ctypes.c_size_t(0)
    if libc.sysctl(mib, 3, None, ctypes.byref(size), None, 0):
        return None
    buffer = ctypes.create_string_buffer(size.value)
    if libc.sysctl(mib, 3, buffer, ctypes.byref(size), None, 0):
        return None
    data = buffer.raw[:size.value]
    argc = struct.unpack_from("i", data)[0]
    fields = data[4:].split(b"\0")[1:]
    while fields and not fields[0]:
        fields.pop(0)
    environment = {}
    for field in fields[argc:]:
        if not field:
            break
        key, _, value = field.decode("utf-8", errors="replace").partition("=")
        environment[key] = value
    return environment


def azahar_homes():
    # pid -> HOME of each Azahar process, None when it cannot be read
    homes = {}
    for pid in azahar_processes():
        environment = process_environment(pid)
        homes[pid] = environment.get("HOME") if environment else None
    return homes


def wait_for_exit(pid, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if pid not in azahar_processes():
            return True
        time.sleep(0.1)
    return pid not in azahar_processes()


def _reap_linux_launcher(pid):
    launcher = _LINUX_LAUNCHERS.pop(pid, None)
    if launcher is None:
        return
    try:
        launcher.wait(timeout=3)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(launcher.pid, signal.SIGTERM)
        except OSError:
            pass
        try:
            launcher.wait(timeout=2)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(launcher.pid, signal.SIGKILL)
            except OSError:
                pass
            launcher.wait(timeout=2)


def close_emulator(pid, log):
    processes = azahar_processes()
    if pid is None or pid not in processes:
        _reap_linux_launcher(pid)
        return
    if is_linux():
        # Terminate Azahar directly using POSIX signals on Linux
        try:
            os.kill(pid, signal.SIGTERM)
        except ProcessLookupError:
            _reap_linux_launcher(pid)
            return
        if wait_for_exit(pid, 5):
            _reap_linux_launcher(pid)
            return
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            _reap_linux_launcher(pid)
            return
        if not wait_for_exit(pid, 5):
            raise RunnerError(f"Azahar process {pid} did not close")
        _reap_linux_launcher(pid)
        return
    try:
        # quits exactly this process, as other instances may be running
        # a method without arguments is read as a property in JXA, so it has no parentheses
        script = 'ObjC.import("AppKit"); try { $.NSRunningApplication.runningApplicationWithProcessIdentifier(%d).terminate } catch (error) { "no application for the process" }' % pid
        result = subprocess.run(
            ["osascript", "-l", "JavaScript", "-e", script],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=5,
        )
        log.write(result.stdout)
        log.flush()
    except subprocess.TimeoutExpired:
        log.write("AppleScript quit timed out; terminating Azahar\n")
        log.flush()
    if wait_for_exit(pid, 5):
        return
    os.kill(pid, signal.SIGTERM)
    if wait_for_exit(pid, 3):
        return
    os.kill(pid, signal.SIGKILL)
    if not wait_for_exit(pid, 5):
        raise RunnerError(f"Azahar process {pid} did not close")


def set_ini_values(path, values):
    lines = path.read_text(encoding="utf-8").splitlines(keepends=True) if path.exists() else []
    remaining = dict(values)
    section = None
    for index, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            section = stripped[1:-1]
            continue
        if section is None or "=" not in line:
            continue
        key = line.split("=", 1)[0].strip()
        setting = (section, key)
        if setting in remaining:
            ending = "\n" if line.endswith("\n") else ""
            value = remaining.pop(setting)
            # A value of None removes the key from the file
            lines[index] = "" if value is None else f"{key}={value}{ending}"
    for (wanted_section, key), value in remaining.items():
        if value is None:
            continue
        header = f"[{wanted_section}]"
        try:
            section_index = next(i for i, line in enumerate(lines) if line.strip() == header)
        except StopIteration:
            if lines and not lines[-1].endswith("\n"):
                lines[-1] += "\n"
            if lines:
                lines.append("\n")
            lines.extend([header + "\n", f"{key}={value}\n"])
            continue
        insert_at = section_index + 1
        while insert_at < len(lines) and not lines[insert_at].lstrip().startswith("["):
            insert_at += 1
        lines.insert(insert_at, f"{key}={value}\n")
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".runner-tmp")
    temporary.write_text("".join(lines), encoding="utf-8")
    os.replace(temporary, path)


def get_ini_values(path, settings):
    # The value of each (section, key) in the file, None for a key it lacks
    values = dict.fromkeys(settings)
    section = None
    for line in path.read_text(encoding="utf-8").splitlines() if path.exists() else []:
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            section = stripped[1:-1]
        elif section is not None and "=" in line:
            key, value = line.split("=", 1)
            if (section, key.strip()) in values:
                values[(section, key.strip())] = value
    return values


def main_display():
    # Display with the menu bar: points from its top-left corner, pixels per point
    script = ("ObjC.import('AppKit'); var s = $.NSScreen.screens.objectAtIndex(0), f = s.frame, v = s.visibleFrame; "
              "JSON.stringify([s.backingScaleFactor, f.size.width, f.size.height, v.origin.x, v.origin.y, "
              "v.size.width, v.size.height])")
    try:
        output = subprocess.check_output(["osascript", "-l", "JavaScript", "-e", script], text=True, timeout=30)
        scale, width, height, left, bottom, free_width, free_height = json.loads(output)
    except (OSError, subprocess.SubprocessError, ValueError) as error:
        raise RunnerError(f"cannot read the size of the main display: {error}")
    return {"scale": scale, "width": int(width), "left": int(left), "top": int(height - bottom - free_height),
            "free_width": int(free_width), "free_height": int(free_height)}


def plan_presentation(multiple, display, top_only=False):
    # Where a presented run draws the screens; multiple None takes the largest that fits
    shown = "the top screen" if top_only else "both screens"

    def content(times):
        rows = 240 if top_only else 480
        return math.ceil(400 * times / display["scale"]), math.ceil(rows * times / display["scale"])

    def fits(times):
        width, height = content(times)
        return width <= display["free_width"] and height + PRESENT_TITLE_ROOM <= display["free_height"]

    def kept(times):
        # A window Azahar enlarges would show more than the plan says
        width, height = content(times)
        return width >= PRESENT_SMALLEST[0] and height >= PRESENT_SMALLEST[1]

    free = f"{display['free_width']}x{display['free_height']} points"
    if multiple is None:
        multiple = max((times for times in range(1, PRESENT_LARGEST + 1) if fits(times) and kept(times)), default=None)
        if multiple is None:
            raise RunnerError(f"the display's free area of {free} is too small to present {shown}")
    else:
        width, height = content(multiple)
        if not fits(multiple):
            raise RunnerError(f"--present {multiple} needs {width}x{height + PRESENT_TITLE_ROOM} points for {shown} "
                              f"and the display has {free} free")
        if not kept(multiple):
            raise RunnerError(f"--present {multiple} gives {shown} a window of {width}x{height} points, and Azahar "
                              f"keeps its window at least {PRESENT_SMALLEST[0]}x{PRESENT_SMALLEST[1]} points")
    width, height = content(multiple)
    return {
        "multiple": multiple,
        "top_only": top_only,
        # Pixels from the top-left corner of the window's content: x, y, width, height
        "top": [0, 0, 400 * multiple, 240 * multiple],
        # With the top screen only, this lies below the window's edge
        "bottom": [40 * multiple, 240 * multiple, 320 * multiple, 240 * multiple],
        # The window's content on the display, in points from its top-left corner
        "content": [display["left"], display["top"] + PRESENT_TITLE_ROOM, width, height],
        "pixels_per_point": display["scale"],
        "display_width": display["width"],
    }


def window_geometry(x, y, width, height, display_width):
    # Qt's saved window place: frame, normal place, screen, two states, display width, content
    content = struct.pack(">4i", x, y, x + width - 1, y + height - 1)
    frame = struct.pack(">4i", x, y - PRESENT_TITLE_ROOM, x + width - 1, y + height - 1)
    data = struct.pack(">IHH", 0x1D9D0CB, 3, 0) + frame + content + struct.pack(">iBBi", 0, 0, 0, display_width) + content
    return "@ByteArray(" + "".join(f"\\x{byte:x}" for byte in data) + ")"


def presentation_settings(plan, sound=False):
    # The profile values of a presented run, with the flags that put them in force
    values = {
        # Azahar's custom layout takes both screens as pixel rectangles
        ("Layout", "layout_option"): "6",
        ("Layout", "custom_second_layer_opacity"): "100",
        ("Layout", "filter_mode"): "false",
        ("UI", "fullscreen"): "false",
        ("UI", "singleWindowMode"): "true",
        ("UI", "showStatusBar"): "false",
        ("Audio", "volume"): "1" if sound else "0",
    }
    for screen in ("top", "bottom"):
        for part, value in zip(("x", "y", "width", "height"), plan[screen]):
            values[("Layout", f"custom_{screen}_{part}")] = str(value)
    values.update({(section, key + "\\default"): "false" for section, key in values})
    values[("UI", "UILayout\\geometry")] = window_geometry(*plan["content"], plan["display_width"])
    return values


def with_top_mode(data, mode):
    # The game's settings text with the top screen mode set
    # - the game looks for this key in the Port section
    value = b"%d" % mode
    changed, count = TOP_MODE_KEY.subn(rb"\g<1>" + value, data)
    if count:
        return changed
    ending = b"\r\n" if b"\r\n" in data else b"\n"
    if data and not data.endswith(b"\n"):
        data += ending
    line = b"Top2DMode=" + value + ending
    section = PORT_SECTION.search(data)
    if section:
        return data[:section.end()] + line + data[section.end():]
    return data + b"[Port]" + ending + line


def run_files(profile, sd_files, output, top_mode):
    # The run's own copy of the game's settings joins the files placed for it
    # - so the mode a run shows never depends on what an earlier run stored
    files = dict(sd_files)
    source = files[SETTINGS_FILE] if SETTINGS_FILE in files else sd_file_target(profile, SETTINGS_FILE)
    data = source.read_bytes() if source is not None and source.is_file() else b""
    files[SETTINGS_FILE] = output / SETTINGS_FILE
    files[SETTINGS_FILE].write_bytes(with_top_mode(data, top_mode))
    return list(files.items())


def check_top_mode(text, booted, asked, presented=False):
    # Fail a run that booted in another top screen mode than it asked for
    # - a presented run also needs its top screen whole in the window throughout
    modes = TOP_MODE_LINE.findall(text)
    if modes and modes[0] != asked:
        raise RunnerError(f"the game booted with the top screen in the {modes[0]} mode, and the run asked for {asked}")
    if presented and "800x240" in modes:
        raise RunnerError("the game changed the top screen to the 800x240 mode, of which Azahar shows the left half")
    if presented and booted and not modes:
        raise RunnerError("the game did not log its top screen mode, so the presented picture is not known to be whole")


def keep_settings(profile, settings):
    # Record the profile values a run replaces, so that they outlive a killed run
    saved = get_ini_values(profile / AZAHAR_CONFIG / "qt-config.ini", settings)
    write_run_record(profile, settings=[[section, key, value] for (section, key), value in saved.items()])


def restore_settings(profile):
    # Put back the values a run recorded; returns how many
    record = read_run_record(profile)
    saved = record.pop("settings", None)
    if not isinstance(saved, list):
        return 0
    values = {(entry[0], entry[1]): entry[2] for entry in saved if isinstance(entry, list) and len(entry) == 3}
    set_ini_values(profile / AZAHAR_CONFIG / "qt-config.ini", values)
    (profile / RUN_RECORD).write_text(json.dumps(record) + "\n", encoding="utf-8")
    return len(values)


def configure_profile(profile, mode, factor_3d=None, render_3d=None, presented=None):
    config = profile / AZAHAR_CONFIG / "qt-config.ini"
    values = {
        ("Core", "use_cpu_jit"): "true" if mode == "jit" else "false",
        ("Core", "use_cpu_jit\\default"): "false",
        ("Debugging", "enable_rpc_server"): "true",
        ("Debugging", "enable_rpc_server\\default"): "false",
        ("Miscellaneous", "check_for_update_on_start"): "false",
        ("Miscellaneous", "check_for_update_on_start\\default"): "false",
        ("UI", "confirmClose"): "false",
        ("UI", "confirmClose\\default"): "false",
        ("UI", "firstStart"): "false",
        ("UI", "firstStart\\default"): "false",
        ("UI", "pauseWhenInBackground"): "false",
        ("UI", "pauseWhenInBackground\\default"): "false",
        ("Layout", "layout_option"): "0",
        ("Layout", "layout_option\\default"): "false",
        ("Layout", "screen_gap"): "0",
        ("Layout", "screen_gap\\default"): "false",
        ("Layout", "swap_screen"): "false",
        ("Layout", "swap_screen\\default"): "false",
        ("Layout", "upright_screen"): "false",
        ("Layout", "upright_screen\\default"): "false",
        ("Renderer", "resolution_factor"): "1",
        ("Renderer", "resolution_factor\\default"): "false",
    }
    if factor_3d is not None:
        values[("Layout", "factor_3d")] = str(factor_3d)
        values[("Layout", "factor_3d\\default")] = "false"
    if render_3d is not None:
        values[("Layout", "render_3d")] = str(render_3d)
        values[("Layout", "render_3d\\default")] = "false"
    values.update(presented or {})
    set_ini_values(config, values)


def set_new_game_marker(profile, enabled):
    marker = profile / AZAHAR_DATA / "sdmc" / NEW_GAME_MARKER
    if enabled:
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.write_text("", encoding="utf-8")
    else:
        marker.unlink(missing_ok=True)


def set_input_script(profile, source):
    target = profile / AZAHAR_DATA / "sdmc" / INPUT_SCRIPT
    if source:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    else:
        target.unlink(missing_ok=True)


def set_draw_distance(profile, text):
    target = profile / AZAHAR_DATA / "sdmc" / DRAW_DISTANCE_FILE
    if text is not None:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text + "\n", encoding="utf-8")
    else:
        target.unlink(missing_ok=True)


def check_sd_name(name):
    # Require a plain relative path confined inside user directory
    parts = name.split("/")
    if not name or "\\" in name or "\0" in name or any(part in ("", ".", "..") for part in parts):
        raise ValueError(f"NAME must be a relative path inside the user directory: {name!r}")
    return name


def parse_sd_file(text):
    # NAME=HOSTFILE; an empty HOSTFILE places an empty file
    name, separator, host = text.partition("=")
    if not separator:
        raise argparse.ArgumentTypeError(f"--sd-file needs NAME=HOSTFILE: {text!r}")
    try:
        check_sd_name(name)
    except ValueError as error:
        raise argparse.ArgumentTypeError(str(error))
    if not host:
        return name, None
    source = Path(host).expanduser().resolve()
    if not source.is_file():
        raise argparse.ArgumentTypeError(f"--sd-file host file does not exist: {source}")
    return name, source


def sd_file_target(profile, name):
    user = (profile / AZAHAR_DATA / "sdmc" / USER_DIRECTORY).resolve()
    target = user / check_sd_name(name)
    parent = target.parent.resolve()
    if parent != user and user not in parent.parents:
        raise RunnerError(f"SD file {name!r} leaves the user directory through a link")
    return target


def read_run_record(profile):
    try:
        record = json.loads((profile / RUN_RECORD).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return record if isinstance(record, dict) else {}


def write_run_record(profile, **fields):
    record = read_run_record(profile)
    record.update(fields)
    profile.mkdir(parents=True, exist_ok=True)
    (profile / RUN_RECORD).write_text(json.dumps(record) + "\n", encoding="utf-8")


def saved_original(target):
    # where a file that existed before the run waits while the run's copy takes its place
    return target.with_name(target.name + SAVED_SUFFIX)


def remove_run_files(profile):
    # the files and the Azahar process a run recorded; returns the file names removed
    # a file the run replaced is put back from its saved original
    removed = []
    files = read_run_record(profile).get("files")
    for name in files if isinstance(files, list) else []:
        try:
            target = sd_file_target(profile, name)
        except (RunnerError, ValueError, OSError):
            continue
        if target.is_file() or target.is_symlink():
            target.unlink()
            removed.append(name)
        saved = saved_original(target)
        if saved.is_file() or saved.is_symlink():
            saved.rename(target)
    (profile / RUN_RECORD).unlink(missing_ok=True)
    return removed


class NewGameSwitch:
    # Marker present only inside the block; absent before and after.
    # Files added with --sd-file follow the same rule, recorded for recovery.
    def __init__(self, profile, enabled, input_script=None, draw_distance=None, sd_files=()):
        self.profile = profile
        self.enabled = enabled
        self.input_script = input_script
        self.draw_distance = draw_distance
        self.sd_files = list(sd_files)
        self.created = []

    def __enter__(self):
        set_new_game_marker(self.profile, self.enabled)
        set_input_script(self.profile, self.input_script)
        set_draw_distance(self.profile, self.draw_distance)
        write_run_record(self.profile, pid=None, files=[name for name, _ in self.sd_files])
        for name, source in self.sd_files:
            target = sd_file_target(self.profile, name)
            directory = target.parent
            while not directory.exists():
                self.created.append(directory)
                directory = directory.parent
            target.parent.mkdir(parents=True, exist_ok=True)
            # Keep the first original: a copy left by a killed run is not one
            saved = saved_original(target)
            if (target.is_file() or target.is_symlink()) and not (saved.is_file() or saved.is_symlink()):
                target.rename(saved)
            if source is None:
                target.write_bytes(b"")
            else:
                shutil.copyfile(source, target)
        return self

    def __exit__(self, *_):
        set_new_game_marker(self.profile, False)
        set_input_script(self.profile, None)
        set_draw_distance(self.profile, None)
        restore_settings(self.profile)
        remove_run_files(self.profile)
        for directory in self.created:
            try:
                directory.rmdir()
            except OSError:
                pass


def wall_clock():
    return time_ns() / 1e9


def read_snapshot(path):
    # file identity, contents and time of last change from one open
    # - the time is read last, so nothing read was written after it
    try:
        with path.open("rb") as handle:
            inode, data = os.fstat(handle.fileno()).st_ino, handle.read()
            return inode, data, os.fstat(handle.fileno()).st_mtime
    except OSError:
        return None, b"", None


class NativeLogTail:
    # Join rotated log generations into one ordered byte stream
    # - the game keeps two generations, so a third is deleted
    # - every poll appends only what was not seen before
    def __init__(self, current, previous):
        self.current = current
        self.previous = previous
        self.stream = bytearray()
        self.generation = 0
        self.inode = None
        self.gaps = 0
        self.decoded = ""
        self.decoded_size = -1
        # (stream length, wall-clock time) each time the stream grew
        self.sightings = []

    def poll(self):
        length = len(self.stream)
        changed = self.read()
        if len(self.stream) != length:
            now = wall_clock()
            self.sightings.append((len(self.stream), now if changed is None else min(changed, now)))

    def read(self):
        # Append what is new; returns when the current file last changed
        inode, current, changed = read_snapshot(self.current)
        known = bytes(self.stream[len(self.stream) - self.generation:])
        replaced = self.inode is not None and inode is not None and inode != self.inode
        if current.startswith(known) and not replaced:
            self.stream += current[self.generation:]
            self.generation = len(current)
            self.inode = inode if inode is not None else self.inode
            return changed
        # rotated: finish the old generation from the previous file
        _, previous, _ = read_snapshot(self.previous)
        if previous.startswith(known):
            self.stream += previous[self.generation:]
        else:
            self.gaps += 1
            self.stream += LOG_GAP_LINE
            if previous and previous not in self.stream:
                self.stream += previous
        self.stream += current
        self.generation = len(current)
        self.inode = inode
        return changed

    def text(self):
        if self.decoded_size != len(self.stream):
            self.decoded = self.stream.decode("utf-8", errors="replace")
            self.decoded_size = len(self.stream)
        return self.decoded


def run_timeline(stream, sightings, marker, launched, ended):
    # Wall-clock times of the launch, the marker, each script step and snap, and the end
    lines = []
    anchors = []
    end = 0
    pending = list(sightings)
    for raw in bytes(stream).splitlines(keepends=True):
        end += len(raw)
        stamped = STAMPED_LINE.match(raw.decode("utf-8", errors="replace").rstrip("\r\n")) if raw.endswith(b"\n") else None
        # A sighting dates its last stamped line: the game clock had reached it
        while pending and pending[0][0] < end:
            length, seen = pending.pop(0)
            if lines:
                anchors.append((lines[-1][0], seen - lines[-1][0] / 1000))
        if stamped:
            lines.append((int(stamped.group(1)), stamped.group(2)))
    if lines and pending:
        anchors.append((lines[-1][0], pending[-1][1] - lines[-1][0] / 1000))
    # The game clock never gains on the host clock
    # - so a later sighting bounds every earlier one
    for index in range(len(anchors) - 2, -1, -1):
        anchors[index] = (anchors[index][0], min(anchors[index][1], anchors[index + 1][1]))
    stamps = [stamp for stamp, _ in anchors]

    def host_time(stamp):
        after = min(bisect.bisect_left(stamps, stamp), len(anchors) - 1)
        late_stamp, late = anchors[after]
        if after == 0 or late_stamp <= stamp:
            return stamp / 1000 + late
        early_stamp, early = anchors[after - 1]
        return stamp / 1000 + early + (late - early) * (stamp - early_stamp) / (late_stamp - early_stamp)

    def event(name, moment, **details):
        text = datetime.datetime.fromtimestamp(moment).astimezone().isoformat(timespec="milliseconds")
        return {"event": name, "time": text, "seconds": round(moment - launched, 3), **details}

    events = [event("launch", launched)]
    marked = False
    for stamp, text in lines if anchors else []:
        step, snap = STEP_LINE.match(text), SNAP_LINE.match(text)
        if not marked and marker in text:
            marked = True
            events.append(event("marker", host_time(stamp), text=marker))
        elif step:
            events.append(event("step", host_time(stamp), step=int(step.group(1)), script_ms=int(step.group(2))))
        elif snap:
            events.append(event("snap", host_time(stamp), label=snap.group(1)))
    events.append(event("end", ended))
    return events


def after_marker(text, marker):
    # Where the lines after the marker's line begin
    # - the end of the text without a marker, or while its line is unfinished
    found = text.find(marker) if marker else -1
    line_end = text.find("\n", found) if found >= 0 else -1
    return line_end + 1 if line_end >= 0 else len(text)


def matched_lines(text, marker, pattern, stop=None):
    # The finished lines --capture-on asks for, up to the one that ends the hold
    lines = []
    for line in text[after_marker(text, marker):text.rfind("\n") + 1].splitlines():
        if pattern.search(line):
            lines.append(line)
        if stop and stop.search(line):
            break
    return lines


def capture_line(native, line, seconds, log_captures):
    # Capture for one matching log line; returns whether the emulator can take more
    root, _, address, taken, missing = log_captures
    left = game_left(native)
    if left is None:
        directory = root / f"log-{len(taken) + len(missing) + 1:02d}"
        directory.mkdir(parents=True, exist_ok=True)
        try:
            capture_with_retries(directory, address)
            taken.append({"name": directory.name, "seconds": seconds, "line": line})
            return True
        except (RunnerError, OSError) as error:
            with contextlib.suppress(OSError):
                directory.rmdir()
            # The game may have left while the request waited for its answer
            left = game_left(native)
            if left is None:
                missing.append({"line": line, "cause": f"{error}, with no clean exit logged"})
                return False
    missing.append({"line": line, "cause": f"the game had already left by itself (clean exit: {left}); run again or "
                                           "leave more time before the script's quit"})
    return True


def missing_captures(matched, missing):
    # Name each missing line once, the lines of one cause together
    causes = {}
    for entry in missing:
        causes.setdefault(entry["cause"], []).append(repr(entry["line"]))
    return (f"{len(missing)} of {matched} --capture-on captures missing: "
            + "; ".join(f"{', '.join(lines)} ({cause})" for cause, lines in causes.items()))


def hold_run(pid, emulator_log, seconds, native=None, captures=None, log_captures=None, stop=None, marker=None):
    start = time.monotonic()
    deadline = start + seconds
    # Captures tuple stores directory, interval, taken list, and RPC address
    next_capture = captures[1] if captures else None
    # Log captures tuple stores directory, regex, address, taken list, and missing list
    # - the marker's poll may have read later lines too, and they count
    scanned = after_marker(native.text(), marker) if native is not None and (log_captures or stop) else 0

    def ended():
        if find_fault(emulator_log.read_text(encoding="utf-8", errors="replace")):
            return True
        if pid not in azahar_processes():
            raise RunnerError("Azahar exited during the hold")
        return False

    while True:
        # The pass after the deadline only reads the lines of the last wait
        last = time.monotonic() >= deadline
        if native is not None:
            native.poll()
        if native is not None and (log_captures or stop):
            text = native.text()
            end = text.rfind("\n") + 1
            for line in text[scanned:end].splitlines():
                if log_captures and log_captures[1].search(line):
                    answered = capture_line(native, line, round(time.monotonic() - start, 1), log_captures)
                    # A dead emulator would let every further request time out
                    if not answered and (ended() or time.monotonic() >= deadline):
                        return
                # End the hold immediately after capturing the stop-matching line
                if stop and stop.search(line):
                    return
            scanned = max(scanned, end)
        if last or ended():
            return
        if next_capture is not None and time.monotonic() - start >= next_capture:
            directory = captures[0] / f"{int(next_capture):04d}s"
            directory.mkdir(parents=True, exist_ok=True)
            capture_with_retries(directory, captures[3])
            captures[2].append(int(next_capture))
            next_capture += captures[1]
        time.sleep(0.5)


def launch_azahar(app, profile, rom, log, rpc_port=RPC_ADDRESS[1], shim=None, shown=False):
    if is_linux():
        # Launch Azahar on Linux, using xvfb-run when DISPLAY is unset
        env = dict(os.environ)
        env["HOME"] = str(profile)
        env["XDG_CONFIG_HOME"] = str(profile / ".config")
        env["XDG_DATA_HOME"] = str(profile / ".local" / "share")
        env["XDG_CACHE_HOME"] = str(profile / ".cache")
        if shim:
            env["GTASA_RPC_PORT"] = str(rpc_port)
            existing_preload = env.get("LD_PRELOAD", "")
            env["LD_PRELOAD"] = f"{shim}:{existing_preload}" if existing_preload else str(shim)
        if not env.get("DISPLAY"):
            if not shutil.which("xvfb-run"):
                raise RunnerError("DISPLAY is unset and xvfb-run was not found")
            command = ["xvfb-run", "-a", "-s", "-screen 0 800x600x24", str(app), str(rom)]
            env.setdefault("LIBGL_ALWAYS_SOFTWARE", "1")
            env.setdefault("SDL_AUDIODRIVER", "dummy")
        else:
            command = [str(app), str(rom)]
        log.write("Launch: " + " ".join(command) + "\n")
        log.flush()
        known = set(azahar_processes())
        proc = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            started = [pid for pid, home in azahar_homes().items() if pid not in known and home == str(profile)]
            if len(started) == 1:
                _LINUX_LAUNCHERS[started[0]] = proc
                return started[0]
            if len(started) > 1:
                raise RunnerError("more than one Azahar process started for this profile")
            if proc.poll() is not None:
                raise RunnerError(f"Azahar launcher exited with {proc.returncode}; see launcher.log")
            time.sleep(0.1)
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except OSError:
            pass
        raise RunnerError("Azahar did not start within 20s; see launcher.log")
    # Launch a separate Azahar instance and match it by HOME
    # - without -g its window comes to the front
    command = ["open"] + ([] if shown else ["-g"]) + ["-n", "-F", "-a", str(app), "--env", f"HOME={profile}"]
    if shim:
        command += ["--env", f"GTASA_RPC_PORT={rpc_port}", "--env", f"DYLD_INSERT_LIBRARIES={shim}"]
    command += ["--args", str(rom)]
    log.write("Launch: " + " ".join(command) + "\n")
    log.flush()
    known = set(azahar_processes())
    result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=15)
    if result.returncode:
        raise RunnerError(f"open returned {result.returncode}; see launcher.log")
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        started = [pid for pid, home in azahar_homes().items() if pid not in known and home == str(profile)]
        if len(started) == 1:
            return started[0]
        if len(started) > 1:
            raise RunnerError("more than one Azahar process started for this profile")
        time.sleep(0.1)
    raise RunnerError("Azahar did not start; LaunchServices may be showing a modal")


def rpc_port_free(port):
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.bind(("", port))
        return True
    except OSError:
        return False
    finally:
        probe.close()


def build_rpc_shim():
    # Build one shared library per shim hash beside lock files
    source = SHIM_SOURCE.read_bytes()
    suffix = "so" if is_linux() else "dylib"
    library = LOCK_PATH.parent / f"rpc-port-shim-{hashlib.sha256(source).hexdigest()[:8]}.{suffix}"
    if library.is_file():
        return library
    library.parent.mkdir(parents=True, exist_ok=True)
    temporary = library.with_name(f"{library.name}.{os.getpid()}.tmp")
    if is_linux():
        compile_cmd = ["cc", "-shared", "-fPIC", "-o", str(temporary), str(SHIM_SOURCE), "-ldl"]
    else:
        compile_cmd = ["cc", "-dynamiclib", "-o", str(temporary), str(SHIM_SOURCE)]
    try:
        result = subprocess.run(
            compile_cmd,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=60,
        )
    except (OSError, subprocess.SubprocessError) as error:
        raise RunnerError(f"cannot build the RPC port shim: {error}")
    if result.returncode:
        raise RunnerError(f"cannot build the RPC port shim: {result.stdout.strip()}")
    os.replace(temporary, library)
    return library


class RPCClient:
    def __init__(self, timeout=15, address=RPC_ADDRESS):
        self.address = address
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.bind(("127.0.0.1", 0))
        self.socket.settimeout(0.5)
        self.timeout = timeout
        self.next_id = 1

    def close(self):
        self.socket.close()

    def request(self, packet_type, arguments=(0, 0)):
        request_id = self.next_id
        self.next_id += 1
        payload = struct.pack("<II", *arguments)
        header = struct.pack("<IIII", RPC_VERSION, request_id, packet_type, len(payload))
        self.socket.sendto(header + payload, self.address)
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            try:
                reply, _ = self.socket.recvfrom(RPC_MAX_READ + 16)
            except socket.timeout:
                continue
            if len(reply) < 16:
                continue
            version, reply_id, reply_type, size = struct.unpack_from("<IIII", reply)
            if (version, reply_id, reply_type) != (RPC_VERSION, request_id, packet_type):
                continue
            data = reply[16:]
            if size != len(data) or size > RPC_MAX_READ:
                raise RPCError("invalid screenshot RPC reply")
            return data
        raise RPCError("screenshot RPC timed out")

    def capture(self):
        reply = self.request(RPC_TAKE_SCREENSHOT, (1, RPC_RAW_RGB))
        if len(reply) != 16:
            raise RPCError("short screenshot reply")
        result, width, height, data_size = struct.unpack("<IIII", reply)
        if result:
            raise RPCError(f"screenshot RPC returned result {result}")
        if not width or not height or data_size != width * height * 3:
            raise RPCError(f"invalid raw screenshot dimensions {width}x{height}, {data_size} bytes")
        pixels = bytearray()
        while len(pixels) < data_size:
            offset = len(pixels)
            amount = min(RPC_MAX_READ, data_size - offset)
            chunk = self.request(RPC_READ_SCREENSHOT, (offset, amount))
            if not chunk:
                raise RPCError(f"empty screenshot chunk at offset {offset}")
            pixels.extend(chunk)
        return width, height, bytes(pixels)

    def read_memory(self, address, size):
        data = bytearray()
        while len(data) < size:
            amount = min(RPC_MAX_READ, size - len(data))
            chunk = self.request(RPC_READ_MEMORY, (address + len(data), amount))
            if len(chunk) != amount:
                raise RPCError(f"memory read of {amount} bytes at {address + len(data):#x} returned {len(chunk)}")
            data.extend(chunk)
        return bytes(data)

    def find_top_record(self):
        # Address of the top screen's record in the game process, or None
        listing = self.request(RPC_PROCESS_LIST, (0, 16))
        count = struct.unpack_from("<I", listing)[0] if len(listing) >= 4 else 0
        for position in range(min(count, (len(listing) - 4) // 20)):
            self.request(RPC_SELECT_PROCESS, (1, struct.unpack_from("<I", listing, 4 + 20 * position)[0]))
            for page in DISPLAY_PAGES:
                record = self.request(RPC_READ_MEMORY, (page + TOP_RECORD, TOP_RECORD_BYTES))
                if top_frame(record) is not None:
                    return page + TOP_RECORD
        return None

    def wide_top(self):
        # The 800x240 top screen as RGB rows, or None in any other mode
        record = self.find_top_record()
        if record is None:
            return None
        for _ in range(WIDE_TRIES):
            # The frame just presented stays untouched longest, so wait for one
            shown = self.read_memory(record, 1)[0]
            deadline = time.monotonic() + PRESENT_WAIT_SECONDS
            while time.monotonic() < deadline and self.read_memory(record, 1)[0] == shown:
                time.sleep(0.001)
            frame = top_frame(self.read_memory(record, TOP_RECORD_BYTES))
            if frame is None or not frame[2]:
                return None
            shown, address, _ = frame
            # A read of up to 8 bytes makes Azahar fetch the whole frame at once
            # - larger reads fetch page by page and return a broken picture
            self.read_memory(address, 4)
            data = bytearray()
            steady = True
            while steady and len(data) < WIDE_BYTES:
                began = time.monotonic()
                data.extend(self.read_memory(address + len(data), min(RPC_MAX_READ, WIDE_BYTES - len(data))))
                steady = self.read_memory(record, 1)[0] == shown and time.monotonic() - began < STEADY_STEP_SECONDS
            if steady:
                return upright_top(bytes(data), WIDE_COLUMNS)
        raise RPCError(f"the wide top screen changed during each of {WIDE_TRIES} reads")


def top_frame(record):
    # (slot, address, wide) of the frame last presented, or None without a BGR8 top screen
    if len(record) != TOP_RECORD_BYTES or record[0] > 1:
        return None
    _, address, _, stride, mode, _, _ = struct.unpack_from("<7I", record, 4 + 28 * record[0])
    if stride != 720 or mode & 7 != 1 or not any(low <= address < high for low, high in LINEAR_HEAPS):
        return None
    # Bit 6 marks the 400-pixel mode and bit 5 stereo; the 800-pixel mode sets neither
    return record[0], address, not mode & 0x60


def upright_top(data, columns):
    # Screen columns left to right, each bottom up, as blue, green, red
    rows = bytearray()
    for y in range(240):
        start = (239 - y) * 3
        row = bytearray(columns * 3)
        for channel in range(3):
            row[2 - channel::3] = data[start + channel:start + channel + columns * 720:720]
        rows.extend(row)
    return bytes(rows)


def png_chunk(kind, data):
    checksum = binascii.crc32(kind + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", checksum)


def write_png(path, width, height, pixels):
    stride = width * 3
    scanlines = b"".join(b"\0" + pixels[y * stride:(y + 1) * stride] for y in range(height))
    data = b"\x89PNG\r\n\x1a\n"
    data += png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    data += png_chunk(b"IDAT", zlib.compress(scanlines, 9))
    data += png_chunk(b"IEND", b"")
    path.write_bytes(data)


def save_screenshots(output, width, height, pixels, wide_top=None):
    multiple = width // 400
    if multiple < 1 or (width, height) != (400 * multiple, 480 * multiple):
        raise RunnerError(f"unexpected screenshot layout {width}x{height}; expected a whole multiple of 400x480")
    if multiple > 1:
        # A presented run draws every pixel as a block, so keep one pixel of each
        middle = multiple // 2
        rows = bytearray()
        for y in range(480):
            start = ((y * multiple + middle) * width + middle) * 3
            line = pixels[start:start + (width - middle) * 3]
            row = bytearray(1200)
            for channel in range(3):
                row[channel::3] = line[channel::multiple * 3]
            rows.extend(row)
        width, height, pixels = 400, 480, bytes(rows)
    bottom = bytearray()
    for y in range(240, 480):
        row = pixels[(y * width + 40) * 3:(y * width + 360) * 3]
        bottom.extend(row)
    write_png(output / "bottom.png", 320, 240, bytes(bottom))
    if wide_top is None:
        write_png(output / "screens.png", width, height, pixels)
        write_png(output / "top.png", 400, 240, pixels[:400 * 240 * 3])
        return
    # The screenshot's top screen is the left half only, so the game's frame replaces it
    write_png(output / "top.png", WIDE_COLUMNS, 240, wide_top)
    margin = bytes((WIDE_COLUMNS - 320) // 2 * 3)
    lower = b"".join(margin + bottom[y * 960:(y + 1) * 960] + margin for y in range(240))
    write_png(output / "screens.png", WIDE_COLUMNS, 480, wide_top + lower)


def capture_with_retries(output, address=RPC_ADDRESS):
    last_error = None
    for attempt in range(3):
        client = RPCClient(address=address)
        try:
            width, height, pixels = client.capture()
            save_screenshots(output, width, height, pixels, client.wide_top())
            return
        except RPCError as error:
            last_error = error
            time.sleep(0.25 * (attempt + 1))
        finally:
            client.close()
    raise RunnerError(f"could not capture both screens: {last_error}")


def game_left(native):
    native.poll()
    matches = re.findall(r"^\[\d+\] clean exit: (.*)$", native.text(), re.MULTILINE)
    return matches[-1] if matches else None


def script_rejected(native):
    native.poll()
    matches = re.findall(r"^\[\d+\] test input: script error: (.*)$", native.text(), re.MULTILINE)
    return matches[-1] if matches else None


def find_fault(emulator_log):
    match = FAULT_TYPE.search(emulator_log)
    if not match:
        return None
    report = emulator_log[match.start():]
    pc = FAULT_PC.search(report)
    if not pc:
        return {"type": match.group(1), "address": None, "report": report}
    return {"type": match.group(1), "address": int(pc.group(1), 16), "report": report}


def find_unmapped(emulator_log):
    # The emulator logs these and carries on, where the console stops with a data abort.
    found = [{"access": access, "target": int(target, 16), "address": int(pc, 16)}
             for access, target, pc in UNMAPPED.findall(emulator_log)]
    # The runner itself reads the display pages, which the game maps only while it draws.
    return [entry for entry in found
            if not (entry["access"] == "ReadBlock" and entry["target"] & ~0xfff in DISPLAY_PAGES)]


def default_addr2line():
    devkitarm = os.environ.get("DEVKITARM")
    if devkitarm:
        candidate = Path(devkitarm) / "bin" / "arm-none-eabi-addr2line"
        if candidate.is_file():
            return candidate
    discovered = shutil.which("arm-none-eabi-addr2line")
    return Path(discovered) if discovered else None


def resolve_fault(fault, elf, addr2line):
    if not fault or fault.get("address") is None:
        return "faulting PC was not present in the emulator log"
    if not addr2line:
        return "arm-none-eabi-addr2line was not found; set DEVKITARM or use --addr2line"
    address = fault["address"] & ~1
    try:
        result = subprocess.run(
            [str(addr2line), "-a", "-f", "-C", "-e", str(elf), f"0x{address:08x}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=30,
        )
    except (OSError, subprocess.SubprocessError) as error:
        return f"addr2line failed: {error}"
    lines = result.stdout.strip().splitlines()
    if result.returncode or len(lines) < 3:
        return f"addr2line failed: {result.stdout.strip()}"
    return f"0x{address:08x}: {lines[1]} at {lines[2]}"


def copy_log(source, destination):
    if source.exists():
        shutil.copyfile(source, destination)
    else:
        destination.write_text("", encoding="utf-8")


def take_sound_files(profile, output=None):
    # Move the game's WAV files to output, or delete them without one; returns their names
    names = []
    for source in sorted((profile / AZAHAR_DATA / "sdmc" / SOUND_DIRECTORY).glob("*.wav")):
        if output is None:
            source.unlink()
        else:
            output.mkdir(exist_ok=True)
            shutil.move(source, output / source.name)
        names.append(source.name)
    return names


def run_attempt(options, profile, app, mode):
    output = options.output / mode
    shutil.rmtree(output, ignore_errors=True)
    output.mkdir(parents=True)
    native_log = profile / AZAHAR_DATA / "sdmc" / NATIVE_LOG
    previous_log = profile / AZAHAR_DATA / "sdmc" / PREVIOUS_NATIVE_LOG
    measure_log = profile / AZAHAR_DATA / "sdmc" / MEASURE_LOG
    native = NativeLogTail(native_log, previous_log)
    emulator_log = profile / AZAHAR_DATA / "log" / "azahar_log.txt"
    result = {
        "mode": mode,
        "path": str(output),
        "marker_seen": False,
        "screenshots": False,
        "left": None,
        "fault": None,
        "error": None,
        "measure_log_bytes": None,
    }
    pid = None
    # A run that keeps the stored settings asks for no top screen mode
    top_mode = None if getattr(options, "keep_settings", False) else getattr(options, "top2d", None) or 0
    asked = None if top_mode is None else TOP_MODES[top_mode]
    result["top_screen"] = {"asked": asked, "booted": None}
    presentation = getattr(options, "presentation", None)
    launched = ended = None
    # Collect screenshots when log lines match --capture-on during the hold
    log_captures = None
    if getattr(options, "capture_on", None):
        result.update(log_captures=[], log_captures_matched=0, log_captures_missing=[])
        log_captures = (output / "captures", re.compile(options.capture_on),
                        (RPC_ADDRESS[0], getattr(options, "rpc_port", RPC_ADDRESS[1])), result["log_captures"],
                        result["log_captures_missing"])
    # Stop the hold early when a log line matches --hold-until
    stop = re.compile(options.hold_until) if getattr(options, "hold_until", None) else None
    try:
        native_log.parent.mkdir(parents=True, exist_ok=True)
        emulator_log.parent.mkdir(parents=True, exist_ok=True)
        native_log.write_text("", encoding="utf-8")
        previous_log.unlink(missing_ok=True)
        # Remove any stale measurement log from an earlier run
        measure_log.unlink(missing_ok=True)
        take_sound_files(profile)
        emulator_log.write_text("", encoding="utf-8")
        factor_3d = getattr(options, "factor_3d", None)
        render_3d = getattr(options, "render_3d", None)
        settings = {}
        if factor_3d is not None or render_3d is not None:
            settings.update(factor_3d=factor_3d, render_3d=render_3d)
        sd_files = getattr(options, "sd_files", ())
        if top_mode is not None:
            sd_files = run_files(profile, sd_files, output, top_mode)
        shown = {}
        if presentation:
            settings["presented"] = presentation_settings(presentation, getattr(options, "sound", False))
            keep_settings(profile, settings["presented"])
            shown = {} if getattr(options, "behind", False) else {"shown": True}
        configure_profile(profile, mode, **settings)
        switch = NewGameSwitch(profile, options.new_game, getattr(options, "input_script", None),
                               getattr(options, "draw_distance", None), sd_files)
        rpc_port = getattr(options, "rpc_port", RPC_ADDRESS[1])
        with switch, (output / "launcher.log").open("w", encoding="utf-8") as launcher_log:
            try:
                launched = wall_clock()
                pid = launch_azahar(app, profile, options.rom, launcher_log, rpc_port, getattr(options, "rpc_shim", None),
                                    **shown)
                result["pid"] = pid
                write_run_record(profile, pid=pid)
                deadline = time.monotonic() + options.timeout
                while time.monotonic() < deadline:
                    native.poll()
                    if asked:
                        check_top_mode(native.text(), False, asked, bool(presentation))
                    emulator_text = emulator_log.read_text(encoding="utf-8", errors="replace")
                    cpu_jit = CPU_JIT.search(emulator_text)
                    expected_jit = "true" if mode == "jit" else "false"
                    if cpu_jit and cpu_jit.group(1) != expected_jit:
                        raise RunnerError(f"Azahar reports Core_UseCpuJit: {cpu_jit.group(1)}; expected {expected_jit}")
                    if options.marker in native.text():
                        result["marker_seen"] = True
                        break
                    if find_fault(emulator_text):
                        break
                    if pid not in azahar_processes():
                        raise RunnerError("Azahar exited before reaching the marker")
                    time.sleep(0.1)
                else:
                    raise RunnerError(f"timed out after {options.timeout:g}s waiting for {options.marker!r}")
                if result["marker_seen"] and options.hold and not find_fault(emulator_text):
                    captures = None
                    if getattr(options, "capture_every", 0):
                        result["captures"] = []
                        captures = (output / "captures", options.capture_every, result["captures"],
                                    (RPC_ADDRESS[0], rpc_port))
                    hold_run(pid, emulator_log, options.hold, native, captures, log_captures, stop, options.marker)
                    emulator_text = emulator_log.read_text(encoding="utf-8", errors="replace")
                if asked and result["marker_seen"]:
                    check_top_mode(native.text(), True, asked, bool(presentation))
                if result["marker_seen"] and not find_fault(emulator_text):
                    left = game_left(native)
                    if left is not None:
                        result["left"] = left
                        print(f"the game left by itself (clean exit: {left}); final capture skipped", flush=True)
                    else:
                        capture_with_retries(output, (RPC_ADDRESS[0], rpc_port))
                        result["screenshots"] = True
            finally:
                ended = wall_clock()
                if pid is None:
                    # An undetected launch may have left an instance of this profile
                    # - an instance of any other profile belongs to another run
                    for late, home in sorted(azahar_homes().items()):
                        if home == str(profile):
                            close_emulator(late, launcher_log)
                else:
                    close_emulator(pid, launcher_log)
    except (RunnerError, OSError, subprocess.SubprocessError) as error:
        result["error"] = str(error)
    finally:
        # A script the game refused ran no step, so the run proves nothing
        rejected = script_rejected(native)
        if rejected and not result["error"]:
            result["error"] = f"the game rejected the input script ({rejected})"
        if log_captures:
            matched = matched_lines(native.text(), options.marker, log_captures[1], stop)
            missing = result["log_captures_missing"]
            result["log_captures_matched"] = len(matched)
            for line in matched[len(result["log_captures"]) + len(missing):]:
                missing.append({"line": line, "cause": "the hold ended first; a longer --hold covers it"})
            if missing:
                message = missing_captures(len(matched), missing)
                result["error"] = f"{result['error']}; {message}" if result["error"] else message
        (output / "native.log").write_bytes(bytes(native.stream))
        result["native_log_gaps"] = native.gaps
        result["top_screen"]["booted"] = next(iter(TOP_MODE_LINE.findall(native.text())), None)
        if presentation:
            result["presentation"] = {name: presentation[name]
                                      for name in ("multiple", "top", "bottom", "content", "pixels_per_point")}
            if presentation["top_only"]:
                result["presentation"]["bottom"] = None
            if launched is not None:
                result["timeline"] = run_timeline(native.stream, native.sightings, options.marker, launched,
                                                  ended or wall_clock())
        # Save measurement log when scripted run produced one
        if measure_log.is_file():
            shutil.copyfile(measure_log, output / "measure.log")
            result["measure_log_bytes"] = measure_log.stat().st_size
        result["sounds"] = take_sound_files(profile, output / "sound")
        copy_log(emulator_log, output / "azahar.log")
    emulator_text = (output / "azahar.log").read_text(encoding="utf-8", errors="replace")
    fault = find_fault(emulator_text)
    if fault:
        fault["resolution"] = resolve_fault(fault, options.elf, options.addr2line)
        result["fault"] = fault
        with (output / "fault.log").open("w", encoding="utf-8") as fault_log:
            fault_log.write(fault["report"].rstrip() + "\n\nResolved faulting PC:\n" + fault["resolution"] + "\n")
    unmapped = find_unmapped(emulator_text)
    if unmapped:
        first = unmapped[0]
        where = " ".join(resolve_fault(first, options.elf, options.addr2line).split())
        result["unmapped"] = {"count": len(unmapped), **first, "resolution": where}
    return result


def completed(attempt):
    return (attempt["marker_seen"] and (attempt["screenshots"] or attempt.get("left") is not None)
            and not attempt["fault"] and not attempt["error"] and not attempt.get("unmapped"))


def summarize(options, attempts):
    first = attempts[0]
    last = attempts[-1]
    if completed(first):
        return "pass", f"PASS: {options.mode} reached {options.marker!r}"
    if first["fault"] and len(attempts) == 2 and completed(last):
        return "jit-fault", "FAIL: JIT-only guest fault; interpreter passed, so this is not a confirmed port defect"
    if first["fault"] and last["fault"]:
        return "port-defect", "FAIL: guest fault confirmed in interpreter mode; see resolved fault.log files"
    if first["fault"] and len(attempts) == 2:
        return "unconfirmed-fault", "FAIL: JIT faulted and the interpreter retry did not complete"
    if last["fault"]:
        return "port-defect", "FAIL: interpreter guest fault; see resolved fault.log"
    if last.get("unmapped"):
        entry = last["unmapped"]
        message = (f"FAIL: {entry['count']} accesses to unmapped memory, which stop the console; first "
                   f"{entry['access']} at 0x{entry['target']:08x} from {entry['resolution']}")
        return "port-defect", message + (f"; also {last['error']}" if last["error"] else "")
    return "fail", f"FAIL: {last['error'] or 'run did not complete'}"


def slot_lock_path(slot):
    # slot 0 keeps the lock file of earlier versions, so old and new runs exclude each other
    return LOCK_PATH if slot == 0 else LOCK_PATH.with_name(f"{LOCK_PATH.name}.{slot}")


def slot_profile(profile, slot):
    return profile if slot == 0 else profile.with_name(f"{profile.name}.slot{slot}")


def queue_path():
    return LOCK_PATH.with_name(QUEUE_NAME)


def arrival_ns():
    return time_ns()


def ticket_name(front, stamp, pid, only):
    return f"{0 if front else 1}-{stamp:020d}-{pid}-{'any' if only is None else only}"


def parse_ticket(name):
    # (sort key, accepted slots), or None if foreign
    match = TICKET_PATTERN.match(name)
    if match is None:
        return None
    rank, stamp, pid, accepts = match.groups()
    slots = tuple(range(SLOT_COUNT)) if accepts == "any" else (int(accepts),)
    return (int(rank), int(stamp), int(pid)), slots


class Ticket:
    # a waiting run; its flock proves it lives
    def __init__(self, path, handle, key):
        self.path = path
        self.handle = handle
        self.key = key

    def drop(self):
        try:
            self.path.unlink()
        except FileNotFoundError:
            pass
        if self.handle is not None:
            self.handle.close()
            self.handle = None


def register_ticket(only=None, front=False):
    # file name: front rank, arrival nanoseconds, pid, accepted slot
    directory = queue_path()
    directory.mkdir(parents=True, exist_ok=True)
    stamp = arrival_ns()
    for _ in range(TICKET_TRIES):
        name = ticket_name(front, stamp, os.getpid(), only)
        path = directory / name
        try:
            descriptor = os.open(path, os.O_CREAT | os.O_EXCL | os.O_RDWR, 0o600)
        except FileExistsError:
            stamp += 1
            continue
        handle = os.fdopen(descriptor, "w")
        fcntl.flock(handle, fcntl.LOCK_EX)
        try:
            kept = os.stat(path).st_ino == os.fstat(handle.fileno()).st_ino
        except FileNotFoundError:
            kept = False
        if kept:
            return Ticket(path, handle, parse_ticket(name)[0])
        # a scan removed the file before it was locked
        handle.close()
    raise RunnerError(f"could not register in the emulator queue {directory}")


def live_tickets():
    # (key, slots) per live waiter; dead ones removed
    directory = queue_path()
    try:
        names = os.listdir(directory)
    except FileNotFoundError:
        return []
    found = []
    for name in names:
        parsed = parse_ticket(name)
        if parsed is None:
            continue
        try:
            descriptor = os.open(directory / name, os.O_RDONLY)
        except FileNotFoundError:
            continue
        try:
            try:
                fcntl.flock(descriptor, fcntl.LOCK_SH | fcntl.LOCK_NB)
            except BlockingIOError:
                found.append(parsed)
                continue
            # nobody holds it: the waiter died
            try:
                (directory / name).unlink()
            except FileNotFoundError:
                pass
        finally:
            os.close(descriptor)
    return sorted(found)


def reserved_slots(ticket, front):
    # slots that live waiters ahead of this run accept
    # no ticket: all waiters, or front ones if front
    reserved = set()
    for key, slots in live_tickets():
        if ticket is not None:
            ahead = key < ticket.key
        else:
            ahead = key[0] == 0 or not front
        if ahead:
            reserved.update(slots)
    return reserved


def acquire_slot(wait_seconds=0, only=None, front=False):
    # first slot no older waiter accepts, else (None, None)
    # only: take that slot or none
    # front: sort before waiters without it
    LOCK_PATH.parent.mkdir(parents=True, exist_ok=True)
    ticket = register_ticket(only, front) if wait_seconds > 0 else None
    deadline = time.monotonic() + wait_seconds
    announced = False
    try:
        while True:
            reserved = reserved_slots(ticket, front)
            for slot in (range(SLOT_COUNT) if only is None else (only,)):
                if slot in reserved:
                    continue
                handle = slot_lock_path(slot).open("w")
                try:
                    fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    handle.close()
                    continue
                return slot, handle
            if time.monotonic() >= deadline:
                return None, None
            if not announced:
                wanted = "a free emulator slot" if only is None else f"emulator slot {only}"
                print(f"waiting up to {wait_seconds:g}s for {wanted}", file=sys.stderr, flush=True)
                announced = True
            time.sleep(SLOT_POLL_SECONDS)
    finally:
        if ticket is not None:
            ticket.drop()


def tree_size(path):
    total = 0
    for directory, _, names in os.walk(path):
        for name in names:
            try:
                total += os.lstat(os.path.join(directory, name)).st_size
            except OSError:
                pass
    return total


def link_entries(source, target, keep):
    # symlink every entry of source into target, except the names in keep
    target.mkdir(parents=True, exist_ok=True)
    wanted = {}
    if source.is_dir():
        for entry in sorted(source.iterdir()):
            if entry.name not in keep:
                wanted[entry.name] = str(entry)
    for entry in sorted(target.iterdir()):
        if entry.is_symlink() and entry.name not in wanted:
            entry.unlink()
    for name, destination in wanted.items():
        link = target / name
        if link.is_symlink():
            if os.readlink(link) == destination:
                continue
            link.unlink()
        elif link.exists():
            continue
        os.symlink(destination, link)


def seed_user_directory(source, target):
    # settings and saves of a user directory; logs and switch files stay behind
    target.mkdir(parents=True, exist_ok=True)

    def seeded(name):
        return any(fnmatch.fnmatch(name, pattern) for pattern in SEED_FILES)

    wanted = {entry.name: entry for entry in sorted(source.iterdir()) if entry.is_file() and seeded(entry.name)} if source.is_dir() else {}
    for entry in sorted(target.iterdir()):
        if entry.is_file() and seeded(entry.name) and entry.name not in wanted:
            entry.unlink()
    for name, entry in wanted.items():
        temporary = target / f"{name}.seed-tmp"
        shutil.copyfile(entry, temporary)
        os.replace(temporary, target / name)


def lock_seed_snapshot(main):
    # One run at a time renews or copies the snapshot, until it closes this file
    main.mkdir(parents=True, exist_ok=True)
    handle = (main / f"{SEED_SNAPSHOT}.lock").open("w")
    fcntl.flock(handle, fcntl.LOCK_EX)
    return handle


def renew_seed_snapshot(main, slot):
    # Take the main profile's settings and saves while no run's files are among them
    # - a run of slot 0 does so before it places its own files
    # - another run does so when slot 0 is free and no killed run left files
    LOCK_PATH.parent.mkdir(parents=True, exist_ok=True)
    with lock_seed_snapshot(main):
        zero = slot_lock_path(0).open("w") if slot else None
        try:
            if zero is not None:
                try:
                    fcntl.flock(zero, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    return False
            if (main / RUN_RECORD).exists():
                return False
            seed_user_directory(main / AZAHAR_DATA / "sdmc" / USER_DIRECTORY, main / SEED_SNAPSHOT)
            return True
        finally:
            if zero is not None:
                zero.close()


def take_seed_snapshot(main, slot, wait_seconds=0):
    # Renew the snapshot; while none exists, wait that long for slot 0 to allow the first
    deadline = time.monotonic() + wait_seconds
    announced = False
    while not renew_seed_snapshot(main, slot) and not (main / SEED_SNAPSHOT).is_dir() and time.monotonic() < deadline:
        if not announced:
            print(f"waiting up to {wait_seconds:g}s for slot 0 to be free: no snapshot of its settings and saves "
                  "exists yet", file=sys.stderr, flush=True)
            announced = True
        time.sleep(SEED_POLL_SECONDS)


def prepare_slot_profile(main, slot):
    # Copy emulator state and symlink game data and texture cache
    main_data = main / AZAHAR_DATA
    slot_data = slot / AZAHAR_DATA
    main_config = main / AZAHAR_CONFIG
    slot_config = slot / AZAHAR_CONFIG
    slot_data.mkdir(parents=True, exist_ok=True)
    for name in COPIED_DIRECTORIES:
        source, target = main_data / name, slot_data / name
        if source.is_dir() and not target.exists():
            size = tree_size(source)
            if size > COPY_LIMIT:
                raise RunnerError(f"{source} holds {size} bytes; refusing to copy more than {COPY_LIMIT} into {slot}")
            shutil.copytree(source, target, symlinks=True)
    config = main_config / "qt-config.ini"
    if config.is_file():
        # the settings follow the main profile; its own paths become the slot's
        text = config.read_text(encoding="utf-8").replace(str(main_data), str(slot_data)).replace(str(main_config), str(slot_config))
        slot_config.mkdir(parents=True, exist_ok=True)
        (slot_config / "qt-config.ini").write_text(text, encoding="utf-8")
    if main_config != main_data / "config" and (main_data / "config" / "qt-config.ini").is_file():
        text = (main_data / "config" / "qt-config.ini").read_text(encoding="utf-8").replace(str(main_data), str(slot_data))
        (slot_data / "config").mkdir(parents=True, exist_ok=True)
        (slot_data / "config" / "qt-config.ini").write_text(text, encoding="utf-8")
    sdmc = Path("sdmc")
    link_entries(main_data / sdmc, slot_data / sdmc, {"3ds"})
    link_entries(main_data / sdmc / "3ds", slot_data / sdmc / "3ds", {"gtasa"})
    link_entries(main_data / sdmc / "3ds" / "gtasa", slot_data / sdmc / "3ds" / "gtasa", {USER_DIRECTORY.name})
    with lock_seed_snapshot(main):
        if not (main / SEED_SNAPSHOT).is_dir():
            raise RunnerError(f"no snapshot of the settings and saves of {main} exists yet, and none is taken while "
                              "slot 0 is in use or holds a killed run's files: wait with --wait-lock, or run once "
                              "in slot 0")
        seed_user_directory(main / SEED_SNAPSHOT, slot_data / sdmc / USER_DIRECTORY)


def recover_slot(profile, log):
    # a killed run leaves its instance, its SD files and its record behind
    pid = read_run_record(profile).get("pid")
    homes = azahar_homes()
    if isinstance(pid, int) and homes.get(pid) == str(profile):
        log.write(f"stopping Azahar {pid} left in {profile} by an earlier run\n")
        close_emulator(pid, log)
    if restore_settings(profile):
        log.write(f"put back the settings an earlier run changed in {profile}\n")
    removed = remove_run_files(profile)
    if removed:
        log.write(f"removed SD files left in {profile}: {', '.join(removed)}\n")
    others = [str(other) for other, home in azahar_homes().items() if home == str(profile)]
    if others:
        raise RunnerError(f"Azahar is already running with PID(s) {', '.join(others)} in {profile}")


def parse_multiple(text):
    # auto is 0: the largest whole multiple that fits the display
    if text == "auto":
        return 0
    if not text.isdigit() or not 1 <= int(text) <= PRESENT_LARGEST:
        raise argparse.ArgumentTypeError(f"--present needs auto or a whole number from 1 to {PRESENT_LARGEST}: {text!r}")
    return int(text)


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", nargs="?", type=Path, default=DEFAULT_ROM)
    parser.add_argument("--profile", type=Path, default=os.environ.get("AZAHAR_HOME") or None,
                        required=not os.environ.get("AZAHAR_HOME"))
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--app", type=Path, default=default_app())
    parser.add_argument("--output", type=Path)
    parser.add_argument("--addr2line", type=Path, default=default_addr2line())
    parser.add_argument("--mode", choices=("jit", "interpreter"), default="jit")
    parser.add_argument("--marker")
    parser.add_argument("--timeout", type=float, default=90)
    parser.add_argument("--new-game", action="store_true", help="start a new game without input for this run")
    parser.add_argument("--until-control", action="store_true",
                        help="imply --new-game and wait until the player has control")
    parser.add_argument("--hold", type=float, default=0, help="seconds to keep running after the marker")
    parser.add_argument("--hold-until", metavar="REGEX",
                        help="end the hold at the first log line after the marker's that matches, after any "
                             "--capture-on capture of that line; --hold stays the longest wait")
    parser.add_argument("--input-script", type=Path,
                        help="imply --new-game and drive the controls from this script after player control")
    parser.add_argument("--capture-every", type=float, default=0,
                        help="also capture both screens every this many seconds of the hold, under captures/")
    parser.add_argument("--capture-on", metavar="REGEX",
                        help="also capture both screens when a log line after the marker's matches, "
                             "under captures/log-NN/; the run fails when such a line has no capture")
    parser.add_argument("--draw-distance", metavar="SCALE",
                        help="write this draw distance scale file for this run (the game clamps 0.3 to 1.0)")
    parser.add_argument("--sd-file", dest="sd_files", metavar="NAME=HOSTFILE", action="append", default=[],
                        type=parse_sd_file,
                        help="place HOSTFILE as NAME in the user directory for this run; NAME= places an empty file")
    parser.add_argument("--repeatable", action="store_true",
                        help="place the repeatable marker for this run: fixed seeds, game step and streaming, "
                             "and scripted snaps that wait, then freeze the game")
    parser.add_argument("--pc-logos", action="store_true",
                        help="place the pc-logos marker for this run: the PC's two vendor logos before the title")
    parser.add_argument("--wait-lock", type=float, default=0, metavar="SECONDS",
                        help="wait up to this long for a free emulator slot instead of failing")
    parser.add_argument("--slot", type=int, choices=range(SLOT_COUNT), metavar="N",
                        help="use only this slot; slot 0 is the given profile, whose saved games persist")
    parser.add_argument("--front", action="store_true",
                        help="with --wait-lock, be served before waiting runs that lack --front")
    parser.add_argument("--factor-3d", type=int, metavar="0..100",
                        help="optional Azahar Layout/factor_3d slider value (0..100)")
    parser.add_argument("--render-3d", type=int, metavar="0..5",
                        help="optional Azahar Layout/render_3d stereoscopic mode (0..5)")
    parser.add_argument("--top2d", type=int, choices=range(len(TOP_MODES)), metavar="0..2",
                        help="boot the game in this top screen mode: 0 400x240 (the default), 1 2x anti-aliasing, "
                             "2 800x240")
    parser.add_argument("--keep-settings", action="store_true",
                        help="play with the profile's stored sa.ini and keep what the game writes to it; no top "
                             "screen mode is set or checked")
    parser.add_argument("--present", type=parse_multiple, metavar="N|auto",
                        help="show the run for a screen recording: window in front, both screens at N times their "
                             "pixels without smoothing, muted, and a timeline of wall-clock times in summary.json")
    parser.add_argument("--top-only", action="store_true", help="with --present, end the window below the top screen")
    parser.add_argument("--behind", action="store_true", help="with --present, leave the window behind the others")
    parser.add_argument("--sound", action="store_true", help="with --present, play the game's sound")
    options = parser.parse_args()
    if options.present is not None and is_linux():
        parser.error("--present needs macOS")
    for name in ("top_only", "behind", "sound"):
        if getattr(options, name) and options.present is None:
            parser.error(f"--{name.replace('_', '-')} needs --present")
    if options.keep_settings and options.top2d is not None:
        parser.error("--keep-settings leaves the top screen mode to the stored settings, so --top2d cannot be given")
    if options.keep_settings and options.present is not None:
        parser.error("--keep-settings cannot be used with --present, which needs the 400x240 mode set for the run")
    if options.keep_settings and SETTINGS_FILE in [name for name, _ in options.sd_files]:
        parser.error(f"--keep-settings cannot be used with --sd-file {SETTINGS_FILE}=, whose file is put back after the run")
    if options.present is not None and options.top2d:
        parser.error("--present needs the 400x240 top screen mode, --top2d 0")
    if options.present is not None and not options.slot:
        parser.error("--present needs --slot 1 or above: a run starting in another slot copies slot 0's settings")
    # Expand --repeatable flag into empty repeatable SD marker entry
    if options.repeatable and "repeatable" not in [name for name, _ in options.sd_files]:
        options.sd_files.append(("repeatable", None))
    # Expand --pc-logos flag into empty pc-logos SD marker entry
    if options.pc_logos and "pc-logos" not in [name for name, _ in options.sd_files]:
        options.sd_files.append(("pc-logos", None))
    names = [name for name, _ in options.sd_files]
    if len(set(names)) != len(names):
        parser.error("--sd-file names must be distinct")
    if options.wait_lock < 0:
        parser.error("--wait-lock must not be negative")
    if options.factor_3d is not None and not (0 <= options.factor_3d <= 100):
        parser.error("--factor-3d must be between 0 and 100")
    if options.render_3d is not None and not (0 <= options.render_3d <= 5):
        parser.error("--render-3d must be between 0 and 5")
    options.output_given = options.output is not None
    if options.output is None:
        options.output = DEFAULT_OUTPUT
    if options.draw_distance is not None:
        try:
            float(options.draw_distance)
        except ValueError:
            parser.error(f"--draw-distance needs a decimal number: {options.draw_distance!r}")
    if options.until_control or options.input_script:
        options.new_game = True
    if options.marker is None:
        if options.until_control:
            options.marker = CONTROL_MARKER
        else:
            options.marker = "state: GS_PLAYING_GAME" if options.new_game else "state: GS_FRONTEND"
    options.rom = options.rom.expanduser().resolve()
    options.elf = (options.elf or options.rom.with_suffix(".elf")).expanduser().resolve()
    options.profile = Path(options.profile).expanduser().resolve()
    options.app = options.app.expanduser().resolve()
    if options.input_script:
        options.input_script = options.input_script.expanduser().resolve()
        if not options.input_script.is_file():
            parser.error(f"input script does not exist: {options.input_script}")
    options.output = options.output.expanduser().resolve()
    build_root = (ROOT / "build").resolve()
    if options.output == build_root or build_root not in options.output.parents:
        parser.error("--output must name a directory below build/")
    if options.profile == Path.home().resolve():
        parser.error("--profile must be an isolated Azahar home, not the user home")
    if not options.rom.is_file():
        parser.error(f"3DSX does not exist: {options.rom}")
    if not options.elf.is_file():
        parser.error(f"ELF does not exist: {options.elf}")
    if not is_valid_app(options.app):
        parser.error(f"Azahar application does not exist: {options.app}")
    if options.addr2line and not options.addr2line.is_file():
        parser.error(f"addr2line does not exist: {options.addr2line}")
    if options.timeout <= 0:
        parser.error("--timeout must be positive")
    if options.hold < 0:
        parser.error("--hold must not be negative")
    if options.capture_every < 0:
        parser.error("--capture-every must not be negative")
    if options.capture_on is not None:
        try:
            re.compile(options.capture_on)
        except re.error as error:
            parser.error(f"--capture-on is not a valid expression: {error}")
    # Validate --hold-until regular expression before launching emulator
    if options.hold_until is not None:
        try:
            re.compile(options.hold_until)
        except re.error as error:
            parser.error(f"--hold-until is not a valid expression: {error}")
    if not options.marker:
        parser.error("--marker must not be empty")
    return options


def main():
    options = parse_args()
    slot, lock = acquire_slot(options.wait_lock, options.slot, options.front)
    if lock is None:
        busy = f"all {SLOT_COUNT} slots are busy" if options.slot is None else f"slot {options.slot} is busy"
        print(f"FAIL: another emulator run holds the lock ({busy}"
              + (f" after waiting {options.wait_lock:g}s" if options.wait_lock else "") + ")", file=sys.stderr)
        return 1
    try:
        profile = slot_profile(options.profile, slot)
        options.rpc_port = RPC_ADDRESS[1] + slot
        options.rpc_shim = None
        if slot and not options.output_given:
            options.output = DEFAULT_OUTPUT.with_name(f"{DEFAULT_OUTPUT.name}-slot{slot}")
        print(f"slot {slot}: profile {profile}, RPC port {options.rpc_port}, artifacts {options.output}", flush=True)
        try:
            options.presentation = None
            if options.present is not None:
                plan = options.presentation = plan_presentation(options.present or None, main_display(), options.top_only)
                screens = f"top screen {plan['top']}" + ("" if plan["top_only"] else f", bottom screen {plan['bottom']}")
                print(f"presenting at {plan['multiple']}x: {screens} as x, y, width, height in pixels from the top-left "
                      f"corner of the window's content, which is {plan['content'][2]}x{plan['content'][3]} points",
                      flush=True)
            recover_slot(profile, sys.stderr)
            take_seed_snapshot(options.profile, slot, options.wait_lock)
            if slot:
                prepare_slot_profile(options.profile, profile)
                options.rpc_shim = build_rpc_shim()
        except (RunnerError, OSError) as error:
            print(f"FAIL: {error}", file=sys.stderr)
            return 1
        if not rpc_port_free(options.rpc_port):
            print(f"FAIL: UDP port {options.rpc_port} is in use by another process", file=sys.stderr)
            return 1
        shutil.rmtree(options.output, ignore_errors=True)
        options.output.mkdir(parents=True)
        attempts = [run_attempt(options, profile, options.app, options.mode)]
        if attempts[0]["fault"] and options.mode == "jit":
            print("JIT guest fault; retrying once in interpreter mode", flush=True)
            attempts.append(run_attempt(options, profile, options.app, "interpreter"))
        status, message = summarize(options, attempts)
        summary = {
            "status": status,
            "rom": str(options.rom),
            "elf": str(options.elf),
            "profile": str(profile),
            "slot": slot,
            "rpc_port": options.rpc_port,
            "requested_mode": options.mode,
            "marker": options.marker,
            "attempts": attempts,
        }
        (options.output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
        print(message)
        print(f"Artifacts: {options.output}")
        for attempt in attempts:
            if attempt["fault"]:
                print(f"{attempt['mode']}: {attempt['fault']['resolution']}")
            elif attempt["error"]:
                print(f"{attempt['mode']}: {attempt['error']}")
        for attempt in attempts:
            if "log_captures_matched" in attempt:
                missing = ", ".join(repr(entry["line"]) for entry in attempt["log_captures_missing"])
                print(f"{attempt['mode']}: --capture-on matched {attempt['log_captures_matched']} lines, "
                      f"captured {len(attempt['log_captures'])}, missing {missing or 'none'}")
        return 0 if status == "pass" else 1
    finally:
        fcntl.flock(lock, fcntl.LOCK_UN)
        lock.close()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
    sys.exit(main())
