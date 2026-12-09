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


if __name__ == "__main__":
    unittest.main()
