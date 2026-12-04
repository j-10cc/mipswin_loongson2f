# Yeeloong 8089B Windows NT 4.0 代码审查问题闭环台账

本文件对照 `PROJECT_REVIEW_NT4.md`（原审查报告保持 100% 只读基线不覆盖，原审查基线提交为 `7a43a62a049aae224e8f946997e985a9a5ad917e`），按审查要求的 7 个字段（问题编号、复核结论、修改提交、修复说明、测试证据、产物一致性、遗留限制）完整记录全量 16 项问题（`NT4-R01` ~ `NT4-R15` + `NT4-V01`）的整改实现与验证结论。

## 验证环境、构建基线与边界核验摘要

| 维度 | 详情 |
| --- | --- |
| **原审查基线提交** | `7a43a62a049aae224e8f946997e985a9a5ad917e`（保留完整历史，未做 `amend` 覆盖） |
| **本次整改代码提交** | `504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`（`fix(nt4): remediate all 16 pre-release code review findings (R01-R15, V01)`） |
| **真机回归介质与发布包** | `release/Yeeloong8089B-NT4.zip` (`5,352,117` B, SHA-256 `3626a0a717b3dc72c86c993fe8a53a723910f08b36d533f5c63de698c0b0215b`)<br>`media/nt4/nt4-8089b-regression-usb.img` (`32 MiB` MBR+FAT16 U 盘镜像, SHA-256 `e86bdb74902b5394aec42ad83a887c7677968f044896c0aa88b4cd7380986fed`)<br>`media/nt4/nt4-8089b-setup.img` (`640 MiB` 全新安装双分区镜像, SHA-256 `962e0bc24094d10cbc7cd57386d9215b95dad0450d969440df917beba2277dee`)（二轮 `NT4-F01`~`F12` 整改后重新生成） |
| **NT 3.51 隔离边界** | `git diff 9b11383 -- nt-toolchain arc/Makefile 'arc/pmon-*' build-all.sh release/Yeeloong8089B-NT351 PROJECT_HANDOFF.md` 输出 **0 行**；所有修改严格限定在 NT 4.0 专用路径 |
| **交叉编译与门禁环境** | Lima `nt351-r14`（`mipsel-linux-gnu-gcc` `-mips3 -mabi=32 -mfp32 -mno-abicalls -fno-pic -mno-unaligned-access -Wa,-mfix-loongson2f-nop`），`./build-nt4.sh` 全量重编译 1 个 ELF + 16 个 MIPS PE，通过 `.reloc` 三基址比对、`.pdata` 异常展开校验、零字/64 位/非对齐指令门禁及新增 CP0 `$22`（低两位 `0x3`）机器码门禁 |
| **系统与仿真验证环境** | QEMU `fuloong2e` / `Loongson-2F` 8089B 平台仿真（含 SM712、RTL8139、CS5536 PCI/ISA/IDE/ACC/OHCI/EHCI、NEC uPD720102、KB3310B EC 端口仿真、USB HID/BOT 与 RTL8187B 受控虚拟 AP 注入器）；目标镜像为 Windows NT Workstation 4.0 MIPS 英文原版 RTM（Build 1381.1，`NTOSKRNL.EXE` `0x32559B0A` / `NTKRNLMP.EXE` `0x32559FC9`） |
| **核心重编译产物哈希** | `NT4-8089B.ELF` / `NT48089B.ELF`: `898d06dea9de133762d329df0e8907c45239c21f031f1749a1c33daa89752f9b`<br>`YLSETUP.EXE` (`5,097,476` B): `4c59028bbcf8058e057bd7e3359ce9270d193d469de4368ab5d1e7a301b1ef69`<br>`YLPANEL.EXE` (`767,488` B): `694f9f73284c195d26af058e900c68faecd60ba2764f8a666410262712461a4b`<br>`USB/USB8089.SYS`: `7916f6cdde910707450c83ab6d548d5218c1e78d703407c71702c5757eeeb799`<br>`WIFI/RTL8187B.SYS`: `c9bc8a3eb24ada442415edc9314f731196d0a6efd57a2eceefabc4aa60584b68`<br>`AUDIO/CS5536AC.SYS`: `47234cb1ff176397cf31f73ec0ea0ff7eeb692241380229cab607597c71ff41d`<br>`AUDIO/CS5536AC.DLL`: `a257e3d163a320ac5728a51600486f8296980b56ebb6955d46aa8da024599d2c`<br>`POWER/YLPOWER.SYS`: `c38562589374c9c6f4250a602eb17a553fdea46d978479ee1daa04049df92f79`<br>（完整 31 项清单见 `release/Yeeloong8089B-NT4/SHA256SUMS`，校验 31/31 `OK`） |
| **自动化验证原始日志** | 归档于会话 `scratch/` 目录：`batch1_verify/batch1_results.json`（含故障注入截图 `01..06_*.png`）、`batch2_verify/batch2_results.json`、`batch3_verify/batch3_results.json`、`batch4_verify/batch4_results.json`（四批均为 `ALL_PASS=1`） |
| **UI 与功能约束核对** | `YLSETUP.EXE` 保持 100% 纯英文界面与 `Subsystem 4.0` 原生 Win32 样式；简体中文显示支持保持为可选安装项且不修改系统英文 `ACP=1252`；`YLPANEL.EXE` 默认英文并在检测到 CP936+SimSun 后支持在 `Advanced` 页签切换中文 |

---

## 第一批整改记录（CPU 防护、缓存别名核查与引导边界：`NT4-R01`、`NT4-R10`、`NT4-R11`、`NT4-V01`）

### 1. `NT4-R01`（P1）：USB 存储读后刷缓存写 CP0 Diagnostic 覆盖 2F RAS 防护位

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R01` |
| 复核结论 | **确认**。`tools/nt4/usb8089/usb8089_msc.h:530` 原先向 CP0 `$22` 写入 `4`（仅 `ITLB_CLEAR`），清除 bit 0（`RAS_DISABLE`）；同时 `arc/nt4-entry.S` 通过 `#include "pmon-uncached-r9-entry.S"` 带入了未调用的 NT 3.51 旧例程（含 `li $k0, 4; mtc0 $k0, $22`）。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089_msc.h`、`arc/nt4-entry.S`、`arc/Makefile.nt4`、`build-nt4.sh` 及重编译产物。 |
| 修复说明 | 1) `usb_msc_sync_read_caches` 改为写入 `7u`（`ITLB_CLEAR (4) \| BTB_CLEAR (2) \| RAS_DISABLE (1)`）；<br>2) `arc/nt4-entry.S` 内联仅属于 NT 4.0 的启动栈与异常向量，移除对 `arc/pmon-uncached-r9-entry.S` 的包含（保持 NT 3.51 原文件零改动）；<br>3) `build-nt4.sh` 新增针对全部 16 个 PE 与 `NT4-8089B.ELF` 的 `mtc0 rt, $22`（掩码 `0xFFE0FFFF == 0x4080B000`）机器码门禁，强制要求前序立即数低两位 `(imm & 0x3) == 0x3`。不影响 NT 3.51 边界。 |
| 测试证据 | 1) `./build-nt4.sh` 全量重编译与 CP0 `$22` 门禁通过：反汇编确认 `release/Yeeloong8089B-NT4/USB/USB8089.SYS` RVA `0x2eb4` 指令序列为 `0x24020007`（`li $v0, 7`）+ `0x4082b000`（`mtc0 $v0, $22`）（注：RVA 会随代码增删漂移，二轮整改后的当前发布版为 RVA `0x2fcc`，指令对不变；以 `build-nt4.sh` CP0 `$22` 门禁为准）；<br>2) QEMU `Loongson-2F-8089B` 实跑 `V01TEST.EXE` 完成 64 轮连续无缓冲 USB 直读（每轮触发 `usb_msc_sync_read_caches` 写 CP0 `$22` 并穿插跨 DLL 调用与线程让出），`USB_READ_ITERS=64, USB_ERRS=0`（日志：`batch1_verify/batch1_results.json`）。 |
| 产物一致性 | 外置 `release/Yeeloong8089B-NT4/USB/USB8089.SYS`、`tools/nt4/refs/usb8089_ref.sys`、`YLSETUP.EXE` 内嵌载荷（21 项）、`NT4-8089B.ELF` / `NT48089B.ELF` 与 `SHA256SUMS`（31 项）100% 同步校验通过。 |
| 遗留限制 | QEMU 不模拟龙芯 2F 硬件分支目标缓冲（BTB）与返回地址栈（RAS）微架构竞争；最终关闭 P1 仍需在 8089B 真机上结合大文件 USB 连续读取与桌面进程切换实测确认。 |

---

### 2. `NT4-V01`（重点核查项）：`m3_pfn_uncached` 提升 `CCA=2` 后的内核 `KSEG0`（`CCA=3`）混用风险

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-V01` |
| 复核结论 | **确认存在 3 处内核 `KSEG0` 快捷路径**。全量扫描 `HAL8089B.DLL`、`NTOSKRNL.EXE`（UP）与 `NTKRNLMP.EXE`（MP）全部 `.pdata` 函数内 `0x80000000 + (PFN << 12)` 构造点发现：<br>1) `HAL8089B.DLL` 仅有 `HalZeroPage (+0x5a0)` 一处，已被 `m0_zero_page` 接管并按 `m3_pfn_uncached` 分流 `KSEG1`；<br>2) `MmMapLockedPages`（UP `0x091b74` / MP `0x08a748`）对单页同色 MDL 直接返回 `KSEG0` VA，绕过 JTLB，若目标用户页此前已因异色映射被提升为 `CCA=2`，将产生 `KSEG0 (CCA=3)` 与用户态 `CCA=2` 混用；<br>3) `MiMapPageInHyperSpace`（UP `0x0e5da8` / MP `0x0ebe24`）在 1/8 同色命中时直接返回 `KSEG0` VA，绕过 `HyperSpace` JTLB PTE，缓存管理器拷贝已提升页时存在同样风险；<br>4) `MiAllocatePoolPages`（UP `0x0c385c` / MP `0x0954a8`）单页 `NonPagedPool` 直接从 `FreePageList` 弹出页面返回 `KSEG0` VA 而不经 `HalZeroPage`，若该 PFN 残留旧的 `m3_pfn_uncached` 置位需回收清零。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/scan_nt4_kernel.py`、`docs/nt4-n0-kernel-offsets.json`、`arc/nt4-kernel-offsets-generated.h`、`arc/nt4-entry.S`、`arc/nt4-boot.c`。 |
| 修复说明 | 1) 在 M3 缓存模式下，将 `MmMapLockedPages`（UP `0x091b74` / MP `0x08a748`）与 `MiMapPageInHyperSpace`（UP `0x0e5da8` / MP `0x0ebe24`）的同色 `KSEG0` 分支改为无条件跳转至各自的 `SystemPteSpace` / `HyperSpace` JTLB 映射路径（反汇编确认 `MmUnmapLockedPages` 按返回地址区间 `>= 0xC0000000` 释放系统 PTE，无泄漏）；<br>2) 挂钩 `MiAllocatePoolPages` 单页 `KSEG0` 出口至 `nt4_pool_kseg0_reclaim_up/mp`，在页面重归 `KSEG0` 池前清除残留 `m3_pfn_uncached[pfn]` 位并执行四路 D-Cache Writeback-Invalidate；<br>3) `m3_utlb_refill` 对显式 `CCA=2` RAM PTE 回填路径（标号 `71:`）统一执行 `KSEG0` 脏行刷回失效。不影响 NT 3.51 边界。 |
| 测试证据 | QEMU `Loongson-2F-8089B` M3.2 模式（`M3_MODE=2`）下运行 `V01TEST.EXE`：<br>1) 主动触发双页异色 Direct I/O 将测试缓冲区与映射视图全部 16 个物理页提升为 `CCA=2`（`DIFF_START=32912 -> DIFF_AFTER_PROMOTE=57667 -> DIFF_END=77439`）；<br>2) 保持用户态 `CCA=2` TLB 热态，执行 32 轮 `USB8089` 单页 `MmMapLockedPages` 双向读写 + 中途 `VirtualFree`/`VirtualAlloc` 页面回收再分配 + 4 轮 `ATAPI` IDE 单页双向直读写：`DIO_ERRS=0`（`U_IO_ERRS=0, U_CMP_ERRS=0, C_IO_ERRS=0, C_CMP_ERRS=0`）；<br>3) 保持 `MapViewOfFile` `CCA=2` TLB 热态，执行 32 轮与缓冲 `WriteFile`/`ReadFile`（`MiMapPageInHyperSpace`）双向交替校验：`MAP_ERRS=0`。 |
| 产物一致性 | `scan_nt4_kernel.py` 生成的 `docs/nt4-n0-kernel-offsets.json`、`arc/nt4-kernel-offsets-generated.h` 与 `NT4-8089B.ELF`、`NT48089B.ELF`、`SHA256SUMS` 完全同步。 |
| 遗留限制 | QEMU 不建立真实的物理写回 L1/L2 Cache 行状态机；虽然已在软件路径上消除已提升 PFN 的内核 `KSEG0` 旁路并验证 JTLB 路由与计数器生效，最终仍需在 8089B 真机 M3.2 默认模式下执行同款双向校验以完成硬件级确认。 |

---

### 3. `NT4-R10`（P2）：每次引导无条件截断重写 `sm712fb.dll`，且未校验写盘长度

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R10` |
| 复核结论 | **确认**。`arc/nt4-boot.c` 原先在每次正常启动时以 `FILE_OVERWRITE_IF (5)` 打开 `\SystemRoot\System32\sm712fb.dll` 重写，未检查现有有效文件，也未检查 `ZwWriteFile` 返回状态与 `io_status.info` 写入字节数。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `arc/nt4-boot.c`、`release/Yeeloong8089B-NT4/NT4-8089B.ELF`、`release/Yeeloong8089B-NT4/NT48089B.ELF`。 |
| 修复说明 | 1) 新增 `nt4_is_valid_sm712fb_present()`：以只读 + 全共享（`ShareAccess=7`）查询 `FileStandardInformation` 与 PE 节表末尾边界，若磁盘已存在结构完整且尺寸不小于节表下界的 `sm712fb.dll`（含 `YLSETUP.EXE` 部署的新版或只读文件），直接跳过写盘，绝不截断或降级；<br>2) 仅在文件缺失或确认截断损坏时，先写入 `\SystemRoot\System32\sm712fb.tmp`，严格校验 `ZwWriteFile == STATUS_SUCCESS` 且 `io.info == sizeof(nt4_sm712fb_dll)`，通过 `ZwSetInformationFile(..., FileRenameInformation=10)` 原子替换目标文件；<br>3) 若临时文件写入或重命名失败，立即删除 `.tmp` 残余并将注册表 `InstalledDisplayDrivers` 回退至 `framebuf`，避免半截 DLL 触发 `win32k` 蓝屏。 |
| 测试证据 | 1) **截断修复测试（Test 4）**：注入 512 字节残损 `SM712FB.DLL`，引导后原子修复为完整 `9728` 字节，无 `SM712FB.TMP` 残留，正常进入 `1024x600` 桌面（`05_r10_repaired_desktop.png`）；<br>2) **高版本只读不降级测试（Test 5）**：注入 `10240` 字节带 `READONLY` 属性的新版测试 `SM712FB.DLL`（SHA-256 `2f084154aba320cb...`），重启并正常关机后文件长度、哈希与只读属性 100% 保持原样；<br>3) **满盘写失败故障注入（Test 6）**：删除 `SM712FB.DLL` 并将 FAT16 剩余 `54825` 个空闲簇全部填满（剩余空间 0 字节），系统无蓝屏正常启动（`ip7_ticks=0x488`，`06_r10_diskfull_fallback.png`），磁盘无半截 `SM712FB.DLL` 或 `SM712FB.TMP` 残留。 |
| 产物一致性 | 内嵌头 `arc/nt4-sm712fb-generated.h`、外置 `DISPLAY/SM712FB.DLL`、`YLSETUP.EXE` 载荷与 `NT4-8089B.ELF` 逐字节一致。 |
| 遗留限制 | 当前存在性校验检查 PE 头签名与全部节原始数据末尾完整度（不强制要求特定时间戳，以兼容后续热升级版本）；若磁盘文件内容在保持合法 PE 结构的前提下发生静默位翻转，仍可通过运行 `YLSETUP.EXE` 覆盖修复。 |

---

### 4. `NT4-R11`（P2）：内核/HAL 挂钩存在部分打补丁后早退或静默跳过路径

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R11` |
| 复核结论 | **确认**。`arc/nt4-boot.c` 原先将部分预检与内存写入交错执行，且 `PRE_IOINIT`、`PHASE1_SM712` 与 16 个 `HAL8089B.DLL` 偏移未全部纳入零写入前置门禁，不匹配时可能留下半补丁内核或带错继续进入系统。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `arc/nt4-boot.c`、`release/Yeeloong8089B-NT4/NT4-8089B.ELF`、`release/Yeeloong8089B-NT4/NT48089B.ELF`。 |
| 修复说明 | 将 `m0_os_install` 与 `m0_setup_install` 重构为严格的两阶段原子流程：<br>1) **Phase A（零修改全量预检）**：在写入任何内核/HAL 指令字之前，一次性校验 `NTOSKRNL.EXE`/`NTKRNLMP.EXE` PE 头部特征、全部动态 TLB 站点、JTLB 初始化、异常分发、大页清理、`SYSLOAD`、`PRE_IOINIT`（OS 引导）、`PHASE1_SM712`（OS 引导）、M3 模式下的 3 组 `V01` 站点以及 `HAL8089B.DLL` 全部 16 处特征指令（将 `BUGCHECK` 明确划分为可选诊断挂钩，不阻塞必需路径）；任一必需站点失配立即写 `M0_DIAG->hal_breadcrumb = 0xFA110000` 并在 PMON 控制台输出明确拒绝原因后停机于 `0x80200100`，保证内核与 HAL 内存 **0 字节被篡改**；<br>2) **Phase B（提交补丁）**：仅在 Phase A 100% 通过后统一落盘内存补丁并刷回 I/D-Cache。 |
| 测试证据 | 1) **单指令篡改拒绝测试（Test 2）**：在保持 `NTOSKRNL.EXE` 时间戳、入口点与合法 PE CheckSum（`0x0013AFAA`）不变的前提下，分别篡改 `PRE_IOINIT`（`0x10f814`）与 `V01`（`0x091b74`）单条指令，两次均在进入内核前精确停机于 `PC=0x80200100`（`breadcrumb=0xfa110000`，截图 `01_r11_preio_refused.png`、`02_r11_v01_refused.png`），物理内存核验 `SYSLOAD` 与 `EX_CALL` 等站点均为原始未修改指令；<br>2) **多模式回归（Test 3）**：Mode 2 MP 安装引导（`NTKRNLMP.EXE`，`ip7_ticks=0x3c5`）与 Mode 1 安全非缓存 `CCA=2` 引导（`m3_mode=0, ip7_ticks=0x502`）均零异常通过。 |
| 产物一致性 | `NT4-8089B.ELF`、`NT48089B.ELF`、`release/nt4-8089b-debug.elf` 与 `SHA256SUMS` 同步更新。 |
| 遗留限制 | 当前引导器仅支持英文 RTM 原版 Build 1381.1（`TimeDateStamp = 0x32559B0A` / `0x32559FC9`）二进制偏移；若用户安装 SP1～SP6a 替换了内核或 HAL，引导器将按设计安全拒绝引导并提示不匹配，而不会静默半挂钩启动。 |


---

## 第二批整改记录（USB/Wi-Fi 控制器生命周期、BOT 传输完整性与跨进程 FAT32 互斥：`NT4-R02`、`NT4-R03`、`NT4-R04`、`NT4-R05`、`NT4-R09`）

### 5. `NT4-R02`（P1）：EHCI/OHCI 描述符在硬件确认释放前被重用或清空

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R02` |
| 复核结论 | **确认**。`tools/nt4/usb8089/usb8089_hcd.h` 原先在同步传输超时或 Doorbell 超时后直接复用 `0x0200` 处的同步 `QH/qTD`，异步/周期管道取消后立即置 `in_use = 0`，且周期调度（Periodic Schedule）未按帧推进确认释放。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089_hcd.h`、`tools/nt4/usb8089/usb8089_defs.h`、`tools/nt4/usb8089/usb8089.c` 及重编译产物。 |
| 修复说明 | 1) 将管道槽位重构为三态状态机：`USB_PIPE_FREE (0)` -> `USB_PIPE_ACTIVE (1)` -> `USB_PIPE_RECLAIMING (2)`（附带 `reclaim_stamp` 与 `reclaim_tick`），禁止取消后直接回退 `FREE`；<br>2) **EHCI 异步调度回收**（`usb_ehci_wait_iaa_or_recover` 与 `usb_reclaim_pending_pipes_locked`）：先轮询 2 ms + 等待最多 24 ms 确认硬件 `STS_IAA` 或 `!STS_ASS`；若 Doorbell 超时未响应，执行受控 `CMD_ASE=0 -> 等待 !STS_ASS -> 重置 ASYNCLISTADDR -> 按需恢复 CMD_ASE=1` 兜底；若硬件连 `STS_ASS` 都拒绝清除，置 `hc->sync_qh_dirty = 1` 并向上层返回 `STATUS_IO_DEVICE_ERROR`，拒绝提前覆写 `0x0200` 同步 `QH/qTD`；<br>3) **EHCI 周期调度与 OHCI 回收**：周期管道绝不混用异步 Doorbell，要求 `!(USBSTS & EHCI_STS_PSS)` 或 `FRINDEX` 推进至少 2 个完整 1 ms 帧（超时则受控停 `CMD_PSE` 等 `!STS_PSS`）；OHCI 要求 `HCCA->frame_no` 推进至少 2 帧或 `!OHCI_CTRL_PLE`；`PASSIVE_LEVEL` 下 `usb_cancel_dev_pipes` 同步等待硬件回收完成再返回调用方。 |
| 测试证据 | 单次引导运行 `B2TEST.EXE`（`R02_ERRS=0`，日志：`batch2_verify/batch2_results.json`）：<br>1) 连续 24 轮 4 KiB 无缓冲读写校验通过，硬件 Doorbell 正常回收计数 `IAA_RECLAIM_CNT=278`；<br>2) 延迟 Doorbell 注入（`mode=1`）等待确认后成功；<br>3) 失效 Doorbell 注入（`mode=2`）触发受控 `ASE=0 -> !STS_ASS` 兜底恢复成功（`IAA_FALLBACK_CNT=2`）；<br>4) Doorbell 与 `STS_ASS` 同时卡死注入（`mode=3`）精确向上层返回失败且不提前覆写同步 `QH`，解除故障后自动恢复 `sync_qh_dirty` 并正常读写；<br>5) 动态切换 `Auto <-> Force-OHCI` 触发周期 HID 中断管道解链与跨帧回收（`PERIODIC_RECLAIM_CNT=2`）。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/USB/USB8089.SYS`、`tools/nt4/refs/usb8089_ref.sys`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | QEMU 的 EHCI/OHCI 模型为事件驱动软件状态机，不产生真实 PCI DMA 突发预取竞争；CS5536 伴生控制器的物理门铃响应延迟与高负载拔插仍需在 8089B 真机复核。 |

---

### 6. `NT4-R03`（P1）：驱动卸载/停机未等待内核线程、DPC、定时器与中断完全排空

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R03` |
| 复核结论 | **确认**。`USB8089.SYS` 与 `RTL8187B.SYS` 原先在 `PsCreateSystemThread` 后直接 `ZwClose(th)` 未保留 `KTHREAD` 对象引用，`Unload` / `Halt` 仅以固定 `Sleep` 代替线程退出同步，且释放 DMA/MMIO 前未保证在途 DPC/回调与硬件 DMA 完全排空。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089.c`、`tools/nt4/usb8089/usb8089_hcd.h`、`tools/nt4/wifi/rtl8187b.c`、`tools/nt4/specs/usb8089.json`、`tools/nt4/specs/rtl8187b.json` 及重编译产物。 |
| 修复说明 | 1) 为 `usb8089.json` 与 `rtl8187b.json` 引入 NT 4.0 MIPS 原生导出的 `ObReferenceObjectByHandle` 与 `ObfDereferenceObject`（经 `ntoskrnl_ref.exe` 导出表核验；NT 4.0 未导出 `KeFlushQueuedDpcs`）；在关闭线程句柄前获取 `poll_thread_obj` / `worker_thread_obj` 内核对象引用；<br>2) 增加在途活动引用计数：`USB8089.SYS` 维护 `dpc_active_count` 与 `active_io_count`，`RTL8187B.SYS` 维护 `dpc_cb_active` 与 `ioctl_active`，所有入口检查停止标志；<br>3) 规范化停机/卸载顺序：置停止标志并唤醒全部等待事件 -> 取消定时器与异步端点 -> `KeWaitForSingleObject` 无限等待系统线程真正退出并 `ObfDereferenceObject` -> 屏蔽控制器硬件中断并 `IoDisconnectInterrupt` -> 自旋/轮询等待在途 DPC、异步 URB 回调与 IOCTL 计数归零 -> 停机控制器 DMA（确认 `EHCI_STS_HALT` / `OHCI_CTRL_HCFS_RESET`）-> 最后释放连续 DMA 内存、解映射 MMIO 并销毁符号链接与设备对象。 |
| 测试证据 | 单次引导运行 `B2TEST.EXE`（`R03_ERRS=0`）：在文件系统挂载锁定 VPB 前，通过 SCM 动态注册并执行“启动 `usb8089` -> 触发 `IOCTL_USB8089_RESCAN` 并发唤醒 `PollThread` -> 立即 `ControlService(SERVICE_CONTROL_STOP)` 同步卸载（验证 `\Device\USB8089` 完全销毁且无蓝屏死锁）-> 二次启动 -> 空闲停止卸载 -> 三次启动恢复服务”，全程 `freeze_latched=0, bugcheck_code=0`。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/USB/USB8089.SYS`、`release/Yeeloong8089B-NT4/WIFI/RTL8187B.SYS`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | QEMU 无板载 RTL8187B USB 硬件模型，`RTL8187B.SYS` 的 `Halt`/`Unload` 同步逻辑已完成重编译与静态验证，需在第三批结合 Wi-Fi 测试或在 8089B 真机拔插/停启网卡进一步复验；另外当 NT 4.0 `FASTFAT.SYS` 已挂载分区（`VPB_MOUNTED`）时，内核 I/O 管理器按 NT 设计推迟驱动映像卸载直至卷引用释放。 |

---

### 7. `NT4-R04`（P1）：USB Mass Storage BOT 忽略 `dCSWDataResidue` 与实际传输长度

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R04` |
| 复核结论 | **确认**。`tools/nt4/usb8089/usb8089_msc.h` 原先在 `usb_msc_exec_scsi` 中丢弃了主机控制器返回的 `actual_len` 且未解析 `csw[8..11]`（`dCSWDataResidue`），只要 `bCSWStatus == 0` 即认为请求全量完成，存在静默短读零填充或短写丢数据的风险。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089_msc.h` 及重编译产物。 |
| 修复说明 | 新增 `usb_msc_exec_scsi_ex(..., require_exact, xfer_out, ...)`：<br>1) 同时采集控制器实际传输字节数 `data_act`、数据阶段状态 `data_st` 与 CSW `dCSWDataResidue`；<br>2) 凡出现 `csw_sig != 0x53425355`、`csw_tag != tag`、`bCSWStatus >= 2`（Phase Error）、`residue > data_len`、`data_act > data_len` 或数据阶段 `STATUS_IO_TIMEOUT`，一律执行 `usb_msc_bot_reset` 并返回错误；<br>3) 计算有效传输长度 `eff_len = min(data_act, data_len - residue)`：对块读写 `READ(10)`、`WRITE(10)` 与 `READ CAPACITY(10)` 强制 `require_exact = 1`，要求 `data_st == STATUS_SUCCESS && data_act == data_len && residue == 0`；对 `INQUIRY`、`MODE SENSE(6)`、`REQUEST SENSE` 设为 `require_exact = 0`，校验各自最小头部长度（`>= 5`、`>= 4`、`>= 13` 字节）后按 `eff_len` 安全消费。 |
| 测试证据 | 单次引导运行 `B2TEST.EXE`（`R04_ERRS=0`）完成 8 项正反注入矩阵：<br>1) `READ(10)` 注入短包 + `bCSWStatus=0`（`mode=10`）、非零 `residue`（`mode=11`）、非法 `residue > data_len`（`mode=12`）、错误 `dCSWTag`（`mode=13`）、数据阶段 STALL + `bCSWStatus=0`（`mode=14`）、数据阶段超时（`mode=15`）全部被精确拒绝；<br>2) `WRITE(10)` 注入非零 `residue`（`mode=11`）被精确拒绝；<br>3) `RESCAN` 期间对可变长 `INQUIRY`/`MODE SENSE` 注入合法短响应（`mode=10`）正常兼容通过，恢复后扇区读取正常。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/USB/USB8089.SYS`、`tools/nt4/refs/usb8089_ref.sys`、`YLSETUP.EXE` 与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 不同厂商 U 盘主控与板载 `0bda:0158` 读卡器在边缘异常下的 STALL/Phase Error 恢复时序仍建议在真机多介质样本上抽检。 |

---

### 8. `NT4-R05`（P2）：USB 块设备未处理缓存刷新/关机通知，弹出仅清软件标志

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R05` |
| 复核结论 | **确认**。`USB8089.SYS` 原先未挂接 `IRP_MJ_FLUSH_BUFFERS` 与 `IRP_MJ_SHUTDOWN`（未调用 `IoRegisterShutdownNotification`），且弹出路径未下发 SCSI `SYNCHRONIZE CACHE(10)` 或在刷盘失败时中止弹出。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089_msc.h`、`tools/nt4/usb8089/usb8089.c`、`tools/nt4/usb8089/usbctl.c`、`tools/nt4/gui/ylpanel_backend.h`、`tools/nt4/gui/ylpanel.c`、`tools/nt4/specs/usb8089.json` 及重编译产物。 |
| 修复说明 | 1) 在 `usb8089_msc.h` 实现 `usb_msc_sync_cache_locked`，向可写在线介质下发 `SYNCHRONIZE CACHE(10)`（`0x35`）；若设备返回 `CHECK CONDITION` 且 `REQUEST SENSE` 为 `SK=0x05, ASC=0x20/0x24`（设备不支持该可选命令），显式判定为无挥发写缓存成功，其余介质/硬件/传输错误原样返回失败；<br>2) 注册 `IRP_MJ_FLUSH_BUFFERS`、`IRP_MJ_SHUTDOWN` 分发函数及 `IoRegisterShutdownNotification(ctrl_dev_obj)`（卸载时配对 `IoUnregisterShutdownNotification`），新增 `IOCTL_USB8089_FLUSH_SLOT`（`0x8000242C`）；<br>3) 在 `usb_msc_eject_slot`、`IOCTL_DISK_EJECT_MEDIA`、`usbctl eject/sync`、`usbctl push` 结尾及 `YLPANEL.EXE` 安全弹出流程中统一先刷文件系统缓冲与设备写缓存；一旦刷盘失败立即中止弹出、保留挂载状态并向用户报错。 |
| 测试证据 | 单次引导运行 `B2TEST.EXE`（`R05_ERRS=0, MSC_SYNC_DELTA=6`）：<br>1) 对 FAT16 `U:` 写入文件并调用 `FlushFileBuffers(\\.\\U:)`，驱动层 `msc_sync_count` 实测递增；<br>2) 注入 `SK=05/ASC=20`（`mode=20`）时 `IOCTL_USB8089_FLUSH_SLOT` 显式兼容成功；<br>3) 注入 `SK=03/ASC=11` 写缓存落盘失败（`mode=21`）时 `IOCTL_USB8089_EJECT_SLOT` 返回失败且 `V:` 保持在线未误卸载；<br>4) 正常执行 `usbctl eject v:` 触发同步并安全卸载，随后 `usbctl rescan` 重新挂载并分配新 `media_id`。 |
| 产物一致性 | `USB8089.SYS`、`USBCTL.EXE`、`YLPANEL.EXE`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 当前安全弹出执行文件系统刷盘 + SCSI `SYNCHRONIZE CACHE(10)` + 驱动槽位离线，不下发破坏部分廉价 U 盘重枚举的 `START STOP UNIT (LoEj)` 断电指令，用户收到成功提示后即可安全拔出介质。 |

---

### 9. `NT4-R09`（P1）：`YLPANEL.EXE` 与 `USBCTL.EXE` 用户态直改 FAT32 元数据无跨进程互斥与换盘保护

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R09` |
| 复核结论 | **确认**。`YLPANEL.EXE` 与 `USBCTL.EXE` 原先各自直接通过 `IOCTL_USB8089_RAW_READ/WRITE` 读写 FAT 表与目录项，无跨进程排他锁、无介质代次（`media_id`）绑定；同时 `usbctl.c` 覆写同名文件时先释放旧簇、且 `ylpanel` 回滚路径在换盘后仍可能向新盘旧扇区写回旧 FAT。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/usb8089/usb8089_defs.h`、`tools/nt4/usb8089/usb8089_msc.h`、`tools/nt4/usb8089/usb8089.c`、`tools/nt4/usb8089/usbctl.c`、`tools/nt4/gui/ylpanel_backend.h` 及重编译产物。 |
| 修复说明 | 1) **内核级槽位排他租约与句柄自动清理**：新增 `IOCTL_USB8089_VOL_LOCK`（`0x80002430`）与 `IOCTL_USB8089_VOL_UNLOCK`（`0x80002434`），将排他锁绑定至当前打开句柄对应的内核 `FILE_OBJECT`（`IO_STACK_LOCATION + 0x18`），进程异常退出或关闭句柄时由 `IRP_MJ_CLEANUP` / `IRP_MJ_CLOSE` 自动释放锁并唤醒等待者；<br>2) **单调递增 `media_id` 代次强校验**：每次介质挂载/换盘生成新的非零 `media_id`，拔盘/弹出立即归零失效；`IOCTL_USB8089_RAW_WRITE` 强制要求当前 `FILE_OBJECT` 持有排他锁（否则返回 `STATUS_ACCESS_DENIED`）且请求头 `hdr.media_id == s->media_id == s->exclusive_media_id`（失配一律返回 `STATUS_WRONG_VOLUME` / Win32 `ERROR_WRONG_DISK`，从而在内核边界彻底拦截中途换盘后的脏数据写入与错误回滚）；`RAW_READ` 与 `FLUSH_SLOT` 亦同步校验 `media_id`；<br>3) **安全写入顺序对齐**：重写 `usbctl.c` 的 `cmd_push` 与 `ylpanel_backend.h` 的 `yl_fat32_push_file`，统一全程持排他锁 + 绑定 `media_id`、先分配并写完新簇链、再更新目录项、最后释放旧簇链并执行 `FLUSH_SLOT`。 |
| 测试证据 | 单次引导运行 `B2TEST.EXE`（`R09_ERRS=0`）及宿主机 FAT32 镜像簇链审计：<br>1) **双进程并发写压测**：同时拉起两个 `USBCTL.EXE push` 子进程向同一 FAT32 分区 `V:` 并发写入两个 24 KiB（各占 6 个簇）文件 `CONCA.BIN` 与 `CONCB.BIN`，两进程均 `exit_code=0`，回读 `24576 x 2` 字节逐字节 100% 吻合，宿主机离线审计 FAT1==FAT2 且簇链完全无交叉（`CONCA.BIN: [3,4,5,6,7,8]`，`CONCB.BIN: [9,10,11,12,13,14]`）；<br>2) **无锁直写拦截**：未调用 `VOL_LOCK` 直接发送 `RAW_WRITE` 被内核拒绝；<br>3) **中途换盘防污染与防错回滚测试**：持锁读取 `old_mid` 后模拟介质更换（生成新 `media_id`），持旧代次 `old_mid` 发起的数据/回滚 `RAW_WRITE` 与 `RAW_READ` 均被内核以 `ERROR_WRONG_DISK (34)` 拒绝，核验新介质 FAT 首扇区 512 字节 **0 字节被改动**。 |
| 产物一致性 | `USB8089.SYS`、`USBCTL.EXE`、`YLPANEL.EXE`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 该用户态事务引擎专用于 NT 4.0（原生无 `FASTFAT` FAT32 支持）下的 FAT32 槽位直通访问；对 NT 4.0 原生已挂载的 FAT16 盘符（如 `U:`），文件读写仍走系统原生 Win32 文件系统接口而不走裸扇区写入。 |


---

## 第三批整改记录（无线重放防护、防密钥重装、组播 TKIP Michael MIC 与跨驱动 EC 串行化：`NT4-R06`、`NT4-R07`、`NT4-R15`）

### 10. `NT4-R06`（P1）：无线接收与 EAPOL 握手缺少重放保护及防密钥重装约束

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R06` |
| 复核结论 | **确认**。`tools/nt4/wifi/rtl8187b_crypto.h` 与 `tools/nt4/wifi/rtl8187b.c` 原先在 CCMP/TKIP 解密后未按优先级/密钥槽位保存并单调递增比较 48 位 PN/TSC，也未检查 64 位 EAPOL `Key Replay Counter`，且收到重传的 Message 3/4 时可能重置或覆盖密钥状态。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/wifi/rtl8187b_crypto.h`、`tools/nt4/wifi/rtl8187b.c` 及重编译产物。 |
| 修复说明 | 1) **数据面 48 位重放窗口（先检后验、认证通过才提交）**：单播 PTK 维护 `rx_ptk_pn[17]`（`0..15` 为 QoS TID，`16` 为非 QoS 帧）并强制 `KeyID == 0`；组播 GTK 按 `KeyID (0..3)` 维护 `rx_gtk_pn[4]` 并校验 `KeyID == g_w.gtk_idx`；提取 PN/TSC 后先拦截 `<=` 已提交计数器的重放帧，**仅在 CCMP MIC 或 TKIP ICV+Michael MIC 认证成功后才提交更新 `rx_ptk_pn`/`rx_gtk_pn`**，防止伪造高 PN 错包污染重放窗口；<br>2) **控制面 EAPOL 64 位 Replay Counter 与防重装（KRACK 防护）**：Message 1/4 仅写入暂存 `pending_ptk`（绝不覆盖现役 `ptk` 或推进 `eapol_rc`），且已安装 PTK 后拒绝明文注入的未保护 Message 1/4；Message 3/4 与受保护 Group Message 1/2 严格校验 `rc > eapol_rc` 与 MIC；当收到同一 `ANonce` 的合法重传 Message 3/4 时，正常回送 Message 4/4 但**绝不重装 PTK、绝不清零 `tx_pn` 或 `rx_ptk_pn`**；收到相同 `(gtk_idx, gtk)` 的重传消息时亦保留 `rx_gtk_pn` 不清零；新建连接、断开或收到合法 Deauth/Disassoc 时统一由 `wifi_reset_sec_session()` 清空会话状态。 |
| 测试证据 | 单次引导运行 `B3TEST.EXE` + `Batch3VirtualAp` 受控无线帧注入（`R06_ERRS=0`，日志：`batch3_verify/batch3_results.json`）：<br>1) 正常完成混合模式 WPA2-PSK 四次握手（`PTK_INSTALL_1=1, GTK_INSTALL_1=2`）；<br>2) 单播 CCMP 正常接收、重放拦截与高 PN 坏 MIC 防污染验证通过（`PN=5000` 坏 MIC 丢弃后 `PN=2` 仍正常通过，重复 `PN=1`/`PN=2` 全部拦截）；<br>3) **KRACK 重传测试**：注入递增 `RC=3` 的重传 Message 3/4，驱动回送 Message 4/4（`eapol_msg4` 递增），`ptk_install_cnt` 保持 `1` 未重装，紧随其后的旧 `PN=2` 重放帧仍被拦截；<br>4) 旧 `RC` 的 Message 1/4、Message 3/4、Group Message 1/2 全部拦截（`EAPOL_REPLAY_DROP=3`），受保护 GTK 轮换（`EAPOL_REKEY_CNT=1`）及断开后重新连接（`PTK_INSTALL_2=2`）全部通过；同时动态 `ControlService(STOP)` 卸载 `RTL8187B.SYS` 实测 `R03W_ERRS=0`。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/WIFI/RTL8187B.SYS`、`OEMSETUP.INF`、`OEMNADWL.INF`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 当前 EAPOL 状态机针对基础架构 ESS（WPA2-PSK CCMP 单播 + CCMP/TKIP 组播）实现，不支持 802.11r 快速漫游或 802.11w 管理帧保护（PMF）；真实多 AP 漫游与空中丢包重传时序仍建议在 8089B 真机复测。 |

---

### 11. `NT4-R07`（P1）：TKIP 组播接收未验证 Michael MIC

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R07` |
| 复核结论 | **确认**。`tools/nt4/wifi/rtl8187b_crypto.h` 原先在 `r8187_tkip_decrypt_group` 中仅校验 RC4 解密后的 4 字节 CRC-32 ICV 即截去末尾 8 字节返回，未验证 IEEE 802.11i Michael MIC，且 `wifi_extract_gtk_kde` 对 TKIP 组播未强制要求完整 32 字节 GTK。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/wifi/rtl8187b_crypto.h`、`tools/nt4/wifi/rtl8187b.c` 及重编译产物。 |
| 修复说明 | 1) 在 `wifi_extract_gtk_kde` 与 Group Handshake 解包路径中，当 `target_grp_cipher == WIFI_CIPHER_TKIP` 时强制要求完整 **32 字节** GTK（`[0..15]` 加密密钥 EK，`[16..23]` AP 下行组播 Tx / STA Rx Michael MIC 密钥）；<br>2) 在 `rtl8187b_crypto.h` 完整实现 IEEE 802.11i 8.3.2.2.3 `r8187_michael_mic`（16 字节伪首部 `DA[6] \| SA[6] \| Priority(1) \| 0(3)` + MSDU + `0x5a` 及 4～7 零字节填充，`rol32(17)`/`xswap`/`rol32(3)`/`ror32(2)` 轮函数）；<br>3) `r8187_tkip_decrypt_group` 在 CRC-32 ICV 通过后使用 `gtk + 16` 计算并常量时间比对 8 字节 Michael MIC；一旦失配立即清零输出缓冲、置 `*mic_failed_out = 1`、累加 `rx_mic_err` 与 `rx_decrypt_err` 并丢弃该帧（绝不上送 NDIS、绝不推进 `rx_gtk_pn`）。 |
| 测试证据 | 单次引导运行 `B3TEST.EXE`（`R07_ERRS=0`）：<br>1) 正常组播 TKIP 帧（`GTK1` 下 `TSC=1`、`TSC=2` 及轮换 `GTK2` 后 `TSC=1`）全部通过 CRC-32 + Michael MIC 校验并上送（`RX_TKIP_GRP_OK=3`）；<br>2) **篡改 Michael MIC + 合法重算 CRC-32 ICV 注入测试**：翻转 1 比特 Michael MIC 后重新计算正确 CRC-32 并发包，驱动精确拦截（`RX_MIC_ERR=1`，未上送 NDIS 且未污染 `TSC=2` 重放槽位）；<br>3) 重放合法组播 TKIP 帧（`TSC=1`）被重放窗口独立拦截（计入 `RX_REPLAY_DROP=4`）。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/WIFI/RTL8187B.SYS`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 当前驱动仅支持组播接收方向 TKIP（单播强制要求 AES-CCMP），对组播 TKIP Michael MIC 失败采取立即静默丢包与错误计数策略。 |

---

### 12. `NT4-R15`（P2）：KB3310B EC 索引/数据端口访问缺少跨驱动共同串行化

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R15` |
| 复核结论 | **确认**。`YLPOWER.SYS` 与 `RTL8187B.SYS` 原先各自无保护地分步写 `0x1fd00381`（高地址）、`0x1fd00382`（低地址）并读写 `0x1fd00383`（数据），在线程抢占或多驱动并发访问下可能发生索引寄存器相互覆盖；且原 `YLPOWER.SYS` 直接复用 NT 3.51 的 `nt-toolchain/ylpower.c`。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；新增 NT4 独立实现 `tools/nt4/nt4_ec_lock.h`、`tools/nt4/nt4_ylpower.c`，修改 `tools/nt4/specs/ylpower.json`、`tools/nt4/wifi/rtl8187b_hw.h`、`tools/nt4/wifi/rtl8187b.c`、`arc/nt4-diag.c`、`build-nt4.sh` 及重编译产物（`nt-toolchain/ylpower.c` 保持 **0 行改动**）。 |
| 修复说明 | 1) 新增 `tools/nt4/nt4_ec_lock.h`：利用 `NT4-8089B.ELF` 常驻保留物理页 `0x002ff000` 中的独立缓存行 `0x802ff400`（共享 `KSPIN_LOCK`）与 `0xa02ff200`（`KSEG1` 共享审计块），无需跨驱动符号导入即可在任意加载顺序下共享同一把硬件锁；<br>2) 所有 EC 读写（`nt4_ec_tx_read8`、`nt4_ec_tx_read16`、`nt4_ec_tx_write8`）入口先通过 `KPCR->CurrentIrql`（`0xfffff509`）校验 `IRQL <= DISPATCH_LEVEL`，再调用 `KeAcquireSpinLock` 提升至 `DISPATCH_LEVEL`（禁止单核线程抢占/APC/DPC 并实现多核互斥），完整包裹 `[写高地址 -> 写低地址 -> 微秒级稳定等待 -> 读写数据]` 短事务后必然释放锁；<br>3) 为 NT4 建立独立 `tools/nt4/nt4_ylpower.c`，彻底与 NT 3.51 `nt-toolchain/ylpower.c` 解耦。 |
| 测试证据 | 单次引导运行 `B3TEST.EXE`（`R15_ERRS=0`）：开启 `stall_us=25` 人为拉宽每次索引写入与数据访问之间的竞争窗口，同时启动 3 个并发线程高频交错调用 `YLPOWER.SYS`（`GET_INFO` 18 寄存器轮询、`SET_BRIGHT` 写 `0xF4F5 = 2..8`、双字节原子读 `0xF786..0xF787`）与 `RTL8187B.SYS`（`RF_CTRL` 翻转写 `0xF4FA = 0/1`、`GET_STATUS` 读 `0xF4FA`），累计完成 **`YLPWR_EC_TX=3600` 次 + `WIFI_EC_TX=482` 次** 跨驱动事务，重入违例 `EC_REENT_ERRS=0`、地址/数据配对失配 `EC_PAIR_ERRS=0`，亮度（`2..8`）、射频开关（`0/1`）、温度（`44`）与 16 位电池电压（`0x2F44`）零串扰。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/POWER/YLPOWER.SYS`、`WIFI/RTL8187B.SYS`、`NT4-8089B.ELF`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致；`git diff 9b11383 -- nt-toolchain` 为 0 行。 |
| 遗留限制 | QEMU `fuloong2e` 不模拟物理 ENE KB3310B 微控制器芯片时序；虽然已在内核实测验证跨驱动共享自旋锁与 `DISPATCH_LEVEL` 防抢占原子配对，真实 EC I/O 端口物理响应仍建议在 8089B 真机上并发调节亮度与 Wi-Fi 开关复核。 |


---

## 第四批整改记录（录音缓冲区三级所有权、WaveOut 暂停/重置、多进程音频归属与安装器原子回滚：`NT4-R08`、`NT4-R13`、`NT4-R14`、`NT4-R12`）

### 13. `NT4-R08`（P1）：录音缓冲区写入与停止/重置存在所有权竞态及回调重入风险

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R08` |
| 复核结论 | **确认**。`tools/nt4/nt4_cs5536ac_dll.c` 原先在 `wid_worker_thread` 取出 `q_head` 后立即释放 `st->cs`，在锁外向 `hdr->lpData` 写采样数据；并发调用 `WIDM_STOP` 或 `WIDM_RESET` 时可能提前将同一缓冲区摘除并触发 `WIM_DATA` 归还给应用，引发归还后写入（Use-After-Free）或重复回调，且 `WIDM_CLOSE` 仅固定等待 `1000 ms`。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/nt4_cs5536ac_dll.c`、`tools/nt4/nt4_cs5536ac.c`、`tools/nt4/specs/cs5536ac_dll.json` 及重编译产物。 |
| 修复说明 | 1) **明确定义三级所有权状态**：在 `WAVEHDR.reserved` 中显式维护 `WID_BUF_QUEUED (1)`（位于 `q_head..q_tail` 待填队列）、`WID_BUF_FILLING (2)`（已从队列弹出、由 `st->active_hdr` 唯一持有）与 `WID_BUF_RETURNED (3)`（已脱离驱动、置 `WHDR_DONE` 归还用户）；<br>2) **填充与停止/重置严格同步且锁外回调防死锁**：`wid_worker_thread` 先在锁外从内核读取 20 ms 原始采集块到私有缓冲 `g_rec_raw`，随后在 `st->cs` 临界区内校验 `st->capturing && !st->stop_thread` 并完成向 `st->active_hdr->lpData` 的重采样拷贝；缓冲区填满、`WIDM_STOP`（部分已录缓冲归还、0 字节未用缓冲退回队首）或 `WIDM_RESET`（原子摘除 `active_hdr + q_head` 全链）均在锁内一次性完成状态迁移（`st->active_hdr = 0; hdr->lpNext = 0`），**释放 `st->cs` 后再逐个置 `WID_BUF_RETURNED`/`WHDR_DONE` 并调用 `wid_notify(WIM_DATA)`**，既彻底消除归还后写入与重复回调，又允许回调内无死锁重入调用 `waveInAddBuffer`、`waveInStop`、`waveInReset`；<br>3) **关闭同步**：`WIDM_CLOSE` 检查 `active_hdr \|\| q_head`（非空返回 `WAVERR_STILLPLAYING`），跨线程调用时 `WaitForSingleObject(st->hThread, INFINITE)` 等待工作线程完全退出后再调用 `IOCTL_CS5536_REC_CLOSE` 并释放句柄与临界区。 |
| 测试证据 | 单次引导运行 `B4TEST.EXE`（`R08_ERRS=0`，日志：`batch4_verify/batch4_results.json`）：<br>1) **竞争压测 + 归还即毒化/释放校验**：8 轮并发执行 `waveInStart -> 填充中随机延时 -> waveInStop / waveInReset / waveInClose`，累计触发 `R08_CB_TOTAL=32` 次回调，重复回调 `R08_DUP_ERRS=0`，状态位错误 `R08_STATE_ERRS=0`；回调内立即将缓冲区全量覆写为 `0xCC` 毒化字节并对半数缓冲当场执行 `VirtualFree(MEM_RELEASE)`（`R08_FREED_IN_CB=16`），等待 25 ms 后逐字节复查未释放页，归还后写入字节数 **`R08_POST_WRITE_ERRS=0`**；<br>2) **回调重入实测**：在 `WIM_DATA` 回调上下文中直接重入调用 `waveInAddBuffer`（2 次，`R08_REENT_REQUEUE_OK=2`）与 `waveInStop`（`R08_REENT_STOP_OK=1`），零死锁正常关闭。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/AUDIO/CS5536AC.DLL`、`AUDIO/CS5536AC.SYS`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | QEMU 下录音源由 `CS5536AC.SYS` 的 20 ms 合成波形回退路径提供；CS5536 BM1 物理 ADC DMA 与 `SNDREC32.EXE` 长时间录音建议在 8089B 真机复验。 |

---

### 14. `NT4-R13`（P2）：WaveOut 暂停和重置未兑现 API 控制语义与流位置计数

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R13` |
| 复核结论 | **确认**。`nt4_cs5536ac_dll.c` 原先在 `WODM_WRITE` 中同步转换整块缓冲并立即置 `WHDR_DONE` 发送 `WOM_DONE`；`WODM_PAUSE` 空操作返回成功；`WODM_RESET` 仅清零用户态计数而未停止硬件 DMA、未清空待播队列，导致暂停/重置行为与位置报告失真。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/nt4_cs5536ac.c`、`tools/nt4/nt4_cs5536ac_dll.c` 及重编译产物。 |
| 修复说明 | 1) **内核硬件级播放流控制（`IOCTL_CS5536_PLAY_CTRL = 0x80002048`）**：依据 AMD CS5536 ACC 数据手册实现 `PAUSE`（当无并发 MIDI 时向 `ACC_BM0_CMD` 写 `BM_CTL_PAUSE = 0x03` 原地冻结硬件 DMA 指针）、`RESUME`（写 `BM_CTL_EN = 0x01` 原地恢复或对齐混音前沿）与 `RESET`（停止 BM0、清零 64 KiB 播放环并复位流游标）；<br>2) **用户态异步队列与实时节拍工作线程（`wod_worker_thread`）**：`WODM_WRITE` 仅将 `WAVEHDR` 挂入异步队列（`WOD_BUF_QUEUED`）；工作线程以 20 ms（`960` 帧 = `3840 B`）分片推进转换，按实时消耗速率约束前瞻缓冲不超过 20 ms；<br>3) **兑现完整 MME 控制语义**：`WODM_PAUSE` 冻结进度与工作线程投喂并下发内核暂停；`WODM_RESTART` 恢复计时基线与硬件 DMA；`WODM_RESET` 递增代次号 `reset_gen`（拦截任何在途旧分片写内核）、原子摘除当前与排队 `WAVEHDR`、清零 `played_client_bytes`、下发内核重置并在锁外依次回调 `WOM_DONE`；`WODM_GETPOS` 精确返回已播放进度（支持 `TIME_BYTES`、`TIME_SAMPLES`、`TIME_MS`）。 |
| 测试证据 | 单次引导运行 `B4TEST.EXE`（`R13_ERRS=0, R13_WOM_DONE_CNT=5`）：<br>1) **先暂停再提交缓冲**：`waveOutPause -> waveOutWrite(17640 B)` 后休眠 100 ms，实测 `waveOutGetPosition == 0`、`WHDR_DONE == 0`、内核 `bytes_played` 增量为 `0`；调用 `waveOutRestart` 后正常播完触发 `WOM_DONE`，位置精确到达 `17640`；<br>2) **播放中途暂停再恢复**：提交 `35280 B` 缓冲播至中段调用 `waveOutPause`，连续间隔 120 ms 采样两次用户态位置与内核 `bytes_played` 均**完全冻结零漂移**（`R13_PAUSE_FREEZE_OK=1`），`waveOutRestart` 后继续播完到达累计 `52920 B`；<br>3) **播放中途重置并立即播放新声音**：排队双缓冲播至中途调用 `waveOutReset`，在播与排队缓冲均立即收到唯一一次 `WOM_DONE` 且位置归零；紧接着立即提交新缓冲 `17640 B` 正常播完（`R13_RESET_REPLAY_OK=1`）。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/AUDIO/CS5536AC.SYS`、`AUDIO/CS5536AC.DLL`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | QEMU 无物理 CS5536 BM0 硬件寄存器，流推进速率在无硬件时由实时时钟节拍驱动；`BM_CTL_PAUSE (0x03)` 对物理 ALC203 DAC 输出的启停听感建议在 8089B 真机复测。 |

---

### 15. `NT4-R14`（P2）：多进程共用播放槽缺少句柄所有者管理与异常退出隔离

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R14` |
| 复核结论 | **确认**。`CS5536AC.DLL` 的 `g_wod.in_use` 仅在单进程内生效，而 `\Device\CS5536AC0` 允许共享打开且内核仅维护无主位掩码 `play_mask`，多进程可同时篡改 `sid=0` 并在任一方关闭时清零全局播放状态；进程被强杀时亦无自动释放逻辑。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/nt4_cs5536ac.c`、`tools/nt4/nt4_cs5536ac_dll.c`、`tools/nt4/specs/cs5536ac.json` 及重编译产物。 |
| 修复说明 | 1) **明确跨进程流独占 + Wave/MIDI 独立混音契约**：内核 `CS5536_AC_DEV` 在 `KSPIN_LOCK state_lock` 保护下按内核 `FILE_OBJECT`（`IO_STACK_LOCATION + 0x18`）分别记录 `play_owner_fo[0]`（WaveOut 槽）、`play_owner_fo[1]`（MIDI 合成器槽）与 `rec_owner_fo`（WaveIn 录音槽）；<br>2) **严格所有者鉴权**：`PLAY_OPEN` / `REC_OPEN` 在槽位已被其他 `FILE_OBJECT` 持有时返回 `STATUS_ACCESS_DENIED`，用户态 `WODM_OPEN` / `MODM_OPEN` / `WIDM_OPEN` 据此关闭句柄并返回标准 **`MMSYSERR_ALLOCATED (4)`**；`WRITE_STREAM`、`PLAY_CLOSE`、`PLAY_CTRL`、`STOP`、`REC_*` 均强制核对调用方 `FILE_OBJECT == owner`，非持有者关闭句柄绝不影响活跃流；<br>3) **异常退出自动回收**：注册 `IRP_MJ_CLEANUP`（`drv + 0x80`）与 `IRP_MJ_CLOSE` 分发清理函数 `ac_release_file_streams`，当持有音频流的进程正常关闭句柄或被 `TerminateProcess`/崩溃强杀时，内核仅精确释放该 `FILE_OBJECT` 名下的槽位（若另一槽位如 MIDI 仍在运行则保持 BM0 不断流）。 |
| 测试证据 | 单次引导运行 `B4TEST.EXE` 多子进程协同测试（`R14_ERRS=0`）：<br>1) **双播放器互斥与防误关**：子进程 A 持有 `waveOutOpen` 持续播放期间，子进程 B 调用 `waveOutOpen` 精确返回 `MMSYSERR_ALLOCATED (4)`，B 退出关闭句柄后内核 `play_mask==1` 且 A 的 `bytes_played` 持续推进未受任何干扰（`R14_EXCL_OK=1`）；<br>2) **跨进程 WaveOut + MIDI 并行混音**：A 播放 WaveOut 的同时，子进程 C 成功打开 `midiOutOpen` 并发送和弦（内核 `play_mask==3` 双流混音），C 关闭 MIDI 退出后 `play_mask` 回落为 `1`，A 的 WaveOut 播放毫发无损继续推进（`R14_MIDI_COEX_OK=1`）；<br>3) **进程强杀恢复**：对持有 WaveOut 的子进程直接调用 `TerminateProcess` 强杀，内核 `IRP_MJ_CLEANUP` 自动释放 `play_owner_fo[0]`（`play_mask==0`），随后新进程立即 `waveOutOpen` 成功（`R14_KILL_CLEANUP_OK=1`）。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/AUDIO/CS5536AC.SYS`、`AUDIO/CS5536AC.DLL`、`YLSETUP.EXE` 内嵌载荷与 `SHA256SUMS` 100% 同步一致。 |
| 遗留限制 | 当前按 Windows NT 4.0 标准声卡 MME 模型采用跨进程单 WaveOut 独占（返回 `MMSYSERR_ALLOCATED`）+ WaveOut 与 MIDI Out 双硬件混音槽并行设计，不做多进程多路 WaveOut 软件重混音。 |

---

### 16. `NT4-R12`（P2）：安装器升级先改名并登记重启删除，写入失败导致旧文件丢失且忽略服务/注册表错误

| 字段 | 记录内容 |
| --- | --- |
| 问题编号 | `NT4-R12` |
| 复核结论 | **确认**。`tools/nt4/gui/ylsetup.c` 原先在创建和写入新文件前先执行 `move_existing_aside` 将原文件改名为 `.old` 并立即调用 `MoveFileExW(..., MOVEFILE_DELAY_UNTIL_REBOOT)`；一旦新文件创建、写入或刷盘失败，既未恢复 `.old` 也未清除重启删除项，重启后旧组件将被系统删除；同时多处文件提取、SCM 服务创建/更新及注册表写入结果未汇总至最终安装状态。 |
| 修改提交 | `504c7ba`（`504c7ba7e0061e736b5af6b6e70971fa34a1c0d4`）；涉及 `tools/nt4/gui/ylsetup.c` 及重编译打包后的 `release/Yeeloong8089B-NT4/YLSETUP.EXE`、`SHA256SUMS`。 |
| 修复说明 | 1) **先暂存校验、后可恢复替换（`write_verified_buf` / `copy_verified_file` / `commit_staged_file`）**：所有目标文件先写入 `<dst>.new`，严格检查 `WriteFile` 全长与 `FlushFileBuffers` 返回值，关闭句柄后在磁盘回读校验完整长度与 CRC32（`file_matches_crc`）；任一步失败仅删除 `<dst>.new`，原 `<dst>` **零触碰**；<br>2) **在用文件安全备份与失败即时回滚**：仅当 `<dst>.new` 磁盘 CRC32 校验通过后，挑选空闲备份名（`.old`、`.ol1`..`.ol9` 以兼容同次启动多次热升级锁定映像）将旧 `<dst>` 改名为备份名（**此时绝不登记 `MOVEFILE_DELAY_UNTIL_REBOOT`**），再将 `<dst>.new` 改名为 `<dst>` 并二次核验 CRC32；若替换失手，立即清理残余并执行 `MoveFileW(bak_path, abs_dst)` 原地恢复旧文件（即便旧 DLL 正被进程映射锁定，NT 亦支持目录项改名回退）；**仅在新 `<dst>` 已就位且校验通过后**，才尝试直接 `DeleteFileW(bak_path)`，仅当因内存映射占用无法即刻删除时才对 `bak_path` 登记 `MOVEFILE_DELAY_UNTIL_REBOOT`；<br>3) **全链路错误汇总**：将全部组件文件提取、`install_or_update_service`（SCM 创建/更新 + 启动状态 + 服务注册表键）、必需注册表项写入及 `RegFlushKey(HKLM/HKCU)` 返回值统一纳入各 `step_install_*` 与 `all_ok`；失败时静默模式返回退出码 `1`，GUI 模式禁用误导性完成提示并明确告警。 |
| 测试证据 | 单次引导运行 `B4TEST.EXE`（`R12_ERRS=0, R12_FAIL_STAGES_CAUGHT=5, R12_LIVE_UPGRADE_OK=1`）：<br>1) **文件正在使用（Kernel-Locked DLL）下的 4 阶段文件故障注入**：由独立子进程调用 `LoadLibraryA("C:\\WINNT\\SYSTEM32\\CS5536AC.DLL")` 将带哨兵 CRC 的旧版 DLL 映射锁定（实测 `DeleteFileA` 返回失败确认内核锁定生效），依次运行 `/fail:create`、`/fail:write`、`/fail:flush`、`/fail:replace`：4 次均精确返回退出码 `1`，原路径 `CS5536AC.DLL` 长度与哨兵 CRC32 100% 完好如初，无 `.new`/`.old` 残留，且 `Session Manager\PendingFileRenameOperations` **零待删项**；<br>2) **在用文件真实热升级**：保持子进程锁定旧 DLL 不放，执行正常 `YLSETUP.EXE /silent /only:audio`，返回退出码 `0`，磁盘 `CS5536AC.DLL` 成功切换为新版载荷 CRC32（宿主机离线比对与外置 `AUDIO/CS5536AC.DLL` 逐字节一致），被锁定的旧映像安全移至 `.old` 并登记重启清理；<br>3) **服务配置失败注入**：执行 `/fail:svc` 精确返回退出码 `1`，拒绝虚报全部安装成功。 |
| 产物一致性 | `release/Yeeloong8089B-NT4/YLSETUP.EXE` 内嵌全部 21 项载荷与外置 `DISPLAY/*`、`RTL8139/*`、`AUDIO/*`、`POWER/*`、`USB/*`、`WIFI/*`、`YLPANEL.EXE` 及 `SHA256SUMS`（31 项）100% 逐字节一致。 |
| 遗留限制 | 若单个组件在中途某一步（如第 2 个文件或服务配置）失败，已完成原子替换的前序单文件保持其自身的新版有效状态而不会跨文件整组回退，但安装器保证绝不产生截断/丢失文件且如实报告失败状态供管理员重跑恢复。 |

---

## 全量 16 项审查问题闭环总览（`NT4-R01` ~ `NT4-R15` + `NT4-V01`）

| 编号 | 级别 | 批次 | 状态 | QEMU 协议/状态机/故障注入验证 | 真机复核建议 |
| --- | --- | --- | --- | --- | --- |
| `NT4-R01` | P1 | 第一批 | 已修复并验证 | 通过（机器码门禁 + 64 轮无缓冲直读 `USB_ERRS=0`） | 8089B 真机大文件 USB 连续读 + 进程切换 |
| `NT4-V01` | 待验证 | 第一批 | 已加固并验证 | 通过（3 处内核 `KSEG0` 旁路改走 JTLB + 回收清位，`DIO_ERRS=0, MAP_ERRS=0`） | 8089B 真机 M3.2 默认缓存模式复跑校验 |
| `NT4-R10` | P2 | 第一批 | 已修复并验证 | 通过（截断修复、只读新版不降级、0 字节满盘回退均通过） | 真机升级显示驱动后重启确认不降级 |
| `NT4-R11` | P2 | 第一批 | 已修复并验证 | 通过（单指令篡改零写入停机 `0xfa110000` + UP/MP/Uncached 启动通过） | 正常引导覆盖即可 |
| `NT4-R02` | P1 | 第二批 | 已修复并验证 | 通过（`R02_ERRS=0`，`IAA_RECLAIM_CNT=278`，延迟/失效/卡死门铃注入全通过） | 8089B 真机 Wi-Fi + HID + U 盘并发拔插 |
| `NT4-R03` | P1 | 第二批/第三批 | 已修复并验证 | 通过（`USB8089` `R03_ERRS=0` + `RTL8187B` `R03W_ERRS=0`，`KTHREAD` 同步退出） | 8089B 真机服务停启与热拔插 |
| `NT4-R04` | P1 | 第二批 | 已修复并验证 | 通过（`R04_ERRS=0`，8 种短包/非零或非法 residue/错 Tag/STALL/超时全拦截） | 真机不同主控 U 盘/SD 卡读写抽检 |
| `NT4-R05` | P1 | 第二批 | 已修复并验证 | 通过（`R05_ERRS=0`，`MSC_SYNC_DELTA=6`，刷盘失败阻断弹出验证通过） | 真机带写缓存移动介质安全弹出 |
| `NT4-R09` | P1 | 第二批 | 已修复并验证 | 通过（`R09_ERRS=0`，双进程并发写簇链零交叉 + 换盘 `ERROR_WRONG_DISK` 零污染） | 真机 `YLPANEL` 与 `USBCTL` 并发传文件 |
| `NT4-R06` | P1 | 第三批 | 已修复并验证 | 通过（`R06_ERRS=0`，CCMP/TKIP PN 窗口、KRACK Msg3 防重装、GTK 轮换全通过） | 8089B 真机 WPA2 路由器长稳与重连 |
| `NT4-R07` | P1 | 第三批 | 已修复并验证 | 通过（`R07_ERRS=0`，32B GTK + Michael MIC 正常放行与坏 MIC 合法 ICV 精确丢包） | 真机混合模式（WPA/WPA2 TKIP 组播）AP 实测 |
| `NT4-R15` | P2 | 第三批 | 已修复并验证 | 通过（`R15_ERRS=0`，`3600 + 482` 次跨驱动 EC 并发事务零重入零错配） | 8089B 真机并发调背光与开关 Wi-Fi 射频 |
| `NT4-R08` | P1 | 第四批 | 已修复并验证 | 通过（`R08_ERRS=0`，32 次停止/重置竞争回调零归还后写入、16 次当场释放、重入无死锁） | 8089B 真机 `SNDREC32.EXE` 反复录停重置 |
| `NT4-R12` | P2 | 第四批 | 已修复并验证 | 通过（`R12_ERRS=0`，锁定 DLL 下 5 阶段故障注入 100% 回滚无误删 + 正常热升级通过） | 真机重复覆盖运行 `YLSETUP.EXE` |
| `NT4-R13` | P2 | 第四批 | 已修复并验证 | 通过（`R13_ERRS=0`，预暂停、播中暂停 120ms 零漂移恢复、重置后立即重播均通过） | 8089B 真机媒体播放器暂停/继续/停止切换 |
| `NT4-R14` | P2 | 第四批 | 已修复并验证 | 通过（`R14_ERRS=0`，跨进程互斥 `MMSYSERR_ALLOCATED`、Wave+MIDI 并行、强杀清理全通过） | 真机多音频程序同时打开与关闭验证 |

---

## 8089B 真机回归重点验收建议（闭合 QEMU 硬件微架构盲区）

由于 QEMU 不模拟龙芯 2F 物理写回缓存行状态机、BTB/RAS 分支预测竞争及真实 PCI/USB/AC'97/EC 电气时序，建议在 8089B 真机部署本次回归介质后重点抽检以下 6 项：

1. **引导、显示与升级回归（`NT4-R10` / `NT4-R11` / `NT4-R12` / `NT4-V01`）**：更新第 1 分区 `NT48089B.ELF` 后以默认 `[1] M3.2 L1/L2 Cache` 启动进入桌面；在系统已运行全部旧驱动与 `SYSTRAY.EXE` 的状态下直接运行纯英文 `YLSETUP.EXE` 全选覆盖升级并重启，确认重启后驱动与中文包均生效且 `SM712FB.DLL` 不被降级或损坏。
2. **龙芯 2F 缓存别名与 USB 大文件直读（`NT4-R01` / `NT4-V01` / `NT4-R04` / `NT4-R05`）**：在默认 M3.2 缓存模式下插入 U 盘与 SD 卡，执行数十 MB 文件连续复制读写并频繁切换桌面窗口，随后通过 `YLPANEL.EXE` 或 `usbctl eject` 执行安全弹出，确认文件哈希一致、无进程异常崩溃、弹出刷盘正常。
3. **USB 热拔插与跨进程 FAT32 互斥（`NT4-R02` / `NT4-R03` / `NT4-R09`）**：外接 USB 滚轮鼠标与 FAT32 U 盘反复热拔插，并在 `YLPANEL.EXE`「USB」页签与命令行 `USBCTL.EXE` 同时向 FAT32 分区传输文件或拔盘重试，确认无死机且 FAT32 文件系统完好。
4. **WPA2-PSK / 混合模式组播 TKIP 无线实测（`NT4-R06` / `NT4-R07` / `NT4-R03`）**：连接真实 WPA2-PSK（含 WPA/WPA2 混合模式 TKIP 组播）路由器进行网页/局域网传输、断开重连与射频开关切换，确认长稳不断流、无异常丢包或死锁。
5. **跨驱动 EC 并发访问（`NT4-R15`）**：打开 `YLPANEL.EXE` 在电池/温度实时轮询期间连续拖动背光滑块（`0~8`）并切换 Wi-Fi 硬件射频开关，确认背光档位、射频状态与电池读数准确无跳变。
6. **全双工音频录音、暂停重置与多进程互斥（`NT4-R08` / `NT4-R13` / `NT4-R14`）**：使用系统自带 `SNDREC32.EXE` 反复点击录音/停止/新建，使用媒体播放器或 `YLPANEL.EXE` 测试 WAV 播放中途暂停/继续/停止，并在播放 WAV 期间再开第二个播放器（应友好提示设备忙而不打断原播放）或同时播放 `.MID` 音乐。


---

## 二轮复核问题闭环记录（`NT4-F01` ~ `NT4-F12`，代码提交 `69bf630`）

> 依据：`PROJECT_REVIEW_NT4.md`「整改复核」章节。验证方式：**单轮增量验证**（不重跑 N0~D4 与 Batch 1~4），测试程序与原始证据全部入库，审查方可直接复核：
> - 来宾测试程序：[`tools/nt4/f_delta_test.c`](tools/nt4/f_delta_test.c)（导入表 `tools/nt4/specs/f_delta_test.json`）
> - 宿主编排脚本：[`tools/nt4/verify_f01_f12_nt4.py`](tools/nt4/verify_f01_f12_nt4.py)（`--build-test` 在隔离目录以 `-DNT4_TEST_INJECT=1` 构建测试版；`--run-qemu` 执行 F07/F08 预检 + 单次桌面启动）
> - 本轮证据：[`docs/nt4-f01-f12-results.json`](docs/nt4-f01-f12-results.json)（`ALL_PASS=1`）；前四批证据归档：[`docs/nt4-batch1-4-results.json`](docs/nt4-batch1-4-results.json)
> - QEMU 拓扑：`pci-ohci@06.0`（USB 鼠标 + `YL8187SIM` Wi-Fi 模拟管道）、`usb-ehci@09.0`（16 MiB FAT16 + 16 MiB FAT32 U 盘）
> - 正式版：`./build-nt4.sh` 不定义 `NT4_TEST_INJECT`，新增「Production Purity Gate」断言 `YLSETUP.EXE` 无 `fail:*` 令牌、`USB8089.SYS` 控制 IOCTL 分发中无 `0x2438`（`IOCTL_USB8089_MSC_INJECT`）立即数；`SHA256SUMS` 31/31 `OK`。

### `NT4-F01`（P1）：EHCI IAA 跨代过早回收、OHCI 软件计时释放、模式切换与同步 I/O 竞争

| 字段 | 内容 |
| --- | --- |
| 问题 | 单次 IAA 将 `async_iaa_acked_gen` 直接推进到最新 `async_reclaim_gen`，门铃在途时新增的回收代被提前释放；OHCI 以 2 个回收 tick 软件计时释放 ED；`SET_MODE` 未与同步传输串行即重置描述符。 |
| 根因 | 缺少「门铃覆盖的目标代」；OHCI 未以硬件帧号推进 / `PLE` 停止为依据；模式切换未持有 `xfer_lock` 也未证明硬件停机。 |
| 修复 | `usb8089_hcd.h`：新增 `iaa_target_gen` 与 `usb_ehci_arm_iaa_locked()`，IAA 仅确认到目标代，剩余代立即补发门铃；OHCI 仅在帧号前进 ≥2 或 `PLE=0` 停止后满一个 tick 才释放，否则保持 `RECLAIMING`；`usb_hcd_set_mode()` 依序持有全部 `xfer_lock` 后调用 `usb_hc_quiesce_hw()`，仅在停机被证明时才重置描述符并重新初始化，否则钉住 DMA。停机判定按规范对齐：EHCI 以 `HCHalted=1 且 RS=0` 为准（与 Linux `ehci_halt` 一致），OHCI 在 `HCR` 完成后进入 UsbSuspend 亦视为停机（OHCI 1.0a 7.1.2，列表仅在 Operational 处理）。 |
| 测试证据 | `F01_AFTER_IAA1=288`（slot10=FREE，slot11=RECLAIMING，门铃已补发）→ `F01_AFTER_IAA2=0`；`F01_OHCI_AT_22MS=2`（冻结帧号下 2 tick 不释放）、`F01_OHCI_AFTER_PLE_STOP=0`、`F01_OHCI_STUCK_PINNED=2`；并发同步读 + `SET_MODE 1→0`：`F01_QUIESCE_CNT=4`、`F01_PINNED_CNT=0`，切换后 U:/V: 全部恢复（`F01_POST_SLOT_MASK=102`），`F01_ERRS=0`。 |
| 产物一致性 | 正式版 `USB8089.SYS` 与 `tools/nt4/refs/usb8089_ref.sys`、`YLSETUP.EXE` 内嵌载荷一致（`build-nt4.sh` 同步更新 ref）。 |
| 残余风险 | QEMU 不模拟门铃真实时延，真机需验证 Wi-Fi + HID + U 盘并发热插拔。 |
| 真机复核建议 | `YLPANEL` 切换「兼容 OHCI 模式」往返数次后读写 U 盘与使用 Wi-Fi。 |

### `NT4-F02`（P1）：卸载停机失败仍释放 DMA、线程对象引用失败未处理、DPC 排空依赖固定延时

| 字段 | 内容 |
| --- | --- |
| 问题 | `Usb8089Unload` 未证明 HC 停机即 `MmFreeContiguousMemory`；`ObReferenceObjectByHandle` 失败被忽略；以 `15 ms` 睡眠代替 DPC 排空。 |
| 根因 | 缺少停机证明与失败钉住策略；线程引用失败路径缺失；NT 4.0 无 `KeFlushQueuedDpcs`。 |
| 修复 | 卸载时 `usb_hc_quiesce_hw(hc, TRUE)` 关闭 PCI Bus Master 并校验停机，失败则钉住 `dma_va` 不释放；`DriverEntry`/`Rtl8187Initialize` 检查线程引用，失败时置停止标志 → 唤醒 → `ZwWaitForSingleObject` → `ZwClose` → 完整拆除并返回错误；新增 `usb_flush_queued_dpcs()` / `wifi_flush_queued_dpcs()`，以 `KeSetTargetProcessorDpc` 定向 FIFO 屏障 DPC 替代睡眠（`usb8089.json`/`rtl8187b.json` 补齐导入，已核对 Build 1381 `NTOSKRNL.EXE` 导出）。 |
| 测试证据 | 注入 EHCI 停机失败后 `STOP`：`F02_PINNED_DET=1`；注入线程引用失败后 `START` 被拒且驱动完整拆除：`F02_THREAD_REF_ABORT=1`；随后正常 `START` 成功、两块 U 盘均枚举（`F02_SLOT_MASK=102`），`F02_ERRS=0`。 |
| 产物一致性 | 注入通道仅存在于 `NT4_TEST_INJECT` 构建（测试专用驻留字 `0xa02ff310..`），正式版纯净门禁通过。 |
| 残余风险 | 停机失败时会泄漏一段 96 KiB 连续内存（有意为之，优先保证不 DMA 写入已释放页）。 |
| 真机复核建议 | `net stop usb8089` / `net start usb8089` 往返。 |

### `NT4-F03`（P1）：EC 共享诊断页与 M0 诊断块、测试 shadow、自旋锁布局重叠

| 字段 | 内容 |
| --- | --- |
| 问题 | `0x002ff000` 物理页上 EC 共享块与 M0 诊断块/测试寄存器 shadow 重叠，自旋锁与 KSEG1 数据共享缓存行。 |
| 根因 | 页内未分区，缺少编译期边界断言。 |
| 修复 | `nt4_ec_lock.h` 分区：`[0x000,0x200)` M0 诊断；`[0x200,0x240)` 64 B 只读 EC 遥测；`[0x300,0x740)` 仅测试版 sim 块；`[0x800,0x840)` 独占 64 B 缓存行自旋锁且只经 KSEG0 访问；4 条编译期断言；`m0_diag_early_init` 分别以 KSEG1/KSEG0 清零；正式版不再包含 `sim_regs`，`ec_present` 判断改用 `NT4_EC_IS_SIM_ACTIVE()`（正式版恒 0）。 |
| 测试证据 | `YLPOWER` × `RTL8187B` 跨驱动并发 EC 事务（15 µs 中途停顿）：`F03_REENT_ERRS=0`、`F03_PAIR_ERRS=0`；宿主 HMP `xp` 读取 `0x002ff200` 魔数 `0x45434c4b` 与 `0x002ff800` 锁字（见 JSON `host_memory_and_disk_proof`）。 |
| 产物一致性 | `NT4-8089B.ELF`、`YLPOWER.SYS`、`RTL8187B.SYS` 共用同一头文件重编译。 |
| 残余风险 | 无。 |
| 真机复核建议 | `YLPANEL` 轮询电池期间拖动背光并切换射频开关。 |

### `NT4-F04`（P1）：测试注入入口进入正式版、输出缓冲区未清零

| 字段 | 内容 |
| --- | --- |
| 问题 | `IOCTL_USB8089_MSC_INJECT`、`YLSETUP /fail:*`、`YLPWR_EC_DIAG` 写命令存在于正式版；短输入时输出残留内核数据。 |
| 根因 | 测试钩子未做编译期隔离。 |
| 修复 | 所有注入代码收拢到 `#ifdef NT4_TEST_INJECT`；输出结构先整体清零；新增只读 `IOCTL_USB8089_GET_COUNTERS`（`0x8000243C`）；`YLPWR_EC_DIAG` 正式版拒绝 `cmd≠0`；`build-nt4.sh` 增加 Production Purity Gate。 |
| 测试证据 | 4 字节短输入注入 IOCTL，输出 `cmd/mode/param/count` 全 0；`GET_COUNTERS` 返回完整长度：`F04_ERRS=0`；正式版构建日志 `[Gate] Production Purity (NT4-F04): 0 fault-injection hooks/tokens in release binaries.` |
| 产物一致性 | 测试版仅在 `/dev/shm` 隔离目录与 `/tmp/nt4-fdelta-dist` 生成，用后即删，不进入 `release/`。 |
| 残余风险 | 无。 |
| 真机复核建议 | 无需额外操作。 |

### `NT4-F05`（P1）：读卡器换卡（`UNIT ATTENTION`）后旧事务重试写入新卡

| 字段 | 内容 |
| --- | --- |
| 问题 | `READ/WRITE(10)` 收到 `SK=06` 后仍重试，可能把旧卷数据写入新卡。 |
| 根因 | 未将 `UNIT ATTENTION`/`NOT READY` 视为介质身份变化。 |
| 修复 | `usb8089_msc.h`：`SK=06/02/0xff` 立即 `usb_msc_invalidate_media_locked()`（清 `media_id`/`exclusive_media_id`，置 `DO_VERIFY_VOLUME`）并**不重试**，返回 `STATUS_WRONG_VOLUME`/`STATUS_NO_MEDIA_IN_DEVICE`；同步缓存路径同样处理。 |
| 测试证据 | 持卷锁写 LBA 200 时注入一次 `SK=06`：首次写与旧 `media_id` 回滚写均得 `ERROR_WRONG_DISK`，`F05_UNIT_ATTN_ABORTS=1`，来宾回读与宿主镜像物理 LBA 264 哨兵 512 字节完全不变（`f05_host_lba264_untouched=true`），`F05_ERRS=0`。 |
| 产物一致性 | 同 `F01`。 |
| 残余风险 | 部分读卡器上电后会连续报多次 UA，首个 I/O 将失败并触发重新挂载（预期行为）。 |
| 真机复核建议 | 不拔读卡器直接换 SD 卡后读写。 |

### `NT4-F06`（P1）：`SYNCHRONIZE CACHE` 不支持时一律视为成功

| 字段 | 内容 |
| --- | --- |
| 问题 | `SK=05/ASC=20` 时无条件放行弹出，写缓存开启的介质可能丢数据。 |
| 根因 | 未查询 Caching Mode Page。 |
| 修复 | 介质刷新时以 `MODE SENSE(6)` 查询 Page `0x08` 记录 `WCE`（未知/关/开）；刷盘被拒时仅在「无脏写」或「WCE=0」时成功，否则返回 `STATUS_INVALID_DEVICE_REQUEST` 阻止安全弹出并保持挂载。 |
| 测试证据 | 脏写后注入刷盘拒绝：`F06_WCE0_OK=1`（允许弹出）、`F06_WCE1_BLOCKED=1`、`F06_WCEUNK_BLOCKED=1`（拒绝弹出且仍挂载），`F06_ERRS=0`。 |
| 产物一致性 | 同 `F01`。 |
| 残余风险 | 不支持 Page 8 且不支持刷盘的廉价 U 盘有脏写时将无法「安全弹出」，需用户确认后直接拔出（保守策略）。 |
| 真机复核建议 | 不同品牌 U 盘写入后安全弹出。 |

### `NT4-F07`（P2）：`HAL8089B.DLL` 指纹表仅覆盖 17 个字

| 字段 | 内容 |
| --- | --- |
| 问题 | 引导器只校验部分将被改写的 HAL 指令，其余改写点可能落在非预期版本上。 |
| 根因 | 指纹表未与全部 hook 点一一对应。 |
| 修复 | `arc/nt4-boot.c`：完整 PE 头校验 + 49 项双字表（98 个字），覆盖 `hook_common_hal`、JTLB 扩展 `+0x02f8`、IRQ 续接 `+0x191c` 全部改写点（取自 `nt-toolchain/ref/hal.dll`）。 |
| 测试证据 | 翻转旧表未覆盖的 `+0x18e4`（`HalSetBusData` 第 2 字）1 bit：引导器停机于 `PC=0x80200100`、`hal_breadcrumb=0xfa110000`，零写入（见 JSON `preflight_f07_f08`）。 |
| 产物一致性 | `NT4-8089B.ELF` = `NT48089B.ELF`。 |
| 残余风险 | 无。 |
| 真机复核建议 | 正常引导即可。 |

### `NT4-F08`（P2）：`SM712FB.DLL` 不可用时回退到微软 `framebuf.dll`

| 字段 | 内容 |
| --- | --- |
| 问题 | 回退值 `framebuf` 会把含非对齐访存的原版驱动绑定到 SM712 PCI 显存。 |
| 根因 | 二态判断无法区分「缺失/损坏」与「暂不可读」。 |
| 修复 | 四态 `nt4_probe_sm712fb_state()`（1024 字节头读取）；彻底删除 `framebuf` 回退，`!fb_ready` 时改为重定向至 `VgaSave`（若存在）。（取代 `NT4-R10` 中「回退 `framebuf`」的描述。） |
| 测试证据 | 测试版 ELF 中 `REG_MULTI_SZ` 形式 `L"framebuf\0\0"` 零命中（`f08_zero_framebuf_fallback=true`）；全程桌面启动正常。 |
| 产物一致性 | 同 `F07`。 |
| 残余风险 | 无。 |
| 真机复核建议 | 删除 `SM712FB.DLL` 后重启，应由引导器自动修复。 |

### `NT4-F09`（P2）：WaveOut 写入失败仍推进位置、`PAUSE/RESET` 未清除共享环中的未播样本

| 字段 | 内容 |
| --- | --- |
| 问题 | `WRITE_STREAM` 失败时仍累计 `client_bytes_submitted`；硬件停滞时位置继续前进；重置后未播 PCM 留在与 MIDI 共享的 DMA 环。 |
| 根因 | 先记账后提交；位置不跟随硬件游标；缺少按流 shadow。 |
| 修复 | `nt4_cs5536ac.c`：`ac_update_wave_progress_locked()` 跟随 `ACC_BM0_PNTR`（QEMU 无硬件时按系统时钟）；每流 shadow 缓冲 + `ac_rebuild_ring_from_shadows_locked()` 在 `PAUSE/RESET` 时仅清除 WaveOut 样本、保留 MIDI；`nt4_cs5536ac_dll.c`：仅在写入成功后记账，位置/排空轮询 `GET_HWPOS`。 |
| 测试证据 | 写失败期间位置 `F09_POS_ON_WRITE_ERR=0`、无 `WOM_DONE`；硬件游标冻结时 `F09_STALL_FREEZE_OK=1`；恢复后精确完成 17640 字节；MIDI 并发下重置前环峰值 `23999`、重置后 `0`，`F09_F12_ERRS=0`。 |
| 产物一致性 | `CS5536AC.SYS` 因 128 KiB shadow 增至约 147 KiB（压缩后对 `YLSETUP.EXE` 影响 <5 KB）。 |
| 残余风险 | 真机 AC'97 游标抖动需实测。 |
| 真机复核建议 | 播放 WAV 时暂停/继续/停止并同时播放 MIDI。 |

### `NT4-F10`（P2）：安装器在两次改名之间中断、回滚改名失败未报告

| 字段 | 内容 |
| --- | --- |
| 问题 | `dst→.old` 后进程中断会导致目标文件缺失；回滚 `MoveFile` 失败被忽略。 |
| 根因 | 无启动自愈；回滚结果未检查。 |
| 修复 | `ylsetup.c`：启动时 `recover_all_interrupted_targets()` 与 `/recover` 自愈；回滚失败时 `copy_raw_file_w` 兜底，仍失败则保留备份、写 `C:\DRV8089\ROLLBACK.TXT`、GUI 弹窗提示路径、`/silent` 退出码 `2`；`/fail:*` 仅测试版存在。 |
| 测试证据 | 中途崩溃 `F10_MIDRENAME_EXIT=3` → `/recover` 还原哨兵内容 `F10_RECOVER_OK=1`；替换与回滚双失败 `F10_ROLLBACK_FAIL_EXIT=2`、备份完整且报告文件生成、无 `PendingFileRenameOperations` 残留 `F10_BACKUP_REPORTED_OK=1`；随后正常安装完成升级，`F10_ERRS=0`。 |
| 产物一致性 | 正式版 `YLSETUP.EXE` 无 `fail:` 令牌（纯净门禁）。 |
| 残余风险 | 无。 |
| 真机复核建议 | 重复覆盖运行 `YLSETUP.EXE`。 |

### `NT4-F11`（P2）：EAPOL 应答发送失败前已提交密钥与状态

| 字段 | 内容 |
| --- | --- |
| 问题 | Msg 4/4、Group Msg 2/2 发送失败时已提交 `eapol_rc`、PTK/GTK 并进入 `CONNECTED`，AP 以相同 Replay Counter 重发时被当作重放丢弃。 |
| 根因 | 先提交后发送。 |
| 修复 | `rtl8187b.c` `wifi_handle_eapol`：解析/解包到局部变量 → 先 `wifi_send_data_llc` → 仅在成功后提交 `eapol_rc`、GTK、PTK（每个 ANonce 仅安装一次）与 `WIFI_STATE_CONNECTED`。 |
| 测试证据 | 模拟 AP（`F11VirtualAp`）：Msg 4/4 一次发送失败后驱动保持未连接且未装 PTK（`F11_HOLD_BEFORE_RETRY_OK=1`）；AP 同 RC 重发 Msg 3/4 后连接且 PTK 仅安装 1 次（`F11_SAME_RC_MSG3_RECOVER_OK=1`）；Group 2/2 一次失败后 AP 同 RC 重发即完成换钥（`F11_SAME_RC_GRP_RECOVER_OK=1`）；AP 统计 `msg3_same_rc_retries=1, grp1_same_rc_retries=1`。 |
| 产物一致性 | 注入钩子仅测试版存在，作用于加密前明文且只匹配 Msg 4/4（成对、Key Data 为空）与 Group 2/2。 |
| 残余风险 | 无。 |
| 真机复核建议 | 弱信号环境下连接 WPA2 路由器并观察组密钥更新。 |

### `NT4-F12`（P2）：WaveIn `RESET` 后旧会话数据混入新会话

| 字段 | 内容 |
| --- | --- |
| 问题 | 工作线程在 `REC_READ` 之后、写入缓冲区之前跨越 `RESET→START`，旧数据写进新缓冲。 |
| 根因 | 缺少会话代号。 |
| 修复 | `WID_INST.capture_gen` 在 `STOP/RESET/CLOSE` 时递增，工作线程写入前比对代号，不一致即丢弃。 |
| 测试证据 | 注入 90 ms 读后延迟跨越 `RESET+START`：新会话缓冲中旧幅值样本数 `F12_OLD_SESSION_BLEED=0`。 |
| 产物一致性 | 同 `F09`。 |
| 残余风险 | 无。 |
| 真机复核建议 | `SNDREC32.EXE` 快速录音/停止/新建。 |

### 二轮整改总览

| 编号 | 级别 | 状态 | QEMU 增量验证 |
| --- | --- | --- | --- |
| `NT4-F01` | P1 | 已修复并验证 | 通过（`F01_ERRS=0`） |
| `NT4-F02` | P1 | 已修复并验证 | 通过（`F02_ERRS=0`） |
| `NT4-F03` | P1 | 已修复并验证 | 通过（零重入/零错配 + 宿主内存核对） |
| `NT4-F04` | P1 | 已修复并验证 | 通过（`F04_ERRS=0` + 正式版纯净门禁） |
| `NT4-F05` | P1 | 已修复并验证 | 通过（`F05_ERRS=0` + 宿主扇区未改动） |
| `NT4-F06` | P1 | 已修复并验证 | 通过（`F06_ERRS=0`） |
| `NT4-F07` | P2 | 已修复并验证 | 通过（篡改拒绝停机） |
| `NT4-F08` | P2 | 已修复并验证 | 通过（零 `framebuf` 回退） |
| `NT4-F09` | P2 | 已修复并验证 | 通过（`F09_F12_ERRS=0`） |
| `NT4-F10` | P2 | 已修复并验证 | 通过（`F10_ERRS=0`） |
| `NT4-F11` | P2 | 已修复并验证 | 通过（`F03_F11_ERRS=0`） |
| `NT4-F12` | P2 | 已修复并验证 | 通过（`F09_F12_ERRS=0`） |
