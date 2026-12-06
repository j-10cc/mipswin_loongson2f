# Windows NT Workstation 4.0 MIPS on Lemote Yeeloong 8089B (Loongson-2F)

本项目实现了 **Windows NT Workstation 4.0 (MIPS, Build 1381.1)** 在 **龙梦逸珑 8089B**（`Loongson-2F` + `Bonito64` + `CS5536` + `SM712` + `ENE KB3310B EC`）真机上的完整原生移植，提供统一 ARC 引导固件、全套板载硬件驱动、龙芯 2F L1/L2 同色感知缓存加速、内核态 GDI 影子显存加速、USB 1.1/2.0 滚轮键鼠与动态盘符存储、板载 802.11b/g WPA2-PSK 无线网卡驱动，以及 Windows NT 4.0 Explorer 风格的图形化单文件安装程序与双语控制中心。

- **项目架构与技术交接文档**：[`docs/PROJECT_HANDOFF_NT4.md`](docs/PROJECT_HANDOFF_NT4.md)
- **代码审查与整改复核记录**：[`docs/PROJECT_REVIEW_NT4.md`](docs/PROJECT_REVIEW_NT4.md) · [`docs/PROJECT_REMEDIATION_NT4.md`](docs/PROJECT_REMEDIATION_NT4.md)
- **桌面图标透明文字小工具说明**：[`docs/nt4-desktext.md`](docs/nt4-desktext.md)
- **硬件寄存器基线**：[`docs/8089b-hardware.md`](docs/8089b-hardware.md)

---

## 一、硬件支持与交付组件矩阵

本项目**无需修改磁盘上的原版 Windows NT 4.0 MIPS 内核二进制**（所有平台桥接均通过引导器内存态指令指纹校验补丁与标准 NT 驱动完成）：

| 子系统 | 交付组件 | 实现特性 |
|---|---|---|
| **引导 / HAL / 缓存** | `NT4-8089B.ELF` (`NT48089B.ELF`) | PMON2000 交接与自启、3 秒三模式菜单（默认 M3.2 缓存 / Setup 安装 / Safe Uncached）、Bonito64 + CS5536 PCI 桥接、`IP6` + `IP2` 双中断路由、龙芯 2F `64 KiB` L1 + `512 KiB` L2 同色感知写回缓存、常驻 `IP7` 硬件看门狗 |
| **显示加速** | `SM712.SYS` + `SM712FB.DLL` | Silicon Motion SM712 `1024×600` 16-bit（RGB565，60 Hz）微端口 + 面向 `WIN32K.SYS` 的可缓存 RAM 影子表面与 32-bit 突发脏矩形刷新驱动 |
| **有线网络** | `RTL8139.SYS` | Realtek RTL8139 NDIS 微端口 10/100M 以太网（DHCP / TCP/IP） |
| **全双工音频** | `CS5536AC.SYS` + `CS5536AC.DLL` | AMD CS5536 AC'97 + Realtek ALC203 全双工 48 kHz 音频，单 DLL 完整实现 WaveOut、WaveIn 录音、任务栏小喇叭系统混音器 (`mxdMessage`/`auxMessage`) 与四复音 GM MIDI 软波表 (`modMessage`) |
| **电源与 EC** | `YLPOWER.SYS` + `ECCTL.EXE` | 跨驱动自旋锁保护的 ENE KB3310B EC 电池/温度/风扇监控、0–8 级背光调节、M3 缓存命中率遥测与软关机自动断电 |
| **USB 1.1/2.0** | `USB8089.SYS` + `USBMON.EXE` + `USBCTL.EXE` | NEC `uPD720102` + CS5536 双引擎 EHCI 2.0 / OHCI 1.1、Hub、有线/无线复合 HID 键鼠（支持原生 `MOUSE_WHEEL` 滚轮）、常驻 `S:` SD 读卡器与 Explorer 动态热插拔 `U:`/`V:` U 盘 |
| **无线网络** | `RTL8187B.SYS` + `WIFICTL.EXE` | 适配 NT 4.0 NDIS 4.0 ABI 的板载 Realtek RTL8187B (`0bda:8189`) 802.11b/g 驱动（开放 / 隐藏 SSID / WEP / WPA2-PSK AES-CCMP + Group-TKIP + EC 射频开关 + 开机自动重连） |
| **原生 GUI 套件** | `YLSETUP.EXE` + `YLPANEL.EXE` + `DESKTEXT.EXE` | 单文件自解压安装器（内嵌全部驱动/工具与可选简体中文显示包）+ 双语五页签「8089B 控制中心」+ Explorer 桌面图标文字透明工具 |

---

## 二、仓库目录结构

```text
.
├── LICENSE                          # MIT 开源许可证（本项目原创源码）
├── THIRD_PARTY_NOTICES.md           # 第三方组件与参考资产版权声明
├── README.md                        # 本说明文档
├── docs/                            # 硬件基线、架构交接文档、审查与复核报告及归档测试结果
├── release/
│   └── nt4/
│       ├── Yeeloong8089B-NT4/       # 最终真机交付目录（含引导 ELF、YLSETUP/YLPANEL、分模块驱动与 SHA256SUMS）
│       ├── Yeeloong8089B-NT4.zip    # 一体化真机部署压缩包
│       ├── DESKTEXT.EXE             # NT 4.0 Explorer 桌面图标文字背景透明切换工具
│       └── nt4-8089b-debug.elf      # 带符号表的引导器调试镜像（供 QEMU 自动化验证使用）
├── src/
│   ├── build-nt4.sh                 # 唯一顶层可复现构建与机器码门禁审计脚本
│   ├── arc/                         # NT 4.0 ARC 引导器、HAL 桥接、龙芯 2F 同色缓存与看门狗源码
│   ├── probe/handoff/               # PMON2000 交接、Bonito/CS5536 PCI 与 SM712 板级初始化底层模块
│   ├── nt-toolchain/                # 纯 Python MIPS PE/COFF 构建器与平台共用底层驱动源码
│   ├── assets/zh-display/           # 供 YLSETUP.EXE 打包内嵌的可选简体中文显示字体与代码页资产
│   └── tools/nt4/                   # NT 4.0 专用驱动、MME 音频、USB、Wi-Fi、GUI 源码及配套回归测试套件
└── tools/
    ├── qemu-8089b/                  # 8089B 定制 QEMU 10.0.13 补丁、引导辅助脚本与本地仿真二进制目录
    └── qemu-sm712/                  # QEMU SM712 1024×600 设备模型源码与补丁
```

---

## 三、从源码可复现构建与验证

### 1. 全量构建发布产物

在装有 `mipsel-linux-gnu-gcc`、`mipsel-linux-gnu-ld` 与 Python 3 的环境（或在 macOS 上配合默认 Lima 交叉编译虚拟机）运行：

```bash
./src/build-nt4.sh
```

构建脚本会完整重编译 `NT4-8089B.ELF` 与全部 17 个 MIPS PE 驱动/DLL/GUI/CLI 工具，自动执行机器码安全门禁（零 `0x00000000` 指令字、零 64 位/非对齐访存指令、CP0 `$22` 分支预测防护与生产纯净度门禁），打包 `YLSETUP.EXE` 并校验更新 `release/nt4/Yeeloong8089B-NT4/SHA256SUMS` 与 `release/nt4/Yeeloong8089B-NT4.zip`。

### 2. QEMU 自动化回归测试套件

仓库保留了配套 QEMU 模拟器补丁（`tools/qemu-8089b/`、`tools/qemu-sm712/`）及自动化验证脚本（需本地 `media/nt4/` 测试镜像与 `tools/qemu-8089b/bin/qemu-system-mips64el`）：

```bash
# N0 引导与桌面启动冒烟验证
python3 src/tools/nt4/verify_n0_qemu8089b.py --disk media/nt4/nt4-8089b-desktop-test.raw --out /tmp/nt4-n0-out

# F01–F12 增量故障注入与边界回归套件
python3 src/tools/nt4/verify_f01_f12_nt4.py --build-test --run-qemu
```

---

## 四、开源许可声明

- 本仓库原创源码、构建脚本、测试套件与文档采用 **[MIT License](LICENSE)** 发布。
- 仓库中包含的 QEMU 补丁与第三方参考资产严格保留其原有版权与许可证条款，详见 **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**。
