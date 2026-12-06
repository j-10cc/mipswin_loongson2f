# 龙芯 2F 访存地址边界、KSEG2 死区隔离与处理器勘误规范（NT 4.0）

## 1. MIPS32 / 龙芯 2F 虚拟与物理地址空间硬边界

| 地址段 | 虚拟地址范围 | 物理映射方式 | 缓存与总线行为 | NT 4.0 允许用途与红线 |
|---|---|---|---|---|
| `KUSEG` | `0x00000000 - 0x7FFFFFFF` | JTLB 映射 | 受 `m3_tlb_*` 同色状态机管控 | 用户态进程（Explorer、Win32 子系统、应用） |
| `KSEG0` | `0x80000000 - 0x9FFFFFFF` | 直映 `VA - 0x80000000` | 固定 `CP0 Config.K0`（`3` = WB） | ARC 常驻层、`NTOSKRNL`/`HAL`、常驻蹦床、`ec_lock_kseg0`、干净同色页清零 |
| `KSEG1` | `0xA0000000 - 0xBFFFFFFF` | 直映 `VA - 0xA0000000` | 硬件强制 `Uncached` | MMIO、Bonito64/CS5536/EC、`0xA02FF000` 诊断交接页、DMA 描述符环 |
| `KSEG2` | `0xC0000000 - 0xFFFFFFFF` | JTLB 映射 | 受 `m3_tlb_*` 管控；**存在物理死区别名风险** | `WIN32K.SYS`、动态 `.SYS` 驱动、分页/非分页池、系统 PTE |

### 1.1 龙芯 2F + Bonito64 物理地址分区与死区边界

- **`0x00000000 - 0x0FFFFFFF`（低端 `256 MiB` 系统 RAM）**：
  - `0x00200000 - 0x002FEFFF`：常驻引导器代码、ARC `SPB`、HAL/TLB/BTB 蹦床与 `KSEG0` 共享自旋锁。必须在 ARC 内存描述符中标为 `MemoryFirmwarePermanent`，防止 NT 4.0 内存管理器回收。
  - `0x002FF000 - 0x002FFFFF`（`PFN 0x02ff`）：固件与内核/驱动共享的常驻诊断与板级交接页。**严禁同页内混用缓存属性或区间重叠**：例如无缓存遥测区（经 `0xA02FF000` 访问）必须与任何 `KSEG0` 自旋锁（如 `[0x800..0x83F)` 独立 `64 B` 对齐缓存行，或独立常驻 `.bss`）在物理偏移和缓存行上严格分离，杜绝脏缓存行回写冲刷 `KSEG1` 状态字。
  - `0x00300000+`：`OSLOADER.EXE` / `SETUPLDR` 及 `NTOSKRNL.EXE` / `NTKRNLMP.EXE` / `HAL.DLL`。
- **`0x10000000 - 0x1BFFFFFF`（Bonito64 安全 PCI Memory 窗口）**：
  - 映射显卡帧缓冲（如 SM712 `0x14000000`）与 PCI 设备 MMIO BAR；所有 `PA >= 0x10000000` 在 TLB 中无条件强制 `CCA = 2`。
- **`0x1C000000 - 0x1FBFFFFF`（Bonito64 Local-IO 物理死区 — 极度危险！）**：
  - 在龙芯 2F + Bonito64 主板上，该物理区间除启动 ROM（`0x1FC00000+`）与 PCI IO/配置口（`0x1FD00000+`）外无从设备应答。一旦 CPU 取指或推测预取落入该窗口，BIU 总线将永久挂死且不触发异常！

---

## 2. NT 4.0 `KSEG2` 推测取指死区双重隔离（真机必做）

在龙芯 2F 上，当 CPU 执行位于 `KSEG2` 的代码并发生分支预测推测取指或 ITLB Miss 时，内部总线可能以 `(VA & 0x1FFFFFFF)` 发起预取探测。Windows NT 4.0 MIPS 默认有两处内核映像装载位置恰好踩中 `0x1C000000..0x1FBFFFFF` 死区：
1. **内核态 `WIN32K.SYS` 默认系统视图基址 `0xDE000000`**：`0xDE000000 & 0x1FFFFFFF = 0x1E000000`（正中死区！进入图形界面即刻真机硬死机）。
2. **`SystemPteSpace` 顶部向下分配的内核驱动（`0xFC000000..0xFFFFFFFF`）**：`0xFC000000 & 0x1FFFFFFF = 0x1C000000`（同样正中死区！加载 `NPFS.SYS`/`NDIS.SYS` 等驱动时随机硬死机）。

### 强制双重隔离方案（见 `src/arc/nt4-boot.c`）
1. **重定向 `WIN32K.SYS` 加载路径**：
   修补 `MmLoadSystemImage` 中的系统视图分支指令（`NT4_UP_SYSLOAD_VIEW_BR_RVA`），跳过 `0xDE000000` 专用视图分配，让 `WIN32K.SYS` 与普通内核驱动一样走 `MiLoadImageSection` + `LdrRelocateImage` 进入 `SystemPteSpace`。
2. **`IoInitSystem` 前抽干高位系统 PTE（`nt4_vacate_kseg2_dead_zone`）**：
   在 `Pre-IoInit` 钩子中循环调用 `MiReserveSystemPtes`（按大块递减直至单页粒度）：
   - 若分得的系统虚拟地址覆盖 **`VA >= 0xFB800000`**（在 `0xFC000000` 死区边界下方额外留出 **`8 MiB` 推测预取安全隔离带**），则**永久保留不释放**；
   - 若分得的块完全位于 `< 0xFB800000`，则调用 `MiReleaseSystemPtes` 归还给系统池。
   由此保证 `WIN32K.SYS` 与全系统所有 `.SYS` 驱动 100% 落在 `0xF6C00000..0xFB7FFFFF`（对应 `0x16C00000..0x1B7FFFFF` 安全窗口）。

---

## 3. 龙芯 2F 处理器勘误规避与热补丁预检

### 3.1 `0x00000000`（`nop`）流水线勘误
- 所有引导器与驱动编译命令必须携带 `-Wa,-mfix-loongson2f-nop`（引导器另加 `-Wa,-mfix-loongson2f-jump`），将 `0x00000000` 替换为安全空操作 `or $at, $at, $zero`（`0x00200825`）。
- 引导器 ELF 的全部 `SHF_EXECINSTR` 段必须通过静态门禁确认含 **0 个 `0x00000000` 字**。

### 3.2 `CP0 $22`（Diagnostic）寄存器保位铁律
- 龙芯 2F 的 `CP0 $22` 位定义：
  - `bit 0`（`0x1`）：`RAS_DISABLE`（禁用硬件返回地址栈，规避函数返回错乱勘误，**必须常驻为 1**）
  - `bit 1`（`0x2`）：`BTB_CLEAR`（冲刷 16 项分支目标缓冲）
  - `bit 2`（`0x4`）：`ITLB_CLEAR`（冲刷指令微 TLB）
- **铁律**：代码中每一条 `mtc0 $rt, $22` 写入的值必须满足 **`(val & 0x3) == 0x3`**（即常规清 BTB 写 `0x3`，同时清 ITLB 写 `0x7`）。严禁只写 `0x2` 或 `0x4` 导致 `RAS_DISABLE` 被意外清零！

### 3.3 原版内核 `.pdata` 最小侵入式清洗（`sanitize_pe_pdata`）
对内存中已装载的原版 `NTOSKRNL.EXE` / `NTKRNLMP.EXE` / `HAL.DLL` 进行龙芯 2F 指令消毒时，**严禁整段盲扫 `.text`**：
- 必须解析 PE 异常目录（`DataDirectory[3]`，即 `.pdata`），**仅在真实函数代码区间 `[BeginAddress, EndAddress)` 且后随延迟槽原字 `ins[1] == 0x00000000` 时**修改：
  1. 将 `jalr $ra, $rs; 0x00000000`（`$rs` 为 `2..25` 或 `30`）改写为 `jal nt4_btb_jalr_r<rs>; 0x00200825`（在 `KSEG0` 蹦床内写 `mtc0 $at, $22` 值为 `3` 清 BTB 后再执行跳转），消除 `KSEG0 → WIN32K/KSEG2` 跨段间接调用死锁；
  2. 将分支延迟槽与 `mtc0 $rt, $12` 后的原始 `0x00000000` 替换为 `0x00200825`。
- **绝对禁区**：绝不触碰合并在 `.text` 中的 `.rdata` 开关跳转表、绝不改写 `jr $ra` / `jr $rs`，并显式跳过 `RtlVirtualUnwind`、`RtlRestoreContext` 与异常派发核心区，防止破坏 SEH 栈回溯。

### 3.4 全位点只读指纹预检（`NT4-F07`）
在向 `NTOSKRNL.EXE`、`NTKRNLMP.EXE` 或 `HAL.DLL` 写入任何单个补丁字节之前，必须先运行纯只读校验函数：
- 逐字比对**所有待修补位点及固定跳板续接位点的原始机器码指纹**（例如 `HAL.DLL` 全部 49 个关键双字指纹，不能遗漏双字补丁的第 2 个字！）。
- 若发现任何 1 个机器码字与 Build 1381.1 基线不符，必须立即设置错误面包屑并停机报错，确保对内存中的内核与 HAL **零字节污染**。
