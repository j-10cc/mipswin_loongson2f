# 龙梦逸珑 8089B Windows NT 4.0 MIPS 用户使用手册

本手册面向 **龙梦逸珑 8089B（Lemote Yeeloong 8089B，Loongson-2F）** 真机用户，完整介绍如何从**原装未修改的 Windows NT Workstation 4.0 MIPS 安装介质**出发，完成磁盘分区与安装源准备、PMON2000 引导设置、操作系统安装、全套硬件驱动与可选简体中文支持一键部署、控制中心操作、桌面透明文字小工具使用及常见问题排查。

---

## 目录

1. [准备工作与发布包说明](#1-准备工作与发布包说明)
2. [磁盘分区与从原版介质制作安装源](#2-磁盘分区与从原版介质制作安装源)
3. [PMON2000 引导设置与启动菜单](#3-pmon2000-引导设置与启动菜单)
4. [安装 Windows NT Workstation 4.0 操作系统](#4-安装-windows-nt-workstation-40-操作系统)
5. [一键安装全套硬件驱动、中文支持与网络配置](#5-一键安装全套硬件驱动中文支持与网络配置)
6. [「8089B 控制中心」操作指南](#6-8089b-控制中心操作指南)
7. [常见问题排查 (FAQ)](#7-常见问题排查-faq)

---

## 1. 准备工作与发布包说明

### 1.1 所需硬件与软件

- **目标设备**：龙梦逸珑 8089B 笔记本（`Loongson-2F` + `Bonito64` + `CS5536` + `SM712` + `ENE KB3310B EC`），内置 2.5 英寸 SATA 硬盘（建议先通过 USB-SATA 转接线/硬盘盒连接到另一台电脑完成分区与安装源拷贝）。
- **原装操作系统介质**：一份**原装未修改的英文版 Windows NT Workstation 4.0 (MIPS, Build 1381.1) 安装光盘或 ISO 镜像**（光盘根目录须包含 `CDROM_W.40` 文件与 `MIPS/` 目录）。
- **本项目发布包**：从 [GitHub Releases](https://github.com/j-10cc/mipswin_loongson2f/releases) 下载并解压 `Yeeloong8089B-NT4.zip`，内含以下 **9 个文件**：

| 文件 | 用途说明 |
|---|---|
| `NT48089B.ELF` | 统一 ARC 引导固件、HAL 总线/中断桥接、龙芯 2F L1/L2 同色感知缓存加速与常驻硬件看门狗 |
| `boot.cfg` | PMON2000 启动菜单配置文件示例 |
| `HAL8089B.DLL` | 逸珑 8089B 平台基础 HAL（配合原版 NT 4.0 MIPS 介质全新安装时放入第 1 分区 `MIPS\`） |
| `SM712.SYS` | SM712 视频微端口驱动（全新安装时放入第 1 分区 `MIPS\`，供安装阶段免软盘识别显卡） |
| `SM712FB.DLL` | SM712 影子帧缓冲加速显示驱动（全新安装时放入第 1 分区 `MIPS\`，使图形安装阶段直接运行于 `1024×600` 高彩模式） |
| `YLSETUP.EXE` | **单文件自解压**纯英文图形安装程序（内嵌全部 27 项驱动、INF 清单、双语控制中心、备用 CLI 工具、简体中文显示包、智能拼音输入法及可选高端内存 RAM Disk 驱动） |
| `DESKTEXT.EXE` | Explorer 桌面图标文字背景透明切换工具（支持双击切换与 `/on` 开机静默启用） |
| `README.txt` | 离线简明安装说明 |
| `SHA256SUMS` | 发布文件 SHA-256 校验清单 |

---

## 2. 磁盘分区与从原版介质制作安装源

由于逸珑 8089B 无内置光驱，且 PMON2000 与 Windows NT 4.0 MIPS ARC 引导器从本地 IDE/SATA 磁盘启动时需要读取 FAT16 分区，建议先在另一台电脑（Linux / macOS / Windows 均可）上准备硬盘。

### 2.1 分区规划（MBR + 双 FAT16 主分区）

请使用 **MBR（DOS）分区表** 创建 **2 个 FAT16（分区类型 `0x06`）主分区**：

| 分区 | 建议容量 | 文件系统 | 卷标 | 活动标记 | 用途 |
|---|---|---|---|---|---|
| **第 1 分区** (`wd0,0` / `Partition1`) | `200 MB ~ 300 MB` | FAT16 (`0x06`) | `BOOT` | 可选 | 存放 `NT48089B.ELF`、`boot.cfg`、`YLSETUP.EXE`、`DESKTEXT.EXE` 及 NT 4.0 安装源 |
| **第 2 分区** (`wd0,1` / `Partition2`) | `1 GB ~ 2 GB` | FAT16 (`0x06`) | `NT4` | **是（Active）** | Windows NT 4.0 系统与应用程序安装目标分区（FAT16 单分区上限 2 GB） |

> **注意**：请勿将第 1 或第 2 分区格式化为 FAT32 或 exFAT；PMON2000 与 NT 4.0 ARC 引导阶段仅识别 FAT16（系统安装完毕后，可在 NT 4.0 磁盘管理器中利用硬盘剩余空间创建额外的 NTFS 分区）。

### 2.2 在第 2 分区创建安装目标标记文件

`NT48089B.ELF` 在安装与首次引导阶段通过第 2 分区根目录下的 `NTDEST.TAG` 自动定位 `SystemPartition`。请在第 2 分区（`NT4`）根目录创建 `NTDEST.TAG`，内容为以下单行 ASCII 文本（末尾带 LF 换行符 `\n`，共 **23 字节**）：

```bash
# Linux / macOS 示例（假设第 2 分区挂载在 /Volumes/NT4）
printf '8089B SETUP TARGET NT4\n' > /Volumes/NT4/NTDEST.TAG
```

> 在 Windows 下可使用 PowerShell 生成无 BOM 的精确 23 字节文件：
> `[IO.File]::WriteAllBytes("E:\NTDEST.TAG", [Text.Encoding]::ASCII.GetBytes("8089B SETUP TARGET NT4`n"))`（将 `E:` 替换为第 2 分区盘符）。

### 2.3 在第 1 分区放置引导器与桌面安装工具

将本项目发布包中的以下 4 个文件拷贝到**第 1 分区（`BOOT`）根目录**：

- `NT48089B.ELF`
- `boot.cfg`
- `YLSETUP.EXE`
- `DESKTEXT.EXE`

### 2.4 从原装未修改的 NT 4.0 MIPS 安装介质准备 `MIPS` 安装目录

挂载你的原装 Windows NT Workstation 4.0 (MIPS) 光盘或 ISO 镜像，执行以下 4 步：

1. **拷贝光盘版本标记**：将原版光盘根目录下的 **`CDROM_W.40`** 拷贝到第 1 分区（`BOOT`）根目录。
2. **拷贝原始安装目录**：将原版光盘中的整个 **`MIPS/`** 目录完整拷贝到第 1 分区根目录（即路径为 `BOOT/MIPS/`）。
3. **放入 8089B 引导期平台组件**：将本项目发布包中的 **`HAL8089B.DLL`**、**`SM712.SYS`**、**`SM712FB.DLL`** 三个文件拷贝到第 1 分区的 `MIPS/` 目录中。
4. **修改 `MIPS/TXTSETUP.SIF`**：用纯文本编辑器打开第 1 分区的 `MIPS/TXTSETUP.SIF`（保持原文件 ANSI 编码与 `CRLF` 换行格式），完成以下 6 处修改，使原版安装程序从硬盘第 1 分区读取安装源并原生识别逸珑 8089B 主板与 SM712 显卡（全程免软驱提示）：

```ini
; 1. 在 [SetupData] 节中，找到被分号注释的 SetupSourceDevice 行并去掉行首分号：
[SetupData]
SetupSourceDevice = \device\harddisk0\partition1

; 2. 在 [SourceDisksFiles.mips] 节紧下方新增 3 行：
[SourceDisksFiles.mips]
hal8089b.dll = 1,,,,,,_x,1,3
sm712.sys    = 1,,,,,,_x,4,0,0
sm712fb.dll  = 1,,,,,,_x,2,0,0

; 3. 在 [Map.Computer]、[hal]、[Hal.Load]、[Computer] 四节中分别新增 loongson_up 条目：
[Map.Computer]
loongson_up     = LEMOTE-8089B

[hal]
loongson_up     = hal8089b.dll  , ,hal.dll

[Hal.Load]
loongson_up     = hal8089b.dll

[Computer]
loongson_up = "Lemote Yeeloong 8089B (Loongson-2F)",files.none

; 4. 在 [Map.Display]、[Display.Load]、[Display] 三节中分别新增 sm712 条目，
;    并在 [files.video] 节正上方新增 [files.sm712] 节：
[Map.Display]
sm712    = SM712

[Display.Load]
sm712    = sm712.sys

[files.sm712]
sm712.sys,4
sm712fb.dll,2

[Display]
sm712    = "Silicon Motion SM712 1024x600 RGB565",files.sm712,sm712
```

完成后，第 1 分区（`BOOT`）与第 2 分区（`NT4`）目录结构应如下所示：

```text
第 1 分区 (BOOT, FAT16)                 第 2 分区 (NT4, FAT16, Active)
├── NT48089B.ELF                        └── NTDEST.TAG
├── boot.cfg
├── YLSETUP.EXE
├── DESKTEXT.EXE
├── CDROM_W.40
└── MIPS/
    ├── SETUPLDR
    ├── TXTSETUP.SIF   (已完成上述条目补充)
    ├── HAL8089B.DLL   (来自本项目发布包)
    ├── SM712.SYS      (来自本项目发布包)
    ├── SM712FB.DLL    (来自本项目发布包)
    └── ...            (原装 NT 4.0 MIPS 光盘的其余全部文件)
```

安全弹出硬盘并装回逸珑 8089B 笔记本。

---

## 3. PMON2000 引导设置与启动菜单

### 3.1 首次手动引导验证

开机出现龙梦 Logo 时连续按键盘 **`C`** 键进入 `PMON>` 命令行，输入：

```text
PMON> load (wd0,0)/NT48089B.ELF
PMON> g
```

### 3.2 设置开机免手敲自动引导（推荐）

确认引导器可正常加载后，可在 `PMON>` 命令行执行以下两条环境变量设置（自动保存至主板 SPI Flash，永久生效）：

```text
PMON> set al (wd0,0)/NT48089B.ELF
PMON> set ShowBootMenu no
```

此后每次按下电源键开机都会直接进入 `NT48089B.ELF`，无需手工输入命令。

> **双系统用户提示**：若硬盘其他分区同时装有 Linux，可不执行 `set ShowBootMenu no`，直接利用第 1 分区根目录的 `boot.cfg`（或将其中的 `Windows NT Workstation 4.0 MIPS` 条目合并进现有 `boot.cfg`），在 PMON 启动菜单中按上下键切换系统。

### 3.3 `NT48089B.ELF` 启动菜单说明

- **全新安装前**（第 2 分区尚未安装系统）：`NT48089B.ELF` 会自动检测第 1 分区的 `MIPS\SETUPLDR` 并直接进入 Windows NT 4.0 蓝底文本安装界面。
- **系统文件复制完成后**：开机显示 **3 秒三模式引导菜单**：
  - **`[1] Windows NT Workstation 4.0 (Default - M3.2 L1/L2 Cache)`**：默认选项（按回车或等待 3 秒自动进入），启用龙芯 2F **64 KiB L1 + 512 KiB L2 同色感知写回缓存加速**。
  - **`[2] Windows NT Workstation 4.0 Setup`**：当第 1 分区保留安装源目录时显示，按 `2` 可重新进入文本安装程序。
  - **`[U] Windows NT Workstation 4.0 (Safe Uncached CCA=2)`**：按 `U` 以无缓存安全兼容模式启动系统，供极端硬件排障使用。

---

## 4. 安装 Windows NT Workstation 4.0 操作系统

1. **第一阶段：文本模式安装（蓝底文字界面）**
   - 进入 `Windows NT Workstation Setup` 后，按 **Enter** 开始安装；在大容量存储设备检测界面直接按 **Enter** 继续（`NT48089B.ELF` 已桥接板载 CS5536 IDE 控制器，`ATDISK.SYS` 原生识别硬盘）。
   - 按 `Page Down` 阅读许可协议并按 **`F8`** 同意。
   - 硬件配置确认页中，`Computer` 自动显示为 **`Lemote Yeeloong 8089B (Loongson-2F)`**，`Display` 自动显示为 **`Silicon Motion SM712 1024x600 RGB565`**，无需修改，直接按 **Enter** 继续。
   - 在分区列表中选中 **第 2 分区（`NT4`，FAT16）** 按 **Enter**，文件系统选项选择 **`Leave the current file system intact (no changes)`**（保持现有文件系统不变）。
   - 安装目录保持默认 **`\WINNT`**，按 **Enter** 开始复制系统文件；复制完成后按 **Enter** 重启机器。

2. **第二阶段：图形向导安装（原生 `1024×600` 高彩界面）**
   - 重启后在 `NT48089B.ELF` 菜单按 **Enter**（或等待 3 秒）以选项 `[1]` 启动，系统将直接以 `1024×600` 16-bit 高彩分辨率进入 Windows NT 4.0 图形安装向导。
   - 按提示依次输入姓名/单位、原版光盘 CD Key、计算机名与 `Administrator` 管理员密码；紧急修复盘（Emergency Repair Disk）可选择 `No`，组件选择保持默认。
   - **重要提示（网络安装步骤）**：当向导进入 **Windows NT Networking** 页面时，**强烈建议选择 `"Do not connect this computer to a network at this time"`（暂不连接网络）** 并点击 `Next` 跳过。待进入桌面后，由 `YLSETUP.EXE` 一键部署板载有线/无线网卡驱动与 `C:\DRV8089` 安装源后再添加网卡，流程最省心且不会遇到缺文件提示。
   - 设置时区（如 `GMT+08:00 Beijing`）后点击 `Finish` 完成安装并自动重启。重启后按 `Ctrl+Alt+Del` 输入密码即可进入 Windows NT 4.0 Explorer 桌面。

---

## 5. 一键安装全套硬件驱动、中文支持与网络配置

### 5.1 运行单文件安装程序 `YLSETUP.EXE`

进入 Windows NT 4.0 桌面后，打开 `My Computer`，进入引导分区（或将 `YLSETUP.EXE` 复制到任意目录），直接双击运行 **`YLSETUP.EXE`**。

> `YLSETUP.EXE` 为针对原版英文 NT 4.0 设计的**纯英文界面单文件自解压安装器**（内嵌全部 **28 个**经 CRC32 校验的驱动、工具、简体中文字库/NLS 与原生智能拼音输入法载荷），在尚未安装任何中文字体的全新英文系统上 100% 清晰无乱码。安装过程中会更新系统驱动与 NT 4.0 字体注册表顺序，**请勿中途断电或强制复位**。

![逸珑 8089B 驱动与语言安装程序主界面](images/ylsetup-main.png)

默认已勾选前 7 个组件（第 8 项高端内存 RAM Disk 按需勾选），直接点击 **`Install Selected`**（或按快捷键 `Alt+I`）：

1. **`SM712 Display Driver (1024x600 High Color, 60Hz)`**：部署/更新 `SM712.SYS` 与可缓存影子帧缓冲驱动 `SM712FB.DLL`。
2. **`CS5536 AC'97 Full-Duplex Audio, Mixer & GM MIDI`**：安装全双工音频内核驱动与四合一 MME 驱动（WaveOut 播放、WaveIn 录音、任务栏小喇叭系统混音器与四复音 GM MIDI 软波表），当场热启动服务。
3. **`KB3310B EC Power, Battery, Backlight & Soft-Off`**：安装电源与 EC 管理驱动（电池/温度/风扇监控、背光调节与「Shut Down」自动断电），当场热启动服务。
4. **`USB 1.1/2.0 Stack (Wheel Mouse, S: Card, U:/V:)`**：安装 NEC + CS5536 EHCI/OHCI 主机栈、原生滚轮键鼠驱动及 `USBMON.EXE` Explorer 动态盘符守护进程。
5. **`RTL8139 Ethernet & RTL8187B WPA2 Wi-Fi Drivers`**：部署有线与板载无线网卡驱动，并自动生成标准 NCPA 安装目录 `C:\DRV8089\Ethernet` 与 `C:\DRV8089\WiFi`。
6. **`Simplified Chinese Support (SimSun, CP936 & Pinyin IME)`**（默认勾选；若需保持纯英文区域可取消勾选或在静默安装时附加 `/nozh`）：部署 `SimSun`（标题栏/菜单/桌面图标）、`NSimSun`（记事本/控制台等宽）与专用对话框字体 `SimSun Dlg`（对齐原生 `MS Sans Serif 8pt` 英文度量并内嵌 12×12 宋体汉字点阵）以及经结构校验与自愈的 `C_936.NLS`/`C_10008.NLS`/`PRC.NLS`/`PRCP.NLS`，将系统活动代码页与默认区域切换为 `CP936` / `0804`，并将 `MS Shell Dlg` 与 `MS Shell Dlg 2` 映射至 `SimSun Dlg`（安装前自动备份原注册表值并将 `SimSun` 与 `SimSun Dlg` 置顶优先加载以改善冷启动登录框首帧显示），同时安装并自动启用原生 **智能拼音输入法 (`YLIME.EXE` + `YLIMEHK.DLL`)**。
7. **`8089B Control Center & Start Menu Shortcuts`**：安装 `YLPANEL.EXE`，在开始菜单创建 **`Yeeloong 8089B`** 程序组，并将全套命令行工具归档至 `C:\DRV8089\CLI\`。
8. **`High-Memory RAM Disk Driver (R: >256MB RAM)`**（默认不勾选）：适用于物理内存超过 256 MB 的设备，将超出 256 MB 的高端内存挂载为 `R:` 内存盘。

> **命令行静默安装与恢复参数**：
> - `YLSETUP.EXE /silent`：静默安装默认勾选的 7 项组件（可附加 `/nozh` 跳过简体中文与输入法）；
> - `YLSETUP.EXE /restore-fonts`：仅还原当前用户的图标/桌面字体设置（保留系统 `CP936` 与机器级 `MS Sans Serif -> SimSun Dlg` 映射；注意在保留机器级替换时还原默认 `-8` 图标字体可能导致桌面与资源管理器图标字偏小）；
> - `YLSETUP.EXE /restore-zh`：按三阶段依赖安全顺序将 `ACP`/`OEMCP`/`Language\Default`、原生 `SSERIFE.FON` 注册、`FontSubstitutes`、`AppInit_DLLs` 与输入法自启动完整回退至安装前的原始英文系统状态（重启后生效）。

![驱动与可选中文显示包安装完成](images/ylsetup-done.png)

### 5.2 配置有线网卡与无线网卡（首次安装）

Windows NT 4.0 通过系统「Network（网络）」控制面板绑定网卡与 TCP/IP 协议：

1. 点击安装窗口左下角的 **`Network Setup...`**（`Alt+N`），在弹出的指引框点击 **`Open Network Control Panel`**（或手动打开 `Start -> Settings -> Control Panel -> Network`）。
2. 若系统提示尚未安装网络，点击 `Yes`，选择 **`Wired to the network`**，取消勾选 `MS Loopback Adapter`（或进入 **`Adapters`** 选项卡点击 **`Add...`**），点击 **`Have Disk...`**：
   - **添加板载有线网卡**：输入路径 **`C:\DRV8089\Ethernet`**，选择 **`Realtek RTL8139 Fast Ethernet Adapter`**。
   - **添加板载无线网卡**：再次点击 `Adapters -> Add... -> Have Disk...`，输入路径 **`C:\DRV8089\WiFi`**，选择 **`Realtek RTL8187B USB 802.11b/g Wireless LAN`**。
3. 在 `Protocols` 选项卡中确认已添加 **`TCP/IP Protocol`**，按需选择自动获取 IP（**DHCP**）或配置静态 IP/网关/DNS。
4. 关闭网络控制面板（如提示插入原版 NT 4.0 光盘提取 `TCPIP.SYS` 等系统网络组件，输入引导分区的 **`D:\MIPS`** 或对应盘符下的 `\MIPS` 路径即可）。
5. 回到安装窗口点击 **`Reboot Now`**（`Alt+R`）重启计算机。

### 5.3 开始菜单程序组与桌面透明图标文字工具 (`DESKTEXT.EXE`)

重启登录桌面后：
- 任务栏右下角会自动出现 **音量小喇叭图标**（可单击调节音量或双击打开 `Volume Control` 混音器）；
- 打开 **`Start -> Programs -> Yeeloong 8089B`** 即可启动 **`8089B Control Center`** 或重新运行 **`Yeeloong 8089B Setup`**：

![开始菜单 Yeeloong 8089B 程序组与桌面效果](images/start-menu-group.png)

- **去除桌面图标文字底色块（`DESKTEXT.EXE`）**：
  Windows NT 4.0 Explorer 默认会在桌面图标文字背后绘制实色矩形块。双击运行发布包中的 **`DESKTEXT.EXE`** 即可将桌面图标文字设为透明背景（再次双击恢复原底色）。若希望每次登录桌面时自动开启透明文字，只需将 `DESKTEXT.EXE` 拷至硬盘（例如 `C:\DRV8089\DESKTEXT.EXE`），在 `Start -> Programs -> Startup` 启动组中为其创建快捷方式，并将目标（Target）设为：
  ```text
  C:\DRV8089\DESKTEXT.EXE /on
  ```

---

## 6. 「8089B 控制中心」操作指南

从 **`Start -> Programs -> Yeeloong 8089B -> 8089B Control Center`** 启动控制中心（或在「运行」中输入 `ylpanel`）。

- **中英文双语实时切换**：控制中心默认以英文启动；若安装驱动时勾选了 `Simplified Chinese Display Support`，可在第 5 个选项卡 **`Advanced`** 底部的 `UI Language` 下拉框选择 **`简体中文 (SimSun + CP936)`**（或按快捷键 **`F7`**）即时切换为全中文界面，设置会自动保存在当前用户配置中。
- **全局快捷键**：按 **`F1` ~ `F5`**（或 `Alt+1` ~ `Alt+5`）快速切换五个功能页签，按 **`F6`** 随时弹出 USB 总线拓扑详情窗口。

### 6.1 电源 (`F1`)

![8089B 控制中心 - 电源选项卡](images/ylpanel-power.png)

- 实时监控 **AC 外接电源状态**、**电池电量百分比**、**电池电压 / 充放电电流**、**CPU 温度** 与 **风扇运行状态**。
- **LCD 背光亮度（0 ~ 8 级）**：点击调暗 / 调亮按钮实时调节屏幕背光。
- **电源控制**：支持一键触发 **软关机（自动拉低 GPIO0 切断整机电源）** 与 **EC 硬件冷重启**。

### 6.2 无线网络 (`F2`)

![8089B 控制中心 - 无线网络选项卡](images/ylpanel-wifi.png)

- **硬件射频开关**：联动 KB3310B EC 实时开启或关闭机身内置 RTL8187B 无线网卡电源。
- **热点扫描与连接**：点击「扫描热点」检索 2.4 GHz 1~13 信道无线网络，选中目标热点（连接隐藏网络时手动填写 SSID 并勾选「隐藏 SSID」），支持 **开放网络 / WEP / WPA2-PSK (AES-CCMP + Group-TKIP)**，输入密码点击「连接」即可。
- **开机自动重连**：点击「保存自连」可将当前网络配置加密保存至注册表，开机进入系统后由内核驱动后台非阻塞自动重连，不拖慢桌面启动速度。

### 6.3 USB (`F3` 与 `F6`)

![8089B 控制中心 - USB 选项卡](images/ylpanel-usb.png)

- **外设即插即用**：支持有线/无线 USB 键盘、**带滚轮鼠标**（原生触发 NT 4.0 `MOUSE_WHEEL` 上下滚动）、外接 Hub、板载 SD 读卡器（常驻盘符 **`S:`**）及最多两块外接 U 盘（插入自动弹出 Explorer 盘符 **`U:`** / **`V:`**）。
- **控制器模式与拓扑树**：支持在 **高速 EHCI+OHCI (USB 2.0)** 与 **纯兼容 OHCI (USB 1.1)** 间在线切换；点击右上角 **「总线状态」**（或按 **`F6`**）可查看完整 PCI USB 控制器与挂载设备树：

![USB 总线控制器与挂载设备详情窗口](images/ylpanel-usb-tree.png)

- **大容量 FAT32 / FAT16 双栏文件传输与安全弹出**：Windows NT 4.0 原生内核无 FAT32 文件系统驱动。当插入大容量 FAT32 U 盘或 SD 卡时，无需格式化，直接在控制中心「USB」页签右侧选择 `S:` / `U:` / `V:`，即可完整浏览 **UTF-16LE 中文长文件名** 并在本机磁盘与移动存储之间双向拷贝文件；所有读写均严格绑定当前介质 `media_id` 与自卷根起校验的目录路径，中途拔插换盘或覆盖目标变更时自动中止并刷新列表，本地拷入采用唯一临时文件原子落盘以防损坏已有文件；拔盘前点击 **「安全弹出」** 将自动刷盘并卸载盘符。

### 6.4 音频 (`F4`)

![8089B 控制中心 - 音频选项卡](images/ylpanel-audio.png)

- 实时查看 CS5536 AC'97 与 ALC203 Codec 状态及全双工 DMA 播放/录音指针。
- **内置测试与回放**：点击「播放测试音」输出 440 Hz + 880 Hz 立体声验证音；也可浏览任意 `.WAV` 文件测试异步播放、原地暂停、继续与停止。
- **系统音频生态兼容**：全面支持 NT 4.0 自带 `Volume Control`（混音器）、`Sound Recorder`（麦克风/混音录音）及 `Media Player` 播放 `.WAV` 与 `.MID`（内置四复音 General MIDI 软波表）。

### 6.5 高级 (`F5`)

![8089B 控制中心 - 高级选项卡](images/ylpanel-advanced.png)

- **龙芯 2F 同色缓存遥测**：实时展示当前 `M3.2` L1+L2 写回缓存模式、同色页装填次数与同色缓存命中率（日常桌面负载通常 ≥ 98%）。
- **常驻硬件看门狗与诊断横幅**：查看 CPU `IP7` 看门狗心跳与中断统计，支持手动显示/隐藏屏幕顶部 5 行红底诊断横幅（亦可随时连按 3 次键盘 `ScrollLock` 切换）。
- **EC 寄存器调试与界面语言切换**：提供 KB3310B EC 寄存器读写与 256 字节十六进制 Dump，以及底部 **English / 简体中文** 界面语言即时切换下拉框。

> **备用命令行工具**：全套 CLI 工具已自动归档至 `C:\DRV8089\CLI\`（`ECCTL.EXE`、`WIFICTL.EXE`、`USBCTL.EXE`、`USBMON.EXE`、`WAVTEST.EXE`、`ACTEST.EXE`），可在 `CMD.EXE` 或批处理脚本中直接调用。

### 6.6 原生智能拼音输入法 (`YLIME.EXE`)

安装第 6 项简体中文支持并重启后，**智能拼音输入法 (`C:\WINNT\System32\YLIME.EXE`)** 会随桌面登录自动启动（默认处于英文直通态，避免干扰日常快捷键与登录操作），在屏幕右下角显示经典的 `144×26` 浮动状态条并在任务栏通知区域驻留 **`中` / `A`** 托盘图标：

- **常用快捷键**：
  - **`Ctrl + Space`**：在 **中文智能拼音 (`中`)** 与 **英文直通 (`英`)** 模式间切换（亦可单击状态条「中/英」按钮或左键单击托盘图标）；
  - **`Shift + Space`**（仅中文模式下生效）：在 **半角 (`半`)** 与 **全角 (`全`)** 间切换，全角模式支持全部 95 个 ASCII 字符（空格 `U+3000` 及 `U+FF01..U+FF5E`）及按回车上屏全角拼音串；
  - **`Ctrl + .`**（仅中文模式下生效）：在 **中文标点 (`，。`)** 与 **英文标点 (`.,`)** 间切换；
  - **选词与翻页**：输入全拼或简拼（如 `nihao`、`nh`、`zhong`）后，按 **`Space`** 上屏第 1 候选词、按 **`1`~`5`** 或 **鼠标左键点击候选词** 选词、按 **`-`/`=` / `,`/`.` / `PgUp`/`PgDn`** 或 **点击候选框左右箭头** 翻页，按 **`Enter`** 上屏原拼音字母，按 **`Esc`** 取消组合。
- **右键菜单与状态条控制**：右键单击状态条或托盘图标可弹出快捷菜单，支持 **切换到中文/英文**、**隐藏/显示状态条** 以及 **退出智能拼音**；拖动状态条左侧竖纹可自由移动位置。
- **焦点安全与用户词频**：输入法通过全局 `WH_CBT` + 焦点巡检实时绑定当前编辑窗口与子控件，在 `Alt+Tab` 切窗或切换到同窗其他输入框时会自动取消并隐藏过期候选框，绝不产生跨窗口误写；用鼠标点击候选词或翻页后会自动返还编辑器激活焦点，可直接继续键盘打字；常用词频自动保存在 `%SystemRoot%\ylime_usr.dat`。

---

## 7. 常见问题排查 (FAQ)

### Q1：首次安装时无法进入蓝底文本安装界面，或提示找不到安装源/目标分区
- **排查要点**：
  1. 确认硬盘采用 **MBR 分区表**，且第 1、第 2 分区均为 **FAT16 (`0x06`)**（不可为 FAT32/NTFS）。
  2. 确认第 2 分区根目录存在精确 **23 字节** 的 `NTDEST.TAG`（内容 `8089B SETUP TARGET NT4` 加单个 LF 换行）。
  3. 确认第 1 分区根目录存在 `CDROM_W.40` 与 `MIPS\SETUPLDR`，且 `MIPS\TXTSETUP.SIF` 中已取消 `;SetupSourceDevice = \device\harddisk0\partition1` 行首的分号注释。

### Q2：添加网卡时系统提示插入 Windows NT Workstation CD-ROM
- **原因**：Windows NT 4.0 首次安装 TCP/IP 协议栈或网络服务时，需要从系统安装源复制 `TCPIP.SYS`、`NDIS.SYS` 等原版系统文件。
- **解决**：在弹出的路径框中直接将光盘路径改为硬盘引导分区上的安装源目录（通常为 **`D:\MIPS`**，具体盘符视分区挂载顺序可在 `My Computer` 查看），回车即可完成复制。

### Q3：同时配置了有线网卡和无线网卡，拔掉网线单用 Wi-Fi 时无法访问外网
- **原因**：Windows NT 4.0 没有现代系统的网线插拔链路感知机制；若 `RTL8139` 配置了静态网关或保留旧 DHCP 默认路由，流量仍会优先发往未插网线的有线网卡。
- **解决**：
  1. 推荐将有线网卡设为 **DHCP**；热拔网线改用 Wi-Fi 时，打开命令提示符执行 `ipconfig /release Rtl81391` 即可立即将默认路由切换至 `RTL8187B`。
  2. 若日常以无线网络为主，可在 `Control Panel -> Network -> Bindings` 中展开 `WINS Client (TCP/IP)`，将 `RTL8187B` 适配器上移至 `RTL8139` 顶部。

### Q4：插入大容量 U 盘后桌面弹出 `U:` 盘符，但双击时提示“磁盘未格式化 (The disk in drive U is not formatted)”
- **原因**：原版 Windows NT 4.0 内核仅内置 `FASTFAT.SYS`（FAT16）与 `NTFS.SYS`，不具备内核态 FAT32 文件系统驱动，因此 Explorer 直接打开 FAT32 分区会提示未格式化。
- **解决**：**切勿点击“是 (Yes)”格式化 U 盘！** 点击“否 (No)”关闭提示，打开 **「8089B 控制中心 → USB」** 页签，在右侧面板选择 `U:` / `V:` / `S:` 即可直接读写大容量 FAT32 分区及中文长文件名文件。拔出 U 盘前请确认没有正在进行的文件拷贝，并点击「安全弹出」。

### Q5：无线网络搜不到热点或连接失败
- 请先在「8089B 控制中心 → 无线网络」确认顶部 **无线射频开关** 处于开启状态。
- 逸珑 8089B 内置的 Realtek RTL8187B 为 **2.4 GHz 802.11b/g** 无线网卡，不支持 5 GHz 频段与纯 WPA3-SAE 加密；请确认路由器已开启 2.4 GHz 频段并使用 **WPA2-PSK (AES/TKIP)**、WEP 或开放加密模式。

### Q6：屏幕最顶部出现 5 行红底白字寄存器/状态横幅
- 这是 `NT48089B.ELF` 内置的常驻 `IP7` 硬件看门狗诊断横幅（在连按 3 次 `ScrollLock` 键、在控制中心「高级」页点击显示横幅、或系统发生高 IRQL 死锁/蓝屏时触发）。
- 若系统运行正常仅为误触开启，再连按 3 次 `ScrollLock` 或在「8089B 控制中心 → 高级」点击「隐藏诊断横幅」即可清除。

### Q7：如何恢复 PMON2000 默认开机菜单？
- 开机出现 Logo 时按住 **`C`** 键进入 `PMON>` 命令行，依次执行：
  ```text
  PMON> unset al
  PMON> set ShowBootMenu yes
  ```
  即可清除自动引导配置并恢复原厂 PMON 引导行为。

### Q8：如何将已安装的简体中文环境回退为原版英文 NT 4.0？英文版 `CMD.EXE` 中能输入中文吗？
- **安全回退英文系统**：在「运行」或命令提示符中执行 `C:\WINNT\System32\YLSETUP.EXE /restore-zh`（如仅需恢复桌面/图标字体而保留 `CP936` 可执行 `/restore-fonts`），完成后重启系统即可 100% 还原至安装前的原版英文区域与代码页（`chcp` 返回 `437`），且不改动任何原版系统二进制文件。
- **关于 `CMD.EXE` 控制台**：由于本系统基于原版英文 Windows NT 4.0 MIPS（不修改任何原版内核/子系统二进制），英文版 `CONSRV`/`CMD.EXE` 控制台本身不支持 DBCS 中文光栅字体渲染，此为原版英文 NT 4.0 既定限制；日常中文浏览、编辑与输入请在 Notepad、Explorer、Control Center 及各类 Win32 图形程序中使用。
