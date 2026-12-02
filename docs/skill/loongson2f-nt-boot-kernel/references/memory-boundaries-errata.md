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
  - **硬规则**：所有 `PA >= 0x10000000` 均属非内存外设空间，**绝不允许映射为 `CCA=3`**。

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

---

## 3. 内核 / HAL 内存态热补丁只读预检（`B01`）

向已装载的 `NTOSKRNL.EXE`、`NTKRNLMP.EXE` 或 `HAL.DLL` 写入任何补丁字节之前，必须先执行独立的只读预检函数，核验：
1. 合法 PE 头及预期 PE 校验和（如 `HAL8089B.DLL` `csum == 0x7e00`）。
2. **每一处目标补丁 RVA** 上的原始机器指令字（如全部 26 处 HAL 位点、`Zw*` 桩及内核钩子位点）。
3. 只要有**任意一处**不匹配，立即返回失败并保证**零字节被改写**，在屏幕给出清晰诊断提示，严禁带病启动导致静默内存破坏。
