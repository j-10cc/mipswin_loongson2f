#!/usr/bin/env python3
"""NT 4.0 MIPS GUI Icon Injector & YLPK8089 v2 Self-Extracting PE Overlay Packer.

1. `inject-icon`: Appends a valid Win32 32x32 16-color `.rsrc` icon section (`RT_ICON` +
   `RT_GROUP_ICON`, ID=1) to `YLSETUP.EXE` (`setup`) or `YLPANEL.EXE` (`panel`) without
   modifying NT 3.51's `nt-toolchain/build_nt_driver.py`.
2. `pack`: Appends an RFC 1951 raw-DEFLATE + TTF-table BasePatch (`YLPK8089` v2) archive
   to `YLSETUP.EXE`, round-trip decompressing and CRC32-verifying every single entry
   (including reconstructing `NSIMSUN.TTF` byte-for-byte from `SIMSUN.TTF` in <1 KB!),
   then updates the PE32 header checksum.
"""
from __future__ import annotations
import argparse
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "nt-toolchain"))
from pe import PE, pe_checksum  # noqa: E402

YLPK_MAGIC = b"YLPK8089"
YLPK_VERSION = 2
YLPK_FLAG_DEFLATE = 0
YLPK_FLAG_TTF_PATCH = 1  # DEFLATE-compressed op-stream reconstructing target from base_idx

# struct YLPK_ENTRY_V2 { char name[32]; uint32_t data_off, packed_size, raw_size, crc32, flags, base_idx; } -> 56 B
YLPK_ENTRY_FMT = "<32s6I"
YLPK_ENTRY_SIZE = struct.calcsize(YLPK_ENTRY_FMT)
YLPK_TRAILER_FMT = "<8s4I"
YLPK_TRAILER_SIZE = struct.calcsize(YLPK_TRAILER_FMT)


def build_icon_rsrc(kind: str, rsrc_rva: int) -> bytes:
    """Builds a valid PE32 .rsrc section containing a 32x32 16-color Win32 icon (ID=1)."""
    pal = [
        (0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0),
        (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
        (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
        (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255),
    ]
    px = [[-1] * 32 for _ in range(32)]
    if kind == "setup":
        for y in range(2, 22):
            for x in range(2, 24):
                px[y][x] = 0 if (y in (2, 21) or x in (2, 23)) else (15 if (y == 3 or x == 3) else 7)
        for y in range(5, 18):
            for x in range(5, 21):
                px[y][x] = 0 if (y == 5 or x == 5) else 6
        for y in range(8, 15):
            for x in range(9, 17):
                px[y][x] = 11 if (x + y) % 2 == 0 else 3
        for y in range(22, 25):
            for x in range(9, 17):
                px[y][x] = 8
        for x in range(6, 20):
            px[25][x] = 7
            px[26][x] = 0
        for y in range(13, 30):
            for x in range(14, 30):
                if y == 13 and x == 29:
                    continue
                px[y][x] = 0 if (y in (13, 29) or x in (14, 29)) else (12 if y < 22 else 4)
        for y in range(14, 20):
            for x in range(18, 26):
                px[y][x] = 7 if x != 23 else 0
        for y in range(22, 29):
            for x in range(17, 27):
                px[y][x] = 15 if y != 24 else 8
    else:
        for y in range(3, 20):
            for x in range(4, 28):
                px[y][x] = 0 if (y in (3, 19) or x in (4, 27)) else (15 if (y == 4 or x == 5) else 7)
        for y in range(6, 17):
            for x in range(7, 25):
                px[y][x] = 4 if y < 9 else 6
        for row_y, knob_x in [(10, 14), (13, 19), (15, 11)]:
            for x in range(9, 23):
                px[row_y][x] = 15
            px[row_y - 1][knob_x] = 11
            px[row_y][knob_x] = 11
            px[row_y + 1][knob_x] = 11
        for dy in range(9):
            y = 20 + dy
            xl = max(1, 4 - dy // 2)
            xr = min(30, 27 + dy // 2)
            for x in range(xl, xr + 1):
                if y >= 27 or x in (xl, xr):
                    px[y][x] = 0 if y == 28 or x in (xl, xr) else 8
                else:
                    px[y][x] = 15 if dy == 0 else (
                        8 if (x + y) % 2 == 0 and 22 <= y <= 25 and xl + 2 < x < xr - 2 else 7
                    )
        px[26][25] = 10
        px[26][26] = 10

    pal_bytes = b"".join(struct.pack("<BBBB", b, g, r, 0) for r, g, b in pal)

    xor_bits = bytearray()
    and_bits = bytearray()
    for y in range(31, -1, -1):
        for x in range(0, 32, 2):
            c0 = 0 if px[y][x] < 0 else px[y][x]
            c1 = 0 if px[y][x + 1] < 0 else px[y][x + 1]
            xor_bits.append(((c0 & 15) << 4) | (c1 & 15))
        mask_row = 0
        for x in range(32):
            if px[y][x] < 0:
                mask_row |= (1 << (31 - x))
        and_bits += struct.pack(">I", mask_row)

    dib32 = struct.pack("<IIIHHIIIIII", 40, 32, 64, 1, 4, 0, 640, 0, 0, 16, 16) + pal_bytes + bytes(xor_bits) + bytes(and_bits)
    assert len(dib32) == 744

    # Dedicated crisp 16x16 small icon for NT 4.0 Win32 4.0 titlebar & taskbar button
    px16 = [[-1] * 16 for _ in range(16)]
    if kind == "setup":
        for y in range(1, 11):
            for x in range(1, 12):
                px16[y][x] = 0 if (y in (1, 10) or x in (1, 11)) else (6 if 3 <= y <= 8 and 3 <= x <= 9 else 7)
        px16[5][5] = 11; px16[5][6] = 11; px16[6][5] = 11; px16[6][6] = 11
        for x in range(3, 10):
            px16[11][x] = 8
        for y in range(6, 15):
            for x in range(7, 15):
                if y == 6 and x == 14:
                    continue
                px16[y][x] = 0 if (y in (6, 14) or x in (7, 14)) else (12 if y < 11 else 15)
        px16[7][9] = 7; px16[7][10] = 7; px16[8][9] = 7; px16[8][10] = 7
    else:
        for y in range(1, 10):
            for x in range(2, 14):
                px16[y][x] = 0 if (y in (1, 9) or x in (2, 13)) else (4 if y == 3 else (6 if 4 <= y <= 8 and 3 <= x <= 12 else 7))
        px16[5][6] = 11; px16[7][9] = 11
        for y in range(10, 15):
            for x in range(1, 15):
                px16[y][x] = 0 if (y in (10, 14) or x in (1, 14)) else 7
        px16[12][12] = 10

    xor16 = bytearray()
    and16 = bytearray()
    for y in range(15, -1, -1):
        for x in range(0, 16, 2):
            c0 = 0 if px16[y][x] < 0 else px16[y][x]
            c1 = 0 if px16[y][x + 1] < 0 else px16[y][x + 1]
            xor16.append(((c0 & 15) << 4) | (c1 & 15))
        mask16 = 0
        for x in range(16):
            if px16[y][x] < 0:
                mask16 |= (1 << (31 - x))
        and16 += struct.pack(">I", mask16)

    dib16 = struct.pack("<IIIHHIIIIII", 40, 16, 32, 1, 4, 0, 192, 0, 0, 16, 16) + pal_bytes + bytes(xor16) + bytes(and16)
    assert len(dib16) == 296

    grp = (
        struct.pack("<HHH", 0, 1, 2)
        + struct.pack("<BBBBHHIH", 32, 32, 16, 0, 1, 4, len(dib32), 1)
        + struct.pack("<BBBBHHIH", 16, 16, 16, 0, 1, 4, len(dib16), 2)
    )
    assert len(grp) == 34

    rsrc = bytearray()
    # Root dir (0x00, 32 B): RT_ICON (3) -> 0x20, RT_GROUP_ICON (14) -> 0x40
    rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 2)
    rsrc += struct.pack("<II", 3, 0x80000020)
    rsrc += struct.pack("<II", 14, 0x80000040)
    # RT_ICON dir (0x20, 32 B): ID 1 -> 0x58, ID 2 -> 0x70
    rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 2)
    rsrc += struct.pack("<II", 1, 0x80000058)
    rsrc += struct.pack("<II", 2, 0x80000070)
    # RT_GROUP_ICON dir (0x40, 24 B): ID 1 -> 0x88
    rsrc += struct.pack("<IIHHHHII", 0, 0, 0, 0, 0, 1, 1, 0x80000088)
    # Language dirs (0x58, 0x70, 0x88 -> data entries at 0xA0, 0xB0, 0xC0)
    rsrc += struct.pack("<IIHHHHII", 0, 0, 0, 0, 0, 1, 0, 0x000000A0)
    rsrc += struct.pack("<IIHHHHII", 0, 0, 0, 0, 0, 1, 0, 0x000000B0)
    rsrc += struct.pack("<IIHHHHII", 0, 0, 0, 0, 0, 1, 0, 0x000000C0)
    # Data entries (0xA0..0xD0)
    off32 = 0xD0
    off16 = off32 + len(dib32)
    offgrp = off16 + len(dib16)
    rsrc += struct.pack("<IIII", rsrc_rva + off32, len(dib32), 0, 0)
    rsrc += struct.pack("<IIII", rsrc_rva + off16, len(dib16), 0, 0)
    rsrc += struct.pack("<IIII", rsrc_rva + offgrp, len(grp), 0, 0)
    assert len(rsrc) == 0xD0
    rsrc += dib32 + dib16 + grp
    return bytes(rsrc)


def inject_icon_section(pe_path: Path, kind: str) -> None:
    pe = bytearray(pe_path.read_bytes())
    pe_off, = struct.unpack_from("<I", pe, 0x3C)
    nsec, = struct.unpack_from("<H", pe, pe_off + 6)
    optsz, = struct.unpack_from("<H", pe, pe_off + 20)
    opt = pe_off + 24
    sh = opt + optsz
    headers_sz, = struct.unpack_from("<I", pe, opt + 60)
    assert sh + (nsec + 1) * 40 <= headers_sz, "Not enough PE header space for .rsrc section"

    last_vsz, last_rva = struct.unpack_from("<2I", pe, sh + (nsec - 1) * 40 + 8)
    rsrc_rva = (last_rva + last_vsz + 4095) & ~4095
    rsrc = build_icon_rsrc(kind, rsrc_rva)
    rsrc_rsz = (len(rsrc) + 511) & ~511

    file_align_pad = (-len(pe)) & 511
    if file_align_pad:
        pe += bytes(file_align_pad)

    struct.pack_into(
        "<8sIIIIIIHHI", pe, sh + nsec * 40,
        b".rsrc\0\0\0", len(rsrc), rsrc_rva, rsrc_rsz, len(pe), 0, 0, 0, 0, 0x40000040
    )
    pe += rsrc + bytes(rsrc_rsz - len(rsrc))
    struct.pack_into("<H", pe, pe_off + 6, nsec + 1)
    init_data_sz, = struct.unpack_from("<I", pe, opt + 8)
    struct.pack_into("<I", pe, opt + 8, init_data_sz + rsrc_rsz)
    # Mark OS=4.0, Image=4.0, Subsystem=4.0 so NT 4.0 enables native Win32 4.0 3D UI (WFWIN40COMPAT)!
    struct.pack_into("<6H", pe, opt + 40, 4, 0, 4, 0, 4, 0)
    struct.pack_into("<I", pe, opt + 56, (rsrc_rva + len(rsrc) + 4095) & ~4095)
    # Commit 128 KiB stack upfront so freestanding MIPS frames without __chkstk never skip the guard page
    struct.pack_into("<I", pe, opt + 76, 0x20000)
    struct.pack_into("<II", pe, opt + 96 + 8 * 2, rsrc_rva, len(rsrc))
    struct.pack_into("<I", pe, opt + 64, 0)
    struct.pack_into("<I", pe, opt + 64, pe_checksum(bytes(pe), opt + 64))
    pe_path.write_bytes(pe)


def raw_deflate(data: bytes) -> bytes:
    co = zlib.compressobj(6, zlib.DEFLATED, -15)
    return co.compress(data) + co.flush()


def raw_inflate(data: bytes) -> bytes:
    return zlib.decompress(data, -15)


def build_ttf_patch(base_ttf: bytes, target_ttf: bytes) -> bytes:
    """Encodes target_ttf as a compact sequence of copy/literal ops against base_ttf."""
    _, n1 = struct.unpack_from(">IH", base_ttf, 0)
    t1 = {
        struct.unpack_from(">4s", base_ttf, 12 + 16 * i)[0]: struct.unpack_from(">2I", base_ttf, 20 + 16 * i)
        for i in range(n1)
    }
    _, n2 = struct.unpack_from(">IH", target_ttf, 0)
    spans: list[tuple[int, int, int]] = []
    for i in range(n2):
        tag, _, o2, l2 = struct.unpack_from(">4sIII", target_ttf, 12 + 16 * i)
        if tag in t1:
            o1, l1 = t1[tag]
            common = min(l1, l2)
            if common > 0 and base_ttf[o1 : o1 + common] == target_ttf[o2 : o2 + common]:
                spans.append((o2, o2 + common, o1))
            elif l1 == l2 and l1 >= 4096:
                # Copy large shared tail (e.g. CJK glyf/loca suffix when only ASCII prefix changed)
                b1 = base_ttf[o1 : o1 + l1]
                b2 = target_ttf[o2 : o2 + l2]
                lo, hi = 0, l1
                while lo < hi:
                    mid = (lo + hi) // 2
                    if b1[mid:] == b2[mid:]:
                        hi = mid
                    else:
                        lo = mid + 1
                if l1 - lo >= 4096:
                    spans.append((o2 + lo, o2 + l2, o1 + lo))
    spans.sort()

    ops = bytearray()
    cur = 0
    for a, b, s1o in spans:
        if a < cur:
            continue
        if a > cur:
            lit = target_ttf[cur:a]
            ops += struct.pack("<BII", 0, 0, len(lit)) + lit
        ops += struct.pack("<BII", 1, s1o, b - a)
        cur = b
    if cur < len(target_ttf):
        lit = target_ttf[cur:]
        ops += struct.pack("<BII", 0, 0, len(lit)) + lit
    return bytes(ops)


def apply_ttf_patch(base_ttf: bytes, ops: bytes, expected_len: int) -> bytes:
    out = bytearray()
    oi = 0
    n = len(ops)
    while oi < n:
        if oi + 9 > n:
            raise ValueError("Truncated TTF patch header")
        kind, src_off, ln = struct.unpack_from("<BII", ops, oi)
        oi += 9
        if kind == 0:
            if oi + ln > n:
                raise ValueError("Truncated TTF patch literal")
            out += ops[oi : oi + ln]
            oi += ln
        elif kind == 1:
            if src_off + ln > len(base_ttf):
                raise ValueError("TTF patch copy out of bounds")
            out += base_ttf[src_off : src_off + ln]
        else:
            raise ValueError(f"Unknown TTF patch kind {kind}")
    if len(out) != expected_len:
        raise ValueError(f"TTF patch output length {len(out)} != {expected_len}")
    return bytes(out)


def pack_overlay(exe_path: Path, items: list[tuple[str, Path, str | None]], out_path: Path) -> None:
    base = bytearray(exe_path.read_bytes())
    while len(base) & 15:
        base.append(0)

    raw_by_key: dict[str, bytes] = {}
    idx_by_key: dict[str, int] = {}
    entries_bin = bytearray()
    count = 0

    for key, src_path, patch_base_key in items:
        raw = src_path.read_bytes()
        crc = zlib.crc32(raw) & 0xFFFFFFFF
        raw_by_key[key.upper()] = raw
        idx_by_key[key.upper()] = count

        if patch_base_key is not None:
            bkey = patch_base_key.upper()
            base_raw = raw_by_key[bkey]
            base_idx = idx_by_key[bkey]
            ops = build_ttf_patch(base_raw, raw)
            packed = raw_deflate(ops)
            dec_ops = raw_inflate(packed)
            rec = apply_ttf_patch(base_raw, dec_ops, len(raw))
            assert rec == raw, f"TTF patch round-trip mismatch for {key}"
            flags = YLPK_FLAG_TTF_PATCH
            # Store ops length in upper/verify via reconstruct: we pass ops_len at start of ops!
            ops_with_hdr = struct.pack("<I", len(ops)) + ops
            packed = raw_deflate(ops_with_hdr)
            dec_hdr_ops = raw_inflate(packed)
            ops_len, = struct.unpack_from("<I", dec_hdr_ops, 0)
            assert ops_len == len(ops) and apply_ttf_patch(base_raw, dec_hdr_ops[4:], len(raw)) == raw
        else:
            packed = raw_deflate(raw)
            assert raw_inflate(packed) == raw, f"DEFLATE round-trip mismatch for {key}"
            flags = YLPK_FLAG_DEFLATE
            base_idx = 0xFFFFFFFF

        data_off = len(base)
        base.extend(packed)
        while len(base) & 3:
            base.append(0)

        kb = key.encode("ascii")
        assert len(kb) < 32, f"Key too long: {key}"
        entries_bin.extend(
            struct.pack(YLPK_ENTRY_FMT, kb, data_off, len(packed), len(raw), crc, flags, base_idx)
        )
        count += 1

    table_off = len(base)
    base.extend(entries_bin)
    table_crc = zlib.crc32(entries_bin) & 0xFFFFFFFF
    base.extend(struct.pack(YLPK_TRAILER_FMT, YLPK_MAGIC, YLPK_VERSION, count, table_off, table_crc))

    pe = PE(bytes(base))
    struct.pack_into("<I", base, pe.checksum_offset, 0)
    struct.pack_into("<I", base, pe.checksum_offset, pe_checksum(bytes(base), pe.checksum_offset))
    out_path.write_bytes(base)

    # Full end-to-end archive extraction & CRC32 verification
    extracted = extract_all(out_path)
    assert len(extracted) == count
    for key, src_path, _ in items:
        assert extracted[key] == src_path.read_bytes(), f"Post-pack verification failed for {key}"
    print(
        f"YLPK v2 packed & verified {count} payloads into {out_path} "
        f"({len(base):,} bytes, PE csum=0x{PE(bytes(base)).checksum:08x})"
    )


def extract_all(exe_path: Path) -> dict[str, bytes]:
    data = exe_path.read_bytes()
    if len(data) < YLPK_TRAILER_SIZE:
        raise ValueError("File too small for YLPK trailer")
    magic, ver, count, table_off, table_crc = struct.unpack_from(
        YLPK_TRAILER_FMT, data, len(data) - YLPK_TRAILER_SIZE
    )
    if magic != YLPK_MAGIC or ver != YLPK_VERSION:
        raise ValueError(f"Invalid YLPK trailer: {magic!r} v{ver}")
    table_bytes = data[table_off : table_off + count * YLPK_ENTRY_SIZE]
    if (zlib.crc32(table_bytes) & 0xFFFFFFFF) != table_crc:
        raise ValueError("YLPK table CRC32 mismatch")
    out_by_idx: list[bytes] = []
    out: dict[str, bytes] = {}
    for i in range(count):
        kb, data_off, packed_sz, raw_sz, crc, flags, base_idx = struct.unpack_from(
            YLPK_ENTRY_FMT, table_bytes, i * YLPK_ENTRY_SIZE
        )
        name = kb.split(b"\x00", 1)[0].decode("ascii")
        comp = data[data_off : data_off + packed_sz]
        if flags == YLPK_FLAG_DEFLATE:
            raw = raw_inflate(comp)
        elif flags == YLPK_FLAG_TTF_PATCH:
            dec_hdr_ops = raw_inflate(comp)
            ops_len, = struct.unpack_from("<I", dec_hdr_ops, 0)
            if 4 + ops_len != len(dec_hdr_ops):
                raise ValueError(f"Bad patch ops size for {name}")
            raw = apply_ttf_patch(out_by_idx[base_idx], dec_hdr_ops[4:], raw_sz)
        else:
            raise ValueError(f"Unsupported YLPK entry flags {flags}")
        if len(raw) != raw_sz or (zlib.crc32(raw) & 0xFFFFFFFF) != crc:
            raise ValueError(f"YLPK payload CRC32/size mismatch for {name}")
        out_by_idx.append(raw)
        out[name] = raw
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_ico = sub.add_parser("inject-icon")
    p_ico.add_argument("--pe", required=True)
    p_ico.add_argument("--kind", choices=["setup", "panel"], required=True)

    p_pk = sub.add_parser("pack")
    p_pk.add_argument("--exe", required=True)
    p_pk.add_argument("--out", required=True)
    p_pk.add_argument("--add", action="append", default=[], help="KEY=PATH or KEY@BASEKEY=PATH")

    args = ap.parse_args()
    if args.cmd == "inject-icon":
        inject_icon_section(Path(args.pe), args.kind)
    elif args.cmd == "pack":
        items: list[tuple[str, Path, str | None]] = []
        for spec in args.add:
            lhs, rhs = spec.split("=", 1)
            if "@" in lhs:
                k, bk = lhs.split("@", 1)
                items.append((k, Path(rhs), bk))
            else:
                items.append((lhs, Path(rhs), None))
        pack_overlay(Path(args.exe), items, Path(args.out))


if __name__ == "__main__":
    main()
