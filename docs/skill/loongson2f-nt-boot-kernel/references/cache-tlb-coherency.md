# Loongson-2F VIPT L1 / L2 Cache & TLB Coherency Specification

## 1. Hardware Geometry & Alias Root Cause

- **CPU**: Loongson-2F (`MIPS III` / `MIPS64` compatible)
- **L1 I-Cache / D-Cache**: `64 KiB`, 4-way set-associative, `32 B` line size -> **`16 KiB` per way** (`VA[13:12]` selects among 4 page colors).
- **L2 Unified Cache**: `512 KiB`, 4-way set-associative, physically indexed, write-back (`CP0 Config.K0 = 3`).
- **JTLB**: `64` paired entries (`EntryLo0` even page, `EntryLo1` odd page).
- **Windows NT MIPS Page Size**: `4 KiB`.

Because `16 KiB / 4 KiB = 4`, two virtual mappings of the same physical `4 KiB`
page with different `VA[13:12]` (or mixed `CCA=3` cached and `CCA=2` uncached)
alias into different L1 sets or bypass dirty L1/L2 lines, corrupting page tables,
file-system buffers, or DMA data.

---

## 2. Per-PFN Uncached State Machine (`m3_pfn_uncached`)

Maintain an `8 KiB` bitmap (`65,536` bits, covering `0..256 MiB` RAM, `32 B` aligned):
- `bit == 0`: PFN is eligible for cached `CCA=3` **same-color** mappings (`VA[13:12] == PA[13:12]`).
- `bit == 1`: PFN is pinned **uncached (`CCA=2`)** across all mappings until safely reclaimed.

### 2.1 Decision Order on Every TLB Refill (`KiTbMiss`, `tlbwi`, `tlbwr`)

Evaluate **each valid half** (`EntryLo0` with `color = (VPN2_VA >> 12) & 3`,
`EntryLo1` with `color = ((VPN2_VA >> 12) | 1) & 3`) in strict order:

1. **Invalid (`V == 0`)**: Leave untouched.
2. **Physical Boundary Guard (MUST BE FIRST)**:
   - `PFN >= 0x10000` (`PA >= 256 MiB`: MMIO, PCI, VRAM) -> force `CCA = 2`, **return** (never set bitmap, never flush).
   - `PFN == DIAG_PFN` (e.g. `0x002ff`, shared firmware/kernel diag page) -> force `CCA = 2`, **return**.
3. **Cache Mode Guard**:
   - If `cache_mode == 0` (Setup / diagnostic uncached mode) -> force `CCA = 2`.
4. **Already Uncached (`pfn_uncached[PFN] == 1`)**:
   - Force `CCA = 2` and **skip 4-color flush** (prevents performance collapse on repeated uncached/DMA refills).
5. **Promotion Trigger (`VA_color != PA_color` OR explicit `req_CCA != 3`)**:
   - Note: Explicit `CCA=2` (e.g., `MmMapIoSpace(..., CacheEnable=FALSE)` on RAM) MUST trigger promotion just like color mismatch (`RR02`), otherwise a prior `CCA=3` alias stays dirty in L1/L2.
   - Set `pfn_uncached[PFN] = 1`.
   - Execute **Full 4-Color Shootdown**:
     1. Save full **64-bit GPRs** (`sd` to 32B-aligned save area, `CP0 Status.IE = 0`).
     2. Flush L1-D across all 4 colors: `cache 0x01` (Index Writeback Invalidate D) for `va = 0x80000000 + (c << 12) + off`, `c = 0..3`, `off = 0..4095` step `32`.
     3. Invalidate L1-I across all 4 colors: `cache 0x00` (Index Invalidate I) + `DiagI` as needed.
     4. Flush KSEG0 physical address in L1 & L2: `cache 0x15` (Hit WB-Inv D) + `cache 0x17` (Hit WB-Inv S) + `sync`.
     5. Scan **all 64 JTLB slots** (`Index = 0..63`, `tlbr`): if `EntryLo0` or `EntryLo1` is valid (`V=1`) and matches `PFN` with `CCA=3`, rewrite that half to `CCA=2` via `tlbwi` (preserving sibling half!).
     6. Restore 64-bit GPRs and original `EntryHi`/`EntryLo0`/`EntryLo1`/`Index`/`PageMask`.
   - Force incoming PTE to `CCA = 2`.
6. **Clean Same-Color (`VA_color == PA_color` AND `req_CCA == 3` AND `bit == 0`)**:
   - Keep `CCA = 3` (increment `same_color` telemetry counter).

---

## 3. Safe Bitmap Reclamation & HAL Export Contracts

Intercept **all 9 HAL cache exports**:
`HalSweepDcache`, `HalSweepIcache`, `HalSweepDcacheRange`, `HalSweepIcacheRange`,
`HalChangeColorPage`, `HalFlushIoBuffers`, `HalFlushDcachePage`,
`HalPurgeDcachePage`, `HalPurgeIcachePage`.

### 3.1 `HalFlushDcachePage(ColorVa, PageFrame, Length)` (`RR01`)
- NT MIPS ABI: `$a0 = ColorVa`, `$a1 = PageFrame`, `$a2 = Length`.
- **NEVER touch `m3_pfn_uncached`** in `HalFlushDcachePage` (ordinary flushes happen while live aliases still exist; also never confuse `$a2 = Length` such as `4096` with `PageFrame`).

### 3.2 Safe Reclamation (`m3_reclaim_pfn_if_unmapped(PFN)`)
- Call **only** from `HalChangeColorPage` and `HalZeroPage` (page repurpose/zero paths).
- Under `CP0 Status.IE = 0`, scan all 64 JTLB slots (`tlbr`).
- If **any** slot's `EntryLo0` or `EntryLo1` has `V == 1` and `PFN == target`, **abort and keep `pfn_uncached[PFN] = 1`**.
- Only when zero live JTLB aliases exist, clear `pfn_uncached[PFN] = 0`.

### 3.3 Shifted Page Color & Fast `HalZeroPage`
- NT 3.51 passes page color as `((color & 7) << 12)` in `HalZeroPage(OldColor, NewColor, PageFrame)` (while some callers pass raw `0..3`). Decode as:
  `c = (arg >= 0x1000) ? ((arg >> 12) & 3) : (arg & 3)`.
- **Fast Path**: If `pfn_uncached[PFN] == 0` AND `old_c == pa_c` AND `new_c == pa_c`, zero directly via `KSEG0` (`0x80000000 | (PFN << 12)`) with **zero cache ops**. Without this fast path, `MmZeroPageThread` during desktop idle triggers tens of millions of uncached/flush stalls and freezes the system.
- **Slow Path**: Flush affected L1-D colors + KSEG0 L1/L2, zero via `KSEG1`, then attempt `m3_reclaim_pfn_if_unmapped(PFN)`.

### 3.4 Full Cache Sweep Order
- `HalSweepDcache`: Always sweep **all 64 KiB L1-D (`cache 0x01`) FIRST**, then **all 512 KiB L2 (`cache 0x03`)**, followed by `sync`. Reversing the order leaves dirty L1 lines un-evicted from L2.
