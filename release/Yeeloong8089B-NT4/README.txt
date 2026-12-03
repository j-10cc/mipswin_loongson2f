========================================================================
龙梦逸珑 8089B (Lemote Yeeloong 8089B) Windows NT Workstation 4.0 MIPS
版本：N0~N3 + D1~D4 全硬件驱动 + 简体中文显示与 GUI 整合版 (Build 1381.1 / 2026-12-03)
========================================================================

一、核心发布组件 (严格独立于 NT 3.51 发布包)
1. NT48089B.ELF / NT4-8089B.ELF (独立 ARC + ECOFF 引导器 + HAL8089B 桥接 + M3.2 缓存引擎)
   - 开机 3 秒引导菜单：
       [1] Windows NT Workstation 4.0 (Default - M3.2 L1/L2 Cache) — 默认开启龙芯 2F 同色感知 L1+L2 缓存
       [2] Windows NT Workstation 4.0 Setup                        — 文本安装模式 (\SETNT4\SETUPLDR 或 \MIPS\SETUPLDR)
       [U] Windows NT Workstation 4.0 (Safe Uncached CCA=2)        — 安全无缓存排障模式
   - 默认隐藏桌面右上角 HB:... 实时调试字符，保留后台 CPU IP7 (IRQL 28) 看门狗、死机/KeBugCheckEx 自动 5 行诊断横幅，
     以及控制中心 / 连按 3 次 ScrollLock 手动唤出/清除诊断横幅能力。

2. boot.cfg
   - PMON 自动引导配置文件 (默认加载第 1 分区 FAT16 根目录下的 NT48089B.ELF)。

3. YLSETUP.EXE (单文件自解压纯英文 GUI 整合安装包 — 推荐直接运行!)
   - 界面全程采用纯英文标准字体 (MS Sans Serif)，在未安装任何中文字体与代码页的原版英文 NT 4.0 下 100% 清晰无乱码。
   - 单一可执行文件内置全部 21 个经 CRC32 校验的驱动、工具与中文字库组件，提供 7 个可单独勾选的安装项：
       [1] SM712 Display Driver (1024x600 High Color, 60Hz)        — 部署 SM712.SYS + SM712FB.DLL 影子帧缓冲驱动
       [2] CS5536 AC'97 Full-Duplex Audio, Mixer & GM MIDI         — 部署四合一声卡驱动、混音器、MIDI 波表与托盘音量图标
       [3] KB3310B EC Power, Battery, Backlight & Soft-Off         — 部署并启动 YLPOWER 电源/电池/背光与自动软关机
       [4] USB 1.1/2.0 Stack (Wheel Mouse, S: Card, U:/V:)         — 部署 USB8089.SYS + USBMON.EXE 动态盘符监控与滚轮支持
       [5] RTL8139 Ethernet & RTL8187B WPA2 Wi-Fi Drivers          — 部署网卡驱动并自动在 C:\DRV8089\Ethernet 与 WiFi 展开安装源
       [6] Simplified Chinese Display Support (SimSun + CP936)     — 可选安装宋体/新宋体 (YLCHS01/02.TTF) 与 GBK 代码页 (c_936.nls)，不改动英文系统 ACP/UI
       [7] 8089B Control Center & Start Menu Shortcuts             — 安装控制中心 (YLPANEL.EXE)、备份命令行工具至 C:\DRV8089\CLI 并在开始菜单创建「Yeeloong 8089B」程序组
   - 内置「Network Setup...」向导按钮，一键打开 NT 4.0 网络控制面板并提示 C:\DRV8089\WiFi 或 C:\DRV8089\Ethernet 路径。

4. YLPANEL.EXE (8089B Control Center / 8089B 控制中心 — 双语五页签图形控制面板)
   - 默认以英文界面启动 (Power / Wi-Fi / USB / Audio / Advanced)，未装中文包时亦无任何缺字或乱码。
   - 自动检测系统是否已安装简体中文显示支持 (CP936 + SimSun 字体)；若已安装，可在「Advanced / 高级」页签底部的
     「UI Language / 界面语言」下拉框中实时切换为「简体中文」（无需重启程序，自动记忆当前用户语言偏好）。
   - 涵盖：电池/温度/风扇与 0~8 级背光调节、软关机/EC 重启；RTL8187B 硬件射频开关、1~13 信道扫描、WPA2-PSK/WEP/Open 连接与开机自连保存；
     USB 控制器拓扑弹窗、EHCI/OHCI 模式切换、S:/U:/V: 双栏文件管理器 (原生直读直写 FAT32/FAT16) 与安全弹出；
     ALC203 声卡状态、440+880Hz 内核测试音与 WAV 播放/暂停/续播；龙芯 2F 同色缓存遥测、IP7 看门狗横幅开关与 EC 寄存器读写/Dump。

5. DISPLAY/、RTL8139/、AUDIO/、POWER/、USB/、WIFI/ 与 INST_D1~D3.BAT
   - 保留独立分目录驱动文件与批处理脚本，方便单独调试或手动指定 Have Disk 目录。

二、真机部署步骤 (最简方式)
1. 将最新 NT48089B.ELF 与 boot.cfg 覆盖至第 1 分区 FAT16 根目录。
2. 将单文件 YLSETUP.EXE 拷入 NT 4.0 任意目录并双击运行，按需勾选所需驱动与「Simplified Chinese Display Support」，点击「Install Selected」。
3. 若首次添加有线或无线网卡：点击安装器左下角「Network Setup...」打开「Control Panel -> Network -> Adapters -> Add -> Have Disk...」，
   输入 `C:\DRV8089\WiFi` (无线网卡) 或 `C:\DRV8089\Ethernet` (有线网卡)，配置 DHCP 或静态 IP 后关闭并重启系统。
4. 重启后可从「Start -> Programs -> Yeeloong 8089B -> 8089B Control Center」启动控制中心；如已勾选安装简体中文支持，可在「Advanced」页签切换为中文界面。
========================================================================
