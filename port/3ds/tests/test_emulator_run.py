#!/usr/bin/env python3

import fcntl
import importlib.util
import io
import itertools
import os
from pathlib import Path
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest import mock
import zlib

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("emulator_run", ROOT / "port" / "3ds" / "tools" / "emulator-run.py")
emulator_run = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(emulator_run)


class StepClock:
    # Fake clock: sleeping advances time, runs hook.
    def __init__(self, hook=None):
        self.now = 0.0
        self.hook = hook

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds
        if self.hook:
            self.hook(self.now)


class GameLog:
    # Writes headless.log the way diagnostics_3ds.cpp does, with a small size limit.
    def __init__(self, directory, limit=120):
        self.current = Path(directory) / "headless.log"
        self.previous = Path(directory) / "headless.prev.log"
        self.limit = limit
        self.lines = []
        self.current.write_bytes(b"")

    def write(self, text):
        line = (text + "\n").encode()
        if self.current.exists() and self.current.stat().st_size + len(line) > self.limit:
            self.previous.unlink(missing_ok=True)
            self.current.rename(self.previous)
        with self.current.open("ab") as handle:
            handle.write(line)
        self.lines.append(line)

    def everything(self):
        return b"".join(self.lines)


def read_png(path):
    # Width, height and RGB rows of a picture the runner wrote
    data = Path(path).read_bytes()
    width, height = struct.unpack(">II", data[16:24])
    position, packed = 8, b""
    while position < len(data):
        size, kind = struct.unpack(">I4s", data[position:position + 8])
        if kind == b"IDAT":
            packed += data[position + 8:position + 8 + size]
        position += 12 + size
    lines = zlib.decompress(packed)
    stride = width * 3 + 1
    return width, height, b"".join(lines[y * stride + 1:(y + 1) * stride] for y in range(height))


def top_screen_frame(columns, colour):
    # A top screen frame as the game holds it: column after column, bottom up, blue first
    frame = bytearray()
    for x in range(columns):
        for up in range(240):
            frame.extend(bytes(reversed(colour(x, 239 - up))))
    return bytes(frame)


class FakeGame(emulator_run.RPCClient):
    # Answers the memory requests of a capture from a game with two top screen frames
    PAGE = 0x10002000
    FRAMES = (0x3008CA00, 0x30000000)

    def __init__(self, frames, mode=0x101, processes=(11,), clock=None, present_during=(), slow_chunks=()):
        self.frames = frames
        self.mode = mode
        self.processes = processes
        self.clock = clock
        # Numbers of the 32 KiB reads the game presents a frame during, or that take long
        self.present_during = set(present_during)
        self.slow_chunks = set(slow_chunks)
        self.shown = 0
        self.selected = None
        self.reads = []
        self.chunks = 0

    def record(self):
        slots = b"".join(struct.pack("<7I", 1 - slot, address, address, 720, self.mode, 1 - slot, 0)
                         for slot, address in enumerate(self.FRAMES))
        return bytes([self.shown, 0, 0, 0]) + slots

    def request(self, packet_type, arguments=(0, 0)):
        first, second = arguments
        if packet_type == emulator_run.RPC_PROCESS_LIST:
            return struct.pack("<I", len(self.processes)) + b"".join(
                struct.pack("<IQ8s", process, 0, b"game") for process in self.processes)
        if packet_type == emulator_run.RPC_SELECT_PROCESS:
            self.selected = second
            return b""
        if packet_type != emulator_run.RPC_READ_MEMORY:
            raise AssertionError(f"unexpected packet type {packet_type}")
        self.reads.append((first, second))
        page = first & ~0xFFF
        if page == self.PAGE and first - page >= 0x200:
            return self.record()[first - page - 0x200:][:second]
        for slot, address in enumerate(self.FRAMES):
            if address <= first < address + len(self.frames[slot]):
                if second > 8:
                    self.chunks += 1
                    if self.chunks in self.present_during:
                        self.shown = 1 - self.shown
                    if self.chunks in self.slow_chunks:
                        self.clock.now += 0.03
                return self.frames[slot][first - address:][:second]
        return bytes(second)


class EmulatorRunTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build" / "3ds").mkdir(parents=True, exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="emulator-run-", dir=ROOT / "build" / "3ds")

    def tearDown(self):
        self.temporary.cleanup()

    def test_guest_fault_pc_is_extracted(self):
        log = """[ 1.0] Core <Critical> core/arm/exception_handler.cpp:LogException:98:
Thread: main (ID: 1)
Exception Type: Data Abort

Registers:

    SP    0x08000000     LR    0x00123456     PC    0x00101235

Stack Dump:
"""
        fault = emulator_run.find_fault(log)
        self.assertEqual(fault["type"], "Data Abort")
        self.assertEqual(fault["address"], 0x00101235)
        self.assertIn("Exception Type: Data Abort", fault["report"])
        self.assertIsNone(emulator_run.find_fault("ordinary emulator output"))

    def test_unmapped_accesses_fail_a_run_that_reached_its_marker(self):
        prefix = "[ 112.189310] HW.Memory <Error> core/memory.cpp:UnmappedAccess:579: unmapped "
        log = (prefix + "Read8 @ 0x00000036 at PC 0x001EA990\n"
               + prefix + "Write32 0x0085B760 @ 0x00000024 at PC 0x001EA994\n")
        found = emulator_run.find_unmapped(log)
        self.assertEqual(found, [{"access": "Read8", "target": 0x36, "address": 0x1EA990},
                                 {"access": "Write32", "target": 0x24, "address": 0x1EA994}])
        options = SimpleNamespace(mode="jit", marker="state: GS_FRONTEND")
        attempt = {"marker_seen": True, "screenshots": True, "fault": None, "error": None}
        self.assertEqual(emulator_run.summarize(options, [attempt])[0], "pass")
        attempt["unmapped"] = {"count": 2, **found[0], "resolution": "0x001ea990 Restore Camera.cpp:5664"}
        self.assertEqual(emulator_run.summarize(options, [attempt]),
                         ("port-defect", "FAIL: 2 accesses to unmapped memory, which stop the console; first Read8 at "
                                         "0x00000036 from 0x001ea990 Restore Camera.cpp:5664"))

    def test_the_runners_own_display_page_reads_are_no_unmapped_accesses(self):
        line = ("[ 3.8] HW.Memory <Error> core/memory.cpp:ReadBlockImpl:193: unmapped ReadBlock @ 0x{0:08X} "
                "(start address = 0x{0:08X}, size = 60) at PC 0x005BE15C\n")
        self.assertEqual(emulator_run.find_unmapped(line.format(0x10007200)), [])
        self.assertEqual(emulator_run.find_unmapped("ordinary emulator output"), [])
        self.assertEqual([entry["target"] for entry in emulator_run.find_unmapped(line.format(0x10008200)
                                                                                  + line.format(0x200))],
                         [0x10008200, 0x200])

    def test_an_attempt_records_its_first_unmapped_access(self):
        def marker(game):
            game.write("[4005887140000] test switch: player control")

        def stray(_game):
            log = Path(self.temporary.name) / "profile" / emulator_run.AZAHAR_DATA / "log" / "azahar_log.txt"
            log.write_text("unmapped Read32 @ 0x00000598 at PC 0x001EA990\n", encoding="utf-8")

        result, _, _ = self.run_scripted_attempt([marker, stray], hold=2, limit=400)
        self.assertEqual((result["unmapped"]["count"], result["unmapped"]["target"]), (1, 0x598))
        self.assertFalse(emulator_run.completed(result))

    def test_profile_update_preserves_existing_settings(self):
        config = Path(self.temporary.name) / "qt-config.ini"
        config.write_text("""[Core]
use_cpu_jit=true
use_cpu_jit\\default=false

[Data%20Storage]
sdmc_directory=/private/assets/
""", encoding="utf-8")
        emulator_run.set_ini_values(config, {
            ("Core", "use_cpu_jit"): "false",
            ("UI", "confirmClose"): "false",
        })
        text = config.read_text(encoding="utf-8")
        self.assertIn("use_cpu_jit=false\n", text)
        self.assertIn("use_cpu_jit\\default=false\n", text)
        self.assertIn("sdmc_directory=/private/assets/\n", text)
        self.assertIn("[UI]\nconfirmClose=false\n", text)

    def test_interpreter_retry_distinguishes_port_defects(self):
        options = SimpleNamespace(mode="jit", marker="state: GS_FRONTEND")
        passed = {"marker_seen": True, "screenshots": True, "fault": None, "error": None}
        faulted = {"marker_seen": False, "screenshots": False, "fault": {"resolution": "fault"}, "error": None}
        self.assertEqual(emulator_run.summarize(options, [faulted, passed])[0], "jit-fault")
        self.assertEqual(emulator_run.summarize(options, [faulted, faulted])[0], "port-defect")

    def test_raw_layout_produces_both_screens(self):
        width, height = 400, 480
        pixels = bytearray([255, 0, 0] * (width * height))
        for y in range(240, height):
            for x in range(40, 360):
                offset = (y * width + x) * 3
                pixels[offset:offset + 3] = b"\x00\xff\x00"
        output = Path(self.temporary.name)
        emulator_run.save_screenshots(output, width, height, bytes(pixels))
        expected = {"screens.png": (400, 480), "top.png": (400, 240), "bottom.png": (320, 240)}
        for name, dimensions in expected.items():
            data = (output / name).read_bytes()
            self.assertTrue(data.startswith(b"\x89PNG\r\n\x1a\n"))
            self.assertEqual(struct.unpack(">II", data[16:24]), dimensions)

    def test_wide_capture_holds_the_full_width_with_the_bottom_screen_centred(self):
        screenshot = bytearray([255, 0, 0] * (400 * 480))
        for y in range(240, 480):
            for x in range(40, 360):
                screenshot[(y * 400 + x) * 3:(y * 400 + x) * 3 + 3] = b"\x00\xff\x00"
        wide = b"".join(bytes([x % 256, y, x // 256]) for y in range(240) for x in range(800))
        output = Path(self.temporary.name)
        emulator_run.save_screenshots(output, 400, 480, bytes(screenshot), wide)
        self.assertEqual(read_png(output / "top.png"), (800, 240, wide))
        self.assertEqual(read_png(output / "bottom.png"), (320, 240, b"\x00\xff\x00" * (320 * 240)))
        width, height, rows = read_png(output / "screens.png")
        self.assertEqual((width, height), (800, 480))
        self.assertEqual(rows[:800 * 240 * 3], wide)
        lower = b"\x00\x00\x00" * 240 + b"\x00\xff\x00" * 320 + b"\x00\x00\x00" * 240
        self.assertEqual(rows[800 * 240 * 3:], lower * 240)

    def test_capture_in_the_400_pixel_mode_is_the_screenshot_as_before(self):
        screenshot = bytes(range(256)) * (400 * 480 * 3 // 256)
        output = Path(self.temporary.name)
        emulator_run.save_screenshots(output, 400, 480, screenshot, None)
        self.assertEqual(read_png(output / "screens.png"), (400, 480, screenshot))
        self.assertEqual(read_png(output / "top.png"), (400, 240, screenshot[:400 * 240 * 3]))
        self.assertEqual(read_png(output / "bottom.png")[:2], (320, 240))
        for mode in (0x141, 0x121):
            game = FakeGame((b"", b""), mode=mode)
            with mock.patch.object(emulator_run, "time", StepClock()):
                self.assertIsNone(game.wide_top())
            # Only the display pages are read: no byte of a frame
            self.assertTrue(all(address in range(0x10000000, 0x10003000) for address, _ in game.reads))

    def test_top_frame_names_the_presented_slot_and_the_wide_mode(self):
        def record(shown, mode, stride=720, addresses=FakeGame.FRAMES):
            return bytes([shown, 1, 0, 0]) + b"".join(struct.pack("<7I", 0, address, address, stride, mode, 0, 0)
                                                     for address in addresses)

        self.assertEqual(emulator_run.top_frame(record(0, 0x101)), (0, 0x3008CA00, True))
        self.assertEqual(emulator_run.top_frame(record(1, 0x101)), (1, 0x30000000, True))
        self.assertEqual(emulator_run.top_frame(record(1, 0x141)), (1, 0x30000000, False))
        self.assertEqual(emulator_run.top_frame(record(0, 0x121)), (0, 0x3008CA00, False))
        self.assertEqual(emulator_run.top_frame(record(0, 0x101, addresses=(0x14000000, 0))), (0, 0x14000000, True))
        # Not a BGR8 top screen record: other pixel format, row size, address, slot or length
        self.assertIsNone(emulator_run.top_frame(record(0, 0x102)))
        self.assertIsNone(emulator_run.top_frame(record(0, 0x101, stride=480)))
        self.assertIsNone(emulator_run.top_frame(record(0, 0x101, addresses=(0x08000000, 0x30000000))))
        self.assertIsNone(emulator_run.top_frame(record(2, 0x101)))
        self.assertIsNone(emulator_run.top_frame(bytes(60)))
        self.assertIsNone(emulator_run.top_frame(b""))

    def test_upright_top_turns_the_frame_into_rows(self):
        colour = lambda x, y: (x % 256, y, x // 256)
        rows = emulator_run.upright_top(top_screen_frame(800, colour), 800)
        self.assertEqual(rows, b"".join(bytes(colour(x, y)) for y in range(240) for x in range(800)))

    def test_wide_top_fetches_the_whole_frame_before_reading_it(self):
        colour = lambda x, y: (x % 256, y, 7)
        game = FakeGame((top_screen_frame(800, colour), bytes(576000)))
        with mock.patch.object(emulator_run, "time", StepClock()):
            rows = game.wide_top()
        self.assertEqual(rows, b"".join(bytes(colour(x, y)) for y in range(240) for x in range(800)))
        self.assertEqual(game.selected, 11)
        frame_reads = [read for read in game.reads if read[0] >= FakeGame.FRAMES[0]]
        self.assertEqual(frame_reads[0], (FakeGame.FRAMES[0], 4))
        self.assertEqual(frame_reads[1:], [(FakeGame.FRAMES[0] + offset, min(32768, 576000 - offset))
                                           for offset in range(0, 576000, 32768)])

    def test_wide_top_reads_again_when_the_game_presents_a_frame_meanwhile(self):
        first = top_screen_frame(800, lambda x, y: (1, 2, 3))
        second = top_screen_frame(800, lambda x, y: (4, 5, 6))
        # The frame in slot 0 is shown first; a present during the read moves on to slot 1
        game = FakeGame((first, second), present_during={3})
        with mock.patch.object(emulator_run, "time", StepClock()):
            rows = game.wide_top()
        self.assertEqual(rows, bytes([4, 5, 6]) * (800 * 240))
        self.assertEqual(game.chunks, 3 + 18)

    def test_wide_top_reads_again_after_a_step_slow_enough_to_hide_two_frames(self):
        clock = StepClock()
        game = FakeGame((top_screen_frame(800, lambda x, y: (1, 2, 3)), bytes(576000)), clock=clock, slow_chunks={5})
        with mock.patch.object(emulator_run, "time", clock):
            rows = game.wide_top()
        self.assertEqual(rows, bytes([1, 2, 3]) * (800 * 240))
        self.assertEqual(game.chunks, 5 + 18)

    def test_wide_top_fails_when_every_read_sees_a_new_frame(self):
        game = FakeGame((bytes(576000), bytes(576000)), present_during=set(range(1, 100)))
        with mock.patch.object(emulator_run, "time", StepClock()):
            with self.assertRaisesRegex(emulator_run.RPCError, "wide top screen changed during each of 12 reads"):
                game.wide_top()
        self.assertEqual(game.chunks, 12)

    def test_wide_top_is_none_without_a_game_screen(self):
        self.assertIsNone(FakeGame((b"", b""), processes=()).wide_top())
        game = FakeGame((b"", b""))
        game.PAGE = 0x20000000
        self.assertIsNone(game.wide_top())
        self.assertEqual(len(game.reads), len(emulator_run.DISPLAY_PAGES))

    def test_capture_passes_the_wide_top_to_the_pictures(self):
        client = mock.Mock()
        client.capture.return_value = (400, 480, b"screenshot")
        client.wide_top.return_value = b"wide"
        with mock.patch.object(emulator_run, "RPCClient", return_value=client) as made, \
                mock.patch.object(emulator_run, "save_screenshots") as save:
            emulator_run.capture_with_retries(Path("/out"), ("127.0.0.1", 45988))
        made.assert_called_once_with(address=("127.0.0.1", 45988))
        save.assert_called_once_with(Path("/out"), 400, 480, b"screenshot", b"wide")
        client.close.assert_called_once()

    def test_capture_is_tried_again_when_the_wide_top_cannot_be_read(self):
        client = mock.Mock()
        client.capture.return_value = (400, 480, b"screenshot")
        client.wide_top.side_effect = [emulator_run.RPCError("the wide top screen changed"), b"wide"]
        with mock.patch.object(emulator_run, "RPCClient", return_value=client), \
                mock.patch.object(emulator_run, "time", StepClock()), \
                mock.patch.object(emulator_run, "save_screenshots") as save:
            emulator_run.capture_with_retries(Path("/out"))
        save.assert_called_once_with(Path("/out"), 400, 480, b"screenshot", b"wide")
        self.assertEqual(client.capture.call_count, 2)

    def test_new_game_marker_exists_only_inside_the_run(self):
        profile = Path(self.temporary.name)
        marker = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.NEW_GAME_MARKER
        self.assertFalse(marker.exists())
        with emulator_run.NewGameSwitch(profile, True):
            self.assertTrue(marker.is_file())
        self.assertFalse(marker.exists())
        with self.assertRaises(RuntimeError):
            with emulator_run.NewGameSwitch(profile, True):
                raise RuntimeError("run failed")
        self.assertFalse(marker.exists())

    def test_disabled_switch_removes_a_stale_marker(self):
        profile = Path(self.temporary.name)
        emulator_run.set_new_game_marker(profile, True)
        with emulator_run.NewGameSwitch(profile, False):
            marker = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.NEW_GAME_MARKER
            self.assertFalse(marker.exists())

    def test_lock_path_is_shared_by_worktrees(self):
        base = Path(self.temporary.name)
        main = base / "main"
        gitdir = main / ".git" / "worktrees" / "feature"
        gitdir.mkdir(parents=True)
        (gitdir / "commondir").write_text("../..\n", encoding="utf-8")
        worktree = base / "elsewhere" / "feature"
        worktree.mkdir(parents=True)
        (worktree / ".git").write_text(f"gitdir: {gitdir}\n", encoding="utf-8")
        self.assertEqual(emulator_run.main_checkout_root(worktree), main.resolve())
        self.assertEqual(emulator_run.main_checkout_root(main), main)
        plain = base / "plain"
        plain.mkdir()
        self.assertEqual(emulator_run.main_checkout_root(plain), plain)

    def test_new_game_selects_the_playing_marker(self):
        argv = ["emulator-run.py", "--profile", self.temporary.name]
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = argv + ["--elf", str(elf), "--app", str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit"), str(rom)]
        with mock.patch.object(sys, "argv", base):
            self.assertEqual(emulator_run.parse_args().marker, "state: GS_FRONTEND")
        with mock.patch.object(sys, "argv", base + ["--new-game"]):
            options = emulator_run.parse_args()
        self.assertEqual(options.marker, "state: GS_PLAYING_GAME")
        self.assertTrue(options.new_game)
        with mock.patch.object(sys, "argv", base + ["--new-game", "--marker", "custom"]):
            self.assertEqual(emulator_run.parse_args().marker, "custom")
        with mock.patch.object(sys, "argv", base + ["--until-control"]):
            options = emulator_run.parse_args()
        self.assertEqual(options.marker, "test switch: player control")
        self.assertTrue(options.new_game)
        script = Path(self.temporary.name) / "ride.input"
        with mock.patch.object(sys, "argv", base + ["--input-script", str(script)]):
            with self.assertRaises(SystemExit), mock.patch("sys.stderr"):
                emulator_run.parse_args()
        script.write_text("0 A\n", encoding="utf-8")
        with mock.patch.object(sys, "argv", base + ["--input-script", str(script)]):
            options = emulator_run.parse_args()
        self.assertTrue(options.new_game)
        self.assertEqual(options.input_script, script.resolve())

    def test_input_script_exists_only_inside_the_run(self):
        profile = Path(self.temporary.name) / "profile"
        source = Path(self.temporary.name) / "ride.input"
        source.write_text("0 -\n1000 A 0 156\n", encoding="utf-8")
        target = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.INPUT_SCRIPT
        with emulator_run.NewGameSwitch(profile, True, source):
            self.assertEqual(target.read_text(encoding="utf-8"), "0 -\n1000 A 0 156\n")
        self.assertFalse(target.exists())
        with self.assertRaises(RuntimeError):
            with emulator_run.NewGameSwitch(profile, True, source):
                raise RuntimeError("run failed")
        self.assertFalse(target.exists())
        emulator_run.set_input_script(profile, source)
        with emulator_run.NewGameSwitch(profile, True):
            self.assertFalse(target.exists())

    def make_tail(self):
        directory = Path(self.temporary.name)
        game = GameLog(directory)
        return game, emulator_run.NativeLogTail(game.current, game.previous)

    def test_single_rotation_keeps_the_whole_log_in_order(self):
        game, tail = self.make_tail()
        for number in range(4):
            game.write(f"[{number}] early line {number}")
            tail.poll()
        for number in range(4, 12):
            game.write(f"[{number}] later line {number}")
            tail.poll()
        self.assertTrue(game.previous.exists())
        self.assertLess(game.current.stat().st_size, len(game.everything()))
        self.assertEqual(bytes(tail.stream), game.everything())
        self.assertEqual(tail.gaps, 0)

    def test_every_rotation_is_kept_when_polled_between_them(self):
        game, tail = self.make_tail()
        for number in range(60):
            game.write(f"[{number}] line {number}")
            if number % 3 == 0:
                tail.poll()
        tail.poll()
        # at least three generations were written, only two remain on disk
        self.assertGreater(len(game.everything()), 2 * game.limit + 2 * 40)
        self.assertEqual(bytes(tail.stream), game.everything())
        self.assertEqual(tail.gaps, 0)

    def test_two_rotations_between_polls_are_reported_as_a_gap(self):
        game, tail = self.make_tail()
        game.write("[0] startup")
        tail.poll()
        for number in range(1, 30):
            game.write(f"[{number}] line {number}")
        tail.poll()
        text = tail.text()
        self.assertEqual(tail.gaps, 1)
        self.assertIn("[runner] native log gap", text)
        self.assertTrue(text.startswith("[0] startup\n"))
        self.assertTrue(text.endswith("[29] line 29\n"))
        self.assertNotIn("[1] line 1\n", text)
        # the two generations still on disk are present once and in order
        kept = game.previous.read_bytes() + game.current.read_bytes()
        self.assertEqual(text.count("[29] line 29\n"), 1)
        self.assertIn(kept.decode(), text)

    def test_marker_written_before_a_rotation_is_found(self):
        game, tail = self.make_tail()
        tail.poll()
        game.write("[0] startup")
        game.write("[1] test switch: player control")
        for number in range(2, 9):
            game.write(f"[{number}] line {number}")
        self.assertTrue(game.previous.exists())
        self.assertNotIn(b"player control", game.current.read_bytes())
        tail.poll()
        self.assertIn("test switch: player control", tail.text())
        self.assertEqual(bytes(tail.stream), game.everything())

    def test_missing_current_file_during_rotation_is_tolerated(self):
        game, tail = self.make_tail()
        game.write("[0] startup line")
        tail.poll()
        game.previous.unlink(missing_ok=True)
        game.current.rename(game.previous)
        tail.poll()
        game.write("[1] after rotation")
        tail.poll()
        self.assertEqual(bytes(tail.stream), game.everything())

    def test_partly_written_line_is_completed_by_the_next_poll(self):
        game, tail = self.make_tail()
        with game.current.open("ab") as handle:
            handle.write(b"[0] test switch: player ")
        tail.poll()
        self.assertNotIn("player control", tail.text())
        with game.current.open("ab") as handle:
            handle.write(b"control\n")
        tail.poll()
        self.assertEqual(tail.text(), "[0] test switch: player control\n")

    def test_truncation_in_place_does_not_duplicate_earlier_lines(self):
        game, tail = self.make_tail()
        for number in range(8):
            game.write(f"[{number}] line {number}")
            tail.poll()
        before = bytes(tail.stream)
        game.current.write_bytes(b"")
        game.write("[8] after truncation")
        tail.poll()
        self.assertTrue(bytes(tail.stream).startswith(before))
        self.assertEqual(bytes(tail.stream).count(b"[0] line 0\n"), 1)
        self.assertTrue(bytes(tail.stream).endswith(b"[8] after truncation\n"))

    def test_hold_captures_both_screens_at_each_interval(self):
        def marker(game):
            game.write("[0] test switch: player control")

        port = emulator_run.RPC_ADDRESS[1] + 2
        result, _, _ = self.run_scripted_attempt([marker], hold=5, extra={"capture_every": 2, "rpc_port": port})
        self.assertEqual(result["captures"], [2, 4])
        # the end-of-run capture follows the interval ones, all on the slot's port
        calls = self.capture.call_args_list
        self.assertEqual([call.args[0].name for call in calls], ["0002s", "0004s", "jit"])
        self.assertEqual({call.args[1] for call in calls}, {(emulator_run.RPC_ADDRESS[0], port)})

    def test_hold_captures_both_screens_at_matching_log_lines(self):
        def marker(game):
            game.write("[0] test input: snap: early.dusk before the hold")
            game.write("[0] test switch: player control")

        def dusk(game):
            game.write("[1] test input: snap: market.dusk clock=20:38")

        def other(game):
            game.write("[2] test input: snap: market.0 clock=12:05")

        def night(game):
            game.write("[3] test input: snap: market.night clock=00:38")

        port = emulator_run.RPC_ADDRESS[1] + 2
        extra = {"capture_on": r"snap: \S+\.(dusk|night) ", "rpc_port": port}
        result, _, _ = self.run_scripted_attempt([marker, dusk, other, night], hold=3, limit=400, extra=extra)
        self.assertEqual([c["name"] for c in result["log_captures"]], ["log-01", "log-02"])
        self.assertEqual([c["line"] for c in result["log_captures"]],
                         ["[1] test input: snap: market.dusk clock=20:38", "[3] test input: snap: market.night clock=00:38"])
        calls = self.capture.call_args_list
        self.assertEqual([call.args[0].name for call in calls], ["log-01", "log-02", "jit"])
        self.assertEqual({call.args[1] for call in calls}, {(emulator_run.RPC_ADDRESS[0], port)})

    def test_hold_captures_a_matching_line_that_arrived_with_the_marker(self):
        def marker(game):
            # One read of the log finds the marker and the snap that follows it at once
            game.write("[0] test input: snap: before.0 clock=12:00")
            game.write("[0] test switch: player control")
            game.write("[200] test input: snap: first.0 clock=12:00")
            game.write("[200] dbg: counters of the snap")

        def second(game):
            game.write("[3000] test input: snap: second.0 clock=12:00")

        extra = {"capture_on": r"test input: snap: \S+ "}
        result, _, _ = self.run_scripted_attempt([marker, second], hold=3, limit=400, extra=extra)
        self.assertEqual([(c["name"], c["line"]) for c in result["log_captures"]],
                         [("log-01", "[200] test input: snap: first.0 clock=12:00"),
                          ("log-02", "[3000] test input: snap: second.0 clock=12:00")])
        # The first one is taken as the hold begins
        self.assertEqual(result["log_captures"][0]["seconds"], 0.0)
        self.assertEqual([call.args[0].name for call in self.capture.call_args_list], ["log-01", "log-02", "jit"])

    def test_hold_ends_at_once_at_a_matching_line_that_arrived_with_the_marker(self):
        later = []

        def marker(game):
            game.write("[0] test switch: player control")
            game.write("[150] exit requested: Script")
            game.write("[160] clean exit: Script")

        with mock.patch("sys.stdout", io.StringIO()):
            result, _, _ = self.run_scripted_attempt([marker, lambda game: later.append(game)], hold=60, limit=400,
                                                     extra={"hold_until": r"clean exit"})
        # No wait of the hold ran: the step after the marker never came
        self.assertEqual((result["left"], later), ("Script", []))

    def test_lines_count_from_the_one_after_the_marker(self):
        after = emulator_run.after_marker
        text = "[0] early\n[1] test switch: player control\n[2] snap\n[3] test switch: player control\n"
        self.assertEqual(text[after(text, "test switch: player control"):], "[2] snap\n[3] test switch: player control\n")
        self.assertEqual(text[after(text, "[3] test switch"):], "")
        # Nothing counts before a marker whose line is unfinished, an absent one, or none
        for partial, marker in (("[0] early\n[1] test switch: player con", "test switch"), (text, "state: GS_FRONTEND"),
                                (text, None), ("", "test switch")):
            self.assertEqual(after(partial, marker), len(partial))

    # Verify hold ends after capturing the matching log line
    def test_hold_ends_at_the_matching_log_line(self):
        def marker(game):
            game.write("[0] test switch: player control")

        def first(game):
            game.write("[1] test input: snap: a.0 clock=12:00")

        def last(game):
            game.write("[2] test input: snap: b.0 clock=12:00")

        def after(game):
            game.write("[3] test input: snap: c.0 clock=12:00")

        port = emulator_run.RPC_ADDRESS[1] + 2
        extra = {"capture_on": r"snap: \S+ ", "hold_until": r"snap: b\.0 ", "rpc_port": port}
        result, _, _ = self.run_scripted_attempt([marker, first, last, after], hold=60, limit=400, extra=extra)
        # the line after the matching one is not captured: the hold ended
        self.assertEqual([c["name"] for c in result["log_captures"]], ["log-01", "log-02"])
        self.assertTrue(result["log_captures"][1]["line"].endswith("snap: b.0 clock=12:00"))

    def test_hold_until_option_is_checked(self):
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = ["emulator-run.py", "--profile", self.temporary.name, "--elf", str(elf), "--app",
                str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit"),
                str(rom)]
        with mock.patch.object(sys, "argv", base):
            self.assertIsNone(emulator_run.parse_args().hold_until)
        with mock.patch.object(sys, "argv", base + ["--hold-until", r"snap: b\.0 "]):
            self.assertEqual(emulator_run.parse_args().hold_until, r"snap: b\.0 ")
        with mock.patch.object(sys, "argv", base + ["--hold-until", "snap: (b"]), \
                mock.patch("sys.stderr"), self.assertRaises(SystemExit):
            emulator_run.parse_args()

    def test_clean_exit_skips_final_capture_and_passes(self):
        def marker(game):
            game.write("[4005887140000] test switch: player control")

        def quit_game(game):
            game.write("[4005887148734] exit requested: Script")
            game.write("[4005887149320] clean exit: Script")

        with mock.patch("sys.stdout", io.StringIO()) as stdout:
            result, _, _ = self.run_scripted_attempt([marker, quit_game], hold=60, limit=400,
                                                     extra={"hold_until": r"clean exit"})
        self.capture.assert_not_called()
        self.assertEqual(result["left"], "Script")
        self.assertFalse(result["screenshots"])
        self.assertEqual(stdout.getvalue(),
                         "the game left by itself (clean exit: Script); final capture skipped\n")
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result]),
                         ("pass", "PASS: jit reached 'test switch: player control'"))
        self.lock_directory()
        code, _, _, _, output = self.run_main(attempt=result)
        self.assertEqual(code, 0)
        summary = emulator_run.json.loads((output / "summary.json").read_text(encoding="utf-8"))
        self.assertEqual(summary["status"], "pass")
        self.assertEqual(summary["attempts"][0]["left"], "Script")

    def test_capture_failure_without_clean_exit_still_fails(self):
        def marker(game):
            game.write("[1] test switch: player control")

        message = "could not capture both screens: screenshot RPC timed out"
        result, _, _ = self.run_scripted_attempt([marker], hold=0,
                                                 capture_error=emulator_run.RunnerError(message))
        self.capture.assert_called_once()
        self.assertIsNone(result["left"])
        self.assertEqual(result["error"], message)
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result]), ("fail", f"FAIL: {message}"))

    def test_rejected_input_script_fails_the_run(self):
        def marker(game):
            game.write("[1] test input: script error: line 12")
            game.write("[2] test switch: player control")

        result, _, _ = self.run_scripted_attempt([marker], hold=0, limit=400, expect_error=True)
        message = "the game rejected the input script (line 12)"
        self.assertTrue(result["marker_seen"])
        self.assertEqual(result["error"], message)
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result]), ("fail", f"FAIL: {message}"))
        self.lock_directory()
        code, _, _, _, output = self.run_main(attempt=result)
        self.assertNotEqual(code, 0)
        summary = emulator_run.json.loads((output / "summary.json").read_text(encoding="utf-8"))
        self.assertEqual(summary["status"], "fail")

    def test_loaded_input_script_is_not_reported_as_rejected(self):
        game, tail = self.make_tail()
        game.write("[1] test input: script loaded: 153 steps")
        self.assertIsNone(emulator_run.script_rejected(tail))
        game.write("[2] test input: script error: too large")
        self.assertEqual(emulator_run.script_rejected(tail), "too large")

    def test_game_left_returns_the_last_clean_exit_reason(self):
        game, tail = self.make_tail()
        game.write("[1] still running")
        self.assertIsNone(emulator_run.game_left(tail))
        game.write("[2] clean exit: Script")
        game.write("[3] clean exit: HOME menu")
        self.assertEqual(emulator_run.game_left(tail), "HOME menu")

    # Labeled captures: every --capture-on line has its picture or is named with a cause

    TIMED_OUT = "could not capture both screens: screenshot RPC timed out"
    LEFT_CAUSE = ("the game had already left by itself (clean exit: Script); run again or leave more time before "
                  "the script's quit")
    HOLD_CAUSE = "the hold ended first; a longer --hold covers it"

    def snap(self, label):
        return f"[1] test input: snap: {label} clock=12:00"

    def control_marker(self, game):
        game.write("[0] test switch: player control")

    def run_labeled(self, steps, hold=3, **keywords):
        extra = {"capture_on": r"test input: snap: \S+ ", **keywords.pop("extra", {})}
        with mock.patch("sys.stdout", io.StringIO()):
            result, _, _ = self.run_scripted_attempt([self.control_marker, *steps], hold=hold, limit=4000, extra=extra,
                                                     expect_error=True, **keywords)
        return result

    def assert_missing(self, result, matched, *missing):
        self.assertEqual(result["log_captures_matched"], matched)
        self.assertEqual([(entry["line"], entry["cause"]) for entry in result["log_captures_missing"]], list(missing))
        self.assertEqual(len(result["log_captures"]), matched - len(missing))

    def test_snap_read_with_the_clean_exit_is_missing_and_named(self):
        def last(game):
            game.write(self.snap("b.0"))
            game.write("[2] clean exit: Script")

        result = self.run_labeled([lambda game: game.write(self.snap("a.0")), last], hold=60,
                                  extra={"hold_until": "clean exit"})
        # No request goes to a game that has left, and the first capture stays
        self.assertEqual([call.args[0].name for call in self.capture.call_args_list], ["log-01"])
        self.assertEqual([entry["name"] for entry in result["log_captures"]], ["log-01"])
        self.assertEqual(result["left"], "Script")
        self.assert_missing(result, 2, (self.snap("b.0"), self.LEFT_CAUSE))
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result]),
                         ("fail", f"FAIL: 1 of 2 --capture-on captures missing: '{self.snap('b.0')}' ({self.LEFT_CAUSE})"))

    def test_game_that_leaves_during_the_request_is_told_apart_from_an_emulator_fault(self):
        games = []

        def snap(game):
            games.append(game)
            game.write(self.snap("a.0"))

        def leave(*arguments):
            games[0].write("[2] clean exit: Script")
            raise emulator_run.RunnerError(self.TIMED_OUT)

        result = self.run_labeled([snap], capture_error=leave)
        self.capture.assert_called_once()
        self.assert_missing(result, 1, (self.snap("a.0"), self.LEFT_CAUSE))
        self.assertNotIn("timed out", result["error"])

    def test_failed_request_of_a_running_game_keeps_the_other_captures(self):
        def take(directory, address):
            if directory.name == "log-02":
                raise emulator_run.RunnerError(self.TIMED_OUT)
            (directory / "top.png").write_bytes(b"picture")

        steps = [lambda game, label=label: game.write(self.snap(label)) for label in ("a.0", "b.0", "c.0")]
        result = self.run_labeled(steps, capture_error=take)
        cause = f"{self.TIMED_OUT}, with no clean exit logged"
        self.assert_missing(result, 3, (self.snap("b.0"), cause))
        self.assertEqual(result["error"], f"1 of 3 --capture-on captures missing: '{self.snap('b.0')}' ({cause})")
        # A directory keeps the position of its line, so the missing one leaves a gap
        self.assertEqual([entry["name"] for entry in result["log_captures"]], ["log-01", "log-03"])
        captures = Path(result["path"]) / "captures"
        self.assertEqual(sorted(str(path.relative_to(captures)) for path in captures.rglob("*")),
                         ["log-01", "log-01/top.png", "log-03", "log-03/top.png"])
        self.assertTrue(result["screenshots"])

    def test_snap_in_the_last_wait_of_the_hold_is_captured(self):
        result = self.run_labeled([lambda game: game.write(self.snap("a.0"))], hold=0.5)
        self.assertIsNone(result["error"])
        self.assert_missing(result, 1)
        self.assertEqual([call.args[0].name for call in self.capture.call_args_list], ["log-01", "jit"])

    def test_snap_after_the_last_read_of_the_hold_is_missing(self):
        games = []

        def snap(game):
            games.append(game)
            game.write(self.snap("a.0"))

        def final(directory, address):
            if directory.name == "jit":
                games[0].write(self.snap("b.0"))

        result = self.run_labeled([snap], hold=1, capture_error=final)
        self.assert_missing(result, 2, (self.snap("b.0"), self.HOLD_CAUSE))
        self.assertEqual(result["error"],
                         f"1 of 2 --capture-on captures missing: '{self.snap('b.0')}' ({self.HOLD_CAUSE})")

    def test_failure_past_the_deadline_sends_no_further_request(self):
        def both(game):
            game.write(self.snap("a.0"))
            game.write(self.snap("b.0"))

        def fail(directory, address):
            if directory.name != "jit":
                raise emulator_run.RunnerError(self.TIMED_OUT)

        result = self.run_labeled([both], hold=0.5, capture_error=fail)
        self.assertEqual([call.args[0].name for call in self.capture.call_args_list], ["log-01", "jit"])
        self.assert_missing(result, 2, (self.snap("a.0"), f"{self.TIMED_OUT}, with no clean exit logged"),
                            (self.snap("b.0"), self.HOLD_CAUSE))

    def test_lines_after_the_one_that_ends_the_hold_are_not_asked_for(self):
        def both(game):
            game.write(self.snap("a.0"))
            game.write(self.snap("b.0"))

        result = self.run_labeled([both], hold=60, extra={"hold_until": r"snap: a\.0 "})
        self.assertIsNone(result["error"])
        self.assert_missing(result, 1)

    def test_missing_lines_of_one_cause_are_named_together(self):
        missing = [{"line": line, "cause": cause} for line, cause in (("a", "one"), ("b", "two"), ("c", "one"))]
        self.assertEqual(emulator_run.missing_captures(4, missing),
                         "3 of 4 --capture-on captures missing: 'a', 'c' (one); 'b' (two)")

    def test_run_ends_with_a_summary_of_its_labeled_captures(self):
        self.lock_directory()
        attempt = {"mode": "jit", "path": "jit", "marker_seen": True, "screenshots": True, "fault": None, "error": None,
                   "log_captures": [{"name": "log-01", "seconds": 1.0, "line": "a"}], "log_captures_matched": 1,
                   "log_captures_missing": []}
        code, _, _, _, _ = self.run_main(attempt=attempt)
        self.assertEqual((code, self.printed[-1]), (0, "jit: --capture-on matched 1 lines, captured 1, missing none"))
        attempt.update(error="missing", log_captures_matched=3,
                       log_captures_missing=[{"line": "b", "cause": "one"}, {"line": "c", "cause": "two"}])
        code, _, _, _, output = self.run_main(attempt=attempt)
        self.assertEqual((code, self.printed[-1]),
                         (1, "jit: --capture-on matched 3 lines, captured 1, missing 'b', 'c'"))
        summary = emulator_run.json.loads((output / "summary.json").read_text(encoding="utf-8"))
        self.assertEqual(summary["attempts"][0]["log_captures_missing"], attempt["log_captures_missing"])
        # A run without --capture-on prints no such line
        self.run_main()
        self.assertFalse([line for line in self.printed if "--capture-on" in line])

    def run_scripted_attempt(self, steps, hold, limit=160, extra=None, stale=None, capture_error=None,
                             expect_error=False, launch_error=None, homes=None, configure=None):
        # launch_error: raised by the launch, as when no new instance is detected
        # homes: pid -> HOME of the Azahar processes running beside the run
        # configure: called in place of the profile configuration, which is skipped otherwise
        profile = Path(self.temporary.name) / "profile"
        sdmc = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.NATIVE_LOG.parent
        sdmc.mkdir(parents=True)
        # Create stale log files left by an earlier run
        for name, text in (stale or {}).items():
            (sdmc / name).write_text(text, encoding="utf-8")
        (sdmc / "headless.prev.log").write_text("[0] stale line from an earlier run\n", encoding="utf-8")
        (sdmc / "headless.log").write_text("[0] stale current line\n", encoding="utf-8")
        output = Path(self.temporary.name) / "output"
        output.mkdir()
        options = SimpleNamespace(output=output, rom=profile / "game.3dsx", elf=profile / "game.elf", addr2line=None,
                                  marker="test switch: player control", timeout=60, hold=hold, new_game=True)
        options.__dict__.update(extra or {})
        self.launch_calls = []
        self.launch_keywords = []
        self.capture = mock.Mock(side_effect=capture_error)
        self.close = mock.Mock()
        self.configure = mock.Mock(side_effect=configure)

        class Clock:
            def __init__(self):
                self.now = 0.0
                self.game = None
                self.remaining = list(steps)

            def monotonic(self):
                return self.now

            def sleep(self, seconds):
                self.now += seconds
                if self.remaining:
                    self.remaining.pop(0)(self.game)

        clock = Clock()

        def launch(*arguments, **keywords):
            self.launch_calls.append(arguments)
            self.launch_keywords.append(keywords)
            if launch_error is not None:
                raise launch_error
            clock.game = GameLog(sdmc, limit)
            return 4242

        with mock.patch.object(emulator_run, "time", clock), \
                mock.patch.object(emulator_run, "configure_profile", self.configure), \
                mock.patch.object(emulator_run, "launch_azahar", launch), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {4242: "azahar"}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: dict(homes or {})), \
                mock.patch.object(emulator_run, "close_emulator", self.close), \
                mock.patch.object(emulator_run, "capture_with_retries", self.capture):
            result = emulator_run.run_attempt(options, profile, Path("Azahar.app"), "jit")
        if capture_error is None and launch_error is None and not expect_error:
            self.assertIsNone(result["error"])
        return result, clock.game, (output / "jit" / "native.log").read_bytes()

    def test_run_saves_the_whole_log_across_two_rotations_and_finds_the_marker(self):
        def lines(first, last):
            def step(game):
                for number in range(first, last):
                    game.write(f"[{number}] filler line {number}")
            return step

        def marker(game):
            game.write("[100] test switch: skipped cutscene: PROLOG1")
            game.write("[101] test switch: player control")
            for number in range(102, 104):
                game.write(f"[{number}] filler line {number}")

        # no step writes more than one generation, so no rotation is missed
        steps = [lines(0, 3), lines(3, 6), marker, lines(200, 205), lines(300, 305), lines(400, 405)]
        result, game, saved = self.run_scripted_attempt(steps, hold=3)
        self.assertTrue(result["marker_seen"])
        self.assertEqual(result["native_log_gaps"], 0)
        self.assertEqual(saved, game.everything())
        self.assertNotIn(b"stale", saved)
        self.assertTrue(saved.startswith(b"[0] filler line 0\n"))
        self.assertIn(b"[100] test switch: skipped cutscene: PROLOG1\n", saved)
        # the saved log is longer than the two files the game still holds
        self.assertGreater(len(saved), game.current.stat().st_size + game.previous.stat().st_size)

    def test_measurement_file_is_saved_beside_the_native_log(self):
        # Measurement log never rotates, so copy the entire file
        body = "".join(f"[{number}] counters snap: label=snap{number:03d}\n" for number in range(48))

        def scripted(game):
            game.write("[1] test switch: player control")
            (game.current.parent / "measure.log").write_text(body, encoding="utf-8")

        steps = [scripted, lambda game: game.write("[2] filler"), lambda game: game.write("[3] filler")]
        result, game, saved = self.run_scripted_attempt(steps, hold=2, stale={"measure.log": "stale snap\n"})
        copied = Path(result["path"]) / "measure.log"
        self.assertEqual(copied.read_text(encoding="utf-8"), body)
        self.assertEqual(result["measure_log_bytes"], len(body.encode()))
        self.assertNotIn("stale", copied.read_text(encoding="utf-8"))
        self.assertNotIn(b"snap", saved)

    def test_sound_files_move_to_the_run_output(self):
        def scripted(game):
            sound = game.current.parent / "Sound"
            sound.mkdir()
            (sound / "run-a.wav").write_bytes(b"RIFF new")
            game.write("[1] test switch: player control")

        steps = [scripted, lambda game: game.write("[2] filler"), lambda game: game.write("[3] filler")]
        result, game, _ = self.run_scripted_attempt(steps, hold=2)
        self.assertEqual(result["sounds"], ["run-a.wav"])
        self.assertEqual((Path(result["path"]) / "sound" / "run-a.wav").read_bytes(), b"RIFF new")
        self.assertEqual(list((game.current.parent / "Sound").iterdir()), [])

    def test_stale_sound_files_are_deleted_and_other_files_stay(self):
        profile = Path(self.temporary.name) / "profile"
        self.assertEqual(emulator_run.take_sound_files(profile), [])
        sound = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.SOUND_DIRECTORY
        sound.mkdir(parents=True)
        (sound / "run-old.wav").write_bytes(b"RIFF old")
        (sound / "notes.txt").write_text("kept", encoding="utf-8")
        self.assertEqual(emulator_run.take_sound_files(profile), ["run-old.wav"])
        self.assertEqual([entry.name for entry in sound.iterdir()], ["notes.txt"])

    def test_a_run_without_a_measurement_file_saves_none(self):
        steps = [lambda game: game.write("[1] test switch: player control"), lambda game: game.write("[2] filler"),
                 lambda game: game.write("[3] filler")]
        result, game, saved = self.run_scripted_attempt(steps, hold=2, stale={"measure.log": "stale snap\n"})
        self.assertFalse((Path(result["path"]) / "measure.log").exists())
        self.assertIsNone(result["measure_log_bytes"])
        self.assertFalse((game.current.parent / "measure.log").exists())

    def test_marker_that_rotated_before_the_first_read_ends_the_wait(self):
        def burst(game):
            game.write("[0] startup")
            game.write("[1] test switch: player control")
            for number in range(2, 9):
                game.write(f"[{number}] filler line {number}")

        result, game, saved = self.run_scripted_attempt([burst], hold=0)
        self.assertTrue(result["marker_seen"])
        self.assertTrue(game.previous.exists())
        self.assertEqual(saved, game.everything())

    def test_draw_distance_file_exists_only_inside_the_run(self):
        profile = Path(self.temporary.name)
        target = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.DRAW_DISTANCE_FILE
        self.assertFalse(target.exists())
        with emulator_run.NewGameSwitch(profile, True, None, "0.7"):
            self.assertEqual(target.read_text(encoding="utf-8"), "0.7\n")
        self.assertFalse(target.exists())
        with self.assertRaises(RuntimeError):
            with emulator_run.NewGameSwitch(profile, True, None, "0.5"):
                raise RuntimeError("run failed")
        self.assertFalse(target.exists())

    def test_run_without_the_option_removes_a_stale_draw_distance_file(self):
        profile = Path(self.temporary.name)
        emulator_run.set_draw_distance(profile, "0.4")
        target = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.DRAW_DISTANCE_FILE
        self.assertTrue(target.is_file())
        with emulator_run.NewGameSwitch(profile, True):
            self.assertFalse(target.exists())

    def test_draw_distance_option_is_parsed_and_checked(self):
        argv = ["emulator-run.py", "--profile", self.temporary.name]
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = argv + ["--elf", str(elf), "--app", str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit"), str(rom)]
        with mock.patch.object(sys, "argv", base):
            self.assertIsNone(emulator_run.parse_args().draw_distance)
        with mock.patch.object(sys, "argv", base + ["--draw-distance", "0.5"]):
            options = emulator_run.parse_args()
        self.assertEqual(options.draw_distance, "0.5")
        self.assertEqual(options.marker, "state: GS_FRONTEND")
        with mock.patch.object(sys, "argv", base + ["--draw-distance", "far"]), \
                mock.patch("sys.stderr"), self.assertRaises(SystemExit):
            emulator_run.parse_args()

    def test_repeatable_option_places_the_marker_once(self):
        # Verify --repeatable expands to the matching --sd-file marker entry
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = ["emulator-run.py", "--profile", self.temporary.name, "--elf", str(elf), "--app",
                str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit"),
                str(rom)]
        with mock.patch.object(sys, "argv", base):
            self.assertEqual(emulator_run.parse_args().sd_files, [])
        with mock.patch.object(sys, "argv", base + ["--repeatable"]):
            self.assertEqual(emulator_run.parse_args().sd_files, [("repeatable", None)])
        with mock.patch.object(sys, "argv", base + ["--repeatable", "--sd-file", "repeatable="]):
            self.assertEqual(emulator_run.parse_args().sd_files, [("repeatable", None)])
        # Verify --pc-logos places the matching empty marker file
        with mock.patch.object(sys, "argv", base + ["--pc-logos"]):
            self.assertEqual(emulator_run.parse_args().sd_files, [("pc-logos", None)])
        with mock.patch.object(sys, "argv", base + ["--pc-logos", "--sd-file", "pc-logos="]):
            self.assertEqual(emulator_run.parse_args().sd_files, [("pc-logos", None)])
        with mock.patch.object(sys, "argv", base + ["--repeatable", "--pc-logos"]):
            self.assertEqual(emulator_run.parse_args().sd_files, [("repeatable", None), ("pc-logos", None)])

    def test_capture_on_option_is_parsed_and_checked(self):
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = ["emulator-run.py", "--profile", self.temporary.name, "--elf", str(elf), "--app",
                str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit"),
                str(rom)]
        with mock.patch.object(sys, "argv", base):
            self.assertIsNone(emulator_run.parse_args().capture_on)
        with mock.patch.object(sys, "argv", base + ["--capture-on", r"snap: \S+\.night "]):
            self.assertEqual(emulator_run.parse_args().capture_on, r"snap: \S+\.night ")
        with mock.patch.object(sys, "argv", base + ["--capture-on", "snap: (night"]), \
                mock.patch("sys.stderr"), self.assertRaises(SystemExit):
            emulator_run.parse_args()

    def test_present_option_takes_a_multiple_or_auto_and_needs_macos(self):
        self.assertEqual(emulator_run.parse_multiple("auto"), 0)
        self.assertEqual(emulator_run.parse_multiple("3"), 3)
        for text in ("0", "17", "-1", "2.5", "three", ""):
            with self.assertRaises(emulator_run.argparse.ArgumentTypeError):
                emulator_run.parse_multiple(text)
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = Path(self.temporary.name) / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True)
        (app / "azahar").write_text("", encoding="utf-8")
        base = ["emulator-run.py", "--profile", self.temporary.name, "--elf", str(elf), "--app",
                str(app.parent.parent), "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit")]

        def parse(*extra, linux=False):
            # The package comes last, as the callers of the runner place it
            with mock.patch.object(sys, "argv", base + list(extra) + [str(rom)]), \
                    mock.patch.object(emulator_run, "is_linux", lambda: linux), \
                    mock.patch.object(emulator_run, "is_valid_app", lambda app: True):
                return emulator_run.parse_args()

        def refused(*extra, linux=False):
            with mock.patch("sys.stderr") as stderr, self.assertRaises(SystemExit):
                parse(*extra, linux=linux)
            return "".join(call.args[0] for call in stderr.write.call_args_list)

        self.assertIsNone(parse().present)
        self.assertFalse(parse().sound)
        self.assertEqual(parse("--present", "auto", "--slot", "1").present, 0)
        self.assertEqual(parse("--present", "4", "--sound", "--slot", "2").present, 4)
        self.assertTrue(parse("--present", "4", "--sound", "--slot", "2").sound)
        plain = parse("--present", "4", "--slot", "1", "--top2d", "0")
        self.assertEqual((plain.top_only, plain.behind), (False, False))
        both = parse("--present", "4", "--top-only", "--behind", "--slot", "1")
        self.assertEqual((both.top_only, both.behind), (True, True))
        for extra in (("--sound",), ("--top-only",), ("--behind",)):
            self.assertIn("needs --present", refused(*extra))
        refused("--present", "--slot", "1")
        self.assertIn("--present needs macOS", refused("--present", "3", "--slot", "1", linux=True))
        # Other slots copy the settings of slot 0's profile while a run is there
        for extra in (("--present", "3"), ("--present", "3", "--slot", "0")):
            self.assertIn("--present needs --slot 1 or above", refused(*extra))
        for mode in ("1", "2"):
            self.assertIn("--present needs the 400x240 top screen mode",
                          refused("--present", "3", "--slot", "1", "--top2d", mode))

    def test_top_screen_mode_and_kept_settings_options_are_parsed_and_checked(self):
        elf = Path(self.temporary.name) / "game.elf"
        rom = Path(self.temporary.name) / "game.3dsx"
        given = Path(self.temporary.name) / "given.ini"
        for path in (elf, rom, given):
            path.write_text("", encoding="utf-8")
        base = ["emulator-run.py", "--profile", self.temporary.name, "--elf", str(elf), "--app", self.temporary.name,
                "--output", str(emulator_run.ROOT / "build" / "3ds" / "emulator" / "unit")]

        def parse(*extra):
            with mock.patch.object(sys, "argv", base + list(extra) + [str(rom)]), \
                    mock.patch.object(emulator_run, "is_linux", lambda: False), \
                    mock.patch.object(emulator_run, "is_valid_app", lambda app: True):
                return emulator_run.parse_args()

        def refused(*extra):
            with mock.patch("sys.stderr") as stderr, self.assertRaises(SystemExit):
                parse(*extra)
            return "".join(call.args[0] for call in stderr.write.call_args_list)

        self.assertEqual((parse().top2d, parse().keep_settings), (None, False))
        self.assertEqual([parse("--top2d", mode).top2d for mode in ("0", "1", "2")], [0, 1, 2])
        for mode in ("3", "-1", "wide"):
            refused("--top2d", mode)
        self.assertTrue(parse("--keep-settings", "--slot", "0").keep_settings)
        # A kept session shows the mode its stored settings hold
        for mode in ("0", "2"):
            self.assertIn("so --top2d cannot be given", refused("--keep-settings", "--top2d", mode))
        self.assertIn("--keep-settings cannot be used with --present",
                      refused("--keep-settings", "--present", "4", "--slot", "1"))
        self.assertIn("--keep-settings cannot be used with --sd-file sa.ini=",
                      refused("--keep-settings", "--sd-file", f"sa.ini={given}"))
        self.assertTrue(parse("--keep-settings", "--sd-file", "repeatable=").keep_settings)

    def test_presentation_takes_the_largest_multiple_that_fits_the_display(self):
        display = {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024}
        plan = emulator_run.plan_presentation(None, display)
        self.assertEqual(plan["multiple"], 4)
        self.assertEqual(plan["top"], [0, 0, 1600, 960])
        self.assertEqual(plan["bottom"], [160, 960, 1280, 960])
        # 800x960 points of content below the menu bar and room for the title bar
        self.assertEqual(plan["content"], [0, 73, 800, 960])
        self.assertEqual(plan["pixels_per_point"], 2)
        three = emulator_run.plan_presentation(3, display)
        self.assertEqual((three["top"], three["bottom"], three["content"]),
                         ([0, 0, 1200, 720], [120, 720, 960, 720], [0, 73, 600, 720]))
        with self.assertRaisesRegex(emulator_run.RunnerError, "--present 5 needs 1000x1240 points"):
            emulator_run.plan_presentation(5, display)
        plain = dict(display, scale=1)
        self.assertEqual(emulator_run.plan_presentation(None, plain)["multiple"], 2)
        self.assertEqual(emulator_run.plan_presentation(2, plain)["content"], [0, 73, 800, 960])
        with self.assertRaisesRegex(emulator_run.RunnerError, "too small to present both screens"):
            emulator_run.plan_presentation(None, dict(display, free_height=250))
        # Azahar would enlarge a smaller window, so the plan would not hold
        with self.assertRaisesRegex(emulator_run.RunnerError, "window of 200x240 points, and Azahar keeps"):
            emulator_run.plan_presentation(1, display)
        self.assertEqual(emulator_run.plan_presentation(1, plain)["content"], [0, 73, 400, 480])

    def test_presentation_of_the_top_screen_alone_ends_the_window_below_it(self):
        display = {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024}
        plan = emulator_run.plan_presentation(4, display, top_only=True)
        self.assertTrue(plan["top_only"])
        self.assertFalse(emulator_run.plan_presentation(4, display)["top_only"])
        self.assertEqual(plan["top"], [0, 0, 1600, 960])
        # The window is as high as the top screen, so the bottom screen starts at its lower edge
        self.assertEqual(plan["content"], [0, 73, 800, 480])
        self.assertEqual(plan["bottom"][1], plan["content"][3] * plan["pixels_per_point"])
        largest = emulator_run.plan_presentation(None, display, top_only=True)
        self.assertEqual((largest["multiple"], largest["top"], largest["content"]),
                         (8, [0, 0, 3200, 1920], [0, 73, 1600, 960]))
        # A lower window would be enlarged and show part of the bottom screen
        with self.assertRaisesRegex(emulator_run.RunnerError, "the top screen a window of 600x360 points"):
            emulator_run.plan_presentation(3, display, top_only=True)
        with self.assertRaisesRegex(emulator_run.RunnerError, "--present 9 needs 1800x1120 points for the top screen"):
            emulator_run.plan_presentation(9, display, top_only=True)
        with self.assertRaisesRegex(emulator_run.RunnerError, "too small to present the top screen"):
            emulator_run.plan_presentation(None, dict(display, free_height=500), top_only=True)
        settings = emulator_run.presentation_settings(plan)
        self.assertEqual((settings[("Layout", "custom_bottom_y")], settings[("Layout", "custom_top_height")]), ("960", "960"))
        geometry = settings[("UI", "UILayout\\geometry")]
        data = bytes(int(part, 16) for part in geometry[len("@ByteArray("):-1].split("\\x")[1:])
        self.assertEqual(struct.unpack(">4i", data[50:66]), (0, 73, 799, 552))

    def test_every_run_gets_its_own_game_settings_with_the_mode_it_asks_for(self):
        profile = Path(self.temporary.name) / "profile"
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        output = Path(self.temporary.name) / "output"
        user.mkdir(parents=True)
        output.mkdir()
        marker = ("repeatable", None)
        own = ("sa.ini", output / "sa.ini")
        # No stored settings: a file with the mode alone, and the game's defaults for the rest
        self.assertEqual(emulator_run.run_files(profile, [marker], output, 0), [marker, own])
        self.assertEqual((output / "sa.ini").read_bytes(), b"[Port]\nTop2DMode=0\n")
        original = b"[Display]\r\nFrameLimit=30\r\n[Port]\r\nBottomScreen=0\r\n  Top2DMode = 2\r\nTopHud=1\r\n"
        (user / "sa.ini").write_bytes(original)
        self.assertEqual(emulator_run.run_files(profile, [marker], output, 0), [marker, own])
        self.assertEqual((output / "sa.ini").read_bytes(), original.replace(b"Top2DMode = 2", b"Top2DMode =0"))
        emulator_run.run_files(profile, [], output, 1)
        self.assertEqual((output / "sa.ini").read_bytes(), original.replace(b"Top2DMode = 2", b"Top2DMode =1"))
        self.assertEqual((user / "sa.ini").read_bytes(), original)
        # A settings file given for the run is the one that is changed
        given = Path(self.temporary.name) / "given.ini"
        given.write_bytes(b"[Port]\nTop2DMode=1\nOther=7\n")
        self.assertEqual(emulator_run.run_files(profile, [("sa.ini", given), marker], output, 2), [own, marker])
        self.assertEqual((output / "sa.ini").read_bytes(), b"[Port]\nTop2DMode=2\nOther=7\n")
        self.assertEqual(given.read_bytes(), b"[Port]\nTop2DMode=1\nOther=7\n")
        # An empty file given for the run still names the mode
        self.assertEqual(emulator_run.run_files(profile, [("sa.ini", None)], output, 2), [own])
        self.assertEqual((output / "sa.ini").read_bytes(), b"[Port]\nTop2DMode=2\n")

    def test_top_screen_mode_is_added_to_settings_that_lack_it(self):
        mode = emulator_run.with_top_mode
        self.assertEqual(mode(b"", 2), b"[Port]\nTop2DMode=2\n")
        self.assertEqual(mode(b"[Display]\nHUD=1\n\n[Port]\nTopHud=1\n", 2),
                         b"[Display]\nHUD=1\n\n[Port]\nTop2DMode=2\nTopHud=1\n")
        self.assertEqual(mode(b"[Display]\r\nHUD=1", 1), b"[Display]\r\nHUD=1\r\n[Port]\r\nTop2DMode=1\r\n")
        self.assertEqual(mode(b"[Port]", 0), b"[Port]\nTop2DMode=0\n")
        # Every line of the key is set, and another key that ends alike is left
        self.assertEqual(mode(b"[Port]\nTop2DMode=2\nOldTop2DMode=2\nTop2DMode=1\n", 0),
                         b"[Port]\nTop2DMode=0\nOldTop2DMode=2\nTop2DMode=0\n")

    def test_run_is_checked_for_the_top_screen_mode_it_asked_for(self):
        narrow = "[1] top2d: mode=400x240 target=240x400 wide=0 wideSupported=1 vramFree=1KiB\n"
        smooth = "[2] test input: top2d 1\n[2] top2d: mode=2xAA target=240x800 wide=0 right=1 vramFree=1KiB\n"
        wide = "[3] top2d: mode=800x240 target=240x800 wide=1 right=0 vramFree=1KiB\n"
        check = emulator_run.check_top_mode
        # Any run: the mode at boot is the one asked, and a script may change it later
        for text, booted, asked in ((narrow, True, "400x240"), (narrow, False, "400x240"), (wide, True, "800x240"),
                                    (narrow + smooth + wide, True, "400x240"), (wide + narrow, True, "800x240"),
                                    (smooth.splitlines()[1] + "\n", True, "2xAA"), ("[1] no mode\n", True, "400x240")):
            check(text, booted, asked)
        with self.assertRaisesRegex(emulator_run.RunnerError, "in the 800x240 mode, and the run asked for 400x240"):
            check(wide, False, "400x240")
        with self.assertRaisesRegex(emulator_run.RunnerError, "in the 400x240 mode, and the run asked for 800x240"):
            check(narrow + wide, True, "800x240")
        # A presented run: the window must show the top screen whole throughout
        for text, booted in ((narrow, True), (narrow + smooth, True), ("[1] no mode yet\n", False)):
            check(text, booted, "400x240", presented=True)
        with self.assertRaisesRegex(emulator_run.RunnerError, "changed the top screen to the 800x240 mode"):
            check(narrow + wide, True, "400x240", presented=True)
        with self.assertRaisesRegex(emulator_run.RunnerError, "did not log its top screen mode"):
            check("[1] no mode at all\n", True, "400x240", presented=True)

    def test_main_display_reads_scale_and_free_area_from_the_top_left(self):
        answer = "[2,1728,1117,0,60,1728,1024]\n"
        with mock.patch.object(emulator_run.subprocess, "check_output", return_value=answer) as asked:
            display = emulator_run.main_display()
        self.assertEqual(display, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        self.assertEqual(asked.call_args.args[0][:3], ["osascript", "-l", "JavaScript"])
        with mock.patch.object(emulator_run.subprocess, "check_output", return_value="no display"), \
                self.assertRaisesRegex(emulator_run.RunnerError, "cannot read the size of the main display"):
            emulator_run.main_display()

    def test_presentation_settings_draw_whole_pixel_blocks_at_a_known_place(self):
        plan = emulator_run.plan_presentation(3, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        values = emulator_run.presentation_settings(plan)
        expected = {
            "layout_option": "6", "filter_mode": "false", "custom_second_layer_opacity": "100",
            "custom_top_x": "0", "custom_top_y": "0", "custom_top_width": "1200", "custom_top_height": "720",
            "custom_bottom_x": "120", "custom_bottom_y": "720", "custom_bottom_width": "960",
            "custom_bottom_height": "720",
        }
        for key, value in expected.items():
            self.assertEqual(values[("Layout", key)], value)
            self.assertEqual(values[("Layout", key + "\\default")], "false")
        for key, value in (("fullscreen", "false"), ("singleWindowMode", "true"), ("showStatusBar", "false")):
            self.assertEqual(values[("UI", key)], value)
            self.assertEqual(values[("UI", key + "\\default")], "false")
        # Muted unless sound is asked for
        self.assertEqual(values[("Audio", "volume")], "0")
        self.assertEqual(values[("Audio", "volume\\default")], "false")
        self.assertEqual(emulator_run.presentation_settings(plan, sound=True)[("Audio", "volume")], "1")
        # The window place as Qt reads it back: content of 600x720 points at 0,73
        geometry = values[("UI", "UILayout\\geometry")]
        self.assertTrue(geometry.startswith("@ByteArray(\\x") and geometry.endswith(")"))
        data = bytes(int(part, 16) for part in geometry[len("@ByteArray("):-1].split("\\x")[1:])
        self.assertEqual(struct.unpack(">IHH", data[:8]), (0x1D9D0CB, 3, 0))
        self.assertEqual(struct.unpack(">4i", data[8:24]), (0, 33, 599, 792))
        self.assertEqual(struct.unpack(">4i", data[24:40]), (0, 73, 599, 792))
        self.assertEqual(struct.unpack(">iBBi", data[40:50]), (0, 0, 0, 1728))
        self.assertEqual(struct.unpack(">4i", data[50:66]), (0, 73, 599, 792))
        self.assertEqual(len(data), 66)

    def test_configure_profile_applies_the_presentation_over_the_default_layout(self):
        profile = Path(self.temporary.name)
        config = profile / emulator_run.AZAHAR_CONFIG / "qt-config.ini"
        plan = emulator_run.plan_presentation(3, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        emulator_run.configure_profile(profile, "jit", presented=emulator_run.presentation_settings(plan))
        text = config.read_text(encoding="utf-8")
        for line in ("layout_option=6\n", "filter_mode=false\n", "custom_bottom_x=120\n", "showStatusBar=false\n",
                     "volume=0\n", "use_cpu_jit=true\n"):
            self.assertIn(line, text)
        self.assertNotIn("layout_option=0\n", text)
        emulator_run.configure_profile(profile, "jit")
        self.assertIn("layout_option=0\n", config.read_text(encoding="utf-8"))

    def test_settings_a_run_replaces_are_put_back_and_new_keys_removed(self):
        profile = Path(self.temporary.name)
        config = profile / emulator_run.AZAHAR_CONFIG / "qt-config.ini"
        config.parent.mkdir(parents=True)
        before = ("[Layout]\nfilter_mode=true\nfilter_mode\\default=true\nlayout_option=0\n\n"
                  "[UI]\nUILayout\\geometry=@ByteArray(\\x1\\xd9)\nshowStatusBar=true\n\n[Audio]\nvolume=0.5\n")
        config.write_text(before, encoding="utf-8")
        plan = emulator_run.plan_presentation(3, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        presented = emulator_run.presentation_settings(plan, sound=True)
        emulator_run.keep_settings(profile, presented)
        emulator_run.configure_profile(profile, "jit", presented=presented)
        changed = config.read_text(encoding="utf-8")
        for line in ("filter_mode=false\n", "layout_option=6\n", "showStatusBar=false\n", "volume=1\n",
                     "custom_top_width=1200\n"):
            self.assertIn(line, changed)
        self.assertEqual(emulator_run.restore_settings(profile), len(presented))
        after = config.read_text(encoding="utf-8")
        for line in ("filter_mode=true\n", "filter_mode\\default=true\n", "layout_option=0\n", "showStatusBar=true\n",
                     "volume=0.5\n", "UILayout\\geometry=@ByteArray(\\x1\\xd9)\n", "use_cpu_jit=true\n"):
            self.assertIn(line, after)
        # Keys the profile did not have are gone again
        for key in ("custom_top_width", "custom_bottom_x", "showStatusBar\\default", "volume\\default", "fullscreen"):
            self.assertNotIn(key + "=", after)
        # Nothing is left to put back a second time
        self.assertEqual(emulator_run.restore_settings(profile), 0)

    def test_settings_of_a_killed_presented_run_are_put_back_by_the_next_run(self):
        profile = Path(self.temporary.name)
        config = profile / emulator_run.AZAHAR_CONFIG / "qt-config.ini"
        config.parent.mkdir(parents=True)
        config.write_text("[Layout]\nfilter_mode=true\n", encoding="utf-8")
        presented = {("Layout", "filter_mode"): "false", ("Layout", "custom_top_x"): "0"}
        emulator_run.keep_settings(profile, presented)
        emulator_run.set_ini_values(config, presented)
        log = io.StringIO()
        with mock.patch.object(emulator_run, "azahar_homes", lambda: {}):
            emulator_run.recover_slot(profile, log)
        self.assertEqual(config.read_text(encoding="utf-8"), "[Layout]\nfilter_mode=true\n")
        self.assertIn("put back the settings an earlier run changed", log.getvalue())
        self.assertFalse((profile / emulator_run.RUN_RECORD).exists())

    def test_presented_launch_brings_the_window_to_the_front(self):
        commands = []

        def run(command, **_):
            commands.append(command)
            return SimpleNamespace(returncode=0)

        homes = iter([{}, {77: "/profile"}, {}, {78: "/profile"}])
        with mock.patch.object(emulator_run, "is_linux", lambda: False), \
                mock.patch.object(emulator_run.subprocess, "run", run), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: next(homes)):
            emulator_run.launch_azahar(Path("/Azahar.app"), Path("/profile"), Path("/game.3dsx"), io.StringIO(),
                                       shown=True)
            emulator_run.launch_azahar(Path("/Azahar.app"), Path("/profile"), Path("/game.3dsx"), io.StringIO())
        self.assertEqual(commands[0], ["open", "-n", "-F", "-a", "/Azahar.app", "--env", "HOME=/profile",
                                       "--args", "/game.3dsx"])
        self.assertEqual(commands[1], ["open", "-g", "-n", "-F", "-a", "/Azahar.app", "--env", "HOME=/profile",
                                       "--args", "/game.3dsx"])

    def test_capture_of_a_presented_run_keeps_one_pixel_of_each_block(self):
        plain = bytearray()
        for y in range(480):
            for x in range(400):
                plain.extend((x % 256, y % 256, (x * 7 + y) % 256) if y < 240 or 40 <= x < 360 else (0, 0, 0))
        blocks = bytearray()
        for y in range(480 * 3):
            row = plain[(y // 3) * 1200:(y // 3 + 1) * 1200]
            blocks.extend(b"".join(row[x * 3:x * 3 + 3] * 3 for x in range(400)))
        first, second = Path(self.temporary.name) / "plain", Path(self.temporary.name) / "blocks"
        first.mkdir()
        second.mkdir()
        emulator_run.save_screenshots(first, 400, 480, bytes(plain))
        emulator_run.save_screenshots(second, 1200, 1440, bytes(blocks))
        for name in ("screens.png", "top.png", "bottom.png"):
            self.assertEqual(read_png(second / name), read_png(first / name))
        with self.assertRaisesRegex(emulator_run.RunnerError, "whole multiple of 400x480"):
            emulator_run.save_screenshots(second, 1200, 1400, bytes(1200 * 1400 * 3))

    def test_timeline_moves_game_log_times_to_the_host_clock(self):
        lines = [
            b"[1000] boot",
            b"[5000] test switch: player control",
            b"[5000] test input: step: 0 t=33 f=265 pos=1,2,3",
            b"[9000] test input: step: 1 t=4000 f=384 pos=1,2,3",
            b"[9100] test input: snap: wide-a clock=12:00",
            b"[9100] counters snap: label=wide-a n=1",
            b"[15000] test input: step: 2 t=9000 f=714 pos=1,2,3",
            b"[19000] filler",
            b"[21000] test input: step: 3 t=13000 f=834 pos=1,2,3",
        ]
        stream = b"".join(line + b"\n" for line in lines)
        ends = [sum(len(line) + 1 for line in lines[:count]) for count in range(len(lines) + 1)]
        # The game clock reads 1000 at host 100.0 and keeps pace until 9100 ms,
        # then the emulator falls 2 s behind by 19000 ms and keeps pace again
        sightings = [(ends[1], 100.0), (ends[6], 108.1), (ends[8], 120.0), (ends[9], 122.0)]
        events = emulator_run.run_timeline(bytearray(stream), sightings, "test switch: player control", 95.5, 130.25)
        self.assertEqual([event["event"] for event in events],
                         ["launch", "marker", "step", "step", "snap", "step", "step", "end"])
        self.assertEqual([event["seconds"] for event in events], [0.0, 8.5, 8.5, 12.5, 12.6, 19.692, 26.5, 34.75])
        self.assertEqual(events[1]["text"], "test switch: player control")
        self.assertEqual([(event["step"], event["script_ms"]) for event in events if event["event"] == "step"],
                         [(0, 33), (1, 4000), (2, 9000), (3, 13000)])
        self.assertEqual(events[4]["label"], "wide-a")
        moment = emulator_run.datetime.datetime.fromisoformat(events[3]["time"])
        self.assertAlmostEqual(moment.timestamp(), 108.0, places=3)
        self.assertIsNotNone(moment.utcoffset())

    def test_timeline_takes_the_earliest_bound_of_a_late_sighting(self):
        stream = bytearray(b"[1000] test switch: player control\n[2000] test input: step: 0 t=33 f=1\n")
        # The first read came 3 s late; the second shows the true pace
        sightings = [(35, 104.0), (len(stream), 102.0)]
        events = emulator_run.run_timeline(stream, sightings, "test switch: player control", 100.0, 103.0)
        self.assertEqual([event["seconds"] for event in events], [0.0, 1.0, 2.0, 3.0])
        # Without a stamped line only the launch and the end are known
        events = emulator_run.run_timeline(bytearray(b"no stamp\n"), [(9, 101.0)], "marker", 100.0, 103.0)
        self.assertEqual([event["event"] for event in events], ["launch", "end"])

    def test_log_tail_dates_new_lines_by_the_change_of_the_file(self):
        directory = Path(self.temporary.name)
        current, previous = directory / "headless.log", directory / "headless.prev.log"
        tail = emulator_run.NativeLogTail(current, previous)
        with mock.patch.object(emulator_run, "wall_clock", lambda: 500.0):
            tail.poll()
            self.assertEqual(tail.sightings, [])
            current.write_bytes(b"[1] one\n")
            os.utime(current, (480.0, 480.0))
            tail.poll()
            tail.poll()
            current.write_bytes(b"[1] one\n[2] two\n")
            # A change time ahead of the clock cannot date a line
            os.utime(current, (600.0, 600.0))
            tail.poll()
        self.assertEqual(tail.sightings, [(8, 480.0), (16, 500.0)])

    def test_presented_run_shows_the_window_and_writes_the_timeline(self):
        def marker(game):
            game.write("[1000] top2d: mode=400x240 target=240x400 wide=0 wideSupported=1 vramFree=1KiB")
            game.write("[5000] test switch: player control")
            game.write("[5000] test input: step: 0 t=33 f=265 pos=1,2,3")

        def snap(game):
            game.write("[9000] test input: snap: here clock=12:00")

        plan = emulator_run.plan_presentation(3, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        ticks = itertools.count(1000)
        with mock.patch.object(emulator_run, "wall_clock", lambda: float(next(ticks))), \
                mock.patch.object(emulator_run, "keep_settings") as keep:
            result, _, _ = self.run_scripted_attempt([marker, snap], hold=2, limit=4000,
                                                     extra={"presentation": plan, "sound": False})
        profile = Path(self.temporary.name) / "profile"
        presented = emulator_run.presentation_settings(plan)
        keep.assert_called_once_with(profile, presented)
        self.configure.assert_called_once_with(profile, "jit", presented=presented)
        self.assertEqual(self.launch_keywords, [{"shown": True}])
        self.assertEqual(result["presentation"], {"multiple": 3, "top": [0, 0, 1200, 720], "bottom": [120, 720, 960, 720],
                                                  "content": [0, 73, 600, 720], "pixels_per_point": 2})
        events = result["timeline"]
        self.assertEqual([event["event"] for event in events], ["launch", "marker", "step", "snap", "end"])
        self.assertEqual(events[0]["seconds"], 0.0)
        self.assertEqual(events[3]["label"], "here")
        # The snap came 4 s of game time after the marker
        self.assertAlmostEqual(events[3]["seconds"] - events[1]["seconds"], 4.0, places=3)
        self.assertGreater(events[-1]["seconds"], events[3]["seconds"])
        for event in events:
            self.assertRegex(event["time"], r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}[+-]\d\d:\d\d$")

    def test_presented_run_changes_the_profile_for_the_run_only(self):
        profile = Path(self.temporary.name) / "profile"
        config = profile / emulator_run.AZAHAR_CONFIG / "qt-config.ini"
        config.parent.mkdir(parents=True)
        before = "[Layout]\nfilter_mode=true\nlayout_option=2\n\n[UI]\nshowStatusBar=true\n\n[Audio]\nvolume=0.5\n"
        config.write_text(before, encoding="utf-8")
        settings = "[Port]\nTop2DMode=2\nTopHud=1\n"
        game_settings = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY / "sa.ini"
        seen = {}

        def marker(game):
            seen["settings"] = game_settings.read_text(encoding="utf-8")
            seen["config"] = config.read_text(encoding="utf-8")
            seen["record"] = emulator_run.read_run_record(profile)
            game.write("[1000] top2d: mode=400x240 target=240x400 wide=0 wideSupported=1 vramFree=1KiB")
            game.write("[5000] test switch: player control")

        plan = emulator_run.plan_presentation(4, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024}, top_only=True)
        result, _, _ = self.run_scripted_attempt([marker], hold=0, stale={"sa.ini": settings},
                                                 extra={"presentation": plan, "sound": False, "behind": True},
                                                 configure=emulator_run.configure_profile)
        # During the run: the 400x240 mode, the layout, and a record of what to put back
        self.assertEqual(seen["settings"], "[Port]\nTop2DMode=0\nTopHud=1\n")
        for line in ("layout_option=6\n", "filter_mode=false\n", "custom_top_width=1600\n", "custom_bottom_y=960\n",
                     "showStatusBar=false\n", "volume=0\n"):
            self.assertIn(line, seen["config"])
        self.assertEqual(seen["record"]["files"], ["sa.ini"])
        self.assertEqual(len(seen["record"]["settings"]), len(emulator_run.presentation_settings(plan)))
        # After the run: both files as they were, apart from what every run sets
        self.assertEqual(game_settings.read_text(encoding="utf-8"), settings)
        after = config.read_text(encoding="utf-8")
        for line in ("filter_mode=true\n", "layout_option=2\n", "showStatusBar=true\n", "volume=0.5\n", "use_cpu_jit=true\n"):
            self.assertIn(line, after)
        for key in ("custom_top_width", "custom_bottom_y", "filter_mode\\default", "UILayout\\geometry"):
            self.assertNotIn(key + "=", after)
        self.assertFalse((profile / emulator_run.RUN_RECORD).exists())
        self.assertFalse(emulator_run.saved_original(game_settings).exists())
        # The run kept its own copy of the settings it played with
        self.assertEqual((Path(self.temporary.name) / "output" / "jit" / "sa.ini").read_text(encoding="utf-8"),
                         "[Port]\nTop2DMode=0\nTopHud=1\n")
        # Behind the others, the window does not take the front
        self.assertEqual(self.launch_keywords, [{}])
        self.assertIsNone(result["presentation"]["bottom"])
        self.assertEqual(result["presentation"]["content"], [0, 73, 800, 480])

    def run_presented_attempt(self, steps, hold):
        plan = emulator_run.plan_presentation(4, {"scale": 2, "width": 1728, "left": 0, "top": 33, "free_width": 1728, "free_height": 1024})
        result, _, _ = self.run_scripted_attempt(steps, hold=hold, extra={"presentation": plan, "sound": False},
                                                 expect_error=True)
        return result

    def test_presented_run_fails_at_once_when_the_game_boots_in_the_wide_mode(self):
        def wide_boot(game):
            game.write("[1000] top2d: mode=800x240 target=240x800 wide=1 wideSupported=1 vramFree=1KiB")

        result = self.run_presented_attempt([wide_boot], 0)
        self.assertIn("booted with the top screen in the 800x240 mode", result["error"])
        self.assertFalse(result["marker_seen"])
        self.close.assert_called_once()

    def test_presented_run_fails_when_the_game_does_not_log_its_top_screen_mode(self):
        def silent_boot(game):
            game.write("[5000] test switch: player control")

        result = self.run_presented_attempt([silent_boot], 0)
        self.assertIn("did not log its top screen mode", result["error"])
        self.capture.assert_not_called()

    def test_presented_run_fails_when_a_script_step_changes_to_the_wide_mode(self):
        def narrow_boot(game):
            game.write("[1000] top2d: mode=400x240 target=240x400 wide=0 wideSupported=1 vramFree=1KiB")
            game.write("[5000] test switch: player control")

        def wide_step(game):
            game.write("[6000] test input: top2d 2")
            game.write("[6000] top2d: mode=800x240 target=240x800 wide=1 right=0 vramFree=1KiB")

        result = self.run_presented_attempt([narrow_boot, wide_step], 2)
        self.assertTrue(result["marker_seen"])
        self.assertIn("changed the top screen to the 800x240 mode", result["error"])
        self.capture.assert_not_called()
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result])[0], "fail")

    STORED = b"[Display]\r\nFrameLimit=30\r\n[Port]\r\nBottomScreen=2\r\nTop2DMode=2\r\nTopHud=1\r\n"
    BOOT = "[1000] top2d: mode={} target=240x400 wide=0 wideSupported=1 vramFree=1KiB"

    def game_settings(self):
        return Path(self.temporary.name) / "profile" / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY / "sa.ini"

    def run_with_stored_settings(self, mode, later=None, extra=None, expect_error=False):
        # A run of a game that boots in a mode, rewrites its settings, and may run one more step
        stored = self.game_settings()
        seen = {}

        def boot(game):
            seen["played"] = stored.read_bytes()
            seen["set_aside"] = emulator_run.saved_original(stored).is_file()
            seen["record"] = emulator_run.read_run_record(Path(self.temporary.name) / "profile")
            # The game saves by writing a new file over its settings
            fresh = stored.with_name("sa.ini.tmp")
            fresh.write_bytes(seen["played"] + b"FpsCounter=1\r\n")
            os.replace(fresh, stored)
            game.write(self.BOOT.format(mode))
            game.write("[5000] test switch: player control")

        steps = [boot] + ([later] if later else [])
        result, _, _ = self.run_scripted_attempt(steps, hold=2 if later else 0, extra=extra, expect_error=expect_error,
                                                 stale={"sa.ini": self.STORED.decode()})
        return result, seen

    def test_run_boots_in_the_400_pixel_mode_and_puts_the_stored_settings_back(self):
        def wide_step(game):
            game.write("[6000] test input: top2d 2")
            game.write("[6000] top2d: mode=800x240 target=240x800 wide=1 right=0 vramFree=1KiB")

        result, seen = self.run_with_stored_settings("400x240", later=wide_step)
        # The game played with the stored settings in the 400x240 mode
        self.assertEqual(seen["played"], self.STORED.replace(b"Top2DMode=2", b"Top2DMode=0"))
        self.assertTrue(seen["set_aside"])
        self.assertEqual(seen["record"]["files"], ["sa.ini"])
        # The stored file is byte for byte what it was, whatever the game wrote to its copy
        self.assertEqual(self.game_settings().read_bytes(), self.STORED)
        self.assertFalse(emulator_run.saved_original(self.game_settings()).exists())
        self.assertFalse((Path(self.temporary.name) / "profile" / emulator_run.RUN_RECORD).exists())
        # A script step may change the mode after the boot
        self.assertIsNone(result["error"])
        self.assertEqual(result["top_screen"], {"asked": "400x240", "booted": "400x240"})
        self.assertEqual((Path(self.temporary.name) / "output" / "jit" / "sa.ini").read_bytes(), seen["played"])

    def test_run_boots_in_the_wide_mode_when_the_option_names_it(self):
        result, seen = self.run_with_stored_settings("800x240", extra={"top2d": 2})
        self.assertEqual(seen["played"], self.STORED)
        self.assertEqual(result["top_screen"], {"asked": "800x240", "booted": "800x240"})
        self.assertTrue(result["screenshots"])
        self.assertEqual(self.game_settings().read_bytes(), self.STORED)

    def test_run_boots_in_the_smoothed_mode_when_the_option_names_it(self):
        result, seen = self.run_with_stored_settings("2xAA", extra={"top2d": 1})
        self.assertEqual(seen["played"], self.STORED.replace(b"Top2DMode=2", b"Top2DMode=1"))
        self.assertEqual(result["top_screen"], {"asked": "2xAA", "booted": "2xAA"})
        self.assertEqual(self.game_settings().read_bytes(), self.STORED)

    def test_run_fails_when_the_game_boots_in_another_mode_than_asked(self):
        result, _ = self.run_with_stored_settings("800x240", expect_error=True)
        self.assertEqual(result["error"],
                         "the game booted with the top screen in the 800x240 mode, and the run asked for 400x240")
        self.assertEqual(result["top_screen"], {"asked": "400x240", "booted": "800x240"})
        self.capture.assert_not_called()
        self.close.assert_called_once()
        options = SimpleNamespace(mode="jit", marker="test switch: player control")
        self.assertEqual(emulator_run.summarize(options, [result])[0], "fail")
        # The stored settings are back after a failed run as well
        self.assertEqual(self.game_settings().read_bytes(), self.STORED)

    def test_run_that_keeps_settings_plays_with_the_stored_file_and_leaves_what_the_game_wrote(self):
        result, seen = self.run_with_stored_settings("800x240", extra={"keep_settings": True})
        # No copy and no mode: the game read the stored file itself
        self.assertIn(b"Top2DMode=2", seen["played"])
        self.assertFalse(seen["set_aside"])
        self.assertEqual(seen["record"]["files"], [])
        self.assertFalse((Path(self.temporary.name) / "output" / "jit" / "sa.ini").exists())
        # What the game wrote is the stored file now
        self.assertEqual(self.game_settings().read_bytes(), seen["played"] + b"FpsCounter=1\r\n")
        # The mode is reported and not checked
        self.assertIsNone(result["error"])
        self.assertEqual(result["top_screen"], {"asked": None, "booted": "800x240"})

    def test_run_without_the_option_stays_in_the_background_and_has_no_timeline(self):
        def marker(game):
            game.write("[5000] test switch: player control")

        with mock.patch.object(emulator_run, "keep_settings") as keep:
            result, _, _ = self.run_scripted_attempt([marker], hold=0)
        keep.assert_not_called()
        # A game that logs no mode is reported so, and only a presented run fails for it
        self.assertEqual(result["top_screen"], {"asked": "400x240", "booted": None})
        self.configure.assert_called_once_with(Path(self.temporary.name) / "profile", "jit")
        self.assertEqual(self.launch_keywords, [{}])
        self.assertNotIn("timeline", result)
        self.assertNotIn("presentation", result)

    def test_help_names_the_pattern_that_matches_only_the_snap_line(self):
        named = re.findall(r"--capture-on\s+'([^']+)'", emulator_run.__doc__)
        self.assertEqual(named, [r"test input: snap: \S+ "])
        pattern = re.compile(named[0])
        snap = "[4006923848359] test input: snap: out.start clock=08:30 weather=0/0 far=800 want=08:30/0"
        counters = ["[4006923848359] counters snap: label=out.start n=600 frame=94405/20578635 fps=17.0",
                    "[4006923848361] counters fx fill snap: label=out.start frames=434 particles=4.82",
                    "[4006923848361] visibility snap: label=out.start considered=475 tested=186"]
        self.assertTrue(pattern.search(snap))
        self.assertEqual([line for line in counters if pattern.search(line)], [])
        # the shorter pattern is the one that pairs captures with the wrong labels
        self.assertEqual([line for line in counters if re.search(r"snap: \S+ ", line)], counters)

    # Slot allocation, per-slot profiles, per-run SD files, and recovery

    def lock_directory(self):
        directory = Path(self.temporary.name) / "locks"
        lock = directory / ".emulator-run.lock"
        patcher = mock.patch.object(emulator_run, "LOCK_PATH", lock)
        patcher.start()
        self.addCleanup(patcher.stop)
        return lock

    def test_slot_names_follow_the_profile(self):
        main = Path("/profiles/azahar-home")
        self.assertEqual(emulator_run.slot_profile(main, 0), main)
        self.assertEqual(emulator_run.slot_profile(main, 1), Path("/profiles/azahar-home.slot1"))
        self.assertEqual(emulator_run.slot_profile(main, 2), Path("/profiles/azahar-home.slot2"))
        lock = self.lock_directory()
        self.assertEqual(emulator_run.slot_lock_path(0), lock)
        self.assertEqual(emulator_run.slot_lock_path(2), lock.with_name(".emulator-run.lock.2"))

    def test_three_runs_take_three_slots_and_a_fourth_finds_none(self):
        self.lock_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        self.assertEqual([slot for slot, _ in held], [0, 1, 2])
        self.assertEqual(emulator_run.acquire_slot(), (None, None))
        held[1][1].close()
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 1)
        handle.close()
        for _, handle in held:
            handle.close()
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        handle.close()

    def test_a_pinned_run_takes_only_its_slot(self):
        self.lock_directory()
        slot, first = emulator_run.acquire_slot(0, 0)
        self.assertEqual(slot, 0)
        self.assertEqual(emulator_run.acquire_slot(0, 0), (None, None))
        self.assertEqual(emulator_run.acquire_slot(0.3, 0), (None, None))
        slot, other = emulator_run.acquire_slot(0, 2)
        self.assertEqual(slot, 2)
        other.close()
        first.close()
        slot, handle = emulator_run.acquire_slot(0, 0)
        self.assertEqual(slot, 0)
        handle.close()

    def test_old_style_holder_and_slot_zero_exclude_each_other(self):
        lock = self.lock_directory()
        lock.parent.mkdir(parents=True)
        # a run of the earlier version holds the one lock file
        with lock.open("w") as old:
            fcntl.flock(old, fcntl.LOCK_EX | fcntl.LOCK_NB)
            slot, handle = emulator_run.acquire_slot()
            self.assertEqual(slot, 1)
            handle.close()
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        # the earlier version fails to lock while slot 0 is taken
        with lock.open("w") as old, self.assertRaises(BlockingIOError):
            fcntl.flock(old, fcntl.LOCK_EX | fcntl.LOCK_NB)
        handle.close()

    def test_waiting_run_takes_the_slot_that_frees_up(self):
        self.lock_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]

        class Clock:
            def __init__(self):
                self.now = 0.0

            def monotonic(self):
                return self.now

            def sleep(self, seconds):
                self.now += seconds
                if self.now >= 4:
                    held[2][1].close()

        with mock.patch.object(emulator_run, "time", Clock()), mock.patch("sys.stderr", io.StringIO()) as stderr:
            slot, handle = emulator_run.acquire_slot(30)
        self.assertEqual(slot, 2)
        self.assertEqual(stderr.getvalue().count("waiting up to 30s"), 1)
        # all three are held again, so a short wait ends empty-handed
        with mock.patch.object(emulator_run, "time", Clock()), mock.patch("sys.stderr", io.StringIO()):
            self.assertEqual(emulator_run.acquire_slot(5), (None, None))
        handle.close()
        for _, other in held[:2]:
            other.close()

    def make_main_profile(self):
        base = Path(self.temporary.name)
        data = base / "main" / emulator_run.AZAHAR_DATA
        game = data / "sdmc" / "3ds" / "gtasa"
        (data / "config").mkdir(parents=True)
        (data / "config" / "qt-config.ini").write_text(
            f"[Data%20Storage]\nsdmc_directory={data}/sdmc/\nnand_directory={data}/nand/\n", encoding="utf-8")
        for name in ("sysdata", "nand", "shaders"):
            (data / name).mkdir()
            (data / name / "state.bin").write_bytes(name.encode())
        readonly = base / "readonly"
        (readonly / "models").mkdir(parents=True)
        (readonly / "models" / "gta3.img").write_bytes(b"x" * (1 << 20))
        game.mkdir(parents=True)
        (game / "models").symlink_to(readonly / "models")
        (game / "texcache").mkdir()
        (game / "texcache" / "textures.cache").write_bytes(b"t" * (1 << 20))
        (data / "sdmc" / "3ds" / "dspfirm.cdc").write_bytes(b"dsp")
        user = game / "user"
        user.mkdir()
        for name in ("sa.ini", "gta_sa.set", "GTASAsf1.b", "GTASAsf2.b", "headless.log", "headless.prev.log",
                     "colour.log", "test-new-game", "test-input", "draw-distance", "flush-explicit"):
            (user / name).write_text("main " + name, encoding="utf-8")
        return base / "main", readonly

    def test_slot_profile_links_game_data_and_copies_state(self):
        main, readonly = self.make_main_profile()
        slot = main.with_name("main.slot1")
        self.lock_directory()
        self.assertTrue(emulator_run.renew_seed_snapshot(main, 1))
        emulator_run.prepare_slot_profile(main, slot)
        data = slot / emulator_run.AZAHAR_DATA
        game = data / "sdmc" / "3ds" / "gtasa"
        main_game = main / emulator_run.AZAHAR_DATA / "sdmc" / "3ds" / "gtasa"
        # game data and the texture cache are links to the main profile's entries, not copies
        for name in ("models", "texcache"):
            self.assertTrue((game / name).is_symlink())
            self.assertEqual(os.readlink(game / name), str(main_game / name))
        self.assertTrue((game / "models" / "gta3.img").is_file())
        self.assertEqual((game / "texcache" / "textures.cache").stat().st_size, 1 << 20)
        self.assertTrue((data / "sdmc" / "3ds" / "dspfirm.cdc").is_symlink())
        self.assertLess(emulator_run.tree_size(slot), 64 * 1024)
        # emulator state is a copy
        for name in ("sysdata", "nand", "shaders"):
            self.assertFalse((data / name).is_symlink())
            self.assertEqual((data / name / "state.bin").read_bytes(), name.encode())
        # the user directory is a real directory with settings and saves only
        user = game / "user"
        self.assertTrue(user.is_dir() and not user.is_symlink())
        self.assertEqual(sorted(entry.name for entry in user.iterdir()),
                         ["GTASAsf1.b", "GTASAsf2.b", "gta_sa.set", "sa.ini"])
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "main sa.ini")
        self.assertEqual((user / "gta_sa.set").read_text(encoding="utf-8"), "main gta_sa.set")
        # the slot's own storage paths replace the main profile's
        config = (data / "config" / "qt-config.ini").read_text(encoding="utf-8")
        self.assertIn(f"sdmc_directory={data}/sdmc/", config)
        self.assertNotIn(str(main / emulator_run.AZAHAR_DATA), config)

    def test_slot_profile_is_refreshed_without_touching_its_own_logs(self):
        main, readonly = self.make_main_profile()
        slot = main.with_name("main.slot2")
        self.lock_directory()
        self.assertTrue(emulator_run.renew_seed_snapshot(main, 2))
        emulator_run.prepare_slot_profile(main, slot)
        main_game = main / emulator_run.AZAHAR_DATA / "sdmc" / "3ds" / "gtasa"
        game = slot / emulator_run.AZAHAR_DATA / "sdmc" / "3ds" / "gtasa"
        (game / "user" / "headless.log").write_text("slot log", encoding="utf-8")
        (game / "user" / "GTASAsf5.b").write_text("slot save", encoding="utf-8")
        (main_game / "user" / "sa.ini").write_text("changed ini", encoding="utf-8")
        (main_game / "user" / "gta_sa.set").write_text("changed", encoding="utf-8")
        (main_game / "models").unlink()
        (main_game / "text").symlink_to(readonly)
        self.assertTrue(emulator_run.renew_seed_snapshot(main, 2))
        emulator_run.prepare_slot_profile(main, slot)
        self.assertEqual((game / "user" / "sa.ini").read_text(encoding="utf-8"), "changed ini")
        self.assertEqual((game / "user" / "gta_sa.set").read_text(encoding="utf-8"), "changed")
        self.assertFalse((game / "user" / "GTASAsf5.b").exists())
        self.assertEqual((game / "user" / "headless.log").read_text(encoding="utf-8"), "slot log")
        self.assertFalse((game / "models").is_symlink())
        self.assertTrue((game / "text").is_symlink())

    def test_slot_profile_refuses_to_copy_a_large_state_directory(self):
        main, _ = self.make_main_profile()
        with mock.patch.object(emulator_run, "COPY_LIMIT", 4):
            with self.assertRaises(emulator_run.RunnerError):
                emulator_run.prepare_slot_profile(main, main.with_name("main.slot1"))

    SEEDED = {"GTASAsf1.b": "main GTASAsf1.b", "GTASAsf2.b": "main GTASAsf2.b", "gta_sa.set": "main gta_sa.set",
              "sa.ini": "main sa.ini"}

    def user_files(self, profile):
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        return {entry.name: entry.read_text(encoding="utf-8") for entry in sorted(user.iterdir())}

    def test_seed_snapshot_is_taken_only_while_slot_zero_is_free_and_holds_no_run_files(self):
        main, _ = self.make_main_profile()
        self.lock_directory()
        user = main / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        snapshot = main / "slot-seed"

        def taken():
            return {entry.name: entry.read_text(encoding="utf-8") for entry in sorted(snapshot.iterdir())}

        # Free and clean: settings and saves only, inside the main profile
        self.assertTrue(emulator_run.renew_seed_snapshot(main, 1))
        self.assertEqual(taken(), self.SEEDED)
        # A run holds slot 0: the snapshot stays, whatever the profile holds meanwhile
        slot, held = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        (user / "sa.ini").write_text("the copy the run in slot 0 plays with", encoding="utf-8")
        (user / "GTASAsf3.b").write_text("placed", encoding="utf-8")
        self.assertFalse(emulator_run.renew_seed_snapshot(main, 2))
        self.assertEqual(taken(), self.SEEDED)
        # A killed run left its files and its record: still not taken
        emulator_run.write_run_record(main, pid=None, files=["sa.ini", "GTASAsf3.b"])
        held.close()
        self.assertFalse(emulator_run.renew_seed_snapshot(main, 1))
        self.assertEqual(taken(), self.SEEDED)
        # The probe left slot 0 free
        slot, held = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        # The run of slot 0 takes it once the leftovers are gone, and a save that went away goes too
        emulator_run.remove_run_files(main)
        (user / "sa.ini").write_text("stored again", encoding="utf-8")
        (user / "GTASAsf2.b").unlink()
        self.assertTrue(emulator_run.renew_seed_snapshot(main, 0))
        held.close()
        self.assertEqual(taken(), {"GTASAsf1.b": "main GTASAsf1.b", "gta_sa.set": "main gta_sa.set",
                                   "sa.ini": "stored again"})

    def test_slot_profile_is_not_prepared_while_no_snapshot_exists(self):
        main, _ = self.make_main_profile()
        self.lock_directory()
        slot = main.with_name("main.slot1")
        user = slot / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        user.mkdir(parents=True)
        (user / "sa.ini").write_text("from an earlier run", encoding="utf-8")
        held = emulator_run.acquire_slot()[1]
        self.assertFalse(emulator_run.renew_seed_snapshot(main, 1))
        with self.assertRaisesRegex(emulator_run.RunnerError, "no snapshot of the settings and saves"):
            emulator_run.prepare_slot_profile(main, slot)
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "from an earlier run")
        held.close()

    def test_first_snapshot_is_awaited_as_long_as_the_run_waits_for_a_slot(self):
        main, _ = self.make_main_profile()
        self.lock_directory()
        held = emulator_run.acquire_slot()[1]
        # Whole seconds keep the sums exact
        patcher = mock.patch.object(emulator_run, "SEED_POLL_SECONDS", 1.0)
        patcher.start()
        self.addCleanup(patcher.stop)

        class Clock:
            now = 0.0

            def monotonic(self):
                return self.now

            def sleep(self, seconds):
                self.now += seconds
                # The run in slot 0 ends after four seconds
                if self.now == 4.0:
                    held.close()

        # No waiting asked: one try
        with mock.patch.object(emulator_run, "time", Clock()) as clock, mock.patch("sys.stderr", io.StringIO()) as stderr:
            emulator_run.take_seed_snapshot(main, 1)
        self.assertEqual((clock.now, stderr.getvalue(), (main / "slot-seed").exists()), (0.0, "", False))
        # The wait runs out
        with mock.patch.object(emulator_run, "time", Clock()) as clock, mock.patch("sys.stderr", io.StringIO()) as stderr:
            emulator_run.take_seed_snapshot(main, 1, 3)
        self.assertEqual((clock.now, (main / "slot-seed").exists()), (3.0, False))
        self.assertEqual(stderr.getvalue(), "waiting up to 3s for slot 0 to be free: no snapshot of its settings and saves "
                                            "exists yet\n")
        # Slot 0 comes free within the wait
        with mock.patch.object(emulator_run, "time", Clock()) as clock, mock.patch("sys.stderr", io.StringIO()):
            emulator_run.take_seed_snapshot(main, 2, 60)
        self.assertEqual((clock.now, sorted(entry.name for entry in (main / "slot-seed").iterdir())),
                         (4.0, sorted(self.SEEDED)))
        # With a snapshot there, a busy slot 0 costs no wait
        held = emulator_run.acquire_slot()[1]
        with mock.patch.object(emulator_run, "time", Clock()) as clock, mock.patch("sys.stderr", io.StringIO()) as stderr:
            emulator_run.take_seed_snapshot(main, 1, 60)
        self.assertEqual((clock.now, stderr.getvalue()), (0.0, ""))
        held.close()

    def runs_beside_slot_zero(self):
        # Real slot handling around a stand-in for the emulator; returns the main profile, a starter and what was seen
        main, _ = self.make_main_profile()
        self.lock_directory()
        seen = {}
        plays = []

        def attempt(options, profile, app, mode):
            if profile == main:
                plays.pop()(profile)
            else:
                seen[profile.name] = self.user_files(profile)
            return {"mode": mode, "path": str(options.output / mode), "marker_seen": True, "screenshots": True,
                    "fault": None, "error": None}

        for patcher in (mock.patch.object(emulator_run, "DEFAULT_OUTPUT", Path(self.temporary.name) / "emulator" / "latest"),
                        mock.patch.object(emulator_run, "azahar_homes", lambda: {}),
                        mock.patch.object(emulator_run, "build_rpc_shim", lambda: Path("/shim.dylib")),
                        mock.patch.object(emulator_run, "rpc_port_free", lambda port: True),
                        mock.patch.object(emulator_run, "run_attempt", attempt),
                        mock.patch("sys.stdout", io.StringIO()), mock.patch("sys.stderr", io.StringIO())):
            patcher.start()
            self.addCleanup(patcher.stop)

        def start(*extra, play=None):
            if play:
                plays.append(play)
            with mock.patch.object(sys, "argv", self.base_argv("--profile", str(main), *extra)):
                return emulator_run.main()

        return main, start, seen

    def test_slot_started_while_slot_zero_holds_placed_files_gets_none_of_them(self):
        main, start, seen = self.runs_beside_slot_zero()
        placed = Path(self.temporary.name) / "placed"
        placed.write_text("placed by the run in slot 0", encoding="utf-8")

        def play(profile):
            files = [("GTASAsf1.b", placed), ("GTASAsf8.b", placed), ("sa.ini", placed), ("gta_sa.set", None)]
            with emulator_run.NewGameSwitch(profile, False, sd_files=files):
                self.assertEqual(self.user_files(profile)["GTASAsf1.b"], "placed by the run in slot 0")
                # The game saves over a file the run did not place
                (profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY / "GTASAsf2.b").write_text(
                    "saved during the run", encoding="utf-8")
                self.assertEqual(start("--slot", "1"), 0)
                self.assertEqual(start("--slot", "2"), 0)

        self.assertEqual(start("--slot", "0", play=play), 0)
        self.assertEqual(seen, {"main.slot1": self.SEEDED, "main.slot2": self.SEEDED})
        # Afterwards the main profile holds its own files again, and the save the game wrote
        stored = dict(self.SEEDED, **{"GTASAsf2.b": "saved during the run"})
        self.assertEqual({name: text for name, text in self.user_files(main).items() if name in stored}, stored)
        self.assertEqual(start("--slot", "1"), 0)
        self.assertEqual(seen["main.slot1"], stored)

    def test_slot_started_during_a_session_that_keeps_settings_gets_the_settings_stored_before_it(self):
        main, start, seen = self.runs_beside_slot_zero()
        settings = main / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY / "sa.ini"

        def play(profile):
            # The game saves its settings by writing a new file over them
            fresh = settings.with_name("sa.ini.tmp")
            fresh.write_text("changed in the menu", encoding="utf-8")
            os.replace(fresh, settings)
            self.assertEqual(start("--slot", "1"), 0)

        self.assertEqual(start("--slot", "0", "--keep-settings", play=play), 0)
        self.assertEqual(seen, {"main.slot1": self.SEEDED})
        # Once the session is over its settings are the stored ones, for every slot
        self.assertEqual(settings.read_text(encoding="utf-8"), "changed in the menu")
        self.assertEqual(start("--slot", "2"), 0)
        self.assertEqual(seen["main.slot2"], dict(self.SEEDED, **{"sa.ini": "changed in the menu"}))

    def test_slot_started_beside_files_a_killed_run_left_in_slot_zero_gets_the_earlier_snapshot(self):
        main, start, seen = self.runs_beside_slot_zero()
        placed = Path(self.temporary.name) / "placed"
        placed.write_text("placed by the run in slot 0", encoding="utf-8")
        self.assertEqual(start("--slot", "1"), 0)
        # A killed run never leaves its block, so its files and its record stay
        emulator_run.NewGameSwitch(main, False, sd_files=[("sa.ini", placed), ("GTASAsf8.b", placed)]).__enter__()
        self.assertEqual(self.user_files(main)["sa.ini"], "placed by the run in slot 0")
        self.assertEqual(start("--slot", "2"), 0)
        self.assertEqual(seen["main.slot2"], self.SEEDED)
        # The next run of slot 0 clears them, and its own start renews the snapshot
        self.assertEqual(start("--slot", "0", play=lambda profile: None), 0)
        self.assertEqual({name: text for name, text in self.user_files(main).items() if name in self.SEEDED}, self.SEEDED)
        self.assertNotIn("GTASAsf8.b", self.user_files(main))

    def test_sd_file_names_cannot_leave_the_user_directory(self):
        host = Path(self.temporary.name) / "host.txt"
        host.write_text("content", encoding="utf-8")
        self.assertEqual(emulator_run.parse_sd_file(f"flush-explicit="), ("flush-explicit", None))
        self.assertEqual(emulator_run.parse_sd_file(f"notes/a.txt={host}"), ("notes/a.txt", host.resolve()))
        for text in ("../escape=", "a/../../b=", "/absolute=", "a//b=", "dir/=", "=", "x\\y=", f"noseparator", f"x={host}.missing"):
            with self.assertRaises(emulator_run.argparse.ArgumentTypeError, msg=text):
                emulator_run.parse_sd_file(text)
        profile = Path(self.temporary.name) / "profile"
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        user.mkdir(parents=True)
        (user / "out").symlink_to(Path(self.temporary.name))
        with self.assertRaises(emulator_run.RunnerError):
            emulator_run.sd_file_target(profile, "out/stolen")
        self.assertEqual(emulator_run.sd_file_target(profile, "flush-explicit"), user.resolve() / "flush-explicit")

    def test_sd_files_exist_only_inside_the_run(self):
        profile = Path(self.temporary.name) / "profile"
        host = Path(self.temporary.name) / "host.txt"
        host.write_text("content", encoding="utf-8")
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        files = [("flush-explicit", None), ("notes/deep/a.txt", host)]
        with emulator_run.NewGameSwitch(profile, True, sd_files=files):
            self.assertEqual((user / "flush-explicit").read_bytes(), b"")
            self.assertEqual((user / "notes" / "deep" / "a.txt").read_text(encoding="utf-8"), "content")
            self.assertEqual(emulator_run.read_run_record(profile)["files"], ["flush-explicit", "notes/deep/a.txt"])
        self.assertFalse((user / "flush-explicit").exists())
        self.assertFalse((user / "notes").exists())
        self.assertFalse((profile / emulator_run.RUN_RECORD).exists())
        with self.assertRaises(RuntimeError):
            with emulator_run.NewGameSwitch(profile, True, sd_files=files):
                raise RuntimeError("run failed")
        self.assertFalse((user / "flush-explicit").exists())
        self.assertFalse((user / "notes").exists())

    def test_sd_file_does_not_remove_a_file_placed_by_hand(self):
        profile = Path(self.temporary.name) / "profile"
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        user.mkdir(parents=True)
        (user / "flush-explicit").write_bytes(b"")
        with emulator_run.NewGameSwitch(profile, True, sd_files=[("other", None)]):
            pass
        self.assertTrue((user / "flush-explicit").exists())

    def test_sd_file_puts_back_a_file_it_replaced(self):
        profile = Path(self.temporary.name) / "profile"
        host = Path(self.temporary.name) / "host.ini"
        host.write_text("run settings", encoding="utf-8")
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        user.mkdir(parents=True)
        (user / "sa.ini").write_text("own settings", encoding="utf-8")
        files = [("sa.ini", host), ("fresh.txt", host)]
        with emulator_run.NewGameSwitch(profile, True, sd_files=files):
            self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "run settings")
            # the game may rewrite its settings during the run
            (user / "sa.ini").write_text("changed by the game", encoding="utf-8")
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "own settings")
        self.assertFalse((user / "fresh.txt").exists())
        self.assertEqual(sorted(entry.name for entry in user.iterdir()), ["sa.ini"])
        with self.assertRaises(RuntimeError):
            with emulator_run.NewGameSwitch(profile, True, sd_files=files):
                raise RuntimeError("run failed")
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "own settings")
        self.assertEqual(sorted(entry.name for entry in user.iterdir()), ["sa.ini"])

    def test_recovery_puts_back_a_file_a_killed_run_replaced(self):
        profile = Path(self.temporary.name) / "profile"
        host = Path(self.temporary.name) / "host.ini"
        host.write_text("run settings", encoding="utf-8")
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        user.mkdir(parents=True)
        (user / "sa.ini").write_text("own settings", encoding="utf-8")
        switch = emulator_run.NewGameSwitch(profile, True, sd_files=[("sa.ini", host)])
        switch.__enter__()
        # the runner died here: no __exit__
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "run settings")
        # a second run over the leftovers keeps the first original, not the killed run's copy
        with emulator_run.NewGameSwitch(profile, True, sd_files=[("sa.ini", host)]):
            self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "run settings")
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "own settings")
        switch = emulator_run.NewGameSwitch(profile, True, sd_files=[("sa.ini", host)])
        switch.__enter__()
        self.assertEqual(emulator_run.remove_run_files(profile), ["sa.ini"])
        self.assertEqual((user / "sa.ini").read_text(encoding="utf-8"), "own settings")
        self.assertFalse(emulator_run.saved_original(user / "sa.ini").exists())

    def killed_run(self, pid=777, home=None):
        profile = Path(self.temporary.name) / "slot"
        user = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.USER_DIRECTORY
        switch = emulator_run.NewGameSwitch(profile, True, None, "0.7", [("flush-explicit", None)])
        switch.__enter__()
        emulator_run.write_run_record(profile, pid=pid)
        # the runner died here: no __exit__, and the emulator is still open
        return profile, user, {pid: str(home or profile)}

    def test_stale_slot_is_recovered(self):
        profile, user, homes = self.killed_run()
        log = io.StringIO()
        with mock.patch.object(emulator_run, "azahar_homes", lambda: dict(homes)), \
                mock.patch.object(emulator_run, "close_emulator", lambda pid, _: homes.clear()) as close:
            emulator_run.recover_slot(profile, log)
        self.assertEqual(homes, {})
        self.assertIn("stopping Azahar 777", log.getvalue())
        self.assertIn("flush-explicit", log.getvalue())
        self.assertFalse((user / "flush-explicit").exists())
        self.assertFalse((profile / emulator_run.RUN_RECORD).exists())
        # the next run clears the switch files the killed run left
        with emulator_run.NewGameSwitch(profile, False):
            self.assertFalse((user / "draw-distance").exists())
            self.assertFalse((user / "test-new-game").exists())

    def test_recovery_leaves_a_process_of_another_profile_alone(self):
        profile, user, _ = self.killed_run(home="/somewhere/else")
        homes = {777: "/somewhere/else"}
        closed = []
        with mock.patch.object(emulator_run, "azahar_homes", lambda: dict(homes)), \
                mock.patch.object(emulator_run, "close_emulator", lambda pid, _: closed.append(pid)):
            emulator_run.recover_slot(profile, io.StringIO())
        self.assertEqual(closed, [])
        self.assertFalse((user / "flush-explicit").exists())

    def test_an_unrecorded_instance_in_the_profile_is_not_closed(self):
        profile = Path(self.temporary.name) / "slot"
        homes = {888: str(profile)}
        closed = []
        with mock.patch.object(emulator_run, "azahar_homes", lambda: dict(homes)), \
                mock.patch.object(emulator_run, "close_emulator", lambda pid, _: closed.append(pid)):
            with self.assertRaises(emulator_run.RunnerError) as raised:
                emulator_run.recover_slot(profile, io.StringIO())
        self.assertIn("already running with PID(s) 888", str(raised.exception))
        self.assertEqual(closed, [])

    def test_slot_run_launches_with_its_rpc_port_and_captures_from_it(self):
        def marker(game):
            game.write("[0] test switch: player control")

        extra = {"rpc_port": 45989, "rpc_shim": Path("/shim.dylib"), "sd_files": [("flush-explicit", None)]}
        result, _, _ = self.run_scripted_attempt([marker], hold=0, extra=extra)
        self.assertTrue(result["screenshots"])
        launch = self.launch_calls[0]
        self.assertEqual(launch[0], Path("Azahar.app"))
        self.assertEqual(launch[4:], (45989, Path("/shim.dylib")))
        self.assertEqual(self.capture.call_args.args[1], ("127.0.0.1", 45989))

    def test_launch_command_starts_a_new_instance_for_its_profile(self):
        commands = []

        def run(command, **_):
            commands.append(command)
            return SimpleNamespace(returncode=0)

        log = io.StringIO()
        profile = Path("/profiles/main.slot2")
        homes = [{}, {501: str(profile), 502: "/profiles/other"}]
        with mock.patch.object(emulator_run, "is_linux", lambda: False), \
                mock.patch.object(emulator_run.subprocess, "run", run), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {500: "azahar"}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: homes.pop(0)):
            pid = emulator_run.launch_azahar(Path("/Azahar.app"), profile, Path("/game.3dsx"), log, 45989, Path("/shim.dylib"))
        self.assertEqual(pid, 501)
        command = commands[0]
        self.assertEqual(command[:5], ["open", "-g", "-n", "-F", "-a"])
        self.assertIn(f"HOME={profile}", command)
        self.assertIn("GTASA_RPC_PORT=45989", command)
        self.assertIn("DYLD_INSERT_LIBRARIES=/shim.dylib", command)
        self.assertEqual(command[-2:], ["--args", "/game.3dsx"])
        # slot 0 needs no injection
        with mock.patch.object(emulator_run, "is_linux", lambda: False), \
                mock.patch.object(emulator_run.subprocess, "run", run), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: {7: "/profiles/main"}):
            emulator_run.launch_azahar(Path("/Azahar.app"), Path("/profiles/main"), Path("/game.3dsx"), log)
        self.assertFalse([item for item in commands[1] if item.startswith(("GTASA_RPC_PORT", "DYLD_"))])

    def test_linux_launch_uses_xvfb_when_headless_and_sets_xdg_and_ld_preload(self):
        launches = []

        class FakeProc:
            pid = 900
            returncode = None

            def poll(self):
                return None

        def fake_popen(command, env=None, **_):
            launches.append((command, env))
            return FakeProc()

        log = io.StringIO()
        profile = Path("/profiles/main.slot1")
        homes = [{}, {901: str(profile)}]
        with mock.patch.object(emulator_run, "is_linux", lambda: True), \
                mock.patch.dict(emulator_run.os.environ, {}, clear=True), \
                mock.patch.object(emulator_run.shutil, "which", lambda name: "/usr/bin/xvfb-run" if name == "xvfb-run" else None), \
                mock.patch.object(emulator_run.subprocess, "Popen", fake_popen), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: homes.pop(0)):
            pid = emulator_run.launch_azahar(Path("/usr/bin/azahar"), profile, Path("/game.3dsx"), log, 45988, Path("/shim.so"))
        emulator_run._LINUX_LAUNCHERS.pop(pid, None)
        self.assertEqual(pid, 901)
        command, env = launches[0]
        self.assertEqual(command[:4], ["xvfb-run", "-a", "-s", "-screen 0 800x600x24"])
        self.assertEqual(command[-2:], ["/usr/bin/azahar", "/game.3dsx"])
        self.assertEqual(env["HOME"], str(profile))
        self.assertEqual(env["XDG_CONFIG_HOME"], str(profile / ".config"))
        self.assertEqual(env["XDG_DATA_HOME"], str(profile / ".local" / "share"))
        self.assertEqual(env["LIBGL_ALWAYS_SOFTWARE"], "1")
        self.assertEqual(env["SDL_AUDIODRIVER"], "dummy")
        self.assertEqual(env["GTASA_RPC_PORT"], "45988")
        self.assertEqual(env["LD_PRELOAD"], "/shim.so")

    def test_linux_launch_uses_direct_command_when_display_is_set(self):
        launches = []

        class FakeProc:
            pid = 910
            returncode = None

            def poll(self):
                return None

        def fake_popen(command, env=None, **_):
            launches.append((command, env))
            return FakeProc()

        profile = Path("/profiles/main")
        with mock.patch.object(emulator_run, "is_linux", lambda: True), \
                mock.patch.dict(emulator_run.os.environ, {"DISPLAY": ":0"}, clear=True), \
                mock.patch.object(emulator_run.subprocess, "Popen", fake_popen), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {}), \
                mock.patch.object(emulator_run, "azahar_homes", lambda: {911: str(profile)}):
            pid = emulator_run.launch_azahar(Path("/usr/bin/azahar"), profile, Path("/game.3dsx"), io.StringIO())
        emulator_run._LINUX_LAUNCHERS.pop(pid, None)
        self.assertEqual(pid, 911)
        command, env = launches[0]
        self.assertEqual(command, ["/usr/bin/azahar", "/game.3dsx"])
        self.assertNotIn("LD_PRELOAD", env)
        self.assertNotIn("GTASA_RPC_PORT", env)

    def test_linux_azahar_processes_matches_apprun_wrapped_by_exe(self):
        ps_output = "100 bash\n200 AppRun.wrapped\n201 AppRun.wrapped\n202 azahar\n"
        exes = {200: "azahar", 201: "other-app"}
        with mock.patch.object(emulator_run, "is_linux", lambda: True), \
                mock.patch.object(emulator_run.subprocess, "check_output", lambda *a, **kw: ps_output), \
                mock.patch.object(emulator_run, "_linux_exe_name", lambda pid: exes.get(pid, "")):
            found = emulator_run.azahar_processes()
        self.assertEqual(found, {200: "AppRun.wrapped", 202: "azahar"})

    def test_close_quits_exactly_the_given_process(self):
        commands = []
        processes = [{4242: "azahar", 4343: "azahar"}, {4343: "azahar"}]

        def run(command, **_):
            commands.append(command)
            return SimpleNamespace(stdout="true\n")

        with mock.patch.object(emulator_run, "is_linux", lambda: False), \
                mock.patch.object(emulator_run.subprocess, "run", run), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: processes[0] if len(commands) == 0 else processes[1]), \
                mock.patch.object(emulator_run.os, "kill") as kill:
            emulator_run.close_emulator(4242, io.StringIO())
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0][:3], ["osascript", "-l", "JavaScript"])
        self.assertIn("runningApplicationWithProcessIdentifier(4242).terminate }", commands[0][4])
        self.assertNotIn("tell application", commands[0][4])
        kill.assert_not_called()

    def test_failed_launch_closes_only_instances_of_the_run_profile(self):
        profile = Path(self.temporary.name) / "profile"
        error = emulator_run.RunnerError("Azahar did not start; LaunchServices may be showing a modal")
        homes = {501: "/profiles/other", 502: str(profile), 503: None, 504: str(profile) + ".slot1"}
        result, _, _ = self.run_scripted_attempt([], hold=0, launch_error=error, homes=homes)
        self.assertEqual(result["error"], str(error))
        self.assertEqual([call.args[0] for call in self.close.call_args_list], [502])

    def test_failed_launch_leaves_the_only_running_instance_of_another_run(self):
        error = emulator_run.RunnerError("Azahar did not start; LaunchServices may be showing a modal")
        result, _, _ = self.run_scripted_attempt([], hold=0, launch_error=error, homes={501: "/profiles/other"})
        self.assertEqual(result["error"], str(error))
        self.close.assert_not_called()

    def test_detected_launch_closes_its_own_process(self):
        def marker(game):
            game.write("[0] test switch: player control")

        self.run_scripted_attempt([marker], hold=0, homes={501: "/profiles/other", 4242: "/profiles/unread"})
        self.assertEqual([call.args[0] for call in self.close.call_args_list], [4242])

    def test_close_without_a_process_id_closes_nothing(self):
        commands = []
        with mock.patch.object(emulator_run, "is_linux", lambda: False), \
                mock.patch.object(emulator_run.subprocess, "run", lambda command, **_: commands.append(command)), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {4343: "azahar"}), \
                mock.patch.object(emulator_run.os, "kill") as kill:
            emulator_run.close_emulator(None, io.StringIO())
        self.assertEqual(commands, [])
        kill.assert_not_called()

    def test_linux_close_sends_sigterm_and_reaps_launcher(self):
        killed = []
        waited = []

        class FakeLauncher:
            pid = 4200

            def wait(self, timeout=None):
                waited.append(timeout)
                return 0

        emulator_run._LINUX_LAUNCHERS[4242] = FakeLauncher()
        with mock.patch.object(emulator_run, "is_linux", lambda: True), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {4242: "azahar"} if not killed else {}), \
                mock.patch.object(emulator_run.os, "kill", lambda pid, sig: killed.append((pid, sig))):
            emulator_run.close_emulator(4242, io.StringIO())
        self.assertEqual(killed, [(4242, signal.SIGTERM)])
        self.assertEqual(len(waited), 1)
        self.assertNotIn(4242, emulator_run._LINUX_LAUNCHERS)

    @unittest.skipUnless(sys.platform == "darwin" or sys.platform.startswith("linux"),
                         "reads the macOS or Linux process environment")
    def test_process_environment_is_read_from_the_process(self):
        environment = emulator_run.process_environment(os.getpid())
        self.assertEqual(environment["HOME"], os.environ["HOME"])
        self.assertIsNone(emulator_run.process_environment(2 ** 22 + 12345))

    @unittest.skipUnless((sys.platform == "darwin" or sys.platform.startswith("linux")) and shutil.which("cc"),
                         "builds the shared RPC shim library")
    def test_shim_moves_the_rpc_port_and_is_built_once(self):
        self.lock_directory()
        library = emulator_run.build_rpc_shim()
        self.assertTrue(library.is_file())
        self.assertEqual(emulator_run.build_rpc_shim(), library)
        directory = Path(self.temporary.name)
        (directory / "toy.c").write_text("""
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
int main(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(45987);
    if (bind(fd, (struct sockaddr *)&address, sizeof address)) return 1;
    socklen_t length = sizeof address;
    getsockname(fd, (struct sockaddr *)&address, &length);
    printf("%d\\n", ntohs(address.sin_port));
    return 0;
}
""", encoding="utf-8")
        subprocess.run(["cc", "-o", str(directory / "toy"), str(directory / "toy.c")], check=True)
        probe = socket_free_port()
        preload_var = "LD_PRELOAD" if emulator_run.is_linux() else "DYLD_INSERT_LIBRARIES"
        environment = dict(os.environ, GTASA_RPC_PORT=str(probe), **{preload_var: str(library)})
        result = subprocess.run([str(directory / "toy")], env=environment, stdout=subprocess.PIPE, text=True, timeout=20)
        self.assertEqual((result.returncode, result.stdout.strip()), (0, str(probe)))

    def base_argv(self, *extra):
        directory = Path(self.temporary.name)
        elf, rom = directory / "game.elf", directory / "game.3dsx"
        for path in (elf, rom):
            path.write_text("", encoding="utf-8")
        app = directory / "Azahar.app" / "Contents" / "MacOS"
        app.mkdir(parents=True, exist_ok=True)
        (app / "azahar").write_text("", encoding="utf-8")
        return ["emulator-run.py", "--profile", str(directory / "profile"), "--elf", str(elf),
                "--app", str(app.parent.parent), str(rom), *extra]

    def run_main(self, *extra, attempt=None):
        calls = []

        def fake_attempt(options, profile, app, mode):
            calls.append((options, profile, mode))
            return attempt or {"mode": mode, "path": str(options.output / mode), "marker_seen": True, "screenshots": True,
                               "fault": None, "error": None}

        output = Path(self.temporary.name) / "emulator" / "latest"
        argv = self.base_argv(*extra)
        with mock.patch.object(sys, "argv", argv), \
                mock.patch.object(emulator_run, "DEFAULT_OUTPUT", output), \
                mock.patch.object(emulator_run, "recover_slot"), \
                mock.patch.object(emulator_run, "prepare_slot_profile") as prepare, \
                mock.patch.object(emulator_run, "build_rpc_shim", lambda: Path("/shim.dylib")), \
                mock.patch.object(emulator_run, "rpc_port_free", lambda port: True), \
                mock.patch.object(emulator_run, "run_attempt", fake_attempt), \
                mock.patch("sys.stdout", io.StringIO()) as stdout, mock.patch("sys.stderr", io.StringIO()) as stderr:
            code = emulator_run.main()
        self.printed = stdout.getvalue().splitlines()
        return code, calls, prepare, stderr.getvalue(), output

    def test_run_takes_the_first_free_slot_and_uses_its_profile(self):
        self.lock_directory()
        first = emulator_run.acquire_slot()
        code, calls, prepare, _, output = self.run_main()
        self.assertEqual(code, 0)
        options, profile, _ = calls[0]
        self.assertEqual(profile, options.profile.with_name("profile.slot1"))
        self.assertEqual((options.rpc_port, options.rpc_shim), (45988, Path("/shim.dylib")))
        prepare.assert_called_once_with(options.profile, profile)
        # artifacts of a slot above 0 stay apart unless --output names them
        self.assertEqual(options.output, output.with_name("latest-slot1"))
        summary = emulator_run.json.loads((options.output / "summary.json").read_text(encoding="utf-8"))
        self.assertEqual((summary["slot"], summary["rpc_port"], summary["profile"]), (1, 45988, str(profile)))
        first[1].close()
        code, calls, prepare, _, output = self.run_main()
        options, profile, _ = calls[0]
        self.assertEqual((code, profile, options.output, options.rpc_shim), (0, options.profile, output, None))
        prepare.assert_not_called()

    def test_explicit_output_is_kept_in_every_slot(self):
        self.lock_directory()
        held = emulator_run.acquire_slot()
        wanted = Path(self.temporary.name) / "named"
        code, calls, _, _, _ = self.run_main("--output", str(wanted))
        self.assertEqual((code, calls[0][0].output), (0, wanted.resolve()))
        held[1].close()

    def test_fourth_run_fails_with_the_lock_message_or_waits(self):
        self.lock_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        code, calls, _, stderr = self.run_main()[:4]
        self.assertEqual((code, calls), (1, []))
        self.assertIn("holds the lock", stderr)
        held[0][1].close()
        code, calls, _, _, _ = self.run_main("--wait-lock", "5")
        self.assertEqual((code, calls[0][1].name), (0, "profile"))
        held[0] = emulator_run.acquire_slot()

        class Clock:
            now = 0.0

            def monotonic(self):
                return self.now

            def sleep(self, seconds):
                self.now += seconds

        with mock.patch.object(emulator_run, "time", Clock()):
            code, calls, _, stderr = self.run_main("--wait-lock", "3")[:4]
        self.assertEqual((code, calls), (1, []))
        self.assertIn("holds the lock", stderr)
        self.assertIn("after waiting 3s", stderr)
        for _, handle in held:
            handle.close()

    def test_busy_rpc_port_fails_the_run_before_launch(self):
        self.lock_directory()
        calls = []
        with mock.patch.object(sys, "argv", self.base_argv()), \
                mock.patch.object(emulator_run, "recover_slot"), \
                mock.patch.object(emulator_run, "rpc_port_free", lambda port: False), \
                mock.patch.object(emulator_run, "run_attempt", lambda *a: calls.append(a)), \
                mock.patch("sys.stdout", io.StringIO()), mock.patch("sys.stderr", io.StringIO()) as stderr:
            self.assertEqual(emulator_run.main(), 1)
        self.assertEqual(calls, [])
        self.assertIn("UDP port 45987 is in use", stderr.getvalue())
        # the slot is free again afterwards
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        handle.close()

    def test_sd_file_and_wait_options_are_parsed(self):
        host = Path(self.temporary.name) / "host.txt"
        host.write_text("x", encoding="utf-8")
        argv = self.base_argv("--sd-file", "flush-explicit=", "--sd-file", f"a/b.txt={host}", "--wait-lock", "90")
        with mock.patch.object(sys, "argv", argv):
            options = emulator_run.parse_args()
        self.assertEqual(options.sd_files, [("flush-explicit", None), ("a/b.txt", host.resolve())])
        self.assertEqual(options.wait_lock, 90)
        self.assertFalse(options.output_given)
        with mock.patch.object(sys, "argv", self.base_argv()):
            options = emulator_run.parse_args()
        self.assertEqual((options.sd_files, options.wait_lock), ([], 0))
        for bad in (["--sd-file", "x=", "--sd-file", "x="], ["--sd-file", "../x="], ["--wait-lock", "-1"]):
            with mock.patch.object(sys, "argv", self.base_argv(*bad)), \
                    mock.patch("sys.stderr"), self.assertRaises(SystemExit):
                emulator_run.parse_args()


    # Queued runs acquire free slots in ticket arrival order

    def queue_directory(self):
        lock = self.lock_directory()
        arrivals = itertools.count(10 ** 18, 1000)
        patcher = mock.patch.object(emulator_run, "arrival_ns", lambda: next(arrivals))
        patcher.start()
        self.addCleanup(patcher.stop)
        return lock

    def ticket(self, only=None, front=False):
        ticket = emulator_run.register_ticket(only, front)
        self.addCleanup(ticket.drop)
        return ticket

    def queued(self):
        try:
            return sorted(os.listdir(emulator_run.queue_path()))
        except FileNotFoundError:
            return []

    def wait_for(self, condition, seconds=15):
        end = time.monotonic() + seconds
        while not condition():
            self.assertLess(time.monotonic(), end, "timed out")
            time.sleep(0.01)

    def waiting(self, clock):
        return mock.patch.object(emulator_run, "time", clock), mock.patch("sys.stderr", io.StringIO())

    def test_ticket_names_sort_by_front_then_arrival_then_pid(self):
        name = emulator_run.ticket_name
        self.assertEqual(name(False, 5, 77, None), "1-00000000000000000005-77-any")
        self.assertEqual(name(True, 5, 77, 2), "0-00000000000000000005-77-2")
        self.assertEqual(emulator_run.parse_ticket(name(False, 5, 77, None)), ((1, 5, 77), (0, 1, 2)))
        self.assertEqual(emulator_run.parse_ticket(name(True, 9, 3, 2)), ((0, 9, 3), (2,)))
        keys = [emulator_run.parse_ticket(name(*item))[0]
                for item in ((False, 5, 9, None), (True, 8, 1, 1), (False, 5, 2, 0), (True, 7, 5, None))]
        self.assertEqual(sorted(keys), [(0, 7, 5), (0, 8, 1), (1, 5, 2), (1, 5, 9)])
        for foreign in (".DS_Store", "README", "1-5-77-any", "2-00000000000000000005-77-any"):
            self.assertIsNone(emulator_run.parse_ticket(foreign))

    def test_a_waiter_leaves_a_free_slot_to_an_older_waiter(self):
        self.queue_directory()
        older = self.ticket()
        clock = StepClock()
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            self.assertEqual(emulator_run.acquire_slot(5), (None, None))
        self.assertEqual(clock.now, 5)
        self.assertEqual(len(self.queued()), 1)
        # older waiter leaves; slot taken at once
        clock = StepClock(lambda now: older.drop() if now >= 2 else None)
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            slot, handle = emulator_run.acquire_slot(5)
        self.assertEqual((slot, clock.now), (0, 2))
        self.assertEqual(self.queued(), [])
        handle.close()

    def test_a_waiter_does_not_yield_to_a_younger_one(self):
        self.queue_directory()
        mine = self.ticket()
        younger = self.ticket()
        self.assertEqual(emulator_run.reserved_slots(mine, False), set())
        self.assertEqual(emulator_run.reserved_slots(younger, False), {0, 1, 2})

    def test_several_waiters_are_served_in_arrival_order(self):
        self.queue_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        served, release, threads = [], {}, []

        def waiter(name):
            slot, handle = emulator_run.acquire_slot(120)
            served.append(name)
            release[name].wait(60)
            handle.close()

        def start(name, *flags):
            release[name] = threading.Event()
            thread = threading.Thread(target=waiter, args=(name, *flags), daemon=True)
            thread.start()
            threads.append(thread)
            self.wait_for(lambda: len(self.queued()) == len(threads))

        self.addCleanup(lambda: [event.set() for event in release.values()])
        with mock.patch.object(emulator_run, "SLOT_POLL_SECONDS", 0.01), mock.patch("sys.stderr", io.StringIO()):
            for name in "abcde":
                start(name)
            time.sleep(0.2)
            self.assertEqual(served, [])
            # free slots in unrelated order
            for index, expected in ((1, "a"), (2, "b"), (0, "c")):
                held[index][1].close()
                self.wait_for(lambda: len(served) == "abc".index(expected) + 1)
                self.assertEqual(served[-1], expected)
            time.sleep(0.2)
            self.assertEqual(served, ["a", "b", "c"])
            release["a"].set()
            self.wait_for(lambda: len(served) == 4)
            release["b"].set()
            self.wait_for(lambda: len(served) == 5)
            self.assertEqual(served, list("abcde"))
            for event in release.values():
                event.set()
            for thread in threads:
                thread.join(15)
        self.assertEqual(self.queued(), [])

    def test_a_dead_waiters_ticket_is_skipped_and_removed(self):
        self.queue_directory()
        dead = self.ticket()
        live = self.ticket(only=2)
        # closing the file ends the flock, as death does
        dead.handle.close()
        dead.handle = None
        self.assertEqual(len(self.queued()), 2)
        self.assertEqual(emulator_run.reserved_slots(None, False), {2})
        self.assertEqual(self.queued(), [live.path.name])
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        handle.close()

    def test_a_killed_waiter_leaves_a_ticket_that_anyone_removes(self):
        lock = self.lock_directory()
        script = ("import importlib.util, time\nfrom pathlib import Path\n"
                  f"spec = importlib.util.spec_from_file_location('runner', {str(SPEC.origin)!r})\n"
                  "runner = importlib.util.module_from_spec(spec)\nspec.loader.exec_module(runner)\n"
                  f"runner.LOCK_PATH = Path({str(lock)!r})\n"
                  "ticket = runner.register_ticket(None, False)\nprint('ready', flush=True)\ntime.sleep(600)\n")
        child = subprocess.Popen([sys.executable, "-I", "-c", script], stdout=subprocess.PIPE, text=True)
        self.addCleanup(child.stdout.close)
        self.addCleanup(child.wait)
        self.addCleanup(child.kill)
        self.assertEqual(child.stdout.readline().strip(), "ready")
        self.assertEqual(len(self.queued()), 1)
        # alive: no-wait runs leave its slots alone
        self.assertEqual(emulator_run.acquire_slot(), (None, None))
        self.assertEqual(len(self.queued()), 1)
        child.send_signal(signal.SIGKILL)
        child.wait()
        self.assertEqual(len(self.queued()), 1)
        slot, handle = emulator_run.acquire_slot()
        self.assertEqual(slot, 0)
        self.assertEqual(self.queued(), [])
        handle.close()

    def test_a_pinned_waiter_blocks_only_its_own_slot(self):
        self.queue_directory()
        pinned = self.ticket(only=0)
        self.assertEqual(emulator_run.reserved_slots(None, False), {0})
        # unpinned waiter takes slot 1 despite older pinned
        slot, handle = emulator_run.acquire_slot(5)
        self.assertEqual(slot, 1)
        # younger waiter for slot 0 yields
        clock = StepClock()
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            self.assertEqual(emulator_run.acquire_slot(3, 0), (None, None))
        # a waiter for another slot is unaffected
        slot, other = emulator_run.acquire_slot(5, 2)
        self.assertEqual(slot, 2)
        other.close()
        handle.close()
        pinned.drop()
        slot, handle = emulator_run.acquire_slot(5, 0)
        self.assertEqual(slot, 0)
        handle.close()

    def test_an_unpinned_waiter_older_than_a_pinned_one_wins_the_pinned_slot(self):
        self.queue_directory()
        older = self.ticket()
        clock = StepClock()
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            self.assertEqual(emulator_run.acquire_slot(3, 1), (None, None))
        older.drop()
        slot, handle = emulator_run.acquire_slot(3, 1)
        self.assertEqual(slot, 1)
        handle.close()

    def test_a_front_waiter_goes_before_older_waiters(self):
        self.queue_directory()
        normal = self.ticket()
        pinned = self.ticket(only=1)
        slot, handle = emulator_run.acquire_slot(5, None, True)
        self.assertEqual(slot, 0)
        handle.close()
        front = self.ticket(front=True)
        self.assertEqual(emulator_run.reserved_slots(front, True), set())
        self.assertEqual(emulator_run.reserved_slots(normal, False), {0, 1, 2})
        self.assertEqual(emulator_run.reserved_slots(pinned, False), {0, 1, 2})
        # front waiters keep arrival order among themselves
        later = self.ticket(front=True)
        self.assertEqual(emulator_run.reserved_slots(later, True), {0, 1, 2})
        clock = StepClock()
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            self.assertEqual(emulator_run.acquire_slot(3, None, True), (None, None))

    def test_a_late_front_waiter_is_served_before_earlier_waiters(self):
        self.queue_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        served, release, threads = [], {}, []

        def waiter(name, front):
            slot, handle = emulator_run.acquire_slot(120, None, front)
            served.append(name)
            release[name].wait(60)
            handle.close()

        self.addCleanup(lambda: [event.set() for event in release.values()])
        with mock.patch.object(emulator_run, "SLOT_POLL_SECONDS", 0.01), mock.patch("sys.stderr", io.StringIO()):
            for name, front in (("a", False), ("b", False), ("hand", True), ("c", False)):
                release[name] = threading.Event()
                thread = threading.Thread(target=waiter, args=(name, front), daemon=True)
                thread.start()
                threads.append(thread)
                self.wait_for(lambda: len(self.queued()) == len(threads))
            for count, handle in enumerate(h for _, h in held):
                handle.close()
                self.wait_for(lambda: len(served) == count + 1)
            self.assertEqual(served, ["hand", "a", "b"])
            for event in release.values():
                event.set()
            for thread in threads:
                thread.join(15)
        self.assertEqual(served, ["hand", "a", "b", "c"])
        self.assertEqual(self.queued(), [])

    def test_a_run_without_wait_lock_fails_while_a_waiter_exists(self):
        self.lock_directory()
        waiter = self.ticket()
        code, calls, _, stderr = self.run_main()[:4]
        self.assertEqual((code, calls), (1, []))
        self.assertIn("holds the lock", stderr)
        self.assertEqual(len(self.queued()), 1)
        waiter.drop()
        code, calls, _, _, _ = self.run_main()
        self.assertEqual((code, calls[0][1].name), (0, "profile"))
        self.assertEqual(self.queued(), [])

    def test_a_run_without_wait_lock_yields_only_slots_a_waiter_accepts(self):
        self.lock_directory()
        self.ticket(only=0)
        code, calls, _, _, _ = self.run_main()
        self.assertEqual((code, calls[0][1].name), (0, "profile.slot1"))
        code, calls, _, stderr = self.run_main("--slot", "0")[:4]
        self.assertEqual((code, calls), (1, []))
        self.assertIn("holds the lock", stderr)
        self.assertIn("slot 0 is busy", stderr)
        code, calls, _, _, _ = self.run_main("--slot", "2")
        self.assertEqual((code, calls[0][1].name), (0, "profile.slot2"))

    def test_a_front_run_without_wait_lock_yields_only_to_front_waiters(self):
        self.lock_directory()
        normal = self.ticket()
        code, calls, _, _, _ = self.run_main("--front")
        self.assertEqual((code, calls[0][1].name), (0, "profile"))
        self.ticket(front=True)
        code, calls, _, stderr = self.run_main("--front")[:4]
        self.assertEqual((code, calls), (1, []))
        self.assertIn("holds the lock", stderr)
        normal.drop()

    def test_old_style_holders_are_respected_beside_waiters(self):
        lock = self.queue_directory()
        lock.parent.mkdir(parents=True)
        # earlier-version runs hold plain locks, no ticket
        with lock.open("w") as old:
            fcntl.flock(old, fcntl.LOCK_EX | fcntl.LOCK_NB)
            clock = StepClock()
            patched = self.waiting(clock)
            with patched[0], patched[1]:
                self.assertEqual(emulator_run.acquire_slot(3, 0), (None, None))
                slot, handle = emulator_run.acquire_slot(3)
            self.assertEqual(slot, 1)
            handle.close()
            self.assertEqual(self.queued(), [])

    def test_an_old_style_run_may_take_a_slot_a_waiter_is_owed(self):
        lock = self.queue_directory()
        older = self.ticket()
        held = []

        def jump(now):
            # earlier version locks slot 0 without a ticket
            if not held:
                old = lock.open("w")
                fcntl.flock(old, fcntl.LOCK_EX | fcntl.LOCK_NB)
                held.append(old)
            older.drop()

        clock = StepClock(jump)
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            slot, handle = emulator_run.acquire_slot(5)
        # plain holder keeps 0; waiter takes next
        self.assertEqual(slot, 1)
        handle.close()
        held[0].close()

    def test_tickets_are_removed_on_every_exit_path(self):
        self.queue_directory()
        slot, handle = emulator_run.acquire_slot(5)
        self.assertEqual((slot, self.queued()), (0, []))
        handle.close()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        clock = StepClock()
        patched = self.waiting(clock)
        with patched[0], patched[1]:
            self.assertEqual(emulator_run.acquire_slot(3), (None, None))
        self.assertEqual(self.queued(), [])
        for error in (RuntimeError("boom"), KeyboardInterrupt(), SystemExit("stopped")):
            def fail(now, error=error):
                self.assertEqual(len(self.queued()), 1)
                raise error

            clock = StepClock(fail)
            patched = self.waiting(clock)
            with patched[0], patched[1], self.assertRaises(type(error)):
                emulator_run.acquire_slot(5)
            self.assertEqual(self.queued(), [])
        for _, other in held:
            other.close()
        code, calls, _, stderr = self.run_main("--wait-lock", "4")[:4]
        self.assertEqual((code, self.queued()), (0, []))

    def test_main_removes_the_ticket_of_a_wait_that_times_out(self):
        self.queue_directory()
        held = [emulator_run.acquire_slot() for _ in range(3)]
        clock = StepClock()
        with mock.patch.object(emulator_run, "time", clock):
            code, calls, _, stderr = self.run_main("--wait-lock", "3")[:4]
        self.assertEqual((code, calls, self.queued()), (1, [], []))
        self.assertIn("after waiting 3s", stderr)
        for _, handle in held:
            handle.close()

    def test_foreign_names_in_the_queue_directory_are_left_alone(self):
        self.queue_directory()
        directory = emulator_run.queue_path()
        directory.mkdir(parents=True)
        (directory / ".DS_Store").write_text("x", encoding="utf-8")
        (directory / "1-5-77-any").write_text("x", encoding="utf-8")
        self.assertEqual(emulator_run.live_tickets(), [])
        self.assertEqual(sorted(path.name for path in directory.iterdir()), [".DS_Store", "1-5-77-any"])

    def test_tickets_of_one_process_do_not_collide(self):
        self.queue_directory()
        patcher = mock.patch.object(emulator_run, "arrival_ns", lambda: 42)
        patcher.start()
        self.addCleanup(patcher.stop)
        first, second = self.ticket(), self.ticket()
        self.assertEqual(sorted((first.key, second.key)), [(1, 42, os.getpid()), (1, 43, os.getpid())])
        self.assertEqual(len(self.queued()), 2)

    def test_registration_survives_a_scan_removing_the_new_file(self):
        self.queue_directory()
        real, calls = os.fdopen, []

        def scan_first(descriptor, mode):
            handle = real(descriptor, mode)
            if not calls:
                calls.append(1)
                for path in emulator_run.queue_path().iterdir():
                    path.unlink()
            return handle

        with mock.patch.object(emulator_run.os, "fdopen", scan_first):
            ticket = self.ticket()
        self.assertEqual(self.queued(), [ticket.path.name])
        self.assertEqual(emulator_run.reserved_slots(None, False), {0, 1, 2})

    def test_front_option_reaches_the_slot_search(self):
        self.lock_directory()
        for extra, expected in (((), False), (("--front",), True)):
            seen = []

            def fake(wait, only=None, front=False):
                seen.append((wait, only, front))
                return None, None

            with mock.patch.object(sys, "argv", self.base_argv(*extra, "--wait-lock", "7", "--slot", "2")), \
                    mock.patch.object(emulator_run, "acquire_slot", fake), \
                    mock.patch("sys.stderr", io.StringIO()):
                self.assertEqual(emulator_run.main(), 1)
            self.assertEqual(seen, [(7, 2, expected)])

    def test_configure_profile_3d_options(self):
        profile = Path(self.temporary.name) / "profile"
        config = profile / emulator_run.AZAHAR_CONFIG / "qt-config.ini"
        config.parent.mkdir(parents=True, exist_ok=True)
        config.write_text("[Layout]\nfactor_3d=25\nrender_3d=0\n[Renderer]\nresolution_factor=2\n", encoding="utf-8")
        emulator_run.configure_profile(profile, "jit")
        text = config.read_text(encoding="utf-8")
        self.assertIn("factor_3d=25\n", text)
        self.assertIn("render_3d=0\n", text)
        emulator_run.configure_profile(profile, "jit", factor_3d=100, render_3d=2)
        updated = config.read_text(encoding="utf-8")
        self.assertIn("[Layout]\nfactor_3d=100\n", updated)
        self.assertIn("factor_3d\\default=false\n", updated)
        self.assertIn("render_3d=2\n", updated)
        self.assertIn("render_3d\\default=false\n", updated)


def socket_free_port():
    import socket
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("", 0))
        return probe.getsockname()[1]


if __name__ == "__main__":
    unittest.main()
