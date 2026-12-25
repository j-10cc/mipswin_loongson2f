#!/usr/bin/env python3
from __future__ import annotations
"""G1 + G2 Verification Suite for Boot / Loongson-2F Cache Coherency:
Covers B01, B02, R01, R15, R16, RR01, and RR02 directly against compiled
release/candidate-NT351/Yeeloong8089B-NT351/NT8089B.ELF & PE drivers.
"""
import gzip
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CAND_DIR = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(os.environ.get("CAND_DIR", str(ROOT / "release" / "nt351")))
CAND_PKG = CAND_DIR / "Yeeloong8089B-NT351"
ELF_PATH = CAND_PKG / "NT8089B.ELF"
DBG_ELF_PATH = (CAND_DIR / "nt8089b-debug.elf") if (CAND_DIR / "nt8089b-debug.elf").exists() else ELF_PATH


def load_elf_sections_and_symbols(elf_path: Path, dbg_path: Path):
    elf = elf_path.read_bytes()
    e_shoff, = struct.unpack_from("<I", elf, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 46)
    shstr_off, shstr_sz = struct.unpack_from("<II", elf, e_shoff + e_shstrndx * e_shentsize + 16)
    shstr = elf[shstr_off:shstr_off + shstr_sz]
    secs = {}
    for i in range(e_shnum):
        nm_off, stype, sflags, saddr, soff, ssz = struct.unpack_from("<6I", elf, e_shoff + i * e_shentsize)
        nm = shstr[nm_off:shstr.index(0, nm_off)].decode("latin1")
        data = elf[soff:soff + ssz] if stype != 8 else b"\x00" * ssz
        secs[nm] = {"type": stype, "flags": sflags, "addr": saddr, "size": ssz, "data": data}

    dbg = dbg_path.read_bytes()
    d_shoff, = struct.unpack_from("<I", dbg, 32)
    d_shentsize, d_shnum = struct.unpack_from("<HH", dbg, 46)
    shdrs = [struct.unpack_from("<10I", dbg, d_shoff + i * d_shentsize) for i in range(d_shnum)]
    syms = {}
    for sh in shdrs:
        if sh[1] == 2:  # SHT_SYMTAB
            sym_off, sym_sz, str_idx = sh[4], sh[5], sh[6]
            str_off, str_sz = shdrs[str_idx][4], shdrs[str_idx][5]
            strtab = dbg[str_off:str_off + str_sz]
            for pos in range(sym_off, sym_off + sym_sz, 16):
                st_name, st_val, st_size = struct.unpack_from("<III", dbg, pos)
                end = strtab.find(b"\0", st_name)
                nm = strtab[st_name:end].decode("latin1")
                if nm:
                    syms[nm] = (st_val, st_size)
    return secs, syms


class Mips3CacheTlbCpu:
    """Cycle-deterministic MIPS III / Loongson-2F interpreter executing actual NT8089B.ELF machine code."""

    def __init__(self, secs: dict):
        self.mem = bytearray(0x02000000)  # 32 MiB physical RAM window
        for sec in secs.values():
            va = sec["addr"]
            if 0x80000000 <= va < 0x82000000 and sec["type"] == 1:
                pa = va & 0x1FFFFFFF
                self.mem[pa:pa + len(sec["data"])] = sec["data"]
        self.gpr = [0] * 32
        self.cp0 = {0: 0, 2: 0, 3: 0, 5: 0, 10: 0, 12: 0x24000001, 22: 0}
        self.jtlb = [{"pm": 0, "hi": (0x80000000 + i * 0x2000), "lo0": 0, "lo1": 0} for i in range(64)]
        self.cache_ops = []  # (op, va)
        self.xkphys_rd64 = None
        self.xkphys_wr64 = None
        self.xkphys_rd32 = None
        self.xkphys_wr32 = None

    @staticmethod
    def s32(v: int) -> int:
        v &= 0xFFFFFFFF
        return (v | 0xFFFFFFFF00000000) if (v & 0x80000000) else v

    @staticmethod
    def s16(v: int) -> int:
        v &= 0xFFFF
        return v - 0x10000 if (v & 0x8000) else v

    def rd32(self, va: int) -> int:
        pa = va & 0x1FFFFFFF
        return struct.unpack_from("<I", self.mem, pa)[0]

    def wr32(self, va: int, val: int) -> None:
        pa = va & 0x1FFFFFFF
        struct.pack_into("<I", self.mem, pa, val & 0xFFFFFFFF)

    def rd64(self, va: int) -> int:
        pa = va & 0x1FFFFFFF
        return struct.unpack_from("<Q", self.mem, pa)[0]

    def wr64(self, va: int, val: int) -> None:
        pa = va & 0x1FFFFFFF
        struct.pack_into("<Q", self.mem, pa, val & 0xFFFFFFFFFFFFFFFF)

    def _exec_one(self, pc: int, insn: int):
        op = (insn >> 26) & 0x3F
        rs = (insn >> 21) & 0x1F
        rt = (insn >> 16) & 0x1F
        rd = (insn >> 11) & 0x1F
        sa = (insn >> 6) & 0x1F
        fn = insn & 0x3F
        imm = insn & 0xFFFF
        simm = self.s16(imm)
        branch_to = None

        if insn == 0 or (op == 0 and fn == 0x0F):  # nop / sync
            pass
        elif op == 0:
            if fn == 0x00:  # sll
                self.gpr[rd] = self.s32((self.gpr[rt] & 0xFFFFFFFF) << sa)
            elif fn == 0x02:  # srl
                self.gpr[rd] = self.s32((self.gpr[rt] & 0xFFFFFFFF) >> sa)
            elif fn == 0x03:  # sra
                v32 = self.gpr[rt] & 0xFFFFFFFF
                if v32 & 0x80000000:
                    v32 = ((v32 >> sa) | (0xFFFFFFFF << (32 - sa))) & 0xFFFFFFFF if sa else v32
                else:
                    v32 >>= sa
                self.gpr[rd] = self.s32(v32)
            elif fn == 0x04:  # sllv
                self.gpr[rd] = self.s32((self.gpr[rt] & 0xFFFFFFFF) << (self.gpr[rs] & 0x1F))
            elif fn == 0x06:  # srlv
                self.gpr[rd] = self.s32((self.gpr[rt] & 0xFFFFFFFF) >> (self.gpr[rs] & 0x1F))
            elif fn == 0x08:  # jr
                branch_to = self.gpr[rs] & 0xFFFFFFFF
            elif fn == 0x09:  # jalr
                self.gpr[rd] = self.s32(pc + 8)
                branch_to = self.gpr[rs] & 0xFFFFFFFF
            elif fn == 0x21:  # addu
                self.gpr[rd] = self.s32((self.gpr[rs] & 0xFFFFFFFF) + (self.gpr[rt] & 0xFFFFFFFF))
            elif fn == 0x23:  # subu
                self.gpr[rd] = self.s32((self.gpr[rs] & 0xFFFFFFFF) - (self.gpr[rt] & 0xFFFFFFFF))
            elif fn == 0x24:  # and
                self.gpr[rd] = self.gpr[rs] & self.gpr[rt]
            elif fn == 0x25:  # or
                self.gpr[rd] = self.gpr[rs] | self.gpr[rt]
            elif fn == 0x26:  # xor
                self.gpr[rd] = self.gpr[rs] ^ self.gpr[rt]
            elif fn == 0x27:  # nor
                self.gpr[rd] = (~(self.gpr[rs] | self.gpr[rt])) & 0xFFFFFFFFFFFFFFFF
            elif fn == 0x2A:  # slt
                a = self.gpr[rs] if self.gpr[rs] < 0x8000000000000000 else self.gpr[rs] - (1 << 64)
                b = self.gpr[rt] if self.gpr[rt] < 0x8000000000000000 else self.gpr[rt] - (1 << 64)
                self.gpr[rd] = 1 if a < b else 0
            elif fn == 0x2B:  # sltu
                self.gpr[rd] = 1 if (self.gpr[rs] & 0xFFFFFFFFFFFFFFFF) < (self.gpr[rt] & 0xFFFFFFFFFFFFFFFF) else 0
            elif fn == 0x3C:  # dsll32
                self.gpr[rd] = (self.gpr[rt] << (sa + 32)) & 0xFFFFFFFFFFFFFFFF
            elif fn == 0x3E:  # dsrl32
                self.gpr[rd] = (self.gpr[rt] & 0xFFFFFFFFFFFFFFFF) >> (sa + 32)
            else:
                raise RuntimeError(f"Unhandled SPECIAL fn=0x{fn:x} at 0x{pc:08x} (0x{insn:08x})")
        elif op == 0x01:  # REGIMM (bltz / bgez)
            sval = self.gpr[rs] if self.gpr[rs] < 0x8000000000000000 else self.gpr[rs] - (1 << 64)
            if (rt == 0x00 and sval < 0) or (rt == 0x01 and sval >= 0):
                branch_to = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
        elif op == 0x03:  # jal
            self.gpr[31] = self.s32(pc + 8)
            branch_to = ((pc + 4) & 0xF0000000) | ((insn & 0x03FFFFFF) << 2)
        elif op == 0x02:  # j
            branch_to = ((pc + 4) & 0xF0000000) | ((insn & 0x03FFFFFF) << 2)
        elif op == 0x04:  # beq
            if self.gpr[rs] == self.gpr[rt]:
                branch_to = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
        elif op == 0x05:  # bne
            if self.gpr[rs] != self.gpr[rt]:
                branch_to = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
        elif op == 0x06:  # blez
            sval = self.gpr[rs] if self.gpr[rs] < 0x8000000000000000 else self.gpr[rs] - (1 << 64)
            if sval <= 0:
                branch_to = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
        elif op == 0x07:  # bgtz
            sval = self.gpr[rs] if self.gpr[rs] < 0x8000000000000000 else self.gpr[rs] - (1 << 64)
            if sval > 0:
                branch_to = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
        elif op == 0x09:  # addiu
            self.gpr[rt] = self.s32((self.gpr[rs] & 0xFFFFFFFF) + simm)
        elif op == 0x0A:  # slti
            sval = self.gpr[rs] if self.gpr[rs] < 0x8000000000000000 else self.gpr[rs] - (1 << 64)
            self.gpr[rt] = 1 if sval < simm else 0
        elif op == 0x0B:  # sltiu
            uimm = simm & 0xFFFFFFFFFFFFFFFF
            self.gpr[rt] = 1 if (self.gpr[rs] & 0xFFFFFFFFFFFFFFFF) < uimm else 0
        elif op == 0x0C:  # andi
            self.gpr[rt] = self.gpr[rs] & imm
        elif op == 0x0D:  # ori
            self.gpr[rt] = self.gpr[rs] | imm
        elif op == 0x0E:  # xori
            self.gpr[rt] = self.gpr[rs] ^ imm
        elif op == 0x0F:  # lui
            self.gpr[rt] = self.s32(imm << 16)
        elif op == 0x10:  # COP0
            if rs == 0x00:  # mfc0
                self.gpr[rt] = self.s32(self.cp0.get(rd, 0))
            elif rs == 0x01:  # dmfc0
                self.gpr[rt] = self.cp0.get(rd, 0) & 0xFFFFFFFFFFFFFFFF
            elif rs == 0x04:  # mtc0
                self.cp0[rd] = self.gpr[rt] & 0xFFFFFFFF
            elif rs == 0x05:  # dmtc0
                self.cp0[rd] = self.gpr[rt] & 0xFFFFFFFFFFFFFFFF
            elif rs == 0x10 and fn == 0x01:  # tlbr
                idx = self.cp0[0] & 0x3F
                ent = self.jtlb[idx]
                self.cp0[5] = ent["pm"]
                self.cp0[10] = ent["hi"]
                self.cp0[2] = ent["lo0"]
                self.cp0[3] = ent["lo1"]
            elif rs == 0x10 and fn == 0x02:  # tlbwi
                idx = self.cp0[0] & 0x3F
                self.jtlb[idx] = {
                    "pm": self.cp0[5],
                    "hi": self.cp0[10],
                    "lo0": self.cp0[2],
                    "lo1": self.cp0[3],
                }
            else:
                raise RuntimeError(f"Unhandled COP0 insn 0x{insn:08x} at 0x{pc:08x}")
        elif op == 0x20:  # lb
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            b = self.mem[pa]
            self.gpr[rt] = self.s32(b - 256 if (b & 0x80) else b)
        elif op == 0x21:  # lh
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            h, = struct.unpack_from("<h", self.mem, pa)
            self.gpr[rt] = self.s32(h)
        elif op == 0x23:  # lw
            ea = (self.gpr[rs] + simm) & 0xFFFFFFFFFFFFFFFF
            if self.xkphys_rd32 is not None and (ea & 0xF000000000000000) == 0x9000000000000000:
                self.gpr[rt] = self.s32(self.xkphys_rd32(ea & 0xFFFFFFFFF))
            else:
                self.gpr[rt] = self.s32(self.rd32(ea & 0xFFFFFFFF))
        elif op == 0x24:  # lbu
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            self.gpr[rt] = self.mem[pa]
        elif op == 0x25:  # lhu
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            self.gpr[rt], = struct.unpack_from("<H", self.mem, pa)
        elif op == 0x28:  # sb
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            self.mem[pa] = self.gpr[rt] & 0xFF
        elif op == 0x29:  # sh
            pa = ((self.gpr[rs] + simm) & 0xFFFFFFFF) & 0x1FFFFFFF
            struct.pack_into("<H", self.mem, pa, self.gpr[rt] & 0xFFFF)
        elif op == 0x2B:  # sw
            ea = (self.gpr[rs] + simm) & 0xFFFFFFFFFFFFFFFF
            if self.xkphys_wr32 is not None and (ea & 0xF000000000000000) == 0x9000000000000000:
                self.xkphys_wr32(ea & 0xFFFFFFFFF, self.gpr[rt] & 0xFFFFFFFF)
            else:
                self.wr32(ea & 0xFFFFFFFF, self.gpr[rt])
        elif op == 0x37:  # ld
            ea = (self.gpr[rs] + simm) & 0xFFFFFFFFFFFFFFFF
            if self.xkphys_rd64 is not None and (ea & 0xF000000000000000) == 0x9000000000000000:
                self.gpr[rt] = self.xkphys_rd64(ea & 0xFFFFFFFFF) & 0xFFFFFFFFFFFFFFFF
            else:
                self.gpr[rt] = self.rd64(ea & 0xFFFFFFFF)
        elif op == 0x3F:  # sd
            ea = (self.gpr[rs] + simm) & 0xFFFFFFFFFFFFFFFF
            if self.xkphys_wr64 is not None and (ea & 0xF000000000000000) == 0x9000000000000000:
                self.xkphys_wr64(ea & 0xFFFFFFFFF, self.gpr[rt] & 0xFFFFFFFFFFFFFFFF)
            else:
                self.wr64(ea & 0xFFFFFFFF, self.gpr[rt])
        elif op == 0x2F:  # cache
            va = (self.gpr[rs] + simm) & 0xFFFFFFFF
            self.cache_ops.append((rt, va))
        else:
            raise RuntimeError(f"Unhandled opcode 0x{op:x} at 0x{pc:08x} (0x{insn:08x})")

        self.gpr[0] = 0
        return branch_to

    def call(self, func_va: int, a0: int = 0, a1: int = 0, a2: int = 0, a3: int = 0, max_steps: int = 200000):
        sentinel_ra = 0x803FFF00
        self.gpr[4] = self.s32(a0)
        self.gpr[5] = self.s32(a1)
        self.gpr[6] = self.s32(a2)
        self.gpr[7] = self.s32(a3)
        self.gpr[29] = self.s32(0x803FFE00)
        self.gpr[31] = self.s32(sentinel_ra)
        pc = func_va & 0xFFFFFFFF
        steps = 0
        while pc != sentinel_ra:
            if steps >= max_steps:
                raise RuntimeError(f"Exceeded {max_steps} steps at PC=0x{pc:08x}")
            insn = self.rd32(pc)
            btarget = self._exec_one(pc, insn)
            steps += 1
            if btarget is not None:
                delay_insn = self.rd32(pc + 4)
                assert self._exec_one(pc + 4, delay_insn) is None
                steps += 1
                pc = btarget
            else:
                pc = (pc + 4) & 0xFFFFFFFF


def get_pfn_bit(cpu: Mips3CacheTlbCpu, bitmap_va: int, pfn: int) -> int:
    w = cpu.rd32(bitmap_va + ((pfn >> 5) << 2))
    return (w >> (pfn & 31)) & 1


def set_pfn_bit(cpu: Mips3CacheTlbCpu, bitmap_va: int, pfn: int, val: int) -> None:
    addr = bitmap_va + ((pfn >> 5) << 2)
    w = cpu.rd32(addr)
    if val:
        w |= (1 << (pfn & 31))
    else:
        w &= ~(1 << (pfn & 31))
    cpu.wr32(addr, w)


# ============================================================================
# 1. G1 Static & Disassembly Gate (R01, RR01, RR02, PE Driver Gates)
# ============================================================================
def test_g1_binary_and_disassembly(secs: dict, syms: dict):
    # 1a. Zero 0x00000000 words in executable ELF sections
    for nm, s in secs.items():
        if (s["flags"] & 0x4) and s["type"] == 1:
            for off in range(0, s["size"], 4):
                w, = struct.unpack_from("<I", s["data"], off)
                assert w != 0, f"Forbidden 0x00000000 word in {nm}+0x{off:x}"

    # 1b. Verify symbol presence for RR01/RR02
    req_syms = {
        "m3_tlb_wi_common", "m3_tlb_wr_common", "m3_tlb_resume",
        "m3_promote_pfn_uncached", "m3_reclaim_pfn_if_unmapped",
        "m3_hal_change_color_page", "m3_hal_flush_dcache_page", "m0_zero_page",
        "m3_pfn_uncached", "m3_cache_mode", "m3_stats_mode", "m3_shootdown_save",
    }
    missing = req_syms - set(syms.keys())
    assert not missing, f"Missing ELF symbols: {missing}"
    assert (syms["m3_shootdown_save"][0] & 0x1F) == 0, "m3_shootdown_save must be 32B aligned"
    assert syms["m3_pfn_uncached"][1] == 8192 or secs[".bss"]["size"] >= 8192

    # 1c. RR01 static disassembly proof on m3_hal_flush_dcache_page:
    # Must NOT reference m3_pfn_uncached upper/lower address, and must use $a1 for PFN, $a2 for Length
    cpu = Mips3CacheTlbCpu(secs)
    flush_va = syms["m3_hal_flush_dcache_page"][0]
    bmp_hi = (syms["m3_pfn_uncached"][0] >> 16) & 0xFFFF
    bmp_lo = syms["m3_pfn_uncached"][0] & 0xFFFF
    flush_insns = []
    pc = flush_va
    while True:
        w = cpu.rd32(pc)
        flush_insns.append(w)
        pc += 4
        if w == 0x03e00008:  # jr $ra
            flush_insns.append(cpu.rd32(pc))
            break
    # Check that m3_pfn_uncached address pair (lui ..., bmp_hi + ori/addiu ..., bmp_lo) never appears
    has_bmp_ref = any(
        ((w >> 26) in (0x0D, 0x09)) and (w & 0xFFFF) == bmp_lo for w in flush_insns
    )
    assert not has_bmp_ref, "RR01 regression: m3_hal_flush_dcache_page still touches m3_pfn_uncached!"
    assert 0x00054402 in flush_insns, "Expected `srl $t0, $a1, 16` (PFN in $a1)"
    assert 0x00054300 in flush_insns, "Expected `sll $t0, $a1, 12` (PFN in $a1)"

    # 1d. Verify m0_zero_page & m3_hal_change_color_page call/tail-jump m3_reclaim_pfn_if_unmapped
    reclaim_tgt = (syms["m3_reclaim_pfn_if_unmapped"][0] >> 2) & 0x03FFFFFF
    reclaim_jal = 0x0C000000 | reclaim_tgt
    reclaim_j = 0x08000000 | reclaim_tgt
    chg_va = syms["m3_hal_change_color_page"][0]
    chg_words = [cpu.rd32(chg_va + i * 4) for i in range(40)]
    assert reclaim_jal in chg_words or reclaim_j in chg_words
    zp_va, zp_sz = syms["m0_zero_page"]
    zp_words = [cpu.rd32(zp_va + off) for off in range(0, max(zp_sz, 64), 4)]
    assert reclaim_jal in zp_words or reclaim_j in zp_words

    # 1e. Verify clean 6-file end-user release layout + YLPK8089 embedded payloads + PE audits
    top_entries = {p.name for p in CAND_PKG.iterdir() if p.name != ".DS_Store"}
    expected_top = {"NT8089B.ELF", "boot.cfg", "HAL8089B.DLL", "YLSETUP.EXE", "README.txt", "SHA256SUMS"}
    assert top_entries == expected_top, f"Unexpected release directory entries: {sorted(top_entries)}"

    sys.path.insert(0, str(ROOT / "src" / "nt-toolchain"))
    from pack_ylsetup import extract_all

    ylsetup_raw = (CAND_PKG / "YLSETUP.EXE").read_bytes()
    embedded = extract_all(CAND_PKG / "YLSETUP.EXE")
    expected_keys = {
        "SM712.SYS", "SM712.INF", "CS5536AC.SYS", "CS5536AC.DLL", "YLPOWER.SYS",
        "YLRAMD.SYS", "USB8089.SYS", "RTL8139.SYS", "OEMNADRL.INF", "RTL8187B.SYS",
        "OEMNADWL.INF", "OEMSETUP.INF", "YLPANEL.EXE", "ACTEST.EXE", "WAVTEST.EXE",
        "ECCTL.EXE", "USBCTL.EXE", "WIFICTL.EXE",
    }
    assert set(embedded.keys()) == expected_keys, f"YLPK payload mismatch: {sorted(embedded.keys())}"

    pe_targets = [
        ("YLSETUP.EXE", ylsetup_raw, False, False, True),
        ("YLPANEL.EXE", embedded["YLPANEL.EXE"], False, False, True),
        ("SM712.SYS", embedded["SM712.SYS"], False, False, False),
        ("RTL8139.SYS", embedded["RTL8139.SYS"], True, False, False),
        ("CS5536AC.SYS", embedded["CS5536AC.SYS"], True, False, False),
        ("CS5536AC.DLL", embedded["CS5536AC.DLL"], False, False, False),
        ("YLPOWER.SYS", embedded["YLPOWER.SYS"], False, False, False),
        ("YLRAMD.SYS", embedded["YLRAMD.SYS"], False, False, False),
        ("USB8089.SYS", embedded["USB8089.SYS"], True, True, False),
        ("RTL8187B.SYS", embedded["RTL8187B.SYS"], False, False, False),
        ("ACTEST.EXE", embedded["ACTEST.EXE"], False, False, False),
        ("WAVTEST.EXE", embedded["WAVTEST.EXE"], False, False, False),
        ("ECCTL.EXE", embedded["ECCTL.EXE"], False, False, False),
        ("USBCTL.EXE", embedded["USBCTL.EXE"], False, False, False),
        ("WIFICTL.EXE", embedded["WIFICTL.EXE"], False, False, False),
    ]
    for rel, raw, need_dma_flush, need_kesync, need_rsrc in pe_targets:
        pe_off, = struct.unpack_from("<I", raw, 0x3C)
        nsec, = struct.unpack_from("<H", raw, pe_off + 6)
        optsz, = struct.unpack_from("<H", raw, pe_off + 20)
        opt = pe_off + 24
        rsrc_rva, rsrc_sz = struct.unpack_from("<II", raw, opt + 96 + 2 * 8)
        exc_rva, exc_sz = struct.unpack_from("<II", raw, opt + 96 + 3 * 8)
        rel_rva, rel_sz = struct.unpack_from("<II", raw, opt + 96 + 5 * 8)
        assert exc_rva != 0 and exc_sz != 0, f"Missing .pdata in {rel}"
        assert rel_rva != 0 and rel_sz != 0, f"Missing .reloc in {rel}"
        if need_rsrc:
            assert rsrc_rva != 0 and rsrc_sz >= 0x390, f"Missing .rsrc icon directory in {rel}"
        assert b"KeSynchronizeExecution\x00" not in raw, f"Forbidden Loongson-2F BTB-hazard KeSynchronizeExecution import in {rel}"
        _, vsz, _, rawsz, rawoff = struct.unpack_from("<8sIIII", raw, opt + optsz)
        words = [struct.unpack_from("<I", raw, rawoff + i)[0] for i in range(0, min(vsz, rawsz) & ~3, 4)]
        if need_kesync:
            has_mfc0_sr = any((w & 0xFFE0FFFF) == 0x40006000 for w in words)
            has_mtc0_sr = any((w & 0xFFE0FFFF) == 0x40806000 for w in words)
            assert has_mfc0_sr and has_mtc0_sr, f"Missing inline CP0 Status.IE serialization in {rel}"
        if need_dma_flush:
            cops = {(w >> 16) & 0x1F for w in words if (w >> 26) == 0x2F}
            assert {0x15, 0x17}.issubset(cops), f"{rel} missing KSEG0 L1/L2 cache ops 0x15/0x17: {cops}"

    print(f"[PASS] G1 Static/Disasm Gate: Clean {len(expected_top)}-file release, YLPK8089 ({len(embedded)} embedded files, {len(ylsetup_raw)}B YLSETUP.EXE), NT8089B.ELF 0-zero-words, RR01/RR02 encodings, KSEG0 DMA flushes, .pdata/.reloc & CP0 Status.IE serialization verified.")


# ============================================================================
# 2. G2 Machine-Code Execution of RR01 & RR02 on Real NT8089B.ELF Instructions
# ============================================================================
def test_g2_rr01_rr02_machine_code(secs: dict, syms: dict):
    cpu = Mips3CacheTlbCpu(secs)
    tlb_wi_va = syms["m3_tlb_wi_common"][0]
    tlb_res_va = syms["m3_tlb_resume"][0]
    chg_va = syms["m3_hal_change_color_page"][0]
    flush_va = syms["m3_hal_flush_dcache_page"][0]
    zp_va = syms["m0_zero_page"][0]
    bmp_va = syms["m3_pfn_uncached"][0]

    # Enable M3 Mode 2 (selective per-page color-aware caching) & 64-entry Loongson-2F JTLB
    cpu.wr32(syms["clean_tlb_slots"][0], 64)
    cpu.wr32(syms["m3_cache_mode"][0], 2)
    cpu.wr32(syms["m3_stats_mode"][0], 2)

    def run_tlbwi_pair(slot_idx: int, vpn2_va: int, asid: int, elo0: int, elo1: int) -> tuple[int, int]:
        cpu.cp0[0] = slot_idx & 0x3F
        cpu.cp0[5] = 0
        cpu.cp0[10] = (vpn2_va & ~0x1FFF) | (asid & 0xFF)
        cpu.cp0[2] = elo0 & 0xFFFFFFFF
        cpu.cp0[3] = elo1 & 0xFFFFFFFF
        cpu.wr32(tlb_res_va, 0x803FFF00)  # m3_tlb_resume -> sentinel_ra
        # Seed 64-bit upper halves in $t0..$t9 to prove 64-bit GPR preservation across shootdown!
        sentinels = {r: (0xCAFEBABE00000000 | (r << 16) | 0x1234) for r in range(8, 16)}
        for r, v in sentinels.items():
            cpu.gpr[r] = v
        cpu.call(tlb_wi_va)
        for r, v in sentinels.items():
            assert (cpu.gpr[r] & 0xFFFFFFFFFFFFFFFF) == v, f"GPR ${r} upper 32 bits clobbered!"
        ent = cpu.jtlb[slot_idx]
        return ent["lo0"] & 0xFFFFFFFF, ent["lo1"] & 0xFFFFFFFF

    # --- RR02 Test A: MMIO (>= 256 MiB) & M0_DIAG (0x02ff) never enter bitmap or cache flush ---
    cpu.cache_ops.clear()
    lo0_mmio, lo1_diag = run_tlbwi_pair(
        0, 0xC0000000, 0x01,
        (0x1FD00 << 6) | (3 << 3) | 0x7,
        (0x002FF << 6) | (3 << 3) | 0x7,
    )
    assert ((lo0_mmio >> 3) & 7) == 2 and ((lo1_diag >> 3) & 7) == 2
    assert get_pfn_bit(cpu, bmp_va, 0x02FF) == 0 and len(cpu.cache_ops) == 0

    # --- RR02 Test B: CCA=3 first (same color, different ASIDs & sibling EntryLo), then explicit CCA=2! ---
    pfn_a = 0x1234  # color = 0 (even page -> EntryLo0 of VPN2 0xC0004000)
    sib_pfn = 0x1235  # color = 1 (odd page -> EntryLo1 of VPN2 0xC0004000)
    lo0_c3, lo1_c3 = run_tlbwi_pair(
        11, 0xC0004000, 0x05,
        (pfn_a << 6) | (3 << 3) | 0x7,
        (sib_pfn << 6) | (3 << 3) | 0x7,
    )
    assert ((lo0_c3 >> 3) & 7) == 3 and ((lo1_c3 >> 3) & 7) == 3
    assert get_pfn_bit(cpu, bmp_va, pfn_a) == 0 and get_pfn_bit(cpu, bmp_va, sib_pfn) == 0

    # Install a second same-color CCA=3 mapping of pfn_a in slot 37 (EntryLo0, ASID 0x19)
    lo0_s37, _ = run_tlbwi_pair(
        37, 0xD1004000, 0x19,
        (pfn_a << 6) | (3 << 3) | 0x7,
        0,
    )
    assert ((lo0_s37 >> 3) & 7) == 3

    cpu.cache_ops.clear()
    # Now load EXPLICIT CCA=2 mapping (e.g. MmMapIoSpace(..., CacheEnable=FALSE)) on pfn_a in slot 50 (EntryLo1)!
    _, lo1_exp_uc = run_tlbwi_pair(
        50, 0xE0002000, 0x00,
        0,
        (pfn_a << 6) | (2 << 3) | 0x7,
    )
    assert ((lo1_exp_uc >> 3) & 7) == 2
    assert get_pfn_bit(cpu, bmp_va, pfn_a) == 1, "RR02: Explicit CCA=2 on RAM must set m3_pfn_uncached!"
    assert get_pfn_bit(cpu, bmp_va, sib_pfn) == 0, "Sibling PFN must not be polluted!"
    # Verify all 4 colors flushed in L1-D/I + KSEG0 L1/L2, and BOTH prior JTLB slots (11 & 37) downgraded to CCA=2!
    ops_seen = {op for op, _ in cpu.cache_ops}
    assert {0x00, 0x01, 0x15, 0x17}.issubset(ops_seen)
    assert ((cpu.jtlb[11]["lo0"] >> 3) & 7) == 2 and ((cpu.jtlb[11]["lo1"] >> 3) & 7) == 3
    assert ((cpu.jtlb[37]["lo0"] >> 3) & 7) == 2
    # Subsequent same-color CCA=3 refill on pfn_a MUST now be forced to CCA=2!
    lo0_after, _ = run_tlbwi_pair(
        12, 0xC2004000, 0x02,
        (pfn_a << 6) | (3 << 3) | 0x7,
        0,
    )
    assert ((lo0_after >> 3) & 7) == 2

    # --- RR02 Test C: Reverse order — explicit CCA=2 FIRST, then same-color CCA=3 ---
    pfn_b = 0x1502  # color = 2
    assert get_pfn_bit(cpu, bmp_va, pfn_b) == 0
    lo0_b1, _ = run_tlbwi_pair(20, 0xC0002000, 0x00, (pfn_b << 6) | (2 << 3) | 0x7, 0)
    assert ((lo0_b1 >> 3) & 7) == 2 and get_pfn_bit(cpu, bmp_va, pfn_b) == 1
    cpu.cache_ops.clear()
    lo0_b1_repeat, _ = run_tlbwi_pair(22, 0xC0006000, 0x00, (pfn_b << 6) | (2 << 3) | 0x7, 0)
    assert ((lo0_b1_repeat >> 3) & 7) == 2 and len(cpu.cache_ops) == 0, "Repeat explicit CCA=2 refill must skip 4-color flush!"
    lo0_b2, _ = run_tlbwi_pair(21, 0xC0002000, 0x00, (pfn_b << 6) | (3 << 3) | 0x7, 0)
    assert ((lo0_b2 >> 3) & 7) == 2  # Forced uncached!
    cpu.jtlb[20]["lo0"] = 0
    cpu.jtlb[21]["lo0"] = 0
    cpu.jtlb[22]["lo0"] = 0

    # --- RR01 Test D: HalFlushDcachePage(Color, PageFrame=0x0123, Length=4096) MUST NOT touch PFN 0x1000 OR 0x0123! ---
    set_pfn_bit(cpu, bmp_va, 0x1000, 1)
    set_pfn_bit(cpu, bmp_va, 0x0123, 1)
    cpu.call(flush_va, 2, 0x0123, 4096)
    assert get_pfn_bit(cpu, bmp_va, 0x1000) == 1, "RR01 regression: Length=4096 cleared PFN 0x1000!"
    assert get_pfn_bit(cpu, bmp_va, 0x0123) == 1, "RR01: Ordinary HalFlushDcachePage must NOT reclaim PFN!"
    cpu.call(flush_va, 0, 0xFFFE, 16384)
    assert get_pfn_bit(cpu, bmp_va, 0x1000) == 1

    # --- RR01 Test E: HalChangeColorPage & m0_zero_page MUST NOT clear bitmap while live JTLB alias exists! ---
    # Slots 11, 12, 37, 50 still map pfn_a (V=1). Calling HalChangeColorPage or m0_zero_page must KEEP bit == 1!
    cpu.call(chg_va, 1, 0, pfn_a)
    assert get_pfn_bit(cpu, bmp_va, pfn_a) == 1, "RR01: Must not clear bitmap while JTLB slots map PFN!"
    cpu.jtlb[11]["lo0"] = 0
    cpu.jtlb[12]["lo0"] = 0
    cpu.jtlb[37]["lo0"] = 0
    # Slot 50 EntryLo1 is STILL live!
    cpu.call(zp_va, 0, 0, pfn_a)
    assert get_pfn_bit(cpu, bmp_va, pfn_a) == 1, "RR01: Must not clear bitmap while EntryLo1 in slot 50 still maps PFN!"
    # Now invalidate final JTLB alias in slot 50, then reclaim via m0_zero_page -> bit becomes 0!
    cpu.jtlb[50]["lo1"] = 0
    cpu.call(zp_va, 0, 0, pfn_a)
    assert get_pfn_bit(cpu, bmp_va, pfn_a) == 0, "RR01: Unmapped PFN should reclaim cleanly on HalZeroPage!"
    lo0_reclaimed, _ = run_tlbwi_pair(11, 0xC0004000, 0x05, (pfn_a << 6) | (3 << 3) | 0x7, 0)
    assert ((lo0_reclaimed >> 3) & 7) == 3

    # --- G4 Idle-Freeze Fix Test F: NT shifted VA colors ((color & 7) << 12) & clean same-color KSEG0 fast path ---
    pfn_clean = 0x1333  # physical color = 3 -> NT passes 0x3000
    assert get_pfn_bit(cpu, bmp_va, pfn_clean) == 0
    pa_clean = pfn_clean << 12
    cpu.mem[pa_clean:pa_clean + 4096] = b"\xAA" * 4096
    cpu.cache_ops.clear()
    cpu.call(zp_va, 0x3000, 0x3000, pfn_clean)
    assert cpu.mem[pa_clean:pa_clean + 4096] == b"\x00" * 4096
    assert len(cpu.cache_ops) == 0, "Clean same-color HalZeroPage(0x3000, 0x3000) must take KSEG0 fast path!"

    cpu.mem[pa_clean:pa_clean + 4096] = b"\x55" * 4096
    cpu.cache_ops.clear()
    cpu.call(zp_va, 0x1000, 0x2000, pfn_clean)
    assert cpu.mem[pa_clean:pa_clean + 4096] == b"\x00" * 4096
    assert {0x01, 0x15, 0x17}.issubset({op for op, _ in cpu.cache_ops}), "Cross-color shifted HalZeroPage must flush L1-D + KSEG0 L1/L2!"
    l1_pages = {va & 0xFFFFF000 for op, va in cpu.cache_ops if op == 0x01}
    assert l1_pages == {0x80001000, 0x80002000}, f"Shifted VA colors 0x1000/0x2000 decoded wrong: {l1_pages}"

    print("[PASS] G2 RR01/RR02/G4-Cache (Executed on NT8089B.ELF MIPS III code): Flush Length=4096 safe; live JTLB aliases preserved; explicit CCA=2 shoots down once; shifted VA color & KSEG0 zero-page fast path verified.")


# ============================================================================
# 3. B01 Read-Only Pre-Flight Verification (NTOSKRNL / NTKRNLMP / 26 HAL RVAs)
# ============================================================================
HAL_SITES_26 = [
    (0x02d4, 0x04110027, 0x00000000), (0x02f8, 0x240b0030, 0xad0a0000),
    (0x04a0, 0x1000051e, 0x00000000), (0x0514, 0x3c088000, 0x3c098001),
    (0x0538, 0x3c088000, 0x3c098001), (0x055c, 0x1000ffed, 0x00000000),
    (0x0564, 0x1000fff4, 0x00000000), (0x056c, 0x3c088000, 0x3c098001),
    (0x0590, 0x1000ffe0, 0x00000000), (0x05a0, 0x00064300, 0x3c098000),
    (0x0b14, 0x8fa80010, 0x8fa90014), (0x0bfc, 0x8fa80010, 0x8fa90014),
    (0x0c70, 0x2484ffe0, 0x10000374), (0x0c7c, 0x2484ffe0, 0x10000371),
    (0x0d40, 0x03e00008, 0x00000000), (0x0d48, 0x24080050, 0xac880000),
    (0x0d64, 0x40086000, 0x2409fffe), (0x0d88, 0x03e00008, 0x00000000),
    (0x1510, 0x24030004, 0x1483003b), (0x16c8, 0x24030004, 0x10830003),
    (0x18e0, 0x03e00008, 0x00001025), (0x18e8, 0x03e00008, 0x00001025),
    (0x1d60, 0x10000023, 0x341a000f), (0x1d78, 0x1000001d, 0x341a001c),
    (0x1d80, 0x1000001b, 0x341a001d), (0x1d98, 0x10000015, 0x341a0026),
]


def load_pe_bl_load_image(raw: bytes, new_base: int) -> bytearray:
    pe_off, = struct.unpack_from("<I", raw, 0x3C)
    nsec, = struct.unpack_from("<H", raw, pe_off + 6)
    optsz, = struct.unpack_from("<H", raw, pe_off + 20)
    opt = pe_off + 24
    orig_base, = struct.unpack_from("<I", raw, opt + 28)
    img_sz, = struct.unpack_from("<I", raw, opt + 56)
    hdr_sz, = struct.unpack_from("<I", raw, opt + 60)
    reloc_rva, reloc_sz = struct.unpack_from("<II", raw, opt + 96 + 5 * 8)

    img = bytearray(img_sz)
    img[:hdr_sz] = raw[:hdr_sz]
    sec_off = opt + optsz
    trimmed_sz = img_sz
    for i in range(nsec):
        nm, _, rva, rawsz, rawoff = struct.unpack_from("<8sIIII", raw, sec_off + i * 40)
        if nm.rstrip(b"\0") == b".reloc":
            trimmed_sz = (rva + 0xFFF) & ~0xFFF
        n = min(rawsz, img_sz - rva)
        img[rva:rva + n] = raw[rawoff:rawoff + n]

    delta = (new_base - orig_base) & 0xFFFFFFFF
    if delta and reloc_rva and reloc_sz:
        pos = reloc_rva
        end = reloc_rva + reloc_sz
        pair_hi_rva = None
        while pos + 8 <= end:
            page_rva, blk_sz = struct.unpack_from("<II", img, pos)
            if blk_sz < 8:
                break
            cnt = (blk_sz - 8) // 2
            entries = struct.unpack_from(f"<{cnt}H", img, pos + 8)
            i = 0
            while i < cnt:
                ent = entries[i]
                typ = ent >> 12
                off = page_rva + (ent & 0xFFF)
                if typ == 3:
                    v, = struct.unpack_from("<I", img, off)
                    struct.pack_into("<I", img, off, (v + delta) & 0xFFFFFFFF)
                elif typ == 5:
                    w, = struct.unpack_from("<I", img, off)
                    orig_tgt = (orig_base & 0xF0000000) | ((w & 0x03FFFFFF) << 2)
                    new_tgt = (orig_tgt + delta) & 0xFFFFFFFF
                    struct.pack_into("<I", img, off, (w & 0xFC000000) | ((new_tgt >> 2) & 0x03FFFFFF))
                elif typ == 4:
                    i += 1
                    lo = struct.unpack("<h", struct.pack("<H", entries[i]))[0]
                    w, = struct.unpack_from("<H", img, off)
                    v = ((w << 16) + lo + delta + 0x8000) >> 16
                    struct.pack_into("<H", img, off, v & 0xFFFF)
                elif typ == 1:
                    pair_hi_rva = off
                elif typ == 2:
                    w_lo = struct.unpack_from("<h", img, off)[0]
                    if pair_hi_rva is not None:
                        w_hi, = struct.unpack_from("<H", img, pair_hi_rva)
                        full = ((w_hi << 16) + w_lo + delta) & 0xFFFFFFFF
                        new_lo = struct.unpack("<h", struct.pack("<H", full & 0xFFFF))[0]
                        new_hi = ((full - new_lo) >> 16) & 0xFFFF
                        struct.pack_into("<H", img, pair_hi_rva, new_hi)
                        struct.pack_into("<H", img, off, full & 0xFFFF)
                        pair_hi_rva = None
                i += 1
            pos += blk_sz
    struct.pack_into("<I", img, opt + 28, new_base)
    struct.pack_into("<I", img, opt + 56, trimmed_sz)
    return img


def test_g2_b01_preflight(secs: dict, syms: dict):
    gz_path = ROOT / "media" / "SM712-R7-SATA.img.gz"
    if not gz_path.exists():
        print("[SKIP] media/SM712-R7-SATA.img.gz not present; skipping SATA HAL comparison.")
        return

    with gzip.open(gz_path, "rb") as f:
        disk = f.read(140 * 1024 * 1024)
    p_lba, _ = struct.unpack_from("<II", disk, 0x1BE + 8)
    part_off = p_lba * 512
    bps, spc, rsvd, nfats, root_ents, _, _, spf16 = struct.unpack_from("<HBHBHHBH", disk, part_off + 11)
    fat_off = part_off + rsvd * bps
    root_off = fat_off + nfats * spf16 * bps
    data_off = root_off + ((root_ents * 32 + bps - 1) // bps) * bps
    csz = spc * bps

    def read_chain(clus):
        out = bytearray()
        while 2 <= clus < 0xFFF8:
            off = data_off + (clus - 2) * csz
            out.extend(disk[off:off + csz])
            clus, = struct.unpack_from("<H", disk, fat_off + clus * 2)
        return bytes(out)

    def list_dir(buf):
        items = {}
        for off in range(0, len(buf), 32):
            b0 = buf[off]
            if b0 == 0:
                break
            if b0 == 0xE5 or buf[off + 11] == 0x0F or (buf[off + 11] & 8):
                continue
            base = buf[off:off + 8].decode("latin1").rstrip(" ")
            ext = buf[off + 8:off + 11].decode("latin1").rstrip(" ")
            nm = f"{base}.{ext}" if ext else base
            clus, sz = struct.unpack_from("<HI", buf, off + 26)
            items[nm.upper()] = (clus, sz)
        return items

    root0 = list_dir(disk[root_off:data_off])
    sata_files = {}
    for dname in ("MIPS", "SET899"):
        sub = list_dir(read_chain(root0[dname][0]))
        for fn in ("HAL8089B.DLL", "NTKRNLMP.EXE"):
            if fn in sub:
                c, sz = sub[fn]
                sata_files[f"{dname}/{fn}"] = read_chain(c)[:sz]

    # Run the ACTUAL compiled verify_common_hal(uint32_t hal_base) inside Mips3CacheTlbCpu!
    assert "verify_common_hal" in syms, "verify_common_hal symbol missing in nt8089b-debug.elf"
    vhal_va = syms["verify_common_hal"][0]
    cpu = Mips3CacheTlbCpu(secs)
    hal_load_va = 0x80350000

    hal_good = load_pe_bl_load_image(sata_files["SET899/HAL8089B.DLL"], hal_load_va)
    hal_bad = load_pe_bl_load_image(sata_files["MIPS/HAL8089B.DLL"], hal_load_va)

    pa = hal_load_va & 0x1FFFFFFF
    cpu.mem[pa:pa + len(hal_good)] = hal_good
    cpu.call(vhal_va, hal_load_va)
    assert (cpu.gpr[2] & 0xFFFFFFFF) == 1, "Compiled verify_common_hal rejected valid SET899/HAL8089B.DLL!"

    cpu.mem[pa:pa + len(hal_bad)] = hal_bad
    cpu.call(vhal_va, hal_load_va)
    assert (cpu.gpr[2] & 0xFFFFFFFF) == 0, "Compiled verify_common_hal failed to reject csum=0x1018a HAL!"

    for rva, _, _ in HAL_SITES_26:
        mut = bytearray(hal_good)
        mut[rva] ^= 0x01
        cpu.mem[pa:pa + len(mut)] = mut
        cpu.call(vhal_va, hal_load_va)
        assert (cpu.gpr[2] & 0xFFFFFFFF) == 0, f"Compiled verify_common_hal missed mutated RVA 0x{rva:x}!"

    print("[PASS] G2 B01 (Executed on NT8089B.ELF verify_common_hal): Accepted SET899/HAL8089B.DLL, rejected prototype csum=0x1018a HAL and all 26 RVA mutations.")


def test_g1_xbar_doubleword_disasm(secs: dict, syms: dict) -> None:
    """NT351-R1: Assert ls2f_read_xbar_u64 & ls2f_write_xbar_u64 emit true single 64-bit ld/sd."""
    def read_fn_words(fn_name: str) -> list[int]:
        assert fn_name in syms, f"Missing symbol {fn_name} in NT8089B.ELF"
        va, sz = syms[fn_name]
        assert sz >= 16 and (sz % 4) == 0, f"Unexpected size {sz} for {fn_name}"
        for sec in secs.values():
            if sec["type"] == 1 and sec["addr"] <= va and va + sz <= sec["addr"] + sec["size"]:
                off = va - sec["addr"]
                return list(struct.unpack_from(f"<{sz // 4}I", sec["data"], off))
        raise AssertionError(f"Could not locate section bytes for {fn_name} @ 0x{va:08x}")

    r_words = read_fn_words("ls2f_read_xbar_u64")
    r_ops = [w >> 26 for w in r_words]
    assert r_ops.count(0x37) == 1, f"ls2f_read_xbar_u64 must have exactly 1 ld (0x37), got {r_ops.count(0x37)}"
    assert 0x23 not in r_ops and 0x27 not in r_ops and 0x2B not in r_ops, \
        f"ls2f_read_xbar_u64 expanded to 32-bit lw/sw! ops={r_ops}"

    w_words = read_fn_words("ls2f_write_xbar_u64")
    w_ops = [w >> 26 for w in w_words]
    assert w_ops.count(0x3F) == 1, f"ls2f_write_xbar_u64 must have exactly 1 sd (0x3f), got {w_ops.count(0x3F)}"
    assert 0x23 not in w_ops and 0x2B not in w_ops, \
        f"ls2f_write_xbar_u64 expanded to 32-bit lw/sw! ops={w_ops}"
    assert 0x0000000F in w_words, "ls2f_write_xbar_u64 missing sync barrier!"
    print("[PASS] G1 NT351-R1 XBAR Disasm: ls2f_read_xbar_u64 (1 ld, 0 lw) & ls2f_write_xbar_u64 (1 sd, 0 sw, sync) verified.")


def test_g2_xbar_40bit_machine_code(secs: dict, syms: dict) -> None:
    """Execute compiled NT8089B.ELF XBAR routines against 40-bit and 64-bit Loongson-2F models."""
    cpu = Mips3CacheTlbCpu(secs)
    xbar_regs: dict[int, int] = {}
    high_ram: dict[int, int] = {}
    write_log: list[tuple[int, int, int]] = []  # (pa, raw_written_u64, stored_u64)
    low_overlap_seen = False

    def check_low_256m_unique() -> None:
        nonlocal low_overlap_seen
        wins = [
            (
                xbar_regs.get(0x3FF00000 + i * 8, 0),
                xbar_regs.get(0x3FF00020 + i * 8, 0),
                xbar_regs.get(0x3FF00040 + i * 8, 0),
            )
            for i in range(4)
        ]
        for pa in (0x00000000, 0x00100000, 0x08000000, 0x0FF00000):
            hits = 0
            for b, m, mm in wins:
                if b == 0 and m == 0 and mm == 0:
                    continue
                if (pa & m) == b:
                    hits += 1
            if hits != 1:
                low_overlap_seen = True

    def xk_rd64_40(pa: int) -> int:
        return xbar_regs.get(pa, 0) & 0x000000FFFFFFFFFF

    def xk_wr64_40(pa: int, val: int) -> None:
        raw = val & 0xFFFFFFFFFFFFFFFF
        trunc = raw & 0x000000FFFFFFFFFF
        write_log.append((pa, raw, trunc))
        xbar_regs[pa] = trunc
        check_low_256m_unique()

    def xk_rd64_64(pa: int) -> int:
        return xbar_regs.get(pa, 0) & 0xFFFFFFFFFFFFFFFF

    def xk_wr64_64(pa: int, val: int) -> None:
        raw = val & 0xFFFFFFFFFFFFFFFF
        write_log.append((pa, raw, raw))
        xbar_regs[pa] = raw
        check_low_256m_unique()

    def xk_rd32(pa: int) -> int:
        return high_ram.get(pa, 0)

    def xk_wr32(pa: int, val: int) -> None:
        high_ram[pa] = val & 0xFFFFFFFF

    cpu.xkphys_rd64 = xk_rd64_40
    cpu.xkphys_wr64 = xk_wr64_40
    cpu.xkphys_rd32 = xk_rd32
    cpu.xkphys_wr32 = xk_wr32

    rd_va = syms["ls2f_read_xbar_u64"][0]
    wr_va = syms["ls2f_write_xbar_u64"][0]

    # 1. Compiled ls2f_read_xbar_u64 / ls2f_write_xbar_u64 with poisoned $t2
    xbar_regs[0x3FF00038] = 0x000000FFC0000000
    cpu.gpr[10] = 0x12345678
    cpu.call(rd_va, 0x3FF00038)
    got_rd = ((cpu.gpr[3] & 0xFFFFFFFF) << 32) | (cpu.gpr[2] & 0xFFFFFFFF)
    assert got_rd == 0x000000FFC0000000, f"Compiled ls2f_read_xbar_u64 40-bit read failed: 0x{got_rd:016x}"

    for poison in (0x12345678, 0x76543210):
        xbar_regs[0x3FF00038] = 0
        cpu.gpr[10] = poison
        cpu.call(wr_va, 0x3FF00038, 0, 0xC0000000, 0x000000FF)
        assert xbar_regs[0x3FF00038] == 0x000000FFC0000000, (
            f"Compiled ls2f_write_xbar_u64 corrupted with $t2=0x{poison:x}: 0x{xbar_regs[0x3FF00038]:016x}"
        )

    # 2. Execute compiled ls2f_ensure_highmem_window_ops* directly on 40-bit & 64-bit models
    ensure_sym = next(
        (nm for nm in syms if nm == "ls2f_ensure_highmem_window_ops" or nm.startswith("ls2f_ensure_highmem_window_ops.")),
        None,
    )
    assert ensure_sym is not None, "Missing ls2f_ensure_highmem_window_ops symbol in NT8089B.ELF"
    ensure_va = syms[ensure_sym][0]

    def load_40bit_pmon(win2=(0, 0, 0), win3=(0, 0, 0)):
        nonlocal low_overlap_seen
        low_overlap_seen = False
        xbar_regs.clear()
        high_ram.clear()
        write_log.clear()
        wins = [
            (0x00000000, 0x000000FFF0000000, 0x00000000),  # WIN0: 256M low DDR (40-bit)
            (0x10000000, 0x000000FFF0000000, 0x10000001),  # WIN1: 256M PCI (40-bit)
            win2,
            win3,
        ]
        for i, (b, m, mm) in enumerate(wins):
            xbar_regs[0x3FF00000 + i * 8] = b
            xbar_regs[0x3FF00020 + i * 8] = m
            xbar_regs[0x3FF00040 + i * 8] = mm

    def run_ensure(mem_mb: int, hi_mb: int) -> int:
        if ensure_sym.endswith(".constprop.0"):
            cpu.call(ensure_va, hi_mb, max_steps=4000000)
        else:
            ops_va = 0x802FC000
            cpu.wr32(ops_va + 0, rd_va)
            cpu.wr32(ops_va + 4, wr_va)
            cpu.wr32(ops_va + 8, syms["ls2f_probe_highmem_multipoint"][0])
            cpu.call(ensure_va, ops_va, mem_mb, hi_mb, max_steps=4000000)
        return cpu.gpr[2] & 0xFFFFFFFF

    # Case A: Empty WIN3 on 512M/1G/2G 40-bit silicon -> verify BOTH raw 64-bit write AND 40-bit readback (M08)
    for hi_mb, exp_raw, exp_40 in (
        (256, 0xFFFFFFFFE0000000, 0x000000FFE0000000),
        (768, 0xFFFFFFFFC0000000, 0x000000FFC0000000),
        (1792, 0xFFFFFFFF80000000, 0x000000FF80000000),
    ):
        load_40bit_pmon()
        rc_set = run_ensure(256, hi_mb)
        assert rc_set == 2 and not low_overlap_seen, f"40-bit WIN3 ({hi_mb}M) failed: rc={rc_set}, ov={low_overlap_seen}"
        assert xbar_regs[0x3FF00038] == exp_40
        mask_writes = [raw for pa, raw, _ in write_log if pa == 0x3FF00038]
        assert mask_writes[-1] == exp_raw, f"Expected raw 64-bit write 0x{exp_raw:016x}, got 0x{mask_writes[-1]:016x}"
        assert 0 not in mask_writes, "Forbidden MASK=0 write on success path!"

    # Case A2 (M08): 1793 MiB (> 1792 MiB bootloader cap) rejected with 0 MMIO writes
    load_40bit_pmon()
    assert run_ensure(256, 1793) == 0 and len(write_log) == 0, "1793 MiB must be rejected with 0 writes!"

    # Case A3 (M02): All-zero WIN3 rollback when probe always reads 0 -> ZERO intermediate low-256M overlap!
    load_40bit_pmon()
    cpu.xkphys_rd32 = lambda pa: 0
    rc_rb = run_ensure(256, 768)
    cpu.xkphys_rd32 = xk_rd32
    assert rc_rb == 0 and not low_overlap_seen, f"M02: all-zero WIN3 rollback overlapped low DDR! rc={rc_rb}, ov={low_overlap_seen}"
    assert xbar_regs[0x3FF00018] == 0 and xbar_regs[0x3FF00038] == 0 and xbar_regs[0x3FF00058] == 0

    # Case B: PMON pre-configured 40-bit WIN3 (with DDR attr bit 0x10) -> XBAR=OK (rc=1, 0 writes)
    load_40bit_pmon(win3=(0x80000000, 0x000000FFC0000000, 0x80000010))
    rc_ok = run_ensure(256, 768)
    assert rc_ok == 1 and len(write_log) == 0, f"Rejected valid 40-bit PMON WIN3! rc={rc_ok}, writes={len(write_log)}"

    # Case B2 (M05): PMON placeholder with non-zero low MMAP bit 0x10 -> REJECTED with 0 writes!
    load_40bit_pmon(win3=(0x000000FFF0000000, 0x000000FFFFF00000, 0x00000010))
    assert run_ensure(256, 768) == 0 and len(write_log) == 0, "M05: PMON placeholder with MMAP=0x10 must be rejected with 0 writes!"

    # Case C: 40-bit WIN2 conflict in [0x80000000, 0x90000000) prefix -> rc=0, 0 writes
    load_40bit_pmon(win2=(0x80000000, 0x000000FFF0000000, 0x80000001))
    assert run_ensure(256, 768) == 0 and len(write_log) == 0

    # Case D: Real Yeeloong 8089B PMON unused WIN3 placeholder (full 64-bit sign-extended silicon)
    cpu.xkphys_rd64 = xk_rd64_64
    cpu.xkphys_wr64 = xk_wr64_64
    for pmon_base in (0xFFFFFFFFF0000000, 0xFFFFFFFFFFF00000):
        low_overlap_seen = False
        xbar_regs.clear()
        high_ram.clear()
        write_log.clear()
        for i, (b, m, mm) in enumerate([
            (0x0000000000000000, 0xFFFFFFFFF0000000, 0x0000000000000000),
            (0x0000000010000000, 0xFFFFFFFFF0000000, 0x0000000010000001),
            (0, 0, 0),
            (pmon_base, 0xFFFFFFFFFFF00000, 0x0000000000000000),
        ]):
            xbar_regs[0x3FF00000 + i * 8] = b
            xbar_regs[0x3FF00020 + i * 8] = m
            xbar_regs[0x3FF00040 + i * 8] = mm
        rc_pmon = run_ensure(256, 768)
        assert rc_pmon == 2 and not low_overlap_seen and xbar_regs[0x3FF00038] == 0xFFFFFFFFC0000000
        assert all(not (pa == 0x3FF00038 and raw == 0) for pa, raw, _ in write_log)

    print("[PASS] G2 XBAR-40b/64b (Executed on NT8089B.ELF machine code): M02 zero-overlap rollback, M05 strict MMAP=0 placeholder, M08 raw/readback & 1792/1793 cap verified.")


if __name__ == "__main__":
    secs, syms = load_elf_sections_and_symbols(ELF_PATH, DBG_ELF_PATH)
    test_g1_binary_and_disassembly(secs, syms)
    test_g1_xbar_doubleword_disasm(secs, syms)
    test_g2_xbar_40bit_machine_code(secs, syms)
    test_g2_rr01_rr02_machine_code(secs, syms)
    test_g2_b01_preflight(secs, syms)
