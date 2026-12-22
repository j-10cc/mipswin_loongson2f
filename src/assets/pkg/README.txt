========================================================================
龙梦逸珑 8089B (Lemote Yeeloong 8089B) Windows NT Workstation 4.0 MIPS
版本：全硬件驱动 + 单文件 GUI 安装与双语控制中心正式版 (Build 1381.1)
========================================================================

一、发布包文件清单（共 9 个文件）
  - NT48089B.ELF  统一 ARC 引导器、HAL 桥接、龙芯 2F L1+L2 同色缓存与常驻看门狗
  - boot.cfg      PMON2000 引导菜单配置示例
  - HAL8089B.DLL  逸珑 8089B 平台基础 HAL（从原版光盘全新安装时拷入第 1 分区 MIPS\）
  - SM712.SYS     SM712 视频微端口驱动（全新安装时拷入第 1 分区 MIPS\）
  - SM712FB.DLL   SM712 影子帧缓冲 GDI 驱动（全新安装时拷入第 1 分区 MIPS\）
  - YLSETUP.EXE   单文件自解压纯英文图形安装程序（内嵌 28 项驱动、控制中心、简体中文显示包与智能拼音输入法）
  - DESKTEXT.EXE  Explorer 桌面图标文字背景透明切换小工具（双击切换透明/恢复，支持 /on 参数）
  - README.txt    本离线使用说明（完整图文教程见仓库 docs/USER_MANUAL.md）
  - SHA256SUMS    发布文件 SHA-256 校验清单

二、从原版未修改 NT 4.0 MIPS 安装介质快速部署
1. 硬盘分区：使用 MBR 创建 2 个 FAT16 (0x06) 主分区：
     - 第 1 分区 (约 200 MB，卷标 BOOT)：存放引导器与安装源
     - 第 2 分区 (1 GB ~ 2 GB，卷标 NT4，设为活动分区)：系统安装目标分区
2. 在第 2 分区根目录创建单行标记文件 NTDEST.TAG（末尾含 LF 换行，共 23 字节）：
     8089B SETUP TARGET NT4
3. 将原版 NT 4.0 MIPS 光盘根目录的 CDROM_W.40 与整个 MIPS\ 目录拷入第 1 分区根目录；
   将本发布包的 NT48089B.ELF、boot.cfg、YLSETUP.EXE、DESKTEXT.EXE 拷入第 1 分区根目录；
   将 HAL8089B.DLL、SM712.SYS、SM712FB.DLL 拷入第 1 分区的 MIPS\ 目录，并按 docs/USER_MANUAL.md
   补充 MIPS\TXTSETUP.SIF 中的 LEMOTE-8089B 与 SM712 硬件映射条目。
4. PMON2000 免手敲自动引导配置（开机按 C 进入 PMON> 命令行）：
     set al (wd0,0)/NT48089B.ELF
     set ShowBootMenu no
5. 完成文本安装与图形安装（图形安装阶段提示配置网络时建议先选「Do not connect to a network
   at this time」跳过，进入桌面后再用 YLSETUP.EXE 一键部署网卡驱动）。

三、一键安装全套驱动、简体中文支持与智能拼音输入法
1. 进入 Windows NT 4.0 桌面后，直接双击运行单文件 YLSETUP.EXE（界面全程纯英文，原版英文系统下
   零乱码；安装期间会更新驱动与字体表，请勿中途断电），默认勾选前 7 项组件（第 8 项按需勾选）并点击「Install Selected」：
     [1] SM712 Display Driver (1024x600 High Color, 60Hz)
     [2] CS5536 AC'97 Full-Duplex Audio, Mixer & GM MIDI（当场热启动并启用托盘小喇叭）
     [3] KB3310B EC Power, Battery, Backlight & Soft-Off（当场热启动）
     [4] USB 1.1/2.0 Stack (Wheel Mouse, S: Card, U:/V:)（支持滚轮鼠标与 Explorer 动态热插拔盘符）
     [5] RTL8139 Ethernet & RTL8187B WPA2 Wi-Fi Drivers（自动释放 INF 至 C:\DRV8089\）
     [6] Simplified Chinese Support (SimSun, CP936 & Pinyin IME)（默认勾选；宋体/新宋体、CP936/0804
         全系统中文显示与原生智能拼音输入法；静默安装可用 /nozh 跳过，/restore-zh 可安全回退）
     [7] 8089B Control Center & Start Menu Shortcuts（安装控制中心并创建开始菜单程序组）
     [8] High-Memory RAM Disk Driver (R: >256MB RAM)（可选；将 >256 MB 内存挂载为 R: 内存盘）
2. 首次配置网卡时，点击左下角「Network Setup...」打开「Control Panel -> Network -> Adapters -> Add
   -> Have Disk...」，输入 C:\DRV8089\WiFi（无线）或 C:\DRV8089\Ethernet（有线），配置 DHCP 或静态 IP，
   关闭后点击「Reboot Now」重启生效。
   * 双网卡提示：不插有线网线使用纯 Wi-Fi 时，建议将 RTL8139 设为 DHCP（热拔网线可执行
     ipconfig /release Rtl81391），或在 Network -> Bindings 中将 RTL8187B 上移。

四、智能拼音输入法（YLIME.EXE）、8089B 控制中心与 DESKTEXT.EXE
1. 智能拼音输入法（安装第 6 项并重启后自动启动，默认英文直通态，右下角显示 144x26 浮动条与托盘图标）：
     - Ctrl+Space：切换中文智能拼音（中）/ 英文直通（英）；亦可点击状态条或托盘图标
     - Shift+Space（中文态）：切换半角 / 全角（支持全部 95 个 ASCII 字符真实全角输入）
     - Ctrl+.（中文态）：切换中文标点（，。）/ 英文标点（.,）
     - 选词/翻页：Space 上屏首项、1~5 或鼠标点击选词、-/=/,/./PgUp/PgDn 或点击箭头翻页、Esc 取消
     - 右键状态条或托盘图标可弹出快捷菜单（切换中英、隐藏/显示状态条、退出）
     - 如需恢复安装前原版英文区域与代码页，运行：C:\WINNT\System32\YLSETUP.EXE /restore-zh
2. 重启后从「Start -> Programs -> Yeeloong 8089B -> 8089B Control Center」打开控制中心
   （支持 F1~F5 切换页签、F6 查看 USB 拓扑树；若已安装简体中文支持，可在 Advanced 页签切换为中文界面）：
     - [Power / 电源]     AC/电池电量/电压/电流、CPU 温度/风扇监控、0~8 级背光调节、软关机与冷重启
     - [Wi-Fi / 无线网络] KB3310B 硬件射频开关、1~13 信道扫描、开放/WEP/WPA2-PSK 连接与开机自动重连
     - [USB]              EHCI/OHCI 在线切换、总线拓扑树弹窗、S:/U:/V: 双栏 UTF-16LE 长文件名读写与安全弹出
     - [Audio / 音频]     ALC203 Codec 与 DMA 状态、440+880Hz 测试音、WAV 异步播放/暂停/续播
     - [Advanced / 高级]  龙芯 2F 同色缓存命中率统计、IP7 看门狗诊断横幅开关、EC 寄存器读写/Dump、中英语言切换
3. 双击运行 DESKTEXT.EXE 可去除 Explorer 桌面图标文字背后的底色块（再次双击恢复）；如需登录自动透明，
   可在 Startup 启动组创建快捷方式并附加参数 `/on`。
========================================================================
