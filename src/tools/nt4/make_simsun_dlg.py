#!/usr/bin/env python3
"""Generate SIMSUNDLG.TTF ("SimSun Dlg") from SIMSUN.TTF for NT 4.0 MS Shell Dlg.

Why this font exists:
  Stock Windows NT 4.0 English WIN32K.SYS lacks FontLink/SystemLink fallback.
  Mapping MS Shell Dlg directly to SIMSUN.TTF fixes Chinese squares in dialogs,
  but SIMSUN.TTF lacks an 11ppem (8pt) bitmap strike and uses fixed half-width
  (128/256) serif outlines for ASCII, inflating Win32 Dialog Base Units and
  widening Winlogon and every 8pt English dialog.

What SIMSUNDLG.TTF does:
  1. Preserves glyf/loca/cmap/GSUB/etc. and the entire SIMSUN.TTF EBDT prefix
     byte-for-byte so YLPK_FLAG_TTF_PATCH packs SIMSUNDLG.TTF@SIMSUN.TTF in ~10 KB.
  2. Sets vertical metrics (usWinAscent=256, usWinDescent=47 at unitsPerEm=256)
     so 8pt (11ppem) yields tmAscent=11, tmDescent=2, tmHeight=13, matching
     MS Sans Serif 8pt (baseUnitY=13) while fitting 12x12 Songti CJK (+10..-2)
     with zero vertical clipping.
  3. Sets proportional ASCII hmtx widths matching MS Sans Serif 8pt (baseUnitX=6).
  4. Adds an 11x11 (8pt) EBLC strike — and augments the 12x12 (9pt) strike —
     with clean-room 1-bit proportional sans-serif bitmaps for ASCII U+0020..U+007E
     (appended to EBDT) and zero-copy references to SIMSUN.TTF's 12x12 Songti
     CJK bitmaps (GIDs 98..21983).
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

# Exact pixel advance widths at 8pt (11ppem) matching MS Sans Serif 8pt
# (A-Za-z sum = 323, avg = 6.212 -> Win32 Dialog baseUnitX = 6).
ASCII_ADVANCE_8PT: dict[str, int] = {
    " ": 3, "!": 3, '"': 5, "#": 7, "$": 6, "%": 8, "&": 6, "'": 2,
    "(": 3, ")": 3, "*": 4, "+": 6, ",": 3, "-": 3, ".": 3, "/": 5,
    "0": 6, "1": 6, "2": 6, "3": 6, "4": 6, "5": 6, "6": 6, "7": 6,
    "8": 6, "9": 6, ":": 3, ";": 3, "<": 6, "=": 6, ">": 6, "?": 6,
    "@": 11, "A": 7, "B": 7, "C": 7, "D": 8, "E": 7, "F": 6, "G": 8,
    "H": 8, "I": 3, "J": 5, "K": 7, "L": 6, "M": 9, "N": 8, "O": 8,
    "P": 7, "Q": 8, "R": 8, "S": 7, "T": 7, "U": 8, "V": 7, "W": 11,
    "X": 7, "Y": 7, "Z": 7, "[": 3, "\\": 5, "]": 3, "^": 6, "_": 6,
    "`": 3, "a": 6, "b": 6, "c": 6, "d": 6, "e": 6, "f": 3, "g": 6,
    "h": 6, "i": 2, "j": 2, "k": 6, "l": 2, "m": 8, "n": 6, "o": 6,
    "p": 6, "q": 6, "r": 3, "s": 5, "t": 3, "u": 6, "v": 6, "w": 8,
    "x": 5, "y": 5, "z": 5, "{": 4, "|": 2, "}": 4, "~": 7,
}

# Clean-room 8pt proportional sans-serif 1-bit glyph bitmaps.
# Format per char: (bearingX, bearingY, rows)
# Baseline is at y = 0; row 0 is at y = bearingY - 1, descending to bearingY - len(rows).
# Cap-height = 8 (bearingY = 8, 8 rows -> y = +7..0), x-height = 6 (bearingY = 6),
# descenders reach y = -2 (2 rows below baseline), fitting tmAscent=11, tmDescent=2.
GLYPHS_8PT: dict[str, tuple[int, int, list[str]]] = {
    " ": (0, 0, []),
    "!": (1, 8, [
        "#",
        "#",
        "#",
        "#",
        "#",
        ".",
        ".",
        "#",
    ]),
    '"': (1, 8, [
        "#.#",
        "#.#",
        "#.#",
    ]),
    "#": (0, 8, [
        "..#..#.",
        "..#..#.",
        "#######",
        ".#..#..",
        "#######",
        ".#..#..",
        ".#..#..",
    ]),
    "$": (0, 9, [
        "..#..",
        ".####",
        "#.#..",
        "#.#..",
        ".###.",
        "..#.#",
        "..#.#",
        "####.",
        "..#..",
    ]),
    "%": (0, 8, [
        ".##...#",
        "#..#.#.",
        ".##..#.",
        "....#..",
        "...#...",
        "..#.##.",
        ".#.#..#",
        "#...##.",
    ]),
    "&": (0, 8, [
        ".##..",
        "#..#.",
        "#..#.",
        ".##..",
        "#.#.#",
        "#..#.",
        "#..#.",
        ".##.#",
    ]),
    "'": (0, 8, [
        "#",
        "#",
        "#",
    ]),
    "(": (1, 8, [
        ".#",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        ".#",
    ]),
    ")": (0, 8, [
        "#.",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        "#.",
    ]),
    "*": (0, 8, [
        ".#.",
        "###",
        ".#.",
        "#.#",
    ]),
    "+": (0, 7, [
        "..#..",
        "..#..",
        "#####",
        "..#..",
        "..#..",
    ]),
    ",": (1, 2, [
        "#",
        "#",
        "#",
    ]),
    "-": (0, 4, [
        "##",
    ]),
    ".": (1, 1, [
        "#",
    ]),
    "/": (0, 8, [
        "...#",
        "...#",
        "..#.",
        "..#.",
        ".#..",
        ".#..",
        "#...",
        "#...",
    ]),
    "0": (0, 8, [
        ".###.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".###.",
    ]),
    "1": (1, 8, [
        "..#.",
        ".##.",
        "#.#.",
        "..#.",
        "..#.",
        "..#.",
        "..#.",
        "..#.",
    ]),
    "2": (0, 8, [
        ".###.",
        "#...#",
        "....#",
        "...#.",
        "..#..",
        ".#...",
        "#....",
        "#####",
    ]),
    "3": (0, 8, [
        ".###.",
        "#...#",
        "....#",
        "..##.",
        "....#",
        "....#",
        "#...#",
        ".###.",
    ]),
    "4": (0, 8, [
        "...#.",
        "..##.",
        ".#.#.",
        "#..#.",
        "#..#.",
        "#####",
        "...#.",
        "...#.",
    ]),
    "5": (0, 8, [
        "#####",
        "#....",
        "#....",
        "####.",
        "....#",
        "....#",
        "#...#",
        ".###.",
    ]),
    "6": (0, 8, [
        ".###.",
        "#...#",
        "#....",
        "####.",
        "#...#",
        "#...#",
        "#...#",
        ".###.",
    ]),
    "7": (0, 8, [
        "#####",
        "....#",
        "...#.",
        "...#.",
        "..#..",
        "..#..",
        ".#...",
        ".#...",
    ]),
    "8": (0, 8, [
        ".###.",
        "#...#",
        "#...#",
        ".###.",
        "#...#",
        "#...#",
        "#...#",
        ".###.",
    ]),
    "9": (0, 8, [
        ".###.",
        "#...#",
        "#...#",
        "#...#",
        ".####",
        "....#",
        "#...#",
        ".###.",
    ]),
    ":": (1, 6, [
        "#",
        ".",
        ".",
        ".",
        ".",
        "#",
    ]),
    ";": (1, 6, [
        "#",
        ".",
        ".",
        ".",
        ".",
        "#",
        "#",
    ]),
    "<": (0, 7, [
        "...##",
        ".##..",
        "#....",
        ".##..",
        "...##",
    ]),
    "=": (0, 6, [
        "#####",
        ".....",
        ".....",
        "#####",
    ]),
    ">": (0, 7, [
        "##...",
        "..##.",
        "....#",
        "..##.",
        "##...",
    ]),
    "?": (0, 8, [
        ".###.",
        "#...#",
        "....#",
        "...#.",
        "..#..",
        "..#..",
        ".....",
        "..#..",
    ]),
    "@": (1, 8, [
        "...####..",
        ".##....##",
        "#..###..#",
        "#.#..#..#",
        "#.#..#..#",
        "#.#..#.#.",
        "#..####..",
        ".#.......",
        "..#####..",
    ]),
    "A": (0, 8, [
        "..##..",
        "..##..",
        ".#..#.",
        ".#..#.",
        "#....#",
        "######",
        "#....#",
        "#....#",
    ]),
    "B": (1, 8, [
        "####.",
        "#...#",
        "#...#",
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "####.",
    ]),
    "C": (0, 8, [
        ".####.",
        "#....#",
        "#.....",
        "#.....",
        "#.....",
        "#.....",
        "#....#",
        ".####.",
    ]),
    "D": (1, 8, [
        "####..",
        "#...#.",
        "#....#",
        "#....#",
        "#....#",
        "#....#",
        "#...#.",
        "####..",
    ]),
    "E": (1, 8, [
        "#####",
        "#....",
        "#....",
        "####.",
        "#....",
        "#....",
        "#....",
        "#####",
    ]),
    "F": (1, 8, [
        "#####",
        "#....",
        "#....",
        "####.",
        "#....",
        "#....",
        "#....",
        "#....",
    ]),
    "G": (0, 8, [
        ".#####.",
        "#.....#",
        "#......",
        "#......",
        "#...###",
        "#.....#",
        "#.....#",
        ".#####.",
    ]),
    "H": (1, 8, [
        "#....#",
        "#....#",
        "#....#",
        "######",
        "#....#",
        "#....#",
        "#....#",
        "#....#",
    ]),
    "I": (1, 8, [
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
    ]),
    "J": (0, 8, [
        "...#",
        "...#",
        "...#",
        "...#",
        "...#",
        "#..#",
        "#..#",
        ".##.",
    ]),
    "K": (1, 8, [
        "#...#",
        "#..#.",
        "#.#..",
        "##...",
        "#.#..",
        "#..#.",
        "#...#",
        "#...#",
    ]),
    "L": (1, 8, [
        "#....",
        "#....",
        "#....",
        "#....",
        "#....",
        "#....",
        "#....",
        "#####",
    ]),
    "M": (1, 8, [
        "#.....#",
        "##...##",
        "##...##",
        "#.#.#.#",
        "#.#.#.#",
        "#..#..#",
        "#..#..#",
        "#.....#",
    ]),
    "N": (1, 8, [
        "#....#",
        "##...#",
        "##...#",
        "#.#..#",
        "#..#.#",
        "#...##",
        "#...##",
        "#....#",
    ]),
    "O": (0, 8, [
        ".#####.",
        "#.....#",
        "#.....#",
        "#.....#",
        "#.....#",
        "#.....#",
        "#.....#",
        ".#####.",
    ]),
    "P": (1, 8, [
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "####.",
        "#....",
        "#....",
        "#....",
    ]),
    "Q": (0, 8, [
        ".#####.",
        "#.....#",
        "#.....#",
        "#.....#",
        "#.....#",
        "#..#..#",
        "#...#.#",
        ".####.#",
        "......#",
    ]),
    "R": (1, 8, [
        "#####.",
        "#....#",
        "#....#",
        "#####.",
        "#..#..",
        "#...#.",
        "#....#",
        "#....#",
    ]),
    "S": (0, 8, [
        ".####.",
        "#....#",
        "#.....",
        ".###..",
        "...##.",
        ".....#",
        "#....#",
        ".####.",
    ]),
    "T": (1, 8, [
        "#####",
        "..#..",
        "..#..",
        "..#..",
        "..#..",
        "..#..",
        "..#..",
        "..#..",
    ]),
    "U": (1, 8, [
        "#....#",
        "#....#",
        "#....#",
        "#....#",
        "#....#",
        "#....#",
        "#....#",
        ".####.",
    ]),
    "V": (1, 8, [
        "#...#",
        "#...#",
        "#...#",
        ".#.#.",
        ".#.#.",
        ".#.#.",
        "..#..",
        "..#..",
    ]),
    "W": (0, 8, [
        "#........#",
        "#........#",
        "#...##...#",
        ".#..##..#.",
        ".#.#..#.#.",
        ".#.#..#.#.",
        "..#....#..",
        "..#....#..",
    ]),
    "X": (0, 8, [
        "#....#",
        ".#..#.",
        ".#..#.",
        "..##..",
        "..##..",
        ".#..#.",
        ".#..#.",
        "#....#",
    ]),
    "Y": (1, 8, [
        "#...#",
        "#...#",
        ".#.#.",
        ".#.#.",
        "..#..",
        "..#..",
        "..#..",
        "..#..",
    ]),
    "Z": (0, 8, [
        "######",
        ".....#",
        "....#.",
        "...#..",
        "..#...",
        ".#....",
        "#.....",
        "######",
    ]),
    "[": (1, 8, [
        "##",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
        "##",
    ]),
    "\\": (0, 8, [
        "#...",
        "#...",
        ".#..",
        ".#..",
        "..#.",
        "..#.",
        "...#",
        "...#",
    ]),
    "]": (0, 8, [
        "##",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        "##",
    ]),
    "^": (0, 8, [
        "..#..",
        ".#.#.",
        "#...#",
    ]),
    "_": (0, -1, [
        "######",
    ]),
    "`": (0, 8, [
        "#.",
        ".#",
    ]),
    "a": (0, 6, [
        ".###.",
        "#...#",
        ".####",
        "#...#",
        "#...#",
        ".####",
    ]),
    "b": (0, 8, [
        "#....",
        "#....",
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "####.",
    ]),
    "c": (0, 6, [
        ".###.",
        "#...#",
        "#....",
        "#....",
        "#...#",
        ".###.",
    ]),
    "d": (0, 8, [
        "....#",
        "....#",
        ".####",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".####",
    ]),
    "e": (0, 6, [
        ".###.",
        "#...#",
        "#####",
        "#....",
        "#...#",
        ".###.",
    ]),
    "f": (0, 8, [
        ".##",
        "#..",
        "###",
        "#..",
        "#..",
        "#..",
        "#..",
        "#..",
    ]),
    "g": (0, 6, [
        ".####",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".####",
        "....#",
        ".###.",
    ]),
    "h": (0, 8, [
        "#....",
        "#....",
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
    ]),
    "i": (0, 8, [
        "#",
        ".",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
    ]),
    "j": (-1, 8, [
        ".#",
        "..",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        ".#",
        "#.",
    ]),
    "k": (0, 8, [
        "#....",
        "#....",
        "#...#",
        "#..#.",
        "###..",
        "#.#..",
        "#..#.",
        "#...#",
    ]),
    "l": (0, 8, [
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
    ]),
    "m": (0, 6, [
        "##..##.",
        "#..#..#",
        "#..#..#",
        "#..#..#",
        "#..#..#",
        "#..#..#",
    ]),
    "n": (0, 6, [
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
    ]),
    "o": (0, 6, [
        ".###.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".###.",
    ]),
    "p": (0, 6, [
        "####.",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "####.",
        "#....",
        "#....",
    ]),
    "q": (0, 6, [
        ".####",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".####",
        "....#",
        "....#",
    ]),
    "r": (0, 6, [
        "##",
        "#.",
        "#.",
        "#.",
        "#.",
        "#.",
    ]),
    "s": (0, 6, [
        ".###",
        "#...",
        ".##.",
        "...#",
        "#..#",
        ".##.",
    ]),
    "t": (0, 7, [
        ".#.",
        "###",
        ".#.",
        ".#.",
        ".#.",
        ".#.",
        "..#",
    ]),
    "u": (0, 6, [
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        "#...#",
        ".####",
    ]),
    "v": (0, 6, [
        "#...#",
        "#...#",
        ".#.#.",
        ".#.#.",
        "..#..",
        "..#..",
    ]),
    "w": (0, 6, [
        "#.....#",
        "#..#..#",
        "#..#..#",
        ".#.#.#.",
        ".#.#.#.",
        "..#.#..",
    ]),
    "x": (0, 6, [
        "#..#",
        "#..#",
        ".##.",
        ".##.",
        "#..#",
        "#..#",
    ]),
    "y": (0, 6, [
        "#...#",
        "#...#",
        ".#.#.",
        ".#.#.",
        "..#..",
        "..#..",
        ".#...",
        "#....",
    ]),
    "z": (0, 6, [
        "####",
        "...#",
        "..#.",
        ".#..",
        "#...",
        "####",
    ]),
    "{": (0, 8, [
        ".##",
        ".#.",
        ".#.",
        ".#.",
        "#..",
        ".#.",
        ".#.",
        ".#.",
        ".##",
    ]),
    "|": (0, 9, [
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
        "#",
    ]),
    "}": (0, 8, [
        "##.",
        ".#.",
        ".#.",
        ".#.",
        "..#",
        ".#.",
        ".#.",
        ".#.",
        "##.",
    ]),
    "~": (0, 6, [
        ".##..#",
        "#..##.",
    ]),
}


def ttf_checksum(data: bytes) -> int:
    pad = (-len(data)) & 3
    if pad:
        data = data + b"\x00" * pad
    total = 0
    for (val,) in struct.iter_unpack(">I", data):
        total = (total + val) & 0xFFFFFFFF
    return total


def parse_ttf(data: bytes) -> tuple[bytes, dict[bytes, bytes]]:
    sfnt, num_tables = struct.unpack_from(">4sH", data, 0)
    tables: dict[bytes, bytes] = {}
    for i in range(num_tables):
        tag, _, off, length = struct.unpack_from(">4sIII", data, 12 + i * 16)
        tables[tag] = data[off : off + length]
    return sfnt, tables


def build_ttf(sfnt: bytes, tables: dict[bytes, bytes]) -> bytes:
    tags = sorted(tables.keys())
    num_tables = len(tags)
    entry_selector = 0
    search_range = 1
    while search_range * 2 <= num_tables:
        search_range *= 2
        entry_selector += 1
    search_range *= 16
    range_shift = num_tables * 16 - search_range

    header = bytearray(struct.pack(">4sHHHH", sfnt, num_tables, search_range, entry_selector, range_shift))
    body_offset = 12 + num_tables * 16
    directory = bytearray()
    body = bytearray()

    # Zero head.checkSumAdjustment before computing table checksums
    head = bytearray(tables[b"head"])
    struct.pack_into(">I", head, 8, 0)
    tables = dict(tables)
    tables[b"head"] = bytes(head)

    head_file_offset = 0
    for tag in tags:
        raw = tables[tag]
        csum = ttf_checksum(raw)
        off = body_offset + len(body)
        if tag == b"head":
            head_file_offset = off
        directory += struct.pack(">4sIII", tag, csum, off, len(raw))
        body += raw
        pad = (-len(raw)) & 3
        if pad:
            body += b"\x00" * pad

    out = bytearray(header + directory + body)
    whole_csum = ttf_checksum(bytes(out))
    adj = (0xB1B0AFBA - whole_csum) & 0xFFFFFFFF
    struct.pack_into(">I", out, head_file_offset + 8, adj)
    return bytes(out)


def char_to_gid_map(cmap: bytes) -> dict[int, int]:
    nsub = struct.unpack_from(">H", cmap, 2)[0]
    sub_off = None
    for i in range(nsub):
        pid, eid, off = struct.unpack_from(">HHI", cmap, 4 + i * 8)
        if pid == 3 and eid == 1:
            sub_off = off
            break
    if sub_off is None:
        raise RuntimeError("Missing Windows Unicode cmap (3,1)")
    seg_count = struct.unpack_from(">H", cmap, sub_off + 6)[0] // 2
    end_codes = struct.unpack_from(f">{seg_count}H", cmap, sub_off + 14)
    start_codes = struct.unpack_from(f">{seg_count}H", cmap, sub_off + 16 + 2 * seg_count)
    id_deltas = struct.unpack_from(f">{seg_count}h", cmap, sub_off + 16 + 4 * seg_count)
    id_ro = struct.unpack_from(f">{seg_count}H", cmap, sub_off + 16 + 6 * seg_count)

    res: dict[int, int] = {}
    for cp in range(32, 127):
        gid = 0
        for i in range(seg_count):
            if start_codes[i] <= cp <= end_codes[i]:
                if id_ro[i] == 0:
                    gid = (cp + id_deltas[i]) & 0xFFFF
                else:
                    ro_pos = sub_off + 16 + 6 * seg_count + 2 * i
                    gid_pos = ro_pos + id_ro[i] + 2 * (cp - start_codes[i])
                    raw_gid = struct.unpack_from(">H", cmap, gid_pos)[0]
                    gid = (raw_gid + id_deltas[i]) & 0xFFFF if raw_gid else 0
                break
        res[cp] = gid
    return res


def encode_ascii_ebdt_image_fmt1(
    gids_in_order: list[tuple[int, str]],
) -> tuple[bytes, list[int]]:
    """Build EBDT imageFormat=1 data for ASCII glyphs and return (data, rel_offsets)."""
    buf = bytearray()
    offsets: list[int] = []
    for _, ch in gids_in_order:
        offsets.append(len(buf))
        bx, by, rows = GLYPHS_8PT[ch]
        adv = ASCII_ADVANCE_8PT[ch]
        h = len(rows)
        w = len(rows[0]) if h else 0
        # SmallGlyphMetrics: height(B), width(B), bearingX(b), bearingY(b), advance(B)
        buf += struct.pack(">BBbbB", h, w, bx, by, adv)
        row_bytes = (w + 7) // 8
        for r in rows:
            assert len(r) == w, f"Inconsistent row width for {ch!r}"
            bits = 0
            for x, px in enumerate(r):
                if px == "#":
                    bits |= 1 << (row_bytes * 8 - 1 - x)
            buf += bits.to_bytes(row_bytes, "big")
    offsets.append(len(buf))
    return bytes(buf), offsets


def build_index_subtable_fmt1(image_data_offset: int, rel_offsets: list[int]) -> bytes:
    """EBLC IndexSubTableFormat1 (indexFormat=1, imageFormat=1, 4-byte offsets)."""
    hdr = struct.pack(">HHI", 1, 1, image_data_offset)
    offs = b"".join(struct.pack(">I", o) for o in rel_offsets)
    return hdr + offs


def build_name_table(orig_name: bytes) -> bytes:
    fmt, count, str_off = struct.unpack_from(">HHH", orig_name, 0)
    records = []
    str_blob = bytearray()
    for i in range(count):
        pid, eid, lid, nid, nlen, noff = struct.unpack_from(">HHHHHH", orig_name, 6 + i * 12)
        raw = orig_name[str_off + noff : str_off + noff + nlen]
        if nid in (1, 3, 4, 6):
            new_s = "SimSunDlg" if nid == 6 else "SimSun Dlg"
            new_raw = new_s.encode("utf-16-be") if pid == 3 else new_s.encode("ascii")
        else:
            new_raw = raw
        records.append((pid, eid, lid, nid, len(new_raw), len(str_blob)))
        str_blob += new_raw
    new_str_off = 6 + len(records) * 12
    out = bytearray(struct.pack(">HHH", fmt, len(records), new_str_off))
    for rec in records:
        out += struct.pack(">HHHHHH", *rec)
    out += str_blob
    return bytes(out)


def scale_simple_glyph_x(raw_glyph: bytes, adv_fu: int) -> tuple[bytes, int]:
    """Scale/center a simple TrueType glyph horizontally to match proportional adv_fu.

    Strips original half-width grid-fitting instructions on the ASCII glyph so TrueType
    hinting at 10pt/12pt/Large Fonts does not pull contours back to 128 FUnits.
    Returns (encoded_glyph_bytes, new_lsb).
    """
    if not raw_glyph:
        return b"", 0
    nc, xmin, ymin, xmax, ymax = struct.unpack_from(">hhhhh", raw_glyph, 0)
    assert nc > 0, f"Expected simple glyph, got numberOfContours={nc}"
    pos = 10
    end_pts = struct.unpack_from(f">{nc}H", raw_glyph, pos)
    pos += 2 * nc
    num_pts = end_pts[-1] + 1
    inst_len = struct.unpack_from(">H", raw_glyph, pos)[0]
    pos += 2 + inst_len

    # Decode flags
    flags: list[int] = []
    while len(flags) < num_pts:
        f = raw_glyph[pos]
        pos += 1
        flags.append(f)
        if f & 0x08:  # REPEAT_FLAG
            cnt = raw_glyph[pos]
            pos += 1
            flags.extend([f] * cnt)
    assert len(flags) == num_pts

    # Decode X coordinates
    xs: list[int] = []
    cur_x = 0
    for f in flags:
        if f & 0x02:  # X_SHORT_VECTOR
            dx = raw_glyph[pos]
            pos += 1
            cur_x += dx if (f & 0x10) else -dx
        elif not (f & 0x10):  # 16-bit signed delta
            dx = struct.unpack_from(">h", raw_glyph, pos)[0]
            pos += 2
            cur_x += dx
        xs.append(cur_x)

    # Decode Y coordinates
    ys: list[int] = []
    cur_y = 0
    for f in flags:
        if f & 0x04:  # Y_SHORT_VECTOR
            dy = raw_glyph[pos]
            pos += 1
            cur_y += dy if (f & 0x20) else -dy
        elif not (f & 0x20):  # 16-bit signed delta
            dy = struct.unpack_from(">h", raw_glyph, pos)[0]
            pos += 2
            cur_y += dy
        ys.append(cur_y)

    orig_xmin = min(xs)
    orig_xmax = max(xs)
    orig_w = orig_xmax - orig_xmin
    margin = max(4, min(14, int(round(adv_fu * 0.08))))
    avail_w = max(12, adv_fu - 2 * margin)

    if orig_w > 0:
        if orig_w > avail_w:
            scale = avail_w / float(orig_w)
            target_w = avail_w
        elif adv_fu >= 140 and orig_w < avail_w * 0.78:
            # Gently widen wide glyphs (e.g. W, M, m, w, @) without over-stretching
            scale = min(1.55, (avail_w * 0.88) / float(orig_w))
            target_w = orig_w * scale
        else:
            scale = 1.0
            target_w = float(orig_w)
        target_xmin = (adv_fu - target_w) * 0.5
        new_xs = [int(round(target_xmin + (x - orig_xmin) * scale)) for x in xs]
    else:
        new_xs = list(xs)

    new_xmin = min(new_xs)
    new_xmax = max(new_xs)
    new_ymin = min(ys)
    new_ymax = max(ys)

    # Re-encode flags, dx, dy
    out_flags = bytearray()
    out_x = bytearray()
    out_y = bytearray()
    px = 0
    py = 0
    for f, nx, ny in zip(flags, new_xs, ys):
        nf = f & 0x01  # preserve ON_CURVE_POINT only
        dx = nx - px
        dy = ny - py
        px, py = nx, ny

        if dx == 0:
            nf |= 0x10
        elif -255 <= dx <= 255:
            nf |= 0x02 | (0x10 if dx > 0 else 0)
            out_x.append(abs(dx))
        else:
            out_x += struct.pack(">h", dx)

        if dy == 0:
            nf |= 0x20
        elif -255 <= dy <= 255:
            nf |= 0x04 | (0x20 if dy > 0 else 0)
            out_y.append(abs(dy))
        else:
            out_y += struct.pack(">h", dy)

        out_flags.append(nf)

    out = bytearray()
    out += struct.pack(">hhhhh", nc, new_xmin, new_ymin, new_xmax, new_ymax)
    out += struct.pack(f">{nc}H", *end_pts)
    out += struct.pack(">H", 0)  # instructionLength = 0
    out += out_flags + out_x + out_y
    pad = (-len(out)) & 3
    if pad:
        out += b"\x00" * pad
    return bytes(out), new_xmin


def build_simsun_dlg(simsun_path: Path, out_path: Path) -> None:
    raw = simsun_path.read_bytes()
    sfnt, tables = parse_ttf(raw)

    # 1. Verify ASCII GIDs are contiguous 3..97
    c2g = char_to_gid_map(tables[b"cmap"])
    gid_chars = sorted((gid, chr(cp)) for cp, gid in c2g.items())
    first_gid, last_gid = gid_chars[0][0], gid_chars[-1][0]
    assert first_gid == 3 and last_gid == 97 and len(gid_chars) == 95, (
        f"Unexpected ASCII GID range: {first_gid}..{last_gid} ({len(gid_chars)})"
    )
    for idx, (gid, _) in enumerate(gid_chars):
        assert gid == first_gid + idx, "ASCII GIDs are not contiguous"

    # 2. Scale ASCII glyf outlines (GID 3..97) & update hmtx + loca consistently
    #    Keep GID 98..22020 in glyf & loca 100% byte-identical for compact TTF_PATCH!
    head = tables[b"head"]
    loca_fmt = struct.unpack_from(">h", head, 50)[0]
    assert loca_fmt == 1, f"Expected 32-bit loca format, got {loca_fmt}"
    orig_loca = tables[b"loca"]
    orig_glyf = tables[b"glyf"]
    loca_vals = list(struct.unpack(f">{len(orig_loca) // 4}I", orig_loca))
    cjk_start_off = loca_vals[last_gid + 1]

    hhea = bytearray(tables[b"hhea"])
    num_hmetrics = struct.unpack_from(">H", hhea, 34)[0]
    assert last_gid < num_hmetrics
    hmtx = bytearray(tables[b"hmtx"])

    ascii_glyf_prefix = bytearray(orig_glyf[: loca_vals[first_gid]])
    new_loca_vals = list(loca_vals)
    for gid, ch in gid_chars:
        adv_fu = int(round(ASCII_ADVANCE_8PT[ch] * 256.0 / 11.0))
        g_raw = orig_glyf[loca_vals[gid] : loca_vals[gid + 1]]
        new_loca_vals[gid] = len(ascii_glyf_prefix)
        scaled_g, new_lsb = scale_simple_glyph_x(g_raw, adv_fu)
        ascii_glyf_prefix += scaled_g
        struct.pack_into(">Hh", hmtx, gid * 4, adv_fu, new_lsb)

    assert len(ascii_glyf_prefix) <= cjk_start_off, (
        f"Rebuilt ASCII glyf prefix ({len(ascii_glyf_prefix)}) exceeds CJK start ({cjk_start_off})"
    )
    if len(ascii_glyf_prefix) < cjk_start_off:
        ascii_glyf_prefix += b"\x00" * (cjk_start_off - len(ascii_glyf_prefix))
    new_loca_vals[last_gid + 1] = cjk_start_off

    tables[b"glyf"] = bytes(ascii_glyf_prefix) + orig_glyf[cjk_start_off:]
    tables[b"loca"] = struct.pack(f">{len(new_loca_vals)}I", *new_loca_vals)
    tables[b"hmtx"] = bytes(hmtx)

    # 3. Update vertical metrics in hhea & OS/2 to match MS Sans Serif 8pt
    #    (at 11ppem: tmAscent=11, tmDescent=2, tmHeight=13, tmInternalLeading=2)
    struct.pack_into(">hhh", hhea, 4, 256, -47, 0)
    tables[b"hhea"] = bytes(hhea)

    os2 = bytearray(tables[b"OS/2"])
    # xAvgCharWidth = 130 (~5.6px at 11ppem; GDI dialog baseUnitX uses A-Za-z -> 6px)
    struct.pack_into(">h", os2, 2, 130)
    # panose[3] (Proportion): 0 = Any / proportional (not 9 = monospace)
    os2[35] = 0
    # sTypoAscender, sTypoDescender, sTypoLineGap, usWinAscent, usWinDescent
    struct.pack_into(">hhhHH", os2, 68, 220, -36, 47, 256, 47)
    tables[b"OS/2"] = bytes(os2)

    # 4. Append clean-room ASCII EBDT bitmaps to the END of SIMSUN.TTF's EBDT
    #    (keeping the original 1.84 MB EBDT prefix 100% byte-identical for TTF_PATCH!).
    #    Reserve dedicated fixed-size EBDT slots for all 6 SSERIFE.FON sizes
    #    (8/10/12/14/18/24pt = 11/13/16/19/24/32ppem) so YLSETUP.EXE can synthesize
    #    all 6 native target-machine SSERIFE.FON strikes in-place with zero file-size change.
    orig_ebdt = tables[b"EBDT"]
    ascii_ebdt_12, ascii_rel_12 = encode_ascii_ebdt_image_fmt1(gid_chars)
    assert len(ascii_ebdt_12) <= 2048, f"12ppem ASCII EBDT {len(ascii_ebdt_12)} > 2048"

    def encode_scaled_cleanroom_ebdt(ppem: int) -> tuple[bytes, list[int]]:
        """Clean-room fallback ASCII bitmaps scaled from our 11ppem glyphs for non-8pt sizes."""
        if ppem == 11:
            return ascii_ebdt_12, list(ascii_rel_12)
        out = bytearray()
        rel_offs: list[int] = []
        for _, ch in gid_chars:
            adv_11 = ASCII_ADVANCE_8PT[ch]
            adv = max(1, int(round(adv_11 * ppem / 11.0)))
            lsb_11, btop_11, rows_11 = GLYPHS_8PT[ch]
            rel_offs.append(len(out))
            if not rows_11:
                out += struct.pack(">BBbbB", 0, 0, 0, 0, adv)
                continue
            h11 = len(rows_11)
            w11 = len(rows_11[0])
            bh = max(1, int(round(h11 * ppem / 11.0)))
            bw = max(1, int(round(w11 * ppem / 11.0)))
            bx = int(round(lsb_11 * ppem / 11.0))
            by = int(round(btop_11 * ppem / 11.0))
            rb = (bw + 7) // 8
            out += struct.pack(">BBbbB", bh, bw, bx, by, adv)
            for y in range(bh):
                sy = min(h11 - 1, (y * h11) // bh)
                row_bytes = bytearray(rb)
                for x in range(bw):
                    sx = min(w11 - 1, (x * w11) // bw)
                    if rows_11[sy][sx] == "#":
                        row_bytes[x >> 3] |= 0x80 >> (x & 7)
                out += row_bytes
        rel_offs.append(len(out))
        return bytes(out), rel_offs

    # Fixed slot sizes matching YLSETUP.EXE's 6-strike SSERIFE.FON synthesizer
    sserife_slots = [
        (11, 2048,  11, -2, 12),   # 8pt
        (13, 2560,  13, -3, 16),   # 10pt
        (16, 4096,  16, -4, 20),   # 12pt (augments SIMSUN.TTF's existing 16x16 CJK strike)
        (19, 4608,  19, -5, 24),   # 14pt
        (24, 6144,  23, -6, 29),   # 18pt
        (32, 10240, 29, -8, 37),   # 24pt
    ]

    ebdt_tail = bytearray(ascii_ebdt_12)
    ebdt_12_off = len(orig_ebdt)
    ascii_subtable_12 = build_index_subtable_fmt1(ebdt_12_off, ascii_rel_12)

    sserife_subtables: dict[int, bytes] = {}
    for ppem, slot_cap, _, _, _ in sserife_slots:
        img_bytes, rel_offs = encode_scaled_cleanroom_ebdt(ppem)
        assert len(img_bytes) <= slot_cap, f"{ppem}ppem clean-room EBDT {len(img_bytes)} > {slot_cap}"
        slot_off = len(orig_ebdt) + len(ebdt_tail)
        ebdt_tail += img_bytes + b"\x00" * (slot_cap - len(img_bytes))
        sserife_subtables[ppem] = build_index_subtable_fmt1(slot_off, rel_offs)

    tables[b"EBDT"] = orig_ebdt + bytes(ebdt_tail)

    # 5. Rebuild EBLC with all 6 SSERIFE.FON strikes + SIMSUN.TTF CJK strikes:
    #    11 (8pt, 12x12 CJK), 12 (9pt, 12x12 CJK), 13 (10pt, 12x12 CJK),
    #    14, 15, 16 (12pt, 16x16 CJK), 19 (14pt ASCII), 24 (18pt ASCII), 32 (24pt ASCII).
    orig_eblc = tables[b"EBLC"]
    eblc_ver, orig_num_strikes = struct.unpack_from(">II", orig_eblc, 0)
    assert eblc_ver == 0x00020000 and orig_num_strikes == 4

    orig_strikes = []
    for s in range(orig_num_strikes):
        so = 8 + s * 48
        bst = bytearray(orig_eblc[so : so + 48])
        idx_off, idx_size, num_sub, color_ref = struct.unpack_from(">IIII", bst, 0)
        blob = orig_eblc[idx_off : idx_off + idx_size]
        orig_strikes.append((bst, num_sub, blob))

    def build_augmented_strike_blob(
        orig_num_sub: int, orig_blob: bytes, ascii_subtable_bytes: bytes
    ) -> tuple[int, bytes]:
        """Prepend ASCII (GID 3..97) IndexSubTableArray entry + body to an existing strike."""
        new_num_sub = orig_num_sub + 1
        arr_size = new_num_sub * 8
        entries: list[tuple[int, int, bytes]] = [(first_gid, last_gid, ascii_subtable_bytes)]
        for i in range(orig_num_sub):
            fg, lg, add = struct.unpack_from(">HHI", orig_blob, i * 8)
            next_add = (
                struct.unpack_from(">I", orig_blob, (i + 1) * 8 + 4)[0]
                if i + 1 < orig_num_sub
                else len(orig_blob)
            )
            entries.append((fg, lg, orig_blob[add:next_add]))

        arr = bytearray()
        bodies = bytearray()
        for fg, lg, body in entries:
            arr += struct.pack(">HHI", fg, lg, arr_size + len(bodies))
            bodies += body
            pad = (-len(bodies)) & 3
            if pad:
                bodies += b"\x00" * pad
        return new_num_sub, bytes(arr + bodies)

    def build_ascii_only_strike(ppem: int, asc: int, desc: int, wmax: int, subtable: bytes) -> tuple[bytearray, int, bytes]:
        bst = bytearray(48)
        struct.pack_into(">bbBbbbbbbbbb", bst, 16, asc, desc, wmax, 1, 0, 0, 0, 0, asc - 1, desc, 0, 0)
        struct.pack_into(">bbBbbbbbbbbb", bst, 28, asc, desc, wmax, 0, 1, 0, 0, 0, asc - 1, desc, 0, 0)
        struct.pack_into(">HHBBBB", bst, 40, first_gid, last_gid, ppem, ppem, 1, 1)
        arr = struct.pack(">HHI", first_gid, last_gid, 8)
        body = bytearray(subtable)
        pad = (-len(body)) & 3
        if pad:
            body += b"\x00" * pad
        return bst, 1, bytes(arr + body)

    bst12_orig, num_sub12_orig, blob12_orig = orig_strikes[0]
    bst16_orig, num_sub16_orig, blob16_orig = orig_strikes[3]

    new_num_sub_11, blob_11 = build_augmented_strike_blob(num_sub12_orig, blob12_orig, sserife_subtables[11])
    new_num_sub_12, blob_12 = build_augmented_strike_blob(num_sub12_orig, blob12_orig, ascii_subtable_12)
    new_num_sub_13, blob_13 = build_augmented_strike_blob(num_sub12_orig, blob12_orig, sserife_subtables[13])
    new_num_sub_16, blob_16 = build_augmented_strike_blob(num_sub16_orig, blob16_orig, sserife_subtables[16])

    bst_11 = bytearray(bst12_orig)
    struct.pack_into(">bbBbbbbbbbbb", bst_11, 16, 11, -2, 12, 1, 0, 0, 0, 0, 10, -2, 0, 0)
    struct.pack_into(">HHBBBB", bst_11, 40, first_gid, 21983, 11, 11, 1, 1)

    bst_12 = bytearray(bst12_orig)
    struct.pack_into(">bbBbbbbbbbbb", bst_12, 16, 11, -2, 12, 1, 0, 0, 0, 0, 10, -2, 0, 0)
    struct.pack_into(">HHBBBB", bst_12, 40, first_gid, 21983, 12, 12, 1, 1)

    bst_13 = bytearray(bst12_orig)
    struct.pack_into(">bbBbbbbbbbbb", bst_13, 16, 13, -3, 16, 1, 0, 0, 0, 0, 12, -3, 0, 0)
    struct.pack_into(">HHBBBB", bst_13, 40, first_gid, 21983, 13, 13, 1, 1)

    bst_16 = bytearray(bst16_orig)
    struct.pack_into(">bbBbbbbbbbbb", bst_16, 16, 16, -4, 20, 1, 0, 0, 0, 0, 15, -4, 0, 0)
    struct.pack_into(">HHBBBB", bst_16, 40, first_gid, 21983, 16, 16, 1, 1)

    strike_19 = build_ascii_only_strike(19, 19, -5, 24, sserife_subtables[19])
    strike_24 = build_ascii_only_strike(24, 23, -6, 29, sserife_subtables[24])
    strike_32 = build_ascii_only_strike(32, 29, -8, 37, sserife_subtables[32])

    final_strikes: list[tuple[bytearray, int, bytes]] = [
        (bst_11, new_num_sub_11, blob_11),
        (bst_12, new_num_sub_12, blob_12),
        (bst_13, new_num_sub_13, blob_13),
        orig_strikes[1],
        orig_strikes[2],
        (bst_16, new_num_sub_16, blob_16),
        strike_19,
        strike_24,
        strike_32,
    ]

    new_eblc = bytearray(struct.pack(">II", 0x00020000, len(final_strikes)))
    cur_off = 8 + len(final_strikes) * 48
    strike_blobs = bytearray()
    for bst, nsub, blob in final_strikes:
        b = bytearray(bst)
        struct.pack_into(">IIII", b, 0, cur_off, len(blob), nsub, 0)
        new_eblc += b
        strike_blobs += blob
        cur_off += len(blob)
    new_eblc += strike_blobs
    tables[b"EBLC"] = bytes(new_eblc)

    # 6. Add TrueType hdmx (Horizontal Device Metrics) for ppem=11 so full-width CJK glyphs
    #    advance by 12px (matching the 12x12 Songti bitmaps without touching adjacent strokes)
    #    while all 95 printable ASCII glyphs keep exact MS Sans Serif 8pt widths.
    num_glyphs = struct.unpack_from(">H", tables[b"maxp"], 4)[0]
    hmtx_final = tables[b"hmtx"]
    last_adv = struct.unpack_from(">H", hmtx_final, (num_hmetrics - 1) * 4)[0]
    ascii_gid_adv = {gid: ASCII_ADVANCE_8PT[ch] for gid, ch in gid_chars}
    widths_11 = bytearray(num_glyphs)
    for gid in range(num_glyphs):
        if gid in ascii_gid_adv:
            w11 = ascii_gid_adv[gid]
        else:
            adv = struct.unpack_from(">H", hmtx_final, gid * 4)[0] if gid < num_hmetrics else last_adv
            if gid > last_gid and adv == 256:
                w11 = 12
            else:
                w11 = (adv * 11 + 128) // 256
        widths_11[gid] = min(255, max(0, w11))
    max_w11 = max(widths_11)
    rec_raw = bytes([11, max_w11]) + bytes(widths_11)
    rec_pad = (-len(rec_raw)) & 3
    rec_bytes = rec_raw + b"\x00" * rec_pad
    tables[b"hdmx"] = struct.pack(">HHI", 0, 1, len(rec_bytes)) + rec_bytes

    head_ba = bytearray(tables[b"head"])
    head_flags = struct.unpack_from(">H", head_ba, 16)[0]
    struct.pack_into(">H", head_ba, 16, head_flags | 0x0010)
    tables[b"head"] = bytes(head_ba)

    # 7. Rename family to "SimSun Dlg"
    tables[b"name"] = build_name_table(tables[b"name"])

    out_bytes = build_ttf(sfnt, tables)
    out_path.write_bytes(out_bytes)
    print(
        f"Generated {out_path} ({len(out_bytes):,} bytes; "
        f"EBDT +{len(ebdt_tail)} B, EBLC {len(tables[b'EBLC']):,} B, strikes={len(final_strikes)})"
    )


def main() -> int:
    ap = argparse.ArgumentParser(description="Build SIMSUNDLG.TTF from SIMSUN.TTF")
    ap.add_argument(
        "--base",
        type=Path,
        default=Path("src/assets/zh-display/SIMSUN.TTF"),
        help="Input SIMSUN.TTF path",
    )
    ap.add_argument(
        "--out",
        type=Path,
        default=Path("src/assets/zh-display/SIMSUNDLG.TTF"),
        help="Output SIMSUNDLG.TTF path",
    )
    args = ap.parse_args()
    build_simsun_dlg(args.base, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
