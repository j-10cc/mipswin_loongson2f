# PCI DMA、缓存维护与 MMIO 边界规范（龙芯 2F）

## 1. Bonito64 PCI 总线主控 DMA 地址换算

在龙芯 2F + Bonito64 平台上，物理内存 `0x00000000..0x0FFFFFFF` 映射至 PCI 总线空间的 `0x80000000..0x8FFFFFFF`（由 `0xbfe00010` 处的 `BONITO_PCIMAP_CFG` 控制）：

```c
static inline ULONG phys_to_pci_dma(ULONG phys) {
    /* 若移植到非 8089B 北桥，请读取对应 pcimap_cfg 寄存器动态换算 */
    return phys | 0x80000000u;
}
```

- 写入 PCI DMA 描述符/环基址寄存器（`RTL8139` `RBSTART`/`TSAD0..3`、`CS5536` `ACC_BM0_PRD`/`ACC_BM1_PRD`、`EHCI` `ASYNCLISTADDR`/`PERIODICLISTBASE`、`OHCI` `HcHCCA`）时必须使用 `phys_to_pci_dma(phys)`。
- 连续 DMA 内存分配上限必须限制在低 `256 MiB` 以内（`max_addr.LowPart = 0x0FFFFFFFu`）。

---

## 2. 描述符环（`KSEG1`）与数据缓冲（`KSEG0`）分层纪律

### 2.1 硬件描述符与环 → 仅经 `KSEG1` 无缓存访问
- 通过 `MmAllocateContiguousMemory` 申请连续物理页，并将物理地址转换为 `KSEG1`：
  `volatile UCHAR *ring_kseg1 = (volatile UCHAR *)(uintptr_t)(0xA0000000u | phys);`
- 写入描述符字段（最后写入 `OWN`/激活位）后执行 `__asm__ volatile("sync" ::: "memory");`，再触发硬件门铃。
- **目的**：从根源消除 CPU 与 PCI 总线主控之间的 L1 VIPT / L2 写回缓存别名。

### 2.2 经 `KSEG0` 访问的大块 DMA 数据缓冲 → 显式 `0x15` + `0x17` 缓存操作

```c
static inline void dma_flush_kseg0_range(ULONG phys, ULONG len) {
    ULONG start = (0x80000000u | phys) & ~31u;
    ULONG end   = ((0x80000000u | phys) + len + 31u) & ~31u;
    for (ULONG a = start; a < end; a += 32u) {
        __asm__ volatile(
            "cache 0x15, 0(%0)\n\t"   /* L1-D Hit Writeback Invalidate */
            "cache 0x17, 0(%0)\n\t"   /* L2   Hit Writeback Invalidate */
            :: "r"(a) : "memory"
        );
    }
    __asm__ volatile("sync" ::: "memory");
}
```

- **DMA 写（CPU → 外设）**：填数据 → `dma_flush_kseg0_range(phys, len)` → 提交硬件描述符。
- **DMA 读（外设 → CPU）**：
  1. 提交前先 `dma_flush_kseg0_range(phys, len)`（防止旧脏缓存行在 DMA 进行期间被驱逐回写覆盖接收数据）。
  2. 等待硬件完成。
  3. 完成后再次 `dma_flush_kseg0_range(phys, len)`，再由 CPU 读取数据。

---

## 3. DMA 硬件所有权隔离铁律（`RR03`）

**除非硬件已明确证明停止引用该 DMA 内存，否则绝不允许释放！**

| 控制器 / 引擎 | 必须等待的硬件释放确认 | 确认失败（超时 / 硬件卡死）处理 |
|---|---|---|
| **EHCI 异步 QH** | 敲响 `USBCMD.IAAD` → ISR 收到 `USBSTS.IAA` | 标记 `PIPE_STATE_QUARANTINED`；**严禁调用 `MmFreeContiguousMemory`** |
| **OHCI ED/TD** | 摘链后 `HcFmNumber` 严格推进 `>= 2` 个 SOF 帧 | 标记 `PIPE_STATE_QUARANTINED`；永久扣留 DMA |
| **EHCI / OHCI 停机** | `USBSTS.HCHalted == 1`（EHCI）或 `HCR == 0` 且脱离 `OPERATIONAL`（OHCI） | 置位 `hc->dma_quarantined = 1`；扣留整组 DMA 池 |
| **音频 BM0/BM1 / 网卡环** | 写入停止命令并读回状态确认停机 | 确认前不释放环形缓冲 |

- **严禁反模式**：`if (++retries > 20) MmFreeContiguousMemory(...)`。卡死的硬件可能数秒后仍发起 DMA 写，直接踩踏已重新分配给内核的内存引发随机蓝屏。

---

## 4. MMIO 访存与 PCI Posted Write 回读刷写

- 所有 MMIO BAR 必须以无缓存方式映射（`MmMapIoSpace(pa, size, FALSE)` 或直走 `KSEG1`）。
- 经 Bonito64 发出的 PCI 写操作为 **Posted Write**（会在北桥写缓冲中驻留）。
- **强制中断初始化与退出顺序**：
  1. 屏蔽设备中断掩码（`IMR = 0` / `USBINTR = 0`）并清除挂起状态位。
  2. **回读同一设备寄存器一次**（`(void)READ_REG(dev, REG_ISR)` + `sync`）刷清写队列。
  3. 注册 ISR（`NdisMRegisterInterrupt` / `IoConnectInterrupt`）。
  4. 开启设备中断。
- 在 ISR 内应答/屏蔽硬件中断源后同样必须**回读一次**，确保电平触发中断线在 CPU 重新开中断前已撤除。

---

## 5. 高位物理内存（`>256 MiB`）滑动窗口驱动与防别名探测规范

对于访问低 `256 MiB` 以外高位 DDR（如 `PA >= 0x90000000`）的内核驱动（典型如 `YLRAMD.SYS` RAM Disk）：

1. **禁止 `MmMapLockedPages` 与 64 位/非对齐访存指令**：
   - 严禁通过 `MmMapLockedPages` 或直指 `KSEG0/1` 访问 `>256 MiB` 物理地址；必须按 `64 KiB` 对齐块使用 `MmMapIoSpace(pa, chunk, FALSE)` 滑动映射并及时 `MmUnmapIoSpace`。
   - 驱动 `.text` 段严禁出现 `ld`/`sd`（`0x37`/`0x3f`）及非对齐 `lwl`/`lwr`/`swl`/`swr` 指令（拷贝循环仅使用 32 位对齐 `ULONG` 读写与字节回退，可通过 `audit_pe_driver.py --strict-32bit` 强制门禁校验）。
   - 单次 I/O 超过 `1 MiB` 时采用分段事务拷贝并维护 `IoStatus.Information` 一致性；对 `MdlAddress` 需校验已映射系统 VA 或安全分段映射。
2. **预映射 2 的幂地址线锚点 + 分批细粒度全点对探针**：
   - 严禁仅探首末页或使用遗漏 2 的幂偏移的稀疏步长（否则会漏检 `32 MiB` / `64 MiB` 地址线折叠）。
   - 将 **首 4 KiB 页 + 全部 `< last_off` 的 2 的幂字节偏移（`4 KiB .. 2 GiB`，覆盖地址线 `A12..A31`）+ 精确末 4 KiB 页** 设为常驻锚点集，与细步长内部网格（`<= 256 MiB` 用 `1 MiB` 步长）组合为每批 `<= 64` 页的批次。
   - 每批必须先**全部预映射成功**再写唯一 Tag A / 反码 Tag B，完成全点对校验后**无条件逆序恢复原值**再解映射，确保任一预映射失败时不污染高内存，且恢复阶段零二次映射失败风险。
3. **未映射 MDL（`IoPageRead` / `FASTFAT` 挂载）的龙芯 2F L1 VIPT / L2 PIPT 缓存一致性铁律**：
   - NT 3.51 文件系统（如 `FASTFAT` / `Cc`）通过未映射系统 VA 的 `MDL_PAGES_LOCKED` 发起扇区读写时，若驱动用无缓存 `MmMapIoSpace(pa, 4096, FALSE)` 读写低 `256 MiB` 目标页，会直接绕过龙芯 2F 写回型 4-way VIPT L1 / PIPT L2 缓存，导致文件系统读到旧/全零扇区（真机表现为「此卷不包含已确认的文件系统」）或丢失脏页数据。
   - **正确做法**：低 `256 MiB` 物理页（`pfn < 0x10000`）经直接映射的 **Cached `KSEG0`**（`0x80000000 | (pfn << 12)`）访问，并在写操作前刷写 L1-D（`cache 1` 覆盖 4 路 VIPT 颜色）、读操作完成后刷写 L1-D 与 L1-I（`cache 0` + `mtc0 $22` 清 BTB），与 PIPT L2 保持完整一致性且零内核 PTE 压力；仅在 `pfn >= 0x10000` 回退使用 `MmMapIoSpace` 时执行全 L2（`cache 3`）+ L1-I 同步。
   - 驱动 `DriverEntry` 必须在调用 `IoCreateDevice` **之前**完成 `DriverObject->MajorFunction` 派发表注册，避免 I/O 管理器/文件系统挂载探测与设备创建竞态。
4. **注册表诊断遥测**：
   - 驱动在 `DriverEntry` 关键阶段（无高位内存、范围非法、探测失败、挂载成功）通过 `RtlWriteRegistryValue` 写入 `Services\<drv>\Parameters\LastDiagStage`、`LastDiagAddr`、`LastDiagGot`，便于无串口真机排查。
