---
name: loongson2f-nt4-boot-kernel
description: >-
  用于将 Windows NT Workstation 4.0 (MIPS, Build 1381.1) 的 ARC 引导固件、
  PMON2000 交接、UP/MP 内核与 HAL 内存态热补丁、KSEG2/WIN32K 死区隔离、
  龙芯 2F L1/L2 VIPT 同色感知缓存/TLB 一致性状态机及常驻硬件看门狗适配到其他
  龙芯 2F 机型（如福珑 2F、逸珑 8101B、灵龙、Gdium 等）。在编写或修改龙芯 2F
  上的 NT 4.0 引导器、HAL、TLB 装填路径、缓存刷洗例程或看门狗时激活本技能。
---

# 龙芯 2F Windows NT 4.0 内核与引导程序适配指南

本技能专门针对 **Windows NT Workstation 4.0 MIPS（Build 1381.1，单核 `NTOSKRNL.EXE` 与安装期多核 `NTKRNLMP.EXE`）** 在龙芯 2F 硬件上的引导与内核桥接，重点规范 **VIPT L1/L2 缓存一致性** 与 **虚拟/物理访存边界隔离**。

## 必须遵守的硬性红线（严禁违反）

1. **物理地址边界前置硬裁决（TLB 装填第一优先级）**：
   在每一条 TLB 装填 / `tlbwi` / `tlbwr` 路径中，**必须在缓存模式和页色判断之前**优先裁决物理地址边界：
   - `PA >= 0x10000000`（`PFN >= 0x10000`：MMIO、PCI 配置/IO/MEM 窗口、显存、北桥/南桥/EC）→ **无条件强制 `CCA=2`（Uncached）并直接返回**，严禁写入 `m3_pfn_uncached` 位图或触发缓存刷洗。
   - 固件与内核共享交接/诊断页（如 `0x002ff000`，`PFN 0x02ff`）→ **无条件强制 `CCA=2` 并直接返回**；同一缓存行乃至相邻子区间内严禁混用 `KSEG0 (CCA=3)` 与 `KSEG1 (CCA=2)` 访问。
2. **`KSEG2` 死区隔离与 `WIN32K.SYS` 系统视图重定向（NT 4.0 专有生死线）**：
   - 龙芯 2F 在 `KSEG2` 高地址（`0xFC000000..0xFFFFFFFF`）或 `0xDC000000..0xDFBFFFFF` 发生推测取指/ITLB Miss 时，`(VA & 0x1FFFFFFF)` 会落入 Bonito64 的 `0x1C000000..0x1FBFFFFF` Local-IO 物理死区，直接锁死 CPU BIU。
   - **必须同时实施两项隔离**：
     1. 修补 `MmLoadSystemImage` 系统视图分支（`NT4_UP_SYSLOAD_VIEW_BR_RVA`），禁止将内核态 `WIN32K.SYS` 装载到默认的 `0xDE000000`（`0xDE000000 & 0x1FFFFFFF = 0x1E000000` 死区！），改走 `SystemPteSpace` 重定位加载；
     2. 在 `IoInitSystem` 前调用 `MiReserveSystemPtes` 永久抽干并扣留 `VA >= 0xFB800000`（留出 `8 MiB` 安全隔离带）的全部高位系统 PTE，迫使 `WIN32K.SYS` 与所有 `.SYS` 驱动落在 `0xF6C00000..0xFB7FFFFF` 安全窗口。
3. **VIPT L1 同色感知 + 关闭 NT 4.0 单页 `KSEG0` 绕行捷径**：
   - 龙芯 2F 具有 `64 KiB` 4 路 VIPT L1（每路 `16 KiB`）与 `4 KiB` 页大小（`VA[13:12]` 形成 4 种页色）。合法 RAM 页一旦出现异色映射 **或** 显式 `CCA != 3` 请求（如 `MmMapIoSpace(..., FALSE)`），必须置位 `m3_pfn_uncached[PFN] = 1`，在首次 `0 → 1` 升级时刷清 L1-D 四色 + L1-I + `KSEG0` L1/L2 并扫描全部 64 个 JTLB 槽原地降级活动 `CCA=3` 半页。
   - **NT 4.0 专有陷阱**：必须修补 `MmMapLockedPages` 与 `MiMapPageInHyperSpace` 的单页 `KSEG0` 直映优化分支，强制其走受管 TLB PTE；并在 `MiAllocatePoolPages` 单页 `KSEG0` 池分配入口挂接 `nt4_pool_kseg0_reclaim_*` 清理已解除映射页的过期无缓存位并刷清 `KSEG0` L1/L2，杜绝 `CCA=3`（`KSEG0`）与 `CCA=2`（TLB）跨缓存属性撕裂。
4. **受限位图回收与全刷顺序铁律**：
   - `HalFlushDcachePage(ColorVa, PageFrame, Length)` 必须严格从 `$a1` 取 `PageFrame`，且**严禁清除 `m3_pfn_uncached`**。
   - 仅允许 `HalChangeColorPage`、`HalZeroPage` 及池单页分配前回收钩子在扫描全部 64 个 JTLB 槽确认**零 `V=1` 活动映射**后清零位图。
   - `HalSweepDcache` 必须**先全刷 `64 KiB` L1-D（`cache 0x01`），后全刷 `512 KiB` L2（`cache 0x03`）**，并接管 HAL 全部 9 个缓存导出。
5. **`0x00000000` 禁令、`CP0 $22` 保位与全指纹只读预检**：
   - 编译强制 `-Wa,-mfix-loongson2f-nop,-mfix-loongson2f-jump`，ELF 可执行段强制 **0 个 `0x00000000` 字**。
   - 每一处 `mtc0 $rt, $22`（Diagnostic）写入必须保留 **`RAS_DISABLE (bit 0) | BTB_CLEAR (bit 1)`（低两位恒为 `0x3`）**。
   - 对已加载内核仅在 `.pdata` 函数体范围内将 `jalr $ra, $rs; 0` 导向 `KSEG0` 清 BTB 蹦床；打任何内核/HAL 热补丁前必须执行完整指令指纹只读预检（包括全部 HAL 补丁双字指纹），任一字失配必须**零字节写入中止**。

## 标准适配流程

1. **梳理目标机型硬件拓扑与 NT 4.0 引导参数**：
   按 [板级移植检查清单](./references/board-bringup-checklist.md) 适配 PMON2000 交接、Bonito/南桥 PCI 配置空间、双中断路由（`IP6` + `IP2`）、NT 4.0 64 位 `KTRAP_FRAME` 看门狗偏移与软关机电路。
2. **落实虚拟/物理访存边界与龙芯 2F 勘误防线**：
   按 [访存边界与龙芯 2F 勘误规范](./references/memory-boundaries-errata.md) 部署 `KSEG2` 死区抽干、`WIN32K.SYS` 视图改道、`CP0 $22` 保位、`.pdata` `jalr` 蹦床与全指纹只读预检。
3. **实现 NT 4.0 同色缓存与 TLB 一致性状态机**：
   按 [VIPT L1/L2 缓存与 TLB 一致性规范](./references/cache-tlb-coherency.md) 接管 UP/MP `KiTbMiss`/`tlbwi`/`tlbwr`、单页 `KSEG0` 绕行修补、池页回收与 HAL 9 项缓存导出。
4. **引导期安全注入内核态显示驱动**：
   NT 4.0 将 GDI 移入内核 `WIN32K.SYS`。在 Phase-1 I/O 初始化阶段先写临时文件 `.TMP` 并核验完整字节数后原子重命名为显示 DLL（写盘异常时仅允许切回 `VgaSave` 等安全设备映射，**严禁将 SM712/32-bit PCI 显存回退绑定到原版无影子缓冲的 `framebuf.dll`**）。
5. **执行强制静态门禁与双模式验证**：
   - 运行引导器 ELF 静态门禁脚本：
     ```bash
     python3 docs/skill/loongson2f-nt4-boot-kernel/scripts/audit_elf_2f.py release/nt4/Yeeloong8089B-NT4/NT48089B.ELF
     ```
   - 在 QEMU 或真机完成三项验证：突变 `HAL.DLL` 预检零写入拦截、Mode 2 文本安装（`SETUPLDR` → `NTKRNLMP.EXE`）与 Mode 1 桌面启动（`OSLOADER.EXE` → `NTOSKRNL.EXE`，同色装填率高、`0` 卡死/蓝屏/中断风暴）。
