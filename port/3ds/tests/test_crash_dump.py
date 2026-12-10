#!/usr/bin/env python3

import contextlib
import importlib.util
import io
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


crash_dump = load("crash_dump", ROOT / "port" / "3ds" / "tools" / "crash-dump.py")
console_tests = load("console_deploy_tests", ROOT / "port" / "3ds" / "tests" / "test_console_deploy.py")
DUMP_FOLDER = "/luma/dumps/arm11"
TITLE = 0x000400000F8A5A00


def sample_dump(registers=None, stack=b"", code=b"", process=b"gtasa", title=TITLE, cpsr=0):
    values = list(range(23)) if registers is None else list(registers)
    values[13] = 0x2000
    values[14] = 0x1004
    values[15] = 0x1010
    values[16] = cpsr
    register_bytes = struct.pack("<23I", *values)
    additional = process[:8].ljust(8, b"\0") + struct.pack("<Q", title)
    total = 40 + len(register_bytes) + len(code) + len(stack) + len(additional)
    header = struct.pack("<10I", *crash_dump.MAGIC, 0x00010003, 11, 3, total,
                         len(register_bytes), len(code), len(stack), len(additional))
    return header + register_bytes + code + stack + additional


def short_additional_dump():
    data = bytearray(sample_dump(stack=struct.pack("<1018I", *range(1018)), code=bytes(range(96)),
                                 process=b"ptm", title=0x0004013000002202))
    struct.pack_into("<I", data, 12, 0x0005000B)
    struct.pack_into("<I", data, 16, 2)
    struct.pack_into("<I", data, 36, 1040)
    return bytes(data)


def tiny_elf(words, address=0x1000):
    names = b"\0.text\0.shstrtab\0"
    code = struct.pack(f"<{len(words)}I", *words)
    code_at = 52
    names_at = code_at + len(code)
    section_at = (names_at + len(names) + 3) & ~3
    header = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01" + bytes(9),
                         2, 40, 1, 0, 0, section_at, 0, 52, 0, 0, 40, 3, 2)
    empty = (0,) * 10
    text = (1, 1, 6, address, code_at, len(code), 0, 0, 4, 0)
    strings = (7, 3, 0, 0, names_at, len(names), 0, 0, 1, 0)
    sections = b"".join(struct.pack("<10I", *item) for item in (empty, text, strings))
    return header + code + names + bytes(section_at - names_at - len(names)) + sections


def run_decoder(*arguments):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = crash_dump.main([str(item) for item in arguments])
    return code, out.getvalue(), err.getvalue()


class DumpCase(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="crash-dump-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def dump_file(self, data=None, name="sample.dmp"):
        path = self.root / name
        path.write_bytes(sample_dump() if data is None else data)
        return path

    def elf_file(self, words):
        path = self.root / "sample.elf"
        path.write_bytes(tiny_elf(words))
        return path


class DecodeTests(DumpCase):
    def test_data_abort_write_registers_and_process(self):
        registers = list(range(23))
        registers[17] = 1 << 11
        registers[19] = 0x1DE
        path = self.dump_file(sample_dump(registers, process=b"gtasa3ds"))
        decoded = crash_dump.decode(path.read_bytes())
        self.assertEqual(decoded["version"], (1, 3))
        self.assertEqual((decoded["processor"], decoded["core"], decoded["kind"]), (11, 0, 3))
        self.assertEqual((decoded["process"], decoded["title"]), ("gtasa3ds", TITLE))
        self.assertEqual(decoded["registers"][17:20], [1 << 11, 18, 0x1DE])
        code, out, err = run_decoder(path)
        self.assertEqual((code, err), (0, ""))
        self.assertIn(f"== {path} ({path.stat().st_size} bytes) ==", out)
        self.assertIn("exception data abort", out)
        self.assertIn("process name gtasa3ds", out)
        self.assertIn(f"title id {TITLE:016X}", out)
        self.assertIn("fault address 0x000001DE (write)", out)
        self.assertIn("       r0 00000000       r1 00000001       r2 00000002       r3 00000003\n", out)
        self.assertIn("   dfsr 00000800     ifsr 00000012      far 000001DE", out)

    def test_page_returns_the_whole_page_and_its_verdict(self):
        path = self.dump_file()
        text, ok = crash_dump.page(path, title=TITLE)
        self.assertTrue(ok)
        self.assertIn("exception data abort", text)
        self.assertIn("pc 0x00001010", text)
        text, ok = crash_dump.page(self.root / "missing.dmp")
        self.assertFalse(ok)
        self.assertIn("not a readable dump", text)

    def test_bad_magic_truncation_and_exceeding_sizes_continue(self):
        wrong = bytearray(sample_dump())
        struct.pack_into("<I", wrong, 0, 0)
        truncated = self.dump_file(b"\xde\xad", "truncated.dmp")
        magic = self.dump_file(wrong, "magic.dmp")
        excessive = bytearray(sample_dump())
        struct.pack_into("<I", excessive, 20, len(excessive) + 4)
        struct.pack_into("<I", excessive, 32, 4)
        excessive.extend(b"extra")
        sizes = self.dump_file(excessive, "sizes.dmp")
        good = self.dump_file(name="good.dmp")
        code, out, err = run_decoder(truncated, magic, sizes, good)
        self.assertEqual((code, err), (1, ""))
        failures = [line for line in out.splitlines() if "not a readable dump" in line]
        self.assertEqual(len(failures), 3)
        self.assertIn("short header", failures[0])
        self.assertIn("wrong magic words", failures[1])
        self.assertIn("does not match file size", failures[2])
        self.assertIn(f"== {good}", out)

    def test_title_of_another_process_stops_decoding(self):
        path = self.dump_file()
        code, out, err = run_decoder(path, "--title", "0004000000000000")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("other process: not this title", out)
        self.assertNotIn("     r0", out)
        self.assertNotIn("fault address", out)

    def test_short_additional_area_decodes_present_process_data(self):
        path = self.dump_file(short_additional_dump())
        decoded = crash_dump.decode(path.read_bytes())
        self.assertEqual((decoded["process"], decoded["title"]), ("ptm", 0x0004013000002202))
        self.assertEqual(decoded["additional_declared"], 1040)
        self.assertEqual(len(decoded["additional"]), 16)
        code, out, err = run_decoder(path)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("exception prefetch abort\nadditional area: header says 1040 bytes, 16 present\n", out)

    def test_short_additional_area_of_another_process_stops_decoding(self):
        path = self.dump_file(short_additional_dump())
        code, out, err = run_decoder(path, "--title", f"{TITLE:016X}")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("other process: not this title", out)
        self.assertNotIn("       r0", out)
        self.assertNotIn("fault address", out)

    def test_cut_stack_decodes_whole_words_without_additional_data(self):
        data = sample_dump(stack=struct.pack("<16I", *range(16)))
        stack_at = 40 + 92
        cut_at = stack_at + 30
        path = self.dump_file(data[:cut_at])
        decoded = crash_dump.decode(path.read_bytes())
        self.assertEqual(decoded["cut"], (cut_at, len(data)))
        self.assertEqual(decoded["stack"], data[stack_at:cut_at - 2])
        self.assertEqual(decoded["additional"], b"")
        code, out, err = run_decoder(path)
        self.assertEqual((code, err), (0, ""))
        self.assertIn(f"cut file: {cut_at} of {len(data)} bytes", out)

    def test_cut_inside_register_area_is_refused(self):
        data = sample_dump()
        with self.assertRaisesRegex(ValueError, f"total size {len(data)} does not match file size 60"):
            crash_dump.decode(data[:60])

    def test_complete_dump_has_no_truncation_keys(self):
        decoded = crash_dump.decode(sample_dump())
        self.assertNotIn("additional_declared", decoded)
        self.assertNotIn("cut", decoded)

    def test_text_section_and_likely_return_addresses(self):
        words = [0xEB000000, 0xE1A00000, 0xFA000000, 0xE12FFF30, 0xE1A00000]
        elf = self.elf_file(words)
        address, size, code = crash_dump.text_section(elf)
        self.assertEqual((address, size, code), (0x1000, 20, struct.pack("<5I", *words)))
        stack = struct.pack("<6I", 0x1004, 0x1008, 0x2000, 0x100C, 0x1010, 0x1000)
        found = crash_dump.likely_returns(stack, 0x2000, address, size, code)
        self.assertEqual(found, [(0, 0x1004), (12, 0x100C), (16, 0x1010)])
        dump = self.dump_file(sample_dump(stack=stack))
        with mock.patch.object(crash_dump, "resolve", side_effect=lambda values, *_: [hex(value) for value in values]):
            code, out, _ = run_decoder(dump, "--elf", elf)
        self.assertEqual(code, 0)
        self.assertIn("likely return addresses (not a certain call chain)", out)
        self.assertIn("sp+0x0000 00001004", out)
        self.assertIn("sp+0x000C 0000100C", out)
        self.assertIn("sp+0x0010 00001010", out)
        self.assertNotIn("sp+0x0004", out)
        self.assertNotIn("sp+0x0008", out)

    def test_thumb_state_has_no_return_address_list(self):
        elf = self.elf_file([0xEB000000])
        dump = self.dump_file(sample_dump(stack=struct.pack("<I", 0x1004), cpsr=0x20))
        with mock.patch.object(crash_dump, "resolve", return_value=["0x1010", "0x1004"]):
            code, out, err = run_decoder(dump, "--elf", elf)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("thumb state: return addresses not checked", out)
        self.assertNotIn("likely return addresses", out)
        self.assertNotIn("sp+0x", out)


class ResolveTests(DumpCase):
    def test_addr2line_output_is_parsed_in_address_order(self):
        calls = []

        def fake_run(command, **options):
            calls.append((command, options))
            stdout = ("0x00000004\nfirst\none.c:10\n0x00000008\nsecond\ntwo.c:20\n"
                      "inlined\nthree.c:30\n")
            return subprocess.CompletedProcess(command, 0, stdout=stdout)

        found = crash_dump.resolve([4, 8], "game.elf", "/tools/addr2line", fake_run)
        self.assertEqual(found, ["first | one.c:10", "second | two.c:20 | inlined | three.c:30"])
        self.assertEqual(calls[0][0], ["/tools/addr2line", "-e", "game.elf", "-f", "-C", "-i", "-a", "0x4", "0x8"])
        self.assertEqual(calls[0][1], {"capture_output": True, "text": True})

    def test_missing_program_returns_raw_addresses(self):
        out = io.StringIO()
        with mock.patch.object(crash_dump.shutil, "which", return_value=None), \
                mock.patch.dict(os.environ, {"DEVKITARM": "", "DEVKITPRO": ""}), \
                contextlib.redirect_stdout(out):
            found = crash_dump.resolve([4, 0x1000], "game.elf")
        self.assertEqual(found, ["0x4", "0x1000"])
        self.assertEqual(out.getvalue(), "arm-none-eabi-addr2line not found; showing raw addresses\n")


class CrashDumpsTests(console_tests.DeployCase):
    def setUp(self):
        super().setUp()
        self.console.dirs |= {"/luma", "/luma/dumps", DUMP_FOLDER}
        self.console.files[f"{DUMP_FOLDER}/crash_dump_00000002.dmp"] = bytearray(b"two")
        self.console.files[f"{DUMP_FOLDER}/crash_dump_00000009.dmp"] = bytearray(b"nine!")
        self.console.files[f"{DUMP_FOLDER}/crash_dump_00000010.dmp"] = bytearray(b"ten")

    def assert_read_only(self):
        self.assertEqual(set(self.console.methods()), {"GET"})
        for _, path, _ in self.console.requests:
            self.assertTrue(path == "/:api/tree" or path.startswith(DUMP_FOLDER + "/"), path)

    def test_newest_numbered_dump_is_downloaded(self):
        code, out, err = self.deploy("crash-dumps", "--out", str(self.root))
        self.assertEqual((code, err), (0, ""))
        self.assertEqual((self.root / "dumps" / "crash_dump_00000010.dmp").read_bytes(), b"ten")
        self.assertFalse((self.root / "dumps" / "crash_dump_00000009.dmp").exists())
        self.assertIn("crash_dump_00000002.dmp  3 bytes", out)
        self.assertIn("crash_dump_00000009.dmp  5 bytes", out)
        self.assert_read_only()

    def test_name_selects_one_dump(self):
        code, _, _ = self.deploy("crash-dumps", "--out", str(self.root), "--name", "crash_dump_00000002.dmp")
        self.assertEqual(code, 0)
        self.assertEqual((self.root / "dumps" / "crash_dump_00000002.dmp").read_bytes(), b"two")
        self.assertEqual(self.console.count("GET", DUMP_FOLDER + "/crash_dump"), 1)
        self.assert_read_only()

    def test_all_downloads_every_listed_file(self):
        code, _, _ = self.deploy("crash-dumps", "--out", str(self.root), "--all")
        self.assertEqual(code, 0)
        names = sorted(path.name for path in (self.root / "dumps").iterdir())
        self.assertEqual(names, ["crash_dump_00000002.dmp", "crash_dump_00000009.dmp", "crash_dump_00000010.dmp"])
        self.assertEqual(self.console.count("GET", DUMP_FOLDER + "/crash_dump"), 3)
        self.assert_read_only()

    def test_dry_run_lists_without_downloading(self):
        code, out, err = self.deploy("--dry-run", "crash-dumps", "--out", str(self.root))
        self.assertEqual((code, err), (0, ""))
        self.assertIn("crash_dump_00000010.dmp  3 bytes", out)
        self.assertFalse((self.root / "dumps").exists())
        self.assertEqual(len(self.console.requests), 1)
        self.assertEqual(self.console.requests[0][1], "/:api/tree")

    def test_missing_folder_is_not_an_error(self):
        self.console.dirs.remove(DUMP_FOLDER)
        self.console.files.clear()
        code, out, err = self.deploy("crash-dumps", "--out", str(self.root))
        self.assertEqual((code, err), (0, ""))
        self.assertIn("no dump folder on the card", out)
        self.assertFalse((self.root / "dumps").exists())
        self.assertEqual(len(self.console.requests), 1)


if __name__ == "__main__":
    unittest.main()
