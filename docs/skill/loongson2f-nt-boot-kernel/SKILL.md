---
name: loongson2f-nt-boot-kernel
description: >-
  用于将 Windows NT (MIPS) 的 ARC 引导固件、PMON2000 交接、HAL 内存态热补丁、
  双中断路由、龙芯 2F L1/L2 VIPT 同色感知缓存/TLB 一致性状态机及常驻硬件看门狗
  适配到其他龙芯 2F 机型（如福珑 2F、逸珑 8101B、灵龙、Gdium 等）。在编写或修改
  龙芯 2F 引导器、HAL、TLB 装填路径、缓存刷洗例程或看门狗时激活本技能。
---

# 龙芯 2F Windows NT 内核与引导程序适配指南

本技能沉淀了在龙芯 2F 硬件上运行**原版未修改 Windows NT MIPS 内核**所必须遵守的缓存一致性、访存物理边界、处理器勘误规避与板级移植硬性红线。

## 必须遵守的硬性红线（严禁违反）

1. **物理地址边界前置硬裁决**：
   在每一条 TLB 装填 / `tlbwi` / `tlbwr` 路径中，**必须在缓存模式和页色分支之前**优先判断物理边界：
   - `PA >= 0x10000000`（MMIO、PCI 配置/IO/MEM 窗口、显存）→ **无条件强制 `CCA=2`（Uncached）**，严禁写入 PFN 无缓存位图或触发缓存刷洗。
   - 固件与内核共享的常驻诊断/交接页（如 `0x002ff000`）→ **无条件强制 `CCA=2`**，仅经 `KSEG1` 访问。
2. **VIPT L1 同色感知 + 显式无缓存统一升级**：
   龙芯 2F 拥有 `64 KiB` 4 路 VIPT L1（每路 `16 KiB`），而 NT 页大小为 `4 KiB`（`VA[13:12]` vs `PA[13:12]` 形成 4 种页色）。任何合法 RAM PFN（`PA < 256 MiB` 且非共享诊断页）只要出现异色映射 **或** 显式 `CCA != 3` 请求（如 `MmMapIoSpace(..., FALSE)`），都必须置位 `pfn_uncached[PFN] = 1`；在首次 `0 → 1` 升级时刷清 L1 四色 + L1-I + KSEG0 L1/L2，并扫描全部 64 个 JTLB 槽位（含兄弟页 `EntryLo0`/`EntryLo1`）将活动 `CCA=3` 映射原地降级为 `CCA=2`。
3. **仅允许在安全路径回收无缓存位图**：
   - `HalFlushDcachePage(ColorVa, PageFrame, Length)` 必须严格从 `$a1` 取 `PageFrame`、`$a2` 取 `Length`，且**绝不能清除 `pfn_uncached`**。
   - 仅允许 `HalChangeColorPage` / `HalZeroPage` 在扫描全部 64 个 JTLB 槽确认**零残留有效 (`V=1`) 映射**后清除 `pfn_uncached[PFN]`。
   - 必须同时兼容 NT 传入的**移位页色 `((color & 7) << 12)`** 与原始 `0..3`；干净同色页清零必须走 `KSEG0` 快路径。
4. **全刷缓存顺序铁律**：
   全刷数据缓存必须**先刷 `64 KiB` L1-D（`cache 0x01`），后刷 `512 KiB` L2（`cache 0x03`）**，并完整接管 HAL 全部 9 个缓存导出函数。
5. **龙芯 2F 勘误与只读预检**：
   - 编译强制 `-Wa,-mfix-loongson2f-nop`（引导器加 `-mfix-loongson2f-jump`），并强制所有可执行 ELF 段 **0 个 `0x00000000` 机器字**。
   - TLB 降级蹦床全程保持 `CP0 Status.IE = 0`，并完整保存/恢复 **64 位通用寄存器**。
   - 写入内核/HAL 内存态热补丁前必须先完成**只读预检**（核验 PE 校验和及全部补丁位点原指令），不匹配直接零写入拒绝。
   - 北桥 PCI 中断极性（`BONITO_INTPOL`）仅在初始化阶段配置一次，运行时严禁动态翻转。

## 标准适配流程

1. **采集新机型板级差异**：
   按 [板级移植检查清单](./references/board-bringup-checklist.md) 记录 PMON2000 交接参数、内存布局、北桥/南桥 PCI 拓扑、双中断路由（`IP6` / `IP2`）、显示控制台与软关机时序。
2. **落实访存边界与 2F 勘误防线**：
   按 [访存边界与龙芯 2F 勘误规范](./references/memory-boundaries-errata.md) 划分 `KSEG0/1/2` 保留区、物理边界与只读预检。
3. **实现缓存与 TLB 一致性状态机**：
   按 [VIPT L1/L2 缓存与 TLB 一致性规范](./references/cache-tlb-coherency.md) 接管 `KiTbMiss`/`tlbwi`/`tlbwr` 与全部 9 个 HAL 缓存导出。
4. **部署常驻 `IP7` 硬件看门狗**：
   挂接 `CP0 Count/Compare`（`IP7`，`IRQL 28`）与 `KeBugCheckEx` 钩子至固定 `KSEG1` 诊断页，排除正常 `KiIdleLoop` `IRQL 2`。
5. **执行强制验证门禁**：
   - 运行 ELF 静态门禁脚本：
     ```bash
     python3 docs/skill/loongson2f-nt-boot-kernel/scripts/audit_elf_2f.py <NT8089B.ELF路径>
     ```
   - 运行 MIPS III 机器码单测：覆盖 MMIO/诊断页 `CCA=2` 旁路、`CCA=3 → 显式 CCA=2` 降级、`HalFlushDcachePage(Length=4096)` 不回收、活动 JTLB 阻止回收、移位页色与突变 HAL 只读预检拒绝。
   - 在 QEMU 或真机验证双模式启动（Mode 1 桌面同色装填率 `>= 95%`、`0` 卡死/蓝屏/风暴；Mode 2 文本安装正常）。
