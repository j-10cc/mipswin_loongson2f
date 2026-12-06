#!/usr/bin/env python3
"""龙芯 2F Windows NT 4.0 MIPS PE 驱动与工具静态安全门禁脚本 (audit_pe_driver.py)。

核验项目：
  1. 合法 MZ/PE32 头与精确匹配的 PE32 Checksum。
  2. 非空 .pdata (MIPS 异常展开表) 与 .reloc (基址重定位表)。
  3. 严禁导入触发跨段 BTB 死锁的 KeSynchronizeExecution。
  4. 扫描 .pdata 登记的全部函数指令区间：
     - 0 个 0x00000000 机器字（规避龙芯 2F NOP 勘误）；
     - 0 条 64 位或非对齐访存指令（禁止 ldl/ldr/lwl/lwr/swl/sdl/sdr/swr/ldc1/ld/sdc1/sd 共 12 种 opcode）；
     - 所有写 CP0 $22 (Diagnostic) 的指令前序立即数均满足 (imm & 0x3) == 0x3（保留 RAS_DISABLE | BTB_CLEAR）。
  5. 可选参数：
     - --dma   : 校验包含 KSEG0 L1/L2 缓存刷洗指令 cache 0x15 与 cache 0x17；
     - --dirql : 校验包含内联 CP0 Status.IE (mfc0/mtc0 $12) 关中断原语；
     - --pure  : 校验生产版二进制不含测试故障注入令牌与注入 IOCTL 立即数；
     - --ylpk  : 解包 YLSETUP.EXE (YLPK8089 v2) 并对其自身及内嵌的全部 PE 载荷逐一执行门禁审计。
"""
from __future__ import annotations
import argparse
import struct
import zlib
from pathlib import Path

FORBIDDEN_OPS = {
    26: "ldl",  27: "ldr",  34: "lwl",  38: "lwr",
    42: "swl",  44: "sdl",  45: "sdr",  46: "swr",
    53: "ldc1", 55: "ld",   61: "sdc1", 63: "sd",
}

FAULT_TOKENS = (
    b"fail:create",
    b"fail:write",
    b"fail:replace",
    b"fail:midrename",
    b"fail:rollback",
    b"f\x00a\x00i\x00l\x00:\x00m\x00i\x00d\x00r\x00e\x00n\x00a\x00m\x00e",
)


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


def rva_to_off(sections: list[tuple[str, int, int, int, int]], rva: int) -> int | None:
    for _nm, vsz, srva, rawsz, rawoff in sections:
        span = max(vsz, rawsz)
        if srva <= rva < srva + span:
            off = rawoff + (rva - srva)
            return off if rva - srva < rawsz else None
    return None


def audit_pe_bytes(label: str, raw: bytes, need_dma: bool = False, need_dirql: bool = False, need_pure: bool = True) -> None:
    assert raw[:2] == b"MZ", f"{label}: 缺少 MZ 头"
    pe_off, = struct.unpack_from("<I", raw, 0x3C)
    assert raw[pe_off:pe_off + 4] == b"PE\x00\x00", f"{label}: 缺少 PE\\0\\0 签名"

    nsec, = struct.unpack_from("<H", raw, pe_off + 6)
    optsz, = struct.unpack_from("<H", raw, pe_off + 20)
    opt = pe_off + 24
    img_base, = struct.unpack_from("<I", raw, opt + 28)
    stored_csum, = struct.unpack_from("<I", raw, opt + 64)
    calc_csum = compute_pe_checksum(raw, opt + 64)
    assert stored_csum == calc_csum, f"{label}: PE 校验和失配 (stored=0x{stored_csum:x}, calc=0x{calc_csum:x})"

    exc_rva, exc_sz = struct.unpack_from("<II", raw, opt + 96 + 3 * 8)
    rel_rva, rel_sz = struct.unpack_from("<II", raw, opt + 96 + 5 * 8)
    assert exc_rva != 0 and exc_sz != 0, f"{label}: 缺少 .pdata 异常展开表"
    assert rel_rva != 0 and rel_sz != 0, f"{label}: 缺少 .reloc 基址重定位表"

    assert b"KeSynchronizeExecution\x00" not in raw, \
        f"{label}: 严禁导入触发龙芯 2F BTB 死锁的 KeSynchronizeExecution！"

    sections: list[tuple[str, int, int, int, int]] = []
    sh_base = opt + optsz
    for i in range(nsec):
        nm_b, vsz, srva, rawsz, rawoff = struct.unpack_from("<8sIIII", raw, sh_base + i * 40)
        sections.append((nm_b.rstrip(b"\0").decode("latin1"), vsz, srva, rawsz, rawoff))

    # 解析 .pdata 逐函数扫描机器码
    exc_off = rva_to_off(sections, exc_rva)
    assert exc_off is not None, f"{label}: 无法定位 .pdata 文件偏移"
    fn_count = 0
    zeros, bad_ops, bad_diag = [], [], []
    cops_seen: set[int] = set()
    has_mfc0_sr = False
    has_mtc0_sr = False

    for pos in range(0, exc_sz, 20):
        begin_va, end_va = struct.unpack_from("<II", raw, exc_off + pos)
        if begin_va == 0 and end_va == 0:
            continue
        assert begin_va >= img_base and end_va > begin_va, f"{label}: 非法 .pdata 项 ({hex(begin_va)}..{hex(end_va)})"
        fn_count += 1
        prev_imm: dict[int, int] = {}
        for va in range(begin_va, end_va, 4):
            rva = va - img_base
            foff = rva_to_off(sections, rva)
            assert foff is not None and foff + 4 <= len(raw), f"{label}: 函数 RVA {hex(rva)} 超出文件范围"
            w, = struct.unpack_from("<I", raw, foff)
            if w == 0:
                zeros.append(hex(rva))
            op = w >> 26
            rs = (w >> 21) & 31
            rt = (w >> 16) & 31
            imm = w & 0xFFFF
            if op in FORBIDDEN_OPS:
                bad_ops.append((hex(rva), FORBIDDEN_OPS[op], hex(w)))
            if op == 0x2F:
                cops_seen.add(rt)
            if (w & 0xFFE0FFFF) == 0x40006000:
                has_mfc0_sr = True
            elif (w & 0xFFE0FFFF) == 0x40806000:
                has_mtc0_sr = True
            if op in (9, 13) and rs == 0:
                prev_imm[rt] = imm
            elif (w & 0xFFE0FFFF) == 0x4080B000:  # mtc0 $rt, $22
                val = prev_imm.get(rt)
                if val is None or (val & 0x3) != 0x3:
                    bad_diag.append((hex(rva), rt, val))
            elif op != 0 and rt != 0:
                prev_imm.pop(rt, None)

            if need_pure and label.upper().endswith("USB8089.SYS"):
                if (w & 0xFFFF) == 0x2438 and op in (9, 13):
                    raise AssertionError(f"{label}: 生产版残留测试注入 IOCTL_USB8089_MSC_INJECT (0x80002438) @ {hex(rva)}")

    assert fn_count > 0, f"{label}: .pdata 有效函数数为 0"
    assert not zeros, f"{label}: 函数体内含 0x00000000 零字: {zeros[:8]}"
    assert not bad_ops, f"{label}: 函数体内含禁用 64 位/非对齐访存指令: {bad_ops[:8]}"
    assert not bad_diag, f"{label}: CP0 $22 写入缺少 RAS_DISABLE|BTB_CLEAR(0x3): {bad_diag}"

    if need_dma:
        assert {0x15, 0x17}.issubset(cops_seen), f"{label}: 缺少 KSEG0 DMA 缓存刷洗指令 0x15/0x17 (当前: {sorted(cops_seen)})"
    if need_dirql:
        assert has_mfc0_sr and has_mtc0_sr, f"{label}: 缺少内联 CP0 Status.IE (mfc0/mtc0 $12) 同步指令"
    if need_pure:
        for tok in FAULT_TOKENS:
            assert tok not in raw, f"{label}: 生产版残留故障注入令牌 {tok!r}"

    tags = ["0-zero", "0-64b/unaligned", ".pdata/.reloc OK"]
    if need_dma:
        tags.append("DMA-0x15/0x17")
    if need_dirql:
        tags.append("CP0-IE")
    if need_pure:
        tags.append("Pure")
    print(f"[PASS] {label:22s} ({len(raw):7d} B, {fn_count:3d} funcs, csum=0x{stored_csum:08x}) [{', '.join(tags)}]")


def audit_ylpk_installer(exe_path: Path) -> None:
    raw = exe_path.read_bytes()
    # 先校验安装器宿主 PE 头（扣除末尾追加的 YLPK8089 归档时安装器整体本身也已重算 PE Checksum）
    audit_pe_bytes(exe_path.name, raw, need_pure=True)

    # 解析末尾 YLPK8089 v2 尾标 (<8s4I = 24B): magic, ver, count, table_off, table_crc
    assert len(raw) >= 24, f"{exe_path}: 文件过小"
    magic, ver, count, dir_off, table_crc = struct.unpack_from("<8s4I", raw, len(raw) - 24)
    assert magic == b"YLPK8089" and ver == 2 and 1 <= count <= 64, (
        f"{exe_path}: 非法 YLPK 尾标 ({magic!r}, ver={ver}, count={count})"
    )
    table_bytes = raw[dir_off:dir_off + count * 56]
    assert (zlib.crc32(table_bytes) & 0xFFFFFFFF) == table_crc, f"{exe_path}: YLPK 目录表 CRC32 失配"

    DMA_TARGETS = {"CS5536AC.SYS", "RTL8139.SYS", "USB8089.SYS"}
    DIRQL_TARGETS = {"YLPOWER.SYS", "RTL8187B.SYS"}

    pe_checked = 0
    for i in range(count):
        nm_b, data_off, comp_sz, raw_sz, crc, flags, base_idx = struct.unpack_from("<32s6I", table_bytes, i * 56)
        name = nm_b.split(b"\x00", 1)[0].decode("ascii")
        if not name.upper().endswith((".SYS", ".DLL", ".EXE")):
            continue
        assert flags == 0 and base_idx == 0xFFFFFFFF, f"{name}: 非预期 PE 压缩模式 flags={flags}"
        blob = zlib.decompress(raw[data_off:data_off + comp_sz], -15)
        assert len(blob) == raw_sz and (zlib.crc32(blob) & 0xFFFFFFFF) == crc, f"{name}: 载荷解压 CRC32 校验失败"
        audit_pe_bytes(
            f"  └─ {name}",
            blob,
            need_dma=(name.upper() in DMA_TARGETS),
            need_dirql=(name.upper() in DIRQL_TARGETS),
            need_pure=True,
        )
        pe_checked += 1
    print(f"[PASS] YLPK8089 整包审计完成: 共核验宿主安装器 + {pe_checked} 个内嵌 MIPS PE 载荷。")


def main() -> None:
    ap = argparse.ArgumentParser(description="龙芯 2F Windows NT 4.0 MIPS PE 静态门禁")
    ap.add_argument("pe_file", type=Path, help="目标 .SYS / .DLL / .EXE 路径")
    ap.add_argument("--dma", action="store_true", help="要求存在 KSEG0 DMA 缓存操作 0x15 与 0x17")
    ap.add_argument("--dirql", action="store_true", help="要求存在内联 CP0 Status.IE 关中断序列化")
    ap.add_argument("--pure", action="store_true", default=True, help="检查生产版零测试故障注入残留（默认开启）")
    ap.add_argument("--no-pure", dest="pure", action="store_false", help="允许测试构建包含故障注入钩子")
    ap.add_argument("--ylpk", action="store_true", help="解包并逐项审计 YLSETUP.EXE 内嵌的全部 PE 载荷")
    args = ap.parse_args()

    if args.ylpk:
        audit_ylpk_installer(args.pe_file)
    else:
        audit_pe_bytes(args.pe_file.name, args.pe_file.read_bytes(), args.dma, args.dirql, args.pure)


if __name__ == "__main__":
    main()
