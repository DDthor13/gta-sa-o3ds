#!/usr/bin/env python3
"""tools/gxt.py's tests: python3 -m unittest discover -s tools -p 'test_gxt.py'

The game's own .gxt files aren't in the repository; with deps/game/text/*.gxt there (a local copy of the game), or
$GTASA_EU_TEXT naming a folder with the European release's french, german and italian .gxt, their round trip is tested
too.
"""
import hashlib
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gxt  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME_TEXT = os.path.join(ROOT, "deps", "game", "text")
PC_10 = {
    "american.gxt": "d6e2566d7b85d1b6f913938bf672c0915dfc5db08d6ec826eecffda2ba21589f",
    "spanish.gxt": "bc38bf9bf8973f49627d3b4d5595d6f523044a5903a7853f5b098d0d94c921de",
    # the European release's (not in the US copy deps/game has: $GTASA_EU_TEXT names a folder with them)
    "french.gxt": "fc9df5d446c1429edf03072ab5c1bd86700525be5e130aad79da2f67997778b8",
    "german.gxt": "1de67ca9fdf82a7907e69c1f6977971cd68e3c30849aa2d53115ca1047eb2e9e",
    "italian.gxt": "a109b0cb3d2c7105428add8d3162cf9366f5724ebc6dbb5beff75bc1809eca7a",
}
TEXT_DIRS = [GAME_TEXT] + ([os.environ["GTASA_EU_TEXT"]] if os.environ.get("GTASA_EU_TEXT") else [])


def game_file(name):
    for folder in TEXT_DIRS:
        if os.path.exists(os.path.join(folder, name)):
            return os.path.join(folder, name)
    return None


def keygen_table():
    """CKeyGen::keyTable (src/Game/Core/KeyGen.cpp): the reflected CRC-32 polynomial's table."""
    table = []
    for n in range(256):
        c = n
        for _ in range(8):
            c = (c >> 1) ^ 0xEDB88320 if c & 1 else c >> 1
        table.append(c)
    return table


def get_uppercase_key(name, table=keygen_table()):
    """CKeyGen::GetUppercaseKey, line for line."""
    crc = 0xFFFFFFFF
    for ch in name:
        crc = table[(crc ^ ord(ch.upper())) & 0xFF] ^ (crc >> 8)
    return crc


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


class KeyHash(unittest.TestCase):
    def test_keygen(self):
        self.assertEqual(keygen_table()[1], 0x77073096)  # keyTable's second entry
        for name in ("CDERROR", "GOODBOY", "M_PASS", "FEH_SNC", "a", "fes_dat"):
            self.assertEqual(gxt.key_hash(name), get_uppercase_key(name))

    def test_case(self):
        self.assertEqual(gxt.key_hash("goodboy"), gxt.key_hash("GOODBOY"))
        self.assertEqual(gxt.key_hash("GOODBOY"), 0xC5AC3009)


class Characters(unittest.TestCase):
    def test_font_table_round_trip(self):
        for ch, code in gxt.TO_GXT.items():
            raw = gxt.encode_text(ch, "test")
            self.assertEqual(raw, bytes([code]))
            if code >= 0x80:
                self.assertEqual(gxt.decode_text(raw), ch)

    def test_languages_letters(self):
        # Spanish, French, German, Italian
        text = "¿Qué? ñÑ áéíóú ü ç àèìòù âêîôû ëï ä ö Ä Ö Ü ß ÀÈÉ"
        self.assertEqual(gxt.decode_text(gxt.encode_text(text, "test")), text)
        self.assertEqual(gxt.encode_text("ñ¿ß", "test"), b"\xae\xaf\x96")

    def test_escapes(self):
        for raw in (b"D:\\SA\\x", b"\xff\x01a", b" both ends ", b"\\x41"):
            text = gxt.decode_text(raw)
            self.assertNotIn("\x00", text)
            self.assertFalse(text.startswith(" ") or text.endswith(" "))
            self.assertEqual(gxt.encode_text(text, "test"), raw)

    def test_bad(self):
        with self.assertRaises(gxt.GxtError):
            gxt.encode_text("€", "test")
        with self.assertRaises(gxt.GxtError):
            gxt.encode_text("a\\qb", "test")
        with self.assertRaises(gxt.GxtError):
            gxt.encode_text("\\x00", "test")


class Binary(unittest.TestCase):
    TABLES = {
        "MAIN": [(gxt.key_hash("CDERROR"), b"Error"), (gxt.key_hash("FES_DAT"), b"DATE"), (0x00000001, b"x")],
        "ZERO4": [(gxt.key_hash("ZER4_A"), b"abc")],
        "AMBULAE": [(gxt.key_hash("AMBU_1"), b"\xaeo")],
    }

    def test_round_trip(self):
        data = gxt.write_gxt(self.TABLES)
        tables = gxt.read_gxt(data)
        self.assertEqual(list(tables), ["MAIN", "AMBULAE", "ZERO4"])  # MAIN, then in name order
        for name, entries in self.TABLES.items():
            self.assertEqual(tables[name], entries)  # TDAT's order kept
        self.assertEqual(gxt.write_gxt(tables), data)

    def test_layout(self):
        data = gxt.write_gxt(self.TABLES)
        self.assertEqual(data[:4], struct.pack("<HH", 4, 8))
        self.assertEqual(data[4:8], b"TABL")
        count = struct.unpack_from("<I", data, 8)[0] // 12
        offsets = [struct.unpack_from("<8sI", data, 12 + 12 * i) for i in range(count)]
        self.assertEqual(offsets[0], (b"MAIN".ljust(8, b"\0"), 12 + 12 * count))
        self.assertEqual(data[offsets[0][1]:offsets[0][1] + 4], b"TKEY")
        for name, offset in offsets[1:]:
            self.assertEqual(offset % 4, 0)
            self.assertEqual(data[offset:offset + 8], name)  # a mission table's block starts with its name
            self.assertEqual(data[offset + 8:offset + 12], b"TKEY")
        # the keys in hash order (CKeyArray::BinarySearch), each pointing at its text
        size = struct.unpack_from("<I", data, offsets[0][1] + 4)[0]
        keys = [struct.unpack_from("<II", data, offsets[0][1] + 8 + 8 * i) for i in range(size // 8)]
        self.assertEqual([h for _, h in keys], sorted(h for h, _ in self.TABLES["MAIN"]))
        # nothing after the last table's texts
        last = offsets[-1][1] + 8
        tkey = struct.unpack_from("<I", data, last + 4)[0]
        tdat = struct.unpack_from("<I", data, last + 8 + tkey + 4)[0]
        self.assertEqual(len(data), last + 8 + tkey + 8 + tdat)

    def test_errors(self):
        with self.assertRaises(gxt.GxtError):
            gxt.write_gxt({"ZERO4": []})  # no MAIN
        with self.assertRaises(gxt.GxtError):
            gxt.write_gxt({"MAIN": [(1, b"a")], "ZERO4": [(1, b"b")]})  # a key twice
        with self.assertRaises(gxt.GxtError):
            gxt.write_gxt({"MAIN": [], "TOOLONGNAME": []})
        with self.assertRaises(gxt.GxtError):
            gxt.read_gxt(struct.pack("<HH", 4, 16) + b"TABL")  # 16-bit characters: not PC's


class Sources(unittest.TestCase):
    def test_round_trip(self):
        tables = Binary.TABLES
        data = gxt.write_gxt(tables)
        names = {gxt.key_hash("CDERROR"): "CDERROR", gxt.key_hash("ZER4_A"): "ZER4_A"}
        with tempfile.TemporaryDirectory() as tmp:
            for table, entries in gxt.read_gxt(data).items():
                write(os.path.join(tmp, f"{table}.txt"), gxt.format_table("american", table, entries, names))
            with open(os.path.join(tmp, "MAIN.txt"), encoding="utf-8") as f:
                text = f.read()
            self.assertIn(f"0x{gxt.key_hash('CDERROR'):08X} CDERROR = Error\n", text)
            self.assertIn("0x00000001         = x\n", text)
            self.assertEqual(gxt.compile_dir(tmp), data)

    def test_new_text_by_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            write(os.path.join(tmp, "MAIN.txt"), "# a comment\n\nGOODBOY = $50 Good Citizen Bonus!\n"
                  "0xC5AC300A = spaces kept  inside\n")
            tables = gxt.read_gxt(gxt.compile_dir(tmp))
            self.assertEqual(tables["MAIN"], [(0xC5AC3009, b"$50 Good Citizen Bonus!"),
                                              (0xC5AC300A, b"spaces kept  inside")])

    def test_source_errors(self):
        bad = ("0xC5AC300A GOODBOY = the name's hash isn't this\n", "GOODBOY text without the equals\n",
               "TOOLONGKEY = a key is 7 characters at most\n", "= neither a hash nor a name\n",
               "GOODBOY = one\nGOODBOY = twice\n")
        for source in bad:
            with tempfile.TemporaryDirectory() as tmp:
                write(os.path.join(tmp, "MAIN.txt"), source)
                with self.assertRaises(gxt.GxtError, msg=source):
                    gxt.compile_dir(tmp)

    def test_build_languages(self):
        with tempfile.TemporaryDirectory() as tmp:
            text, out = os.path.join(tmp, "text"), os.path.join(tmp, "out")
            for language in ("american", "spanish"):
                os.makedirs(os.path.join(text, language))
                write(os.path.join(text, language, "MAIN.txt"), "GOODBOY = x\n")
            for language in ("french", "german", "italian"):  # only texts to add: not built
                os.makedirs(os.path.join(text, language))
                write(os.path.join(text, language, "additions.txt"), "GOODBOY = ü\n")
            built = gxt.build(text, out, log=lambda line: None)
            self.assertEqual(sorted(os.listdir(out)), ["american.gxt", "spanish.gxt"])
            self.assertEqual([os.path.basename(p) for p in built], ["american.gxt", "spanish.gxt"])
            write(os.path.join(text, "german", "additions.txt"), "GOODBOY = €\n")  # still checked
            with self.assertRaises(gxt.GxtError):
                gxt.build(text, out, log=lambda line: None)


@unittest.skipUnless(any(game_file(n) for n in PC_10), "no deps/game/text (nor $GTASA_EU_TEXT)")
class GameFiles(unittest.TestCase):
    def test_pc_10_round_trip(self):
        for name, digest in PC_10.items():
            if not game_file(name):
                continue
            with open(game_file(name), "rb") as f:
                data = f.read()
            self.assertEqual(hashlib.sha256(data).hexdigest(), digest)
            with tempfile.TemporaryDirectory() as tmp:
                for table, entries in gxt.read_gxt(data).items():
                    write(os.path.join(tmp, f"{table}.txt"), gxt.format_table(name[:-4], table, entries, {}))
                self.assertEqual(hashlib.sha256(gxt.compile_dir(tmp)).hexdigest(), digest, name)


if __name__ == "__main__":
    unittest.main()
