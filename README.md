# Windows NT 3.51 MIPS on Lemote Yeeloong 8089B (Loongson-2F)

本项目实现了 **Windows NT Workstation 3.51 (MIPS)** 在 **龙梦逸珑 8089B**（`Loongson-2F` + `Bonito64` + `CS5536` + `SM712` + `ENE KB3310B EC`）真机上的完整原生移植，提供统一 ARC 引导固件、全套板载硬件驱动、龙芯 2F L1/L2 同色缓存加速、USB 1.1/2.0 协议栈、板载 802.11b/g WPA2-PSK 无线网卡驱动，以及 Windows NT 3.51 原生风格的图形化单文件安装程序与控制中心。

- **终端用户安装与使用指南**：[`docs/USER_MANUAL.md`](docs/USER_MANUAL.md)（含从原装未修改 NT 3.51 MIPS 安装介质出发的完整步骤、控制中心截图与 FAQ）
- **发布包下载**：[GitHub Releases](https://github.com/j-10cc/mipswin_loongson2f/releases)（下载 `Yeeloong8089B-NT351.zip`）
- **硬件寄存器基线与复用技能**：[`docs/8089b-hardware.md`](docs/8089b-hardware.md) · [`docs/skill/`](docs/skill/)

---

## 一、项目目标与硬件支持矩阵

本项目的目标是在逸珑 8089B 笔记本上**无需修改原版 Windows NT 3.51 MIPS 内核二进制**（所有平台适配均通过引导器内存态热补丁与标准 NT 驱动完成），实现开箱即用、全硬件可用的桌面体验：

| 子系统 | 交付组件 | 实现特性 |
|---|---|---|
| **引导 / HAL / 缓存** | `NT8089B.ELF` + `HAL8089B.DLL` | PMON2000 交接与免手敲自启、完整启用低端 256 MiB 物理内存、龙芯 2F `CPU_WIN3` 64-bit 原子 Crossbar 高位内存映射、3 秒桌面/安装双项菜单（支持单分区 2 GB FAT16 安装及多分区严格 `NTDEST.TAG` 保护）、Bonito64 + CS5536 PCI 桥接、`IP6` + `IP2` 双中断路由、龙芯 2F `64 KiB` L1 + `512 KiB` L2 同色感知写回缓存（桌面同色装填率 ~99%）、常驻 `IP7` 硬件看门狗与顶部诊断横幅 |
| **显示** | `SM712.SYS` | Silicon Motion SM712 `1024×600` 16-bit（65,536 色 RGB565，60 Hz）原生高彩显示 |
| **有线网络** | `RTL8139.SYS` | Realtek RTL8139 NDIS 3.0 10/100M 以太网（4 槽 FIFO 背压、DHCP / TCP/IP） |
| **音频** | `CS5536AC.SYS` + `CS5536AC.DLL` | AMD CS5536 AC'97 + Realtek ALC203 全双工 48 kHz 音频，完整实现 WinMM 异步 WaveOut（含 BM0 原地暂停/续播）、WaveIn 录音（BM1）、系统混音器 (`mxdMessage`/`auxMessage`) 与 16 通道 General MIDI 软波表合成器 (`modMessage`) |
| **电源与 EC** | `YLPOWER.SYS` | 软关机自动断电、ENE KB3310B EC 电池/温度/风扇监控、0–8 级 LCD 背光调节、M3 缓存遥测 |
| **USB 1.1/2.0** | `USB8089.SYS` | NEC `uPD720102` + CS5536 双引擎 EHCI 2.0 / OHCI 1.1、Hub、有线/2.4GHz 无线复合 HID 键鼠、板载 SD 读卡器（`S:`）与外接 U 盘（`U:`/`V:`）热插拔 |
| **无线网络** | `RTL8187B.SYS` | 板载 Realtek RTL8187B (`0bda:8189` + `RTL8225z2`) NDIS 3.0 802.11b/g 驱动（开放 / 隐藏 SSID / WEP / WPA2-PSK AES-CCMP + Group-TKIP + EC 射频开关 + 开机自动重连） |
| **高位内存 RAM 盘** | `YLRAMD.SYS` | 自动识别龙芯 2F `>256 MiB` 高位物理内存（如 512 MB / 1 GB / 2 GB 机型），经 `64 KiB` `MmMapIoSpace` 滑动窗口与全地址线反码自检映射为高速内存盘（默认 `R:`，支持 `DriveLetter` / `MaxSizeMB` 配置与 `LastDiag*` 遥测，无高位内存时自动安静退出） |
| **原生 GUI 套件** | `YLSETUP.EXE` + `YLPANEL.EXE` | **单文件自解压**驱动安装程序（内嵌全部 18 个驱动/INF/控制中心/CLI 工具，约 261 KB，支持文件与服务/注册表原子事务回滚）+ 五选项卡「8089B 控制中心」（电源、无线、USB 拓扑与双栏 FAT32 传输、音频、高级诊断） |

---

## 二、代码目录结构

```text
.
├── LICENSE                          # MITNC-1.0 许可证（本项目原创源码）
├── THIRD_PARTY_NOTICES.md           # 第三方组件版权与原许可证声明
├── README.md                        # 本说明文档
├── docs/
│   ├── USER_MANUAL.md               # 终端用户完整安装、驱动部署与控制中心使用手册
│   ├── images/                      # 用户手册配套实机/仿真截图
│   ├── 8089b-hardware.md            # 逸珑 8089B 硬件寄存器与总线实测基线
│   └── skill/                       # 面向其他龙芯 2F 机型复用的双适配 Skill（引导/内核 + 驱动）
├── src/
│   ├── build-all.sh                 # 一键全量可复现构建脚本
│   ├── arc/                         # 统一 ARC 引导器、HAL 扩展、龙芯 2F 缓存/TLB 与看门狗源码 (NT8089B.ELF)
│   ├── drivers/                     # 全部 NT 3.51 内核与 MME 硬件驱动 C 源码及 inf/ 安装清单
│   ├── tools/
│   │   ├── gui/                     # 原生 Win32 图形工具源码（YLSETUP.EXE、YLPANEL.EXE）
│   │   └── cli/                     # 备用命令行工具源码（ACTEST、WAVTEST、ECCTL、USBCTL、WIFICTL）
│   ├── nt-toolchain/                # 纯 Python MIPS PE/COFF 构建器、YLPK 自解压打包器、specs/ 与 ref/
│   └── tests/                       # G1–G4 自动化回归测试套件（静态审计、MIPS 机器码单测、宿主单测、QEMU 验收）
└── tools/
    ├── qemu-8089b/                  # 8089B 定制 QEMU 补丁与构建脚本（GPL-2.0）
    └── qemu-sm712/                  # QEMU SM712 1024x600 显卡模型源码与补丁（GPL-2.0）
```

---

## 三、编译与验证说明

### 3.1 编译环境要求

- **Linux（原生交叉编译）**：
  - `gcc-mipsel-linux-gnu` / `binutils-mipsel-linux-gnu`（MIPS III 小端交叉工具链，需确保 `mipsel-linux-gnu-gcc` 在 `PATH` 中）
  - `python3`（≥ 3.9）、`make`、`zip`、`shasum`（或 `sha256sum`）
  - Debian / Ubuntu 安装示例：
    ```bash
    sudo apt-get update && sudo apt-get install -y gcc-mipsel-linux-gnu binutils-mipsel-linux-gnu make python3 zip
    ```
- **macOS（通过 Lima Linux 虚拟机自动交叉编译）**：
  - 当本机未检测到 `mipsel-linux-gnu-gcc` 时，`src/build-all.sh` 会自动通过 SSH 将源码打包送入 Lima VM（默认实例 `nt351-r14`，可通过环境变量 `LIMA_SSH_CONFIG` 与 `LIMA_SSH_HOST` 覆盖）完成构建并取回产物。

### 3.2 一键全量构建

```bash
# 从源码完整重构建 NT8089B.ELF + 全部 14 个驱动/GUI/CLI 产物，打包单文件 YLSETUP.EXE 并更新 release/nt351/
./src/build-all.sh

# 仅执行构建自检与校验和打印，不修改 release/nt351/ 目录
./src/build-all.sh --check-only

# 构建并输出到独立候选目录（用于 CI 或发布前隔离验证）
./src/build-all.sh --candidate-dir /tmp/nt351-candidate
```

### 3.3 自动化回归验证

```bash
# 运行 G1（ELF/PE/YLPK 静态与校验审计）+ G2（MIPS III 机器码缓存单测 + 宿主驱动单测）
./src/tests/run_all.sh

# 运行全套 G1–G4（额外启动定制 QEMU-8089B 执行桌面/安装双模式冒烟与单文件 YLSETUP.EXE 双阶段 GUI 验收）
# 注：需在 media/ 目录备妥测试镜像 desktop-nt351.qcow2 与 SM712-R7-SATA.img.gz
./src/tests/run_all.sh --with-qemu
```

---

## 四、许可证

- 本仓库中由项目作者原创编写的全部源代码（包括 `src/arc/`、`src/drivers/`、`src/tools/`、`src/nt-toolchain/*.py`、`src/tests/` 与 `docs/`）均采用 **[MITNC-1.0 License](LICENSE)**（MIT + NO CLAUDE）发布。
- 本仓库中引用或包含的第三方组件与参考文件（如 `tools/qemu-8089b/`、`tools/qemu-sm712/` 中的 QEMU GPL-2.0 补丁，以及 `src/nt-toolchain/ref/` 中仅用于交叉链接符号解析的参考导入库等）均严格保留其原有版权与原许可证条款，详见 **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**。
