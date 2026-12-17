#!/usr/bin/env python3

import contextlib
import importlib.util
import io
import math
from pathlib import Path
import struct
import tempfile
import unittest
import wave

ROOT = Path(__file__).resolve().parents[3]
PACKAGING_DIR = ROOT / "port" / "3ds" / "packaging"


def load(name, path):
    """Load a Python tool module from an explicit file path."""
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


make_art = load("make_packaging_art", ROOT / "port" / "3ds" / "tools" / "make-packaging-art.py")
title_art = load("title_art", ROOT / "port" / "3ds" / "tools" / "title-art.py")


def run_generator(*arguments):
    """Run make-packaging-art.py CLI entry point and capture stdout and stderr."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = make_art.main([str(item) for item in arguments])
    return code, out.getvalue(), err.getvalue()


class PackagingArtTests(unittest.TestCase):
    """Verify generated and packaged 3DS icon, banner, sound, and CBMD assets."""

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="packaging-art-")
        self.addCleanup(self.temporary.cleanup)
        self.out_dir = Path(self.temporary.name)

    def test_cli_generates_valid_assets_and_matches_committed_files(self):
        code, out, err = run_generator("--out-dir", self.out_dir)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("48x48 RGBA", out)
        self.assertIn("256x128 RGBA", out)
        self.assertIn("Hz stereo", out)

        for name in ("icon.png", "banner.png", "banner.wav"):
            generated = self.out_dir / name
            committed = PACKAGING_DIR / name
            self.assertTrue(generated.is_file(), f"missing generated {name}")
            self.assertFalse(Path(str(generated) + ".tmp").exists())
            self.assertEqual(generated.read_bytes(), committed.read_bytes(),
                             f"committed {name} is out of sync with generator")

    def test_only_flag_writes_single_target(self):
        icon_only = self.out_dir / "custom-icon.png"
        code, _, err = run_generator("--out-dir", self.out_dir, "--only", "icon", "--icon", icon_only)
        self.assertEqual((code, err), (0, ""))
        self.assertTrue(icon_only.is_file())
        self.assertFalse((self.out_dir / "banner.png").exists())
        self.assertFalse((self.out_dir / "banner.wav").exists())

    def test_packaged_icon_dimensions_alpha_and_contrast(self):
        width, height, pixels = title_art.read_png(PACKAGING_DIR / "icon.png")
        self.assertEqual((width, height), (48, 48))
        self.assertEqual(len(pixels), 48 * 48 * 4)
        # Outer corner stays transparent for the rounded badge; center is opaque.
        self.assertEqual(pixels[3], 0)
        center = (24 * 48 + 24) * 4
        self.assertEqual(pixels[center + 3], 255)
        lumas = [
            0.299 * pixels[i] + 0.587 * pixels[i + 1] + 0.114 * pixels[i + 2]
            for i in range(0, len(pixels), 4) if pixels[i + 3] > 200
        ]
        self.assertGreater(max(lumas) - min(lumas), 160.0)

    def test_packaged_banner_dimensions_alpha_and_contrast(self):
        width, height, pixels = title_art.read_png(PACKAGING_DIR / "banner.png")
        self.assertEqual((width, height), (256, 128))
        self.assertEqual(len(pixels), 256 * 128 * 4)
        self.assertEqual(pixels[3], 0)
        center = (52 * 256 + 128) * 4
        self.assertEqual(pixels[center + 3], 255)
        lumas = [
            0.299 * pixels[i] + 0.587 * pixels[i + 1] + 0.114 * pixels[i + 2]
            for i in range(0, len(pixels), 4) if pixels[i + 3] > 200
        ]
        self.assertGreater(max(lumas) - min(lumas), 180.0)

    def test_packaged_wav_format_duration_levels_and_zero_endpoints(self):
        wav_path = PACKAGING_DIR / "banner.wav"
        with wave.open(str(wav_path), "rb") as handle:
            channels = handle.getnchannels()
            width = handle.getsampwidth()
            rate = handle.getframerate()
            frames = handle.getnframes()
            samples = struct.unpack(f"<{frames * channels}h", handle.readframes(frames))

        self.assertEqual(channels, 2)
        self.assertEqual(width, 2)
        self.assertIn(rate, (22050, 24000))
        duration = frames / rate
        self.assertGreaterEqual(duration, 2.5)
        self.assertLessEqual(duration, 3.0)

        # Zero endpoints eliminate startup and release clicks on HOME Menu.
        self.assertEqual(samples[:2], (0, 0))
        self.assertEqual(samples[-2:], (0, 0))

        peak = max(abs(value) for value in samples)
        self.assertLess(peak, 32767)
        peak_dbfs = 20.0 * math.log10(peak / 32767.0)
        self.assertAlmostEqual(peak_dbfs, -1.5, delta=0.1)

        rms = math.sqrt(sum((value / 32768.0) ** 2 for value in samples) / len(samples))
        rms_dbfs = 10.0 * math.log10(rms * rms)
        self.assertGreater(rms_dbfs, -20.0)
        self.assertLess(rms_dbfs, -6.0)

    def test_packaged_banner_bnr_is_valid_cbmd(self):
        bnr_path = PACKAGING_DIR / "banner.bnr"
        data = bnr_path.read_bytes()
        self.assertTrue(data.startswith(b"CBMD"))
        self.assertGreater(len(data), 100000)
        cgfx_off = struct.unpack_from("<I", data, 0x08)[0]
        cwav_off = struct.unpack_from("<I", data, 0x84)[0]
        self.assertEqual(cgfx_off, 0x88)
        self.assertEqual(cwav_off % 16, 0)
        self.assertEqual(data[cwav_off:cwav_off + 4], b"CWAV")


if __name__ == "__main__":
    unittest.main()
