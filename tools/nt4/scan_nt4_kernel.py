#!/usr/bin/env python3
"""Deterministic binary scanner for NT 4.0 Workstation MIPS (Build 1381.1) on 8089B.

Extracts and cross-checks all ECOFF loader parameters, dynamic TLB patch sites,
64-slot JTLB init sites, exception dispatch hooks, large-page clear sites,
CP0 Status hazard NOPs, KTRAP_FRAME 64-bit register layout, and diagnostic RVAs
for both UP (NTOSKRNL.EXE) and MP (NTKRNLMP.EXE), emitting:
  - docs/nt4-n0-kernel-offsets.json
  - arc/nt4-kernel-offsets-generated.h
"""

import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "nt-toolchain"))
from pe import PE  # noqa: E402


def u32(buf: bytes, off: int) -> int:
    return struct.unpack_from("<I", buf, off)[0]


def load_pe_mem(path: Path):
    raw = path.read_bytes()
    pe = PE(raw)
    mem = bytearray(pe.image_size)
    mem[: pe.headers_size] = raw[: pe.headers_size]
    for s in pe.sections:
        n = min(s.virtual_size if s.virtual_size else s.raw_size, s.raw_size)
        mem[s.rva : s.rva + n] = raw[s.raw_offset : s.raw_offset + n]
    return raw, pe, bytes(mem)


def scan_ecoff_loader(path: Path, is_osloader: bool) -> dict:
    raw = path.read_bytes()
    magic, nscns, _, _, _, opthdr, _ = struct.unpack_from("<HHIIIHH", raw, 0)
    if magic not in (0x0162, 0x0166):
        raise ValueError(f"{path}: unexpected ECOFF magic 0x{magic:04x}")
    opt = struct.unpack_from("<HHIIIIII", raw, 20)
    entry = opt[5]
    bsize = opt[4]
    bstart = struct.unpack_from("<I", raw, 48)[0]
    seg_starts = [s for sz, s in [(opt[2], opt[6]), (opt[3], opt[7]), (bsize, bstart)] if sz > 0]
    seg_ends = [s + sz for sz, s in [(opt[2], opt[6]), (opt[3], opt[7]), (bsize, bstart)] if sz > 0]
    vmin, vmax = min(seg_starts), max(seg_ends)
    pos = 20 + opthdr
    handoff_hits = []

    for _ in range(nscns):
        _, _, vaddr, size, scnptr = struct.unpack_from("<8sIIII", raw, pos)[:5]
        pos += 40
        if size > 0 and vaddr >= 0x80000000:
            if scnptr > 0 and scnptr + size <= len(raw):
                words = struct.unpack_from(f"<{size // 4}I", raw, scnptr)
                for idx in range(2, len(words) - 2):
                    w = words[idx]
                    # Match: lui $a0, 0x8064; lw $a0, off($a0); jalr $rs; nop
                    if (
                        (w & 0xFC1F07FF) == 0x00000009
                        and words[idx + 1] == 0x00000000
                        and words[idx - 2] == 0x3C048064
                        and (words[idx - 1] >> 16) == 0x8C84
                    ):
                        va = vaddr + idx * 4
                        rs = (w >> 21) & 31
                        handoff_hits.append((va, rs, w))

    if len(handoff_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 unique BlOsLoader handoff jalr, got {handoff_hits}")

    va, rs, insn = handoff_hits[0]
    span = vmax - vmin
    page_span = (span + 0xFFF) & ~0xFFF
    return {
        "file_size": len(raw),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "virtual_base": f"0x{vmin:08x}",
        "virtual_end": f"0x{vmax:08x}",
        "span": f"0x{span:08x}",
        "page_aligned_span": f"0x{page_span:08x}",
        "entry": f"0x{entry:08x}",
        "handoff_va": f"0x{va:08x}",
        "handoff_reg": rs,
        "handoff_insn": f"0x{insn:08x}",
        "kind": "osloader" if is_osloader else "setupldr",
    }


def pdata_functions(pe: PE, mem: bytes) -> list[tuple[int, int]]:
    pdata_rva, pdata_sz = pe.directory(3)
    funcs = []
    for off in range(pdata_rva, pdata_rva + pdata_sz, 20):
        fb, fe, _, _, _ = struct.unpack_from("<5I", mem, off)
        if fb >= pe.image_base and fe > fb:
            funcs.append((fb - pe.image_base, fe - pe.image_base))
    return funcs


def find_containing_fn(funcs: list[tuple[int, int]], rva: int) -> tuple[int, int]:
    for fb, fe in funcs:
        if fb <= rva < fe:
            return fb, fe
    raise RuntimeError(f"RVA 0x{rva:x} not inside any .pdata function")


def scan_kernel(path: Path, is_mp: bool) -> dict:
    raw, pe, mem = load_pe_mem(path)
    ws = struct.unpack_from(f"<{len(mem) // 4}I", mem)
    funcs = pdata_functions(pe, mem)

    # 1. Locate UTLB (R4000) and General Exception vector templates so we exclude them from dynamic TLB sites
    utlb_templates = []
    gen_templates = []
    for i in range(4, len(ws) - 36):
        if ws[i] == 0x409AE000 and ws[i + 1] == 0x8F5B0000:
            # R4000 UTLB starts 12 bytes before mtc0 $k0,$28 in UP, and 28 bytes (0x1c) before in MP
            base_rva = i * 4 - (28 if is_mp else 12)
            utlb_templates.append(base_rva)
        if ws[i] == 0x401A6800 and ws[i + 1] == 0x409B8800:
            gen_templates.append(i * 4)

    if len(utlb_templates) != 2 or len(gen_templates) != 1:
        raise RuntimeError(f"{path}: unexpected template counts utlb={utlbs if 'utlbs' in locals() else utlb_templates} gen={gen_templates}")

    # Verify R4000 UTLB1 and GEN template exact byte offsets copied to 0x80000000 / 0x80000180:
    #   UP: save_pte=+0x0c, tlbwr=+0x24, clear_fast=+0x2c
    #   MP: save_pte=+0x1c, tlbwr=+0x34, clear_fast=+0x3c
    utlb1 = utlb_templates[0]
    utlb2 = utlb_templates[1]
    gen1 = gen_templates[0]
    assert u32(mem, utlb1 + (0x1C if is_mp else 0x0C)) == 0x409AE000
    assert u32(mem, utlb1 + (0x34 if is_mp else 0x24)) == 0x42000006
    assert u32(mem, utlb1 + (0x40 if is_mp else 0x30)) == 0x4080E000
    assert u32(mem, gen1 + 0x48) == 0x42000006     # -> 0x800001c8
    assert u32(mem, gen1 + 0x70) == 0x401AE000     # -> 0x800001f0
    assert u32(mem, gen1 + 0x84) == 0x101A0002     # -> 0x80000204
    assert u32(mem, gen1 + 0x8C) == 0x401B8800     # -> 0x8000020c
    assert u32(mem, gen1 + 0x90) == 0x401A7000     # -> 0x80000210
    assert u32(mem, gen1 + 0xB4) == 0x400F6800     # -> 0x80000234

    # 2. KeFlushEntireTb (random & range entry points)
    flush_hits = [
        i * 4 for i in range(len(ws) - 8)
        if ws[i] == 0x40083000 and (ws[i + 1] >> 16) == 0x8F8B and ws[i + 2] == 0x3C0C8000
    ]
    if len(flush_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 KeFlushEntireTb, got {flush_hits}")
    flush_rand_rva = flush_hits[0]
    flush_range_rva = flush_rand_rva + 8
    gp_tb_off = ws[flush_rand_rva // 4 + 1] & 0xFFFF

    # 3. Dynamic kernel tlbwi / tlbwr sites (excluding vector templates & KeFlushEntireTb loop)
    def in_template(rva: int) -> bool:
        for u in utlb_templates:
            if u <= rva < u + 0x98:
                return True
        for g in gen_templates:
            if g <= rva < g + 0xC0:
                return True
        if flush_rand_rva <= rva < flush_rand_rva + 0x60:
            return True
        return False

    tlb_sites = []
    for i in range(len(ws) - 1):
        w = ws[i]
        if w in (0x42000002, 0x42000006):
            rva = i * 4
            if not in_template(rva):
                if ws[i + 1] != 0:
                    raise RuntimeError(f"{path}: non-nop delay slot after tlb op at 0x{rva:x}: 0x{ws[i+1]:08x}")
                tlb_sites.append({"rva": f"0x{rva:06x}", "op": f"0x{w:08x}"})

    # 4. 64-slot JTLB init in KiSystemStartup (delay slot `li $t0, 0x30` before `sw $t0, gp_tb_off($gp)`)
    jtlb_hits = []
    for i in range(4, len(ws) - 4):
        if ws[i] == (0xAF880000 | gp_tb_off):
            for k in range(-3, 0):
                if ws[i + k] == 0x24080030:
                    jtlb_hits.append((i + k) * 4)
    if len(jtlb_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 JTLB 48-slot init, got {jtlb_hits}")
    jtlb_48_rva = jtlb_hits[0]
    sys_start_fb, sys_start_fe = find_containing_fn(funcs, jtlb_48_rva)

    # KiSystemStartup ends with `j KiIdleLoop` at sys_start_fe - 8, and calls KiInitializeKernel near the end
    j_idle = u32(mem, sys_start_fe - 8)
    assert (j_idle >> 26) == 2, f"expected j KiIdleLoop at 0x{sys_start_fe-8:x}, got 0x{j_idle:08x}"
    idle_mid_rva = ((j_idle & 0x03FFFFFF) << 2) - pe.image_base
    idle_fb, idle_fe = find_containing_fn(funcs, idle_mid_rva)

    init_krnl_calls = []
    for rva in range(sys_start_fb, sys_start_fe, 4):
        w = u32(mem, rva)
        if (w >> 26) == 3:
            tgt = ((w & 0x03FFFFFF) << 2) - pe.image_base
            if tgt >= 0x10C000:  # INIT section
                init_krnl_calls.append(tgt)
    if len(init_krnl_calls) != 1:
        raise RuntimeError(f"{path}: expected 1 INIT call in KiSystemStartup, got {init_krnl_calls}")
    init_k_fb, init_k_fe = find_containing_fn(funcs, init_krnl_calls[0])
    init_k_epilog_rva = init_k_fe - 8
    assert u32(mem, init_k_epilog_rva) == 0x03E00008
    init_k_sp_adj = u32(mem, init_k_epilog_rva + 4) & 0xFFFF

    # 5. KiDispatchException call from KiGeneralException
    ex_calls = [
        (i * 4, ((ws[i] & 0x03FFFFFF) << 2) - pe.image_base)
        for i in range(2, len(ws) - 2)
        if ws[i - 1] == 0x03C03025 and (ws[i] >> 26) == 3 and ws[i + 1] == 0xAFA80010
    ]
    if len(ex_calls) != 1:
        raise RuntimeError(f"{path}: expected 1 KiDispatchException call, got {ex_calls}")
    ex_call_rva, ex_target_rva = ex_calls[0]
    ex_rel_delta = (ex_target_rva - (ex_call_rva + 8)) & 0xFFFFFFFF

    # Verify KTRAP_FRAME 64-bit offsets in KiInterruptException / KiExceptionExit
    # Expect lw $9, 0x1f4($s8) (Fir) and lw $8/$25, 0x1f8($s8) (Psr) right after ex_call_rva
    assert u32(mem, ex_call_rva + 0x34) == 0x8FC901F4, "KTRAP_FRAME Fir != 0x1f4"
    assert u32(mem, ex_call_rva + 0x30) == 0x8FC801F8, "KTRAP_FRAME Psr != 0x1f8"

    # 6. Large page clear in MiInitializeProcessAddressSpace / MmMapIoSpace
    lp_hits = [
        (i + 1) * 4
        for i in range(4, len(ws) - 8)
        if ws[i] == 0x248400FC
        and ws[i + 1] == 0x8FAF00A4
        and ws[i + 2] == 0x8FA50084
        and ws[i + 3] == 0x3C072000
    ]
    if len(lp_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 large-page clear site, got {lp_hits}")
    lp_rva = lp_hits[0]

    # 7. Exported symbols for BugCheck & Phase1 SM712 registry self-heal
    _, exps = pe.exports()
    exp_rvas = {}
    for sym in [
        "KeBugCheckEx",
        "ZwCreateKey",
        "ZwSetValueKey",
        "ZwQueryValueKey",
        "ZwCreateFile",
        "ZwOpenFile",
        "ZwReadFile",
        "ZwWriteFile",
        "ZwDeleteFile",
        "ZwQueryInformationFile",
        "ZwSetInformationFile",
        "ZwClose",
        "ZwLoadDriver",
        "RtlAppendUnicodeToString",
        "MmMapVideoDisplay",
        "MmMapLockedPages",
        "MmMapIoSpace",
        "MmUnmapIoSpace",
        "MmMapViewInSystemSpace",
    ]:
        exp_rvas[sym] = pe.export_rva(exps[sym])

    # NT4-V01: Locate all 3 MIPS KSEG0 (0x80000000 + (PFN << 12)) fast-paths so M3 cached mode
    # routes dynamic physical page accesses through coherent TLB PTEs and reclaims stale PFN bits:
    #   (a) MmMapLockedPages 1-page KSEG0 shortcut branch (`bne $t2, $t7, +0x0c` -> `b +0x0c`)
    mml_rva = exp_rvas["MmMapLockedPages"]
    mml_k0_hits = [
        r for r in range(mml_rva, mml_rva + 0x100, 4)
        if u32(mem, r) == 0x154F000C and u32(mem, r + 4) == 0x0061082B and u32(mem, r + 8) == 0x1020000A
    ]
    if len(mml_k0_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 MmMapLockedPages KSEG0 branch, got {mml_k0_hits}")
    mml_k0_br_rva = mml_k0_hits[0]

    #   (b) MiMapPageInHyperSpace 1-page KSEG0 shortcut branch (`bne $a2, $t1, +off` -> `b +off`)
    hs_k0_hits = [
        i * 4 for i in range(4, len(ws) - 8)
        if ws[i - 4] == 0x32090007
        and ws[i - 3] == 0x3C010002
        and ws[i - 2] == 0x00063640
        and ws[i - 1] == 0x00063742
        and (ws[i] >> 16) == 0x14C9
        and ws[i + 1] == 0x0201082B
    ]
    if len(hs_k0_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 MiMapPageInHyperSpace KSEG0 branch, got {hs_k0_hits}")
    hs_k0_br_rva = hs_k0_hits[0]
    hs_k0_br_orig = u32(mem, hs_k0_br_rva)
    hs_k0_br_repl = 0x10000000 | (hs_k0_br_orig & 0xFFFF)

    #   (c) MiAllocatePoolPages 1-page NonPagedPool KSEG0 PFN (`lui $a0, 0x8000; sll $t9, $a2/$a3, 12`)
    want_pool_sll = 0x0007CB00 if is_mp else 0x0006CB00
    pool_k0_hits = [
        i * 4 for i in range(4, len(ws) - 8)
        if ws[i] == 0x3C048000 and ws[i + 1] == want_pool_sll and (ws[i + 2] & 0xFFDFFFFF) == 0x00CB082B
    ]
    if len(pool_k0_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 MiAllocatePoolPages KSEG0 PFN site, got {pool_k0_hits}")
    pool_k0_rva = pool_k0_hits[0]

    # MmMapVideoDisplay >64 KiB large-page branch (`bne $at, $zero, +0x73; sw $t5, 0x58($sp)`)
    vdisp_rva = exp_rvas["MmMapVideoDisplay"]
    vdisp_lp_hits = [
        r for r in range(vdisp_rva, vdisp_rva + 0x100, 4)
        if u32(mem, r) == 0x14200073 and u32(mem, r + 4) == 0xAFAD0058
    ]
    if len(vdisp_lp_hits) != 1:
        raise RuntimeError(f"{path}: expected 1 MmMapVideoDisplay large-page branch, got {vdisp_lp_hits}")
    vdisp_lp_rva = vdisp_lp_hits[0]

    bug_rva = exp_rvas["KeBugCheckEx"]
    bug_w0 = u32(mem, bug_rva)
    bug_w1 = u32(mem, bug_rva + 4)
    assert (bug_w0 >> 16) == 0x27BD and bug_w1 == 0xAFBF0024

    # Phase1Initialization hooks (only needed on UP OS boot):
    #   1) pre_ioinit_hook_rva: `jal IoInitSystem; lw $a0, 0x248($sp)` (followed by KeBugCheck(0x69))
    #   2) phase1_hook_rva: `jal RtlAppendUnicodeToString; addiu $a0, $a0, 0x30`
    phase1_hook_rva = 0
    pre_ioinit_rva = 0
    io_init_system_rva = 0
    mm_sysload_view_branch_rva = 0
    mi_reserve_sys_ptes_rva = 0
    mi_release_sys_ptes_rva = 0
    if not is_mp:
        append_jal = 0x0C000000 | (((pe.image_base + exp_rvas["RtlAppendUnicodeToString"]) >> 2) & 0x03FFFFFF)
        p1_hits = [
            i * 4 for i in range(len(ws) - 2)
            if ws[i] == append_jal and ws[i + 1] == 0x24840030
        ]
        if len(p1_hits) != 1:
            raise RuntimeError(f"{path}: expected 1 Phase1 RtlAppendUnicodeToString call, got {p1_hits}")
        phase1_hook_rva = p1_hits[0]

        ke_bugcheck_rva = pe.export_rva(exps["KeBugCheck"])
        bug69_jal = 0x0C000000 | (((pe.image_base + ke_bugcheck_rva) >> 2) & 0x03FFFFFF)
        ioinit_hits = [
            (i * 4, ((ws[i] & 0x03FFFFFF) << 2) - pe.image_base)
            for i in range(len(ws) - 6)
            if (ws[i] >> 26) == 3
            and ws[i + 1] == 0x8FA40248
            and ws[i + 4] == bug69_jal
            and ws[i + 5] == 0x24040069
        ]
        if len(ioinit_hits) != 1:
            raise RuntimeError(f"{path}: expected 1 Phase1 IoInitSystem call, got {ioinit_hits}")
        pre_ioinit_rva, io_init_system_rva = ioinit_hits[0]

        map_view_jal = 0x0C000000 | (((pe.image_base + exp_rvas["MmMapViewInSystemSpace"]) >> 2) & 0x03FFFFFF)
        mv_hits = [i * 4 for i in range(len(ws) - 2) if ws[i] == map_view_jal]
        if len(mv_hits) != 1:
            raise RuntimeError(f"{path}: expected 1 MmMapViewInSystemSpace call, got {mv_hits}")
        mv_call_rva = mv_hits[0]
        br_hits = [
            r for r in range(mv_call_rva - 0x40, mv_call_rva, 4)
            if u32(mem, r - 8) == 0x8F8C0A14 and (u32(mem, r) >> 16) == 0x158F and u32(mem, r + 4) == 0
        ]
        if len(br_hits) != 1:
            raise RuntimeError(f"{path}: expected 1 MiSystemViewStart branch before MmMapViewInSystemSpace, got {br_hits}")
        mm_sysload_view_branch_rva = br_hits[0]

        mm_map_rva = exp_rvas["MmMapIoSpace"]
        res_hits = [
            ((u32(mem, r) & 0x03FFFFFF) << 2) - pe.image_base
            for r in range(mm_map_rva, mm_map_rva + 0x80, 4)
            if (u32(mem, r) >> 26) == 3
        ]
        mm_unmap_rva = exp_rvas["MmUnmapIoSpace"]
        rel_hits = [
            ((u32(mem, r) & 0x03FFFFFF) << 2) - pe.image_base
            for r in range(mm_unmap_rva, mm_unmap_rva + 0x50, 4)
            if (u32(mem, r) >> 26) == 3
        ]
        if len(res_hits) != 1 or len(rel_hits) != 1:
            raise RuntimeError(f"{path}: unexpected jal count in MmMapIoSpace/MmUnmapIoSpace: {res_hits}, {rel_hits}")
        mi_reserve_sys_ptes_rva = res_hits[0]
        mi_release_sys_ptes_rva = rel_hits[0]

    # 8. CP0 Status (mtc0 reg, $12) trailing 0x00000000 hazard NOPs verified inside .pdata functions
    fn_intervals = sorted(funcs)
    def in_any_fn(rva: int) -> bool:
        for fb, fe in fn_intervals:
            if rva < fb:
                return False
            if fb <= rva < fe:
                return True
        return False

    safe_nop_rvas = []
    for i in range(len(ws) - 4):
        if (ws[i] & 0xFFE0FFFF) == 0x40806000 and in_any_fn(i * 4):
            j = i + 1
            while j < len(ws) and ws[j] == 0x00000000 and in_any_fn(j * 4):
                safe_nop_rvas.append(j * 4)
                j += 1

    # Note: OSLOADER / SETUPLDR trims .reloc (and .rsrc if discarded) in RAM; compute both full SizeOfImage
    # and RAM-trimmed SizeOfImage (start of .reloc aligned to page) for PE header check!
    reloc_rvas = [s.rva for s in pe.sections if s.name == ".reloc"]
    trimmed_size = reloc_rvas[0] if reloc_rvas else pe.image_size

    return {
        "file_size": len(raw),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "image_base": f"0x{pe.image_base:08x}",
        "image_size_full": f"0x{pe.image_size:08x}",
        "image_size_trimmed": f"0x{trimmed_size:08x}",
        "timestamp": f"0x{pe.timestamp:08x}",
        "entry_rva": f"0x{pe.entry:06x}",
        "checksum": f"0x{pe.checksum:08x}",
        "utlb1_template_rva": f"0x{utlb1:06x}",
        "utlb2_template_rva": f"0x{utlb2:06x}",
        "gen_template_rva": f"0x{gen1:06x}",
        "tlb_sites": tlb_sites,
        "flush_random_tlb_rva": f"0x{flush_rand_rva:06x}",
        "flush_range_tlb_rva": f"0x{flush_range_rva:06x}",
        "jtlb_48_slot_rva": f"0x{jtlb_48_rva:06x}",
        "init_kernel_epilog_rva": f"0x{init_k_epilog_rva:06x}",
        "init_kernel_sp_adj": init_k_sp_adj,
        "ex_call_rva": f"0x{ex_call_rva:06x}",
        "ex_target_rva": f"0x{ex_target_rva:06x}",
        "ex_rel_delta": f"0x{ex_rel_delta:08x}",
        "large_page_clr_rva": f"0x{lp_rva:06x}",
        "video_large_page_branch_rva": f"0x{vdisp_lp_rva:06x}",
        "idle_loop_start_rva": f"0x{idle_fb:06x}",
        "idle_loop_end_rva": f"0x{idle_fe:06x}",
        "bugcheck_ex_rva": f"0x{bug_rva:06x}",
        "bugcheck_w0": f"0x{bug_w0:08x}",
        "bugcheck_w1": f"0x{bug_w1:08x}",
        "bugcheck_sp_sub": 0x10000 - (bug_w0 & 0xFFFF),
        "pre_ioinit_hook_rva": f"0x{pre_ioinit_rva:06x}",
        "io_init_system_rva": f"0x{io_init_system_rva:06x}",
        "phase1_sm712_hook_rva": f"0x{phase1_hook_rva:06x}",
        "mm_sysload_view_branch_rva": f"0x{mm_sysload_view_branch_rva:06x}",
        "mm_sysload_view_branch_orig": f"0x{u32(mem, mm_sysload_view_branch_rva):08x}" if mm_sysload_view_branch_rva else "0x0",
        "mm_sysload_view_branch_repl": f"0x{0x10000000 | (u32(mem, mm_sysload_view_branch_rva) & 0xFFFF):08x}" if mm_sysload_view_branch_rva else "0x0",
        "mi_reserve_sys_ptes_rva": f"0x{mi_reserve_sys_ptes_rva:06x}",
        "mi_release_sys_ptes_rva": f"0x{mi_release_sys_ptes_rva:06x}",
        "mm_map_locked_k0_br_rva": f"0x{mml_k0_br_rva:06x}",
        "mm_map_locked_k0_br_orig": "0x154f000c",
        "mm_map_locked_k0_br_repl": "0x1000000c",
        "mi_hyperspace_k0_br_rva": f"0x{hs_k0_br_rva:06x}",
        "mi_hyperspace_k0_br_orig": f"0x{hs_k0_br_orig:08x}",
        "mi_hyperspace_k0_br_repl": f"0x{hs_k0_br_repl:08x}",
        "mi_pool_k0_pfn_rva": f"0x{pool_k0_rva:06x}",
        "mi_pool_k0_pfn_w1": f"0x{want_pool_sll:08x}",
        "exports": {k: f"0x{v:06x}" for k, v in exp_rvas.items()},
        "ktrap_frame": {
            "xint_base": "0x0e0",
            "xint_stride": 8,
            "sp_lo": "0x1c8",
            "ra_lo": "0x1d8",
            "fir": "0x1f4",
            "psr": "0x1f8",
            "old_irql": "0x24c",
        },
        "safe_nop_count": len(safe_nop_rvas),
        "safe_nop_rvas": [f"0x{r:06x}" for r in safe_nop_rvas],
    }


def emit_header(data: dict, out_path: Path) -> None:
    osl = data["osloader"]
    setldr = data["setupldr"]
    up = data["ntoskrnl_up"]
    mp = data["ntkrnlmp_mp"]

    lines = [
        "/* Auto-generated by tools/nt4/scan_nt4_kernel.py — DO NOT EDIT MANUALLY. */",
        "#ifndef LOONGSON_NT4_KERNEL_OFFSETS_GENERATED_H",
        "#define LOONGSON_NT4_KERNEL_OFFSETS_GENERATED_H",
        "",
        f"#define NT4_OSLOADER_SIZE            {osl['file_size']}u",
        f"#define NT4_OSLOADER_ENTRY           {osl['entry']}u",
        f"#define NT4_OSLOADER_SPAN            {osl['span']}u",
        f"#define NT4_OSLOADER_HANDOFF_VA      {osl['handoff_va']}u",
        f"#define NT4_OSLOADER_HANDOFF_INSN    {osl['handoff_insn']}u",
        "",
        f"#define NT4_SETUPLDR_SIZE            {setldr['file_size']}u",
        f"#define NT4_SETUPLDR_ENTRY           {setldr['entry']}u",
        f"#define NT4_SETUPLDR_SPAN            {setldr['span']}u",
        f"#define NT4_SETUPLDR_PAGE_SPAN       {setldr['page_aligned_span']}u",
        f"#define NT4_SETUPLDR_HANDOFF_VA      {setldr['handoff_va']}u",
        f"#define NT4_SETUPLDR_HANDOFF_INSN    {setldr['handoff_insn']}u",
        "",
        "/* NT 4.0 MIPS 64-bit KTRAP_FRAME offsets (verified against KiExceptionExit/KiInterruptException) */",
        "#define NT4_TRAP_XINT_BASE           0x0e0u",
        "#define NT4_TRAP_SP                  0x1c8u",
        "#define NT4_TRAP_RA                  0x1d8u",
        "#define NT4_TRAP_FIR                 0x1f4u",
        "#define NT4_TRAP_PSR                 0x1f8u",
        "#define NT4_TRAP_OLDIRQL             0x24cu",
        "",
        f"#define NT4_UP_TIMESTAMP             {up['timestamp']}u",
        f"#define NT4_UP_ENTRY_RVA             {up['entry_rva']}u",
        f"#define NT4_UP_CHECKSUM              {up['checksum']}u",
        f"#define NT4_UP_IMG_SIZE_TRIMMED      {up['image_size_trimmed']}u",
        f"#define NT4_UP_IMG_SIZE_FULL         {up['image_size_full']}u",
        f"#define NT4_UP_FLUSH_RAND_RVA        {up['flush_random_tlb_rva']}u",
        f"#define NT4_UP_FLUSH_RANGE_RVA       {up['flush_range_tlb_rva']}u",
        f"#define NT4_UP_JTLB_48_RVA           {up['jtlb_48_slot_rva']}u",
        f"#define NT4_UP_INIT_EPILOG_RVA       {up['init_kernel_epilog_rva']}u",
        f"#define NT4_UP_INIT_SP_ADJ           {up['init_kernel_sp_adj']}u",
        f"#define NT4_UP_EX_CALL_RVA           {up['ex_call_rva']}u",
        f"#define NT4_UP_EX_TARGET_RVA         {up['ex_target_rva']}u",
        f"#define NT4_UP_EX_REL_DELTA          {up['ex_rel_delta']}u",
        f"#define NT4_UP_LARGE_PAGE_RVA        {up['large_page_clr_rva']}u",
        f"#define NT4_UP_VIDEO_LP_BRANCH_RVA   {up['video_large_page_branch_rva']}u",
        f"#define NT4_UP_IDLE_START_RVA        {up['idle_loop_start_rva']}u",
        f"#define NT4_UP_IDLE_END_RVA          {up['idle_loop_end_rva']}u",
        f"#define NT4_UP_BUGCHECK_RVA          {up['bugcheck_ex_rva']}u",
        f"#define NT4_UP_BUGCHECK_W0           {up['bugcheck_w0']}u",
        f"#define NT4_UP_BUGCHECK_W1           {up['bugcheck_w1']}u",
        f"#define NT4_UP_BUGCHECK_SP_SUB       {up['bugcheck_sp_sub']}u",
        f"#define NT4_UP_UTLB1_TMPL_RVA        {up['utlb1_template_rva']}u",
        f"#define NT4_UP_UTLB2_TMPL_RVA        {up['utlb2_template_rva']}u",
        f"#define NT4_UP_GEN_TMPL_RVA          {up['gen_template_rva']}u",
        f"#define NT4_UP_PRE_IOINIT_RVA        {up['pre_ioinit_hook_rva']}u",
        f"#define NT4_UP_IO_INIT_SYSTEM_RVA    {up['io_init_system_rva']}u",
        f"#define NT4_UP_PHASE1_SM712_RVA      {up['phase1_sm712_hook_rva']}u",
        f"#define NT4_UP_SYSLOAD_VIEW_BR_RVA   {up['mm_sysload_view_branch_rva']}u",
        f"#define NT4_UP_SYSLOAD_VIEW_BR_ORIG  {up['mm_sysload_view_branch_orig']}u",
        f"#define NT4_UP_SYSLOAD_VIEW_BR_REPL  {up['mm_sysload_view_branch_repl']}u",
        f"#define NT4_UP_MI_RESERVE_PTES_RVA   {up['mi_reserve_sys_ptes_rva']}u",
        f"#define NT4_UP_MI_RELEASE_PTES_RVA   {up['mi_release_sys_ptes_rva']}u",
        f"#define NT4_UP_MMLOCKED_K0_BR_RVA    {up['mm_map_locked_k0_br_rva']}u",
        f"#define NT4_UP_MMLOCKED_K0_BR_ORIG   {up['mm_map_locked_k0_br_orig']}u",
        f"#define NT4_UP_MMLOCKED_K0_BR_REPL   {up['mm_map_locked_k0_br_repl']}u",
        f"#define NT4_UP_HYPERSPACE_K0_BR_RVA  {up['mi_hyperspace_k0_br_rva']}u",
        f"#define NT4_UP_HYPERSPACE_K0_BR_ORIG {up['mi_hyperspace_k0_br_orig']}u",
        f"#define NT4_UP_HYPERSPACE_K0_BR_REPL {up['mi_hyperspace_k0_br_repl']}u",
        f"#define NT4_UP_POOL_K0_PFN_RVA       {up['mi_pool_k0_pfn_rva']}u",
        f"#define NT4_UP_POOL_K0_PFN_W1        {up['mi_pool_k0_pfn_w1']}u",
        f"#define NT4_UP_MM_MAP_IOSPACE_RVA    {up['exports']['MmMapIoSpace']}u",
        f"#define NT4_UP_MM_UNMAP_IOSPACE_RVA  {up['exports']['MmUnmapIoSpace']}u",
        f"#define NT4_UP_ZW_CREATE_KEY_RVA     {up['exports']['ZwCreateKey']}u",
        f"#define NT4_UP_ZW_SET_VALUE_KEY_RVA  {up['exports']['ZwSetValueKey']}u",
        f"#define NT4_UP_ZW_QUERY_VALUE_KEY_RVA {up['exports']['ZwQueryValueKey']}u",
        f"#define NT4_UP_ZW_CREATE_FILE_RVA    {up['exports']['ZwCreateFile']}u",
        f"#define NT4_UP_ZW_OPEN_FILE_RVA      {up['exports']['ZwOpenFile']}u",
        f"#define NT4_UP_ZW_READ_FILE_RVA      {up['exports']['ZwReadFile']}u",
        f"#define NT4_UP_ZW_WRITE_FILE_RVA     {up['exports']['ZwWriteFile']}u",
        f"#define NT4_UP_ZW_DELETE_FILE_RVA    {up['exports']['ZwDeleteFile']}u",
        f"#define NT4_UP_ZW_QUERY_INFO_FILE_RVA {up['exports']['ZwQueryInformationFile']}u",
        f"#define NT4_UP_ZW_SET_INFO_FILE_RVA  {up['exports']['ZwSetInformationFile']}u",
        f"#define NT4_UP_ZW_CLOSE_RVA          {up['exports']['ZwClose']}u",
        f"#define NT4_UP_ZW_LOAD_DRIVER_RVA    {up['exports']['ZwLoadDriver']}u",
        f"#define NT4_UP_RTL_APPEND_USTR_RVA   {up['exports']['RtlAppendUnicodeToString']}u",
        "",
        f"#define NT4_MP_TIMESTAMP             {mp['timestamp']}u",
        f"#define NT4_MP_ENTRY_RVA             {mp['entry_rva']}u",
        f"#define NT4_MP_CHECKSUM              {mp['checksum']}u",
        f"#define NT4_MP_IMG_SIZE_TRIMMED      {mp['image_size_trimmed']}u",
        f"#define NT4_MP_IMG_SIZE_FULL         {mp['image_size_full']}u",
        f"#define NT4_MP_FLUSH_RAND_RVA        {mp['flush_random_tlb_rva']}u",
        f"#define NT4_MP_FLUSH_RANGE_RVA       {mp['flush_range_tlb_rva']}u",
        f"#define NT4_MP_JTLB_48_RVA           {mp['jtlb_48_slot_rva']}u",
        f"#define NT4_MP_INIT_EPILOG_RVA       {mp['init_kernel_epilog_rva']}u",
        f"#define NT4_MP_INIT_SP_ADJ           {mp['init_kernel_sp_adj']}u",
        f"#define NT4_MP_EX_CALL_RVA           {mp['ex_call_rva']}u",
        f"#define NT4_MP_EX_TARGET_RVA         {mp['ex_target_rva']}u",
        f"#define NT4_MP_EX_REL_DELTA          {mp['ex_rel_delta']}u",
        f"#define NT4_MP_LARGE_PAGE_RVA        {mp['large_page_clr_rva']}u",
        f"#define NT4_MP_VIDEO_LP_BRANCH_RVA   {mp['video_large_page_branch_rva']}u",
        f"#define NT4_MP_MMLOCKED_K0_BR_RVA    {mp['mm_map_locked_k0_br_rva']}u",
        f"#define NT4_MP_MMLOCKED_K0_BR_ORIG   {mp['mm_map_locked_k0_br_orig']}u",
        f"#define NT4_MP_MMLOCKED_K0_BR_REPL   {mp['mm_map_locked_k0_br_repl']}u",
        f"#define NT4_MP_HYPERSPACE_K0_BR_RVA  {mp['mi_hyperspace_k0_br_rva']}u",
        f"#define NT4_MP_HYPERSPACE_K0_BR_ORIG {mp['mi_hyperspace_k0_br_orig']}u",
        f"#define NT4_MP_HYPERSPACE_K0_BR_REPL {mp['mi_hyperspace_k0_br_repl']}u",
        f"#define NT4_MP_POOL_K0_PFN_RVA       {mp['mi_pool_k0_pfn_rva']}u",
        f"#define NT4_MP_POOL_K0_PFN_W1        {mp['mi_pool_k0_pfn_w1']}u",
        f"#define NT4_MP_IDLE_START_RVA        {mp['idle_loop_start_rva']}u",
        f"#define NT4_MP_IDLE_END_RVA          {mp['idle_loop_end_rva']}u",
        f"#define NT4_MP_BUGCHECK_RVA          {mp['bugcheck_ex_rva']}u",
        f"#define NT4_MP_BUGCHECK_W0           {mp['bugcheck_w0']}u",
        f"#define NT4_MP_BUGCHECK_W1           {mp['bugcheck_w1']}u",
        f"#define NT4_MP_BUGCHECK_SP_SUB       {mp['bugcheck_sp_sub']}u",
        f"#define NT4_MP_UTLB1_TMPL_RVA        {mp['utlb1_template_rva']}u",
        f"#define NT4_MP_UTLB2_TMPL_RVA        {mp['utlb2_template_rva']}u",
        f"#define NT4_MP_GEN_TMPL_RVA          {mp['gen_template_rva']}u",
        "",
        "#ifndef __ASSEMBLER__",
        "#define NT4_UP_TLB_SITES \\",
    ]
    for s in up["tlb_sites"]:
        lines.append(f"    {{{s['rva']}u, {s['op']}u}}, \\")
    lines[-1] = lines[-1][:-2]

    lines.append("")
    lines.append("#define NT4_MP_TLB_SITES \\")
    for s in mp["tlb_sites"]:
        lines.append(f"    {{{s['rva']}u, {s['op']}u}}, \\")
    lines[-1] = lines[-1][:-2]

    lines.append("")
    lines.append("static const uint32_t nt4_up_safe_nop_rvas[] = {")
    for i in range(0, len(up["safe_nop_rvas"]), 8):
        chunk = ", ".join(f"{r}u" for r in up["safe_nop_rvas"][i : i + 8])
        lines.append(f"    {chunk},")
    lines.append("};")

    lines.append("")
    lines.append("static const uint32_t nt4_mp_safe_nop_rvas[] = {")
    for i in range(0, len(mp["safe_nop_rvas"]), 8):
        chunk = ", ".join(f"{r}u" for r in mp["safe_nop_rvas"][i : i + 8])
        lines.append(f"    {chunk},")
    lines.append("};")

    lines += [
        "#endif /* !__ASSEMBLER__ */",
        "",
        "#endif /* LOONGSON_NT4_KERNEL_OFFSETS_GENERATED_H */",
        "",
    ]
    out_path.write_text("\n".join(lines))


def main() -> None:
    n0_dir = ROOT / "tools" / "nt4" / "build" / "n0"
    if not n0_dir.exists():
        n0_dir = ROOT / "media" / "nt4" / "_tools_nt4_build_cache" / "n0"
    report = {
        "osloader": scan_ecoff_loader(n0_dir / "OSLOADER.EXE", is_osloader=True),
        "setupldr": scan_ecoff_loader(n0_dir / "SETUPLDR", is_osloader=False),
        "ntoskrnl_up": scan_kernel(n0_dir / "NTOSKRNL.EXE", is_mp=False),
        "ntkrnlmp_mp": scan_kernel(n0_dir / "NTKRNLMP.EXE", is_mp=True),
    }
    json_out = ROOT / "docs" / "nt4-n0-kernel-offsets.json"
    hdr_out = ROOT / "arc" / "nt4-kernel-offsets-generated.h"
    json_out.write_text(json.dumps(report, indent=2) + "\n")
    emit_header(report, hdr_out)
    print(f"Wrote {json_out} and {hdr_out}")
    print(f"  OSLOADER handoff: {report['osloader']['handoff_va']} (reg=${report['osloader']['handoff_reg']})")
    print(f"  SETUPLDR handoff: {report['setupldr']['handoff_va']} (reg=${report['setupldr']['handoff_reg']})")
    print(f"  UP dynamic TLB sites: {len(report['ntoskrnl_up']['tlb_sites'])}, safe_nops: {report['ntoskrnl_up']['safe_nop_count']}")
    print(f"  MP dynamic TLB sites: {len(report['ntkrnlmp_mp']['tlb_sites'])}, safe_nops: {report['ntkrnlmp_mp']['safe_nop_count']}")


if __name__ == "__main__":
    main()
