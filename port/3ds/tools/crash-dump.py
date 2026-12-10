#!/usr/bin/env python3
"""Decode an ARM11 exception dump and resolve its code addresses."""

import argparse
import contextlib
import io
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

MAGIC = (0xDEADC0DE, 0xDEADCAFE)
HEADER_BYTES = 40
REGISTER_NAMES = (
    "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12",
    "sp", "lr", "pc", "cpsr", "dfsr", "ifsr", "far", "fpexc", "fpinst", "fpinst2",
)
EXCEPTION_KINDS = ("FIQ", "undefined instruction", "prefetch abort", "data abort")
ADDR2LINE = "arm-none-eabi-addr2line"


def decode(data: bytes) -> dict:
    if len(data) < HEADER_BYTES:
        raise ValueError(f"short header: {len(data)} bytes, need {HEADER_BYTES}")
    if struct.unpack_from("<2I", data) != MAGIC:
        raise ValueError("wrong magic words")
    version, processor, kind, total, register_bytes, code_bytes, stack_bytes, additional_bytes = struct.unpack_from(
        "<8I", data, 8)
    expected = HEADER_BYTES + register_bytes + code_bytes + stack_bytes + additional_bytes
    code_at = HEADER_BYTES + register_bytes
    stack_at = code_at + code_bytes
    additional_at = stack_at + stack_bytes
    additional_declared = cut = None
    if register_bytes % 4:
        raise ValueError("register size is not a whole number of words")
    if register_bytes < 17 * 4:
        raise ValueError("register area ends before cpsr")
    if total != expected:
        if len(data) != total or not additional_at <= len(data) < expected:
            raise ValueError(f"total size {total} does not match areas {expected}")
        additional_declared = additional_bytes
        additional_bytes = len(data) - additional_at
    elif len(data) != total:
        if len(data) > total or stack_at > len(data):
            raise ValueError(f"total size {total} does not match file size {len(data)}")
        cut = (len(data), total)
        stack_bytes = min(stack_bytes, (len(data) - stack_at) // 4 * 4)
        additional_at = stack_at + stack_bytes
        additional_bytes = 0

    register_count = register_bytes // 4
    registers = list(struct.unpack_from(f"<{register_count}I", data, HEADER_BYTES))
    additional = data[additional_at:additional_at + additional_bytes]
    number = processor & 0xFFFF
    process = title = None
    if number == 11 and len(additional) >= 16:
        process = additional[:8].split(b"\0", 1)[0].decode("ascii", "replace")
        title = struct.unpack_from("<Q", additional, 8)[0]
    decoded = {
        "version": (version >> 16, version & 0xFFFF),
        "processor": number,
        "core": processor >> 16,
        "kind": kind,
        "exception": EXCEPTION_KINDS[kind] if kind < len(EXCEPTION_KINDS) else str(kind),
        "total_size": total,
        "registers": registers,
        "code": data[code_at:stack_at],
        "stack": data[stack_at:additional_at],
        "additional": additional,
        "process": process,
        "title": title,
    }
    if additional_declared is not None:
        decoded["additional_declared"] = additional_declared
    if cut is not None:
        decoded["cut"] = cut
    return decoded


def text_section(elf_path) -> (int, int, bytes):
    with open(elf_path, "rb") as handle:
        data = handle.read()
    if len(data) < 52:
        raise ValueError("short ELF header")
    header = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    ident = header[0]
    if ident[:4] != b"\x7fELF" or ident[4] != 1 or ident[5] != 1:
        raise ValueError("not a little-endian ELF32 file")
    section_at, entry_size, count, names_index = header[6], header[11], header[12], header[13]
    if entry_size < 40 or section_at + entry_size * count > len(data) or names_index >= count:
        raise ValueError("invalid ELF section table")

    def section(index):
        return struct.unpack_from("<IIIIIIIIII", data, section_at + index * entry_size)

    names_header = section(names_index)
    names_at, names_size = names_header[4], names_header[5]
    if names_at + names_size > len(data):
        raise ValueError("invalid ELF section names")
    names = data[names_at:names_at + names_size]
    for index in range(count):
        item = section(index)
        name_at = item[0]
        if name_at >= len(names):
            continue
        end = names.find(b"\0", name_at)
        if end < 0:
            continue
        if names[name_at:end] == b".text":
            address, offset, size = item[3], item[4], item[5]
            if offset + size > len(data):
                raise ValueError("ELF .text section exceeds the file")
            return address, size, data[offset:offset + size]
    raise ValueError("ELF has no .text section")


def is_call(instruction):
    return ((instruction & 0x0F000000) == 0x0B000000
            or (instruction & 0xFE000000) == 0xFA000000
            or (instruction & 0x0FFFFFF0) == 0x012FFF30)


def likely_returns(stack: bytes, sp: int, address: int, size: int, code: bytes) -> list:
    found = []
    for offset in range(0, len(stack) - 3, 4):
        word = struct.unpack_from("<I", stack, offset)[0]
        instruction_at = word - 4 - address
        if not address <= word < address + size or not 0 <= instruction_at <= len(code) - 4:
            continue
        instruction = struct.unpack_from("<I", code, instruction_at)[0]
        if is_call(instruction):
            found.append((offset, word))
    return found


def addr2line_program(given=None):
    if given:
        return given
    for variable, suffix in (("DEVKITARM", "bin"), ("DEVKITPRO", "devkitARM/bin")):
        root = os.environ.get(variable)
        if root:
            program = shutil.which(str(Path(root) / suffix / ADDR2LINE))
            if program:
                return program
    return shutil.which(ADDR2LINE)


def raw_addresses(addresses):
    return [hex(address) for address in addresses]


def resolve(addresses, elf_path, addr2line=None, run=subprocess.run) -> list[str]:
    addresses = list(addresses)
    if not addresses:
        return []
    program = addr2line_program(addr2line)
    if program is None:
        print(f"{ADDR2LINE} not found; showing raw addresses")
        return raw_addresses(addresses)
    command = [program, "-e", str(elf_path), "-f", "-C", "-i", "-a"] + raw_addresses(addresses)
    try:
        result = run(command, capture_output=True, text=True)
    except OSError:
        print(f"{ADDR2LINE} could not run; showing raw addresses")
        return raw_addresses(addresses)
    if result.returncode:
        print(f"{ADDR2LINE} failed; showing raw addresses")
        return raw_addresses(addresses)

    blocks, current = [], None
    for line in result.stdout.splitlines():
        if line.startswith("0x"):
            current = []
            blocks.append(current)
        elif current is not None and line.strip():
            current.append(line.strip())
    resolved = [" | ".join(block) for block in blocks]
    if len(resolved) != len(addresses):
        print(f"{ADDR2LINE} returned an incomplete answer; showing raw addresses")
        return raw_addresses(addresses)
    return [text or raw for text, raw in zip(resolved, raw_addresses(addresses))]


def title_number(text):
    if len(text) != 16:
        raise argparse.ArgumentTypeError("give exactly 16 hexadecimal digits")
    try:
        return int(text, 16)
    except ValueError:
        raise argparse.ArgumentTypeError("give exactly 16 hexadecimal digits") from None


def address_line(name, address, resolution=None):
    line = f"{name} 0x{address:08X}"
    if resolution is not None and resolution != hex(address):
        line += f" {resolution}"
    return line


def print_dump(path, decoded, options, text=None):
    print(f"== {path} ({decoded['total_size']} bytes) ==")
    major, minor = decoded["version"]
    print(f"version {major}.{minor}")
    print(f"processor {decoded['processor']} core {decoded['core']}")
    print(f"exception {decoded['exception']}")
    if "additional_declared" in decoded:
        print(f"additional area: header says {decoded['additional_declared']} bytes, {len(decoded['additional'])} present")
    if "cut" in decoded:
        print(f"cut file: {decoded['cut'][0]} of {decoded['cut'][1]} bytes")
    if decoded["process"] is not None:
        print(f"process name {decoded['process']}")
        print(f"title id {decoded['title']:016X}")
    if options.title is not None and decoded["title"] != options.title:
        print("other process: not this title")
        return

    registers = decoded["registers"]
    for index, value in enumerate(registers):
        name = REGISTER_NAMES[index] if index < len(REGISTER_NAMES) else str(index)
        end = "\n" if index % 4 == 3 or index + 1 == len(registers) else ""
        print(f"  {name:>7} {value:08X}", end=end)
    if decoded["kind"] == 3 and len(registers) >= 20:
        access = "write" if registers[17] & (1 << 11) else "read"
        print(f"fault address 0x{registers[19]:08X} ({access})")

    pc, lr, cpsr = registers[15], registers[14], registers[16]
    thumb = bool(cpsr & 0x20)
    if text is None:
        print(address_line("pc", pc))
        print(address_line("lr", lr))
    else:
        address, size, code = text
        returns = [] if thumb else likely_returns(decoded["stack"], registers[13], address, size, code)
        resolved = resolve([pc, lr] + [word for _, word in returns], options.elf, options.addr2line)
        print(address_line("pc", pc, resolved[0]))
        print(address_line("lr", lr, resolved[1]))
        if thumb:
            print("thumb state: return addresses not checked")
        else:
            print("likely return addresses (not a certain call chain)")
            for (offset, word), resolution in zip(returns, resolved[2:]):
                suffix = "" if resolution == hex(word) else f" {resolution}"
                print(f"sp+0x{offset:04X} {word:08X}{suffix}")
    if thumb and text is None:
        print("thumb state: return addresses not checked")


def page(path, elf=None, addr2line=None, title=None):
    options = argparse.Namespace(elf=elf, addr2line=addr2line, title=title)
    output = io.StringIO()
    with contextlib.redirect_stdout(output):
        text = None
        if elf:
            try:
                text = text_section(elf)
            except (OSError, ValueError) as error:
                print(f"crash-dump: {elf}: {error}")
                return output.getvalue(), False
        try:
            decoded = decode(Path(path).read_bytes())
        except (OSError, ValueError) as error:
            reason = error.strerror if isinstance(error, OSError) and error.strerror else str(error)
            print(f"{path}: not a readable dump: {reason}")
            return output.getvalue(), False
        print_dump(path, decoded, options, text)
    return output.getvalue(), True


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dumps", nargs="+", metavar="DUMP")
    parser.add_argument("--elf", help="ELF of the build")
    parser.add_argument("--addr2line", metavar="PATH", help="addr2line program")
    parser.add_argument("--title", type=title_number, metavar="HEX16", help="expected title id")
    options = parser.parse_args(argv)

    text = None
    if options.elf:
        try:
            text = text_section(options.elf)
        except (OSError, ValueError) as error:
            print(f"crash-dump: {options.elf}: {error}", file=sys.stderr)
            return 1
    failed = False
    for name in options.dumps:
        text, ok = page(name, options.elf, options.addr2line, options.title)
        print(text, end="")
        failed |= not ok
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
