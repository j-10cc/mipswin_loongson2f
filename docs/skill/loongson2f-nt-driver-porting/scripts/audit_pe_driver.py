#!/usr/bin/env python3
"""Reusable Loongson-2F Windows NT MIPS PE Driver Static Audit Gate.

Verifies:
  1. Valid PE32 header and valid PE32 checksum.
  2. Non-empty .pdata (MIPS exception unwind) and .reloc (base relocations).
  3. Zero references to forbidden KeSynchronizeExecution (Loongson-2F BTB erratum).
  4. Optional --dma: verifies KSEG0 L1/L2 cache ops 0x15 & 0x17 appear in .text.
  5. Optional --dirql: verifies inline CP0 Status.IE mfc0/mtc0 serialization in .text.
  6. Optional --strict-32bit: forbids MmMapLockedPages and 64-bit/unaligned ld/sd/lwl/lwr/swl/swr in .text.
"""
from __future__ import annotations
import argparse
import struct
from pathlib import Path


def compute_pe_checksum(data: bytes, csum_off: int) -> int:
    total = 0
    n = len(data)
    for i in range(0, n, 2):
        if i == csum_off or i == csum_off + 2:
            continue
        w = data[i] | ((data[i + 1] if i + 1 < n else 0) << 8)
        total += w
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + n) & 0xFFFFFFFF


def audit_pe(path: Path, need_dma: bool, need_dirql: bool, strict_32bit: bool = False) -> None:
    raw = path.read_bytes()
    assert raw[:2] == b"MZ", f"{path}: missing MZ header"
    pe_off, = struct.unpack_from("<I", raw, 0x3C)
    assert raw[pe_off:pe_off + 4] == b"PE\x00\x00", f"{path}: missing PE signature"

    optsz, = struct.unpack_from("<H", raw, pe_off + 20)
    opt = pe_off + 24
    stored_csum, = struct.unpack_from("<I", raw, opt + 64)
    calc_csum = compute_pe_checksum(raw, opt + 64)
    assert stored_csum == calc_csum, f"{path}: PE checksum mismatch (stored=0x{stored_csum:x}, calc=0x{calc_csum:x})"

    exc_rva, exc_sz = struct.unpack_from("<II", raw, opt + 96 + 3 * 8)
    rel_rva, rel_sz = struct.unpack_from("<II", raw, opt + 96 + 5 * 8)
    assert exc_rva != 0 and exc_sz != 0, f"{path}: missing .pdata exception directory"
    assert rel_rva != 0 and rel_sz != 0, f"{path}: missing .reloc relocation directory"

    assert b"KeSynchronizeExecution\x00" not in raw, \
        f"{path}: FORBIDDEN Loongson-2F BTB-hazard KeSynchronizeExecution import found!"

    _, vsz, _, rawsz, rawoff = struct.unpack_from("<8sIIII", raw, opt + optsz)
    words = [struct.unpack_from("<I", raw, rawoff + i)[0] for i in range(0, min(vsz, rawsz) & ~3, 4)]

    if need_dma:
        cops = {(w >> 16) & 0x1F for w in words if (w >> 26) == 0x2F}
        assert {0x15, 0x17}.issubset(cops), f"{path}: missing KSEG0 DMA cache ops 0x15/0x17 (found {cops})"

    if need_dirql:
        has_mfc0_sr = any((w & 0xFFE0FFFF) == 0x40006000 for w in words)
        has_mtc0_sr = any((w & 0xFFE0FFFF) == 0x40806000 for w in words)
        assert has_mfc0_sr and has_mtc0_sr, f"{path}: missing inline CP0 Status.IE mfc0/mtc0 serialization"

    if strict_32bit:
        assert b"MmMapLockedPages\x00" not in raw, f"{path}: FORBIDDEN MmMapLockedPages import found!"
        forbidden = {0x37: "ld", 0x3F: "sd", 0x22: "lwl", 0x26: "lwr", 0x2A: "swl", 0x2E: "swr"}
        bad_ops = [forbidden[(w >> 26) & 0x3F] for w in words if ((w >> 26) & 0x3F) in forbidden]
        assert not bad_ops, f"{path}: forbidden 64-bit/unaligned ops in .text: {bad_ops[:5]}"

    flags = []
    if need_dma:
        flags.append("DMA-0x15/0x17")
    if need_dirql:
        flags.append("CP0-IE")
    if strict_32bit:
        flags.append("STRICT-32B")
    extra = f" [{', '.join(flags)}]" if flags else ""
    print(f"[PASS] Loongson-2F PE Audit: {path.name} ({len(raw)}B, csum=0x{stored_csum:x}, .pdata/.reloc OK, 0 KeSynchronizeExecution){extra}")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("pe_file", type=Path)
    ap.add_argument("--dma", action="store_true", help="Require KSEG0 L1/L2 cache ops 0x15 & 0x17")
    ap.add_argument("--dirql", action="store_true", help="Require inline CP0 Status.IE mfc0/mtc0 serialization")
    ap.add_argument("--strict-32bit", action="store_true", help="Forbid MmMapLockedPages and ld/sd/lwl/lwr/swl/swr")
    args = ap.parse_args()
    audit_pe(args.pe_file, args.dma, args.dirql, args.strict_32bit)


if __name__ == "__main__":
    main()
