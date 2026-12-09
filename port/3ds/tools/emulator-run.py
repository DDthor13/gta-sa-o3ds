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
"""

import argparse
import binascii
import fcntl
import json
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
import zlib

def main_checkout_root(root):
    # task-6.9: worktrees share the main checkout's lock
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
# task-6.9: superseded checkout-local lock path.
# LOCK_PATH = ROOT / "build" / "3ds" / ".emulator-run.lock"
LOCK_PATH = main_checkout_root(ROOT) / "build" / "3ds" / ".emulator-run.lock"
RPC_ADDRESS = ("127.0.0.1", 45987)
RPC_VERSION = 2
RPC_TAKE_SCREENSHOT = 5
RPC_READ_SCREENSHOT = 6
RPC_RAW_RGB = 2
RPC_MAX_READ = 32 * 1024
NATIVE_LOG = Path("3ds/gtasa/user/headless.log")
PREVIOUS_NATIVE_LOG = Path("3ds/gtasa/user/headless.prev.log")
LOG_GAP_LINE = b"[runner] native log gap: rotated more than once between reads\n"
CONTROL_MARKER = "test switch: player control"
NEW_GAME_MARKER = Path("3ds/gtasa/user/test-new-game")
INPUT_SCRIPT = Path("3ds/gtasa/user/test-input")
DRAW_DISTANCE_FILE = Path("3ds/gtasa/user/draw-distance")
AZAHAR_DATA = Path("Library/Application Support/Azahar")
FAULT_TYPE = re.compile(r"Exception Type:\s*([^\r\n]+)", re.IGNORECASE)
FAULT_PC = re.compile(r"\bPC\s+0x([0-9a-fA-F]+)(?=\s|$)", re.MULTILINE)
CPU_JIT = re.compile(r"Core_UseCpuJit:\s*(true|false)")


class RunnerError(Exception):
    pass


class RPCError(RunnerError):
    pass


def azahar_processes():
    output = subprocess.check_output(["ps", "-axo", "pid=,comm="], text=True)
    processes = {}
    for line in output.splitlines():
        fields = line.strip().split(None, 1)
        if len(fields) != 2:
            continue
        command = fields[1].rstrip()
        if command == "azahar" or command.lower().endswith("/azahar.app/contents/macos/azahar"):
            processes[int(fields[0])] = command
    return processes


def wait_for_exit(pid, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if pid not in azahar_processes():
            return True
        time.sleep(0.1)
    return pid not in azahar_processes()


def close_emulator(pid, log):
    processes = azahar_processes()
    if pid is None:
        if len(processes) > 1:
            raise RunnerError("cannot identify the Azahar process to close")
        pid = next(iter(processes), None)
    if pid is None or pid not in processes:
        return
    try:
        result = subprocess.run(
            ["osascript", "-e", 'tell application "Azahar" to quit'],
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
            lines[index] = f"{key}={remaining.pop(setting)}{ending}"
    for (wanted_section, key), value in remaining.items():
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


def configure_profile(profile, mode):
    config = profile / AZAHAR_DATA / "config" / "qt-config.ini"
    set_ini_values(config, {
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
    })


def set_new_game_marker(profile, enabled):
    marker = profile / AZAHAR_DATA / "sdmc" / NEW_GAME_MARKER
    if enabled:
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.write_text("", encoding="utf-8")
    else:
        marker.unlink(missing_ok=True)


def set_input_script(profile, source):
    # task-7.9: copy the script, or remove it
    target = profile / AZAHAR_DATA / "sdmc" / INPUT_SCRIPT
    if source:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    else:
        target.unlink(missing_ok=True)


def set_draw_distance(profile, text):
    # task-8.7: write the scale file, or remove it
    target = profile / AZAHAR_DATA / "sdmc" / DRAW_DISTANCE_FILE
    if text is not None:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text + "\n", encoding="utf-8")
    else:
        target.unlink(missing_ok=True)


class NewGameSwitch:
    # Marker present only inside the block; absent before and after.
    def __init__(self, profile, enabled, input_script=None, draw_distance=None):
        self.profile = profile
        self.enabled = enabled
        self.input_script = input_script
        self.draw_distance = draw_distance

    def __enter__(self):
        set_new_game_marker(self.profile, self.enabled)
        set_input_script(self.profile, self.input_script)
        set_draw_distance(self.profile, self.draw_distance)
        return self

    def __exit__(self, *_):
        set_new_game_marker(self.profile, False)
        set_input_script(self.profile, None)
        set_draw_distance(self.profile, None)


def read_snapshot(path):
    # file identity and contents from one open
    try:
        with path.open("rb") as handle:
            return os.fstat(handle.fileno()).st_ino, handle.read()
    except OSError:
        return None, b""


class NativeLogTail:
    # task-6.26: joins the rotated generations into one ordered stream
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

    def poll(self):
        inode, current = read_snapshot(self.current)
        known = bytes(self.stream[len(self.stream) - self.generation:])
        replaced = self.inode is not None and inode is not None and inode != self.inode
        if current.startswith(known) and not replaced:
            self.stream += current[self.generation:]
            self.generation = len(current)
            self.inode = inode if inode is not None else self.inode
            return
        # rotated: finish the old generation from the previous file
        _, previous = read_snapshot(self.previous)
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

    def text(self):
        if self.decoded_size != len(self.stream):
            self.decoded = self.stream.decode("utf-8", errors="replace")
            self.decoded_size = len(self.stream)
        return self.decoded


def hold_run(pid, emulator_log, seconds, native=None):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if native is not None:
            native.poll()
        if find_fault(emulator_log.read_text(encoding="utf-8", errors="replace")):
            return
        if pid not in azahar_processes():
            raise RunnerError("Azahar exited during the hold")
        time.sleep(0.5)


def launch_azahar(app, profile, rom, log):
    command = [
        "open", "-g", "-F", "-a", str(app),
        "--env", f"HOME={profile}", "--args", str(rom),
    ]
    log.write("Launch: " + " ".join(command) + "\n")
    log.flush()
    result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=15)
    if result.returncode:
        raise RunnerError(f"open returned {result.returncode}; see launcher.log")
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        processes = azahar_processes()
        if len(processes) == 1:
            return next(iter(processes))
        if len(processes) > 1:
            raise RunnerError("more than one Azahar process started")
        time.sleep(0.1)
    raise RunnerError("Azahar did not start; LaunchServices may be showing a modal")


class RPCClient:
    def __init__(self, timeout=15):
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
        self.socket.sendto(header + payload, RPC_ADDRESS)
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


def save_screenshots(output, width, height, pixels):
    if (width, height) != (400, 480):
        raise RunnerError(f"unexpected screenshot layout {width}x{height}; expected 400x480")
    write_png(output / "screens.png", width, height, pixels)
    write_png(output / "top.png", 400, 240, pixels[:400 * 240 * 3])
    bottom = bytearray()
    for y in range(240, 480):
        row = pixels[(y * width + 40) * 3:(y * width + 360) * 3]
        bottom.extend(row)
    write_png(output / "bottom.png", 320, 240, bytes(bottom))


def capture_with_retries(output):
    last_error = None
    for attempt in range(3):
        client = RPCClient()
        try:
            width, height, pixels = client.capture()
            save_screenshots(output, width, height, pixels)
            return
        except RPCError as error:
            last_error = error
            time.sleep(0.25 * (attempt + 1))
        finally:
            client.close()
    raise RunnerError(f"could not capture both screens: {last_error}")


def find_fault(emulator_log):
    match = FAULT_TYPE.search(emulator_log)
    if not match:
        return None
    report = emulator_log[match.start():]
    pc = FAULT_PC.search(report)
    if not pc:
        return {"type": match.group(1), "address": None, "report": report}
    return {"type": match.group(1), "address": int(pc.group(1), 16), "report": report}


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


def run_attempt(options, profile, app, mode):
    output = options.output / mode
    shutil.rmtree(output, ignore_errors=True)
    output.mkdir(parents=True)
    native_log = profile / AZAHAR_DATA / "sdmc" / NATIVE_LOG
    previous_log = profile / AZAHAR_DATA / "sdmc" / PREVIOUS_NATIVE_LOG
    native = NativeLogTail(native_log, previous_log)
    emulator_log = profile / AZAHAR_DATA / "log" / "azahar_log.txt"
    result = {
        "mode": mode,
        "path": str(output),
        "marker_seen": False,
        "screenshots": False,
        "fault": None,
        "error": None,
    }
    pid = None
    try:
        native_log.parent.mkdir(parents=True, exist_ok=True)
        emulator_log.parent.mkdir(parents=True, exist_ok=True)
        native_log.write_text("", encoding="utf-8")
        previous_log.unlink(missing_ok=True)
        emulator_log.write_text("", encoding="utf-8")
        configure_profile(profile, mode)
        # task-8.7: superseded, without the draw distance file
        # with NewGameSwitch(profile, options.new_game, getattr(options, "input_script", None)), (output / "launcher.log").open("w", encoding="utf-8") as launcher_log:
        switch = NewGameSwitch(profile, options.new_game, getattr(options, "input_script", None),
                               getattr(options, "draw_distance", None))
        with switch, (output / "launcher.log").open("w", encoding="utf-8") as launcher_log:
            try:
                pid = launch_azahar(app, profile, options.rom, launcher_log)
                result["pid"] = pid
                deadline = time.monotonic() + options.timeout
                while time.monotonic() < deadline:
                    # task-6.26: superseded, read only the current file
                    # native_text = native_log.read_text(encoding="utf-8", errors="replace")
                    native.poll()
                    emulator_text = emulator_log.read_text(encoding="utf-8", errors="replace")
                    cpu_jit = CPU_JIT.search(emulator_text)
                    expected_jit = "true" if mode == "jit" else "false"
                    if cpu_jit and cpu_jit.group(1) != expected_jit:
                        raise RunnerError(f"Azahar reports Core_UseCpuJit: {cpu_jit.group(1)}; expected {expected_jit}")
                    # if options.marker in native_text:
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
                    hold_run(pid, emulator_log, options.hold, native)
                    emulator_text = emulator_log.read_text(encoding="utf-8", errors="replace")
                if result["marker_seen"] and not find_fault(emulator_text):
                    capture_with_retries(output)
                    result["screenshots"] = True
            finally:
                close_emulator(pid, launcher_log)
    except (RunnerError, OSError, subprocess.SubprocessError) as error:
        result["error"] = str(error)
    finally:
        # task-6.26: superseded, saved only the current file
        # copy_log(native_log, output / "native.log")
        native.poll()
        (output / "native.log").write_bytes(bytes(native.stream))
        result["native_log_gaps"] = native.gaps
        copy_log(emulator_log, output / "azahar.log")
    emulator_text = (output / "azahar.log").read_text(encoding="utf-8", errors="replace")
    fault = find_fault(emulator_text)
    if fault:
        fault["resolution"] = resolve_fault(fault, options.elf, options.addr2line)
        result["fault"] = fault
        with (output / "fault.log").open("w", encoding="utf-8") as fault_log:
            fault_log.write(fault["report"].rstrip() + "\n\nResolved faulting PC:\n" + fault["resolution"] + "\n")
    return result


def completed(attempt):
    return attempt["marker_seen"] and attempt["screenshots"] and not attempt["fault"] and not attempt["error"]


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
    return "fail", f"FAIL: {last['error'] or 'run did not complete'}"


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", nargs="?", type=Path, default=DEFAULT_ROM)
    parser.add_argument("--profile", type=Path, default=os.environ.get("AZAHAR_HOME") or None,
                        required=not os.environ.get("AZAHAR_HOME"))
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--app", type=Path, default=Path.home() / "Applications" / "Azahar.app")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--addr2line", type=Path, default=default_addr2line())
    parser.add_argument("--mode", choices=("jit", "interpreter"), default="jit")
    parser.add_argument("--marker")
    parser.add_argument("--timeout", type=float, default=90)
    parser.add_argument("--new-game", action="store_true", help="start a new game without input for this run")
    parser.add_argument("--until-control", action="store_true",
                        help="imply --new-game and wait until the player has control")
    parser.add_argument("--hold", type=float, default=0, help="seconds to keep running after the marker")
    parser.add_argument("--input-script", type=Path,
                        help="imply --new-game and drive the controls from this script after player control")
    parser.add_argument("--draw-distance", metavar="SCALE",
                        help="write this draw distance scale file for this run (the game clamps 0.3 to 1.0)")
    options = parser.parse_args()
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
    if not (options.app / "Contents" / "MacOS" / "azahar").is_file():
        parser.error(f"Azahar application does not exist: {options.app}")
    if options.addr2line and not options.addr2line.is_file():
        parser.error(f"addr2line does not exist: {options.addr2line}")
    if options.timeout <= 0:
        parser.error("--timeout must be positive")
    if options.hold < 0:
        parser.error("--hold must not be negative")
    if not options.marker:
        parser.error("--marker must not be empty")
    return options


def main():
    options = parse_args()
    LOCK_PATH.parent.mkdir(parents=True, exist_ok=True)
    lock = LOCK_PATH.open("w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("FAIL: another emulator run holds the lock", file=sys.stderr)
        return 1
    try:
        running = azahar_processes()
        if running:
            print(f"FAIL: Azahar is already running with PID(s) {', '.join(map(str, running))}", file=sys.stderr)
            return 1
        shutil.rmtree(options.output, ignore_errors=True)
        options.output.mkdir(parents=True)
        attempts = [run_attempt(options, options.profile, options.app, options.mode)]
        if attempts[0]["fault"] and options.mode == "jit":
            print("JIT guest fault; retrying once in interpreter mode", flush=True)
            attempts.append(run_attempt(options, options.profile, options.app, "interpreter"))
        status, message = summarize(options, attempts)
        summary = {
            "status": status,
            "rom": str(options.rom),
            "elf": str(options.elf),
            "profile": str(options.profile),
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
        return 0 if status == "pass" else 1
    finally:
        fcntl.flock(lock, fcntl.LOCK_UN)
        lock.close()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
    sys.exit(main())
