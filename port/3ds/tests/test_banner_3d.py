#!/usr/bin/env python3
"""Unit tests for the pure-Python 3D rotating double-sided 3DS banner builder."""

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


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


banner_3d = _load("banner_3d", ROOT / "port" / "3ds" / "tools" / "banner_3d.py")
title_art = _load("title_art", ROOT / "port" / "3ds" / "tools" / "title-art.py")


def _rel(buf, off):
    val = struct.unpack_from("<i", buf, off)[0]
    return (off + val) if val else 0


def _rstr(buf, off):
    if not off:
        return ""
    return buf[off:buf.index(b"\x00", off)].decode("ascii")


def _parse_dict(buf, off):
    sig, size, count = struct.unpack_from("<4sII", buf, off)
    if sig != b"DICT":
        raise AssertionError(f"expected DICT at {off:#x}, got {sig!r}")
    nodes = []
    entries = []
    for i in range(count + 1):
        eoff = off + 12 + i * 16
        refbit, left, right = struct.unpack_from("<iHH", buf, eoff)
        name = _rstr(buf, _rel(buf, eoff + 8)) if i > 0 else None
        data_off = _rel(buf, eoff + 12) if i > 0 else 0
        nodes.append((refbit, left, right, name))
        if i > 0:
            entries.append((name, data_off))
    return size, nodes, entries


def _write_test_wav(path, channels=2, rate=22050, frames=512):
    with wave.open(str(path), "wb") as handle:
        handle.setnchannels(channels)
        handle.setsampwidth(2)
        handle.setframerate(rate)
        samples = []
        for i in range(frames):
            val = int(12000 * math.sin(2.0 * math.pi * 440.0 * i / rate))
            samples.append(val)
            if channels == 2:
                samples.append(-val // 2)
        handle.writeframes(struct.pack(f"<{len(samples)}h", *samples))


class Banner3DTests(unittest.TestCase):
    """Verify 3D plaque geometry, CGFX binary invariants, LZ11, CWAV, and alpha modes."""

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="banner-3d-")
        self.addCleanup(self.temporary.cleanup)
        self.tmp = Path(self.temporary.name)

    def _unpack_cbmd(self, cbmd_bytes):
        self.assertTrue(cbmd_bytes.startswith(b"CBMD"))
        cgfx_off = struct.unpack_from("<I", cbmd_bytes, 0x08)[0]
        cwav_off = struct.unpack_from("<I", cbmd_bytes, 0x84)[0]
        self.assertEqual(cgfx_off, 0x88)
        self.assertEqual(cwav_off % 16, 0)
        self.assertGreater(cwav_off, cgfx_off)
        cgfx = banner_3d.decompress_lz11(cbmd_bytes[cgfx_off:cwav_off])
        cwav = cbmd_bytes[cwav_off:]
        self.assertTrue(cgfx.startswith(b"CGFX"))
        self.assertTrue(cwav.startswith(b"CWAV"))
        return cgfx, cwav

    def _assert_cgfx_hardware_invariants(self, cgfx, expected_face_fmt):
        self.assertLessEqual(len(cgfx), banner_3d.MAX_CGFX_BYTES)
        magic, bom, hdr_size, rev, file_size, nblk = struct.unpack_from("<4sHHIII", cgfx, 0)
        self.assertEqual((magic, bom, hdr_size, rev, file_size, nblk),
                         (b"CGFX", 0xFEFF, 0x14, 0x05000000, len(cgfx), 2))

        data_sig, data_size = struct.unpack_from("<4sI", cgfx, 0x14)
        self.assertEqual(data_sig, b"DATA")
        imag_off = 0x14 + data_size
        imag_sig, imag_size = struct.unpack_from("<4sI", cgfx, imag_off)
        self.assertEqual(imag_sig, b"IMAG")
        self.assertEqual(imag_off + imag_size, len(cgfx))
        # IMAG payload must start on a 128-byte boundary from file start.
        self.assertEqual((imag_off + 8) % 128, 0)

        # Verify Models and Textures Patricia DICT lookups.
        _, model_nodes, model_entries = _parse_dict(cgfx, _rel(cgfx, 0x20))
        self.assertEqual([k for k, _ in model_entries], ["COMMON"])
        self.assertEqual(banner_3d.lookup_patricia(model_nodes, "COMMON"), 1)

        _, tex_nodes, tex_entries = _parse_dict(cgfx, _rel(cgfx, 0x28))
        self.assertEqual([k for k, _ in tex_entries], ["COMMON1", "COMMON2"])
        for name in ("COMMON1", "COMMON2"):
            self.assertGreater(banner_3d.lookup_patricia(tex_nodes, name), 0)

        # Every TXOB pixel blob must be strictly 128-byte aligned from offset 0.
        tex_map = dict(tex_entries)
        for name, toff in tex_map.items():
            hwfmt = struct.unpack_from("<I", cgfx, toff + 0x34)[0]
            data_off = _rel(cgfx, toff + 0x48)
            self.assertEqual(data_off % 128, 0, f"TXOB {name} pixel data not 128-byte aligned")
            if name == "COMMON1":
                self.assertEqual(hwfmt, expected_face_fmt)
            else:
                self.assertEqual(hwfmt, banner_3d.TEX_FORMAT_RGB8)

        # Verify CMDL skeleton disables billboarding so HOME Menu spins the 3D banner.
        cmdl_off = dict(model_entries)["COMMON"]
        skel_off = _rel(cgfx, cmdl_off + 0xE0)
        _, bone_nodes, bone_entries = _parse_dict(cgfx, _rel(cgfx, skel_off + 0x1C))
        self.assertEqual([k for k, _ in bone_entries], ["banner"])
        self.assertEqual(banner_3d.lookup_patricia(bone_nodes, "banner"), 1)
        bone_off = bone_entries[0][1]
        bone_flags = struct.unpack_from("<I", cgfx, bone_off + 4)[0]
        billboard_mode = struct.unpack_from("<I", cgfx, bone_off + 0xD4)[0]
        self.assertEqual(bone_flags, 0x19F)
        self.assertEqual(billboard_mode, 0)

        # Verify both MTOBs leave the ReferenceTexture runtime linker slot zeroed on disk.
        _, mat_nodes, mat_entries = _parse_dict(cgfx, _rel(cgfx, cmdl_off + 0xC0))
        self.assertEqual([k for k, _ in mat_entries], ["mt_faces", "mt_rim"])
        for mname, moff in mat_entries:
            self.assertGreater(banner_3d.lookup_patricia(mat_nodes, mname), 0)
            reftxob_ptr_slot = struct.unpack_from("<I", cgfx, moff + 0x340)[0]
            self.assertEqual(reftxob_ptr_slot, 0)

        return cmdl_off

    def test_committed_banner_bnr_matches_generator_and_hardware_invariants(self):
        out_bnr = self.tmp / "banner.bnr"
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = banner_3d.main([
                "--image", str(PACKAGING_DIR / "banner.png"),
                "--audio", str(PACKAGING_DIR / "banner.wav"),
                "--out", str(out_bnr),
            ])
        self.assertEqual((code, err.getvalue()), (0, ""))
        self.assertIn("CBMD", out.getvalue())

        generated = out_bnr.read_bytes()
        committed = (PACKAGING_DIR / "banner.bnr").read_bytes()
        self.assertEqual(generated, committed, "committed banner.bnr is out of sync with banner_3d.py")

        cgfx, cwav = self._unpack_cbmd(committed)
        self._assert_cgfx_hardware_invariants(cgfx, banner_3d.TEX_FORMAT_RGB8)

        # Verify CWAV stereo sample rate and channel count match banner.wav.
        with wave.open(str(PACKAGING_DIR / "banner.wav"), "rb") as handle:
            expected_rate = handle.getframerate()
            expected_frames = handle.getnframes()
        enc, loop, _, rate, _, loop_end, _, ch_cnt = struct.unpack_from("<BBHIIIII", cwav, 0x48)
        self.assertEqual((enc, loop, rate, loop_end, ch_cnt), (1, 0, expected_rate, expected_frames, 2))

    def test_plaque_front_and_back_unmirrored_uvs_and_outward_normals(self):
        faces_mesh, rim_mesh = banner_3d.build_plaque_meshes(10.0)
        fverts = faces_mesh["vertices"]
        findices = faces_mesh["indices"]
        self.assertGreater(len(findices), 0)
        self.assertEqual(len(findices) % 3, 0)

        front_tris = 0
        back_tris = 0
        for i in range(0, len(findices), 3):
            v0, v1, v2 = fverts[findices[i]], fverts[findices[i + 1]], fverts[findices[i + 2]]
            ax, ay, az = v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]
            bx, by, bz = v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]
            nz = ax * by - ay * bx
            if v0[2] > 0.0:
                self.assertGreater(nz, 0.0, "front face triangle must have +Z CCW winding")
                front_tris += 1
            else:
                self.assertLess(nz, 0.0, "back face triangle must have -Z CCW winding")
                back_tris += 1
        self.assertEqual(front_tris, back_tris)
        self.assertGreaterEqual(front_tris, 24)

        # Verify un-mirrored UVs: front +X has u~1 while back +X (viewer-left) has u~0.
        front_right = max((v for v in fverts if v[2] > 0.0), key=lambda v: v[0])
        front_left = min((v for v in fverts if v[2] > 0.0), key=lambda v: v[0])
        back_right = max((v for v in fverts if v[2] < 0.0), key=lambda v: v[0])
        back_left = min((v for v in fverts if v[2] < 0.0), key=lambda v: v[0])
        self.assertAlmostEqual(front_left[3], 0.0, delta=0.05)
        self.assertAlmostEqual(front_right[3], 1.0, delta=0.05)
        self.assertAlmostEqual(back_right[3], 0.0, delta=0.05)
        self.assertAlmostEqual(back_left[3], 1.0, delta=0.05)

        # Verify top maps to v~1 and bottom maps to v~0 on both faces.
        for sign in (1.0, -1.0):
            side = [v for v in fverts if (v[2] > 0.0) == (sign > 0.0)]
            top_v = max(side, key=lambda v: v[1])
            bot_v = min(side, key=lambda v: v[1])
            self.assertAlmostEqual(top_v[4], 1.0, delta=0.05)
            self.assertAlmostEqual(bot_v[4], 0.0, delta=0.05)

        # Verify rim triangles face radially outward and span full plaque depth.
        rverts = rim_mesh["vertices"]
        rindices = rim_mesh["indices"]
        zs = [v[2] for v in rverts]
        self.assertAlmostEqual(max(zs) - min(zs), banner_3d.PLAQUE_HALF_DEPTH * 2.0, places=4)
        for i in range(0, len(rindices), 3):
            v0, v1, v2 = rverts[rindices[i]], rverts[rindices[i + 1]], rverts[rindices[i + 2]]
            e1 = (v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2])
            e2 = (v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2])
            nx = e1[1] * e2[2] - e1[2] * e2[1]
            ny = e1[2] * e2[0] - e1[0] * e2[2]
            cx = (v0[0] + v1[0] + v2[0]) / 3.0
            cy = (v0[1] + v1[1] + v2[1]) / 3.0
            self.assertGreater(nx * cx + ny * cy, 0.0, "rim triangle normal must point outward")

    def test_opaque_custom_banner_and_mono_wav_produce_valid_rgb8_cbmd(self):
        # Fully opaque 128x64 image tests both auto-scaling and sharp rectangular RGB8 plaque.
        w, h = 128, 64
        pixels = bytearray(w * h * 4)
        for y in range(h):
            for x in range(w):
                off = (y * w + x) * 4
                pixels[off] = (x * 2) & 255
                pixels[off + 1] = (y * 4) & 255
                pixels[off + 2] = 180
                pixels[off + 3] = 255
        png_path = self.tmp / "opaque.png"
        wav_path = self.tmp / "mono.wav"
        bnr_path = self.tmp / "opaque.bnr"
        title_art.write_png(png_path, w, h, pixels)
        _write_test_wav(wav_path, channels=1, rate=22050, frames=400)

        banner_3d.generate_banner(png_path, wav_path, bnr_path)
        cgfx, cwav = self._unpack_cbmd(bnr_path.read_bytes())
        self._assert_cgfx_hardware_invariants(cgfx, banner_3d.TEX_FORMAT_RGB8)
        ch_cnt = struct.unpack_from("<I", cwav, 0x5C)[0]
        self.assertEqual(ch_cnt, 1)

    def test_cutout_transparent_banner_falls_back_to_rgba4(self):
        # Irregular transparent center hole must select RGBA4 cutout mode.
        w, h = 256, 128
        pixels = bytearray(w * h * 4)
        for y in range(h):
            for x in range(w):
                off = (y * w + x) * 4
                inside_ring = 24 <= math.hypot(x - 128, y - 64) <= 52
                pixels[off] = 240 if inside_ring else 0
                pixels[off + 1] = 120 if inside_ring else 0
                pixels[off + 2] = 60 if inside_ring else 0
                pixels[off + 3] = 255 if inside_ring else 0
        png_path = self.tmp / "cutout.png"
        wav_path = self.tmp / "stereo.wav"
        bnr_path = self.tmp / "cutout.bnr"
        title_art.write_png(png_path, w, h, pixels)
        _write_test_wav(wav_path, channels=2, rate=22050, frames=256)

        banner_3d.generate_banner(png_path, wav_path, bnr_path)
        cgfx, _ = self._unpack_cbmd(bnr_path.read_bytes())
        cmdl_off = self._assert_cgfx_hardware_invariants(cgfx, banner_3d.TEX_FORMAT_RGBA4)
        _, _, mat_entries = _parse_dict(cgfx, _rel(cgfx, cmdl_off + 0xC0))
        faces_mtob = dict(mat_entries)["mt_faces"]
        trans_kind = struct.unpack_from("<I", cgfx, faces_mtob + 0x20)[0]
        self.assertEqual(trans_kind, 1)

    def test_patricia_trie_matches_multi_key_lookups(self):
        names = ["BOX_EDGE", "BOX_FRONT", "BOX_SIDES", "SkeletalAnimation", "MaterialAnimation", "VisibilityAnimation"]
        nodes = banner_3d.build_patricia_nodes(names)
        for idx, name in enumerate(names, start=1):
            self.assertEqual(banner_3d.lookup_patricia(nodes, name), idx)
        self.assertEqual(banner_3d.lookup_patricia(nodes, "NONEXISTENT"), 0)

    def test_lz11_round_trip_on_repetitive_and_random_like_data(self):
        payload = (b"GTASA3DS_BANNER_" * 200) + bytes((i * 73 + 19) & 255 for i in range(4096)) + (b"\x00" * 500)
        compressed = banner_3d.compress_lz11(payload)
        self.assertLess(len(compressed), len(payload))
        self.assertEqual(banner_3d.decompress_lz11(compressed), payload)


if __name__ == "__main__":
    unittest.main()
