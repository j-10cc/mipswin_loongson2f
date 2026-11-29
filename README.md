# Windows NT 3.51 MIPS on Lemote Yeeloong 8089B (Loongson-2F)

本项目实现了中文版 **Windows NT Workstation 3.51 (MIPS)** 在 **龙梦逸珑 8089B**（Loongson-2F + Bonito64 + CS5536 + SM712 + ENE KB3310B EC）真机上的完整原生移植、硬件驱动套件、L1/L2 缓存加速、USB 1.1/2.0 协议栈与板载 802.11b/g WPA2-PSK 无线网卡驱动。

## 里程碑进度

- **M0 统一引导、总线底座与常驻黑匣子看门狗 (`NT8089B.ELF`)**（真机已验收 + M4 常驻诊断增强）：单文件支持「正常启动桌面」与「中文文本安装」3 秒双项菜单、PMON 免手敲开机自启、Bonito64 PCI 配置空间读写（含南桥 CS5536 USB `00:0e.4/5` 隔离配置头交接）、CPU `IP6`（Bonito PCI IRQ）+ `IP2`（CS5536 8259 PIC）双中断路由，以及常驻 CPU `IP7`（`IRQL 28`）硬件看门狗与 SM712 顶部显存诊断横幅（支持高 IRQL 卡死 3.5 秒自触发、`KeBugCheckEx` 拦截、连按 3 次 `ScrollLock` 手动开关与 `usbctl diag` 查看）。
- **M1 高彩显示 (`SM712.SYS`)**（真机已验收）：Silicon Motion SM712 `1024×600` 16-bit（65,536 色 RGB565，60 Hz）原生显示驱动。
- **M2 网络与音频 (`RTL8139.SYS` / `CS5536AC.SYS` + `CS5536AC.DLL`)**（真机已验收）：Realtek RTL8139 NDIS 3.0 有线网卡（DHCP / TCP/IP 局域网通信）+ CS5536 AC'97 / ALC203 内核与 MME WaveOut 音频驱动。
- **M2.5 笔记本电源与 EC 管理 (`YLPOWER.SYS` + `ECCTL.EXE`)**（真机已验收）：系统关机自动断电（`yl2f89_shutdown`）、KB3310B EC 电池电压/电流/容量监控、CPU 温度/风扇状态读取、0–8 级 LCD 背光亮度调节。
- **M3 龙芯 2F 缓存加速**（真机已验收）：启用 64 KiB 4-way L1 I/D + 512 KiB 4-way L2 Write-Back 缓存，实现全路径同色感知 TLB，真机实测同色缓存命中率 **99%**。
- **M4.1 + M4.2 USB 1.1/2.0 协议栈与外设 (`USB8089.SYS` + `USBCTL.EXE`)**（真机已验收）：
  - 原生支持 NEC uPD720102（`00:09.0/1`，`bonito_irq 39`）与南桥 CS5536（`00:0e.4/5`，`IRQ 11`）两组 **EHCI 2.0 (480 Mbps) + Companion OHCI 1.1 (1.5/12 Mbps)** 控制器及 1 层外接 USB Hub；
  - 支持有线及 **2.4GHz 一拖二无线复合接收器** USB HID 键盘与鼠标（支持 1-bit NKRO 位图与 6KRO 数组键盘、8/12/16-bit 鼠标及 100 Hz 独立 DPC 收割，与本机 PS/2 键盘触摸板共存、免重启即插即用）；
  - 支持板载 Realtek `0bda:0158` SD 读卡器（固定盘符 `S:`）与任意物理 USB 口接入的第 1、第 2 块外接 U 盘（动态槽位 `U:` / `V:`）免重启热插拔，`FAT16` 原生挂载盘符 + `USBCTL.EXE` 内置大容量 `FAT32` 长文件名浏览与 `pull/push` 双向传输；
  - 导出 4 KiB 异步/同步 Bulk 与 Control URB 内核接口供 **M4.3 (`RTL8187B.SYS`)** 调用。
- **M4.3 板载 Realtek RTL8187B 无线网卡与 WPA2-PSK 协议栈 (`RTL8187B.SYS` + `WIFICTL.EXE` + `OEMNADWL.INF`)**（真机已验收）：
  - 原生支持逸珑 8089B 机身内置 USB 2.0 无线网卡 **Realtek RTL8187B (`0bda:8189`) + RTL8225z2 射频前端**，及 KB3310B EC 硬件射频开关（`0xF4FA`）；
  - 以标准 **NDIS 3.0 802.3 微端口** 呈现给 NT 3.51 `TCPIP.SYS` / `NetBT`，与有线网卡 `RTL8139.SYS` 并存，原生支持 DHCP 与静态 IP；
  - 内置独立零外部依赖 **IEEE 802.11i WPA2-PSK (`PBKDF2-HMAC-SHA1` + 四次 EAPOL 握手 + `AES-128-CCMP` + `RFC 3394` GTK 解包)**、**WEP-40/104**、开放网络（含隐藏 SSID 定向探测）及混合路由器 **Group-TKIP** 广播兼容，可通过 `WIFICTL.EXE` 完成扫描、连接、射频开关与开机自动重连配置。

## 目录结构

```text
.
├── build-all.sh                 # 一键全量可复现构建脚本（生成 NT8089B.ELF + 全部 12 个 NT 驱动/工具 + 发布包）
├── arc/                         # M0/M2/M3/M4 统一 ARC 引导器、HAL 总线扩展与龙芯 2F 缓存/TLB 源码
├── probe/handoff/               # PMON 固件交接、Bonito/CS5536 PCI 与 SM712 板级探针底层模块
├── nt-toolchain/                # NT 3.51 MIPS PE 驱动/DLL/EXE 构建器、全套驱动源码、导入符号表与参考库
├── tools/
│   ├── qemu-8089b/              # 8089B 定制 QEMU 模拟器二进制 (bin/qemu-system-mips64el)、补丁与引导辅助脚本
│   └── qemu-sm712/              # QEMU SM712 1024x600 设备模型源码与补丁
├── release/
│   ├── Yeeloong8089B-NT351/     # 最终交付目录（含 NT8089B.ELF、M1~M4 各模块驱动、安装脚本与 SHA256SUMS）
│   └── Yeeloong8089B-NT351.zip  # 打包好的真机部署压缩包
├── media/
│   ├── desktop-nt351.qcow2      # 已安装好中文版 NT 3.51 桌面的 QEMU 验证镜像
│   └── SM712-R7-SATA.img.gz     # 8089B 初始中文文本安装源 SATA 磁盘镜像
└── docs/                        # 8089B 真机硬件基线、M0~M3 定版记录与 M4 路线图
```

## 一键从源码完整重构建

```bash
./build-all.sh
```

脚本会从源码完整重编译 `NT8089B.ELF`、`SM712.SYS`、`RTL8139.SYS`、`CS5536AC.SYS`、`CS5536AC.DLL`、`ACTEST.EXE`、`WAVTEST.EXE`、`YLPOWER.SYS`、`ECCTL.EXE`、`USB8089.SYS`、`USBCTL.EXE`、`RTL8187B.SYS`、`WIFICTL.EXE`，自动更新 `release/Yeeloong8089B-NT351/SHA256SUMS` 并生成 `release/Yeeloong8089B-NT351.zip`。
