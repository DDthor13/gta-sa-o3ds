#!/usr/bin/env python3

import importlib.util
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("emulator_run", ROOT / "port" / "3ds" / "tools" / "emulator-run.py")
emulator_run = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(emulator_run)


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

    def run_scripted_attempt(self, steps, hold, limit=160):
        profile = Path(self.temporary.name) / "profile"
        sdmc = profile / emulator_run.AZAHAR_DATA / "sdmc" / emulator_run.NATIVE_LOG.parent
        sdmc.mkdir(parents=True)
        (sdmc / "headless.prev.log").write_text("[0] stale line from an earlier run\n", encoding="utf-8")
        (sdmc / "headless.log").write_text("[0] stale current line\n", encoding="utf-8")
        output = Path(self.temporary.name) / "output"
        output.mkdir()
        options = SimpleNamespace(output=output, rom=profile / "game.3dsx", elf=profile / "game.elf", addr2line=None,
                                  marker="test switch: player control", timeout=60, hold=hold, new_game=True)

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

        def launch(*_):
            clock.game = GameLog(sdmc, limit)
            return 4242

        with mock.patch.object(emulator_run, "time", clock), \
                mock.patch.object(emulator_run, "configure_profile"), \
                mock.patch.object(emulator_run, "launch_azahar", launch), \
                mock.patch.object(emulator_run, "azahar_processes", lambda: {4242: "azahar"}), \
                mock.patch.object(emulator_run, "close_emulator"), \
                mock.patch.object(emulator_run, "capture_with_retries"):
            result = emulator_run.run_attempt(options, profile, Path("Azahar.app"), "jit")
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


if __name__ == "__main__":
    unittest.main()
