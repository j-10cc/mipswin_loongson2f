# 龙芯 2F VIPT L1 / L2 缓存与 NT 4.0 TLB 一致性规范

## 1. 硬件缓存几何结构与别名根因

- **处理器**：龙芯 2F（`MIPS III` / `MIPS64` 兼容核心）
- **L1 指令与数据缓存**：各 `64 KiB`，4 路组相联，`32 B` 缓存行 → **每路 `16 KiB`**（虚地址 `VA[13:12]` 决定 4 种页色 `0..3`）。
- **L2 统一缓存**：`512 KiB`，4 路组相联，物理索引，写回模式（`CP0 Config.K0 = 3`）。
- **联合 TLB (JTLB)**：`64` 对表项（`EntryLo0` 偶页、`EntryLo1` 奇页；必须修补 NT 4.0 内核 JTLB 大小使全部 64 槽位投入使用，同时清除大页初始化残留）。
- **Windows NT 4.0 MIPS 页大小**：`4 KiB`。

由于 `16 KiB / 4 KiB = 4`，同一物理 `4 KiB` 页若同时存在不同 `VA[13:12]` 页色的 `CCA=3` 映射，或同时存在 **`CCA=3`（可缓存，含 `KSEG0`）与 `CCA=2`（无缓存）** 映射，就会命中 L1 不同组或绕过脏缓存行，直接造成注册表 Hive、页表、非分页池或文件缓存静默损坏。

---

## 2. 全 PFN 无缓存位图状态机（`m3_pfn_uncached`）

常驻分配 `8 KiB` 位图（`2048` 个 `uint32_t` = `65,536` bit，覆盖低 `256 MiB` RAM，`32 B` 对齐）：
- `bit == 0`：该 PFN 允许建立 **同色** `CCA=3` 可缓存映射（`VA[13:12] == PA[13:12]`），允许经 `KSEG0` 访问。
- `bit == 1`：该 PFN 被提升为**全局无缓存状态（`CCA=2`）**，在确认零活动映射安全回收之前，一切指向该 PFN 的映射一律强制 `CCA=2`。

### 2.1 每次 TLB 装填的严格判定顺序（UP/MP `KiTbMiss`、`tlbwi`、`tlbwr`）

对即将写入 TLB 的每一个有效半页（`EntryLo0` 页色 `(VPN2_VA >> 12) & 3`，`EntryLo1` 页色 `((VPN2_VA >> 12) | 1) & 3`），**必须严格按以下先后顺序裁决**：

1. **无效半页（`V == 0`）**：直接跳过，不改写兄弟半页。
2. **物理地址边界前置硬裁决（必须排在第一）**：
   - `PFN >= 0x10000`（`PA >= 0x10000000`：PCI Memory/IO、显存、北桥/南桥/EC 寄存器）→ **无条件将 `CCA` 改写为 `2` 并立即返回**（严禁索引 `m3_pfn_uncached` 越界、严禁对该地址发缓存指令）。
   - `PFN == DIAG_PFN`（如 `0x002ff`，`0x002ff000` 固件/内核共享诊断页）→ **无条件将 `CCA` 改写为 `2` 并立即返回**。
3. **全局无缓存启动模式检查**：
   - 若 `m3_cache_mode == 0`（文本安装模式 Mode 2 或 `[U]` 安全无缓存排障模式）→ 强制 `CCA = 2` 并返回。
4. **已处于无缓存位图中（`m3_pfn_uncached[PFN] == 1`）**：
   - 直接强制 `CCA = 2`，**跳过四色全页刷洗**（防止高频无缓存/DMA 页反复缺页触发缓存刷洗风暴）。
5. **首次无缓存升级（`VA_color != PA_color` 异色，或 `req_CCA != 3` 显式无缓存请求）**：
   - **关键边界**：内核或驱动通过 `MmMapIoSpace(..., CacheEnable=FALSE)` 对普通 RAM 页发起的显式 `CCA=2` 映射，必须与异色映射同等触发升级！否则此前残留的 `KSEG0` / 同色 `CCA=3` 脏缓存行会与新 `CCA=2` 视图产生致命分叉。
   - 置位 `m3_pfn_uncached[PFN] = 1`，并在 `CP0 Status.IE = 0` 下执行 **首次 `0 → 1` 全四色降级刷洗（`m3_promote_pfn_uncached`）**：
     1. 用 `sd` 将完整 **64 位通用寄存器**保存至 `32 B` 对齐的 `m3_shootdown_save` 区域。
     2. 刷清 L1-D 全部 4 种页色：对 `c = 0..3`、`off = 0..4095`（步进 `32`）执行 `cache 0x01, 0(0x80000000 + (c << 12) + off)`（Index Writeback Invalidate D）。
     3. 失效 L1-I 全部 4 种页色：`cache 0x00`（Index Invalidate I）并写 `CP0 $22 = 7`（`ITLB_CLEAR | BTB_CLEAR | RAS_DISABLE`）。
     4. 刷清 `KSEG0` 物理直映窗口的 L1 与 L2：对 `0x80000000 | (PFN << 12)` 整页执行 `cache 0x15`（Hit WB-Inv D）+ `cache 0x17`（Hit WB-Inv S）+ `sync`。
     5. **扫描全部 64 个 JTLB 槽位**（`Index = 0..63`，`tlbr`）：若 `EntryLo0` 或 `EntryLo1` 的 `V == 1`、命中该 `PFN` 且 `CCA == 3`，仅将该半页改为 `CCA = 2` 后 `tlbwi` 写回（严格保护另一半页不变）。
     6. 用 `ld` 恢复全部 64 位寄存器及原 `EntryHi`/`EntryLo0`/`EntryLo1`/`Index`/`PageMask`。
   - 将当前装填半页设为 `CCA = 2`。
6. **干净同色页（`VA_color == PA_color` 且 `req_CCA == 3` 且 `bit == 0`）**：
   - 保持 `CCA = 3` 全速写回缓存，递增 `m3_same_color_cnt` 统计。

---

## 3. NT 4.0 专有 `KSEG0` 绕行捷径封堵与池页回收（`NT4-V01`）

与早期版本不同，**Windows NT 4.0 MIPS 内核在内存管理器中引入了两处绕过 TLB 直接返回 `KSEG0` 虚拟地址的单页快路径**：
1. `MmMapLockedPages`：当 MDL 仅包含 1 个物理页时，原版内核直接返回 `0x80000000 | PA`（硬件固定按 `CP0 Config.K0 = 3` 可缓存访问），完全不建立 TLB PTE！
2. `MiMapPageInHyperSpace`：映射单页到 HyperSpace 时同样存在直接返回 `KSEG0` 的分支！

**致命边界冲突**：若某用户态缓冲页因异色映射已被置为 `m3_pfn_uncached[PFN] = 1`（用户态经 `CCA=2` 写入），而内核 I/O 或文件系统通过 `MmMapLockedPages` 拿到 `KSEG0`（`CCA=3`）去读同一页，将直接读到陈旧缓存行或留下未写回内存的脏缓存行！

**强制修补措施（参考 `src/arc/nt4-boot.c` 与 `nt4-entry.S`）**：
1. **关闭两处单页 `KSEG0` 捷径**：在 `m3_cache_mode != 0` 时，修补 `NT4_UP_MMLOCKED_K0_BR_RVA` 与 `NT4_UP_HYPERSPACE_K0_BR_RVA`（及 MP 对应位点），强制单页 MDL 与 HyperSpace 映射一律分配 `SystemPteSpace` / `HyperSpace` PTE 经由受管 TLB 路径访问。
2. **挂接非分页池单页 `KSEG0` 分配回收（`nt4_pool_kseg0_reclaim_up` / `nt4_pool_kseg0_reclaim_mp`）**：
   当 `MiAllocatePoolPages` 从空闲链取出一个曾被标为 `m3_pfn_uncached[PFN] == 1` 的物理页作为单页 `KSEG0` 非分页池返回前：
   - 在 `IE = 0` 下扫描 64 个 JTLB 槽位；若无任何 `V == 1` 残留映射，清除 `m3_pfn_uncached[PFN] = 0`；
   - 对 `0x80000000 | (PFN << 12)` 整页执行 `cache 0x15` + `cache 0x17` + `sync`，保证新池页在 `KSEG0`（`CCA=3`）下完全干净一致。

---

## 4. HAL 全部 9 项缓存维护导出契约

必须完整接管 `HAL.DLL` 的全部 9 个缓存导出函数：
`HalSweepDcache`、`HalSweepIcache`、`HalSweepDcacheRange`、`HalSweepIcacheRange`、
`HalChangeColorPage`、`HalFlushIoBuffers`、`HalFlushDcachePage`、
`HalPurgeDcachePage`、`HalPurgeIcachePage`。

1. **`HalFlushDcachePage(ColorVa, PageFrame, Length)` 不回收铁律**：
   - 参数寄存器严格为 `$a0 = ColorVa`、`$a1 = PageFrame`、`$a2 = Length`。
   - **严禁在 `HalFlushDcachePage` 内清除 `m3_pfn_uncached` 位图**（刷页时异色用户态/系统态 PTE 往往仍然有效！）。
2. **`m3_reclaim_pfn_if_unmapped(PFN)` 安全回收**：
   - 仅在页面改变用途/清零路径（`HalChangeColorPage`、`HalZeroPage` 及池单页回收钩子）中调用。
   - 必须在 `IE = 0` 下遍历全部 64 个 JTLB 槽位，确认 `EntryLo0` 与 `EntryLo1` 均无 `V == 1` 命中该 `PFN` 后，方可清零 `m3_pfn_uncached[PFN]`。
3. **`HalZeroPage(OldColor, NewColor, PageFrame)` 移位页色兼容与 `KSEG0` 快路径**：
   - 统一解码页色：`c = (arg >= 0x1000) ? ((arg >> 12) & 3) : (arg & 3)`。
   - 若 `m3_pfn_uncached[PFN] == 0` 且 `old_c == pa_c` 且 `new_c == pa_c`（且非 `0x02ff` 诊断页），直接经 `KSEG0` 循环写零 + `sync`，零缓存指令开销；否则走慢路径刷清旧页色与 `KSEG0` L1/L2、经 `KSEG1` 清零后尝试 `m3_reclaim_pfn_if_unmapped(PFN)`。
4. **`HalSweepDcache` 全刷顺序**：
   - **必须先刷 `64 KiB` L1-D（`cache 0x01`），再刷 `512 KiB` L2（`cache 0x03`），最后 `sync`**。
