# 龙芯 2F 访存地址边界与处理器勘误规范

## 1. MIPS32 / 龙芯 2F 虚拟与物理地址空间边界

| 地址段 | 虚拟地址范围 | 物理映射方式 | 缓存属性 | 允许用途 |
|---|---|---|---|---|
| `KUSEG` | `0x00000000 - 0x7FFFFFFF` | TLB 映射 | 按 PTE `CCA` | 用户态进程空间 |
| `KSEG0` | `0x80000000 - 0x9FFFFFFF` | 直映 `VA - 0x80000000`（`0..512 MiB`） | `CP0 Config.K0`（`3` = 写回） | ARC 引导器、NT 内核、HAL、常驻蹦床与共享锁、同色清零 |
| `KSEG1` | `0xA0000000 - 0xBFFFFFFF` | 直映 `VA - 0xA0000000`（`0..512 MiB`） | 恒为 Uncached | MMIO、Bonito64/CS5536/EC 端口、`M0_DIAG` 共享页、DMA 描述符环 |
| `KSEG2` | `0xC0000000 - 0xFFFFFFFF` | TLB 映射 | 按 PTE `CCA` | 动态加载的 NT 驱动（`.SYS`）、分页/非分页池、`MmMapIoSpace` |

### 龙芯 2F + Bonito64 物理地址硬边界
- **`0x00000000 - 0x0FFFFFFF`（低端 `256 MiB` RAM）**：
  - `0x00200000 - 0x002FEFFF`：常驻 ARC 固件、SPB、HAL 扩展蹦床、跨驱动 EC 自旋锁（`ec_lock_kseg0`）。必须在 ARC `MemoryDescriptors` 中标记为 `MemoryFirmwarePermanent`。
  - `0x002FF000 - 0x002FFFFF`（`PFN 0x02ff`）：`M0_DIAG` 黑匣子与板级交接共享页，**恒为 `CCA=2`**，经 `0xA02FF000` 访问。
  - `0x00300000+`：NT 内核（`NTOSKRNL.EXE` / `NTKRNLMP.EXE`）与 `HAL.DLL` 装载区。
- **`0x10000000 - 0x1FFFFFFF`（PCI / MMIO / 北桥 / 南桥）**：
  - `0x10000000 - 0x17FFFFFF`：PCI Memory 窗口（SM712 显存、EHCI/OHCI/RTL8139 MMIO BAR）。
  - `0x1FD00000 - 0x1FDFFFFF`：PCI I/O 与 ISA 传统端口窗口（`i8042`、`8259 PIC`、`IDE`、`EC 0x380`）。
  - `0x1FE00000 - 0x1FE0FFFF`：Bonito64 北桥控制与中断寄存器（`BONITO_INTPOL`、`BONITO_INTEN`、`BONITO_PCIMAP_CFG`）。
  - `0x1FE80000 - 0x1FEFFFFF`：Bonito64 PCI Type-0 / Type-1 配置空间窗口。
  - **硬规则**：所有 `PA >= 0x10000000` 均属非低端常规 RAM 空间（含 PCI/MMIO 及高位 DDR 映射窗口），**绝不允许映射为 `CCA=3`**。
- **`0x90000000+`（`>256 MiB` 高位物理内存，经 `CPU_WIN3` Crossbar 映射）**：
  - 低端常规内存可完整启用至 `256 MiB`（`boot_ram_range` 边界 `[0x00000000, 0x10000000)`，不再截断至 `240 MiB`）。
  - `>256 MiB` 物理 DDR（如 512 MiB / 1 GiB / 2 GiB 机型）在龙芯 2F 上通过北桥 CPU-to-DDR Crossbar 窗口（`CPU_WIN0..WIN3`：`0x3FF00000..0x3FF00058`，每项 `BASE`/`MASK`/`MMAP` 均为 64 位寄存器）映射到 CPU PA `0x80000000+`（其中 `0x90000000..` 对应高位 DDR）。
  - **Datasheet §2.1.6 硬校验约束**：
    1. 窗口命中判定为 `(PA & MASK) == BASE`，输出地址为 `(PA & ~MASK) | (MMAP & ~0xFFFFFULL)`，目标端口 `MMAP[1:0] == 0` 为 DDR。
    2. 允许接管 `CPU_WIN3` 的空闲/重置条件：全零槽（`BASE=0, MASK=0, MMAP=0`）、已有 `0x80000000` DDR 窗口（`MMAP[1:0] == 0`），或**实机逸珑 8089B PMON 空闲 1 MiB DDR 占位符**（`BASE = 0xFFFFFFFF_F0000000` 或 `0x...FFF00000`，`MASK = 0x...FFF00000`，且严格要求 **`MMAP == 0ULL`**）；非零 `MMAP` 且 `MASK=0` 为全局通配窗口，必须判定为冲突。
    3. 配置或接管 `CPU_WIN3` 前必须对低 `256 MiB` 与**完整 2 的幂解码区间** `[0x80000000, 0x80000000 + win_bytes)`（含 `[0x80000000, 0x90000000)` 前缀与向上取整尾部，且 `win_bytes <= 4 GiB`）逐 1 MiB 校验零多窗口重叠；预检不通过时执行 **0 次 MMIO 写入**。
    4. 切换 `CPU_WIN3` 期间**严禁将 `BASE=0` 与非零 `MASK` 同时暴露**，必须先停放至 40-bit 合法但位于 36-bit PA 空间之外的地址（`BASE = 0x000000F000000000ULL`, `MASK = 0x000000FFF0000000ULL`）；回滚全零原槽时按 **`PARK_BASE/MASK → MMAP=0 → MASK=0（此时 BASE 仍为非零停放值，(PA & 0) == BASE 恒为假）→ BASE=0`** 顺序，确保每一次 MMIO 写后低端 `256 MiB` 恒唯一命中 `WIN0`。
    5. **64-bit 写入与 40/64-bit 读回兼容**：写入 `win_mask` 遵循 Linux `mem.c` 与 PMON 约定写出完整 64-bit `~(win_bytes - 1ULL)`（如 1 GiB 为 `0xffffffffc0000000ULL`）；因不同步进或仿真模型可能将 `bits [63:40]` 截断为 `0` 读回（如 `0x000000ffc0000000ULL`），所有掩码合法性校验与读回比对**严禁直接做 64-bit `~mask` 或严格 64-bit 相等**，必须同时兼容 64-bit（`hi == 0xffffffff`）、40-bit（`hi == 0x000000ff`）与 32-bit（`hi == 0x00000000`）编码。
    6. 仅在读回核验 + 实机多点读写探测全部通过后，才向 `M0_DIAG` 发布 `highmem_base_lo/hi` 与 `highmem_mb`。

---

## 2. 龙芯 2F 处理器硬件勘误（强制规避措施）

### 2.1 `0x00000000`（`nop`）流水线死锁勘误
- 龙芯 2F 在特定流水线序列下执行标准 `0x00000000`（`sll $zero, $zero, 0`）可能触发处理器挂死。
- **强制措施**：
  - 所有 `mipsel-linux-gnu-gcc` 编译命令必须加 `-Wa,-mfix-loongson2f-nop`（将 `nop` 替换为 `or $at, $at, $zero` = `0x00200825`）。
  - 引导器/蹦床代码加 `-Wa,-mfix-loongson2f-jump`。
  - 构建阶段必须通过自动化门禁校验：所有可执行 ELF 段（`SHF_EXECINSTR`）含 **0 个 `0x00000000` 机器字**。

### 2.2 跨段 BTB 间接跳转死锁（`KSEG0 ↔ KSEG2`）
- 在高 IRQL 路径中从 `KSEG0` 内核代码经 `jalr` 间接跳入 `KSEG2` 驱动代码（典型如 NT 的 `KeSynchronizeExecution`），会触发龙芯 2F BTB 总线死锁。
- **强制措施**：
  - 所有 HAL/TLB/IRQ 扩展蹦床必须常驻 `KSEG0`（`0x80200000..0x802FEFFF`）。
  - 驱动层彻底禁止导入 `KeSynchronizeExecution`（详见 `loongson2f-nt-driver-porting`）。

### 2.3 32 位 NT 模式下的 64 位通用寄存器保护
- 尽管 NT 3.51 MIPS 为 32 位 ABI，龙芯 2F 本身是 64 位 MIPS III 核心，内核/拷贝/加密路径可能使用 64 位寄存器高半部分。
- **强制措施**：TLB 降级与中断蹦床必须用 `sd`/`ld` 完整保存和恢复 64 位 GPR 至 **32 字节对齐**缓冲区（`m3_shootdown_save`）。

### 2.4 GNU `as` O32 模式下 `ld`/`sd` 宏静默拆分陷阱
- 在 `-march=mips3 -mabi=32`（O32）下，GNU `as` 默认处于 `gp=32`，会把内联汇编中的 `ld $r, 0($base)` / `sd $r, 0($base)` **静默展开为两条 32 位 `lw`/`sw`**（读写 `$r` 与 `$(r+1)` 相邻寄存器对）。
- 对龙芯 2F `0x3FF000xx` 64 位 Crossbar 寄存器而言，这会导致读回高 32 位错误、写入高 32 位变成未初始化的相邻寄存器垃圾值。
- **强制措施**：
  - 64 位 XKPHYS MMIO 读写函数（`ls2f_read_xbar_u64` / `ls2f_write_xbar_u64`）必须声明为非内联独立符号，并在 `.set push ... .set pop` 内显式加 **`.set gp=64`**，生成单条硬件 `ld`（opcode `0x37`）/ `sd`（opcode `0x3f`）+ `sync`。
  - 访问 XKPHYS（`0x9000000000000000 | phys`）期间保持 `CP0 Status.KX=1, IE=0`，并纳入 ELF 静态反汇编门禁（`audit_elf_2f.py`）校验 `0` 条 `lw`/`sw`。

---

## 3. 内核 / HAL 内存态热补丁只读预检（`B01`）

向已装载的 `NTOSKRNL.EXE`、`NTKRNLMP.EXE` 或 `HAL.DLL` 写入任何补丁字节之前，必须先执行独立的只读预检函数，核验：
1. 合法 PE 头及预期 PE 校验和（如 `HAL8089B.DLL` `csum == 0x7e00`）。
2. **每一处目标补丁 RVA** 上的原始机器指令字（如全部 26 处 HAL 位点、`Zw*` 桩及内核钩子位点）。
3. 只要有**任意一处**不匹配，立即返回失败并保证**零字节被改写**，在屏幕给出清晰诊断提示，严禁带病启动导致静默内存破坏。
