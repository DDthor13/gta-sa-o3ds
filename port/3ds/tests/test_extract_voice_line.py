#!/usr/bin/env python3

import array
import contextlib
import importlib.util
import io
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import wave

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("voice_line", ROOT / "port" / "3ds" / "tools" / "extract-voice-line.py")
voice_line = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(voice_line)

# Bank and sounds of the synthetic speech events
BANK = voice_line.FIRST_SPEECH_BANK + 1
FIRST_EVENT = voice_line.FIRST_SPEECH_EVENT + voice_line.SPEECH_EVENTS_PER_BANK
SOUND_RATES = (8000, 8000, 8000, 12000, 15000)
TRACK_RATE = 8000
TRACKS = {"scene1": 1, "other": 0}
MAIN_TEXT = (("PLAY_A", "~z~First spoken line."), ("HELP1", "Press a button for the first line."))
MISSION_TEXT = (
    ("PLAY_B", "~z~Second spoken line, longer."),
    ("CUT@01", "~z~A cutscene line."),
    ("CUT@02", "~z~Another cutscene~n~line."),
    ("OTH@01", "~z~Line of the other cutscene."),
    ("MUTE_1", "~z~Nobody says this."),
    ("ECHO_1", "~z~He said: a cutscene line."),
)
SCENE1 = """info
offset 1.0 2.0 3.0
end
peffect
100,200,MUTE_1
end

motion
text
1000,500,cut@01
1600,400,cut@02
end
"""
OTHER = "text\n0,250,oth@01\nend\n"
# Reads a synthetic track and writes the samples behind its first page
STUB_DECODER = "import sys\nsys.stdout.buffer.write(sys.stdin.buffer.read()[58:])\n"


def samples_of(values):
    samples = array.array("h", values)
    if sys.byteorder == "big":
        samples.byteswap()
    return samples.tobytes()


# Distinct samples for each synthetic sound, counting up by frame
def sound(number, frames):
    return array.array("h", ((number + 1) * 1000 + frame for frame in range(frames)))


def text_file(tables):
    index, body = b"", b""
    start = 12 + 12 * len(tables)
    for number, (name, entries) in enumerate(tables):
        keys, texts = b"", b""
        for key, text in entries:
            keys += struct.pack("<II", len(texts), voice_line.key_hash(key))
            texts += text.encode("latin-1") + b"\0"
        index += struct.pack("<8sI", name.encode("ascii"), start + len(body))
        if number:
            body += name.encode("ascii").ljust(8, b"\0")
        body += b"TKEY" + struct.pack("<I", len(keys)) + keys + b"TDAT" + struct.pack("<I", len(texts)) + texts
    return struct.pack("<HH", 4, 8) + b"TABL" + struct.pack("<I", len(index)) + index + body


def archive(files):
    sector = voice_line.ARCHIVE_SECTOR_BYTES
    directory, body = b"", b""
    first = -(-(8 + 32 * len(files)) // sector)
    for name, content in files:
        sectors = -(-len(content) // sector)
        directory += struct.pack("<IHH24s", first + len(body) // sector, sectors, 0, name.encode("ascii"))
        body += content.ljust(sectors * sector, b"\0")
    return (b"VER2" + struct.pack("<I", len(files)) + directory).ljust(first * sector, b"\0") + body


def lookup(records, count):
    table = bytearray(count * voice_line.LOOKUP_RECORD_BYTES)
    for index, (pack, offset, size) in records.items():
        struct.pack_into("<B3xII", table, index * voice_line.LOOKUP_RECORD_BYTES, pack, offset, size)
    return bytes(table)


def bank(sounds):
    header = bytearray(voice_line.BANK_HEADER_BYTES)
    struct.pack_into("<H", header, 0, len(sounds))
    data = b""
    for number, (rate, samples) in enumerate(sounds):
        struct.pack_into("<iiHh", header, 4 + number * voice_line.SOUND_RECORD_BYTES, len(data), -1, rate, -100)
        data += samples_of(samples)
    return bytes(header), data


def ogg_page(channels, rate):
    packet = b"\x01vorbis" + struct.pack("<IBIiiiBB", 0, channels, rate, 0, 0, 0, 0xB8, 1)
    return b"OggS" + bytes([0, 2]) + bytes(20) + bytes([1, len(packet)]) + packet


# Track header with the data size of its first streams, unused places filled as the game's are
def track_header(*sizes):
    streams = b"".join(struct.pack("<IHh", size, TRACK_RATE, 0) for size in sizes)
    filler = voice_line.TRACK_STREAMS * voice_line.TRACK_STREAM_BYTES + 4
    return bytes(voice_line.TRACK_STREAMS_OFFSET) + streams.ljust(filler, b"\xcd")


def scramble(data, offset):
    key = voice_line.STREAM_KEY
    return bytes(value ^ key[(offset + place) % len(key)] for place, value in enumerate(data))


# Track of the first cutscene: a ramp, so that a sample names its frame
def scene_samples(channels=1):
    return array.array("h", (frame for frame in range(2 * TRACK_RATE) for _ in range(channels)))


class VoiceLineCase(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.game = self.root / "game"
        self.sounds = [sound(number, 40 + 10 * number) for number in range(len(SOUND_RATES))]
        self.make_game()

    def write(self, *names, content):
        path = self.game.joinpath(*names)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)

    def make_game(self, track_channels=1, tracks=None):
        self.write("text", "american.gxt", content=text_file((("MAIN", MAIN_TEXT), ("TESTM", MISSION_TEXT))))
        events = f"SOUND_BANK_TEST 1800\n\nSOUND_PLAY_A {FIRST_EVENT + 3}\nSOUND_PLAY_B {FIRST_EVENT + 4}\n"
        events += "SOUND_HELP1 12\n"
        self.write("data", "AudioEvents.txt", content=events.encode("ascii"))
        header, data = bank(list(zip(SOUND_RATES, self.sounds)))
        self.write("audio", "CONFIG", "BankLkup.dat", content=lookup({BANK: (1, 100, len(data))}, BANK + 1))
        packs = b"".join(name.ljust(voice_line.SFX_PACK_RECORD_BYTES, b"\0") for name in (b"FIRST", b"SPEECH"))
        self.write("audio", "CONFIG", "PakFiles.dat", content=packs)
        self.write("audio", "SFX", "SPEECH", content=bytes(100) + header + data + bytes(7))
        cuts = (("scene1.cut", SCENE1.encode("ascii")), ("scene1.dat", b"1000,500,HELP1"))
        self.write("anim", "cuts.img", content=archive(cuts + (("OTHER.CUT", OTHER.encode("ascii")),)))
        if tracks is None:
            tracks = (
                ogg_page(1, TRACK_RATE) + samples_of(sound(9, TRACK_RATE)),
                ogg_page(track_channels, TRACK_RATE) + samples_of(scene_samples(track_channels)),
            )
        pack, records = bytes(5), {}
        for number, track in enumerate(tracks):
            records[number] = (0, len(pack), len(track))
            pack += bytes(voice_line.TRACK_HEADER_BYTES) + track
        self.write("audio", "CONFIG", "TrakLkup.dat", content=lookup(records, len(tracks)))
        packs = b"SCENES".ljust(voice_line.STREAM_PACK_RECORD_BYTES, b"\0")
        self.write("audio", "CONFIG", "StrmPaks.dat", content=packs)
        self.write("audio", "streams", "SCENES", content=scramble(pack, 0))

    def stub_decoder(self):
        path = self.root / "decoder"
        path.write_text(f"#!{sys.executable}\n{STUB_DECODER}")
        path.chmod(0o755)
        return str(path)

    def extract(self, *queries, **options):
        options.setdefault("tracks", TRACKS)
        options.setdefault("ffmpeg", self.stub_decoder())
        return voice_line.extract(self.game, list(queries), **options)

    def read_wav(self, path):
        with wave.open(str(path), "rb") as handle:
            samples = array.array("h", handle.readframes(handle.getnframes()))
            if sys.byteorder == "big":
                samples.byteswap()
            return handle.getframerate(), handle.getnchannels(), samples

    def run_tool(self, *arguments):
        output, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            with mock.patch.object(voice_line, "read_cutscene_tracks", return_value=TRACKS):
                status = voice_line.main(["--game-dir", str(self.game), *arguments])
        return status, output.getvalue(), errors.getvalue()


class TextTests(VoiceLineCase):
    def test_key_hash_is_crc32_without_the_final_inversion(self):
        self.assertEqual(voice_line.key_hash("123456789"), 0x340BC6D9)
        self.assertEqual(voice_line.key_hash("cut@01"), voice_line.key_hash("CUT@01"))

    def test_text_file_gives_tables_hashes_and_words(self):
        lines = voice_line.read_text(self.game / "text" / "american.gxt")
        self.assertEqual([line.table for line in lines], ["MAIN"] * 2 + ["TESTM"] * 6)
        self.assertEqual(lines[2].key_hash, voice_line.key_hash("PLAY_B"))
        self.assertEqual(lines[4].text, "~z~Another cutscene~n~line.")
        self.assertEqual(voice_line.plain(lines[4].text), "Another cutscene line.")

    def test_other_files_are_refused(self):
        content = text_file((("MAIN", MAIN_TEXT),))
        for damaged in (b"", content[:40], content.replace(b"TKEY", b"TKEX"), content.replace(b"TDAT", b"TDAX"),
                        struct.pack("<HH", 4, 16) + content[4:]):
            path = self.root / "other.gxt"
            path.write_bytes(damaged)
            with self.assertRaises(ValueError):
                voice_line.read_text(path)


class FindTests(VoiceLineCase):
    def find(self, query):
        lines = voice_line.read_text(self.game / "text" / "american.gxt")
        spoken = ("PLAY_A", "PLAY_B", "CUT@01", "CUT@02", "ECHO_1")
        sounds = {voice_line.key_hash(key): [voice_line.Speech(key, 2000)] for key in spoken}
        return voice_line.find_line(lines, sounds, query)

    def test_key_names_its_line(self):
        self.assertEqual(self.find("play_b").text, "~z~Second spoken line, longer.")
        self.assertEqual(self.find("CUT@02").table, "TESTM")

    def test_whole_words_win_over_a_part(self):
        self.assertEqual(self.find("a cutscene  LINE.").key_hash, voice_line.key_hash("CUT@01"))
        self.assertEqual(self.find("another cutscene line").key_hash, voice_line.key_hash("CUT@02"))
        self.assertEqual(self.find("he said").key_hash, voice_line.key_hash("ECHO_1"))

    def test_words_of_several_spoken_lines_list_their_keys(self):
        listed = r"names 2 spoken lines.*\n  PLAY_A \(MAIN\): First spoken line\.\n  PLAY_B \(TESTM\)"
        with self.assertRaisesRegex(ValueError, listed):
            self.find("spoken line")

    def test_lines_without_sound_and_unknown_words_fail(self):
        with self.assertRaisesRegex(ValueError, f"no sound is known.*{voice_line.key_hash('MUTE_1'):08X}"):
            self.find("Nobody says this")
        with self.assertRaisesRegex(ValueError, "no line of the text"):
            self.find("words the text lacks")

    def test_unspoken_lines_do_not_make_words_ambiguous(self):
        self.assertEqual(self.find("first").key_hash, voice_line.key_hash("PLAY_A"))


class SourceTests(unittest.TestCase):
    def source(self, *names):
        return ROOT.joinpath("src", "Game", *names).read_text(encoding="utf-8", errors="replace")

    def defined(self, text, name):
        return int(re.search(rf"#define {name} (\d+)", text).group(1))

    def test_speech_events_match_the_game_sources(self):
        utility = self.source("Audio", "AEAudioUtility.h")
        self.assertEqual(voice_line.FIRST_SPEECH_EVENT, self.defined(utility, "AE_SCRIPT_SOUND_EVENTS_START"))
        self.assertEqual(voice_line.SPEECH_EVENTS_PER_BANK, self.defined(utility, "AE_SCRIPT_SOUND_EVENTS_PER_BANK"))
        banks = re.findall(r"^\s+(SND_BANK_\w+),", self.source("Audio", "PC", "SoundBanks.h"), re.M)
        self.assertEqual(voice_line.FIRST_SPEECH_BANK, banks.index("SND_BANK_SCRIPT_SCANNER_AREAS"))

    def test_record_sizes_match_the_game_sources(self):
        sounds = self.defined(self.source("Audio", "AEBankLoader.h"), "SFX_BANK_MAX_SOUNDS")
        self.assertEqual(voice_line.BANK_HEADER_BYTES, 4 + sounds * voice_line.SOUND_RECORD_BYTES)
        loader = self.source("Audio", "AETrackLoader.h")
        beats, streams = self.defined(loader, "MAX_TRACK_BEATS"), self.defined(loader, "MAX_TRACK_STREAMS")
        self.assertEqual(voice_line.TRACK_HEADER_BYTES, beats * 8 + streams * 8 + 4)
        self.assertEqual((voice_line.TRACK_STREAMS_OFFSET, voice_line.TRACK_STREAMS), (beats * 8, streams))

    def test_stream_key_matches_the_game_sources(self):
        transformer = self.source("Audio", "AEStreamTransformer.cpp")
        listed = re.search(r"temp\[AE_STREAM_KEY_SIZE\] = \{([^}]*)\}", transformer).group(1)
        key = bytes(int(value, 16) ^ place for place, value in enumerate(listed.split(",")))
        self.assertEqual(voice_line.STREAM_KEY, key)


class SpeechTests(VoiceLineCase):
    def test_event_number_gives_bank_and_sound(self):
        self.assertEqual(voice_line.speech_place(2000), (147, 0))
        self.assertEqual(voice_line.speech_place(2000 + 3 * 200 + 7), (150, 7))

    def test_event_list_keeps_speech_events_only(self):
        events = voice_line.read_speech_events(self.game / "data" / "AudioEvents.txt")
        self.assertEqual(sorted(events.values()), [("PLAY_A", FIRST_EVENT + 3), ("PLAY_B", FIRST_EVENT + 4)])
        self.assertEqual(events[voice_line.key_hash("PLAY_A")].event, FIRST_EVENT + 3)

    def test_sound_is_read_between_its_neighbours(self):
        self.assertEqual(voice_line.read_speech(self.game, FIRST_EVENT + 3), ("SPEECH", 12000, self.sounds[3]))

    def test_last_sound_ends_with_the_bank(self):
        self.assertEqual(voice_line.read_speech(self.game, FIRST_EVENT + 4), ("SPEECH", 15000, self.sounds[4]))

    def test_missing_sound_and_bank_fail(self):
        with self.assertRaisesRegex(ValueError, "holds 5 sounds, not sound 5"):
            voice_line.read_speech(self.game, FIRST_EVENT + 5)
        with self.assertRaisesRegex(ValueError, "BankLkup.dat has no record"):
            voice_line.read_speech(self.game, FIRST_EVENT + 200)

    def test_one_line_keeps_its_rate_and_samples(self):
        output = self.root / "line.wav"
        report = self.extract("PLAY_A", output=output, ffmpeg="no-such-decoder")
        self.assertEqual(self.read_wav(output), (12000, 1, self.sounds[3]))
        self.assertEqual(report[0], "PLAY_A (MAIN): First spoken line.")
        source = f"  speech event {FIRST_EVENT + 3}: bank {BANK} sound 3 in SPEECH, 12000 Hz, 0.006 s"
        self.assertEqual(report[1], source)
        self.assertRegex(report[2], r"line\.wav: 0\.006 s, 12000 Hz mono, peak -1\d\.\d dBFS, RMS -1\d\.\d dBFS$")
        self.assertEqual(report[3], "  0.000 s to 0.006 s: PLAY_A")


class CutsceneTests(VoiceLineCase):
    def test_subtitles_come_from_text_sections_only(self):
        subtitles = voice_line.read_subtitles(self.game / "anim" / "cuts.img")
        self.assertEqual(sorted(sum(subtitles.values(), [])), [
            ("CUT@01", "scene1", 1000, 500), ("CUT@02", "scene1", 1600, 400), ("OTH@01", "OTHER", 0, 250)])
        self.assertEqual(subtitles[voice_line.key_hash("cut@02")][0].start, 1600)

    def test_track_numbers_follow_the_order_of_track_names(self):
        names, table = self.root / "names.h", self.root / "table.cpp"
        names.write_text("enum AudioTracks\n{\n    TRACK_A,\n    TRACK_B, // second\n    TRACK_C,\n};\n")
        rows = '    {"SceneB", TRACK_C},\n    {"scenea", TRACK_A},\n    {NULL, 0},\n'
        table.write_text("static Assoc rows[] = {\n" + rows + "};\n")
        self.assertEqual(voice_line.read_cutscene_tracks(table, names), {"sceneb": 2, "scenea": 0})
        table.write_text('{"scenea", TRACK_D},')
        with self.assertRaisesRegex(ValueError, "unknown track TRACK_D"):
            voice_line.read_cutscene_tracks(table, names)

    def test_repository_tables_are_read(self):
        tracks = voice_line.read_cutscene_tracks()
        self.assertGreater(len(tracks), 100)
        self.assertEqual(tracks["bcesar4"], tracks["bcesar2"] + 1)
        self.assertEqual(tracks["date3a"], tracks["date4a"])

    def test_track_is_unscrambled_by_its_file_offset(self):
        name, data = voice_line.read_track(self.game, 1)
        self.assertEqual(name, "SCENES")
        self.assertEqual(data, ogg_page(1, TRACK_RATE) + samples_of(scene_samples()))
        self.assertEqual(voice_line.vorbis_format(data), (1, TRACK_RATE))
        with self.assertRaisesRegex(ValueError, "not an Ogg Vorbis stream"):
            voice_line.vorbis_format(scramble(data, 1))

    # A stream whose tracks have lookup sizes with the header or without it
    def make_stream(self, tracks):
        pack, records = b"", {}
        for number, (header, data, with_header) in enumerate(tracks):
            records[number] = (0, len(pack), len(data) + with_header * voice_line.TRACK_HEADER_BYTES)
            pack += header + data
        self.write("audio", "CONFIG", "TrakLkup.dat", content=lookup(records, len(tracks)))
        self.write("audio", "streams", "SCENES", content=scramble(pack, 0))

    def test_tracks_are_read_to_their_own_end(self):
        data = [ogg_page(1, TRACK_RATE) + samples_of(sound(number, 5000 + number)) for number in range(4)]
        unused = 0xCDCDCDCD
        self.make_stream([
            (track_header(len(data[0])), data[0], True),
            (track_header(len(data[1])), data[1], False),
            (track_header(unused, len(data[2])), data[2], False),
            (track_header(len(data[3])), data[3], True),
        ])
        for number, content in enumerate(data):
            self.assertEqual(voice_line.read_track(self.game, number), ("SCENES", content))
        # The last track ends with the file and decodes to its own samples
        last = voice_line.read_track(self.game, 3)[1]
        self.assertEqual(voice_line.decode_track(self.stub_decoder(), last), sound(3, 5003))

    def test_track_past_the_end_of_its_file_is_cut_short(self):
        data = ogg_page(1, TRACK_RATE) + samples_of(sound(0, 5000))
        self.make_stream([(track_header(len(data)), data, True)])
        path = self.game / "audio" / "streams" / "SCENES"
        whole = path.read_bytes()
        for length in (len(whole) - 1, voice_line.TRACK_HEADER_BYTES - 1):
            path.write_bytes(whole[:length])
            with self.assertRaisesRegex(ValueError, "track 0 is cut short"):
                voice_line.read_track(self.game, 0)

    def test_span_is_cut_with_a_margin_on_both_sides(self):
        output = self.root / "line.wav"
        report = self.extract("CUT@01", output=output, margin=0.125)
        rate, channels, samples = self.read_wav(output)
        self.assertEqual((rate, channels), (TRACK_RATE, 1))
        self.assertEqual(samples, scene_samples()[7000:13000])
        self.assertEqual(report[1], "  cutscene scene1: track 1 in SCENES, subtitle 1.000 s to 1.500 s")
        self.assertEqual(report[-1], "  0.125 s to 0.625 s: CUT@01")

    def test_margin_stops_at_the_ends_of_the_track(self):
        output = self.root / "line.wav"
        report = self.extract("CUT@01", "CUT@02", output=output, margin=5)
        self.assertEqual(self.read_wav(output)[2], scene_samples())
        self.assertEqual(report[-2:], ["  1.000 s to 1.500 s: CUT@01", "  1.600 s to 2.000 s: CUT@02"])

    def test_subtitles_in_a_row_are_one_span(self):
        output = self.root / "line.wav"
        report = self.extract("CUT@01", "CUT@02", output=output, margin=0, gap=1)
        self.assertEqual(self.read_wav(output)[2], scene_samples()[8000:16000])
        self.assertEqual(report[-2:], ["  0.000 s to 0.500 s: CUT@01", "  0.600 s to 1.000 s: CUT@02"])

    def test_subtitles_against_time_are_cut_apart(self):
        output = self.root / "line.wav"
        report = self.extract("CUT@02", "CUT@01", output=output, margin=0)
        self.assertEqual(self.read_wav(output)[2], scene_samples()[12800:16000] + scene_samples()[8000:12000])
        self.assertEqual(report[-2:], ["  0.000 s to 0.400 s: CUT@02", "  0.400 s to 0.900 s: CUT@01"])

    def test_stereo_track_keeps_both_channels(self):
        self.make_game(track_channels=2)
        output = self.root / "line.wav"
        report = self.extract("CUT@02", output=output, margin=0)
        self.assertEqual(self.read_wav(output), (TRACK_RATE, 2, scene_samples(2)[2 * 12800:2 * 16000]))
        self.assertIn("0.400 s, 8000 Hz stereo", report[-2])

    def test_cutscene_line_needs_the_decoder(self):
        output = self.root / "line.wav"
        with self.assertRaisesRegex(ValueError, "CUT@01 is a cutscene line.*needs the ffmpeg program"):
            self.extract("CUT@01", output=output, ffmpeg="no-such-decoder")
        self.assertFalse(output.exists())
        self.assertEqual(len(self.extract("CUT@01", ffmpeg="no-such-decoder")), 2)

    def test_failing_decoder_and_missing_track_are_reported(self):
        failing = self.root / "failing"
        failing.write_text(f"#!{sys.executable}\nimport sys\nsys.exit('cannot decode this')\n")
        failing.chmod(0o755)
        with self.assertRaisesRegex(ValueError, "ffmpeg could not decode the track: cannot decode this"):
            self.extract("CUT@01", output=self.root / "line.wav", ffmpeg=str(failing))
        with self.assertRaisesRegex(ValueError, "cutscene scene1 has no sound track"):
            self.extract("CUT@01", tracks={"other": 0})
        with self.assertRaisesRegex(ValueError, "TrakLkup.dat has no record 7"):
            self.extract("CUT@01", tracks={"scene1": 7})

    def test_span_past_the_end_of_the_track_fails(self):
        self.make_game(tracks=(ogg_page(1, TRACK_RATE) + samples_of(sound(9, 100)),) * 2)
        with self.assertRaisesRegex(ValueError, "CUT@01 lies outside its track of 0.013 s"):
            self.extract("CUT@01", output=self.root / "line.wav")


class JoinTests(VoiceLineCase):
    def test_higher_rate_keeps_a_tone(self):
        tone = array.array("h", (round(12000 * math.sin(2 * math.pi * 1000 * frame / 12000)) for frame in range(1200)))
        raised = voice_line.raise_rate(tone, 1, 12000, 15000)
        self.assertEqual(len(raised), 1500)
        for frame in range(40, 1460):
            self.assertAlmostEqual(raised[frame], 12000 * math.sin(2 * math.pi * 1000 * frame / 15000), delta=30)

    def test_higher_rate_keeps_channels_apart(self):
        frames = array.array("h", (value for frame in range(200) for value in (5000, -7000)))
        raised = voice_line.raise_rate(frames, 2, 8000, 16000)
        self.assertEqual(len(raised), 800)
        self.assertTrue(all(abs(value - 5000) <= 2 for value in raised[80:720:2]))
        self.assertTrue(all(abs(value + 7000) <= 2 for value in raised[81:721:2]))
        self.assertIs(voice_line.raise_rate(frames, 2, 8000, 8000), frames)

    def test_sounds_of_two_rates_share_the_higher_one(self):
        output = self.root / "lines.wav"
        report = self.extract("PLAY_A", "PLAY_B", "PLAY_A", output=output, gap=0.01)
        rate, channels, samples = self.read_wav(output)
        self.assertEqual((rate, channels), (15000, 1))
        # 70 frames at 12000 Hz become 87, and a gap is 150 frames
        self.assertEqual(len(samples), 87 + 150 + 80 + 150 + 87)
        self.assertEqual(samples[237:317], self.sounds[4])
        self.assertEqual(samples[87:237], array.array("h", bytes(300)))
        self.assertEqual(samples[:87], samples[-87:])
        self.assertTrue(all(abs(value - 4035) < 400 for value in samples[20:60]))
        self.assertEqual(report[-3:], [
            "  0.000 s to 0.006 s: PLAY_A", "  0.016 s to 0.021 s: PLAY_B", "  0.031 s to 0.037 s: PLAY_A"])

    def test_mono_and_stereo_lines_do_not_share_a_file(self):
        self.make_game(track_channels=2)
        with self.assertRaisesRegex(ValueError, "differ in channel count"):
            self.extract("PLAY_A", "CUT@01", output=self.root / "lines.wav")

    def test_levels_are_relative_to_full_scale(self):
        self.assertEqual(voice_line.measure(array.array("h", [16384, -16384])), "peak -6.0 dBFS, RMS -6.0 dBFS")
        self.assertEqual(voice_line.measure(array.array("h", [-32768, 0, 0, 0])), "peak 0.0 dBFS, RMS -6.0 dBFS")
        self.assertEqual(voice_line.measure(array.array("h", [0, 0])), "peak silent, RMS silent")


class CommandTests(VoiceLineCase):
    def test_sources_are_printed_without_writing(self):
        status, output, errors = self.run_tool("second spoken", "CUT@02", "--ffmpeg", "no-such-decoder")
        self.assertEqual((status, errors), (0, ""))
        self.assertEqual(output.splitlines(), [
            "PLAY_B (TESTM): Second spoken line, longer.",
            f"  speech event {FIRST_EVENT + 4}: bank {BANK} sound 4 in SPEECH, 15000 Hz, 0.005 s",
            "CUT@02 (TESTM): Another cutscene line.",
            "  cutscene scene1: track 1 in SCENES, subtitle 1.600 s to 2.000 s",
        ])
        self.assertEqual(sorted(path.name for path in self.root.iterdir()), ["game"])

    def test_line_is_written_through_the_decoder(self):
        output = self.root / "line.wav"
        status, printed, errors = self.run_tool(
            "Line of the other cutscene.", "--output", str(output), "--margin", "0", "--ffmpeg", self.stub_decoder())
        self.assertEqual((status, errors), (0, ""))
        self.assertEqual(self.read_wav(output), (TRACK_RATE, 1, sound(9, TRACK_RATE)[:2000]))
        self.assertIn("OTH@01 (TESTM): Line of the other cutscene.", printed)
        self.assertIn("cutscene OTHER: track 0 in SCENES, subtitle 0.000 s to 0.250 s", printed)

    def test_folder_names_match_without_case(self):
        os.rename(self.game / "audio" / "CONFIG", self.game / "audio" / "config2")
        os.rename(self.game / "audio" / "config2", self.game / "audio" / "config")
        os.rename(self.game / "audio" / "SFX", self.game / "audio" / "sfx2")
        os.rename(self.game / "audio" / "sfx2", self.game / "audio" / "Sfx")
        self.assertEqual(self.run_tool("PLAY_A", "--output", str(self.root / "line.wav"))[0], 0)

    def test_failures_leave_no_file(self):
        output = self.root / "line.wav"
        for arguments in (("no such words",), ("spoken line",), ("MUTE_1",), ("PLAY_A", "--gap", "-1"),
                          ("CUT@01", "--ffmpeg", "no-such-decoder")):
            status, printed, errors = self.run_tool(*arguments, "--output", str(output))
            self.assertEqual((status, printed), (1, ""), arguments)
            self.assertTrue(errors.startswith("extract-voice-line: "), errors)
            self.assertEqual(sorted(path.name for path in self.root.iterdir()), ["game"])
        shutil.rmtree(self.game / "anim")
        status, _, errors = self.run_tool("PLAY_A")
        self.assertEqual(status, 1)
        self.assertIn("anim not found", errors)

    def test_real_decoder_cuts_a_vorbis_track(self):
        program = shutil.which("ffmpeg")
        if program is None:
            self.skipTest("ffmpeg is not installed")
        rate = 32000
        tone = array.array("h", bytes(4 * rate))
        for frame in range(rate):
            value = round(12000 * math.sin(2 * math.pi * 440 * frame / rate))
            tone.extend((value, value))
        tone.extend(array.array("h", bytes(4 * rate)))
        command = [program, "-v", "error", "-f", "s16le", "-ar", str(rate), "-ac", "2", "-i", "pipe:0",
                   "-c:a", "vorbis", "-strict", "experimental", "-f", "ogg", "pipe:1"]
        encoded = subprocess.run(command, input=samples_of(tone), capture_output=True, check=False)
        if encoded.returncode != 0 or not encoded.stdout:
            self.skipTest("ffmpeg cannot encode Vorbis here")
        self.make_game(tracks=(b"", encoded.stdout))
        output = self.root / "line.wav"
        status, printed, errors = self.run_tool("CUT@01", "--output", str(output), "--margin", "0.5")
        self.assertEqual((status, errors), (0, ""))
        out_rate, channels, samples = self.read_wav(output)
        self.assertEqual((out_rate, channels, len(samples)), (rate, 2, 2 * rate * 3 // 2))

        def loudness(start, end):
            piece = samples[2 * round(start * rate):2 * round(end * rate)]
            return math.sqrt(sum(value * value for value in piece) / len(piece))

        # The track is silent until 1.0 s: the cut starts at 0.5 s
        self.assertLess(loudness(0.0, 0.4), 300)
        self.assertGreater(loudness(0.6, 1.4), 6000)
        self.assertIn("1.500 s, 32000 Hz stereo", printed)


if __name__ == "__main__":
    unittest.main()
