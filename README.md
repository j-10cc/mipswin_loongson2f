# Windows NT Workstation 4.0 MIPS on Lemote Yeeloong 8089B (Loongson-2F)

本项目实现了 **Windows NT Workstation 4.0 (MIPS, Build 1381.1)** 在 **龙梦逸珑 8089B**（`Loongson-2F` + `Bonito64` + `CS5536` + `SM712` + `ENE KB3310B EC`）笔记本真机上的完整原生移植，提供统一 ARC 引导固件、全套板载硬件驱动、龙芯 2F L1/L2 同色感知缓存加速、内核态 GDI 影子显存加速、USB 1.1/2.0 滚轮键鼠与动态热插拔存储、板载 802.11b/g WPA2-PSK 无线网卡驱动，以及原生 Win32 4.0 风格的单文件图形安装程序与中英双语控制中心。

- **终端用户完整安装与使用手册**：[`docs/USER_MANUAL.md`](docs/USER_MANUAL.md)（含从原装未修改 NT 4.0 MIPS 安装介质出发的分步指南、控制中心实机截图与 FAQ）
- **发布包下载**：[GitHub Releases](https://github.com/j-10cc/mipswin_loongson2f/releases)（下载 `Yeeloong8089B-NT4.zip`）
- **硬件寄存器基线与龙芯 2F 机型适配技能**：[`docs/8089b-hardware.md`](docs/8089b-hardware.md) · [`docs/skill/`](docs/skill/)

---

## 一、项目目标与硬件支持矩阵

本项目的目标是在逸珑 8089B 真机上**无需修改磁盘上的原版 Windows NT 4.0 MIPS 系统内核文件**（所有底层平台适配均通过引导器内存态指令指纹热补丁与标准 NT 驱动完成），提供开箱即用、全硬件就绪的 Windows NT 4.0 桌面体验：

| 子系统 | 交付组件 | 实现特性 |
|---|---|---|
| **引导 / HAL / 缓存** | `NT48089B.ELF` + `HAL8089B.DLL` | PMON2000 固件交接与免手敲自启、3 秒三模式菜单（默认 M3.2 缓存 / Setup 安装 / Safe Uncached）、Bonito64 + CS5536 PCI 桥接、`IP6` + `IP2` 双中断路由、龙芯 2F `64 KiB` L1 + `512 KiB` L2 同色感知写回缓存、常驻 `IP7` 硬件看门狗 |
| **高彩显示加速** | `SM712.SYS` + `SM712FB.DLL` | Silicon Motion SM712 `1024×600` 16-bit（65,536 色 RGB565，60 Hz）微端口 + 面向内核态 `WIN32K.SYS` 的可缓存系统内存影子表面与 32-bit 突发写脏矩形加速驱动 |
| **有线网络** | `RTL8139.SYS` | Realtek RTL8139 NDIS 微端口 10/100M 以太网（DHCP / 静态 TCP/IP） |
| **全双工音频与波表** | `CS5536AC.SYS` + `CS5536AC.DLL` | AMD CS5536 AC'97 + Realtek ALC203 全双工 48 kHz 音频，单 DLL 完整导出 WaveOut 播放、WaveIn 录音、任务栏小喇叭系统混音器 (`mxdMessage`/`auxMessage`) 与四复音 General MIDI 软波表 (`modMessage`) |
| **电源与 EC 管理** | `YLPOWER.SYS` + `YLRAMD.SYS` | 跨驱动自旋锁保护的 ENE KB3310B EC 电池电量/电压/电流监控、CPU 温度/风扇读取、0–8 级 LCD 背光调节、M3 缓存命中率遥测、软关机自动断电，以及可选 >256 MB 高端内存 `R:` RAM Disk |
| **USB 1.1/2.0 协议栈** | `USB8089.SYS` + `USBMON.EXE` | NEC `uPD720102` + CS5536 双引擎 EHCI 2.0 / OHCI 1.1、外接 Hub、有线/无线复合 HID 键鼠（原生支持 `MOUSE_WHEEL` 滚轮）、常驻 `S:` SD 读卡器与 Explorer 动态热插拔 `U:`/`V:` U 盘 |
| **板载无线网络** | `RTL8187B.SYS` | 适配 NT 4.0 NDIS 4.0 ABI 的板载 Realtek RTL8187B (`0bda:8189` + `RTL8225z2`) 802.11b/g 无线驱动（开放 / 隐藏 SSID / WEP / WPA2-PSK AES-CCMP + Group-TKIP + EC 射频联动 + 开机自动重连） |
| **简体中文与输入法** | `SimSun` + `CP936` + `YLIME.EXE` / `YLIMEHK.DLL` | 全系统简体中文显示适配（`SimSun`/`NSimSun`、`C_936`/`C_10008`/`PRC`/`PRCP` NLS 结构校验与自愈、`ACP=936`/`OEMCP=936`/`Default=0804`/`MS Shell Dlg=SimSun`、可逆备份与 `/restore-zh` 三阶段回退）+ 原生智能拼音输入法（经典 3D 浮动状态条与托盘图标、动态候选框、鼠标选词与翻页、全半角/中英标点切换、跨窗焦点安全隔离） |
| **原生 GUI 套件** | `YLSETUP.EXE` + `YLPANEL.EXE` + `DESKTEXT.EXE` | 纯英文单文件自解压安装器（内嵌 27 项经 CRC32 校验的驱动、工具、简体中文与智能拼音载荷）+ 中英双语五选项卡「8089B 控制中心」（含介质绑定 UTF-16LE 中文长文件名双栏传输）+ Explorer 桌面图标文字背景透明切换工具 |

---

## 二、代码目录结构

```text
.
├── LICENSE                          # MITNC-1.0 许可证（本项目原创源码、脚本与文档）
├── THIRD_PARTY_NOTICES.md           # 第三方组件与参考资产版权及原许可证声明
├── README.md                        # 项目总览与编译说明（本文档）
├── docs/
│   ├── USER_MANUAL.md               # 终端用户完整安装、驱动部署与控制中心图文使用手册
│   ├── images/                      # 用户手册配套实机界面截图
│   ├── 8089b-hardware.md            # 逸珑 8089B 硬件寄存器与总线实测基线
│   └── skill/                       # 面向其他龙芯 2F 机器复用的 NT 4.0 双适配 Skill（内核引导 + 驱动程序）
├── src/
│   ├── build-nt4.sh                 # 唯一顶层可复现构建、机器码门禁审计与发布包生成脚本
│   ├── arc/                         # NT 4.0 ARC 引导固件、内核/HAL 补丁、龙芯 2F 同色缓存与看门狗源码
│   ├── probe/handoff/               # PMON2000 交接、Bonito/CS5536 PCI 配置与 SM712 板级底层模块
│   ├── nt-toolchain/                # 纯 Python MIPS PE/COFF 驱动构建器、平台基础 HAL 与共用硬件驱动源码
│   ├── assets/zh-display/           # 供 YLSETUP.EXE 打包内嵌的简体中文宋体字库与 CP936/排序 NLS 资产
│   └── tools/nt4/
│       ├── gui/                     # 原生 Win32 图形工具源码（ylsetup.c、ylpanel.c、desktext.c）
│       ├── ime/                     # 原生智能拼音输入法源码与词库生成器（ylime.c、ylimehk.c、gen_pinyin_dict.py）
│       ├── usb8089/                 # NT 4.0 USB 1.1/2.0 主机栈、滚轮 HID、存储驱动与热插拔守护源码
│       ├── wifi/                    # 板载 RTL8187B NDIS 4.0 WPA2-PSK 无线驱动与命令行配置工具源码
│       ├── inf/                     # 有线/无线网卡与显示驱动标准安装清单 (INF)
│       ├── specs/ & refs/           # 各 PE 目标导入符号表与纯合成导出符号参考桩
│       └── verify_*.py              # QEMU 8089B 引导冒烟与增量故障注入自动化回归套件
└── tools/
    ├── qemu-8089b/                  # 8089B 定制 QEMU 10.0.13 补丁（64-TLB / Bonito IRQ）与引导辅助脚本
    └── qemu-sm712/                  # QEMU SM712 1024×600 设备模型源码与补丁
```

---

## 三、编译与验证说明

### 1. 构建环境依赖

- **Python 3**（3.9+，仅使用标准库，无需额外安装第三方 pip 包）
- **MIPS 小端交叉编译工具链**：`mipsel-linux-gnu-gcc`、`mipsel-linux-gnu-ld`、`mipsel-linux-gnu-strip`（支持 `-march=mips3 -mabi=32 -Wa,-mfix-loongson2f-jump,-mfix-loongson2f-nop`）
  - **Linux 主机**：直接安装发行版 `gcc-mipsel-linux-gnu` / `binutils-mipsel-linux-gnu` 即可本地编译。
  - **macOS 主机**：脚本在本地未检测到 `mipsel-linux-gnu-gcc` 时，会自动通过 SSH 调用 Lima Linux 虚拟机（可通过环境变量 `LIMA_SSH_CONFIG` 与 `LIMA_SSH_HOST` 指定，默认 `~/.lima/nt351-r14/ssh.config` / `lima-nt351-r14`）在内存盘 `/dev/shm` 中完成隔离编译。

### 2. 一键全量可复现构建

在仓库根目录执行：

```bash
./src/build-nt4.sh
```

脚本会自动完成以下全部流程：
1. 从源码编译全部 **20 个 MIPS PE 二进制**（`SM712.SYS`、`SM712FB.DLL`、`RTL8139.SYS`、`CS5536AC.SYS`、`CS5536AC.DLL`、`ACTEST.EXE`、`WAVTEST.EXE`、`YLPOWER.SYS`、`YLRAMD.SYS`、`ECCTL.EXE`、`USB8089.SYS`、`USBCTL.EXE`、`USBMON.EXE`、`RTL8187B.SYS`、`WIFICTL.EXE`、`YLSETUP.EXE`、`YLPANEL.EXE`、`DESKTEXT.EXE`、`YLIMEHK.DLL`、`YLIME.EXE`），并逐函数执行龙芯 2F 机器码门禁（零 `0x00000000` 指令字、零 64 位/非对齐访存指令、CP0 `$22` 分支预测防护）与生产纯净度门禁校验；
2. 将 `SM712FB.DLL` 嵌入引导器头文件并编译 `NT48089B.ELF`，校验可执行段指令完整性；
3. 将全部驱动、INF 清单、`YLPANEL.EXE`、CLI 工具、简体中文显示资产与原生智能拼音输入法（共 **27 项载荷**）经 DEFLATE + BasePatch 压缩并附带 CRC32 校验打包进单文件 `YLSETUP.EXE`；
4. 更新 `release/nt4/Yeeloong8089B-NT4/` 下的最终用户交付文件、生成 `SHA256SUMS` 并重新打包 `release/nt4/Yeeloong8089B-NT4.zip`。

### 3. 运行 QEMU 8089B 仿真回归测试（可选）

若已按 [`tools/qemu-8089b/README.md`](tools/qemu-8089b/README.md) 与 [`tools/qemu-sm712/README.md`](tools/qemu-sm712/README.md) 编译好定制 QEMU 二进制（置于 `tools/qemu-8089b/bin/qemu-system-mips64el`）并准备好本地 `media/nt4/` 测试磁盘镜像，可执行：

```bash
# N0 引导、同色缓存与桌面启动冒烟验证
python3 src/tools/nt4/verify_n0_qemu8089b.py --disk media/nt4/nt4-8089b-desktop-test.raw --out /tmp/nt4-n0-out

# F01–F12 内核/驱动边界与故障注入回归套件
python3 src/tools/nt4/verify_f01_f12_nt4.py --build-test --run-qemu
```

---

## 四、开源许可证声明

- 本项目原创源码、构建与打包工具、自动化测试套件及项目文档（位于 `src/` 与 `docs/`）采用 **[MITNC-1.0 License](LICENSE)**（MIT + NO CLAUDE）发布。
- 本仓库中引用或包含的第三方组件与参考资产（如 `tools/qemu-8089b/`、`tools/qemu-sm712/` 中的 QEMU `GPL-2.0-or-later` 补丁与设备模型，以及 `src/assets/zh-display/` 中的可选字库与代码页组件等）均严格保留其原有版权与原许可证条款，详见 **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**。
