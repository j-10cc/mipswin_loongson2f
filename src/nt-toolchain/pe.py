"""Read the PE32 and separate DBG records used by the NT 3.51 MIPS media."""

import argparse
import hashlib
import json
import struct
from dataclasses import dataclass
from pathlib import Path


MIPS_R4000 = 0x0166
NATIVE_SUBSYSTEM = 1
HIGHLOW = 3


@dataclass(frozen=True)
class Section:
    name: str
    virtual_size: int
    rva: int
    raw_size: int
    raw_offset: int
    flags: int


def pe_checksum(data, checksum_offset):
    words = data + bytes(len(data) % 2)
    total = 0
    for offset, (word,) in enumerate(struct.iter_unpack("<H", words)):
        if checksum_offset <= 2 * offset < checksum_offset + 4:
            continue
        total += word
        total = (total & 0xFFFF) + (total >> 16)
    return ((total & 0xFFFF) + (total >> 16)) + len(data)


class PE:
    def __init__(self, data):
        self.data = data
        if data[:2] != b"MZ":
            raise ValueError("missing DOS header")
        pe_offset = self.unpack("<I", 0x3C)[0]
        if data[pe_offset:pe_offset + 4] != b"PE\0\0":
            raise ValueError("missing PE signature")
        (self.machine, section_count, self.timestamp, _, _, optional_size,
         self.flags) = self.unpack("<HHIIIHH", pe_offset + 4)
        opt = pe_offset + 24
        if optional_size < 96 or self.unpack("<H", opt)[0] != 0x10B:
            raise ValueError("expected a PE32 optional header")
        self.linker = self.unpack("<BB", opt + 2)
        self.entry = self.unpack("<I", opt + 16)[0]
        self.image_base, self.section_alignment, self.file_alignment = self.unpack("<III", opt + 28)
        self.os_version = self.unpack("<HH", opt + 40)
        self.subsystem_version = self.unpack("<HH", opt + 48)
        self.image_size, self.headers_size, self.checksum = self.unpack("<III", opt + 56)
        self.checksum_offset = opt + 64
        self.subsystem = self.unpack("<H", opt + 68)[0]
        directory_count = min(self.unpack("<I", opt + 92)[0], (optional_size - 96) // 8)
        self.directories = [self.unpack("<II", opt + 96 + 8 * i) for i in range(directory_count)]
        table = opt + optional_size
        self.section_table = data[table:table + 40 * section_count]
        self.sections = []
        for index in range(section_count):
            name, size, rva, raw_size, raw_offset, _, _, _, _, flags = self.unpack(
                "<8sIIIIIIHHI", table + 40 * index
            )
            self.sections.append(Section(name.split(b"\0", 1)[0].decode("ascii"), size, rva,
                                         raw_size, raw_offset, flags))

    def unpack(self, fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(self.data):
            raise ValueError(f"file offset {offset:#x} outside image")
        return struct.unpack_from(fmt, self.data, offset)

    def directory(self, index):
        return self.directories[index] if index < len(self.directories) else (0, 0)

    def offset(self, rva, size):
        if 0 <= rva and rva + size <= min(self.headers_size, len(self.data)):
            return rva
        for section in self.sections:
            displacement = rva - section.rva
            if 0 <= displacement and displacement + size <= section.raw_size:
                offset = section.raw_offset + displacement
                if offset + size <= len(self.data):
                    return offset
        raise ValueError(f"RVA {rva:#x} outside raw image data")

    def read(self, fmt, rva):
        return self.unpack(fmt, self.offset(rva, struct.calcsize(fmt)))

    def string(self, rva):
        start = self.offset(rva, 1)
        try:
            end = self.data.index(0, start, min(start + 4096, len(self.data)))
        except ValueError as exc:
            raise ValueError(f"unterminated PE string at {rva:#x}") from exc
        return self.data[start:end].decode("ascii")

    def imports(self):
        rva, size = self.directory(1)
        result = {}
        for offset in range(0, size - 19, 20):
            lookup, stamp, chain, name, iat = self.read("<IIIII", rva + offset)
            if not (lookup or stamp or chain or name or iat):
                return result
            name = self.string(name)
            symbols = []
            table = lookup or iat
            for index in range(len(self.data) // 4):
                value, = self.read("<I", table + index * 4)
                if value == 0:
                    break
                if value & 0x80000000:
                    symbols.append(value & 0xFFFF)
                else:
                    symbols.append(self.string(value + 2))
            else:
                raise ValueError(f"unterminated import lookup table for {name}")
            result[name] = symbols
        if size:
            raise ValueError("unterminated import directory")
        return result

    def exports(self):
        rva, size = self.directory(0)
        if not size:
            return None, {}
        _, _, _, _, dll, base, _, count, _, names, ordinals = self.read("<IIHHIIIIIII", rva)
        symbols = {}
        for i in range(count):
            name, = self.read("<I", names + 4 * i)
            ordinal, = self.read("<H", ordinals + 2 * i)
            symbols[self.string(name)] = base + ordinal
        return self.string(dll), symbols

    def export_rva(self, ordinal):
        rva, size = self.directory(0)
        if not size:
            raise ValueError("image has no export directory")
        base, count, _, addresses = self.read("<IIII", rva + 16)
        if not base <= ordinal < base + count:
            raise ValueError("export ordinal outside address table")
        return self.read("<I", addresses + 4 * (ordinal - base))[0]

    def relocations(self):
        rva, size = self.directory(5)
        cursor = 0
        while cursor < size:
            page, length = self.read("<II", rva + cursor)
            if length < 8 or length % 2 or cursor + length > size:
                raise ValueError("invalid base relocation block")
            entry = 8
            while entry < length:
                value, = self.read("<H", rva + cursor + entry)
                kind = value >> 12
                yield kind, page + (value & 0xFFF)
                # HIGHADJ uses a second slot for its signed adjustment.
                entry += 4 if kind == 4 else 2
            if entry != length:
                raise ValueError("truncated HIGHADJ pair")
            cursor += length

    def file_version(self):
        resource, size = self.directory(2)
        if not size:
            return None
        start = self.offset(resource, size)
        signature = b"\xbd\x04\xef\xfe\x00\x00\x01\x00"
        fixed = self.data.find(signature, start, start + size)
        if fixed == -1 or fixed + 52 > start + size:
            return None
        minor, major, revision, build = self.unpack("<HHHH", fixed + 8)
        return major, minor, build, revision


def match_dbg(image, data):
    fields = struct.unpack_from("<4H10I", data)
    if fields[0] != 0x4944:
        raise ValueError("invalid separate DBG magic")
    _, _, machine, flags, timestamp, checksum, base, size, count, exports, directory_size, alignment, _, _ = fields
    section_end = 48 + 40 * count
    start = section_end + exports
    end = start + directory_size
    if end > len(data) or directory_size % 28:
        raise ValueError("invalid DBG directory size")
    debug_types = {}
    for _, _, _, _, kind, length, _, offset in struct.iter_unpack("<IIHHIIII", data[start:end]):
        if offset + length > len(data):
            raise ValueError("DBG record points outside the file")
        debug_types[kind] = length
    return {
        "machine": machine == image.machine,
        "characteristics": flags == image.flags,
        "timestamp": timestamp == image.timestamp,
        "checksum": checksum == image.checksum,
        "image_base": base == image.image_base,
        "image_size": size == image.image_size,
        "section_alignment": alignment == image.section_alignment,
        "section_headers": data[48:section_end] == image.section_table,
        "debug_types": debug_types,
    }


def describe(path, debug=None):
    data = path.read_bytes()
    image = PE(data)
    dll, exports = image.exports()
    report = {
        "sha256": hashlib.sha256(data).hexdigest(),
        "machine": f"0x{image.machine:04x}",
        "entry_rva": f"0x{image.entry:x}",
        "image_base": f"0x{image.image_base:x}",
        "image_size": f"0x{image.image_size:x}",
        "timestamp": f"0x{image.timestamp:x}",
        "checksum": f"0x{image.checksum:x}",
        "checksum_valid": pe_checksum(data, image.checksum_offset) == image.checksum,
        "file_version": image.file_version(),
        "imports": image.imports(),
        "export_name": dll,
        "exports": exports,
        "relocation_types": sorted({kind for kind, _ in image.relocations()}),
    }
    if debug:
        symbols = debug.read_bytes()
        report["dbg_sha256"] = hashlib.sha256(symbols).hexdigest()
        report["dbg"] = match_dbg(image, symbols)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--dbg", type=Path)
    args = parser.parse_args()
    print(json.dumps(describe(args.image, args.dbg), indent=2))
