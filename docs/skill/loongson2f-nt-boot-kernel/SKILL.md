---
name: loongson2f-nt-boot-kernel
description: >-
  Port and verify ARC bootloaders, PMON2000 handoff, HAL in-memory patching,
  dual-controller IRQ routing, and Loongson-2F L1/L2 VIPT color-aware cache/TLB
  coherency for Windows NT (MIPS) on Loongson-2F machines (e.g., Yeeloong 8089B,
  Fuloong 2F, Yeeloong 8101B, Gdium). Use whenever adapting a bootloader, HAL,
  TLB refill path, cache flush routine, or watchdog for a Loongson-2F board.
---

# Loongson-2F Windows NT Bootloader & Kernel Porting

This skill codifies the mandatory cache-coherency, memory-boundary, errata, and
bring-up invariants required to boot and run unmodified Windows NT MIPS kernels
on Loongson-2F hardware.

## Mandatory Hard Invariants (Never Violate)

1. **Physical Address Boundary First**:
   In every TLB refill / `tlbwi` / `tlbwr` path, evaluate physical boundaries
   **before** cache-mode or page-color logic:
   - `PA >= 0x10000000` (MMIO, PCI config/IO/MEM windows, VRAM) -> force `CCA=2` (Uncached). Never touch the uncached PFN bitmap or issue cache ops.
   - Firmware/kernel shared diagnostic/handoff pages (e.g. `0x002ff000`) -> force `CCA=2`, accessed via `KSEG1` only.
2. **VIPT L1 Color-Aware + Explicit Uncached Promotion**:
   Loongson-2F has a 64 KiB 4-way VIPT L1 (16 KiB/way) vs NT's 4 KiB pages
   (`VA[13:12]` vs `PA[13:12]` = 4 page colors). Any RAM PFN (`PA < 256 MiB`,
   excluding shared diag pages) mapped with mismatched color **or** explicit
   `CCA != 3` (such as `MmMapIoSpace(..., FALSE)`) MUST be promoted into the
   per-PFN uncached bitmap (`pfn_uncached[PFN] = 1`), shooting down all 4 L1
   colors + L1-I + KSEG0 L1/L2 and downgrading all 64 JTLB slots (including
   sibling `EntryLo0`/`EntryLo1`) on the `0 -> 1` transition.
3. **Safe Bitmap Reclamation Only**:
   - `HalFlushDcachePage(ColorVa, PageFrame, Length)` MUST read `PageFrame` from
     `$a1` and `Length` from `$a2`, and **MUST NEVER clear `pfn_uncached`**.
   - Only `HalChangeColorPage` / `HalZeroPage` may clear `pfn_uncached[PFN]`,
     and **only after** scanning all 64 JTLB slots to prove zero live `V=1`
     mappings remain.
   - Handle both NT shifted page colors `((color & 7) << 12)` and raw `0..3`.
     Clean same-color zero-page calls MUST take the `KSEG0` fast path.
4. **Full-Cache Flush Order**:
   Full D-cache sweeps MUST flush **64 KiB L1-D (`cache 0x01`) BEFORE 512 KiB L2
   (`cache 0x03`)**, and intercept all 9 HAL cache exports.
5. **Loongson-2F Hardware Errata & Read-Only Pre-Flight**:
   - Compile with `-Wa,-mfix-loongson2f-nop` (and `-mfix-loongson2f-jump` for
     bootloader code); enforce **zero `0x00000000` words** in all executable ELF
     sections.
   - Preserve full **64-bit GPRs** across TLB shootdown trampolines and keep
     `CP0 Status.IE = 0` throughout the trampoline.
   - Never mutate kernel/HAL memory before a complete **read-only pre-flight**
     validates PE checksum and every target patch RVA.
   - Configure PCI IRQ polarity (`BONITO_INTPOL`) once at init; never toggle it
     at runtime.

## Standard Porting Workflow

1. **Collect Board Differences**:
   Follow [board-bringup-checklist.md](./references/board-bringup-checklist.md) to
   document PMON2000 handoff, memory size, northbridge (`Bonito64`), southbridge
   (`CS5536` / `VIA686B`), PCI IRQ routing (`IP6` vs `IP2`), panel/VGA init, and
   GPIO/EC shutdown sequence.
2. **Implement Memory & Errata Boundaries**:
   Apply all physical-window, `KSEG0`/`KSEG1`/`KSEG2`, and 2F errata rules in
   [memory-boundaries-errata.md](./references/memory-boundaries-errata.md).
3. **Implement Cache & TLB Coherency State Machine**:
   Wire the `KiTbMiss` / `tlbwi` / `tlbwr` trampolines, `pfn_uncached` bitmap,
   64-slot JTLB shootdown, and all 9 HAL cache hooks per
   [cache-tlb-coherency.md](./references/cache-tlb-coherency.md).
4. **Deploy Resident `IP7` Hardware Watchdog**:
   Hook `CP0 Count/Compare` (`IP7`, `IRQL 28`) and `KeBugCheckEx` into a fixed
   `KSEG1` diagnostic page, filtering out normal `KiIdleLoop` `IRQL 2`.
5. **Verify Mandatory Gates**:
   - Run the ELF static gate:
     ```bash
     python3 docs/skill/loongson2f-nt-boot-kernel/scripts/audit_elf_2f.py <path/to/NT8089B.ELF>
     ```
   - Execute MIPS III machine-code unit tests covering: MMIO/diag `CCA=2`
     bypass, `CCA=3 -> explicit CCA=2` shootdown, `HalFlushDcachePage(Length=4096)`
     non-reclaim, live-JTLB reclaim block, shifted VA color, and read-only
     pre-flight rejection on mutated HAL RVAs.
   - Boot-test both Mode 1 (Installed Desktop, verifying `same_color_rate >= 95%`,
     `0` freeze/bugcheck/storm) and Mode 2 (Text Setup).
