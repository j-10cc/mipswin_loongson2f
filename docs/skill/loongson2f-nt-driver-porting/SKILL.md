---
name: loongson2f-nt-driver-porting
description: >-
  用于为龙芯 2F 机器（Bonito64 + CS5536 / VIA 南桥）上的 Windows NT 3.51 (MIPS)
  开发、移植和验证内核驱动程序（.SYS）、多媒体 DLL 与配套 Win32 工具。在编写或修改
  显卡、网卡、声卡、电源/EC、USB 主机控制器/HID/存储或无线网卡驱动时激活本技能。
---

# 龙芯 2F Windows NT 驱动程序适配指南

本技能沉淀了龙芯 2F 硬件上编写 Windows NT MIPS 驱动所必须遵守的 PCI DMA 缓存一致性、MMIO/Posted Write 刷写、中断同步（防 BTB 勘误死锁）、热插拔句柄生命周期与 PE 构建规范。

## 必须遵守的硬性红线（严禁违反）

1. **PCI DMA 地址窗口与双层缓存维护铁律**：
   - 严禁假设 PCI 总线 DMA 地址等于 CPU 物理地址。在 Bonito64 上必须读取 `BONITO_PCIMAP_CFG`（`0xbfe00010`）换算 `dma_bus = phys | 0x80000000`。
   - **硬件描述符与环（PRD / TD / QH / TX/RX Ring）**：用 `MmAllocateContiguousMemory` 分配并**仅经 `KSEG1`（`0xa0000000 | phys`）无缓存窗口**读写 + `sync` 屏障。
   - **经 `KSEG0` 访问的 DMA 数据缓冲区**：
     - DMA 写（内存 → 外设）前：对缓冲区范围执行 `cache 0x15`（L1 Hit WB-Inv D）+ `cache 0x17`（L2 Hit WB-Inv S）+ `sync`。
     - DMA 读（外设 → 内存）前/后：提交前先 WB-Inv（防止脏行回写覆盖 DMA 结果），硬件完成后再次 Invalidate 再读。
2. **DMA 硬件所有权隔离铁律（`RR03`）**：
   - **严禁**基于重试次数或超时计数强行调用 `MmFreeContiguousMemory` 释放可能仍在被硬件引用的 TD/QH/环！
   - 必须等待硬件明确确认（EHCI `IAA` 门铃、OHCI `FMNUMBER` SOF 帧推进、控制器停机 `HCHalted=1`）。硬件卡死未确认时必须转入 `QUARANTINED` 永久扣留内存，绝不释放导致 DMA 踩踏内核池。
3. **中断屏蔽前后的 Posted Write 回读刷写**：
   - 注册 ISR（`NdisMRegisterInterrupt` / `IoConnectInterrupt`）前，以及在 ISR 中屏蔽/应答硬件中断返回前，**必须回读同一 PCI 设备寄存器一次**刷清 Bonito/PCI Posted Write 队列，防止幽灵中断风暴。
4. **严禁导入 `KeSynchronizeExecution`（龙芯 2F BTB 勘误红线）**：
   - `KeSynchronizeExecution` 在 DIRQL 执行 `KSEG0 → KSEG2` 跨段间接 `jalr`，会触发龙芯 2F BTB 总线死锁。
   - 与 ISR 共享状态的临界区必须改用 **内联 `CP0 Status.IE` 保存/屏蔽/恢复**（`mfc0`/`mtc0` + 3 条 hazard nop），并保持临界区极短无阻塞。
5. **跨驱动共享外设互斥与热插拔句柄代数**：
   - 共用索引/数据端口的外设（如 EC `0x1fd00380`）必须经由常驻 `KSEG0` 自旋锁（`M0_DIAG->ec_lock_kseg0`）+ `CP0 Status.IE` 串行化。
   - 跨驱动导出的设备句柄必须编码非零枚举代数 `generation`，锁内二次核验（`RR05`）；可移动存储更换介质必须立即吊销旧 `media_gen` 原始租约（`RR07`）。
6. **MIPS PE 合规与事务性原子热升级**：
   - 所有 `.SYS`/`.DLL`/`.EXE` 必须具备合法 `.pdata`（MIPS 异常展开表）、多基址校验的 `.reloc` 与正确 PE32 校验和。
   - 替换在用驱动文件必须先写入同目录 `.new` + `FlushFileBuffers`，再 `MoveFileW(dst, .old)` → `MoveFileW(.new, dst)`，且在服务与注册表配置**全部成功后**再清理/延迟删除 `.old`；若中途失败，必须同时回滚文件（校验 `DeleteFileW` 返回值）与 SCM/注册表快照（全新安装调用 `DeleteService` 清除残留服务，覆盖安装恢复原配置）。
7. **高位内存（`>256 MiB`）滑窗驱动铁律**：
   - 面向高位物理内存（如 `YLRAMD.SYS`）的驱动严禁调用 `MmMapLockedPages`（NT 3.51 MIPS 存在系统 PTE/IRQL 风险），且 `.text` 严禁出现 64-bit `ld`/`sd` 或非对齐 `lwl`/`lwr`/`swl`/`swr` 指令；必须采用 `64 KiB` `MmMapIoSpace(..., FALSE)` 滑动窗口与事务性分块 I/O。
   - 启动自检必须采用**预映射 2 的幂地址线锚点（`A12..A31`）+ 分批细粒度全点对双反码探针**（先全批预映射再写测试字，逆序恢复原值后再解映射），确保 32/64 MiB 地址线折叠与空洞必检且零残留。

## 标准适配流程

1. **设计 DMA 与 MMIO 访存层**：
   按 [PCI DMA、缓存维护与 MMIO 边界规范](./references/dma-cache-mmio-rules.md) 实现地址转换、`KSEG1` 描述符环、`KSEG0` `0x15/0x17` 刷洗、Posted Write 回读与 `QUARANTINED` 隔离。
2. **设计中断同步、共享锁与生命周期**：
   按 [中断同步、BTB 勘误与句柄生命周期规范](./references/irq-sync-btb-rules.md) 实现内联 `CP0 Status.IE`、`M0_DIAG->ec_lock_kseg0` 与代数句柄。
3. **构建 MIPS PE 并通过门禁**：
   按 [MIPS PE 工具链、热升级与验证规范](./references/pe-toolchain-and-testing.md) 编译后，对每个驱动运行静态门禁：
   ```bash
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   ```
   （纯 PIO 驱动可省略 `--dma`，无内联 `CP0 Status.IE` 序列化的驱动可省略 `--dirql`。）
4. **宿主单测 + QEMU 冒烟**：
   用宿主 Clang 封装真实驱动 C 源码验证 DMA 卡死隔离、寄存器写序与故障回滚，再上 QEMU/真机验证。
