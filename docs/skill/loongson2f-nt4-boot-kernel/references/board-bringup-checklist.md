# 龙芯 2F 新机型 Windows NT 4.0 板级移植检查清单

在将本项目（逸珑 8089B 基线）移植到其他龙芯 2F 主板（如福珑 2F 迷你主机、逸珑 8101B、灵龙 2F、Gdium Liberty 1000 等）时，按以下清单逐项核对板级差异：

## 1. PMON2000 固件交接与内存布局
- [ ] **入口参数与栈切换**：在 `pmon-native-start.S` 保存 PMON 传入的 `argc`/`argv`/`envp`，解析 `memsize` / `highmemsize`，切换到常驻 `KSEG0` 自有栈，并在启动早期立即设置 `CP0 $22 = 7`（`ITLB_CLEAR | BTB_CLEAR | RAS_DISABLE`）。
- [ ] **ARC 内存描述符表**：将常驻固件区（如 `0x00200000..0x002FEFFF`）与共享诊断交接页（`0x002FF000`，`PFN 0x02ff`）标记为 `MemoryFirmwarePermanent`，低 `256 MiB` 其余可用物理内存按 NT 4.0 `OSLOADER.EXE` / `SETUPLDR` 预期上报。
- [ ] **双引导加载器兼容**：
  - Mode 1（桌面及图形安装阶段）：加载 `\OS\WINNT40\OSLOADER.EXE` → 引导单核 `NTOSKRNL.EXE`（`jalr $t2`）；
  - Mode 2（蓝底文本安装阶段）：加载 `\MIPS\SETUPLDR` 或 `\SETNT4\SETUPLDR` → 引导多核 `NTKRNLMP.EXE`（`jalr $t4`）。

## 2. 北桥与南桥 PCI 配置空间及 IDE 引导桥
- [ ] **北桥 PCI 配置读写**：确认北桥型号（Bonito64 或兼容 FPGA 北桥），核对 `BONITO_PCIMAP_CFG`（`0x1fe00010`）Type-0 IDSEL 位映射与 Type-1 总线穿透规则，实现 `HalGetBusData` / `HalSetBusData`。
- [ ] **南桥隐藏设备与兼容寄存器**：
  - AMD CS5536 机型（逸珑 8089B/8101B、福珑 2F）：核对 MSR 虚拟化的 PCI 配置头（如 `00:0e.2` IDE、`00:0e.3` AC'97、`00:0e.4/5` OHCI/EHCI），将 PMON 已分配的 USB BAR/IRQ 缓存在 `0xA02FF000` 交接页；
  - VIA VT82C686B / SM502 机型（如灵龙 / Gdium）：替换为对应南桥 IDE/USB 设备号与 I/O 基址。
- [ ] **原生 IDE 扇区读与 `ATDISK.SYS` 对接**：确认主引导盘连接的控制器端口（传统 `0x1F0/0x3F6` 或 PCI 原生 BAR），确保 ARC 只读 FAT16 驱动与 NT 4.0 内置 `ATDISK.SYS` 均可正常寻址。

## 3. 双中断控制器路由（`IP6` + `IP2`）
- [ ] **8259A 传统中断（通常挂 `CP0 IP2`）**：核对南桥 8259A 主从片端口（`0x20/0xA0`）及边沿/电平控制寄存器（`ELCR` `0x4D0/0x4D1`），对共享 PCI 中断线显式配置为电平触发，并在分发末尾正确发送主从片 EOI。
- [ ] **北桥直连 PCI 中断（通常挂 `CP0 IP6`）**：核对 `BONITO_INTISR` / `BONITO_INTEN` / `BONITO_INTPOL` 位号与槽位（网卡、USB、显卡等）的对应表。**`BONITO_INTPOL` 仅在初始化阶段设置一次，运行时严禁动态翻转极性**。
- [ ] **虚假 `IP3` 屏蔽与风暴保护**：在 `KPCR->IrqlMask` 构建完成后屏蔽未使用的 `IP3`；中断风暴保护仅在被抢占 `EPC` 连续上万次未推进且间隔极短时才屏蔽故障源，避免误伤高吞吐 USB/网络传输。

## 4. NT 4.0 内核态显示（`WIN32K.SYS`）与早期控制台
- [ ] **早期帧缓冲控制台**：记录目标机型显卡（SM712、SIS315E、SM502 等）由 PMON 初始化的分辨率、色深、行字节跨度与物理显存基址，在 ARC 硬件配置树（`DisplayController` 节点）中如实声明资源范围。
- [ ] **Phase-1 显示 DLL 原子部署与安全回退（`NT4-F08`）**：
  - 探测磁盘现有显示 DLL 时区分“不存在/截断损坏”与“已安装有效版本”；
  - 需要部署时先写 `.TMP`、校验写入字节数完整后再原子重命名，对已有正常文件保持零写入；
  - 若磁盘满或写盘失败，仅允许在存在第二显示映射（如 `VgaSave`）时切换 `Video0` 映射，**严禁将 32-bit PCI 显存设备回退绑定至微软原版直写显存的 `framebuf.dll`**。

## 5. NT 4.0 64 位 `KTRAP_FRAME` 看门狗与软关机
- [ ] **NT 4.0 专用 `KTRAP_FRAME` 偏移**：注意 NT 4.0 MIPS 将陷阱帧扩展为 64 位寄存器槽位（与 NT 3.51 完全不同！Build 1381.1 中 `OldIrql = +0x24C`、`FIR = +0x1F4`、`PSR = +0x1F8`、`RA = +0x1D8`、`SP = +0x1C8`）。`IP7`（`IRQL 28`）看门狗采样被抢占 IRQL 时必须使用 `+0x24C`，并排除 `KiIdleLoop` 代码区间。
- [ ] **软关机与复位**：在 `HalReturnToFirmware` 中实现目标机型的断电/重启控制（如逸珑 8089B 拉低 GPIO0 / 操作 KB3310B EC，福珑 2F 写 CS5536 ACPI `PM1_CNT`）。
