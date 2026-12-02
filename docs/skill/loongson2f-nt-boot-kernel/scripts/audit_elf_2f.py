#!/usr/bin/env python3
"""Reusable Loongson-2F Bootloader ELF Static Audit Gate.

Verifies:
  1. Zero 0x00000000 machine words across all executable ELF sections (Loongson-2F NOP erratum).
  2. Required cache/TLB coherency symbols exist in .symtab.
  3. 32-byte alignment of the 64-bit GPR shootdown save area (m3_shootdown_save).
  4. m3_hal_flush_dcache_page does not reference m3_pfn_uncached (RR01 non-reclaim invariant).
"""
from __future__ import annotations
import struct
import sys
from pathlib import Path

REQUIRED_SYMS = {
    "m3_tlb_wi_common",
    "m3_tlb_wr_common",
    "m3_tlb_resume",
    "m3_promote_pfn_uncached",
    "m3_reclaim_pfn_if_unmapped",
    "m3_hal_change_color_page",
    "m3_hal_flush_dcache_page",
    "m0_zero_page",
    "m3_pfn_uncached",
    "m3_cache_mode",
    "m3_shootdown_save",
}


def audit_elf(elf_path: Path) -> None:
    elf = elf_path.read_bytes()
    assert elf[:4] == b"\x7fELF" and elf[4] == 1 and elf[5] == 1, "Expected 32-bit little-endian ELF"

    e_shoff, = struct.unpack_from("<I", elf, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 46)
    shdrs = [struct.unpack_from("<10I", elf, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    shstr_off, shstr_sz = shdrs[e_shstrndx][4], shdrs[e_shstrndx][5]
    shstr = elf[shstr_off:shstr_off + shstr_sz]

    secs = {}
    syms = {}
    for sh in shdrs:
        nm_off, stype, sflags, saddr, soff, ssz = sh[:6]
        nm = shstr[nm_off:shstr.index(0, nm_off)].decode("latin1")
        data = elf[soff:soff + ssz] if stype != 8 else b"\x00" * ssz
        secs[nm] = (stype, sflags, saddr, ssz, data)
        if stype == 2:  # SHT_SYMTAB
            str_off, str_sz = shdrs[sh[6]][4], shdrs[sh[6]][5]
            strtab = elf[str_off:str_off + str_sz]
            for pos in range(soff, soff + ssz, 16):
                st_name, st_val, st_size = struct.unpack_from("<III", elf, pos)
                sym_nm = strtab[st_name:strtab.find(b"\0", st_name)].decode("latin1")
                if sym_nm:
                    syms[sym_nm] = (st_val, st_size)

    # 1. Zero 0x00000000 words in all executable sections
    bad = []
    for nm, (stype, sflags, saddr, ssz, data) in secs.items():
        if (sflags & 0x4) and stype == 1:
            for off in range(0, ssz, 4):
                if struct.unpack_from("<I", data, off)[0] == 0:
                    bad.append((nm, hex(saddr + off)))
                    break
    assert not bad, f"Loongson-2F NOP erratum violation (0x00000000 in exec section): {bad}"

    # 2. Required symbols & alignment
    missing = REQUIRED_SYMS - set(syms.keys())
    assert not missing, f"Missing required cache/TLB symbols: {sorted(missing)}"
    save_va = syms["m3_shootdown_save"][0]
    assert (save_va & 0x1F) == 0, f"m3_shootdown_save (0x{save_va:08x}) must be 32-byte aligned"

    # 3. RR01 check: m3_hal_flush_dcache_page must not touch m3_pfn_uncached
    flush_va = syms["m3_hal_flush_dcache_page"][0]
    bmp_lo = syms["m3_pfn_uncached"][0] & 0xFFFF
    flush_sec = next((d for (t, fl, a, sz, d) in secs.values() if t == 1 and a <= flush_va < a + sz), None)
    assert flush_sec is not None, "Could not locate m3_hal_flush_dcache_page code section"
    sec_base = next(a for (t, fl, a, sz, d) in secs.values() if d is flush_sec)
    pc = flush_va
    insns = []
    while pc - sec_base + 4 <= len(flush_sec):
        w, = struct.unpack_from("<I", flush_sec, pc - sec_base)
        insns.append(w)
        pc += 4
        if w == 0x03E00008:  # jr $ra
            break
    assert not any(((w >> 26) in (0x09, 0x0D)) and (w & 0xFFFF) == bmp_lo for w in insns), \
        "RR01 violation: m3_hal_flush_dcache_page references m3_pfn_uncached!"

    print(f"[PASS] Loongson-2F ELF Audit: {elf_path.name} ({len(syms)} symbols, 0 NOP-0x0 words, 32B save align, RR01 clean)")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} <path/to/NT8089B.ELF>")
    audit_elf(Path(sys.argv[1]))
