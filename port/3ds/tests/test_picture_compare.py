#!/usr/bin/env python3

import contextlib
import importlib.util
import io
from pathlib import Path
import struct
import sys
import tempfile
import textwrap
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("picture_compare", ROOT / "port" / "3ds" / "tools" / "picture-compare.py")
picture_compare = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(picture_compare)

WIDTH, HEIGHT = 8, 4


def picture(fill, patches=()):
    rows = [bytearray(bytes(fill) * WIDTH) for _ in range(HEIGHT)]
    for x, y, value in patches:
        rows[y][x * 3:x * 3 + 3] = bytes(value)
    return WIDTH, HEIGHT, [bytes(row) for row in rows]


def snap_text(labels, draws=100, list_sum="aa/bb", extra=""):
    lines = []
    for label in labels:
        lines.append(f"[1] test input: snap: {label} clock=12:00 weather=1/1 far=800 want=12:00/1")
        lines.append(f"[2] counters snap: label={label} n=10 frame=1/2 fps=30.0 draws={draws}/9 prims=5 tris=4 verts=3 "
                     f"gx=7/8 skinned=1/2 pos=1,2,3 dist=95 path=0")
        sums = f" listSum={list_sum} listRuns=3/4" if list_sum else ""
        lines.append(f"[3] visibility snap: label={label} considered=5 tested=4 occluded=1 culled=3/4{sums}{extra}")
    return "\n".join(lines) + "\n"


def make_run(root, name, labels, pictures, **text):
    run = Path(root) / name
    (run / "jit").mkdir(parents=True)
    (run / "jit" / "native.log").write_text(snap_text(labels, **text), encoding="utf-8")
    for index, image in enumerate(pictures):
        directory = run / "jit" / "captures" / f"log-{index + 1:02d}"
        directory.mkdir(parents=True)
        picture_compare.write_png(directory / "top.png", image[0], image[1], image[2])
    return run


class PngTests(unittest.TestCase):
    def test_round_trip(self):
        image = picture((10, 20, 30), [(3, 2, (200, 100, 50))])
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "a.png"
            picture_compare.write_png(path, *image)
            self.assertEqual(picture_compare.read_png(path), image)

    def test_filters_are_undone(self):
        # Rows written with the sub, up, average and Paeth filters read back as the pixels
        image = picture((0, 0, 0), [(x, y, (x * 20 + y, y * 30, 255 - x * 7)) for x in range(WIDTH) for y in range(HEIGHT)])
        rows = image[2]
        stride = WIDTH * 3
        raw = b""
        previous = bytes(stride)
        for y, row in enumerate(rows):
            kind = (1, 2, 3, 4)[y]
            out = bytearray()
            for x in range(stride):
                left = row[x - 3] if x >= 3 else 0
                up = previous[x]
                upper_left = previous[x - 3] if x >= 3 else 0
                if kind == 1:
                    predictor = left
                elif kind == 2:
                    predictor = up
                elif kind == 3:
                    predictor = (left + up) // 2
                else:
                    estimate = left + up - upper_left
                    distances = (abs(estimate - left), abs(estimate - up), abs(estimate - upper_left))
                    predictor = (left, up, upper_left)[distances.index(min(distances))]
                out.append((row[x] - predictor) & 255)
            raw += bytes([kind]) + bytes(out)
            previous = row

        def chunk(tag, body):
            return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

        data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "f.png"
            path.write_bytes(data)
            self.assertEqual(picture_compare.read_png(path), image)

    def test_a_file_that_is_not_a_png_is_refused(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "x.png"
            path.write_bytes(b"not a picture")
            with self.assertRaises(picture_compare.CompareError):
                picture_compare.read_png(path)


class DiffTests(unittest.TestCase):
    def test_counts_levels_and_box(self):
        a = picture((100, 100, 100))
        b = picture((100, 100, 100), [(2, 1, (104, 100, 100)), (5, 3, (100, 140, 100)), (4, 2, (100, 100, 130))])
        diff = picture_compare.diff_pictures(a, b)
        self.assertEqual((diff["differ"], diff["over8"], diff["over24"]), (3, 2, 2))
        self.assertEqual(diff["box"], (2, 1, 5, 3))
        self.assertEqual(diff["mask"][1][2], 1)
        self.assertEqual(diff["mask"][0][0], 0)

    def test_side_by_side_is_three_pictures_wide(self):
        a = picture((90, 90, 90))
        b = picture((90, 90, 90), [(1, 1, (255, 0, 0))])
        diff = picture_compare.diff_pictures(a, b)
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "s.png"
            picture_compare.side_by_side(path, a, b, diff)
            width, height, rows = picture_compare.read_png(path)
            self.assertEqual((width, height), (WIDTH * 3, HEIGHT))
            self.assertEqual(rows[1][(WIDTH * 2 + 1) * 3:(WIDTH * 2 + 1) * 3 + 3], b"\xff\x00\x00")
            self.assertEqual(rows[0][(WIDTH * 2) * 3:(WIDTH * 2) * 3 + 3], bytes((30, 30, 30)))


class SnapTests(unittest.TestCase):
    def test_snaps_come_in_order_with_their_lines(self):
        snaps = picture_compare.read_snaps(snap_text(["a.0", "b.0"]))
        self.assertEqual([snap["name"] for snap in snaps], ["a.0", "b.0"])
        self.assertEqual(snaps[0]["counters"]["draws"], "100/9")
        self.assertEqual(snaps[1]["visibility"]["listSum"], "aa/bb")

    def test_a_label_seen_again_is_numbered(self):
        snaps = picture_compare.read_snaps(snap_text(["a.0", "a.0"]))
        self.assertEqual([snap["name"] for snap in snaps], ["a.0", "a.0#2"])

    def test_counter_differences_name_the_keys(self):
        a = picture_compare.read_snaps(snap_text(["x"], draws=100))[0]
        b = picture_compare.read_snaps(snap_text(["x"], draws=101, extra=" far=1/2/3"))[0]
        found = picture_compare.counter_differences(a, b)
        self.assertIn("draws 100/9>101/9", found)
        self.assertIn("far ->1/2/3", found)

    def test_list_state(self):
        same = picture_compare.read_snaps(snap_text(["x"]))[0]
        other = picture_compare.read_snaps(snap_text(["x"], list_sum="cc/dd"))[0]
        none = picture_compare.read_snaps(snap_text(["x"], list_sum=""))[0]
        self.assertEqual(picture_compare.list_state(same, same), ("equal", []))
        self.assertEqual(picture_compare.list_state(same, other)[0], "differ")
        self.assertEqual(picture_compare.list_state(same, none)[0], "n/a")


class CompareTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_equal_runs(self):
        one = picture((50, 60, 70))
        a = make_run(self.root, "a", ["p.0", "q.0"], [one, one])
        b = make_run(self.root, "b", ["p.0", "q.0"], [one, one])
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertTrue(all(picture_compare.snap_equal(entry) for entry in results))
        self.assertEqual(picture_compare.status_of(results), 0)
        self.assertEqual(list(self.root.glob("diff-*.png")), [])

    def test_a_picture_that_differs_is_reported_and_drawn(self):
        one = picture((50, 60, 70))
        two = picture((50, 60, 70), [(6, 2, (255, 255, 255))])
        a = make_run(self.root, "a", ["p.0", "q.0"], [one, one])
        b = make_run(self.root, "b", ["p.0", "q.0"], [one, two])
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertTrue(results[0]["top"]["identical"])
        self.assertEqual(results[1]["top"]["differ"], 1)
        self.assertEqual(results[1]["top"]["box"], (6, 2, 6, 2))
        self.assertEqual(Path(results[1]["picture"]).name, "diff-q.0.png")
        self.assertTrue(Path(results[1]["picture"]).exists())
        self.assertEqual(picture_compare.status_of(results), 1)
        text = "\n".join(picture_compare.format_report(results))
        self.assertIn("1 px differ (1 over 8, 1 over 24), box (6,2)-(6,2)", text)
        self.assertIn("2 snaps: 1 equal in all three, 1 with identical top screens", text)

    def test_counters_that_differ_make_the_snap_unequal(self):
        one = picture((50, 60, 70))
        a = make_run(self.root, "a", ["p.0"], [one])
        b = make_run(self.root, "b", ["p.0"], [one], draws=120)
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertEqual(results[0]["counters"], "differ")
        self.assertTrue(results[0]["top"]["identical"])
        self.assertEqual(picture_compare.status_of(results), 1)

    def test_a_snap_one_side_lacks_is_missing(self):
        one = picture((50, 60, 70))
        a = make_run(self.root, "a", ["p.0", "q.0"], [one, one])
        b = make_run(self.root, "b", ["p.0"], [one])
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertEqual(results[1]["missing"], "B")
        self.assertEqual(picture_compare.status_of(results), 2)

    def test_a_snap_without_a_counters_line_is_missing(self):
        one = picture((50, 60, 70))
        a = make_run(self.root, "a", ["p.0", "q.0"], [one, one])
        b = make_run(self.root, "b", ["p.0", "q.0"], [one, one])
        log = b / "jit" / "native.log"
        log.write_text("\n".join(line for line in log.read_text().splitlines()
                                 if "snap: label=q.0" not in line) + "\n")
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertEqual(results[1]["missing"], "counters in B")
        self.assertEqual(picture_compare.status_of(results), 2)
        self.assertIn("counters in B", "\n".join(picture_compare.format_report(results)))

    def test_a_capture_that_was_not_taken_is_missing(self):
        one = picture((50, 60, 70))
        a = make_run(self.root, "a", ["p.0", "q.0"], [one, one])
        b = make_run(self.root, "b", ["p.0", "q.0"], [one])
        results = picture_compare.compare_runs(a, b, self.root)
        self.assertEqual(results[1]["missing"], "capture")


class RunTests(unittest.TestCase):
    def test_last_snap_of_a_script(self):
        with tempfile.TemporaryDirectory() as root:
            script = Path(root) / "s.input"
            script.write_text("0 -\n10 snap -\n20 snap a.0   # first\n30 look 90\n40 snap b.90\n50 look 0\n")
            self.assertEqual(picture_compare.script_last_snap(script), "b.90")
            script.write_text("0 -\n10 snap -\n")
            with self.assertRaises(picture_compare.CompareError):
                picture_compare.script_last_snap(script)

    def test_default_script_ends_in_a_labelled_snap(self):
        self.assertEqual(picture_compare.script_last_snap(picture_compare.DEFAULT_SCRIPT), "ls-down.0")

    def test_runner_command(self):
        options = picture_compare.parse_args(["--a", "/b/one", "--b", "/b/two.3dsx", "--output", "/o",
                                              "--profile", "/p", "--hold", "500"])
        command = picture_compare.runner_command(options, "A", options.a, ["grass-kept="], Path("/o/a"), "x.0")
        self.assertIn("--repeatable", command)
        self.assertEqual(command[command.index("--hold") + 1], "500.0")
        # Snap line follows the counters line in runner wait pattern
        self.assertEqual(command[command.index("--hold-until") + 1], r"test input: snap: x\.0 ")
        self.assertEqual(command[command.index("--elf") + 1], "/b/one/gtasa-3ds-link.elf")
        self.assertEqual(command[command.index("--sd-file") + 1], "grass-kept=")
        self.assertEqual(command[-1], "/b/one/gtasa-3ds-link.3dsx")
        other = picture_compare.runner_command(options, "B", options.b, [], Path("/o/b"), "x.0")
        self.assertEqual(other[other.index("--elf") + 1], "/b/two.elf")
        self.assertEqual(other[-1], "/b/two.3dsx")

    def test_a_side_needs_a_build_or_a_run(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                picture_compare.parse_args(["--a", "/b/one", "--output", "/o"])

    def test_main_runs_both_sides_and_reports(self):
        # A stub runner writes the files the real one does
        with tempfile.TemporaryDirectory() as root:
            root = Path(root)
            stub = root / "stub.py"
            stub.write_text(textwrap.dedent('''
                import sys
                from pathlib import Path
                sys.path.insert(0, %r)
                import importlib.util
                spec = importlib.util.spec_from_file_location("pc", %r)
                pc = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(pc)
                args = sys.argv
                out = Path(args[args.index("--output") + 1])
                (out / "jit" / "captures" / "log-01").mkdir(parents=True)
                side_b = out.name == "b"
                width, height = 8, 4
                rows = [bytes((50, 60, 70)) * width for _ in range(height)]
                if side_b and "--sd-file" in args:
                    rows[1] = bytes((50, 60, 70)) * 2 + bytes((255, 0, 0)) + bytes((50, 60, 70)) * 5
                pc.write_png(out / "jit" / "captures" / "log-01" / "top.png", width, height, rows)
                (out / "jit" / "native.log").write_text(%r)
                print("slot 1: stub")
            ''') % (str(ROOT), str(ROOT / "port" / "3ds" / "tools" / "picture-compare.py"), snap_text(["ls-down.0"])))
            with contextlib.redirect_stdout(io.StringIO()):
                same = picture_compare.main(["--a", str(root / "x"), "--b", str(root / "y"),
                                             "--output", str(root / "o1"), "--runner", str(stub)])
            self.assertEqual(same, 0)
            differ = io.StringIO()
            with contextlib.redirect_stdout(differ):
                status = picture_compare.main(["--a", str(root / "x"), "--b", str(root / "x"), "--b-sd", "grass-kept=",
                                               "--output", str(root / "o2"), "--runner", str(stub)])
            self.assertEqual(status, 1)
            self.assertIn("1 px differ", differ.getvalue())
            self.assertTrue((root / "o2" / "diff-ls-down.0.png").exists())
            self.assertTrue((root / "o2" / "report.json").exists())
            self.assertIn("slot after", differ.getvalue())


if __name__ == "__main__":
    unittest.main()
