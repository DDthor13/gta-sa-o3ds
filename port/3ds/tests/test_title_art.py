#!/usr/bin/env python3

import contextlib
import importlib.util
import io
from pathlib import Path
import struct
import tempfile
import unittest
import wave
import zlib

ROOT = Path(__file__).resolve().parents[3]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


title_art = load("title_art", ROOT / "port" / "3ds" / "tools" / "title-art.py")


def chunk(kind, contents):
    checksum = zlib.crc32(kind + contents) & 0xFFFFFFFF
    return struct.pack(">I", len(contents)) + kind + contents + struct.pack(">I", checksum)


def paeth(left, above, upper_left):
    estimate = left + above - upper_left
    distances = (abs(estimate - left), abs(estimate - above), abs(estimate - upper_left))
    if distances[0] <= distances[1] and distances[0] <= distances[2]:
        return left
    if distances[1] <= distances[2]:
        return above
    return upper_left


def write_picture(path, width, height, pixels, colour_type=6, filters=None, split_idat=False):
    channels = 3 if colour_type == 2 else 4
    filters = [0] * height if filters is None else filters
    raw = bytearray()
    previous = bytes(width * channels)
    for y in range(height):
        row = bytearray()
        for x in range(width):
            source = (y * width + x) * 4
            row.extend(pixels[source:source + channels])
        filter_number = filters[y]
        filtered = bytearray()
        for index, value in enumerate(row):
            left = row[index - channels] if index >= channels else 0
            above = previous[index]
            upper_left = previous[index - channels] if index >= channels else 0
            if filter_number == 0:
                predictor = 0
            elif filter_number == 1:
                predictor = left
            elif filter_number == 2:
                predictor = above
            elif filter_number == 3:
                predictor = (left + above) // 2
            elif filter_number == 4:
                predictor = paeth(left, above, upper_left)
            else:
                predictor = 0
            filtered.append((value - predictor) & 255)
        raw.append(filter_number)
        raw.extend(filtered)
        previous = row
    compressed = zlib.compress(bytes(raw))
    if split_idat:
        cut = (len(compressed) + 2) // 3
        parts = (compressed[:cut], compressed[cut:2 * cut], compressed[2 * cut:])
    else:
        parts = (compressed,)
    header = struct.pack(">IIBBBBB", width, height, 8, colour_type, 0, 0, 0)
    data = title_art.SIGNATURE + chunk(b"IHDR", header)
    data += b"".join(chunk(b"IDAT", part) for part in parts)
    data += chunk(b"IEND", b"")
    path.write_bytes(data)
    return path


def run_tool(*arguments):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = title_art.main([str(item) for item in arguments])
    return code, out.getvalue(), err.getvalue()


class TitleArtCase(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="title-art-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def picture(self, name, width, height, pixels, **options):
        return write_picture(self.root / name, width, height, pixels, **options)

    def assert_failure(self, source, output, *extra):
        code, out, err = run_tool("icon", source, output, *extra)
        self.assertEqual(code, 1)
        self.assertEqual(out, "")
        self.assertTrue(err.startswith("title-art: "), err)
        self.assertEqual(len(err.splitlines()), 1)
        self.assertFalse(output.exists())
        self.assertFalse(Path(str(output) + ".tmp").exists())


class ReadingTests(TitleArtCase):
    def test_each_filter_reads_back_equal(self):
        width, height = 3, 4
        pixels = bytearray((index * 37 + 11) & 255 for index in range(width * height * 4))
        for filter_number in range(5):
            with self.subTest(filter=filter_number):
                path = self.picture(f"filter-{filter_number}.png", width, height, pixels,
                                    filters=[filter_number] * height)
                self.assertEqual(title_art.read_png(path), (width, height, pixels))

    def test_rgb_gets_opaque_alpha(self):
        pixels = bytearray((1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0, 10, 11, 12, 0))
        path = self.picture("rgb.png", 2, 2, pixels, colour_type=2)
        _, _, decoded = title_art.read_png(path)
        expected = bytearray(pixels)
        expected[3::4] = bytes([255]) * 4
        self.assertEqual(decoded, expected)

    def test_three_idat_chunks_are_joined(self):
        pixels = bytearray(range(2 * 3 * 4))
        path = self.picture("split.png", 2, 3, pixels, split_idat=True)
        self.assertEqual(title_art.read_png(path), (2, 3, pixels))

    def test_write_then_read_preserves_pixels(self):
        pixels = bytearray((index * 19 + 7) & 255 for index in range(3 * 2 * 4))
        path = self.root / "roundtrip.png"
        title_art.write_png(path, 3, 2, pixels)
        self.assertEqual(title_art.read_png(path), (3, 2, pixels))


class CropAndScaleTests(TitleArtCase):
    def test_default_crops(self):
        cases = (
            ("icon", 100, 60, (20, 0, 60, 60)),
            ("icon", 61, 100, (0, 19, 61, 61)),
            ("banner", 300, 300, (0, 75, 300, 150)),
            ("banner", 500, 100, (150, 0, 200, 100)),
        )
        for kind, width, height, expected in cases:
            with self.subTest(kind=kind, width=width, height=height):
                self.assertEqual(title_art.default_crop(kind, width, height), expected)

    def test_shrinking_exact_blocks(self):
        colours = ((255, 0, 0, 255), (0, 255, 0, 255),
                   (0, 0, 255, 255), (255, 255, 255, 255))
        pixels = bytearray()
        for y in range(96):
            for x in range(96):
                pixels.extend(colours[(y // 48) * 2 + x // 48])
        result = title_art.scale(96, 96, pixels, (0, 0, 96, 96), 48, 48)
        expected = bytearray()
        for y in range(48):
            for x in range(48):
                expected.extend(colours[(y // 24) * 2 + x // 24])
        self.assertEqual(result, expected)

    def test_mixed_column_is_mid_grey(self):
        pixels = bytearray()
        for value in (0, 0, 255, 255):
            pixels.extend((value, value, value, 255))
        result = title_art.scale(4, 1, pixels, (0, 0, 4, 1), 3, 1)
        self.assertEqual(result[4:8], bytearray((128, 128, 128, 255)))

    def test_enlarging_repeats_pixels(self):
        pixels = bytearray((255, 0, 0, 255, 0, 255, 0, 255,
                            0, 0, 255, 255, 255, 255, 255, 255))
        result = title_art.scale(2, 2, pixels, (0, 0, 2, 2), 4, 4)
        for y in range(4):
            for x in range(4):
                target = (y * 4 + x) * 4
                source = ((y // 2) * 2 + x // 2) * 4
                self.assertEqual(result[target:target + 4], pixels[source:source + 4])

    def test_uneven_area_average(self):
        pixels = bytearray()
        for _ in range(5):
            for value in (0, 10, 20, 30, 40):
                pixels.extend((value, value, value, 255))
        result = title_art.scale(5, 5, pixels, (0, 0, 5, 5), 2, 2)
        # First: (0 + 10 + 20/2) / 2.5 = 8.
        # Second: (20/2 + 30 + 40) / 2.5 = 32.
        expected = bytearray()
        for _ in range(2):
            for value in (8, 32):
                expected.extend((value, value, value, 255))
        self.assertEqual(result, expected)

    def test_transparent_neighbour_does_not_darken(self):
        pixels = bytearray((255, 0, 0, 255, 0, 0, 0, 0))
        result = title_art.scale(2, 1, pixels, (0, 0, 2, 1), 1, 1)
        self.assertEqual(result, bytearray((255, 0, 0, 128)))


class CommandTests(TitleArtCase):
    def test_packaged_icon_is_pixel_identical(self):
        source = ROOT / "port" / "3ds" / "packaging" / "icon.png"
        output = self.root / "icon.png"
        code, _, err = run_tool("icon", source, output)
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(title_art.read_png(output), title_art.read_png(source))

    def test_invalid_inputs_fail_cleanly(self):
        pixels = bytearray([100] * 16)
        valid = self.picture("valid.png", 2, 2, pixels)
        original = valid.read_bytes()
        variants = {}
        for name, offset, value in (
                ("signature", 0, 0), ("interlaced", 28, 1), ("16-bit", 24, 16),
                ("palette", 25, 3), ("greyscale", 25, 0)):
            data = bytearray(original)
            data[offset] = value
            path = self.root / f"{name}.png"
            path.write_bytes(data)
            variants[name] = path
        truncated = self.root / "truncated.png"
        truncated.write_bytes(original[:20])
        variants["truncated"] = truncated
        variants["filter-5"] = self.picture("filter-5.png", 2, 2, pixels, filters=[5, 5])
        for name, source in variants.items():
            with self.subTest(failure=name):
                self.assert_failure(source, self.root / f"out-{name}.png")

    def test_invalid_crops_fail_cleanly(self):
        source = self.picture("valid.png", 2, 2, bytearray([100] * 16))
        for name, crop in (("outside", "2,0,1,1"), ("empty", "0,0,0,1")):
            with self.subTest(crop=name):
                self.assert_failure(source, self.root / f"out-{name}.png", "--crop", crop)

    def test_icon_and_banner_command_lines(self):
        icon_source = self.picture("square.png", 4, 4, bytearray([80] * 4 * 4 * 4))
        icon_output = self.root / "icon.png"
        code, out, err = run_tool("icon", icon_source, icon_output)
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(title_art.read_png(icon_output)[:2], (48, 48))
        self.assertEqual(out, f"title-art: wrote {icon_output}, 48 x 48, "
                              f"from 0,0,4,4 of {icon_source}\n")
        banner_source = self.picture("wide.png", 4, 2, bytearray([120] * 4 * 2 * 4))
        banner_output = self.root / "banner.png"
        code, out, err = run_tool("banner", banner_source, banner_output)
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(title_art.read_png(banner_output)[:2], (256, 128))
        self.assertEqual(out, f"title-art: wrote {banner_output}, 256 x 128, "
                              f"from 0,0,4,2 of {banner_source}\n")


def write_game(root, tunes, rate=8000, folder="CONFIG", right_rate=None, pack_name="GENRL"):
    """A game folder holding only the loading tune bank."""
    sounds = []
    for left, right in tunes:
        sounds.append((struct.pack(f"<{len(left)}h", *left), rate))
        sounds.append((struct.pack(f"<{len(right)}h", *right), right_rate or rate))
    header = bytearray(title_art.BANK_HEADER_BYTES)
    struct.pack_into("<H", header, 0, len(sounds))
    data = b""
    for index, (samples, sound_rate) in enumerate(sounds):
        struct.pack_into("<iiHh", header, 4 + index * 12, len(data), 0, sound_rate, 200)
        data += samples
    lead = b"\x55" * 100
    (root / "audio" / folder).mkdir(parents=True)
    (root / "audio" / "SFX").mkdir()
    (root / "audio" / "SFX" / pack_name).write_bytes(lead + bytes(header) + data)
    lookup = bytearray((title_art.LOADING_BANK + 1) * 12)
    struct.pack_into("<B3xII", lookup, title_art.LOADING_BANK * 12, 1, len(lead), len(data))
    (root / "audio" / folder / "BankLkup.dat").write_bytes(lookup)
    packs = bytearray(2 * 52)
    packs[0:4] = b"FEET"
    packs[52:52 + len(pack_name)] = pack_name.encode()
    (root / "audio" / folder / "PakFiles.dat").write_bytes(packs)
    return root


def read_wav(path):
    with wave.open(str(path), "rb") as handle:
        frames = handle.getnframes()
        samples = struct.unpack(f"<{frames * 2}h", handle.readframes(frames))
        return handle.getnchannels(), handle.getsampwidth(), handle.getframerate(), samples


class SoundTests(TitleArtCase):
    def tune(self, base, frames):
        return [base + n % 1000 for n in range(frames)], [-(base + n % 1000) for n in range(frames)]

    def assert_sound_failure(self, game, *extra):
        output = self.root / "out.wav"
        code, out, err = run_tool("sound", game, output, *extra)
        self.assertEqual((code, out), (1, ""))
        self.assertTrue(err.startswith("title-art: "), err)
        self.assertEqual(len(err.splitlines()), 1)
        self.assertFalse(output.exists())
        self.assertFalse(Path(str(output) + ".tmp").exists())

    def test_piece_interleaves_the_two_halves(self):
        game = write_game(self.root / "game", [self.tune(1000, 32000), self.tune(5000, 32000)])
        output = self.root / "banner.wav"
        code, out, err = run_tool("sound", game, output, "--seconds", "2")
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(out, f"title-art: wrote {output}, 2.00 s at 8000 Hz stereo, from 0 s of tune 0\n")
        channels, width, rate, samples = read_wav(output)
        self.assertEqual((channels, width, rate, len(samples)), (2, 2, 8000, 32000))
        # before the fade: right is minus left
        self.assertEqual(samples[:4], (1000, -1000, 1001, -1001))
        self.assertEqual(samples[2 * 13999:2 * 13999 + 2], (1999, -1999))

    def test_second_tune_and_start(self):
        game = write_game(self.root / "game", [self.tune(1000, 32000), self.tune(5000, 32000)])
        output = self.root / "banner.wav"
        code, _, err = run_tool("sound", game, output, "--tune", "1", "--start", "0.5", "--seconds", "1")
        self.assertEqual((code, err), (0, ""))
        _, _, _, samples = read_wav(output)
        self.assertEqual(len(samples), 16000)
        self.assertEqual(samples[:2], (5000, -5000))

    def test_end_fades_to_silence(self):
        left = [20000] * 16000
        game = write_game(self.root / "game", [(left, left)])
        output = self.root / "banner.wav"
        self.assertEqual(run_tool("sound", game, output, "--seconds", "1")[0], 0)
        _, _, _, samples = read_wav(output)
        fade = int(title_art.FADE_SECONDS * 8000)
        self.assertEqual(samples[2 * (8000 - fade - 1)], 20000)
        self.assertEqual(samples[-2:], (0, 0))
        tail = samples[2 * (8000 - fade)::2]
        self.assertEqual(list(tail), sorted(tail, reverse=True))
        self.assertEqual(tail[fade // 2], 20000 * (fade - 1 - fade // 2) // fade)

    def test_piece_ends_with_the_tune(self):
        game = write_game(self.root / "game", [self.tune(0, 4000)])
        output = self.root / "banner.wav"
        code, out, _ = run_tool("sound", game, output)
        self.assertEqual(code, 0)
        self.assertIn("0.50 s at 8000 Hz", out)
        self.assertEqual(len(read_wav(output)[3]), 8000)

    def test_folder_names_match_without_case(self):
        game = write_game(self.root / "game", [self.tune(0, 4000)], folder="config", pack_name="genrl")
        self.assertEqual(run_tool("sound", game, self.root / "banner.wav")[0], 0)

    def test_failures_leave_no_file(self):
        game = write_game(self.root / "game", [self.tune(0, 4000)])
        self.assert_sound_failure(game, "--tune", "1")
        self.assert_sound_failure(game, "--tune", "-1")
        self.assert_sound_failure(game, "--start", "0.5")
        self.assert_sound_failure(game, "--seconds", "0")
        self.assert_sound_failure(game, "--crop", "0,0,1,1")
        self.assert_sound_failure(self.root / "absent")
        uneven = write_game(self.root / "uneven", [self.tune(0, 4000)], right_rate=4000)
        self.assert_sound_failure(uneven)
        short = write_game(self.root / "short", [self.tune(0, 4000)])
        pack = short / "audio" / "SFX" / "GENRL"
        pack.write_bytes(pack.read_bytes()[:-10])
        self.assert_sound_failure(short)
        missing = write_game(self.root / "missing", [self.tune(0, 4000)])
        (missing / "audio" / "SFX" / "GENRL").unlink()
        self.assert_sound_failure(missing)


if __name__ == "__main__":
    unittest.main()
