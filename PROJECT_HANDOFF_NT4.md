# Lemote Yeeloong 8089B — Windows NT Workstation 4.0 MIPS 完整项目交接与代码审查指南 (Handoff & Code Review Guide)

- **文档更新日期**：2026-12-03
- **所在 Git 分支**：`NT4`
- **目标操作系统**：Microsoft **Windows NT Workstation 4.0 MIPS** 英文原版 RTM（**Build 1381.1**，`NTOSKRNL.EXE` Timestamp `0x32559B0A`）
- **目标硬件平台**：龙梦逸珑 **Lemote Yeeloong 8089B** 笔记本
  - **CPU**：龙芯 2F（`Loongson-2F`，797 MHz，MIPS III / MIPS64 兼容，64 KiB 4-way VIPT L1 I/D + 512 KiB 4-way L2 缓存，64 项联合 TLB）
  - **北桥 / PCI 主桥**：`Bonito64`（`0x1fe00000` 寄存器空间，`0x1fe80000` PCI 配置窗口，PCI Bus Master DMA 窗口基址 `0x80000000`）
  - **南桥**：AMD Geode `CS5536`（`00:0e.0` ISA/GPIO/8259 PIC，`00:0e.2` IDE，`00:0e.3` AC'97 音频，`00:0e.4` OHCI 1.1，`00:0e.5` EHCI 2.0）
  - **板载核心外设**：Silicon Motion `SM712` 显卡（`00:08.0`, `1024×600` LCD）、Realtek `RTL8139D` 有线网卡（`00:07.0`, `bonito_irq 37`）、NEC `uPD720102` USB 2.0 控制器（`00:09.0/1/2`, `bonito_irq 39`）、Realtek `ALC203` AC'97 Codec、ENE `KB3310B` EC（`0x1fd00380`）、Realtek `RTS5158`（`0bda:0158`）内置 USB SD 读卡器、Realtek `RTL8187B`（`0bda:8189` + `RTL8225z2`）内置 USB 2.0 802.11b/g 无线网卡
- **当前验收状态**：**全阶段里程碑（`N0`~`N3` 内核引导与同色缓存 + `D1` 显卡/有线网/全双工声卡/EC 电源 + `D2` USB 1.1/2.0 滚轮键鼠与动态盘符存储 + `D3` RTL8187B WPA2 无线网卡 + `D4` 纯英文单文件 GUI 安装器、可选简体中文显示包与双语五页签控制中心）已全部通过 QEMU 8089B 自动化回归与 8089B 真机实测验收！**

> **严格分支与代码边界声明（Review 必查前提）**：
> 1. 仓库内原有的 **NT 3.51 工程文件**（`nt-toolchain/*`、`arc/Makefile`、`arc/pmon-*`、`build-all.sh`、`release/Yeeloong8089B-NT351/*`、`PROJECT_HANDOFF.md`）保持 **100% 零修改**。
> 2. `build-nt4.sh` 通过只读复用的方式直接调用 `nt-toolchain/build_nt_driver.py` 与部分平台无关源码（`sm712.c`、`rtl8139.c`、`actest.c`、`ecctl.c`），配合 NT 4.0 独立源码（含 `nt4_ylpower.c` + `nt4_ec_lock.h`）、`tools/nt4/refs/` 下的 NT 4.0 Build 1381.1 导入桩与 `tools/nt4/specs/` 独立链接生成 NT 4.0 专用二进制。首轮代码审查 16 项问题（`NT4-R01`~`NT4-R15` + `NT4-V01`）的逐项整改与验证台账见 `PROJECT_REMEDIATION_NT4.md`。
> 3. 提取自原版光盘的微软系统二进制临时缓存目录 `media/nt4/_tools_nt4_build_cache/` 已列入 `.gitignore`，严禁纳入版本库。

---

## 1. 目录结构与全量构建产物映射表

### 1.1 NT 4.0 相关目录职责

| 路径 | 职责说明 |
|---|---|
| `build-nt4.sh` | **NT 4.0 唯一顶层可复现构建脚本**：一键编译 `NT4-8089B.ELF` + 全部 **16 个 MIPS PE 二进制**，自动执行机器码安全门禁审计（零 `0x00000000` 字、零 64 位与非对齐访存指令），打包 `YLSETUP.EXE` 并生成 `release/Yeeloong8089B-NT4/SHA256SUMS` |
| `arc/Makefile.nt4` & `arc/nt4-*` | NT 4.0 专用 ARC + ECOFF 引导固件、Build 1381.1 UP/MP 内核热补丁、Bonito64/CS5536 PCI 桥、双中断路由、M3.2 同色感知 L1/L2 Write-Back 缓存、常驻 `IP7` 看门狗及引导期 `SM712FB.DLL` 注入模块 |
| `tools/nt4/` | NT 4.0 专用内核/GDI/MME 驱动源码（`nt4_sm712fb.c`、`nt4_cs5536ac.c`、`nt4_cs5536ac_dll.c`、`nt4_wavtest.c`）、打包器（`pack_nt4_ylsetup.py`）、内核偏移扫描器（`scan_nt4_kernel.py`）与导入桩生成器（`make_nt4_driver_refs.py`） |
| `tools/nt4/usb8089/` | NT 4.0 版 USB 1.1/2.0 主机栈、HID 原生滚轮键鼠、常驻 `S:` + 动态 `U:`/`V:` 存储驱动（`usb8089.c`、`usb8089_*.h`）、CLI 工具（`usbctl.c`）与桌面盘符热插拔守护进程（`usbmon.c`） |
| `tools/nt4/wifi/` | 适配 NT 4.0 NDIS 4.0 ABI（`EthDB = +0xD8`）的板载 `RTL8187B` WPA2-PSK 无线驱动（`rtl8187b.c`、`rtl8187b_hw.h`、`rtl8187b_crypto.h`）与配置工具（`wifictl.c`） |
| `tools/nt4/gui/` | 纯英文整合安装器（`ylsetup.c`）、双语五页签控制中心（`ylpanel.c`、`ylpanel_backend.h`）与 NT 4.0 Win32 + `COMCTL32.DLL` 原生控件声明头（`yl_win32_gui.h`） |
| `tools/nt4/specs/` & `tools/nt4/refs/` | 15 个 PE 目标导入符号表（另有 `tools/nt4/sm712fb_spec.json`）与对应 NT 4.0 Build 1381.1 纯合成导入桩 DLL/SYS（不含任何微软原始代码字节） |
| `release/NT4-MIPS-Chinese-Display/` | 经 MIPS Big5/GBK 渲染验证的简体中文字库与代码页组件（`SIMSUN.TTF`、`NSIMSUN.TTF`、`C_936.NLS`），供 `build-nt4.sh` 可复现打包内嵌至 `YLSETUP.EXE` |
| `release/Yeeloong8089B-NT4/` & `Yeeloong8089B-NT4.zip` | **面向 8089B 真机的最终交付目录与一体压缩包**（含 `NT4-8089B.ELF`、`NT48089B.ELF`、`boot.cfg`、单文件安装包 `YLSETUP.EXE`、独立控制中心 `YLPANEL.EXE`、分模块驱动子目录与 31 项 `SHA256SUMS`） |

### 1.2 全量编译产物与源码对照表（1 个 ELF + 16 个 MIPS PE）

| 阶段 | 产物文件 | 类型 | 核心源码路径 | 导入规范 JSON | 核心职责说明 |
|---|---|---|---|---|---|
| **N0~N3** | `NT4-8089B.ELF` (`NT48089B.ELF`) | MIPS3 ELF32 | `arc/nt4-boot.c`, `nt4-ecoff.c`, `nt4-entry.S`, `nt4-m2-hal.c`, `nt4-diag.c`, `nt4-provider.c`, `nt4-sm712-console.c` | `arc/Makefile.nt4` + `nt4-clean.ld` | PMON 3 秒引导菜单、ARC 固件树、Build 1381.1 内核补丁、PCI 桥、IP6+IP2 中断、M3.2 同色 L1/L2 缓存、IP7 看门狗、引导期 `SM712FB.DLL` 释放 |
| **D1** | `DISPLAY/SM712.SYS` | 视频微端口 | `nt-toolchain/sm712.c` (只读复用) | `tools/nt4/specs/sm712.json` | SM712 (`126f:0712`) `1024×600×16bpp` RGB565 (`60 Hz`) 模式设置与 `< 2 MiB` 线性帧缓冲映射 |
| **D1** | `DISPLAY/SM712FB.DLL` | 内核 GDI 显示驱动 | `tools/nt4/nt4_sm712fb.c` | `tools/nt4/sm712fb_spec.json` (`WIN32K.SYS`) | 面向 NT 4.0 `WIN32K.SYS` 的可缓存 RAM 影子表面 (`EngCreateBitmap`) + 脏矩形 32-bit 突发写显存加速驱动 |
| **D1** | `RTL8139/RTL8139.SYS` | NDIS 微端口 | `nt-toolchain/rtl8139.c` (只读复用) | `tools/nt4/specs/rtl8139.json` | 板载 `10ec:8139` (`00:07.0`, `bonito_irq 37`) 10/100M 有线以太网驱动 |
| **D1** | `AUDIO/CS5536AC.SYS` | 内核音频驱动 | `tools/nt4/nt4_cs5536ac.c` | `tools/nt4/specs/cs5536ac.json` | CS5536 ACC (`1022:2093`) BM0 播放 + BM1 录音全双工环形 PRD DMA + `ALC203` 48 kHz 混音增益控制 |
| **D1** | `AUDIO/CS5536AC.DLL` | 用户态四合一 MME | `tools/nt4/nt4_cs5536ac_dll.c` | `tools/nt4/specs/cs5536ac_dll.json` | 导出 `DriverProc`/`wodMessage`/`widMessage`/`mxdMessage`/`modMessage`/`auxMessage`：WaveOut、WaveIn、任务栏音量图标 Mixer、四复音 GM MIDI 软波表 |
| **D1** | `AUDIO/ACTEST.EXE` & `WAVTEST.EXE` | Win32 CLI | `nt-toolchain/actest.c`, `tools/nt4/nt4_wavtest.c` | `actest.json`, `wavtest.json` | AC'97 内核直通测试音与 WinMM WaveOut/WaveIn/MIDI/Mixer 命令行诊断工具 |
| **D1** | `POWER/YLPOWER.SYS` & `ECCTL.EXE` | 内核 EC + CLI | `tools/nt4/nt4_ylpower.c`, `nt4_ec_lock.h`, `nt-toolchain/ecctl.c` (只读复用) | `ylpower.json`, `ecctl.json` | 跨驱动共享自旋锁保护的 KB3310B EC 电池/温度/风扇遥测、`0~8` 级背光调节、M3 缓存命中率统计与软关机/冷重启控制 |
| **D2** | `USB/USB8089.SYS` | 内核 USB 总线+外设 | `tools/nt4/usb8089/usb8089.c`, `usb8089_defs.h`, `usb8089_hcd.h`, `usb8089_hid.h`, `usb8089_msc.h` | `tools/nt4/specs/usb8089.json` (导出 5 个 URB API) | NEC+CS5536 EHCI 2.0/OHCI 1.1、外接 Hub、NKRO/6KRO 键鼠 + NT 4.0 原生滚轮 `MOUSE_WHEEL`、常驻 `S:` 读卡器 + 动态 `U:`/`V:` U 盘热插拔 |
| **D2** | `USB/USBCTL.EXE` | Win32 CLI | `tools/nt4/usb8089/usbctl.c` | `tools/nt4/specs/usbctl.json` | USB 拓扑/HID 诊断、看门狗控制、在线 EHCI/OHCI 切换、用户态 FAT16/FAT32 VFAT 长文件名直读直写 |
| **D2** | `USB/USBMON.EXE` | Win32 后台守护 | `tools/nt4/usb8089/usbmon.c` | `tools/nt4/specs/usbmon.json` | 阻塞等待 `IOCTL_USB8089_WAIT_VOL_CHANGE`，U 盘插拔瞬间动态调用 `DefineDosDeviceA` 并广播 `WM_DEVICECHANGE` 刷新 Explorer 盘符图标 |
| **D3** | `WIFI/RTL8187B.SYS` | NDIS 无线微端口 | `tools/nt4/wifi/rtl8187b.c`, `rtl8187b_hw.h`, `rtl8187b_crypto.h` | `tools/nt4/specs/rtl8187b.json` | 板载 `0bda:8189` 802.11b/g 无线驱动（适配 NT 4.0 `EthDB=+0xD8`、Open/WEP/WPA2-PSK AES-CCMP + Group-TKIP Michael MIC、48-bit 重放防护、EC 射频联动、冷启动自动重连） |
| **D3** | `WIFI/WIFICTL.EXE` | Win32 CLI | `tools/nt4/wifi/wifictl.c` | `tools/nt4/specs/wifictl.json` | 无线扫描、PBKDF2 派生连接（含隐藏 SSID）、EC 射频开关与开机自动重连 Profile 管理 |
| **D4** | `YLSETUP.EXE` | Win32 原生 GUI 安装器 | `tools/nt4/gui/ylsetup.c` + `pack_nt4_ylsetup.py` | `tools/nt4/specs/ylsetup.json` | 纯英文 NT 4.0 原生 `Subsystem 4.0` 单文件自解压安装器（内嵌 21 个经 CRC32 校验载荷，`.new` 校验暂存 + 可恢复替换，`5,097,476` 字节） |
| **D4** | `YLPANEL.EXE` | Win32 原生双语控制中心 | `tools/nt4/gui/ylpanel.c`, `ylpanel_backend.h`, `yl_win32_gui.h` | `tools/nt4/specs/ylpanel.json` | 默认英文、检测到中文包后可在 `Advanced` 页签实时切换简体中文的五页签原生 `SysTabControl32` 控制中心（`767,488` 字节） |

---

## 2. NT 4.0 相比 NT 3.51 的核心架构与 ABI 差异速查表

供跨分支代码审查 Agent 重点比对：

| 维度 | Windows NT 3.51 MIPS (`master`) | Windows NT 4.0 MIPS Build 1381.1 (`NT4`) | 对应适配实现位置 |
|---|---|---|---|
| **GDI 图形子系统位置** | 用户态 `CSRSS.EXE` 加载 `FRAMEBUF.DLL` | **内核态 `WIN32K.SYS`** 通过 `Eng*` 接口加载显示驱动，且 `MmLoadSystemImage` 对系统视图做分支校验 | `arc/nt4-boot.c` 修补 `NT4_UP_SYSLOAD_VIEW_BR_RVA` 并注入影子缓冲加速驱动 `SM712FB.DLL` (`tools/nt4/nt4_sm712fb.c`) |
| **`KTRAP_FRAME` 结构布局** | 32 位寄存器槽位（`OldIrql` 在 `+0x114`） | **64 位扩展寄存器槽位**（`SP=+0x1C8`, `RA=+0x1D8`, `FIR=+0x1F4`, `PSR=+0x1F8`, `OldIrql=+0x24C`） | `arc/nt4-kernel-offsets-generated.h`、`arc/nt4-diag.c`、`arc/nt4-m2-hal.c` |
| **`NDIS_MINIPORT_BLOCK` 偏移** | NDIS 3.0：`EthDB` 位于 **`+0xAC`** | NDIS 4.0：新增字段导致 `EthDB` 后移至 **`+0xD8`**（反汇编 `NDIS+0xBD30: addiu $t3, $s0, 0xd8` 实证） | `tools/nt4/wifi/rtl8187b.c` (`MP_ETHDB_OFFSET = 0xD8`) |
| **鼠标滚轮原生协议** | 无系统级滚轮标志 | 原生支持 **`MOUSE_WHEEL (0x0400)`**，`MOUSE_INPUT_DATA.ButtonData` 传递有符号 `±120` (`WHEEL_DELTA`) | `tools/nt4/usb8089/usb8089_defs.h`、`usb8089_hid.h` |
| **Explorer 桌面盘符热插拔** | File Manager 静态扫盘；FAT32 未识别分区偶发弹错 | Explorer Shell 监听 **`WM_DEVICECHANGE`** (`DBT_DEVICEARRIVAL` / `DBT_DEVICEREMOVALCOMPLETE`)；FAT32 盘符挂出后点击提示格式化属正常行为 | `tools/nt4/usb8089/usb8089_msc.h`（`S:` 常驻、`U:`/`V:` 按需创建符号链接）+ `usbmon.c` |
| **任务栏音量图标与录音** | 无 Explorer 任务栏托盘图标 | `SYSTRAY.EXE` 要求 `mxdMessage` 暴露标准 Master Volume + Mute 控件拓扑才显示托盘小喇叭；支持全双工 WaveIn | `tools/nt4/nt4_cs5536ac.c`（BM0+BM1 双通道）+ `nt4_cs5536ac_dll.c`（WaveOut+WaveIn+Mixer+MIDI） |
| **Win32 窗口样式门控** | `SubsystemVersion = 3.51` 为系统默认 | **`MajorSubsystemVersion < 4` 会关闭 `WFWIN40COMPAT`**，退化为 Win16/NT 3.x 平面粗边框样式 | `tools/nt4/pack_nt4_ylsetup.py` 注入 `OS=4.0, Image=4.0, Subsystem=4.0` + `COMCTL32.DLL` 原生 3D 控件 |

---

## 3. N0 ~ N3 与 D1 ~ D4 各模块实现详述

### 3.1 阶段 N0 ~ N3：引导器、Build 1381.1 内核桥接与 M3.2 同色缓存 (`arc/nt4-*`)

1. **三模式引导菜单与 ARC 环境 (`NT4-8089B.ELF`)**：
   - 默认 3 秒自动进入 `[1] Windows NT Workstation 4.0 (Default - M3.2 L1/L2 Cache)`；同时提供 `[2] Setup`（自动检索 `\SETNT4\SETUPLDR` 或 `\MIPS\SETUPLDR`）与 `[U] Safe Uncached CCA=2` 排障模式；
   - 在低端内存构建完整 MIPS ARC `SPB`、FAT16/ISO9660 文件系统只读驱动、键盘输入与 `SM712` `1024×600` 早期控制台。
2. **精确匹配的 Build 1381.1 内核与 HAL 补丁 (`arc/nt4-boot.c`, `nt4-m2-hal.c`, `nt4-kernel-offsets-generated.h`)**：
   - 由 `tools/nt4/scan_nt4_kernel.py` 对 `OSLOADER.EXE`、`SETUPLDR`、`NTOSKRNL.EXE` (UP) 与 `NTKRNLMP.EXE` (MP) 静态扫描生成精确指令指纹校验表，任何补丁位点在写入前均校验原始机器码字，杜绝盲打偏移；
   - **PCI 配置桥与双中断路由**：注入 Bonito64 Type-0/Type-1 `HalGetBusData`/`HalSetBusData`、CS5536 `00:0e.4/5` 隐藏 USB 配置头交接页（`0xa02ff000`）、CPU `IP6` Bonito PCI 中断（含 ~2 ms 中断风暴自动屏蔽）与 CPU `IP2` CS5536 8259A PIC（显式编程 `ELCR` 电平触发）；
   - **Phase-1 显示驱动按需原子就位 (`NT4_UP_PHASE1_SM712_RVA`)**：若系统尚未安装有效 `SM712FB.DLL`（或文件截断损坏），引导器在 Phase-1 I/O 初始化阶段先写入 `\SystemRoot\System32\SM712FB.TMP`、严格核验写盘字节数后原子重命名为 `SM712FB.DLL`（写盘失败则清理残余并重定向至 `VgaSave`，绝不回退 `framebuf`（`NT4-F08`）），对磁盘已有的完整/新版/只读 `SM712FB.DLL` 零写入跳过，且**绝不覆盖原版 `\SystemRoot\System32\framebuf.dll`**。
3. **M3.2 龙芯 2F 同色感知 L1 + L2 Write-Back 缓存 (`arc/nt4-entry.S`, `nt4-boot.c`)**：
   - 启用 64 KiB 4-way L1 I/D 与 512 KiB L2 缓存（`Config.K0 = 3`），拦截 NT 4.0 内核全部 TLB 写入位点（`NT4_UP_TLB_SITES` 与快慢速路径模板）：对 `(VA ^ PA) & 0x3000 == 0` 的同色页保持 `CCA=3` 全速缓存；对异色页先执行整页 `KSEG0` L1 (`cache 0x15`) + L2 (`cache 0x17`) Hit-WriteBack-Invalidate + `sync` 再降级为 `CCA=2`；并完整接管 `HAL.DLL` 全部 9 个缓存维护函数（严格遵守先 L1 后 L2 顺序）；
   - **静默后台看门狗 (`arc/nt4-diag.c`)**：CPU `IP7` (`IRQL 28`) 实时采样 `KTRAP_FRAME + 0x24C` (`OldIrql`) 并排除 `KiIdleLoop` (`0x0AAF88..0x0AB044`)；桌面正常运行时默认完全静默（无右上角心跳字符），仅在发生真实高 IRQL 死锁（>3.5s）、`KeBugCheckEx` 蓝屏、连按 3 次 `ScrollLock` 或在控制中心手动开启时绘制 5 行顶部红底诊断横幅。

---

### 3.2 阶段 D1：加速显卡驱动、有线网卡、四合一全双工音频与 EC 电源

1. **`SM712.SYS` + `SM712FB.DLL` 内核态 GDI 影子帧缓冲架构 (`tools/nt4/nt4_sm712fb.c`)**：
   - **解决的核心痛点**：NT 4.0 将 GDI 移入内核 `WIN32K.SYS`。当拖动窗口、渲染半透明图标或 ClearType/位图混合时，`WIN32K` 会密集回读目标表面像素；而在 PCI 总线上直接对 `KSEG1` 无缓存显存做 16-bit 回读比可缓存 RAM 慢约 30 倍，导致窗口拖拽卡顿。
   - **实现方案**：`SM712FB.DLL` 通过 `EngAllocMem(0, 1024*600*2, '217S')` 在可缓存系统内存中分配 `1.17 MiB` 16bpp RGB565 影子表面交由 `EngCreateBitmap` + `EngModifySurface` 托管全部 `DrvBitBlt`/`DrvCopyBits`/`DrvTextOut`/`DrvStrokePath`/`DrvPaint`，所有读改写均命中龙芯 2F L1/L2 缓存；每次绘制完成后仅将裁剪后的脏矩形（Dirty Bounds）以双像素合并的 **32-bit 对齐突发写** 刷入 `< 2 MiB` 的 SM712 物理帧缓冲。
2. **四合一全双工音频与软波表栈 (`tools/nt4/nt4_cs5536ac.c`, `nt4_cs5536ac_dll.c`)**：
   - **内核驱动 (`CS5536AC.SYS`)**：同时初始化 CS5536 Audio Bus Master 0（PCM 播放 `64 KiB` 循环 PRD）与 Bus Master 1（Mic / Line-In 录音 `64 KiB` 循环 PRD），通过 AC-Link 操作 `ALC203` 主音量（`0x02`）、麦克风增益与 +20dB Boost（`0x0E`）、录音输入源选择（`0x1A`）与录音增益（`0x1C`）；
   - **用户态驱动 (`CS5536AC.DLL`)**：单 DLL 完整实现五大 WinMM 接口：
     - `wodMessage`：任意采样率（`8k~48k`）、8/16-bit、单/双声道定点线性插值重采样与硬件指针流控；
     - `widMessage`：48 kHz 硬件 DMA 采集实时降采样至应用程序请求的任意 PCM 录音格式（支持 NT 4.0 自带 `SNDREC32.EXE` 录音机）；
     - `mxdMessage`：完整构建 Destination（Speaker Out / WaveIn Capture）与 Source（Master、Wave、SW Synth、Mic、Line-In）混音拓扑，完美点亮 **NT 4.0 任务栏右下角 `SYSTRAY.EXE` 小喇叭图标** 与 `SNDVOL32.EXE` 音量控制面板；
     - `modMessage`：内置纯整数 **四复音 General MIDI 软波表合成器**（含 ADSR 包络、通道 10 打击乐噪声/底鼓合成与独立 `CS5536AC_MidiSynth` 混音通道），可直接播放 `.MID` 文件。
3. **电源管理与软关机 (`YLPOWER.SYS` + `ECCTL.EXE`)**：
   - 配合 `arc/nt4-m2-hal.c` 中的 `HalReturnToFirmware` 钩子实现 NT 4.0「Shut Down the Computer」后自动拉低龙芯 2F GPIO0 切断整机电源，无需手动长按电源键。

---

### 3.3 阶段 D2：USB 1.1/2.0 主机栈、原生滚轮键鼠与动态盘符热插拔 (`tools/nt4/usb8089/`)

1. **原生滚轮鼠标与无线复合键鼠 (`usb8089_hid.h`)**：
   - 支持 USB Hub 级联、6KRO 数组键盘、2.4GHz 无线接收器 1-bit NKRO 全键无冲位图键盘，以及 8/12/16-bit X/Y/Wheel 位域鼠标解析；
   - 当检测到滚轮位移 `dz != 0` 时，置位 `MOUSE_INPUT_DATA.ButtonFlags |= MOUSE_WHEEL (0x0400)` 并填入 `ButtonData = (USHORT)(SHORT)(dz * 120)`，在 NT 4.0 原生支持滚轮的应用程序与列表框中即插即用。
2. **常驻 `S:` 读卡器 + 动态 `U:`/`V:` U 盘热插拔 (`usb8089_msc.h` + `usbmon.c`)**：
   - **槽位模型**：Slot 0（板载 `0bda:0158` RTS5158 SD 读卡器）在内核初始化时常驻创建 `\DosDevices\S:`（空卡时微秒级返回 `STATUS_NO_MEDIA_IN_DEVICE`，Explorer 常驻显示可移动磁盘 `S:`）；Slot 1/2（外接 U 盘 `U:`/`V:`）不在内核静态创建盘符，每次插拔递增 `g_vol_seq` 并唤醒挂起的 `IOCTL_USB8089_WAIT_VOL_CHANGE (0x80002428)` IRP；
   - **`USBMON.EXE` 用户态通知器**：随登录自启（`HKLM\...\Run\USB8089Monitor`），零 CPU 轮询阻塞等待 `IOCTL_USB8089_WAIT_VOL_CHANGE`；U 盘插入时调用 `DefineDosDeviceA(DDD_RAW_TARGET_PATH, "U:", "\\Device\\UsbDisk1")` 并广播 `WM_DEVICECHANGE (DBT_DEVICEARRIVAL)`，Explorer 立即弹出 `U:` 盘符图标；拔出或安全弹出时删除符号链接并广播 `DBT_DEVICEREMOVALCOMPLETE`，图标立即消失；
   - **FAT16 / FAT32 双轨支持**：NT 4.0 原生 `FASTFAT.SYS` 直接挂载 FAT16 分区；插入 FAT32 分区时同样正常挂出盘符（Explorer 点击提示未格式化属于原版 NT 4.0 无内核 FAT32 驱动的正常系统行为），同时用户可通过 `YLPANEL.EXE` 的「USB」页签双栏文件管理器或 `USBCTL.EXE` 读写任意 FAT32/VFAT 中文长文件名文件。

---

### 3.4 阶段 D3：板载 RTL8187B WPA2 无线网卡与桌面启动无卡顿优化 (`tools/nt4/wifi/`)

1. **NT 4.0 NDIS 4.0 微端口适配 (`rtl8187b.c`)**：
   - 修正 `NDIS_MINIPORT_BLOCK` 中 `EthDB` 指针偏移至 **`+0xD8`**（NT 3.51 为 `+0xAC`）；保留 `DisableInterruptHandler = NULL`、`EnableInterruptHandler = NULL`，在 `NdisSetTimer` DPC 上下文中调用 `EthFilterDprIndicateReceive` 上报 802.3 帧；
   - 完整支持 1~14 信道主动扫描、隐藏 SSID 定向探测、Open / WEP-40/104 / **WPA2-PSK (AES-128-CCMP + Group-TKIP)** 四次握手、GTK 轮换、`KB3310B` EC 硬件射频开关联动与注册表 `SavedProfile` 冷启动自动重连。
2. **无 DHCP 环境下桌面启动卡顿根因与根治方案（重要排障结论）**：
   - **现象回顾**：早期版本在网线未插或 Wi-Fi 尚未关联、分配不到 DHCP 地址时，进入桌面后会出现 35~60 秒假死，直到右下角音量小喇叭出现后才恢复响应。
   - **根因定位**：
     1. NT 4.0 服务控制管理器（SCM）按 `ServiceGroupOrder` 串行启动 `Start = 2 (SERVICE_AUTO_START)` 服务。此前 `CS5536AC` 被配成了 `Start = 2`，排在 `Dhcp` 服务之后；当 `Dhcp` 因无路由器响应而阻塞等待约 45 秒超时期间，SCM 一直未启动 `CS5536AC.SYS`，导致登录桌面后 `SYSTRAY.EXE` 打开混音器枚举音频设备时被同步卡住！
     2. 若将 `Services\Dhcp\Group` 设为 `"TDI"`，更会直接阻塞依赖 `TDI` 组的 `LanmanWorkstation` 与登录流程。
   - **根治措施**（已固化于 `AUDIO/CS5536AC.REG`、`INST_D1~D3.BAT` 与 `YLSETUP.EXE`）：
     - 将 `CS5536AC`（以及 `YLPOWER`、`USB8089`）统一设为 **`Start = 1 (SERVICE_SYSTEM_START), Group = "Base"`**，在内核 I/O 初始化阶段即完成加载，彻底脱离用户态 SCM 与 `Dhcp` 超时队列；
     - 安装脚本与 `YLSETUP.EXE` 显式校验并将 `HKLM\SYSTEM\CurrentControlSet\Services\Dhcp\Group` 自愈为空字符串 `""`（非阻塞后台超时），桌面秒开且音量小喇叭立即就绪。

---

### 3.5 阶段 D4：单文件纯英文 GUI 安装器 (`YLSETUP.EXE`) 与双语原生控制中心 (`YLPANEL.EXE`)

1. **`YLSETUP.EXE` 与 `pack_nt4_ylsetup.py`（`YLPK8089` v2 自解压架构）**：
   - **纯英文界面**：安装器自身所有窗口标题、复选框、分组框、状态栏与安装日志 100% 使用英文 ASCII 字符串与 `MS Sans Serif` 字体，在未装任何中文字体与代码页的全新英文 NT 4.0 上零乱码；
   - **TTF 表级差分 + DEFLATE 压缩**：`NSIMSUN.TTF`（10.5 MB）与 `SIMSUN.TTF`（10.5 MB）共享 99.9% 的 `glyf`/`EBDT` 字形表；`pack_nt4_ylsetup.py` 通过 `NSIMSUN.TTF@SIMSUN.TTF` 语法提取字节级 `YLPATCH1` 差分（仅数 KB）再做 zlib DEFLATE 压缩，使包含 **全部驱动 + 控制中心 + 21 MB 宋体/新宋体 + `C_936.NLS`** 共 21 个组件的单一 `YLSETUP.EXE` 体积压缩至 **`5,097,476` 字节（约 4.86 MB）**，每个文件均带独立 CRC32 校验，并在安装时采用 `.new` 落盘回读 CRC32 + 在用旧文件安全改名备份与失败即时回滚机制；
   - **非侵入式简体中文显示支持（第 6 勾选框）**：勾选 `Simplified Chinese Display Support (SimSun + CP936)` 后，释放 `C_936.NLS` 与 `YLCHS01.TTF`/`YLCHS02.TTF`（使用短 8.3 新文件名规避 GDI 重装锁文件冲突），配置 `CodePage\936`、`FontLink\SystemLink` 与 `FontSubstitutes`，但**严格保持系统 `ACP = 1252`、`OEMCP = 437` 与英文系统菜单不变**。
2. **`YLPANEL.EXE` 双语五页签控制中心**：
   - **语言策略**：首次启动默认英文（`Power` / `Wi-Fi` / `USB` / `Audio` / `Advanced`）；自动检测 `IsValidCodePage(936)` 及 `SimSun` 字体族，仅当系统已安装简体中文显示支持时，启用 `Advanced` 页签底部的 `UI Language / 界面语言` 下拉框，支持免重启实时切换为简体中文，并将偏好保存至 `HKCU\Software\Yeeloong8089B\ControlCenter\Language`；
   - **主窗口标题防缺字设计**：英文 NT 4.0 在 `ACP=1252` 下非客户区标题栏由系统默认 `CaptionFont` 绘制，因此 `YLPANEL.EXE` 在中英文模式下主窗口标题固定保持 ASCII `"8089B Control Center"`，全部客户区控件、页签（`TCM_SETITEMW` Unicode）、分组框与状态栏完整渲染简体中文。
3. **原生 NT 4.0 Win32 外观与 GDI 性能优化 (`yl_win32_gui.h`, `pack_nt4_ylsetup.py`)**：
   - **根治 Win16 风格边框**：`pack_nt4_ylsetup.py` 在链接后自动将 `YLSETUP.EXE` 与 `YLPANEL.EXE` 的 PE Optional Header 版本号升级为 **`OS=4.0, Image=4.0, Subsystem=4.0`**，将初始栈提交 `SizeOfStackCommit` 扩大至 `128 KiB (0x20000)`，并注入包含 **32×32（Alt+Tab / 桌面）+ 16×16（标题栏左上角 / 任务栏按钮）** 双尺寸图标的 `.rsrc` 资源节，完整激活 NT 4.0 Explorer 3D 立体窗体框架；
   - **原生 `COMCTL32.DLL` 控件**：采用 `SysTabControl32` 原生五页签 + `g_page` 裁剪子容器（`SetViewportOrgEx` 自动对齐分组框坐标）、`msctls_progress32` 进度条（安装进度、电池电量、背光等级、音频缓冲）、`msctls_statusbar32` 多分栏底部状态栏、`DrawEdge(EDGE_ETCHED)` 蚀刻分组框及 `WS_EX_CLIENTEDGE` 凹陷列表框/编辑框；复选框文本中的 `&` 均转义为 `&&` 防止被吞为助记下划线；
   - **两项关键 UI 性能细节**：
     - `SimSun` 在 `-12` 字号命中内嵌 `EBDT` 点阵，字形锐利；通过全局永久内存 DC `g_hdc_zh_pin` 常驻选入 `g_font_zh`，防止 `WIN32K.SYS` 在字库引用计数归零时反复卸载/重载 10 MB 字体造成数秒级切换停顿；
     - 后台更新隐藏页签的带滚动条 `LISTBOX` 时，严格包裹 `WM_SETREDRAW(FALSE/TRUE)` 且仅刷新当前激活页签列表，防止 NT 4.0 `USER32` 将隐藏滚动条直接穿透绘制到父窗口；`yl_slot_is_fat32()` 直接读取内核枚举缓存的 `sl->part_type`（`0x0B`/`0x0C`），避免在 UI 刷新路径发起冗余磁盘扇区 I/O。

---

## 4. 真机定版红线与关键踩坑记录（Code Review 必读红线）

审查或修改任何代码时，**严禁触碰以下经 8089B 真机实测验证的硬件与系统红线**：

1. **【红线 1】SM712 显存映射严禁超过 `2 MiB` 且严禁覆盖 `System32\framebuf.dll`**
   - 开启龙芯 2F L1/L2 缓存后，SM712 (`00:08.0`) 映射超过 `2 MiB` 会直接引发 8089B PCI/北桥物理死锁。必须固定保持 `1024×600×16bpp`（`0x12C000 = 1.17 MiB`），且 `SM712FB.DLL` 必须使用独立文件名，绝不替换系统自带 `framebuf.dll`（保留 VGA 安全模式回退路径）。
2. **【红线 2】MIPS 机器码四大硬门禁（已内置于 `build-nt4.sh` 自动阻断检查）**
   - **零 `0x00000000` 指令字**：所有代码必须开启 `-Wa,-mfix-loongson2f-nop`（引导器另加 `-mfix-loongson2f-jump`），规避龙芯 2F BTB 跨空间预测死机勘误；
   - **零 64 位访存指令（`ld`/`sd`/`ldl`/`ldr`/`sdl`/`sdr`/`ldc1`/`sdc1`）**：NT 4.0 MIPS 用户态 `SR.UX = 0`，任何编译器生成的 `ld`/`sd` 在用户态立即触发 `0xC000001D (STATUS_ILLEGAL_INSTRUCTION)`；
   - **零非对齐访存指令（`lwl`/`lwr`/`swl`/`swr`）**：所有 PE 目标统一开启 `-mno-unaligned-access`，防止结构体拷贝在 PCI MMIO 或跨页边界产生异常；
   - **禁止隐式 `libgcc` 64 位辅助符号与超大栈帧**：独立 `-ffreestanding` 链接，GUI 程序若在栈上分配 `>= 4 KiB` 局部缓冲，必须确保 PE `SizeOfStackCommit = 0x20000`（因为 `-ffreestanding` 下 GCC 不生成 `_chkstk` 探针页代码，超过初始提交栈将直接触发 `STATUS_GUARD_PAGE_VIOLATION / ACCESS_VIOLATION`）。
3. **【红线 3】龙芯 2F L1 -> L2 刷写顺序与 DMA 缓冲 `KSEG0` 预清理**
   - 全清数据缓存必须先刷 64 KiB L1 (`cache 0x01`)，再刷 512 KiB L2 (`cache 0x03`)；
   - 所有 `MmAllocateContiguousMemory` 分配的 DMA 物理页，在转入 `KSEG1` 无缓存使用前，必须先对 `KSEG0` 虚拟地址执行 `cache 0x15` + `cache 0x17` + `sync`，驱逐历史脏缓存行。
4. **【红线 4】NT 4.0 `NDIS_MINIPORT_BLOCK` 偏移与无中断微端口契约**
   - NT 4.0 中 `RTL8187B.SYS` 读取 `EthDB` 必须使用偏移 **`0xD8`**（严禁回退为 NT 3.51 的 `0xAC`）；
   - 未注册硬件中断的 `RTL8187B.SYS` 其 `DisableInterruptHandler` / `EnableInterruptHandler` 必须保持 `NULL`，且收包指示必须在 `NdisSetTimer` DPC 内调用。
5. **【红线 5】`CS5536AC` / `YLPOWER` / `USB8089` 启动类型与 `Dhcp` 分组红线**
   - 三者必须保持 `Start = 1 (SERVICE_SYSTEM_START), Group = "Base"`，严禁改为 `Start = 2`；
   - `HKLM\SYSTEM\CurrentControlSet\Services\Dhcp\Group` 必须保持为空 `""`，严禁写入 `"TDI"`，否则无网线/无 DHCP 时开机进桌面将卡顿近 1 分钟。
6. **【红线 6】IRQL 分层与 PCI/8259 共享电平中断注册顺序**
   - 严禁在 `DISPATCH_LEVEL` 调用同步 USB 传输或 `KeWaitForSingleObject`；
   - 注册共享电平中断前必须先在设备硬件寄存器屏蔽中断并清除挂起状态，完成 `IoConnectInterrupt` / `NdisMRegisterInterrupt` 后再开中断。
7. **【红线 7】`USB8089.SYS` IOCTL 编码与动态盘符契约**
   - 核对控制码时注意：`IOCTL_USB8089_EJECT_SLOT = 0x80002410`，`IOCTL_USB8089_WAIT_VOL_CHANGE = 0x80002428`；
   - `S:` 保持内核常驻符号链接，`U:`/`V:` 仅暴露 `\Device\UsbDisk1/2` 由用户态 `USBMON.EXE` 动态绑定盘符并发送 `WM_DEVICECHANGE`；切勿对 FAT32 分区做隐藏扇区篡改。
8. **【红线 8】严禁污染 NT 3.51 工程文件**
   - 任何针对 NT 4.0 的改动必须落在 `arc/nt4-*`、`arc/Makefile.nt4`、`tools/nt4/`、`build-nt4.sh` 与 `release/Yeeloong8089B-NT4/` 内，保持 `nt-toolchain/` 与 `release/Yeeloong8089B-NT351/` 零改动。

---

## 5. 面向审查 Agent 的逐模块 Code Review 检查清单 (Reviewer Checklist)

建议接手审查的 Agent 按以下顺序执行静态代码审查与自动化核验：

### 5.1 边界隔离与可复现构建核验
1. **核验 NT 3.51 零改动边界**：
   ```bash
   git diff 9b11383 -- nt-toolchain arc/Makefile arc/pmon-* build-all.sh release/Yeeloong8089B-NT351 PROJECT_HANDOFF.md
   ```
   预期输出必须**完全为空**。
2. **核验发布包完整性与可复现重编译**：
   ```bash
   (cd release/Yeeloong8089B-NT4 && shasum -a 256 -c SHA256SUMS)
   ./build-nt4.sh
   git status --short
   ```
   预期：31 个发布产物 `SHA256SUMS` 全部 `OK`；`./build-nt4.sh` 在 `-Wall -Wextra -Werror` 下零警告通过全部编译、`.reloc` 三基址重定位比对、`.pdata` 异常展开校验与 MIPS 指令集门禁审计（`0` zero-words、`0` 64-bit/unaligned opcodes），且构建完成后工作区无脏改动（或仅 `YLSETUP.EXE` 打包时间戳如一致则完全干净）。

### 5.2 引导器、HAL 与同色缓存审查 (`arc/nt4-*`)
- 检查 `arc/nt4-boot.c`、`arc/nt4-entry.S`、`arc/nt4-kernel-offsets-generated.h`：
  - 核对所有内核热补丁写入前是否均校验了原始指令指纹（UP 与 MP 双表支持）；
  - 核对 TLB 同色掩码 `(va ^ pa) & 0x3000`、MMIO 物理高地址 `PA >= 0x10000000` 强制 `CCA=2`、以及异色页降级前的整页 `KSEG0` L1+L2 写回失效与 `sync`；
  - 核对 `arc/nt4-m2-hal.c` 中 Bonito `IP6` 与 8259 `IP2` 的中断确认/EOI 闭合性、`HalReturnToFirmware` 的 GPIO0 断电时序；
  - 核对 `arc/nt4-diag.c` 对 NT 4.0 64-bit `KTRAP_FRAME` 偏移（`NT4_TRAP_OLDIRQL = 0x24C`, `NT4_TRAP_FIR = 0x1F4`）的读取以及显存横幅不越界 `< 2 MiB`。

### 5.3 显示、音频、网卡与电源驱动审查 (`tools/nt4/nt4_sm712fb.c`, `nt4_cs5536ac*.c`)
- 检查 `tools/nt4/nt4_sm712fb.c`：
  - 核对 `DrvEnableSurface` / `DrvDisableSurface` / `DrvAssertMode` 中影子位图内存（`EngAllocMem` / `EngFreeMem`）是否存在泄漏；
  - 核对 `sm712_flush_rect` 的脏矩形坐标裁剪边界（`[0..1024] × [0..600]`）与奇数起始/结束 X 像素边界下的 32-bit 对齐写入正确性。
- 检查 `tools/nt4/nt4_cs5536ac.c` 与 `nt4_cs5536ac_dll.c`：
  - 核对 BM0（播放）与 BM1（录音）PRD 物理地址的 Bonito PCI DMA 转换（`| 0x80000000`）、共享中断判别与清理；
  - 核对 `nt4_cs5536ac_dll.c` 中 `wodMessage`/`widMessage` 缓冲区队列锁保护、关闭设备时的工作线程退出同步、`mxdMessage` 混音器控件数组越界检查及四复音 MIDI 合成器整数溢出防护。

### 5.4 USB 协议栈、热插拔守护与 RTL8187B 无线网卡审查 (`tools/nt4/usb8089/`, `tools/nt4/wifi/`)
- 检查 `tools/nt4/usb8089/`：
  - 核对 `usb8089_hcd.h` EHCI 异步环 `async_lock` 保护、设备热拔出时的异步 URB 取消与槽位清理；
  - 核对 `usb8089_msc.h` 中 `IOCTL_USB8089_WAIT_VOL_CHANGE` 挂起 IRP 的取消例程（`IoSetCancelRoutine`）并发安全性，确保 `USBMON.EXE` 退出或系统关机时不悬挂死 IRP；
  - 核对 `usbmon.c` 中盘符掩码对比、`DefineDosDeviceA` 创建/移除与 `BroadcastSystemMessage` / `SendMessageTimeout` 超时防卡死参数。
- 检查 `tools/nt4/wifi/`：
  - 核对 `rtl8187b.c` 中 `MP_ETHDB_OFFSET (0xD8)`、TX/RX 环形缓冲自旋锁保护、EAPOL 四次握手状态机重入与 MIC 校验、以及 `rtl8187b_crypto.h` 中 AES-CCMP Nonce/AAD 构造与重放计数器检查。

### 5.5 GUI 安装器、打包器与双语控制中心审查 (`tools/nt4/gui/`, `pack_nt4_ylsetup.py`)
- 检查 `tools/nt4/pack_nt4_ylsetup.py`：
  - 核对 `inject_icon_section` 对 PE Optional Header（`SizeOfImage`、`NumberOfSections`、`DataDirectory[RESOURCE]`、`SubsystemVersion = 4.0`、`SizeOfStackCommit = 0x20000` 与重算 PE Checksum）修改的结构合法性；
  - 核对 `YLSETUP.EXE` 解压引擎（`ylsetup.c` 内置 Tiny Inflate + `YLPATCH1` 还原 + CRC32 校验）在磁盘空间不足或文件被占用时的错误处理与回滚提示。
- 检查 `tools/nt4/gui/ylsetup.c`、`ylpanel.c`、`ylpanel_backend.h`：
  - 核对所有栈上局部数组尺寸与 `0x20000` 初始提交栈的安全余量、注册表句柄/文件句柄/GDI `HFONT`/`HBRUSH`/`HDC` 的释放闭合性；
  - 核对英文未装中文包环境下 `YLPANEL.EXE` 的降级逻辑（语言下拉框自动禁用、无任何 GBK/Unicode 中文落入 `ACP=1252` ANSI API），以及已装中文包环境下中英文反复切换时的控件重绘一致性。
