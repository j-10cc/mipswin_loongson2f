#!/usr/bin/env python3
"""龙芯 2F Windows NT 4.0 引导固件 ELF 静态安全门禁脚本 (audit_elf_2f.py)。

核验项目：
  1. 全部可执行 ELF 段 (SHF_EXECINSTR) 严格含 0 个 0x00000000 指令字（规避龙芯 2F NOP 死锁勘误）。
  2. 全部写 CP0 $22 (Diagnostic) 的指令前序立即数均满足 (imm & 0x3) == 0x3（常驻保留 RAS_DISABLE | BTB_CLEAR）。
  3. 必需的 NT 4.0 VIPT 同色缓存、JTLB 降级/回收、单页池回收与 BTB 蹦床符号齐全。
  4. 64 位寄存器保存区 m3_shootdown_save 严格满足 32 字节缓存行对齐。
  5. m3_hal_flush_dcache_page 绝不引用 m3_pfn_uncached 位图（防止刷页误回收无缓存位）。
  6. 引导器映像中绝不残留危险的原版 framebuf REG_MULTI_SZ 显示回退串（NT4-F08）。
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
    "m3_hal_sweep_dcache",
    "m0_zero_page",
    "m3_pfn_uncached",
    "m3_cache_mode",
    "m3_shootdown_save",
    "nt4_btb_jalr_table",
    "nt4_pool_kseg0_reclaim_up",
    "nt4_pool_kseg0_reclaim_mp",
}


def audit_elf(elf_path: Path) -> None:
    elf = elf_path.read_bytes()
    assert elf[:4] == b"\x7fELF" and elf[4] == 1 and elf[5] == 1, f"{elf_path}: 非 32 位小端 MIPS ELF"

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

    # 1 & 2. 检查可执行段零字与 CP0 $22 (Diagnostic) 保位
    bad_zeros = []
    bad_diag = []
    diag_writes = 0
    for nm, (stype, sflags, saddr, ssz, data) in secs.items():
        if (sflags & 0x4) and stype == 1:
            prev_imm: dict[int, int] = {}
            for off in range(0, ssz, 4):
                w, = struct.unpack_from("<I", data, off)
                if w == 0:
                    bad_zeros.append((nm, hex(saddr + off)))
                op = w >> 26
                rs = (w >> 21) & 31
                rt = (w >> 16) & 31
                imm = w & 0xFFFF
                if op in (9, 13) and rs == 0:  # addiu/ori $rt, $zero, imm
                    prev_imm[rt] = imm
                elif (w & 0xFFE0FFFF) == 0x4080B000:  # mtc0 $rt, $22
                    diag_writes += 1
                    val = prev_imm.get(rt)
                    if val is None or (val & 0x3) != 0x3:
                        bad_diag.append((nm, hex(saddr + off), rt, val))
    assert not bad_zeros, f"违反龙芯 2F NOP 勘误门禁（可执行段含 0x00000000）：{bad_zeros[:8]}"
    assert not bad_diag, f"违反 CP0 $22 保位铁律（缺少 RAS_DISABLE|BTB_CLEAR=0x3）：{bad_diag}"

    # 3 & 4. 必需符号与 32 字节对齐
    missing = REQUIRED_SYMS - set(syms.keys())
    assert not missing, f"缺少关键 NT 4.0 缓存/TLB/BTB 符号：{sorted(missing)}"
    save_va = syms["m3_shootdown_save"][0]
    assert (save_va & 0x1F) == 0, f"m3_shootdown_save (0x{save_va:08x}) 未满足 32 字节对齐"

    # 5. HalFlushDcachePage 严禁引用 m3_pfn_uncached
    flush_va = syms["m3_hal_flush_dcache_page"][0]
    bmp_lo = syms["m3_pfn_uncached"][0] & 0xFFFF
    flush_sec = next(((a, d) for (t, fl, a, sz, d) in secs.values() if t == 1 and a <= flush_va < a + sz), None)
    assert flush_sec is not None, "无法定位 m3_hal_flush_dcache_page 所在代码段"
    sec_base, sec_data = flush_sec
    pc = flush_va
    insns = []
    while pc - sec_base + 4 <= len(sec_data):
        w, = struct.unpack_from("<I", sec_data, pc - sec_base)
        insns.append(w)
        pc += 4
        if w == 0x03E00008:  # jr $ra
            break
    assert not any(((w >> 26) in (0x09, 0x0D)) and (w & 0xFFFF) == bmp_lo for w in insns), \
        "违反缓存回收边界：m3_hal_flush_dcache_page 触碰了 m3_pfn_uncached！"

    # 6. 严禁残留原版 framebuf REG_MULTI_SZ 显示回退串
    assert b"f\x00r\x00a\x00m\x00e\x00b\x00u\x00f\x00\x00\x00\x00" not in elf, \
        "违反显存边界：ELF 中残留危险的原版 framebuf REG_MULTI_SZ 回退串！"

    print(
        f"[PASS] 龙芯 2F NT 4.0 ELF 门禁通过: {elf_path.name} "
        f"({len(syms)} 符号, 0 个零字, {diag_writes} 处 CP0 $22 保位正常, 32B 保存区对齐, 刷页零误回收)"
    )


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"用法: {sys.argv[0]} <NT48089B.ELF路径>")
    audit_elf(Path(sys.argv[1]))
