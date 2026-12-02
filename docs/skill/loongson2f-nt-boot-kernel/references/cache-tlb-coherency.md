# 龙芯 2F VIPT L1 / L2 缓存与 TLB 一致性规范

## 1. 硬件缓存结构与别名根因

- **处理器**：龙芯 2F（`MIPS III` / `MIPS64` 兼容）
- **L1 指令/数据缓存**：各 `64 KiB`，4 路组相联，`32 B` 缓存行 → **每路 `16 KiB`**（`VA[13:12]` 选择 4 种页色）。
- **L2 统一缓存**：`512 KiB`，4 路组相联，物理索引，写回模式（`CP0 Config.K0 = 3`）。
- **联合 TLB (JTLB)**：`64` 对表项（`EntryLo0` 偶页、`EntryLo1` 奇页）。
- **Windows NT MIPS 页大小**：`4 KiB`。

由于 `16 KiB / 4 KiB = 4`，同一物理 `4 KiB` 页若存在不同 `VA[13:12]` 的虚地址映射，或同时存在 `CCA=3`（可缓存）与 `CCA=2`（无缓存）映射，会落入 L1 不同组或绕过脏缓存行，直接导致页表、文件系统缓存或 DMA 数据静默损坏。

---

## 2. 全 PFN 无缓存状态机（`m3_pfn_uncached`）

维护 `8 KiB` 位图（`65,536` bit，覆盖低 `256 MiB` RAM，32 字节对齐）：
- `bit == 0`：该 PFN 允许使用 `CCA=3` **同色**可缓存映射（`VA[13:12] == PA[13:12]`）。
- `bit == 1`：该 PFN 被锁定为**全局无缓存（`CCA=2`）**，直到安全回收前所有映射均强制 `CCA=2`。

### 2.1 每次 TLB 装填的严格判定顺序（`KiTbMiss`、`tlbwi`、`tlbwr`）

对每一个有效半页（`EntryLo0` 页色 `(VPN2_VA >> 12) & 3`，`EntryLo1` 页色 `((VPN2_VA >> 12) | 1) & 3`）按以下顺序裁决：

1. **无效项（`V == 0`）**：跳过不处理。
2. **物理地址边界前置硬裁决（必须排在第一）**：
   - `PFN >= 0x10000`（`PA >= 256 MiB`：MMIO、PCI、显存）→ 强制 `CCA = 2`，**直接返回**（绝不置位图、绝不刷缓存）。
   - `PFN == DIAG_PFN`（如 `0x002ff`，固件/内核共享诊断页）→ 强制 `CCA = 2`，**直接返回**。
3. **缓存模式检查**：
   - 若 `cache_mode == 0`（文本安装或诊断无缓存模式）→ 强制 `CCA = 2`。
4. **已在无缓存位图中（`pfn_uncached[PFN] == 1`）**：
   - 直接强制 `CCA = 2`，**跳过四色全页刷洗**（避免重复无缓存/DMA 装填导致性能雪崩）。
5. **升级触发条件（异色 `VA_color != PA_color` 或 显式请求 `req_CCA != 3`）**：
   - 注意：驱动通过 `MmMapIoSpace(..., CacheEnable=FALSE)` 建立的显式 `CCA=2` 映射**必须与异色同等对待触发升级（`RR02`）**，否则先前残留的 `CCA=3` 映射仍滞留在 L1/L2 中。
   - 置位 `pfn_uncached[PFN] = 1`。
   - 执行 **首次 `0 → 1` 全四色降级刷洗**：
     1. 全程保持 `CP0 Status.IE = 0`，将完整 **64 位通用寄存器**（`sd`）保存到 32 字节对齐缓冲区。
     2. 刷清 L1-D 全部 4 个颜色：`cache 0x01`（Index WB-Inv D），`va = 0x80000000 + (c << 12) + off`（`c = 0..3`，`off = 0..4095` 步进 `32`）。
     3. 无效化 L1-I 全部 4 个颜色：`cache 0x00`（Index Inv I）及必要 `DiagI`。
     4. 刷清 `KSEG0` 物理地址对应的 L1 与 L2：`cache 0x15`（Hit WB-Inv D）+ `cache 0x17`（Hit WB-Inv S）+ `sync`。
     5. 扫描 **全部 64 个 JTLB 槽位**（`Index = 0..63`，`tlbr`）：若 `EntryLo0` 或 `EntryLo1` 有效（`V=1`）且命中目标 `PFN` 且为 `CCA=3`，通过 `tlbwi` 将该半页原地降级为 `CCA=2`（严禁破坏兄弟半页！）。
     6. 恢复 64 位寄存器与原 `EntryHi`/`EntryLo0`/`EntryLo1`/`Index`/`PageMask`。
   - 将当前装填项强制设为 `CCA = 2`。
6. **干净同色（`VA_color == PA_color` 且 `req_CCA == 3` 且 `bit == 0`）**：
   - 保持 `CCA = 3`（累加同色遥测计数）。

---

## 3. 安全位图回收与 HAL 9 项缓存导出契约

必须完整接管 HAL 全部 9 个缓存维护导出：
`HalSweepDcache`、`HalSweepIcache`、`HalSweepDcacheRange`、`HalSweepIcacheRange`、
`HalChangeColorPage`、`HalFlushIoBuffers`、`HalFlushDcachePage`、
`HalPurgeDcachePage`、`HalPurgeIcachePage`。

### 3.1 `HalFlushDcachePage(ColorVa, PageFrame, Length)` 契约（`RR01`）
- NT MIPS 调用约定：`$a0 = ColorVa`、`$a1 = PageFrame`、`$a2 = Length`。
- **严禁在 `HalFlushDcachePage` 中修改 `m3_pfn_uncached`**（普通刷页期间仍可能存在活动异色映射，且严禁将 `$a2 = Length` 如 `4096` 误当作 `PageFrame`）。

### 3.2 安全回收（`m3_reclaim_pfn_if_unmapped(PFN)`）
- **仅**从页复用/清零路径（`HalChangeColorPage`、`HalZeroPage`）调用。
- 在 `CP0 Status.IE = 0` 下扫描全部 64 个 JTLB 槽位（`tlbr`）。
- 只要**任意**槽位的 `EntryLo0` 或 `EntryLo1` 存在 `V == 1` 且匹配目标 `PFN`，立即中止并**保留 `pfn_uncached[PFN] = 1`**。
- 仅当确认零残留活动映射时，才清除 `pfn_uncached[PFN] = 0`。

### 3.3 移位页色兼容与 `HalZeroPage` 快路径
- NT 3.51 内核在 `HalZeroPage(OldColor, NewColor, PageFrame)` 中会传入移位页色 `((color & 7) << 12)`，部分调用方则传原始 `0..3`，必须统一解码：
  `c = (arg >= 0x1000) ? ((arg >> 12) & 3) : (arg & 3)`。
- **快路径**：若 `pfn_uncached[PFN] == 0` 且 `old_c == pa_c` 且 `new_c == pa_c`，直接经 `KSEG0`（`0x80000000 | (PFN << 12)`）清零，**零缓存指令开销**。否则桌面空闲时 `MmZeroPageThread` 会引发数千万次无缓存/刷洗停顿导致系统假死。
- **慢路径**：刷清相关 L1-D 页色与 `KSEG0` L1/L2，经 `KSEG1` 清零，再尝试 `m3_reclaim_pfn_if_unmapped(PFN)`。

### 3.4 全刷缓存顺序铁律
- `HalSweepDcache` 必须**先全刷 `64 KiB` L1-D（`cache 0x01`），再全刷 `512 KiB` L2（`cache 0x03`）**，最后 `sync`。顺序颠倒会导致 L1 脏行残留未被驱逐出 L2。
