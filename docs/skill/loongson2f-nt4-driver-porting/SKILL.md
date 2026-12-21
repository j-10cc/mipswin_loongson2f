---
name: loongson2f-nt4-driver-porting
description: >-
  用于为龙芯 2F 机器（Bonito64 + CS5536 / VIA / SM502 等芯片组）上的
  Windows NT Workstation 4.0 (MIPS, Build 1381.1) 开发、移植和验证内核驱动（.SYS）、
  WIN32K 内核态显示驱动（.DLL）、全双工 MME 音频驱动、原生 Win32 4.0 图形工具、
  全系统简体中文 NLS/字体安装器及原生输入法（YLIME）。
  在编写或修改显卡、有线/无线网卡（NDIS 4.0）、声卡、电源/EC、USB 栈、安装器、控制中心或输入法时激活本技能。
---

# 龙芯 2F Windows NT 4.0 驱动程序适配指南

本技能专门针对 **Windows NT Workstation 4.0 MIPS（Build 1381.1）** 在龙芯 2F 平台上的驱动与系统工具开发，重点规范 **PCI 外设 MMIO/显存访存宽度边界**、**PCI DMA 缓存一致性与硬件所有权隔离** 及 **NT 4.0 专有内核子系统契约**。

## 必须遵守的硬性红线（严禁违反）

1. **PCI 外设 MMIO / 显存对齐边界与内核态 GDI 影子表面铁律**：
   - **严禁 64 位与非对齐指令**：驱动与工具的所有 `.pdata` 函数体内严禁出现任何 64 位访存（`ld`/`sd`/`ldc1`/`sdc1`）及非对齐访存（`lwl`/`lwr`/`swl`/`swr`/`ldl`/`ldr`/`sdl`/`sdr`）指令。
   - **NT 4.0 `WIN32K.SYS` 显存隔离**：NT 4.0 将 GDI 移入内核 `WIN32K.SYS`，其内部位图与光标例程直接发出 64 位/非对齐指令，若直打 32 位 PCI 显存会直接锁死 Bonito64 总线。显示驱动必须通过 `EngAllocMem` 在**可缓存系统内存（`CCA=3`）**分配影子位图承接全部 GDI 读改写，仅在脏矩形（Dirty Rect）刷新时以**严格 32-bit 对齐 `sw` 突发写**单向刷入物理显存。
   - **Posted Write 回读刷清**：注册 ISR 前及退出 ISR 前，每次屏蔽或清除 PCI 外设中断寄存器后，**必须回读同一设备寄存器一次 + `sync`** 排空北桥写缓冲。
2. **PCI DMA 物理窗口与 `KSEG1` / `KSEG0` 双层缓存维护铁律**：
   - `MmAllocateContiguousMemory` 最高物理地址必须锁在 `< 256 MiB`（`0x0FFFFFFF`），写入 PCI DMA 寄存器前转换总线地址（Bonito64 下 `phys | 0x80000000`）。
   - **硬件描述符与环（PRD / QH / qTD / ED / TD / TX-RX 环）**：**仅允许经 `KSEG1`（`0xA0000000 | phys`）无缓存访问**，置激活位前执行 `sync`。
   - **经 `KSEG0` 访问的 DMA 数据缓冲区**：DMA 发送前执行 `cache 0x15`（L1 Hit WB-Inv）+ `cache 0x17`（L2 Hit WB-Inv）+ `sync`；DMA 接收必须执行 **“提交前先 WB-Inv（防旧脏缓存行回写覆盖 DMA 接收数据）+ 完成后再 Inv”** 双端维护。
3. **DMA 硬件所有权隔离铁律（覆盖异步、周期与同步槽位）**：
   - **硬件未明确证明停止引用前，绝不允许调用 `MmFreeContiguousMemory` 释放，亦绝不允许复用覆写静态同步槽的描述符或 Bounce 区！**
   - EHCI 异步 QH 摘链必须按发出门铃时的**目标代次 `iaa_target_gen`** 匹配 `USBSTS.IAA` 后回收；
   - OHCI 无论周期中断 ED 还是同步控制/批量 ED，置 `SKIP`/关调度表后必须确认 `HcFmNumber` 跨过下一帧（或控制器脱离 `OPERATIONAL`）后方可清 `CurrentED` 并复用或释放；
   - 卸载或切换模式时若控制器停机超时（EHCI `HCHalted != 1`，OHCI `HCFS == OPERATIONAL`），必须**永久扣留（Pin/Quarantine）该 DMA 内存并禁用对应槽位**。
4. **禁用 `KeSynchronizeExecution`、内联 `CP0 Status.IE` 与 `CP0 $22` 保位**：
   - 严禁导入 `KeSynchronizeExecution`（会在 DIRQL 触发 `KSEG0 → KSEG2` 间接跳转 BTB 死锁），改用极短无阻塞的内联 `CP0 Status.IE` 保存/屏蔽/恢复。
   - 跨驱动共享外设（如 KB3310B EC `0x1fd00380`）必须使用与 `KSEG1` 遥测区**物理缓存行完全分离**的 `KSEG0` 自旋锁串行化。
   - 代码中任何 `mtc0 $rt, $22` 必须保留 `RAS_DISABLE | BTB_CLEAR`（`(imm & 0x3) == 0x3`）。
5. **NT 4.0 专有子系统契约与可移动介质边界**：
   - **NDIS 4.0 偏移**：`NDIS_MINIPORT_BLOCK` 中 `EthDB` 偏移在 NT 4.0 MIPS 为 **`+0xD8`**；WPA2 EAPOL 发送成功确认后才允许提交重放计数器与新密钥。
   - **USB HID 与存储**：鼠标滚轮上报原生 `MOUSE_WHEEL (0x0400)`；`U:`/`V:` 由用户态 `USBMON.EXE` 监听 IOCTL 动态绑定并广播 `WM_DEVICECHANGE`；换卡 `UNIT ATTENTION` 立即吊销 `media_id` 终止重试；安全弹出须探测 SCSI `MODE SENSE` `WCE` 并在脏写刷盘失败或存在在途写事务时拒绝弹出。
6. **MIPS PE 合规、栈预提交、生产纯净度与可恢复热升级**：
   - 所有 PE 必须具备合法 `.pdata`、`.reloc` 与 PE32 校验和；无 `_chkstk` 探针的大栈帧程序必须在 PE Optional Header 预提交足够 `SizeOfStackCommit`；NT 4.0 图形工具须设置 `SubsystemVersion = 4.0` 以启用 Explorer 3D 控件样式。
   - 生产构建严禁残留任何测试故障注入 IOCTL 或令牌；在用驱动热升级必须采用 `.new` 校验暂存 → 原文件改名 `.old` → 新文件落盘 + `FlushFileBuffers` + 异常自动恢复协议。
7. **简体中文 NLS 三阶段事务安全、可移动介质路径绑定与原生 IME 焦点铁律**：
   - **NLS 结构校验与三阶段回滚（防 `STOP 0x74`）**：切换 `ACP`/`OEMCP`/`Language\Default` 前必须校验磁盘 `.NLS` 文件的 `CPTABLEINFO` 头与 DBCS 子表偏移边界；无论安装中途自动回滚还是 `/restore-zh` 恢复，均须严格按“先恢复并回读核验活动指针 → 确认无活动指针引用后再删除 `936`/`10008`/`0804`/字库映射 → `RegFlushKey` 落盘后再消费备份标记”三阶段执行，回滚失败时必须保留备份标记供后续重试。
   - **可移动介质浏览快照强绑定**：双栏工具（`YLPANEL`）的 FAT32/FAT16 拷入与写出均须绑定 `(media_id, dir_clus, dir_path)`，在首次调用与覆盖确认两次操作中自卷根逐级重解析每段 `ATTR_DIRECTORY (0x10)` 并核验源目录项；本地拷入必须使用 `CREATE_NEW` 唯一同目录临时文件 + `FlushFileBuffers` 原子替换。
   - **NT 4.0 非激活弹出窗与输入法焦点隔离**：NT 4.0 `win32k` 点击跨进程 `WS_POPUP` 时即便 `WM_MOUSEACTIVATE` 返回 `MA_NOACTIVATE` 仍会将 `gpqForeground` 切给弹出窗进程导致编辑器标题栏变灰失焦；原生输入法（`YLIME`）必须通过全局 `WH_CBT` + 焦点巡检将组合态绑定到 `(comp_top_hwnd, comp_hwnd, comp_tid)`，隐藏弹出窗统一使用 `SetWindowPos(..., SWP_HIDEWINDOW | SWP_NOACTIVATE)`，鼠标选词/翻页前先拦截过期点击（绝不误写且不拉起后台旧窗），正常点击则在 `SendMessageTimeoutW(SMTO_ABORTIFHUNG)` + `AttachThreadInput` 保护下同步调用 `SetForegroundWindow` 并核验 `GetFocus()` 返还焦点。

## 标准适配流程

1. **实现 DMA、缓存刷洗与 MMIO/显存访存层**：
   按 [PCI DMA、缓存维护与 MMIO/显存边界规范](./references/dma-cache-mmio-rules.md) 编写物理/总线地址转换、`KSEG1` 描述符环、`KSEG0` 双端刷洗、DMA 所有权隔离与 GDI 影子帧缓冲。
2. **实现中断同步、NT 4.0 子系统对接与介质状态机**：
   按 [中断同步、共享锁与 NT 4.0 子系统边界规范](./references/irq-sync-btb-rules.md) 编写内联 `CP0 Status.IE`、物理隔离自旋锁、NDIS 4.0 / 全双工 MME / USB 句柄代次与安全弹出状态机。
3. **编译 MIPS PE 并执行静态门禁**：
   按 [MIPS PE 工具链、可恢复热升级与验证规范](./references/pe-toolchain-and-testing.md) 构建后，运行静态门禁脚本（支持单文件或整包扫描 `YLSETUP.EXE` 内嵌载荷）：
   ```bash
   python3 docs/skill/loongson2f-nt4-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   python3 docs/skill/loongson2f-nt4-driver-porting/scripts/audit_pe_driver.py --ylpk release/nt4/Yeeloong8089B-NT4/YLSETUP.EXE
   ```
4. **单轮增量故障注入验证**：
   通过 `-DNT4_TEST_INJECT` 隔离构建在单次 QEMU 8089B 会话中验证 DMA 停机超时扣留、换卡零误写、EAPOL 失败重传与安装器断电恢复，最后重跑正式构建通过生产纯净度门禁。
