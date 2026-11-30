#!/usr/bin/env python3
"""YLPK Self-Extracting PE Overlay Packer & Extractor for YLSETUP.EXE.

Appends an LZSS-compressed, CRC32-verified YLPK8089 payload archive to the end of
YLSETUP.EXE and updates its PE32 checksum so YLSETUP.EXE runs as a single standalone
installer binary with zero external files required.
"""
from __future__ import annotations
import argparse
import struct
import zlib
from pathlib import Path
from pe import PE, pe_checksum

YLPK_MAGIC = b"YLPK8089"
YLPK_VERSION = 1
YLPK_ENTRY_FMT = "<32s4I"
YLPK_ENTRY_SIZE = struct.calcsize(YLPK_ENTRY_FMT)   # 48 bytes
YLPK_TRAILER_FMT = "<8s4I"
YLPK_TRAILER_SIZE = struct.calcsize(YLPK_TRAILER_FMT)  # 24 bytes


def lzss_compress(data: bytes) -> bytes:
    """Fast hash-indexed LZSS compressor: 12-bit dist (1..4096), 4-bit len (3..18)."""
    n = len(data)
    out = bytearray()
    head: dict[bytes, list[int]] = {}
    i = 0
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            best_len = 0
            best_dist = 0
            if i + 3 <= n:
                key = data[i:i + 3]
                cands = head.get(key)
                if cands:
                    max_ml = min(18, n - i)
                    for pos in reversed(cands[-32:]):
                        dist = i - pos
                        if dist > 4096:
                            break
                        if dist <= 0:
                            continue
                        ml = 3
                        while ml < max_ml and data[pos + ml] == data[i + ml]:
                            ml += 1
                        if ml > best_len:
                            best_len = ml
                            best_dist = dist
                            if ml == max_ml:
                                break
            if best_len >= 3:
                flags |= (1 << bit)
                d = best_dist - 1
                b0 = ((d >> 4) & 0xF0) | (best_len - 3)
                b1 = d & 0xFF
                out.append(b0)
                out.append(b1)
                for k in range(i, min(i + best_len, n - 2)):
                    h = head.setdefault(data[k:k + 3], [])
                    h.append(k)
                    if len(h) > 64:
                        del h[:-32]
                i += best_len
            else:
                out.append(data[i])
                if i + 3 <= n:
                    h = head.setdefault(data[i:i + 3], [])
                    h.append(i)
                    if len(h) > 64:
                        del h[:-32]
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def lzss_decompress(src: bytes, raw_size: int) -> bytes:
    out = bytearray()
    si = 0
    sn = len(src)
    while len(out) < raw_size:
        if si >= sn:
            raise ValueError("Truncated LZSS stream (flag)")
        fl = src[si]
        si += 1
        for bit in range(8):
            if len(out) >= raw_size:
                break
            if (fl & (1 << bit)) == 0:
                if si >= sn:
                    raise ValueError("Truncated LZSS stream (literal)")
                out.append(src[si])
                si += 1
            else:
                if si + 1 >= sn:
                    raise ValueError("Truncated LZSS stream (match)")
                b0 = src[si]
                b1 = src[si + 1]
                si += 2
                dist = (((b0 >> 4) << 8) | b1) + 1
                mlen = (b0 & 0x0F) + 3
                if dist > len(out):
                    raise ValueError(f"Bad LZSS distance {dist} > {len(out)}")
                for _ in range(mlen):
                    out.append(out[-dist])
                    if len(out) >= raw_size:
                        break
    return bytes(out)


def pack_overlay(exe_path: Path, items: list[tuple[str, Path]], out_path: Path) -> None:
    base = bytearray(exe_path.read_bytes())
    # Align overlay start to 16 bytes
    while len(base) & 15:
        base.append(0)

    entries_bin = bytearray()
    count = 0
    for key, src_path in items:
        raw = src_path.read_bytes()
        packed = lzss_compress(raw)
        # Round-trip self-check
        dec = lzss_decompress(packed, len(raw))
        assert dec == raw, f"LZSS round-trip mismatch for {key}"
        crc = zlib.crc32(raw) & 0xFFFFFFFF
        data_off = len(base)
        base.extend(packed)
        while len(base) & 3:
            base.append(0)
        kb = key.encode("ascii")
        assert len(kb) < 32, f"Key too long: {key}"
        entries_bin.extend(struct.pack(YLPK_ENTRY_FMT, kb, data_off, len(packed), len(raw), crc))
        count += 1

    table_off = len(base)
    base.extend(entries_bin)
    table_crc = zlib.crc32(entries_bin) & 0xFFFFFFFF
    base.extend(struct.pack(YLPK_TRAILER_FMT, YLPK_MAGIC, YLPK_VERSION, count, table_off, table_crc))

    pe = PE(bytes(base))
    struct.pack_into("<I", base, pe.checksum_offset, pe_checksum(bytes(base), pe.checksum_offset))
    out_path.write_bytes(base)
    print(f"YLPK packed {count} files into {out_path} ({len(base)} bytes, PE csum=0x{PE(bytes(base)).checksum:x})")


def extract_all(exe_path: Path) -> dict[str, bytes]:
    data = exe_path.read_bytes()
    if len(data) < YLPK_TRAILER_SIZE:
        raise ValueError("File too small for YLPK trailer")
    magic, ver, count, table_off, table_crc = struct.unpack_from(
        YLPK_TRAILER_FMT, data, len(data) - YLPK_TRAILER_SIZE
    )
    if magic != YLPK_MAGIC or ver != YLPK_VERSION:
        raise ValueError(f"Invalid YLPK trailer: {magic!r} v{ver}")
    table_bytes = data[table_off:table_off + count * YLPK_ENTRY_SIZE]
    if (zlib.crc32(table_bytes) & 0xFFFFFFFF) != table_crc:
        raise ValueError("YLPK table CRC32 mismatch")
    out: dict[str, bytes] = {}
    for i in range(count):
        kb, data_off, packed_sz, raw_sz, crc = struct.unpack_from(YLPK_ENTRY_FMT, table_bytes, i * YLPK_ENTRY_SIZE)
        name = kb.split(b"\x00", 1)[0].decode("ascii")
        raw = lzss_decompress(data[data_off:data_off + packed_sz], raw_sz)
        if (zlib.crc32(raw) & 0xFFFFFFFF) != crc:
            raise ValueError(f"YLPK payload CRC32 mismatch for {name}")
        out[name] = raw
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True, help="Input YLSETUP.EXE PE32 binary")
    ap.add_argument("--out", required=True, help="Output self-contained YLSETUP.EXE")
    ap.add_argument("--add", action="append", default=[], help="KEY=PATH payload entry")
    args = ap.parse_args()
    items = []
    for spec in args.add:
        k, p = spec.split("=", 1)
        items.append((k, Path(p)))
    pack_overlay(Path(args.exe), items, Path(args.out))


if __name__ == "__main__":
    main()
