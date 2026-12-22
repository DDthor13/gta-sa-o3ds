#!/usr/bin/env python3
"""Write the sound of a spoken line of the game to a WAV file.

Call extract-voice-line.py --game-dir GAME_DIR LINE [LINE ...] [--output OUT.wav]
[--margin S] [--gap S] [--ffmpeg PROGRAM].
LINE is a text key, or words of the line as the English text has them.
Words must name one spoken line; when they name several, their keys are listed.
Each line's key, text table, words and sound source are printed.
Without --output the sources are printed and no file is written.

A line spoken during play is one sound of a script speech bank.
Its key is the name of an audio event in data/AudioEvents.txt.
The event number gives the bank and the sound, as the game's audio code does.
These sounds are 16-bit mono PCM, read with the Python standard library alone.

A line spoken in a cutscene is a time span of the cutscene's sound track.
The span is the subtitle's start and length in the cutscene's definition file.
The track number comes from the cutscene name table in this repository's sources.
The track is Ogg Vorbis: writing such a line needs the ffmpeg program.
The cut starts --margin seconds early and ends as much late (default 0.25).
Speech can begin or end a little outside its subtitle's span.

Several lines make one file, in the order given.
Subtitles of one cutscene named in a row, in time order, are cut as one span.
Other sounds follow each other after --gap seconds of silence (default 0).
Sounds of different rates are brought to the highest rate among them.
The output is 16-bit PCM, written through a temporary file and renamed.
Its length, peak level and RMS level are printed, with each line's place in it.
"""

import argparse
import array
import collections
import math
import operator
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import wave
import zlib

ROOT = Path(__file__).resolve().parents[3]
# Cutscene names with their track names, and the track names in number order
CUTSCENE_TABLE = ROOT / "src" / "Game" / "Animation" / "CutsceneMgr_overlay.cpp"
TRACK_NAMES = ROOT / "src" / "Game" / "Audio" / "AudioTracks.h"

# Script speech events start here, 200 to a bank
FIRST_SPEECH_EVENT = 2000
SPEECH_EVENTS_PER_BANK = 200
# Bank of the first 200 speech events
FIRST_SPEECH_BANK = 147
EVENT_PREFIX = "SOUND_"
# A bank starts with its sound count and 400 sound records
BANK_HEADER_BYTES = 4804
SOUND_RECORD_BYTES = 12
LOOKUP_RECORD_BYTES = 12
SFX_PACK_RECORD_BYTES = 52
STREAM_PACK_RECORD_BYTES = 16
# Beat list and stream list ahead of a track's Ogg data
TRACK_HEADER_BYTES = 8068
# The header's stream list: data size, rate and headroom of up to 8 streams
TRACK_STREAMS_OFFSET = 8000
TRACK_STREAMS = 8
TRACK_STREAM_BYTES = 8
# Stream archives are XOR-ed with this key, by file offset
STREAM_KEY = bytes.fromhex("ea3ac4a19aa814f348b0d7239de8fff1")
ARCHIVE_SECTOR_BYTES = 2048
ARCHIVE_ENTRY_BYTES = 32
DEFAULT_MARGIN = 0.25
# Zero crossings of the resampling filter on each side
FILTER_REACH = 16

# Rows that open a section of a cutscene definition; "end" closes it
CUTSCENE_SECTIONS = ("info", "model", "text", "uncompress", "attach", "remove", "peffect", "extracol")
SUBTITLE_ROW = re.compile(r"(\d+)\s*,\s*(\d+)\s*,\s*(\S{1,7})")
TABLE_ROW = re.compile(r'\{\s*"(\w+)"\s*,\s*(\w+)\s*\}')
MARKUP = re.compile(r"~[^~]*~")

TextLine = collections.namedtuple("TextLine", "table key_hash text")
# One sound of a script speech bank, by its event number
Speech = collections.namedtuple("Speech", "key event")
# A span of a cutscene's track, in milliseconds
Subtitle = collections.namedtuple("Subtitle", "key cutscene start length")
# A piece of the output: its frames and the lines inside it
Piece = collections.namedtuple("Piece", "rate channels samples parts")


def key_hash(name):
    """Return the hash the text file stores in place of a key."""
    return zlib.crc32(name.upper().encode("latin-1", "replace")) ^ 0xFFFFFFFF


def resolve(directory, *names):
    """Follow names below directory, ignoring letter case."""
    path = os.fspath(directory)
    for name in names:
        try:
            entries = os.listdir(path)
        except NotADirectoryError:
            raise ValueError(f"{path} is not a folder") from None
        matches = [entry for entry in entries if entry.lower() == name.lower()]
        if not matches:
            raise ValueError(f"{name} not found in {path}")
        path = os.path.join(path, name if name in matches else matches[0])
    return path


def read_text(path):
    """Return every line of a text file with its table and key hash."""
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 12 or data[4:8] != b"TABL" or struct.unpack_from("<H", data, 2)[0] != 8:
        raise ValueError(f"{path} is not a text file with 8-bit characters")
    lines = []
    try:
        for entry in range(12, 12 + struct.unpack_from("<I", data, 8)[0], 12):
            name, keys = struct.unpack_from("<8sI", data, entry)
            # Every table but the first repeats its name ahead of its keys.
            if data[keys:keys + 4] != b"TKEY":
                keys += 8
            mark, keys_bytes = struct.unpack_from("<4sI", data, keys)
            base = keys + 8 + keys_bytes + 8
            if mark != b"TKEY" or data[base - 8:base - 4] != b"TDAT":
                raise ValueError
            table = name.split(b"\0")[0].decode("ascii", "replace")
            for record in range(keys + 8, keys + 8 + keys_bytes, 8):
                offset, hashed = struct.unpack_from("<II", data, record)
                end = data.index(b"\0", base + offset)
                lines.append(TextLine(table, hashed, data[base + offset:end].decode("latin-1")))
    except (struct.error, ValueError):
        raise ValueError(f"{path} is cut short or not laid out as a text file") from None
    return lines


def plain(text):
    """Return a line's words without its colour and layout marks."""
    return " ".join(MARKUP.sub(" ", text).split())


def read_speech_events(path):
    """Return the script speech events of the event list, by key hash."""
    events = {}
    with open(path, encoding="latin-1") as handle:
        for row in handle:
            fields = row.split()
            if len(fields) != 2 or not fields[1].isdigit() or not fields[0].startswith(EVENT_PREFIX):
                continue
            key, event = fields[0][len(EVENT_PREFIX):], int(fields[1])
            if event >= FIRST_SPEECH_EVENT:
                events.setdefault(key_hash(key), Speech(key, event))
    return events


def archive_files(path, suffix):
    """Yield the name and content of an archive's files with a suffix."""
    with open(path, "rb") as handle:
        head = handle.read(8)
        if len(head) != 8 or head[:4] != b"VER2":
            raise ValueError(f"{path} is not a version 2 archive")
        count = struct.unpack_from("<I", head, 4)[0]
        directory = handle.read(count * ARCHIVE_ENTRY_BYTES)
        if len(directory) != count * ARCHIVE_ENTRY_BYTES:
            raise ValueError(f"{path} is cut short")
        for entry in range(0, len(directory), ARCHIVE_ENTRY_BYTES):
            sector, sectors, _, name = struct.unpack_from("<IHH24s", directory, entry)
            name = name.split(b"\0")[0].decode("ascii", "replace")
            if name.lower().endswith(suffix):
                handle.seek(sector * ARCHIVE_SECTOR_BYTES)
                yield name[:-len(suffix)], handle.read(sectors * ARCHIVE_SECTOR_BYTES)


def read_subtitles(path):
    """Return the subtitles of every cutscene in an archive, by key hash."""
    subtitles = {}
    for cutscene, content in archive_files(path, ".cut"):
        section = None
        for row in content.split(b"\0")[0].decode("latin-1").splitlines():
            row = row.strip()
            if row == "end":
                section = None
            elif section is None:
                section = row if row in CUTSCENE_SECTIONS else None
            elif section == "text":
                match = SUBTITLE_ROW.match(row)
                if match:
                    key = match.group(3).upper()
                    subtitle = Subtitle(key, cutscene, int(match.group(1)), int(match.group(2)))
                    subtitles.setdefault(key_hash(key), []).append(subtitle)
    return subtitles


def read_cutscene_tracks(table_path=CUTSCENE_TABLE, names_path=TRACK_NAMES):
    """Return the track number of every cutscene, by lower-case name."""
    with open(names_path, encoding="utf-8", errors="replace") as handle:
        match = re.search(r"enum\s+AudioTracks\s*\{([^}]*)\}", handle.read())
    if not match:
        raise ValueError(f"{names_path} has no list of track names")
    numbers = {}
    for name in re.sub(r"//[^\n]*", "", match.group(1)).split(","):
        if name.strip():
            numbers[name.strip()] = len(numbers)
    tracks = {}
    with open(table_path, encoding="utf-8", errors="replace") as handle:
        for cutscene, name in TABLE_ROW.findall(handle.read()):
            if name not in numbers:
                raise ValueError(f"{table_path} names the unknown track {name}")
            tracks[cutscene.lower()] = numbers[name]
    if not tracks:
        raise ValueError(f"{table_path} has no cutscene name table")
    return tracks


def find_line(lines, sounds, query):
    """Return the one spoken line a key or some words name."""
    wanted = key_hash(query)
    found = [line for line in lines if line.key_hash == wanted]
    if not found:
        words = " ".join(query.lower().split())
        found = [line for line in lines if plain(line.text).lower() == words]
        found = found or [line for line in lines if words in plain(line.text).lower()]
    if not found:
        raise ValueError(f"no line of the text has the key or the words '{query}'")
    spoken = {}
    for line in found:
        if line.key_hash in sounds:
            spoken.setdefault(line.key_hash, line)
    if not spoken:
        hashes = ", ".join(sorted({f"{line.key_hash:08X}" for line in found}))
        raise ValueError(f"no sound is known for '{query}' (key hash {hashes})")
    if len(spoken) > 1:
        listed = "".join(
            f"\n  {sounds[line.key_hash][0].key} ({line.table}): {plain(line.text)}" for line in spoken.values()
        )
        raise ValueError(f"'{query}' names {len(spoken)} spoken lines; name one by its key:{listed}")
    return next(iter(spoken.values()))


def lookup_record(game, lookup_name, packs_name, pack_bytes, index):
    """Return the pack name, offset and size a lookup file gives a number."""
    with open(resolve(game, "audio", "config", lookup_name), "rb") as handle:
        lookup = handle.read()
    with open(resolve(game, "audio", "config", packs_name), "rb") as handle:
        packs = handle.read()
    if index < 0 or (index + 1) * LOOKUP_RECORD_BYTES > len(lookup):
        raise ValueError(f"{lookup_name} has no record {index}")
    pack, offset, size = struct.unpack_from("<B3xII", lookup, index * LOOKUP_RECORD_BYTES)
    if (pack + 1) * pack_bytes > len(packs):
        raise ValueError(f"{packs_name} does not name the file of record {index}")
    name = packs[pack * pack_bytes:(pack + 1) * pack_bytes].split(b"\0")[0].decode("ascii", "replace")
    return name, offset, size


def speech_place(event):
    """Return the bank and the sound of a script speech event."""
    return (
        FIRST_SPEECH_BANK + (event - FIRST_SPEECH_EVENT) // SPEECH_EVENTS_PER_BANK,
        (event - FIRST_SPEECH_EVENT) % SPEECH_EVENTS_PER_BANK,
    )


def read_speech(game, event):
    """Return the pack name, rate and samples of a script speech event."""
    bank, sound = speech_place(event)
    name, offset, data_bytes = lookup_record(game, "BankLkup.dat", "PakFiles.dat", SFX_PACK_RECORD_BYTES, bank)
    with open(resolve(game, "audio", "sfx", name), "rb") as handle:
        handle.seek(offset)
        header = handle.read(BANK_HEADER_BYTES)
        if len(header) != BANK_HEADER_BYTES:
            raise ValueError(f"bank {bank} is cut short")
        count = struct.unpack_from("<H", header, 0)[0]
        if sound >= count:
            raise ValueError(f"bank {bank} holds {count} sounds, not sound {sound}")
        start, _, rate, _ = struct.unpack_from("<iiHh", header, 4 + sound * SOUND_RECORD_BYTES)
        end = data_bytes
        if sound + 1 < count:
            end = struct.unpack_from("<i", header, 4 + (sound + 1) * SOUND_RECORD_BYTES)[0]
        if start < 0 or end < start or end > data_bytes or rate == 0:
            raise ValueError(f"bank {bank} is not as expected")
        handle.seek(offset + BANK_HEADER_BYTES + start)
        data = handle.read(end - start)
        if len(data) != end - start:
            raise ValueError(f"bank {bank} is cut short")
    return name, rate, to_samples(data)


def unscramble(data, offset):
    """Return stream archive data read from a file offset in the clear."""
    size = len(data)
    turn = offset % len(STREAM_KEY)
    mask = (STREAM_KEY[turn:] + STREAM_KEY[:turn]) * (size // len(STREAM_KEY) + 1)
    return (int.from_bytes(data, "little") ^ int.from_bytes(mask[:size], "little")).to_bytes(size, "little")


def track_data_bytes(header, size):
    """Return the size of a track's Ogg data from its header and lookup size.

    The lookup size of most radio station tracks counts the header as well.
    All other tracks, some of the same stations too, have the data size alone.
    The header's stream list tells which, as it always holds the data size.
    """
    sizes = [
        struct.unpack_from("<I", header, TRACK_STREAMS_OFFSET + stream * TRACK_STREAM_BYTES)[0]
        for stream in range(TRACK_STREAMS)
    ]
    data_bytes = size - TRACK_HEADER_BYTES
    return data_bytes if data_bytes > 0 and size not in sizes and data_bytes in sizes else size


def read_track(game, track):
    """Return the pack name and the Ogg data of a stream track."""
    name, offset, size = lookup_record(game, "TrakLkup.dat", "StrmPaks.dat", STREAM_PACK_RECORD_BYTES, track)
    start = offset + TRACK_HEADER_BYTES
    with open(resolve(game, "audio", "streams", name), "rb") as handle:
        handle.seek(offset)
        header = handle.read(TRACK_HEADER_BYTES)
        if len(header) != TRACK_HEADER_BYTES:
            raise ValueError(f"track {track} is cut short")
        size = track_data_bytes(unscramble(header, offset), size)
        data = handle.read(size)
    if len(data) != size:
        raise ValueError(f"track {track} is cut short")
    return name, unscramble(data, start)


def vorbis_format(data):
    """Return the channel count and rate of an Ogg Vorbis stream."""
    packet = 27 + data[26] if len(data) > 26 else 0
    if data[:4] != b"OggS" or data[packet:packet + 7] != b"\x01vorbis" or len(data) < packet + 16:
        raise ValueError("the track is not an Ogg Vorbis stream")
    channels, rate = struct.unpack_from("<BI", data, packet + 11)
    if channels == 0 or rate == 0:
        raise ValueError("the track's Ogg Vorbis header is not as expected")
    return channels, rate


def decode_track(program, data):
    """Return the samples ffmpeg decodes from an Ogg Vorbis stream."""
    command = [program, "-v", "error", "-i", "pipe:0", "-f", "s16le", "-acodec", "pcm_s16le", "pipe:1"]
    result = subprocess.run(command, input=data, capture_output=True, check=False)
    if result.returncode != 0 or not result.stdout:
        detail = result.stderr.decode("utf-8", "replace").strip().splitlines()
        raise ValueError(f"ffmpeg could not decode the track: {detail[-1] if detail else 'no sound came out'}")
    return to_samples(result.stdout)


def to_samples(data):
    samples = array.array("h")
    samples.frombytes(data[:len(data) & ~1])
    if sys.byteorder == "big":
        samples.byteswap()
    return samples


def raise_rate(samples, channels, rate, new_rate):
    """Resample interleaved samples to a higher rate, by a windowed sinc."""
    if new_rate == rate:
        return samples
    divisor = math.gcd(rate, new_rate)
    up, down = new_rate // divisor, rate // divisor
    phases = []
    for phase in range(up):
        taps = []
        for tap in range(1 - FILTER_REACH, FILTER_REACH + 1):
            distance = tap - phase / up
            window = 0.5 + 0.5 * math.cos(math.pi * distance / FILTER_REACH)
            taps.append(window if distance == 0 else window * math.sin(math.pi * distance) / (math.pi * distance))
        total = sum(taps)
        phases.append([tap / total for tap in taps])
    frames = len(samples) // channels
    new_frames = frames * up // down
    output = array.array("h", bytes(2 * new_frames * channels))
    edge = [0] * FILTER_REACH
    for channel in range(channels):
        source = edge + list(samples[channel::channels]) + edge
        for frame in range(new_frames):
            first = frame * down // up + 1
            value = sum(map(operator.mul, phases[frame * down % up], source[first:first + 2 * FILTER_REACH]))
            output[frame * channels + channel] = max(-32768, min(32767, round(value)))
    return output


def group_lines(sounds):
    """Join subtitles of one cutscene that follow each other in time."""
    groups = []
    for sound in sounds:
        last = groups[-1][-1] if groups else None
        joins = isinstance(sound, Subtitle) and isinstance(last, Subtitle)
        if joins and sound.cutscene.lower() == last.cutscene.lower() and sound.start >= last.start:
            groups[-1].append(sound)
        else:
            groups.append([sound])
    return groups


def describe(game, sound, tracks):
    """Return the printed source of one line's sound."""
    if isinstance(sound, Speech):
        bank, number = speech_place(sound.event)
        name, rate, samples = read_speech(game, sound.event)
        return (
            f"speech event {sound.event}: bank {bank} sound {number} in {name}, "
            f"{rate} Hz, {len(samples) / rate:.3f} s"
        )
    track = cutscene_track(sound, tracks)
    name = lookup_record(game, "TrakLkup.dat", "StrmPaks.dat", STREAM_PACK_RECORD_BYTES, track)[0]
    end = sound.start + sound.length
    return (
        f"cutscene {sound.cutscene}: track {track} in {name}, "
        f"subtitle {sound.start / 1000:.3f} s to {end / 1000:.3f} s"
    )


def cutscene_track(subtitle, tracks):
    track = tracks.get(subtitle.cutscene.lower())
    if track is None:
        raise ValueError(f"the cutscene {subtitle.cutscene} has no sound track in the name table")
    return track


def cut_group(game, group, tracks, margin, program):
    """Return the piece of the output one group of lines makes."""
    if isinstance(group[0], Speech):
        _, rate, samples = read_speech(game, group[0].event)
        return Piece(rate, 1, samples, [(group[0].key, 0, len(samples))])
    if program is None:
        raise ValueError(
            f"{group[0].key} is a cutscene line: its Ogg Vorbis track needs the ffmpeg program, which was not found"
        )
    data = read_track(game, cutscene_track(group[0], tracks))[1]
    channels, rate = vorbis_format(data)
    samples = decode_track(program, data)
    frames = len(samples) // channels
    first = max(0, round((group[0].start / 1000 - margin) * rate))
    last = min(frames, round((max(line.start + line.length for line in group) / 1000 + margin) * rate))
    if first >= last:
        raise ValueError(f"{group[0].key} lies outside its track of {frames / rate:.3f} s")
    parts = []
    for line in group:
        start = min(last, max(first, round(line.start * rate / 1000))) - first
        end = min(last, max(first, round((line.start + line.length) * rate / 1000))) - first
        parts.append((line.key, start, end))
    return Piece(rate, channels, samples[first * channels:last * channels], parts)


def join_pieces(pieces, gap):
    """Return the rate, channels, samples and line places of the output."""
    rate = max(piece.rate for piece in pieces)
    channels = pieces[0].channels
    if any(piece.channels != channels for piece in pieces):
        raise ValueError("the lines differ in channel count and cannot share a file")
    silence = array.array("h", bytes(2 * channels * round(gap * rate)))
    output = array.array("h")
    places = []
    for piece in pieces:
        if places:
            output.extend(silence)
        base = len(output) // channels
        output.extend(raise_rate(piece.samples, channels, piece.rate, rate))
        for key, start, end in piece.parts:
            places.append((key, (base + start * rate // piece.rate) / rate, (base + end * rate // piece.rate) / rate))
    return rate, channels, output, places


def level(value):
    """Return a sample value as decibels below full scale."""
    return f"{20 * math.log10(value / 32768):.1f} dBFS" if value > 0 else "silent"


def measure(samples):
    """Return the printed peak and RMS levels of samples."""
    if not samples:
        return "peak silent, RMS silent"
    peak = max(max(samples), -min(samples))
    mean = math.sqrt(sum(map(operator.mul, samples, samples)) / len(samples))
    return f"peak {level(peak)}, RMS {level(mean)}"


def write_wav(path, rate, channels, samples):
    temporary = path + ".tmp"
    if sys.byteorder == "big":
        samples = array.array("h", samples)
        samples.byteswap()
    try:
        with wave.open(temporary, "wb") as handle:
            handle.setnchannels(channels)
            handle.setsampwidth(2)
            handle.setframerate(rate)
            handle.writeframes(samples.tobytes())
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except FileNotFoundError:
            pass
        raise


def extract(game, queries, output=None, margin=DEFAULT_MARGIN, gap=0.0, ffmpeg="ffmpeg", tracks=None):
    """Return the report lines for the named lines, writing their sound."""
    if margin < 0 or gap < 0:
        raise ValueError("--margin and --gap must not be negative")
    lines = read_text(resolve(game, "text", "american.gxt"))
    events = read_speech_events(resolve(game, "data", "AudioEvents.txt"))
    sounds = {hashed: [speech] for hashed, speech in events.items()}
    for hashed, subtitles in read_subtitles(resolve(game, "anim", "cuts.img")).items():
        sounds.setdefault(hashed, []).extend(subtitles)
    if tracks is None:
        tracks = read_cutscene_tracks()
    report = []
    chosen = []
    for query in queries:
        line = find_line(lines, sounds, query)
        found = sounds[line.key_hash]
        chosen.append(found[0])
        report.append(f"{found[0].key} ({line.table}): {plain(line.text)}")
        report.append(f"  {describe(game, found[0], tracks)}")
        if len(found) > 1:
            report.append(f"  the key has {len(found)} sounds; the first is used")
    if output is None:
        return report
    program = shutil.which(ffmpeg)
    pieces = [cut_group(game, group, tracks, margin, program) for group in group_lines(chosen)]
    rate, channels, samples, places = join_pieces(pieces, gap)
    write_wav(os.fspath(output), rate, channels, samples)
    shape = "mono" if channels == 1 else "stereo" if channels == 2 else f"{channels} channels"
    report.append(f"wrote {output}: {len(samples) / channels / rate:.3f} s, {rate} Hz {shape}, {measure(samples)}")
    for key, start, end in places:
        report.append(f"  {start:.3f} s to {end:.3f} s: {key}")
    return report


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("lines", nargs="+", metavar="LINE", help="Text key or words of a spoken line")
    parser.add_argument("--game-dir", required=True, metavar="DIR", help="PC 1.0 game data directory")
    parser.add_argument("--output", metavar="FILE", help="WAV file to write")
    parser.add_argument("--margin", type=float, default=DEFAULT_MARGIN, metavar="S", help="Seconds around a cutscene")
    parser.add_argument("--gap", type=float, default=0.0, metavar="S", help="Seconds of silence between sounds")
    parser.add_argument("--ffmpeg", default="ffmpeg", metavar="PROGRAM", help="Decoder of cutscene tracks")
    options = parser.parse_args(argv)
    try:
        report = extract(options.game_dir, options.lines, options.output, options.margin, options.gap, options.ffmpeg)
    except (OSError, ValueError) as error:
        reason = f"{error.filename}: {error.strerror}" if isinstance(error, OSError) and error.filename else str(error)
        print(f"extract-voice-line: {reason}", file=sys.stderr)
        return 1
    for line in report:
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
