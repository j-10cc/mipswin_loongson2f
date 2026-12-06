# PCI DMA、缓存维护与 MMIO / 显存边界规范（龙芯 2F · NT 4.0）

## 1. PCI 外设 MMIO 与内核态 `WIN32K.SYS` 显存边界

### 1.1 严禁 12 种 64 位与非对齐访存指令
在龙芯 2F + Bonito64 平台上，PCI 总线及绝大多数板载/外接 32 位外设（SM712 显卡、CS5536 南桥、NEC USB、RTL8139 网卡）均工作在 32 位突发/单拍协议下：
- 对 MMIO 或 PCI 显存执行 64 位指令（`ld` `55`、`sd` `63`、`ldc1` `53`、`sdc1` `61`）或非对齐指令（`ldl` `26`、`ldr` `27`、`lwl` `34`、`lwr` `38`、`swl` `42`、`sdl` `44`、`sdr` `45`、`swr` `46`）会触发北桥拆分异常或永久挂死 PCI 状态机；
- 自研驱动与工具代码在 `-mabi=32` 下必须杜绝未对齐指针强转与 64 位整块拷贝，并在构建阶段对 `.pdata` 所有函数强制执行 **0 条禁令 opcode** 审计。

### 1.2 NT 4.0 `WIN32K.SYS` 可缓存影子帧缓冲架构（`SM712FB.DLL` 模式）
Windows NT 4.0 将图形引擎 `WIN32K.SYS` 移入内核态，其内置 `EngBitBlt`、`EngCopyBits`、菜单 `SaveBits` 与软件鼠标光标保存/恢复例程直接调用汇编版 `RtlMoveMemory`（内含大量 `ld`/`sd`/`ldl`/`ldr`/`sdl`/`sdr`）操作表面位图指针，且频繁回读目标表面像素（`KSEG1` PCI 显存回读比缓存 RAM 慢约 30 倍）：
1. **分配可缓存 RAM 影子表面**：在 `DrvEnableSurface` 中调用 `EngAllocMem(0, width * height * bpp_bytes, tag)` 于**可缓存系统内存（`CCA=3`）**创建主绘制位图（`EngCreateBitmap` + `EngAssociateSurface`），使 `WIN32K.SYS` 的一切 64 位/非对齐读改写 100% 命中龙芯 2F L1/L2 缓存，彻底与 PCI 总线物理隔离。
2. **脏矩形 32-bit 对齐突发刷写显存**：每次 GDI 绘制回调完成后，将更新区域裁剪至 `[0..width] × [0..height]`，把偶数起点对齐后的双 16-bit 像素合并为 32-bit 字，仅用**严格 4 字节对齐的 `volatile uint32_t *`（`sw` 指令）**单向突发写入映射好的无缓存物理显存（注意显存偏移不得越过芯片安全窗口，如 SM712 `< 2 MiB`）。
3. **故障回退红线**：严禁在任何异常分支把 32 位 PCI 显卡的 `InstalledDisplayDrivers` 回退指向微软原版无影子表面的 `framebuf`！

### 1.3 PCI Posted Write 回读刷清边界
经 Bonito64 写往 PCI/南桥设备的 MMIO 或 I/O 写事务均为 **Posted Write**（先入北桥写缓冲即向 CPU 返回完成）：
- **注册共享电平中断前**：先写设备寄存器屏蔽全部中断源并清除挂起状态位 → **立即回读同一设备寄存器一次 + `sync`** → 再调用 `IoConnectInterrupt` / `NdisMRegisterInterrupt` → 最后开中断。
- **ISR 返回前**：在 ISR 中写寄存器应答/屏蔽中断源后，同样**必须回读同一设备寄存器一次 + `sync`**，确保外部电平中断线在 CPU 退出异常开中断前已物理拉低，根除幽灵重入风暴。

---

## 2. Bonito64 PCI DMA 物理窗口与 `KSEG1` / `KSEG0` 分层缓存维护

### 2.1 物理分配上限与总线地址换算
- 调用 `MmAllocateContiguousMemory(size, max_phys)` 时，必须指定 `max_phys.LowPart = 0x0FFFFFFFu, max_phys.HighPart = 0`（严格限制在低 `256 MiB` RAM）。
- 写入 PCI 主控 DMA 寄存器（如 EHCI `ASYNCLISTADDR`/`PERIODICLISTBASE`、OHCI `HcHCCA`/`HcControlHeadED`、CS5536 `BM0_PRD`/`BM1_PRD`、RTL8139 `RBSTART`/`TSAD`）时，必须换算为北桥 PCI DMA 窗口地址：
  ```c
  static inline ULONG phys_to_pci_dma(ULONG phys) {
      return phys | 0x80000000u; /* Bonito64 默认 2GB PCI DMA 映射窗口 */
  }
  ```

### 2.2 描述符环（`KSEG1`）与大块数据缓冲（`KSEG0`）分层边界

1. **硬件并发轮询的描述符、队列头与状态环 → 强制仅走 `KSEG1` 无缓存窗口**
   - 指针统一构造为 `(volatile void *)(uintptr_t)(0xA0000000u | phys)`（释放内存时仍把 `MmAllocateContiguousMemory` 返回的原始 `KSEG0` VA 传给 `MmFreeContiguousMemory`）。
   - 填写描述符时，**先写缓冲区地址与长度字段，执行 `__asm__ volatile("sync" ::: "memory")`，最后写 `ACTIVE` / `OWN` 标志位并再次 `sync`**，随后敲响控制器门铃。

2. **经 `KSEG0` 读写的大块 DMA 数据缓冲 → 严格双层 `0x15` + `0x17` 刷洗**
   ```c
   static inline void loongson2f_dma_wbinv_kseg0(ULONG phys, ULONG len) {
       ULONG s = (0x80000000u | phys) & ~31u;
       ULONG e = ((0x80000000u | phys) + len + 31u) & ~31u;
       for (ULONG a = s; a < e; a += 32u) {
           __asm__ volatile(
               "cache 0x15, 0(%0)\n\t" /* L1-D Hit Writeback Invalidate */
               "cache 0x17, 0(%0)\n\t" /* L2   Hit Writeback Invalidate */
               :: "r"(a) : "memory"
           );
       }
       __asm__ volatile("sync" ::: "memory");
   }
   ```
   - **DMA 发送（CPU → 设备）**：CPU 填满缓冲区 → `loongson2f_dma_wbinv_kseg0(phys, len)` → 提交描述符。
   - **DMA 接收（设备 → CPU，双端边界缺一不可！）**：
     1. **提交描述符前**：先执行一次 `loongson2f_dma_wbinv_kseg0(phys, len)`！否则缓冲区所在缓存行若带有历史脏位，DMA 传输中途发生缓存行自然替换回写就会直接把旧脏数据盖在硬件刚写进内存的新数据上！
     2. **硬件中断报告完成后**：CPU 读取接收数据前**再次执行 `loongson2f_dma_wbinv_kseg0(phys, len)`**，清除 CPU 在等待期间因投机预取装入的陈旧缓存行。

---

## 3. DMA 硬件所有权隔离铁律（异步、周期与同步槽位全覆盖）

**核心原则：软件超时绝不等于硬件已停止 DMA！未取得硬件退出的明确证据前，严禁释放或覆写复用任何描述符与 Bounce 内存。**

| 传输/生命周期场景 | 必须取得的硬件放手证明 | 证明超时 / 控制器卡死时的强制处置 |
|---|---|---|
| **EHCI 异步 QH 摘链回收** | 记录发出 `USBCMD.IAAD` 门铃时的目标代次 `iaa_target_gen`，等待 `iaa_completed_gen` 推进至目标代次 | 绝不回收该 QH/qTD，将其打标为 `QUARANTINED` 永久隔离 |
| **OHCI 周期管道 ED/TD 取消** | 置 `ED_SKIP` 并摘链后，读取硬件 `HcFmNumber` 确认真实跨过至少 `2` 个 SOF 帧（严禁靠软件 `Sleep`/定时器盲猜！） | 保持 `QUARANTINED`，严禁释放或重入空闲池 |
| **OHCI 同步控制/批量超时清理** | 置 `ED_SKIP`、关闭 `CLE`/`BLE` 列表后，**必须等待 `HcFmNumber` 跨入下一帧（或确认 `HCFS != OPERATIONAL`）** 后才能清零 `CurrentED` 并允许下一次请求复用该同步 ED/TD/Bounce 槽 | 若帧号冻结未推进，将该同步槽标记为永久占用/拒绝复用，绝不立即覆写旧描述符 |
| **驱动卸载或在线切换模式停机** | 先排空线程与目标 CPU DPC 屏障；在 `xfer_lock` 保护下验证 EHCI `(USBSTS & HCHalted) && !(USBCMD & RS)`，验证 OHCI post-`HCR` 脱离 `HCFS_OPERATIONAL`（注：OHCI 复位后硬件进入 `UsbSuspend` 而非 `UsbReset`！） | 置位 `dma_pinned = 1` **永久扣留整块连续 DMA 页**（绝不调用 `MmFreeContiguousMemory`），停用该控制器并向调用方如实报告状态 |
