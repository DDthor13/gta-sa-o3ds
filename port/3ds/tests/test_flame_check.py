#!/usr/bin/env python3

import contextlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("flame_check", ROOT / "port" / "3ds" / "tools" / "flame-check.py")
flame_check = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(flame_check)

WIDTH, HEIGHT = 40, 24
NIGHT, FLAME = (70, 60, 40), (250, 120, 20)


# Night picture with a filled box of one colour
def picture(box=(0, 0, 0, 0), color=FLAME):
    left, top, right, bottom = box
    return WIDTH, HEIGHT, [b"".join(bytes(color if left <= x < right and top <= y < bottom else NIGHT)
                                    for x in range(WIDTH)) for y in range(HEIGHT)]


class FlameCheckTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def make_run(self, pictures):
        jit = self.root / "run" / "jit"
        jit.mkdir(parents=True)
        (jit / "native.log").write_text("".join(
            f"[1] test input: snap: {label} clock=23:00 weather=1/1\n" for label in pictures))
        for number, content in enumerate(pictures.values(), 1):
            if content is None:
                continue
            capture = jit / "captures" / f"log-{number:02d}"
            capture.mkdir(parents=True)
            flame_check.picture_compare.write_png(capture / "top.png", *content)
        return str(self.root / "run")

    def run_tool(self, *arguments):
        output, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            status = flame_check.main(list(arguments))
        return status, output.getvalue(), errors.getvalue()

    def test_flame_colours(self):
        for color in ((250, 120, 20), (255, 220, 40), (190, 90, 30)):
            self.assertTrue(flame_check.is_flame(*color), color)
        # Smoke, dusk sky, foliage, pure red HUD bar, white, dark ground
        for color in ((120, 110, 100), (180, 140, 95), (60, 120, 40), (200, 20, 20), (255, 255, 255), (70, 60, 40)):
            self.assertFalse(flame_check.is_flame(*color), color)

    def test_share_ignores_hud_corner(self):
        self.assertEqual(flame_check.flame_share(picture()), 0.0)
        self.assertEqual(flame_check.flame_share(picture((32, 0, 40, 6))), 0.0)
        self.assertAlmostEqual(flame_check.flame_share(picture((0, 0, 40, 24))), 100.0)

    def test_run_with_flames_passes(self):
        run = self.make_run({"hall": picture((0, 10, 20, 20)), "hall3d": picture((5, 10, 20, 20))})
        status, output, _ = self.run_tool(run)
        self.assertEqual(status, 0)
        self.assertEqual(output.count("ok"), 2)

    def test_absent_flames_fail(self):
        run = self.make_run({"hall": picture((0, 10, 20, 20)), "hall3d": picture((5, 10, 7, 11))})
        status, output, _ = self.run_tool(run)
        self.assertEqual(status, 1)
        self.assertIn("FAIL hall3d", output)

    def test_named_snaps_and_guard(self):
        run = self.make_run({"before": picture(), "hall": picture((0, 10, 20, 20))})
        self.assertEqual(self.run_tool("--snap", "hall", "--none", "before", run)[0], 0)
        self.assertEqual(self.run_tool("--none", "hall", run)[0], 1)

    def test_shown_snap_never_fails(self):
        run = self.make_run({"entry": picture((5, 10, 7, 11)), "hall": picture((0, 10, 20, 20))})
        status, output, _ = self.run_tool("--show", "entry", run)
        self.assertEqual(status, 0)
        self.assertIn("show entry: 0.22% flame pixels, not checked", output)
        self.assertIn("ok   hall", output)
        self.assertEqual(self.run_tool("--snap", "hall", "--show", "entry", run)[0], 0)
        self.assertEqual(self.run_tool("--snap", "entry", run)[0], 1)
        self.assertEqual(self.run_tool("--show", "attic", run)[0], 2)

    def test_missing_snap_or_picture(self):
        run = self.make_run({"hall": picture((0, 10, 20, 20)), "lost": None})
        self.assertEqual(self.run_tool("--snap", "attic", run)[0], 2)
        self.assertEqual(self.run_tool("--snap", "lost", run)[0], 2)

    def test_picture_file(self):
        path = self.root / "top.png"
        flame_check.picture_compare.write_png(path, *picture())
        self.assertEqual(self.run_tool(str(path))[0], 1)


if __name__ == "__main__":
    unittest.main()
