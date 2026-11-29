# Lemote Yeeloong 8089B — 中文版 Windows NT 3.51 MIPS 完整项目交接与审查指南 (Handoff & Review Guide)

- **文档更新日期**：2026-11-29
- **目标硬件平台**：龙梦逸珑 **Lemote Yeeloong 8089B** 笔记本
  - **CPU**：龙芯 2F (`Loongson-2F`，797 MHz，MIPS III / MIPS64 兼容，64 KiB 4-way VIPT L1 I/D + 512 KiB 4-way L2 缓存，64 项联合 TLB)
  - **北桥 / PCI 主桥**：`Bonito64` (`0x1fe00000` 寄存器空间，`0x1fe80000` PCI 配置窗口，PCI DMA 窗口基址 `0x80000000`)
  - **南桥**：AMD Geode `CS5536` (`00:0e.0` ISA/GPIO/8259 PIC，`00:0e.2` IDE，`00:0e.3` AC'97 音频，`00:0e.4` OHCI 1.1，`00:0e.5` EHCI 2.0)
  - **板载核心外设**：Silicon Motion `SM712` 显卡 (`00:08.0`, `1024×600` LCD)、Realtek `RTL8139D` 有线网卡 (`00:07.0`)、NEC `uPD720102` USB 2.0 控制器 (`00:09.0/1/2`)、Realtek `ALC203` AC'97 Codec、ENE `KB3310B` EC (`0x1fd00380`)、Realtek `RTS5158` (`0bda:0158`) USB SD 读卡器、Realtek `RTL8187B` (`0bda:8189` + `RTL8225z2`) 内置 USB 2.0 802.11b/g 无线网卡
- **当前里程碑状态**：**M0、M1、M2（M2.1 有线网卡 + M2.2 音频 + M2.5 电源/EC）、M3（L1/L2 同色感知缓存 99% 命中率）、M4（M4.1 OHCI/EHCI 双引擎 USB 栈 + M4.2 HID 无线复合键鼠与存储 + M4.3 板载 RTL8187B WPA2-PSK 无线网卡）已全部通过 8089B 真机实测验收并定版！**

> **分支并行说明**：当前工作树同时包含 `feature/nt4` 分支的独立预研产物（`docs/nt4-*`、`media/nt4/`、`tools/nt4/`、`release/NT4-MIPS-Chinese-Display*`），与本文档所述的 **8089B 中文版 NT 3.51 全栈移植工程** 互不干扰，Review 时请按各自目录边界区分。

---

## 1. 仓库目录结构与全量产物映射表

### 1.1 目录结构

| 路径 | 职责说明 |
|---|---|
| `build-all.sh` | **唯一顶层可复现构建入口**：从源码一键重编译 `NT8089B.ELF` + 全部 12 个 NT 3.51 MIPS 内核驱动 / MME DLL / CLI 工具，更新 `SHA256SUMS` 并生成 `release/Yeeloong8089B-NT351.zip` |
| `arc/` | 统一 ARC 引导固件、NT 内核/HAL 内存态热补丁（PCI、双中断路由、软关机、L1/L2 同色感知缓存、常驻 `IP7` 硬件看门狗）源码 |
| `probe/handoff/` | PMON2000 交接参数解析、Bonito64 / CS5536 VSA2 PCI 配置读写与 SM712 板级初始化底层模块 |
| `nt-toolchain/` | 纯 Python PE/COFF 构建器 (`build_nt_driver.py`、`pe.py`)、全部 NT 3.51 驱动/DLL/EXE C 源码、`specs/*.json` 导入符号表及 `ref/` 原版参考导入库 (`ntoskrnl.exe`、`hal.dll`、`ndis.sys`、`videoprt.sys`、`kernel32.dll`、`winmm.dll`) |
| `release/Yeeloong8089B-NT351/` | 面向 8089B 真机的最终交付目录（含 `NT8089B.ELF`、`M1`~`M4` 各子目录、`.INF`/`.REG`/`.BAT` 安装脚本与 `SHA256SUMS`） |
| `tools/qemu-8089b/` & `tools/qemu-sm712/` | 基于 QEMU 10.0.13 的 8089B 仿真测试夹具（`Loongson-2F-8089B` 64-TLB 补丁、`Bonito` INT0/IP2 补丁、`SM712` `1024×600` 设备模型） |
| `media/` | `desktop-nt351.qcow2`（已装好中文 NT 3.51 桌面的 QEMU 回归测试盘）与 `SM712-R7-SATA.img.gz`（8089B 中文文本安装源镜像） |
| `docs/` | 8089B 硬件寄存器实测基线 (`8089b-hardware.md`)、路线图与 M3/M4 真机定版记录 |

### 1.2 全量构建产物与源码对照表

| 阶段 | 产物文件 | 类型 | 对应核心源码 | 导入规范 (`nt-toolchain/specs/`) | 核心功能 |
|---|---|---|---|---|---|
| **M0 / M2 / M3 / M4** | `NT8089B.ELF` | MIPS3 ELF32 | `arc/pmon-m0-boot.c`, `pmon-m0-ecoff.c`, `pmon-m0-entry.S`, `pmon-m2-hal.c`, `pmon-m0-diag.c`, `pmon-coherency-2f.c` | `arc/Makefile` + `pmon-clean.ld` | ARC 引导双项菜单、Bonito/CS5536 PCI 桥、IP6+IP2 中断、软关机、99% 同色 L1/L2 缓存、IP7 看门狗 |
| **M1** | `SM712.SYS` | 视频微端口 | `nt-toolchain/sm712.c`, `sm712-nt351.h` | `sm712.json` | Silicon Motion SM712 `1024×600` 16-bit RGB565 (`60 Hz`) 显示驱动 |
| **M2.1** | `RTL8139.SYS` | NDIS 3.0 微端口 | `nt-toolchain/rtl8139.c` | `rtl8139.json` | 板载 Realtek RTL8139 (`10ec:8139`, `bonito_irq 37`) 10/100M 有线以太网驱动 |
| **M2.2** | `CS5536AC.SYS` | 内核音频驱动 | `nt-toolchain/cs5536ac.c` | `cs5536ac.json` | CS5536 ACC (`1022:2093`) PRD 环形 DMA + ALC203 48 kHz AC'97 音频驱动 |
| **M2.2** | `CS5536AC.DLL` | 用户态 MME DLL | `nt-toolchain/cs5536ac_dll.c` | `cs5536ac_dll.json` | WinMM `wodMessage` WaveOut 驱动（任意采样率/声道/位深重采样至 48 kHz + 实时流控） |
| **M2.2** | `ACTEST.EXE` / `WAVTEST.EXE` | Win32 CLI | `nt-toolchain/actest.c`, `wavtest.c` | `actest.json`, `wavtest.json` | 内核 AC'97 直通蜂鸣自检与标准 MME `waveOutWrite` 音频回放验证工具 |
| **M2.5 / M3** | `YLPOWER.SYS` | 内核 EC 驱动 | `nt-toolchain/ylpower.c` | `ylpower.json` | KB3310B EC 电池/温度/风扇/背光读写、软关机/EC 重启接口与 M3 缓存遥测读取 |
| **M2.5 / M3** | `ECCTL.EXE` | Win32 CLI | `nt-toolchain/ecctl.c` | `ecctl.json` | 命令行电源状态、背光调节 (`0..8`)、M3 缓存命中率遥测 (`ecctl cache`) 与关机/重启工具 |
| **M4.1 / M4.2** | `USB8089.SYS` | 内核总线+外设驱动 | `nt-toolchain/usb8089.c`, `usb8089_defs.h`, `usb8089_hcd.h`, `usb8089_hid.h`, `usb8089_msc.h` | `usb8089.json` (导出 5 个 URB API) | NEC + CS5536 EHCI 2.0 / OHCI 1.1 控制器、外接 Hub、HID 键鼠（含 2.4G 复合接收器）、BOT 存储 (`S:/U:/V:`) |
| **M4.1 / M4.2** | `USBCTL.EXE` | Win32 CLI | `nt-toolchain/usbctl.c` | `usbctl.json` | USB 拓扑/HID 诊断、`NT8089B.ELF` 看门狗查看 (`usbctl diag`)、EHCI/OHCI 在线切换、内置 FAT32 长文件名读写 |
| **M4.3** | `RTL8187B.SYS` | NDIS 3.0 微端口 | `nt-toolchain/rtl8187b.c`, `rtl8187b_hw.h`, `rtl8187b_crypto.h` | `rtl8187b.json` (导入 `USB8089.SYS`) | 板载 `0bda:8189` RTL8187B + RTL8225z2 802.11b/g 无线驱动（Open / WEP / WPA2-PSK AES-CCMP + EC 射频控制） |
| **M4.3** | `WIFICTL.EXE` | Win32 CLI | `nt-toolchain/wifictl.c` | `wifictl.json` | 无线扫描、PBKDF2 密钥派生与连接（支持隐藏 SSID）、EC 射频开关与开机自动重连管理 |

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
     - **CPU `IP6`** 承接 **Bonito PCI 中断**（`RTL8139` `bonito_irq 37`、`NEC USB` `bonito_irq 39` 等），强制配置低电平有效极性并内置 ~2 ms 滑动窗口中断风暴硬件自动屏蔽保护；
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
   - 读取 Bonito `pcimap_cfg` 计算物理内存至 PCI 总线主控 DMA 地址偏移（`dma_bus = phys | 0x80000000`），通过 `KSEG1` 无缓存窗口访问 `64 KiB` 环形接收缓冲与 4 槽发送缓冲；
   - 遵循**先屏蔽 `RTL_IMR` 硬件中断并刷写 PCI Posted Write，再调用 `NdisMRegisterInterrupt`，最后开中断**的顺序，ISR 内确认并屏蔽中断后转入 `RtlHandleInterrupt` DPC 调 `EthFilterDprIndicateReceive`。
2. **M2.2 板载 AC'97 音频栈 (`CS5536AC.SYS` + `CS5536AC.DLL` + `ACTEST.EXE` / `WAVTEST.EXE`)**：
   - **内核态 (`cs5536ac.c`)**：驱动 CS5536 Audio Controller (`1022:2093`) Bus Master 0，构建循环自指 PRD 描述符表（`EOT/JMP` 闭合环）驱动 `64 KiB` PCM DMA 缓冲；通过 AC-Link 寄存器唤醒并配置 `ALC203` Codec 主音量/PCM 增益与 `48 kHz` 定频输出；公开硬件实时 DMA 读指针 `ACC_BM0_PNTR (0x60)` 查询 IOCTL；
   - **用户态 MME (`cs5536ac_dll.c`)**：实现标准 NT 3.51 多媒体驱动入口 `DriverProc` 与 `wodMessage`（`WIDM`/`WODM_OPEN`、`WODM_WRITE`、`WODM_PAUSE/RESTART/RESET`、`WODM_GETPOS` 等），内置定点线性插值重采样器（将 8/16-bit、单声道/立体声、`8kHz/11.025kHz/22.05kHz/44.1kHz/48kHz` 统一转换为 `48 kHz` 16-bit 立体声），并在独立后台工作线程中基于硬件 DMA 指针与 `192 B/ms` 速率实施低延迟流控与 `WOM_DONE` 回调，支持系统启动音与播放器完整发声。
3. **M2.5 笔记本电源与 KB3310B EC 管理 (`YLPOWER.SYS` + `ECCTL.EXE` + `arc/pmon-m2-hal.c`)**：
   - **自动软关机断电**：在 HAL 扩展中接管 `HalReturnToFirmware`，当 NT 执行“关闭计算机”进入停机阶段时，按逸珑 8089B `yl2f89_shutdown` 时序操作龙芯 2F GPIO0 输出低电平直接切断整机电源；
   - **EC 监控与控制 (`ylpower.c`, `ecctl.c`)**：映射 `0x1fd00380` EC 高地址索引端口（`+1=HIGH, +2=LOW, +3=DATA`），支持读取电池设计容量/满充容量/当前容量/电压/充放电电流与状态（`0xF782..0xF79A`）、CPU 温度（`0xF458`）、风扇状态与转速（`0xF4DA..0xF4E3`）、动态调节 `0~8` 级屏幕背光亮度（`0xF4F5`）及触发 EC 硬件冷重启（`0xF4EC`）。

---

### 2.3 阶段 M3：龙芯 2F L1 + L2 Write-Back 缓存加速与同色感知 TLB

- **问题背景**：龙芯 2F 的 `64 KiB` 4-way L1 I/D 缓存每路大小为 `16 KiB`，而 Windows NT 3.51 MIPS 页大小为 `4 KiB`。这意味着采用 VIPT（虚索引实标签）寻址时，`VA[13:12]` 与 `PA[13:12]`（“页颜色”）若不一致，同一物理页在 L1 中会产生虚地址别名冲突（Cache Aliasing），直接开 `CCA=3` 会导致用户态进程与内核共享页数据损坏崩溃。
- **M3.2 完整解决方案 (`arc/pmon-m0-entry.S`, `pmon-m0-boot.c`, `pmon-coherency-2f.c`)**：
  1. **硬件缓存启用**：引导阶段初始化 64 KiB L1 I/D 与 512 KiB L2 标签，将 `CP0 Config.K0` 设为 `3`（`KSEG0` Write-Back 可缓存）；
  2. **全路径同色感知 TLB 拦截**：接管 NT 内核全部 4 条 TLB 装填路径（快速路径 `KiTbMiss` 与慢速/系统路径），逐页检查每个有效 PTE (`EntryLo0` / `EntryLo1`)：
     - **MMIO 物理地址 (`PA >= 0x10000000`)**：强制保持 `CCA=2`（Uncached）；
     - **颜色一致 (`VA[13:12] == PA[13:12]`)**：保留 `CCA=3`（全速走 L1+L2 Write-Back）；
     - **颜色不一致 (`VA[13:12] != PA[13:12]`)**：在装填前立即对 `0x80000000 + PA` 执行整页 `KSEG0` L1 Hit-WriteBack-Invalidate (`cache 0x15`) + L2 Hit-WriteBack-Invalidate (`cache 0x17`) + `sync`，消除脏行残留后将该异色映射降级为 `CCA=2`；
  3. **完整接管 HAL 全部 9 个缓存维护导出**：
     覆盖 `HalSweepDcache`、`HalSweepIcache`、`HalSweepDcacheRange`、`HalSweepIcacheRange`、`HalChangeColorPage`、`HalFlushIoBuffers`、`HalFlushDcachePage`、`HalPurgeDcachePage`、`HalPurgeIcachePage`；全刷数据缓存时严格遵循龙芯 2F **先刷 64 KiB L1 D-Cache (`cache 0x01`)、再刷 512 KiB L2 (`cache 0x03`)** 的包含式层次顺序；
  4. **真机实测指标**：通过 `ecctl cache` 实测真机桌面负载下同色缓存路径占比 **99%**，系统响应速度获得数量级提升且长期运行零内存一致性故障。

---

### 2.4 阶段 M4：USB 1.1/2.0 协议栈、无线复合键鼠、存储与板载 RTL8187B Wi-Fi

1. **M4.1 双引擎 USB 1.1/2.0 主机控制器栈 (`usb8089_hcd.h`, `usb8089.c` v1.5.0)**：
   - 同时管理逸珑 8089B 板载 **NEC uPD720102** (`00:09.0` OHCI、`00:09.1` OHCI、`00:09.2` EHCI，`bonito_irq 39`) 与 **CS5536** (`00:0e.4` OHCI、`00:0e.5` EHCI，`IRQ 11`)；
   - 实现 EHCI 1.0 高速 (`480 Mbps`) 异步圆环队列 (`Async QH`, `async_lock` 原子摘挂) 与周期帧表 (`Periodic QH`)，对低速/全速端口通过 `PortOwner (PO)` 自动移交至 Companion OHCI 1.1 (`1.5/12 Mbps`)，并支持 1 层外接 USB 2.0/1.1 Hub（含 EHCI Split Transaction `ep_caps` Hub Addr/Port 配置）；
   - 每个控制器分配 `96 KiB` 连续物理内存（经 `KSEG0` 缓存写回失效后通过 `KSEG1` 访问），提供 `12` 路 `4096` 字节页对齐异步管道与 `32 KiB` 同步大块传输缓冲；支持 `usbctl mode <auto|ohci>` 在线无感切换，并向 M4.3 导出 `Usb8089FindDevice`、`Usb8089ControlTransfer`、`Usb8089BulkTransfer`、`Usb8089SubmitAsyncBulk`、`Usb8089CancelEndpoint` 5 个内核符号。
2. **M4.2a USB HID 键盘与鼠标 (`usb8089_hid.h`)**：
   - 在 `HARDWARE\DEVICEMAP` 注册附加虚拟端口 `\Device\KeyboardPortN` 与 `\Device\PointerPortN`（开启 `ConnectMultiplePorts=1`），与笔记本内置 PS/2 键盘触摸板并存热插拔；
   - 实现完整 **HID 1.11 Application Collection 作用域解析器**（最大 `512` 字节报告描述符）：
     - **键盘**：同时支持传统 8/16-bit 6KRO 数组报告与现代 2.4GHz 无线接收器在 `SET_PROTOCOL(1)` 下输出的 **1-bit NKRO 全键无冲位图报告**（自动识别 `Report Size == 1`、`Usage Page 0x07` 的修饰键段 `0xE0..0xE7` 与常规主键位图段 `0x04..`，生成精确的 AT Set 1 `E0` 扩展码与通断码及 Typematic 自动连发）；
     - **鼠标**：支持多接口复合接收器、多 `Report ID` 过滤及 `8 / 12 / 16-bit` 有符号相对 `X / Y / Wheel` 位域提取，由独立 `10 ms` (`100 Hz`) `DISPATCH_LEVEL` 定时收割器驱动，移动平滑无按键延迟。
3. **M4.2b USB 大容量存储与板载读卡器 (`usb8089_msc.h` + `USBCTL.EXE`)**：
   - 实现 USB Mass Storage Bulk-Only Transport (`BOT`) + SCSI 透明命令集（`INQUIRY`、`TEST UNIT READY`、`REQUEST SENSE`、`READ CAPACITY`、`MODE SENSE`、`READ(10)`、`WRITE(10)`，含 Stall 自动恢复）；
   - **确定性盘符策略**：`S:` 固定预留给机身板载 Realtek `0bda:0158` SD 读卡器；`U:`、`V:` 动态分配给任意外部 USB 口插入的第 1、第 2 块 U 盘（支持免重启热插拔与 `DO_VERIFY_VOLUME` 换盘重挂载）；
   - **零阻塞空槽快速返回**：无设备或读卡器未插卡时，磁盘读写/校验 IOCTL 不发超时 USB 事务，微秒级返回 `STATUS_NO_MEDIA_IN_DEVICE`（彻底消除 NT 打开“控制面板”或文件管理器扫盘时的卡顿）；`DO_DIRECT_IO` MDL 读操作完成时逐页执行 `KSEG0` L1 D-Cache 写回与 L1 I-Cache 失效，确保从 U 盘直接运行 `.EXE` 零指令缓存污染；
   - **`USBCTL.EXE` FAT32 引擎**：针对原版 NT 3.51 内核无 `FAT32` 文件系统驱动的限制，在用户态通过扇区直通 IOCTL 实现完整 `FAT16/FAT32`（支持 VFAT Unicode 长文件名）目录浏览 (`ls`) 与文件双向拷贝 (`pull` / `push`)。
4. **M4.3 板载 Realtek RTL8187B 无线网卡与 WPA2-PSK 协议栈 (`RTL8187B.SYS` + `WIFICTL.EXE` + `OEMNADWL.INF`)**：
   - **硬件与射频层 (`rtl8187b_hw.h`)**：1:1 移植上游 Linux `rtl8187` 驱动对 `0bda:8189` 的完整初始化序列：93C46/93C66 Microwire EEPROM 位操作读取出厂 MAC 与 14 信道校准功率、`rtl8187b_init_hw` 多页寄存器表、`rtl8225z2_b_rf_init`（含 8051 USB RF 与三线 Bitbang 双路径）、信道/ERP 时隙切换、硬件端点映射（`EP 0x83` RX 含尾部 4B FCS + 20B `RTL8187B_RX_HDR`、`EP 0x89` TX Status、`EP 0x0C` 管理帧 TX、`EP 0x06` 数据帧 TX 含 32B `RTL8187B_TX_HDR` 与 64B 边界 ZLP），并联动 `KB3310B` EC `0xF4FA` 硬件射频电源开关；
   - **密码学与 802.11i 协议层 (`rtl8187b_crypto.h`, `rtl8187b.c`)**：纯 C 独立实现 `CRC-32`、`RC4`、`WEP-40/104`、`MD5/HMAC-MD5`、`SHA-1/HMAC-SHA1`、`PRF-512`、`AES-128`、`RFC 3394` AES Key Unwrap、`IEEE 802.11i AES-128-CCMP`（含头部 AAD 掩码与重放保护）及混合路由器 `Group-TKIP`（Phase1/Phase2）广播接收解密；支持主动信道扫描、**隐藏 SSID 定向 Probe Request 探测**、Open/WEP/WPA2-PSK 四次 EAPOL 握手与 GTK 周期轮换重协商；
   - **NDIS 3.0 与侧带控制**：向 `TCPIP.SYS` 暴露标准 `802.3` 以太网接口（通过 GBK+CRLF 编码的 `OEMNADWL.INF` 安装，支持 DHCP 与静态 IP，与 `RTL8139.SYS` 并存），同时在 `NdisMRegisterMiniport` 之后安全桥接 `DriverObject->MajorFunction` 暴露 `\\.\RTL8187B` 供 `WIFICTL.EXE` 交互，并支持在 `\Registry\Machine\System\CurrentControlSet\Services\Rtl8187b\Parameters\SavedProfile` 持久化配置实现冷启动自动重连。

---

## 3. 真机验证定版铁律与关键踩坑记录（Code Review 必读红线）

后续任何重构、优化或补丁审查时，**严禁破坏以下经 8089B 真机反复验证确立的硬件/内核红线**：

1. **【红线 1】SM712 显存映射严禁超过 `2 MiB`**
   - 真机实证：SM712 (`00:08.0`) 在开启龙芯 2F L1/L2 缓存后，若将显存映射从 `1024×600×2 = 1.17 MiB (0x12C000)` 扩大至 `2.34 MiB / 4 MiB`（如尝试 32bpp），会触发 8089B 物理总线级死锁（连键盘 `CapsLock` 硬件中断都完全停止响应）。必须固定保持 `1024×600` 16-bit RGB565 定版。
2. **【红线 2】龙芯 2F L1/L2 缓存刷写顺序与页颜色一致性**
   - 全清缓存必须**先刷 64 KiB L1 D-Cache (`cache 0x01`)，再刷 512 KiB L2 (`cache 0x03`)**，颠倒顺序会导致 L1 脏行漏刷至内存；
   - 任何使用 `MmAllocateContiguousMemory` 分配的 PCI/USB DMA 缓冲，在切入 `KSEG1` (`0xa0000000 | phys`) 无缓存读写前，必须先对其 `KSEG0` (`0x80000000 | phys`) 范围执行 `cache 0x15` + `cache 0x17` 写回失效，防止历史脏缓存行稍后自然逐出覆盖 DMA 内存。
3. **【红线 3】Loongson-2F 硬件分支预测勘误与无 `libgcc` 独立编译**
   - 所有 MIPS 目标代码必须携带 `-Wa,-mfix-loongson2f-nop`（引导汇编另加 `-mfix-loongson2f-jump`）规避龙芯 2F BTB 跨空间预测死机勘误；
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

1. **可复现构建与二进制完整性核验**：
   - 运行 `./build-all.sh`，确认 `arc/` 与全部 12 个 PE 目标在 `-Wall -Wextra -Werror` 下零警告编译通过，`.reloc` 三组基址重定位自检与 `.pdata` 序言展开自检全部通过；
   - 进入 `release/Yeeloong8089B-NT351/` 执行 `shasum -a 256 -c SHA256SUMS`，确认全部 25 个发布文件校验一致。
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
