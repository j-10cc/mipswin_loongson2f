# Lemote Yeeloong 8089B — 中文版 Windows NT 3.51 MIPS 完整项目交接与审查指南 (Handoff & Review Guide)

- **文档更新日期**：2026-11-30
- **目标硬件平台**：龙梦逸珑 **Lemote Yeeloong 8089B** 笔记本
  - **CPU**：龙芯 2F (`Loongson-2F`，797 MHz，MIPS III / MIPS64 兼容，64 KiB 4-way VIPT L1 I/D + 512 KiB 4-way L2 缓存，64 项联合 TLB)
  - **北桥 / PCI 主桥**：`Bonito64` (`0x1fe00000` 寄存器空间，`0x1fe80000` PCI 配置窗口，PCI DMA 窗口基址 `0x80000000`)
  - **南桥**：AMD Geode `CS5536` (`00:0e.0` ISA/GPIO/8259 PIC，`00:0e.2` IDE，`00:0e.3` AC'97 音频，`00:0e.4` OHCI 1.1，`00:0e.5` EHCI 2.0)
  - **板载核心外设**：Silicon Motion `SM712` 显卡 (`00:08.0`, `1024×600` LCD)、Realtek `RTL8139D` 有线网卡 (`00:07.0`)、NEC `uPD720102` USB 2.0 控制器 (`00:09.0/1/2`)、Realtek `ALC203` AC'97 Codec、ENE `KB3310B` EC (`0x1fd00380`)、Realtek `RTS5158` (`0bda:0158`) USB SD 读卡器、Realtek `RTL8187B` (`0bda:8189` + `RTL8225z2`) 内置 USB 2.0 802.11b/g 无线网卡
- **当前里程碑状态**：**M0、M1、M2（M2.1 有线网卡 + M2.2 音频 + M2.5 电源/EC）、M3（L1/L2 同色感知缓存，99% 同色 TLB 装填占比 + 全 PFN 一致性状态机）、M4（M4.1 OHCI/EHCI 双引擎 USB 栈 + M4.2 HID 无线复合键鼠与存储 + M4.3 板载 RTL8187B WPA2-PSK 无线网卡）及 M5（原生 NT 3.51 图形驱动安装程序 `YLSETUP.EXE` + 五选项卡控制中心 `YLPANEL.EXE`）已全部完成两轮发布前全栈审查加固、`G1`–`G4` 自动化门禁与真机验收定稿。**

---

## 1. 仓库目录结构与全量产物映射表

### 1.1 目录结构

| 路径 | 职责说明 |
|---|---|
| `src/build-all.sh` | **唯一顶层可复现构建入口**：默认从源码完整重构建并更新 `release/nt351/`，亦支持 `--candidate-dir <dir>` 与 `--check-only` 无副作用构建自检（含可执行 ELF 段零 `0x00000000` 机器字门禁） |
| `src/arc/` | 统一 ARC 引导固件、PMON2000 交接参数解析、Bonito64 / CS5536 VSA2 PCI 配置读写、SM712 板级初始化及 NT 内核/HAL 内存态热补丁（双中断路由、软关机、L1/L2 同色感知缓存、常驻 `IP7` 硬件看门狗）源码 |
| `src/drivers/` | 全部 NT 3.51 内核与 MME 硬件驱动 C 源码（`sm712`、`rtl8139`、`cs5536ac`、`ylpower`、`usb8089`、`rtl8187b`）及 `inf/*.INF` 安装清单 |
| `src/tools/` | 用户态配套工具源码：`gui/`（`ylsetup.c`、`ylpanel.c`、`ylpanel_backend.h`、`yl_win32_gui.h`）与 `cli/`（`actest.c`、`wavtest.c`、`ecctl.c`、`usbctl.c`、`wifictl.c`） |
| `src/nt-toolchain/` | 纯 Python PE/COFF 构建工具链（`build_nt_driver.py` 含 `.rsrc` 16 色图标生成与 `.bss` 文件体积裁剪、`pe.py`）、单文件自解压覆盖区打包器 (`pack_ylsetup.py`)、`specs/*.json` 导入符号表及 `ref/` 原版参考导入库 |
| `src/tests/` | **配套 `G1`–`G4` 可复现验证套件与日志**（`run_all.sh`、`test_g1_g2_boot_cache.py`、`test_g2_*.c`、`test_g3_qemu_smoke.py`、`test_g4_gui_suite.py`、`latest_gate_results.log`） |
| `release/nt351/` | **最终正式交付产物目录**（`Yeeloong8089B-NT351/` 精简 5 文件：`NT8089B.ELF`、`boot.cfg`、`YLSETUP.EXE` 单文件自解压安装包、`README.txt`、`SHA256SUMS`；另含 `Yeeloong8089B-NT351.zip` 与带符号表的 `nt8089b-debug.elf`） |
| `tools/qemu-8089b/` & `tools/qemu-sm712/` | 基于 QEMU 10.0.13 的 8089B 仿真测试夹具（`Loongson-2F-8089B` 64-TLB 补丁、`Bonito` INT0/IP2 补丁、`SM712` `1024×600` 设备模型） |
| `media/` | `desktop-nt351.qcow2`（已装好中文 NT 3.51 桌面的 QEMU 回归测试盘）与 `SM712-R7-SATA.img.gz`（8089B 中文文本安装源镜像） |
| `docs/` | 本项目交接指南 (`PROJECT_HANDOFF.md`)、8089B 硬件寄存器实测基线 (`8089b-hardware.md`)、两轮发布前审查与修复记录 (`8089b-pre-release-code-review-20261129.md`)、路线图与 M3/M4 定版记录 |

### 1.2 全量构建产物与源码对照表

| 阶段 | 产物文件 | 类型 | 对应核心源码 (`src/`) | 导入规范 (`src/nt-toolchain/specs/`) | 核心功能 |
|---|---|---|---|---|---|
| **M0 / M2 / M3 / M4** | `NT8089B.ELF` | MIPS3 ELF32 | `arc/pmon-m0-boot.c`, `pmon-m0-ecoff.c`, `pmon-m0-entry.S`, `pmon-m2-hal.c`, `pmon-m0-diag.c`, `pmon-coherency-2f.c` | `arc/Makefile` + `pmon-clean.ld` | ARC 引导双项菜单、只读预检热补丁、Bonito/CS5536 PCI 桥、IP6+IP2 中断、软关机、PFN 状态位图同色 L1/L2 缓存、IP7 看门狗 |
| **M1** | `SM712.SYS` | 视频微端口 | `drivers/sm712.c`, `sm712-nt351.h` | `sm712.json` | Silicon Motion SM712 `1024×600` 16-bit RGB565 (`60 Hz`) 显示驱动 |
| **M2.1** | `RTL8139.SYS` | NDIS 3.0 微端口 | `drivers/rtl8139.c` | `rtl8139.json` | 板载 Realtek RTL8139 (`10ec:8139`, `bonito_irq 37`) 10/100M 有线以太网驱动（4 槽 FIFO 背压与卡死自愈） |
| **M2.2** | `CS5536AC.SYS` | 内核音频驱动 | `drivers/cs5536ac.c` | `cs5536ac.json` | CS5536 ACC (`1022:2093`) PRD 环形 DMA + ALC203 48 kHz AC'97 音频驱动（支持硬件指针单调统计与 BM0 原地暂停/恢复） |
| **M2.2** | `CS5536AC.DLL` | 用户态 MME DLL | `drivers/cs5536ac_dll.c` | `cs5536ac_dll.json` | WinMM `wodMessage` 异步 WaveOut 驱动（独立后台工作线程、无溢出分相重采样、硬件进度 `WOM_DONE` 与无损 `Pause/Restart/Reset`） |
| **M2.2** | `ACTEST.EXE` / `WAVTEST.EXE` | Win32 CLI | `tools/cli/actest.c`, `wavtest.c` | `actest.json`, `wavtest.json` | 内核 AC'97 直通蜂鸣自检与标准 MME `waveOutWrite` 音频回放验证工具 |
| **M2.5 / M3** | `YLPOWER.SYS` | 内核 EC 驱动 | `drivers/ylpower.c` | `ylpower.json` | KB3310B EC 电池/温度/风扇/背光读写、跨驱动共享 EC 自旋锁、软关机/EC 重启接口与 M3 缓存遥测读取 |
| **M2.5 / M3** | `ECCTL.EXE` | Win32 CLI | `tools/cli/ecctl.c` | `ecctl.json` | 命令行电源状态、背光调节 (`0..8`)、M3 同色 TLB 装填遥测 (`ecctl cache`) 与关机/重启工具 |
| **M4.1 / M4.2** | `USB8089.SYS` | 内核总线+外设驱动 | `drivers/usb8089.c`, `usb8089_defs.h`, `usb8089_hcd.h`, `usb8089_hid.h`, `usb8089_msc.h` | `usb8089.json` (导出 5 个 URB API) | NEC + CS5536 EHCI 2.0 (IAA 门铃安全回收) / OHCI 1.1 (SOF 帧推进回收)、Hub、HID 键鼠、BOT 存储 (`S:/U:/V:`) |
| **M4.1 / M4.2** | `USBCTL.EXE` | Win32 CLI | `tools/cli/usbctl.c` | `usbctl.json` | USB 拓扑/HID 诊断、`NT8089B.ELF` 看门狗查看 (`usbctl diag`)、EHCI/OHCI 在线切换、FAT32 写时复制传输（LFN 校验读取 + 严格 `8.3` 写入） |
| **M4.3** | `RTL8187B.SYS` | NDIS 3.0 微端口 | `drivers/rtl8187b.c`, `rtl8187b_hw.h`, `rtl8187b_crypto.h` | `rtl8187b.json` (导入 `USB8089.SYS`) | 板载 `0bda:8189` RTL8187B + RTL8225z2 802.11b/g 无线驱动（Open / WEP / WPA2-PSK AES-CCMP + 标准 Group-TKIP + 48-bit 防重放 + EC 射频控制） |
| **M4.3** | `CLI/WIFICTL.EXE` | Win32 CLI | `tools/cli/wifictl.c` | `wifictl.json` | 无线扫描、PBKDF2 密钥派生与连接（支持隐藏 SSID）、EC 射频开关与开机自动重连管理（安装后归档于 `C:\DRV8089\CLI\` 备用） |
| **M5** | `YLSETUP.EXE` | Win32 GUI (单文件自解压) | `tools/gui/ylsetup.c`, `yl_win32_gui.h`, `nt-toolchain/pack_ylsetup.py`, `drivers/inf/*.INF` | `ylsetup.json` (`--icon setup`) | **逸珑 8089B 驱动安装程序**：内嵌 `YLPK8089`（LZSS + CRC32 校验）PE 覆盖区打包全部 17 个驱动/INF/控制中心/CLI 产物（~238 KB 单文件零外部依赖），支持 `MoveFileW` 原子升级在用映像、`FlushFileBuffers` + `RegFlushKey` 即时落盘、网卡 NCPA 引导、`C:\DRV8089\` INF/CLI 归档及 Unicode DDE 创建「逸珑 8089B」程序组 |
| **M5** | `YLPANEL.EXE` | Win32 GUI | `tools/gui/ylpanel.c`, `ylpanel_backend.h`, `yl_win32_gui.h` | `ylpanel.json` (`--icon panel`) | **8089B 控制中心**：原生 NT 3.51 3D 五选项卡管理套件（`电源`、`无线网络`、`USB` 含点击总线状态查看挂载拓扑详情弹窗及双栏 FAT32/FAT16 传输、`音频`、`高级` 含同色缓存遥测/常驻 IP7 看门狗/USB 键鼠状态/EC 寄存器读写 Dump） |

---

## 2. M0 ~ M4 各阶段完成工作详述

### 2.0 基础底座 M0：PMON 引导交接、ARC 固件、双中断路由与常驻诊断

1. **统一单文件引导器 (`NT8089B.ELF`)**：
   - 接管 PMON2000 环境，支持 `boot.cfg` / `set al (wd0,0)/NT8089B.ELF` 开机免人工干预自启；
   - 提供简洁 3 秒双项菜单：`[1] Windows NT 3.51 (Default)`（加载系统分区 `OSLOADER.EXE` 进入桌面）与 `[2] Windows NT 3.51 Setup`（存在安装源分区时显示，加载 `SETUPLDR` 进入简体中文文本安装）；
   - 在 `0x80200000` 低端物理内存构建符合 MIPS ARC 规范的 `SPB`（System Parameter Block）、固件向量表（FAT16/ISO9660 文件访问、键盘与 SM712 文本控制台）与硬件配置树（`ConfigurationRoot`）。
2. **HAL PCI 配置桥与双中断控制器扩展 (`arc/pmon-m2-hal.c`)**：
   - 在 `OSLOADER` 完成 `HAL.DLL` 与 `NTOSKRNL.EXE` 装载、跳转内核前，对内存态 `HAL.DLL` 注入板级扩展：
   - **PCI 配置空间 (`HalGetBusData` / `HalSetBusData`)**：实现 Bonito64 `pcimap_cfg` Type-0 / Type-1 配置周期，使原版仅认识 Jazz 内置总线的 NT 3.51 MIPS 完整枚举 Bus 0 PCI 设备；
   - **南桥 CS5536 USB 隐藏配置头交接**：CS5536 南桥通过 VSA2 虚拟配置机制暴露多Function设备，为避免干扰 NT 原版 PCI 探测，在引导阶段读取 `00:0e.4`（OHCI `1022:2094`）与 `00:0e.5`（EHCI `1022:2095`）64 字节配置头存入常驻共享页 `M0_DIAG->cs5536_cfg`，仅供 `USB8089.SYS` 精确消费；
   - **双中断路由**：
     - **CPU `IP6`** 承接 **Bonito PCI 中断**（`RTL8139` `bonito_irq 37`、`NEC USB` `bonito_irq 39` 等），在初始化阶段固定配置低电平有效极性（运行时严禁翻转 `BONITO_INTPOL`），并仅在 `< 40 µs` 紧循环且被抢占 `EPC` 未推进达 `16384` 次时触发真中断风暴硬件屏蔽保护；
     - **CPU `IP2`** 承接 **CS5536 双联 8259A PIC**（`i8042` 键盘 `IRQ 1`/触摸板 `IRQ 12`、IDE `IRQ 14`、AC'97/USB 共享电平触发 `IRQ 11`，显式置位 `0x4d1` `ELCR2` 电平模式）。
3. **常驻硬件看门狗与黑匣子 (`arc/pmon-m0-diag.c`, `0xa02ff000`)**：
   - 挂载龙芯 2F 独立硬件定时器中断 **CPU `IP7` (`CLOCK2_LEVEL = 28`)** 及 `KeBugCheckEx` 钩子；
   - 从被中断栈帧 `KTRAP_FRAME + 0x114` 读取真实被抢占 `OldIrql`（排除 `KiIdleLoop` `NT+0x958b8..0x95928` 的正常空闲态 `IRQL 2`），当检测到真实高 IRQL (`>= 2`) 自旋卡死持续 ~3.5 秒、发生蓝屏 BugCheck、外接键盘连按 3 次 `ScrollLock` 或运行 `usbctl diag show` 时，直接在 SM712 顶部 52 行安全显存区内绘制包含 `EPC/RA` 模块相对偏移（`NT+` / `HAL+` / `USB+` / `ELF+`）、Bonito/8259 中断状态与驱动面包屑的红底诊断横幅。

---

### 2.1 阶段 M1：Silicon Motion SM712 原生高彩显示驱动 (`SM712.SYS`)

- **目标**：替代 VGA 16 色标准模式，驱动逸珑 8089B 内屏面板原生分辨率。
- **实现要点 (`nt-toolchain/sm712.c`, `M1_Display/SM712.INF`)**：
  - 通过 PCI 配置空间定位 `126f:0712`（`00:08.0`），结合 PMON 已点亮的 `1024×600` 60 Hz 面板时序，编程 SM712 扩展寄存器切换至 **16-bit RGB565 (`5:6:5`，65,536 色，行跨度 `2048` 字节)** 线性帧缓冲模式；
  - 向 NT 3.51 原版 `FRAMEBUF.DLL` 暴露 `1024×600×16bpp`（显存大小 `1,228,800` 字节 = `0x12C000`，严格小于 `2 MiB`），GUI 渲染稳定流畅且控制面板显示小程序可正常查看模式信息。
- **配套工具链 (`nt-toolchain/build_nt_driver.py`)**：
  - 从零实现针对 NT 3.51 MIPS 的 ELF32 -> PE/COFF 转换器：支持多 DLL 导入表 `.idata`、可选导出表 `.edata`、MIPS `REFHI/REFLO` (`kind 4/2`) 与 `JMPADDR` (`kind 5`) 基址重定位块 `.reloc`（自动与 `ld` 三组异基址链接比对校验）、以及自动扫描函数序言生成符合 NT MIPS 异常处理规范的 `.pdata` 展开表与 PE 校验和。

---

### 2.2 阶段 M2 & M2.5：有线以太网、AC'97 音频与笔记本 EC 电源管理

1. **M2.1 有线网卡驱动 (`RTL8139.SYS` + `OEMNADRL.INF`)**：
   - 遵循 NDIS 3.0 微端口规范驱动板载 `10ec:8139`（Slot 7，`bonito_irq 37`）；
   - 读取 Bonito `pcimap_cfg` 计算物理内存至 PCI 总线主控 DMA 地址偏移（`dma_bus = phys | 0x80000000`），通过 `KSEG1` 无缓存窗口访问 `64 KiB` 环形接收缓冲与 4 槽 FIFO 发送环（维护 `tx_head/tx_tail/tx_inflight`，满 4 槽返回 `NDIS_STATUS_RESOURCES` 并在 `TOK/TABT` 收割后通知 `NdisMSendResourcesAvailable`，`RtlCheckForHang` 检测超时卡死自动软复位）；
   - 遵循**先屏蔽 `RTL_IMR` 硬件中断并刷写 PCI Posted Write，再调用 `NdisMRegisterInterrupt`，最后开中断**的顺序，ISR 内确认并屏蔽中断后转入 `RtlHandleInterrupt` DPC 调 `EthFilterDprIndicateReceive`。
2. **M2.2 板载 AC'97 音频栈 (`CS5536AC.SYS` + `CS5536AC.DLL` + `ACTEST.EXE` / `WAVTEST.EXE`)**：
   - **内核态 (`cs5536ac.c`)**：驱动 CS5536 Audio Controller (`1022:2093`) Bus Master 0，构建循环自指 PRD 描述符表（`EOT/JMP` 闭合环）驱动 `64 KiB` PCM DMA 缓冲（写指针前瞻清零静音防回声）；通过 AC-Link 寄存器唤醒并配置 `ALC203` Codec 主音量/PCM 增益与 `48 kHz` 定频输出；公开硬件实时 DMA 累积消费字节数 (`ACC_BM0_PNTR`) 查询，并严格按 AMD CS5536 手册 §6.3.2.7 使用 `BM_CTL_PAUSE = 0x03` (`11b`) 实现运行态原地暂停与 `0x01` 原地续播 (`RR12`)；
   - **用户态 MME (`cs5536ac_dll.c`)**：实现标准 NT 3.51 多媒体驱动入口 `DriverProc` 与异步 `wodMessage`（`WODM_WRITE` 立即入队返回、`WODM_CLOSE` 未播完返回 `WAVERR_STILLPLAYING`、`WODM_PAUSE/RESTART` 无损冻结/续播、`WODM_RESET` 停止 DMA 并按序派发全部 `WOM_DONE`、`WODM_GETPOS` 硬件单调进度），采用无 32 位移位溢出的 `(in_idx, frac_q12)` 分相线性插值重采样器；真实硬件 (`hw_present != 0`) 与无硬件仿真后端 (`sim_backend`) 严格隔离，真实硬件路径仅凭可靠硬件消费量推进（停滞时绝不改用墙钟冒充完成，持续停滞 `>= 2000 ms` 或写/查询失败锁存 `io_error` 后一次性排空队列防调用线程永久阻塞），按 `WriteFile` 实际写入字节更新 `submitted_out_bytes` 并续写短写余量 (`RR13`)；
3. **M2.5 笔记本电源与 KB3310B EC 管理 (`YLPOWER.SYS` + `ECCTL.EXE` + `arc/pmon-m2-hal.c`)**：
   - **自动软关机断电**：在 HAL 扩展中接管 `HalReturnToFirmware`，当 NT 执行“关闭计算机”进入停机阶段时，按逸珑 8089B `yl2f89_shutdown` 时序操作龙芯 2F GPIO0 输出低电平直接切断整机电源；
   - **EC 监控与跨驱动互斥 (`ylpower.c`, `ecctl.c`)**：映射 `0x1fd00380` EC 高地址索引端口（`+1=HIGH, +2=LOW, +3=DATA`），通过 `M0_DIAG->ec_lock_kseg0` 暴露的常驻 `KSEG0` 自旋锁 + `CP0 Status.IE` 临界区与 `RTL8187B.SYS` 严格串行化访问，支持电池/温度/风扇/背光读写及 EC 硬件冷重启。

---

### 2.3 阶段 M3：龙芯 2F L1 + L2 Write-Back 缓存加速与同色感知 TLB

- **问题背景**：龙芯 2F 的 `64 KiB` 4-way L1 I/D 缓存每路大小为 `16 KiB`，而 Windows NT 3.51 MIPS 页大小为 `4 KiB`。这意味着采用 VIPT（虚索引实标签）寻址时，`VA[13:12]` 与 `PA[13:12]`（“页颜色”）若不一致，或同一物理页同时存在 `CCA=3` 与 `CCA=2`（DMA/异色）映射，会产生缓存别名不一致导致内存/页表损坏。
- **M3.2 完整解决方案 (`arc/pmon-m0-entry.S`, `pmon-m0-boot.c`, `pmon-coherency-2f.c`)**：
  1. **硬件缓存启用**：引导阶段初始化 64 KiB L1 I/D 与 512 KiB L2 标签，将 `CP0 Config.K0` 设为 `3`（`KSEG0` Write-Back 可缓存）；
  2. **全路径同色感知 TLB 拦截与全 PFN 状态位图 (`m3_pfn_uncached`)**：接管 NT 内核全部 TLB 装填路径（快速路径 `KiTbMiss` 与慢速 `tlbwi/tlbwr` 蹦床），逐页检查每个有效 PTE (`EntryLo0` / `EntryLo1`)：
     - **物理边界前置强约束**：在颜色与模式分支之前优先判定 `PA >= 0x10000000`（MMIO/PCI/VRAM）及 `0x002ff000`（`M0_DIAG` 共享页），无条件强制 `CCA=2`（Uncached）；
     - **跨色或显式无缓存 (`CCA != 3`) 统一升级 (`RR02`)**：`m3_tlb_wi_common` / `m3_tlb_wr_common` 全程屏蔽 `CP0 Status.IE` 保护蹦床上下文；任何合法 RAM PFN（`PA < 256 MiB` 且非 `0x02ff`）只要请求映射为异色或显式非 `CCA=3`（如 `MmMapIoSpace(..., FALSE)` 建立的 `CCA=2` 映射），均进入 `m3_promote_pfn_uncached` 在 `8 KiB` `m3_pfn_uncached` 位图中置位（首次 `0->1` 保存 64 位寄存器上下文，刷清 L1 四色页、L1-I + `DiagI`、`KSEG0` L1/L2，并扫描全部 64 个 JTLB 槽位将含兄弟页在内的同 PFN `CCA=3` 活动映射原地降级为 `CCA=2`；已在位图中的重复装填直接跳过整页刷洗）；
     - **安全回收、`HalFlushDcachePage` 参数契约与移位页颜色兼容 (`RR01`)**：兼容 NT 3.51 内核移位页颜色 `((color & 7) << 12)` 与原始 `0..3` 索引；`m3_hal_flush_dcache_page(ColorVa, PageFrame, Length)` 严格从 `$a1` 取 `PageFrame`、`$a2` 取 `Length` 且**绝不修改 `m3_pfn_uncached`**；`m0_zero_page` 对同色且不在 `m3_pfn_uncached` 中的干净页走 `KSEG0` 高速清零（避免桌面空闲 `MmZeroPageThread` 触发数千万次缓存与 `KSEG1` 总线风暴），对异色或无缓存页执行四色刷清并通过 `m3_reclaim_pfn_if_unmapped(PageFrame)` 全 64 槽 JTLB 扫描确认零残留有效 (`V=1`) 映射后才清除 `m3_pfn_uncached[PFN]`；
  3. **完整接管 HAL 全部 9 个缓存维护导出**：
     覆盖 `HalSweepDcache`、`HalSweepIcache`、`HalSweepDcacheRange`、`HalSweepIcacheRange`、`HalChangeColorPage`、`HalFlushIoBuffers`、`HalFlushDcachePage`、`HalPurgeDcachePage`、`HalPurgeIcachePage`；全刷数据缓存时严格遵循龙芯 2F **先刷 64 KiB L1 D-Cache (`cache 0x01`)、再刷 512 KiB L2 (`cache 0x03`)** 的顺序；
  4. **遥测指标**：`ecctl cache` 报告 TLB 装填同色路径占比（`same_color_rate`，真机桌面负载约 **99%**；注：该指标反映同色可缓存 TLB 装填比例，不等同于硬件 L1/L2 缓存命中率）。

---

### 2.4 阶段 M4：USB 1.1/2.0 协议栈、无线复合键鼠、存储与板载 RTL8187B Wi-Fi

1. **M4.1 双引擎 USB 1.1/2.0 主机控制器栈 (`usb8089_hcd.h`, `usb8089.c`)**：
   - 同时管理逸珑 8089B 板载 **NEC uPD720102** (`00:09.0` OHCI、`00:09.1` OHCI、`00:09.2` EHCI，`bonito_irq 39`) 与 **CS5536** (`00:0e.4` OHCI、`00:0e.5` EHCI，`IRQ 11`)；
   - 实现 EHCI 1.0 高速 (`480 Mbps`) 异步圆环队列与周期帧表：异步 QH 摘链后进入 `PIPE_STATE_UNLINKING`（无待摘链管道时 `100 Hz` 定时器零 MMIO 快速返回），通过内联 `CP0 Status.IE` 硬件中断屏蔽与 `Usb8089Isr` 原子串行化敲响 **Interrupt on Async Advance (`IAA`) 门铃**（严禁调用跨段 `KSEG0 -> KSEG2` `jalr` 的 `KeSynchronizeExecution` 以规避龙芯 2F BTB 总线死锁）并在 ISR 完成时自动串联下一批待回收管道（`RR04`），OHCI 则等待 `OHCI_FMNUMBER` SOF 帧硬件推进确认；
   - **DMA 硬件所有权隔离 (`RR03`)**：废除一切基于重试计数的超时强制释放；同步传输超时、异步管道超时、控制器停机/复位或驱动卸载 (`Usb8089Teardown`) 时，只要硬件未确认摘链/停机（EHCI `HCHalted=1` 或 OHCI `HCR=0` 且脱离 `OPERATIONAL`），立即转入 `PIPE_STATE_QUARANTINED` / `hc->dma_quarantined = 1` 并永久扣留连续 DMA 内存（绝不调用 `MmFreeContiguousMemory`）；
   - **设备句柄代数绑定 (`RR05`)**：`Usb8089FindDevice` 返回句柄在位 `[30:5]` 编码 26-bit 非零枚举代数、位 `[4:0]` 编码槽位 `1..16`（位 `31` 专用于 `YL8187SIM` 仿真标识），所有同步/异步传输与取消入口均在 `xfer_lock`/`async_lock` 内二次核验 `(expected_gen, hc_idx, usb_addr)`。
2. **M4.2a USB HID 键盘与鼠标 (`usb8089_hid.h`)**：
   - 在 `HARDWARE\DEVICEMAP` 注册附加虚拟端口 `\Device\KeyboardPortN` 与 `\Device\PointerPortN`（开启 `ConnectMultiplePorts=1`），与笔记本内置 PS/2 键盘触摸板并存热插拔；
   - 实现完整 **HID 1.11 Application Collection 作用域解析器**（支持 6KRO 数组与 1-bit NKRO 位图键盘报告及 8/12/16-bit 鼠标报告）。
3. **M4.2b USB 大容量存储与板载读卡器 (`usb8089_msc.h` + `USBCTL.EXE`)**：
   - 实现 USB Mass Storage Bulk-Only Transport (`BOT`) + SCSI 透明命令集；`S:` 固定预留给板载 `0bda:0158` SD 读卡器，`U:`、`V:` 动态分配给外接 U 盘；`usb_msc_exec_scsi` 独立跟踪传输层实收字节 `data_act` 与 `dCSWDataResidue`，拒绝 `residue > data_len` 或 `data_len - residue > data_act` 虚报完成（`RR08`）；
   - `DO_DIRECT_IO` 读写按 `Mdl->PfnArray` 逐物理页刷新四色 L1 D-Cache、`KSEG0` L1/L2 与 L1 I-Cache + `DiagI`，确保跨页/异色缓冲及 U 盘直接运行 `.EXE` 的缓存一致性；
   - **`USBCTL.EXE` FAT32 引擎与介质代数租约 (`RR06`, `RR07`, `RR09`)**：每个存储槽位维护单调递增 `media_gen` 与 MBR/VBR FNV-1a 卷签名 `vol_sig`（`UNIT ATTENTION`、拔卡、`eject`、`rescan` 立即撤销 `raw_lock_fo` 并递增 `media_gen`）；`cmd_push` 先获取绑定 `locked_gen` 的 `IOCTL_USB8089_RAW_LOCK` 再读取 BPB，写盘无条件失效 FAT 扇区缓存，任何镜像 FAT 表写失败立即回滚已改镜像并逐份读回核对，目录项提交状态不明时重新读回目录扇区确认绝不误释放已提交新簇链；`eject`/`mode`/`sync` 执行前先检查宿主机卷缓存刷写结果。
4. **M4.3 板载 Realtek RTL8187B 无线网卡与 WPA2-PSK 协议栈 (`RTL8187B.SYS` + `WIFICTL.EXE` + `OEMNADWL.INF`)**：
   - **硬件与射频层 (`rtl8187b_hw.h`)**：1:1 移植上游 Linux `rtl8187` 驱动对 `0bda:8189` + `RTL8225z2` 的初始化序列，通过跨驱动共享自旋锁联动 `KB3310B` EC `0xF4FA` 射频开关；`Rtl8187Halt` 通过 `ETHREAD` 对象引用等待工作线程确定性退出；
   - **密码学与 802.11i 协议层 (`rtl8187b_crypto.h`, `rtl8187b.c`)**：纯 C 实现 `WEP-40/104`、`AES-128-CCMP` 与符合 IEEE 802.11-2012 标准的混合路由器 `Group-TKIP` 接收解密（全 256 项 `g_tkip_sbox` 经 GF($2^8$) 独立推导核验含 `0xBC = 0xCAAF` `RR11`、修正 Phase-1 `u16` 奇偶索引、校验 `WEPSeed` 与 `GTK[16..23]` `Michael MIC`）；实施解密输出缓冲区容量边界检查、单播按 QoS TID / 组播按 KeyID 的 48-bit `PN/TSC` 防重放窗口、以及 `wifi_install_gtk_slot` 相同 GTK 重装幂等防重放水位保持（`RR10`）。
   - **NDIS 3.0 与侧带控制**：向 `TCPIP.SYS` 暴露标准 `802.3` 以太网接口（通过 GBK+CRLF 编码的 `OEMNADWL.INF` 安装，支持 DHCP 与静态 IP，与 `RTL8139.SYS` 并存），同时在 `NdisMRegisterMiniport` 之后安全桥接 `DriverObject->MajorFunction` 暴露 `\\.\RTL8187B` 供 `YLPANEL.EXE` / `CLI/WIFICTL.EXE` 交互，并支持在 `\Registry\Machine\System\CurrentControlSet\Services\Rtl8187b\Parameters\SavedProfile` 持久化配置实现冷启动自动重连。

---

### 2.5 阶段 M5：原生 Windows NT 3.51 图形驱动安装程序与 8089B 控制中心 (`YLSETUP.EXE` + `YLPANEL.EXE`)

1. **工具链扩展 (`nt-toolchain/build_nt_driver.py`, `nt-toolchain/ref/*.dll`)**：
   - 从原版中文 Windows NT 3.51 MIPS 系统镜像提取生成 `USER32.DLL`、`GDI32.DLL`、`ADVAPI32.DLL`、`COMDLG32.DLL` 纯导出符号参考库，并在 `build_nt_driver.py` 新增 `--icon {setup,panel}` PE32 `.rsrc` 32×32 16 色原生图标生成。
2. **「逸珑 8089B 驱动安装程序」(`YLSETUP.EXE`, `nt-toolchain/ylsetup.c`)**：
   - 原生 1995 NT 3.51 立体 3D 界面，支持一键勾选安装 `SM712` 显示驱动、`CS5536 AC'97` 音频驱动、`KB3310B` 电源与软关机驱动、`USB 1.1/2.0` 驱动、`RTL8139 + RTL8187B` 有线/无线网卡驱动，以及 `控制中心 + 程序组`；
   - **安全原子升级与落盘保证**：覆盖已映射运行的 `.SYS` / `.DLL` 前先通过 `MoveFileW` + `MOVEFILE_DELAY_UNTIL_REBOOT` 将旧映像改名移开，规避 NT 3.51 活动 `ImageSectionObject` 截断新文件导致校验和不符，随后对所有目标文件与 `HKEY_LOCAL_MACHINE` 执行 `FlushFileBuffers` + `RegFlushKey`；
   - **网卡 NCPA 引导与程序管理器群组**：自动预置 `%SystemRoot%\System32\OEMNADRL.INF` 与 `OEMNADWL.INF` 并提供「网络配置...」一键调起 `control.exe ncpa.cpl`；通过 Unicode DDE (`CP_WINUNICODE`) 向 `PROGMAN.EXE` 自动创建 **「逸珑 8089B」** 程序组及快捷图标（原命令行工具统一归档至 `CLI/` 备用）。
3. **「8089B 控制中心」(`YLPANEL.EXE`, `nt-toolchain/ylpanel.c`, `ylpanel_backend.h`)**：
   - 五选项卡集成全部配置与诊断能力：
     - **`电源`**：AC/充电状态、电池电量分段条与 mAh、端电压/电流、CPU 温度、风扇状态、0–8 级背光调节，以及带确认保护的软关机断电与 EC 硬件重启；
     - **`无线网络`**：硬件射频开关、后台线程 1–13 信道扫描、开放/WEP/WPA2-PSK（含隐藏网络）异步连接、开机自动重连配置保存与清除；
     - **`USB`**：顶部总线状态栏（点击弹出 **「USB 总线控制器与挂载设备详情」** 树状拓扑窗口）、`EHCI+OHCI` / `OHCI 1.1` 模式切换（带卷缓存刷写门控）、「重新加载」、`S:/U:/V:` 槽位选择与安全弹出，以及复用 `RAW_LOCK` 双 FAT 事务回滚引擎的双栏 `FAT32/FAT16` 文件管理器；
     - **`音频`**：ALC203 Codec 与 MME 状态、`IRQ` / 已播字节统计、440Hz+880Hz 内核蜂鸣测试，以及标准 `GetOpenFileNameW` WAV 文件异步播放、实时硬件 DMA 进度条与原地暂停/继续/停止；
     - **`高级`**：整合龙芯 2F M3.2 同色感知缓存遥测、常驻 CPU `IP7` 硬件看门狗状态与顶部显存诊断横幅开关、USB 键鼠 HID 在线状态与原始 8 字节报告，以及带警告确认的 KB3310B EC 寄存器读写与 64 字节十六进制 Dump。

---

## 3. 真机验证定版铁律与关键踩坑记录（Code Review 必读红线）

后续任何重构、优化或补丁审查时，**严禁破坏以下经 8089B 真机反复验证确立的硬件/内核红线**：

1. **【红线 1】SM712 显存映射严禁超过 `2 MiB`**
   - 真机实证：SM712 (`00:08.0`) 在开启龙芯 2F L1/L2 缓存后，若将显存映射从 `1024×600×2 = 1.17 MiB (0x12C000)` 扩大至 `2.34 MiB / 4 MiB`（如尝试 32bpp），会触发 8089B 物理总线级死锁（连键盘 `CapsLock` 硬件中断都完全停止响应）。必须固定保持 `1024×600` 16-bit RGB565 定版。
2. **【红线 2】龙芯 2F L1/L2 缓存刷写顺序、页颜色一致性与 `KSEG0` 直映窗口硬约束 (`RR01`, `RR02`)**
   - 全清缓存必须**先刷 64 KiB L1 D-Cache (`cache 0x01`)，再刷 512 KiB L2 (`cache 0x03`)**，颠倒顺序会导致 L1 脏行漏刷至内存；
   - **硬件架构边界（`KSEG0` 直映不经 TLB）**：MIPS `KSEG0` (`0x80000000..0x9fffffff`) 受 `CP0 Config.K0 = 3` 全局控制，不经过 JTLB，因此 `m3_pfn_uncached` 位图只能将所有经 TLB 的虚拟映射强制降级为 `CCA=2`，**无法在硬件上单独阻止 CPU 通过 `KSEG0` 直映地址抓取缓存行**。全栈所有物理连续 DMA 缓冲（`RTL8139.SYS`、`CS5536AC.SYS`、`USB8089.SYS`）必须严格遵守三条契约：
     1. `MmAllocateContiguousMemory` 返回 `KSEG0` 指针后，在首次交给硬件或切入 `KSEG1` 前，**立即对其完整 `KSEG0` 范围逐 32B cacheline 执行 `cache 0x15`（L1 Hit_WriteBack_Inv_D）+ `cache 0x17`（L2 Hit_WriteBack_Inv_S）+ `sync`**，排空池分配器遗留脏行；
     2. DMA 存续期内 CPU **严禁再解引用 `dma_va` (`KSEG0`)**，所有描述符与负载读写仅经 `KSEG1` (`0xa0000000 | phys`) 完成；
     3. 释放回 NT 池前必须确认硬件 DMA 已可靠停机（若控制器停机超时则永久 Quarantine 扣留该块内存，绝不调用 `MmFreeContiguousMemory`）；散列 MDL 缓冲则必须在传输前后完整走 `HalFlushIoBuffers` / `usb_msc_sync_mdl_caches` 逐页刷清四色 L1 + `KSEG0` L1/L2。
3. **【红线 3】Loongson-2F 硬件分支预测勘误、跨段 `jalr` 禁令与无 `libgcc` 独立编译**
   - 所有 MIPS 目标代码必须携带 `-Wa,-mfix-loongson2f-nop`（引导汇编另加 `-mfix-loongson2f-jump`）规避龙芯 2F BTB 跨空间预测死机勘误；
   - **严禁在高频路径调用 `NTOSKRNL!KeSynchronizeExecution`**：真机实证 `NTOSKRNL+0x76590` 处的原版 `jalr $t0`（延迟槽为原始 `0x00000000`）从 `KSEG0` (`0x803xxxxx`) 间接跳入 `KSEG2` (`0xFCxxxxxx`) 驱动回调时，在桌面静置高频定时器下会触发龙芯 2F BTB 投机取指物理总线死锁（`CapsLock` 与 `IP7` 看门狗同时无响应）；单核 2F 上与设备 ISR 的短临界区同步统一使用内联 `CP0 Status.IE` 保存/屏蔽（配合安全 NOP `or $1,$1,$0`）；
   - NT PE 驱动以 `-ffreestanding -mips3 -mabi=32` 独立链接（不链接 `libgcc`/`libc`），严禁引入隐式 64 位变长移位/乘除辅助函数（`__lshrdi3` 等）或大结构体直接赋值产生的隐式外部 `memcpy` 调用。
4. **【红线 4】IRQL 分层纪律与中断初始化时序**
   - 严禁在 `DISPATCH_LEVEL`（如 NDIS `MiniportSend`、DPC、Timer）调用同步阻塞的 USB 控制/批量传输（`KeWaitForSingleObject`）或执行长耗时密码学循环；`RTL8187B.SYS` 必须保持“自旋锁内存环入队 (`< 3 us`) + `PASSIVE_LEVEL` 工作线程加解密/USB I/O”的异步解耦架构；
   - PCI/ISA 共享电平中断驱动（`RTL8139`、`CS5536AC`、`USB8089`）必须**先在硬件寄存器屏蔽中断源并清除挂起位，完成 `IoConnectInterrupt` / `NdisMRegisterInterrupt` 注册后，再开启设备中断使能**，防止注册瞬间共享中断风暴死锁。
5. **【红线 5】NDIS 3.0 无中断微端口与双网卡路由特性**
   - 未调用 `NdisMRegisterInterrupt` 的纯定时器/工作线程型 NDIS 3.0 微端口（如 `RTL8187B.SYS`），其 `NDIS30_MINIPORT_CHARACTERISTICS` 中的 **`DisableInterruptHandler` 与 `EnableInterruptHandler` 必须保持为 `NULL` (`0`)**；若填入非空空函数，NT 3.51 `NDIS.SYS` 的周期 `ndisMWakeUpDpc` (`NDIS+0xCA18`) 会无条件解引用空的 `Miniport->Interrupt` 触发 `STOP 0x0A`；
   - 向 `NDIS.SYS` 上报以太网收包 (`EthFilterDprIndicateReceive`) 必须在 `NdisMInitializeTimer` / `NdisSetTimer` 回调上下文中执行（此时 `NDIS.SYS` `ndisMTimerDpc` 已自动持有 `MiniportBlock->Lock`）；
   - **已知原版系统行为**：NT 3.51 (NDIS 3.0) 无网线插拔感知（Media Sense）。双网卡共存且不插有线网线使用纯 Wi-Fi 时，应将有线网卡 `RTL8139` 设为 DHCP（未插线开机 IP 为 `0.0.0.0` 不占路由；若热拔网线可执行 `ipconfig /release Rtl81391`），或在「控制面板 -> 网络 -> 绑定」中将 `RTL8187B` 调至 `RTL8139` 之上。

---

## 4. 建议的 Code Review 检查清单 (Reviewer Checklist)

供接手审查的 Agent 按模块核验：

1. **可复现构建与一键门禁核验**：
   - 运行 `./src/build-all.sh`，确认 `src/arc/` 与全部 14 个 PE 目标在 `-Wall -Wextra -Werror` 下零警告编译通过，`.reloc` 三组基址重定位自检、`.pdata` 序言展开自检与 `.rsrc` 图标资源生成全部通过；
   - 进入 `release/nt351/Yeeloong8089B-NT351/` 执行 `shasum -a 256 -c SHA256SUMS`，确认全部 21 个正式发布文件校验一致（根目录 `NT8089B.ELF`、`boot.cfg`、`YLSETUP.EXE`、`YLPANEL.EXE`、`README.txt`，各驱动目录与 `CLI/` 备用工具集）；
   - 直接运行配套门禁套件 `./src/tests/run_all.sh --with-qemu`，复核 `G1` 静态机器码门禁、`G2` 五组宿主/MIPS III 真机指令流单测（覆盖 `B01`–`B02`、`R01`–`R21`、`RR01`–`RR13`）、`G3` QEMU-8089B 双模式（桌面 `1024×600` + 中文安装程序）冒烟回归，以及 `G4` 双阶段桌面 `YLSETUP.EXE` 一键安装、重启持久化「逸珑 8089B」程序组与 `YLPANEL.EXE` 五选项卡/USB 拓扑弹窗实机回归。
2. **M0 / M3 引导与内核层 (`arc/`)**：
   - 检查 `arc/pmon-m0-boot.c`、`pmon-m0-entry.S`、`pmon-coherency-2f.c`：核对同色判断位掩码 `(va ^ pa) & 0x3000`、异色降级前的 `KSEG0` L1+L2 写回失效、以及 9 个 HAL 缓存函数的 L1->L2 顺序；
   - 检查 `arc/pmon-m2-hal.c` 与 `pmon-m0-diag.c`：核对 Bonito `IP6` / 8259 `IP2` 中断分发与 EOI 顺序、CS5536 `00:0e.4/5` 配置头缓存边界、以及 `IP7` 看门狗对 `KTRAP_FRAME + 0x114` `OldIrql` 的读取与 `2 MiB` 内显存横幅绘制边界。
3. **M1 / M2 / M2.5 板载驱动 (`nt-toolchain/sm712.c`, `rtl8139.c`, `cs5536ac*.c`, `ylpower.c`)**：
   - 核对 `sm712.c` 帧缓冲映射长度 (`0x12C000 < 2 MiB`)；
   - 核对 `rtl8139.c` 与 `cs5536ac.c` 的 Bonito PCI DMA 偏移 (`bonito_pcimap_cfg`)、中断屏蔽/解屏蔽闭合性，以及 `cs5536ac_dll.c` WaveOut 缓冲生命周期与重采样边界；
   - 核对 `ylpower.c` 对 `0x1fd00380` EC 端口访问的 `sync` 屏障与微秒延时。
4. **M4 USB 协议栈与 RTL8187B Wi-Fi (`nt-toolchain/usb8089*.c/h`, `rtl8187b*.c/h`, `usbctl.c`, `wifictl.c`)**：
   - 核对 `usb8089_hcd.h` 中 EHCI `ahead->horiz_link` 在同步与异步传输间的 `async_lock` 保护、4 KiB 页对齐 DMA 缓冲边界、以及热插拔拔出时 `usb_detach_device` 对异步管道的清理；
   - 核对 `usb8089_hid.h` 中 1-bit NKRO 位图与 6KRO 数组的键码转换及 `12/16-bit` 鼠标符号扩展；
   - 核对 `usb8089_msc.h` 空槽快速返回路径与 MDL 读完成后的 L1 I/D 缓存刷新；
   - 核对 `rtl8187b_crypto.h`（`PBKDF2`/`PRF-512`、`RFC 3394` Key Unwrap、`AES-128-CCMP` Nonce/AAD 掩码、`WEP`、`Group-TKIP`）与 `rtl8187b.c`（`RX_INCLUDES_FCS` 减 4 字节处理、EAPOL 四次握手 MIC 校验、IRQL 隔离及 `OEMNADWL.INF` GBK+CRLF 编码）。
