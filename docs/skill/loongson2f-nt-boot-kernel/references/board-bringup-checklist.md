# 新龙芯 2F 机型板级移植检查清单

将 `NT8089B.ELF` 移植到其他龙芯 2F 机型（如福珑 2F、逸珑 8101B、灵龙、Gdium 等）时，按本清单逐项核对：

## 1. PMON2000 交接与内存布局
- [ ] 核实 PMON 入口参数（`$a0=argc`、`$a1=argv`、`$a2=envp`、`$a3=callvec`）及 `memsize`（完整启用低 `256 MiB`）与 `highmemsize` 解析。
- [ ] 读取实机 `CPU_WIN0..WIN3`（`0x3FF00000..0x3FF00058`，须用 `.set gp=64` 单条 `ld`/`sd`）核实低端 DDR、PCI 与高位内存（`0x90000000+`）映射，确认 `CPU_WIN3` 按需配置通过 §2.1.6 全解码区间零重叠校验并写入 `M0_DIAG->highmem_*`。
- [ ] 确认低端常驻保留区（默认 `0x80200000 - 0x802FFFFF`）与该机型 PMON 常驻区及 `SETUPLDR`（`0x80600000`）无冲突。
- [ ] 确认 `M0_DIAG` 物理共享页（`0x002ff000`）已保留且恒定映射为 `CCA=2`。
- [ ] 确认 Mode 2 Setup 仅在选定安装模式后严格评估 `SystemPartition`（单分区直装 `partition(1)`；多分区必须校验唯一合法 `NTDEST.TAG`，绝不参考 `OSLOADER.EXE`）。

## 2. 北桥（Bonito64）与南桥 PCI 拓扑
- [ ] 通过 PMON `pcicfg` 或 Linux `lspci -nnvv` 采集 Bus 0 全部设备的 `(dev, fn)`、Vendor/Device ID 与 BAR：
  - 显示控制器（如逸珑 SM712 `00:08.0`、福珑 2F SiS315E 等）
  - 有线网卡（如 RTL8139 / RTL8111）
  - 南桥芯片（`CS5536` `00:0e.0` 或 `VIA VT82C686B`）
  - IDE/SATA 控制器（传统 `0x1F0/0x3F6` 端口 vs PCI 原生 BAR）
  - USB OHCI / EHCI 控制器（如 `NEC uPD720102`、`CS5536 00:0e.4/5` 等）
- [ ] 若南桥存在虚拟/隐藏 PCI 配置头（如 CS5536 VSA2 `00:0e.4/5`），在 ARC 初始化阶段读取其 64 字节配置头存入 `M0_DIAG`，避免干扰 NT 原生 PCI 探测，专供 USB 驱动消费。

## 3. 双中断控制器路由（`IP6` + `IP2`）
- [ ] 逐一核实每个板载外设的 Bonito64 IRQ 线（`IP6`）或南桥 8259 PIC IRQ 线（`IP2`）。
- [ ] 在初始化阶段一次性设定 `BONITO_INTPOL`（PCI 低电平有效），**运行时严禁翻转**。
- [ ] 对共享电平触发的 8259 IRQ（如 CS5536 AC'97/USB 共享 `IRQ 9`/`IRQ 11`），显式置位 `ELCR2`（`0x4d1`）对应电平触发位。
- [ ] 中断风暴保护阈值保持保守（仅当 `< 40 µs` 紧循环且被抢占 `EPC` 连续 `>= 16384` 次未推进时才屏蔽）。

## 4. 软关机、EC 与控制台显存
- [ ] 适配新机型的 `HalReturnToFirmware` 软关机断电序列（如逸珑 8089B 拉低龙芯 2F GPIO0，福珑 2F 操作南桥 ACPI `PM1_CNT`）。
- [ ] 若存在共享 EC（如 KB3310B），在 `KSEG0` 分配常驻自旋锁并通过 `M0_DIAG->ec_lock_kseg0` 发布。
- [ ] 配置新机型的帧缓冲参数（宽、高、行跨度、位深、显存物理基址），供 ARC 文本控制台与 `IP7` 看门狗横幅使用。

## 5. 常驻看门狗与双模式验收
- [ ] 挂接 `CP0 IP7`（`CLOCK2_LEVEL = 28`）与 `KeBugCheckEx`；从 `KTRAP_FRAME + 0x114` 读取真实被抢占 `OldIrql` 并排除 `KiIdleLoop` 区间。
- [ ] 依次通过 `audit_elf_2f.py` → MIPS III 缓存/TLB 机器码单测 → Mode 1 桌面与 Mode 2 安装启动实测。
