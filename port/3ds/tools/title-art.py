#!/usr/bin/env python3
"""Crop and scale a PNG for the 3DS title artwork, or cut the banner sound.

Call title-art.py icon SOURCE.png OUT.png [--crop X,Y,W,H].
Call title-art.py banner SOURCE.png OUT.png [--crop X,Y,W,H].
Call title-art.py sound GAME_DIR OUT.wav [--tune N] [--start S] [--seconds S].
Icons are 48 x 48; banners are 256 x 128.
The default crop is the largest centred output shape.
Explicit crops may have another shape and are stretched.
Scaling uses area averages and alpha-weighted colours.
Only non-interlaced, eight-bit RGB and RGBA PNG files are supported.
The sound is a piece of the game's loading tune, read from GAME_DIR.
The tune has four variants; each is a left and a right mono sound.
The piece is 3 seconds from the start unless stated, faded out at its end.
The output is written through a temporary file and renamed.
"""

import argparse
import os
import struct
import sys
import wave
import zlib

SIGNATURE = b"\x89PNG\r\n\x1a\n"
SIZES = {"icon": (48, 48), "banner": (256, 128)}
# The game's bank of loading tunes
LOADING_BANK = 82
# Sound count, then 400 records
BANK_HEADER_BYTES = 4804
SOUND_RECORD_BYTES = 12
LOOKUP_RECORD_BYTES = 12
PACK_RECORD_BYTES = 52
FADE_SECONDS = 0.25


def paeth(left, above, upper_left):
    estimate = left + above - upper_left
    left_distance = abs(estimate - left)
    above_distance = abs(estimate - above)
    diagonal_distance = abs(estimate - upper_left)
    if left_distance <= above_distance and left_distance <= diagonal_distance:
        return left
    if above_distance <= diagonal_distance:
        return above
    return upper_left


def unfilter(raw, width, height, channels):
    stride = width * channels
    expected = height * (stride + 1)
    if len(raw) < expected:
        raise ValueError("inflated data ends early")
    rows = bytearray()
    previous = bytearray(stride)
    offset = 0
    for _ in range(height):
        filter_number = raw[offset]
        offset += 1
        if filter_number > 4:
            raise ValueError(f"unsupported row filter {filter_number}")
        row = bytearray(raw[offset:offset + stride])
        offset += stride
        for index in range(stride):
            left = row[index - channels] if index >= channels else 0
            above = previous[index]
            upper_left = previous[index - channels] if index >= channels else 0
            if filter_number == 1:
                row[index] = (row[index] + left) & 255
            elif filter_number == 2:
                row[index] = (row[index] + above) & 255
            elif filter_number == 3:
                row[index] = (row[index] + (left + above) // 2) & 255
            elif filter_number == 4:
                row[index] = (row[index] + paeth(left, above, upper_left)) & 255
        rows.extend(row)
        previous = row
    return rows


def read_png(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 8 or data[:8] != SIGNATURE:
        raise ValueError("wrong PNG signature")
    header = None
    compressed = bytearray()
    offset = 8
    while offset < len(data):
        if len(data) - offset < 12:
            raise ValueError("PNG chunk ends early")
        length = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        offset += 8
        if length > len(data) - offset - 4:
            raise ValueError("PNG chunk ends early")
        contents = data[offset:offset + length]
        offset += length + 4
        if kind == b"IHDR":
            if len(contents) != 13:
                raise ValueError("invalid IHDR chunk")
            header = struct.unpack(">IIBBBBB", contents)
        elif kind == b"IDAT":
            compressed.extend(contents)
        elif kind == b"IEND":
            break
    if header is None:
        raise ValueError("missing IHDR")
    if not compressed:
        raise ValueError("missing IDAT")
    width, height, depth, colour, compression, filtering, interlace = header
    if width == 0 or height == 0:
        raise ValueError("empty picture")
    if depth != 8:
        raise ValueError("only 8-bit channels are supported")
    if colour not in (2, 6):
        raise ValueError("only RGB and RGBA pictures are supported")
    if compression != 0 or filtering != 0:
        raise ValueError("unsupported PNG compression or filtering")
    if interlace != 0:
        raise ValueError("interlaced PNG is not supported")
    try:
        raw = zlib.decompress(bytes(compressed))
    except zlib.error:
        raise ValueError("IDAT data does not inflate") from None
    channels = 3 if colour == 2 else 4
    rows = unfilter(raw, width, height, channels)
    pixels = bytearray(width * height * 4)
    source = 0
    for target in range(0, len(pixels), 4):
        pixels[target] = rows[source]
        pixels[target + 1] = rows[source + 1]
        pixels[target + 2] = rows[source + 2]
        pixels[target + 3] = rows[source + 3] if channels == 4 else 255
        source += channels
    return width, height, pixels


def coverage(start, source_size, output_size):
    result = []
    for output in range(output_size):
        begin = output * source_size
        end = (output + 1) * source_size
        first = begin // output_size
        last = (end - 1) // output_size
        spans = []
        for source in range(first, last + 1):
            weight = min(end, (source + 1) * output_size) - max(begin, source * output_size)
            if weight:
                spans.append((start + source, weight))
        result.append(spans)
    return result


def rounded(numerator, denominator):
    return (2 * numerator + denominator) // (2 * denominator)


def scale(width, height, pixels, crop, out_width, out_height):
    left, top, crop_width, crop_height = crop
    columns = coverage(left, crop_width, out_width)
    rows = coverage(top, crop_height, out_height)
    total_weight = crop_width * crop_height
    output = bytearray(out_width * out_height * 4)
    for out_y, y_spans in enumerate(rows):
        for out_x, x_spans in enumerate(columns):
            alpha_sum = 0
            channel_sums = [0, 0, 0]
            for source_y, y_weight in y_spans:
                for source_x, x_weight in x_spans:
                    weight = x_weight * y_weight
                    source = (source_y * width + source_x) * 4
                    alpha = pixels[source + 3] * weight
                    alpha_sum += alpha
                    for channel in range(3):
                        channel_sums[channel] += pixels[source + channel] * alpha
            target = (out_y * out_width + out_x) * 4
            if alpha_sum:
                for channel in range(3):
                    output[target + channel] = rounded(channel_sums[channel], alpha_sum)
                output[target + 3] = rounded(alpha_sum, total_weight)
    return output


def png_chunk(kind, contents):
    checksum = zlib.crc32(kind + contents) & 0xFFFFFFFF
    return struct.pack(">I", len(contents)) + kind + contents + struct.pack(">I", checksum)


def write_png(path, width, height, pixels):
    raw = bytearray()
    stride = width * 4
    for row in range(height):
        raw.append(0)
        raw.extend(pixels[row * stride:(row + 1) * stride])
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    data = SIGNATURE
    data += png_chunk(b"IHDR", header)
    data += png_chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    data += png_chunk(b"IEND", b"")
    temporary = os.fspath(path) + ".tmp"
    try:
        with open(temporary, "wb") as handle:
            handle.write(data)
        os.replace(temporary, path)
    except OSError:
        try:
            os.remove(temporary)
        except FileNotFoundError:
            pass
        raise


def default_crop(kind, width, height):
    if kind == "icon":
        side = min(width, height)
        crop_width = crop_height = side
    else:
        crop_height = min(height, width // 2)
        crop_width = crop_height * 2
    left = (width - crop_width) // 2
    top = (height - crop_height) // 2
    return left, top, crop_width, crop_height


def parse_crop(text):
    try:
        values = tuple(int(value) for value in text.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError("crop must be X,Y,W,H") from None
    if len(values) != 4:
        raise argparse.ArgumentTypeError("crop must be X,Y,W,H")
    return values


def resolve(directory, *names):
    """Follow names below directory, ignoring letter case."""
    path = directory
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


def read_tune(game, tune):
    """Return the rate and the two mono halves of a loading tune."""
    with open(resolve(game, "audio", "config", "BankLkup.dat"), "rb") as handle:
        lookup = handle.read()
    with open(resolve(game, "audio", "config", "PakFiles.dat"), "rb") as handle:
        packs = handle.read()
    if (LOADING_BANK + 1) * LOOKUP_RECORD_BYTES > len(lookup):
        raise ValueError("BankLkup.dat has no loading tune bank")
    pack, offset, data_bytes = struct.unpack_from("<B3xII", lookup, LOADING_BANK * LOOKUP_RECORD_BYTES)
    if (pack + 1) * PACK_RECORD_BYTES > len(packs):
        raise ValueError("PakFiles.dat does not name the loading tune's file")
    record = packs[pack * PACK_RECORD_BYTES:(pack + 1) * PACK_RECORD_BYTES]
    name = record.split(b"\0")[0].decode("ascii", "replace")
    with open(resolve(game, "audio", "sfx", name), "rb") as handle:
        handle.seek(offset)
        header = handle.read(BANK_HEADER_BYTES)
        if len(header) != BANK_HEADER_BYTES:
            raise ValueError("the loading tune bank is cut short")
        count = struct.unpack_from("<H", header, 0)[0]
        if tune < 0 or 2 * tune + 1 >= count:
            raise ValueError(f"tune {tune} is not in the bank; it holds {count // 2}")
        halves = []
        rates = []
        for sound in (2 * tune, 2 * tune + 1):
            start, _, rate, _ = struct.unpack_from("<iiHh", header, 4 + sound * SOUND_RECORD_BYTES)
            end = data_bytes
            if sound + 1 < count:
                end = struct.unpack_from("<i", header, 4 + (sound + 1) * SOUND_RECORD_BYTES)[0]
            if start < 0 or end < start or end > data_bytes or rate == 0:
                raise ValueError("the loading tune bank is not as expected")
            handle.seek(offset + BANK_HEADER_BYTES + start)
            samples = handle.read(end - start)
            if len(samples) != end - start:
                raise ValueError("the loading tune bank is cut short")
            halves.append(samples[:len(samples) & ~1])
            rates.append(rate)
    if rates[0] != rates[1]:
        raise ValueError("the tune's halves have different rates")
    return rates[0], halves[0], halves[1]


def cut_sound(rate, left, right, start, seconds):
    """Interleave a faded piece of two mono sounds."""
    frames = min(len(left), len(right)) // 2
    first = int(round(start * rate))
    count = min(int(round(seconds * rate)), frames - first)
    if first < 0 or count <= 0:
        raise ValueError("the piece lies outside the tune")
    fade = min(int(round(FADE_SECONDS * rate)), count)
    output = bytearray(count * 4)
    for frame in range(count):
        remaining = count - 1 - frame
        for channel, half in enumerate((left, right)):
            value = struct.unpack_from("<h", half, (first + frame) * 2)[0]
            if remaining < fade:
                value = value * remaining // fade
            struct.pack_into("<h", output, frame * 4 + channel * 2, value)
    return count, bytes(output)


def write_wav(path, rate, frames):
    temporary = path + ".tmp"
    try:
        with wave.open(temporary, "wb") as handle:
            handle.setnchannels(2)
            handle.setsampwidth(2)
            handle.setframerate(rate)
            handle.writeframes(frames)
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except FileNotFoundError:
            pass
        raise


def sound_main(options):
    if options.crop is not None:
        raise ValueError("--crop does not apply to the sound")
    rate, left, right = read_tune(options.source, options.tune)
    count, frames = cut_sound(rate, left, right, options.start, options.seconds)
    write_wav(options.output, rate, frames)
    print(f"title-art: wrote {options.output}, {count / rate:.2f} s at {rate} Hz stereo, "
          f"from {options.start:g} s of tune {options.tune}")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=tuple(SIZES) + ("sound",))
    parser.add_argument("source", metavar="SOURCE")
    parser.add_argument("output", metavar="OUT")
    parser.add_argument("--crop", type=parse_crop, metavar="X,Y,W,H")
    parser.add_argument("--tune", type=int, default=0, metavar="N")
    parser.add_argument("--start", type=float, default=0.0, metavar="S")
    parser.add_argument("--seconds", type=float, default=3.0, metavar="S")
    options = parser.parse_args(argv)
    if options.kind == "sound":
        try:
            sound_main(options)
        except (OSError, ValueError) as error:
            reason = error.strerror if isinstance(error, OSError) and error.strerror else str(error)
            print(f"title-art: {reason}", file=sys.stderr)
            return 1
        return 0
    try:
        width, height, pixels = read_png(options.source)
        crop = options.crop or default_crop(options.kind, width, height)
        left, top, crop_width, crop_height = crop
        if crop_width <= 0 or crop_height <= 0:
            raise ValueError("crop is empty")
        if left < 0 or top < 0 or left + crop_width > width or top + crop_height > height:
            raise ValueError("crop reaches outside the picture")
        out_width, out_height = SIZES[options.kind]
        result = scale(width, height, pixels, crop, out_width, out_height)
        write_png(options.output, out_width, out_height, result)
    except (OSError, ValueError) as error:
        reason = error.strerror if isinstance(error, OSError) and error.strerror else str(error)
        print(f"title-art: {reason}", file=sys.stderr)
        return 1
    crop_text = ",".join(str(value) for value in crop)
    print(f"title-art: wrote {options.output}, {out_width} x {out_height}, "
          f"from {crop_text} of {options.source}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
