# Windows NT 3.51 MIPS on Lemote Yeeloong 8089B (Loongson-2F)

本项目实现了中文版 **Windows NT Workstation 3.51 (MIPS)** 在 **龙梦逸珑 8089B**（Loongson-2F + Bonito64 + CS5536 + SM712 + ENE KB3310B EC）真机上的完整原生移植、硬件驱动套件、L1/L2 缓存加速、USB 1.1/2.0 协议栈与板载 802.11b/g WPA2-PSK 无线网卡驱动。完整技术架构与代码说明详见 [`docs/PROJECT_HANDOFF.md`](docs/PROJECT_HANDOFF.md)。

## 里程碑成果概览

- **M0 统一引导、总线底座与常驻黑匣子看门狗 (`NT8089B.ELF`)**：单文件支持「正常启动桌面」与「中文文本安装」3 秒双项菜单、PMON 免手敲开机自启、Bonito64 PCI 配置空间读写（含南桥 CS5536 USB `00:0e.4/5` 隔离配置头交接）、CPU `IP6`（Bonito PCI IRQ）+ `IP2`（CS5536 8259 PIC）双中断路由，以及常驻 CPU `IP7`（`IRQL 28`）硬件看门狗与 SM712 顶部显存诊断横幅。
- **M1 高彩显示 (`SM712.SYS`)**：Silicon Motion SM712 `1024×600` 16-bit（65,536 色 RGB565，60 Hz）原生显示驱动。
- **M2 网络与音频 (`RTL8139.SYS` / `CS5536AC.SYS` + `CS5536AC.DLL`)**：Realtek RTL8139 NDIS 3.0 有线网卡（4 槽 FIFO 背压、DHCP / TCP/IP）+ CS5536 AC'97 / ALC203 内核与异步 MME WaveOut 音频驱动（支持硬件指针单调进度与 BM0 原地暂停/恢复）。
- **M2.5 笔记本电源与 EC 管理 (`YLPOWER.SYS` + `ECCTL.EXE`)**：系统关机自动断电（`yl2f89_shutdown`）、KB3310B EC 跨驱动互斥访问、电池/温度/风扇监控、0–8 级 LCD 背光调节与 M3 缓存遥测。
- **M3 龙芯 2F 缓存加速**：启用 64 KiB 4-way L1 I/D + 512 KiB 4-way L2 Write-Back 缓存，实现全路径同色感知 TLB 与全 PFN 无缓存一致性状态机（桌面负载同色装填占比约 **99%**）。
- **M4.1 + M4.2 USB 1.1/2.0 协议栈与外设 (`USB8089.SYS` + `USBCTL.EXE`)**：原生支持 NEC `uPD720102` 与南桥 `CS5536` 两组 **EHCI 2.0 + OHCI 1.1** 控制器及外接 Hub、有线/2.4GHz 无线复合 HID 键鼠、板载 `0bda:0158` SD 读卡器（`S:`）与双外接 U 盘（`U:` / `V:`）热插拔，以及大容量 `FAT32` 写时复制回滚传输工具 `USBCTL.EXE`。
- **M4.3 板载 Realtek RTL8187B 无线网卡 (`RTL8187B.SYS` + `WIFICTL.EXE`)**：驱动机身内置 `0bda:8189` + `RTL8225z2` NDIS 3.0 802.11b/g 无线网卡，支持开放网络（含隐藏 SSID）、WEP-40/104、WPA2-PSK (`AES-CCMP` + 标准 `Group-TKIP` + 48-bit 防重放)、EC 射频开关与开机自动重连。
- **M5 原生 OEM 图形化配套工具集 (`YLSETUP.EXE` + `YLPANEL.EXE`)**：采用 Windows NT 3.51 经典原生 3D 界面设计，提供**单文件自解压**图形化驱动安装程序 **「逸珑 8089B 驱动安装程序」(`YLSETUP.EXE`)**（通过 `YLPK8089` LZSS+CRC32 PE 覆盖区将全部 17 个驱动/INF/控制中心/CLI 工具内嵌进单个 ~238 KB 可执行文件，零外部目录依赖，一次性完成全部驱动安装、网卡 NCPA 引导、`C:\DRV8089\` INF/CLI 归档与程序管理器 **「逸珑 8089B」** 程序组创建）与五选项卡 **「8089B 控制中心」(`YLPANEL.EXE`)**（集成电源/背光、无线网络、USB 总线拓扑详情与双栏 FAT32 存储管理、MME 音频测试，以及同色缓存遥测/看门狗/HID/EC 寄存器高级诊断）。

## 仓库目录结构

```text
.
├── src/
│   ├── build-all.sh             # 一键全量可复现构建脚本（生成 NT8089B.ELF + 单文件自解压 YLSETUP.EXE 并打包至 release/nt351/）
│   ├── arc/                     # M0/M2/M3/M4 统一 ARC 引导器、PMON 交接、HAL 总线扩展与龙芯 2F 缓存/TLB 源码
│   ├── drivers/                 # 全部 NT 3.51 内核/MME 硬件驱动源码（显卡/有线/音频/电源/USB/无线）与 inf/ 安装清单
│   ├── tools/                   # 用户态配套工具源码：gui/（YLSETUP/YLPANEL 图形工具）与 cli/（备用命令行工具）
│   ├── nt-toolchain/            # 纯构建工具链：MIPS PE 构建器（含 .rsrc 图标与 .bss 裁剪）、YLPK 打包器、specs/ 与 ref/ 导入库
│   └── tests/                   # 配套 G1–G4 自动化回归测试套件（MIPS III 机器码单测、宿主驱动单测、QEMU 冒烟与单文件双阶段 GUI 验收）
├── docs/                        # 完整项目交接文档 (PROJECT_HANDOFF.md)、硬件寄存器基线、路线图与发布审查记录
├── release/
│   └── nt351/                   # 最终交付产物目录（Yeeloong8089B-NT351/ 精简 5 文件、Yeeloong8089B-NT351.zip、nt8089b-debug.elf）
├── tools/
│   ├── qemu-8089b/              # 8089B 定制 QEMU 模拟器 (bin/qemu-system-mips64el) 与补丁
│   └── qemu-sm712/              # QEMU SM712 1024x600 设备模型源码与补丁
└── media/                       # 本地 QEMU 回归测试磁盘镜像（gitignored：desktop-nt351.qcow2、SM712-R7-SATA.img.gz）
```

## 构建与回归测试

```bash
# 从源码完整重构建全部固件、驱动、GUI 工具并更新 release/nt351/
./src/build-all.sh

# 运行全套 G1–G4 静态、机器码/宿主单测、QEMU 双模式冒烟与双阶段 GUI 安装/控制中心回归
./src/tests/run_all.sh --with-qemu
```
