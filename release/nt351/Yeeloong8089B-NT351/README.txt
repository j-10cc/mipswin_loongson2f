========================================================================
龙梦逸珑 8089B (Lemote Yeeloong 8089B) Windows NT 3.51 MIPS 正式发布包
版本：M0 ~ M4 全阶段真机验收定版 (2026-11-29)
========================================================================

一、包含组件
1. NT8089B.ELF (统一引导器 + HAL 总线扩展 + 常驻硬件看门狗诊断面板 + M3.2 缓存引擎)
   - 开机 3 秒简洁双项菜单：
       [1] Windows NT 3.51 (Default) — 默认启用龙芯 2F 4-way L1+L2 缓存与同色感知 TLB (99% 命中率)
       [2] Windows NT 3.51 Setup     — 进入中文文本安装模式 (存在安装源分区时显示)
   - 集成常驻 CPU IP7 (IRQL 28) 看门狗与 SM712 顶部显存诊断横幅：
       * 若发生高 IRQL / 自旋锁卡死 (>=3.5 秒，卡死超过 0.5 秒后亦可按笔记本 F12/ScrollLock 立即唤醒)
         或内核 BugCheck 蓝屏，屏幕顶部自动弹出包含 EPC/RA 模块偏移、中断与 USB 状态的红底黑匣子面板；
       * 正常运行下可在外接 USB 键盘连按 3 次 ScrollLock 键，或执行 usbctl diag show / clear 开关面板。
   - 集成 Bonito64 PCI 配置读写、南桥 CS5536 OHCI/EHCI (00:0e.4/5) 专用配置交接、IP6 + IP2 双中断路由。
   - 集成硬件自动软关机 (yl2f89_shutdown) 与 KB3310B EC 硬件重启支持。
   - PMON 开机免手敲自动引导配置：
       set al (wd0,0)/NT8089B.ELF
       set ShowBootMenu no

2. M1_Display/ (SM712.SYS + SM712.INF)
   - Silicon Motion SM712 1024x600 16-bit (65,536 色 RGB565, 60 Hz) 显示驱动。

3. M2_Ethernet_RTL8139/ (RTL8139.SYS + OEMNADRL.INF)
   - Realtek RTL8139 (10ec:8139, bonito_irq 37 / IP6) NDIS 3.0 网卡驱动，支持 TCP/IP 与 DHCP。

4. M2_Audio_CS5536AC/ (CS5536AC.SYS + CS5536AC.DLL + CS5536AC.REG + ACTEST.EXE + WAVTEST.EXE)
   - AMD CS5536 AC'97 + Realtek ALC203 内核音频驱动与 MME WaveOut 用户态驱动。

5. M25_Power_KB3310B/ (YLPOWER.SYS + YLPOWER.REG + ECCTL.EXE)
   - ENE KB3310B EC 电源管理驱动与命令行工具 (ecctl status / cache / bright / poweroff / reboot)。

6. M4_USB/ (USB8089.SYS + USB8089.REG + USBCTL.EXE) 与 INSTALL-M4-USB.BAT
   - 原生支持 NEC (00:09.0/1, bonito_irq 39) 与南桥 CS5536 (00:0e.4/5, IRQ 11) EHCI 2.0 + OHCI 1.1。
   - 支持有线及 2.4GHz 一拖二无线复合接收器 USB 键盘与鼠标即插即用 (与本机内置 PS/2 键盘触摸板共存)。
   - 盘符映射规则 (不绑定特定物理 USB 口，支持免重启热插拔)：
       * S: 固定预留给机身板载 Realtek 0bda:0158 SD/MMC 读卡器；
       * U: 动态分配给当前任意物理 USB 口插入的第 1 块外接 U 盘；
       * V: 动态分配给同时插入的第 2 块外接 U 盘 (仅插 1 块 U 盘时使用 U:，V: 处于空槽待命状态)。
   - 存储读写与诊断命令：
       * FAT16 分区 U 盘 / SD 卡：直接在 NT 文件管理器中打开 S: / U: / V: 读写；
       * 大容量 FAT32 U 盘 / SDHC 卡与内核诊断：使用 C:\USBCTL.EXE：
           usbctl status                     查看控制器、USB 设备、HID 原始包与 S:/U:/V: 状态
           usbctl diag [show|clear]          查看常驻 ELF 看门狗状态，并在屏幕顶部开关显存诊断面板
           usbctl ls u /                     列出 FAT32/FAT16 盘目录 (支持长文件名)
           usbctl pull u /a.zip C:\a.zip     从 FAT32 U 盘/SD 卡拷入文件到本地硬盘
           usbctl push C:\log.txt u /log.txt 将本地文件写入 FAT32 U 盘/SD 卡
           usbctl sync [s|u|v]               刷新已挂载盘符的写入缓存
           usbctl eject <s|u|v>              安全弹出存储槽位 (换卡/换盘后可执行 usbctl rescan)
           usbctl mode <auto|ohci>           在线切换高速 EHCI+OHCI (默认) 与纯 OHCI 1.1 兼容模式
   - 安装/升级方法：同步更新第 1 分区的 NT8089B.ELF，在 NT 下运行 INSTALL-M4-USB.BAT 后重启生效。

7. M4_WiFi_RTL8187B/ (RTL8187B.SYS + OEMNADWL.INF + WIFICTL.EXE) 与 INSTALL-M4-WIFI.BAT
   - 逸珑 8089B 板载 Realtek RTL8187B (USB 0bda:8189 + RTL8225z2) NDIS 3.0 802.11b/g 无线网卡驱动。
   - 原生支持开放网络 (Open)、WEP-40/104 及现代主流 WPA2-PSK (AES-CCMP，兼容混合路由器 Group-TKIP 广播)，
     与有线网卡 RTL8139 并存，直接绑定 NT 3.51 内置 TCP/IP (DHCP 或静态 IP)。
   - 支持 KB3310B EC (0xF4FA) 硬件射频电源开关控制。
   - 安装步骤：
       1) 运行 INSTALL-M4-WIFI.BAT (自动更新 USB8089.SYS 并拷贝 RTL8187B.SYS 与 C:\WIFICTL.EXE)；
       2) 打开「控制面板 -> 网络 -> 添加适配卡」，选择「<其它> 需要制造商提供的磁盘」，
          路径指向 M4_WiFi_RTL8187B 目录 (内含 OEMNADWL.INF 与 RTL8187B.SYS)，配置 DHCP 或静态 IP 后重启；
       3) 重启后在命令提示符使用 C:\WIFICTL.EXE 管理无线网络：
            wifictl status                       查看射频开关、USB 网卡、BSSID、信道、RSSI 与收发计数
            wifictl rf <on|off>                  开启或关闭 8089B 硬件 Wi-Fi 射频电源 (EC 0xF4FA)
            wifictl scan                         主动扫描 1~13 信道并按信号强度列出周边 Wi-Fi
            wifictl connect <SSID> [密码]        连接 WPA2-PSK / WEP / 开放热点 (支持隐藏 SSID 定向探测)
            wifictl save                         将当前 Wi-Fi 保存至注册表，下次开机自动连接
            wifictl forget                       清除已保存的开机自动连接配置
            wifictl disconnect                   主动断开当前 Wi-Fi 连接
   - 双网卡路由提示：NT 3.51 无网线插拔感知 (Media Sense)，若不插有线网线使用纯 Wi-Fi，请将有线网卡
     RTL8139 也设为自动 DHCP (热拔网线时可执行 ipconfig /release Rtl81391)，或在「控制面板 -> 网络 ->
     绑定」中将 Realtek RTL8187B Wireless LAN 上移至 Realtek RTL8139 之上。

二、可靠性与安全加固摘要 (2026-11-29 定稿)
- 引导与龙芯 2F L1/L2 一致性 (NT8089B.ELF)：
  * 全量接管 TLB 装填同色/显式无缓存 (CCA=2) 升级（关中断保护与首次升级单次刷洗）与 64 槽 JTLB 同步击落；
  * 修复 HalFlushDcachePage 参数契约、NT 移位页颜色 ((color & 7) << 12) 解码、HalZeroPage 同色干净页 KSEG0 高速通道及 m3_pfn_uncached 回收前置全 JTLB 活跃别名扫描；
  * 所有物理连续 DMA 缓冲遵循「分配后 KSEG0 写回失效 -> 运行期仅经 KSEG1 访问 -> 未确认硬件停机永不提前释放」铁律。
- USB 双栈与 FAT32 存储可靠性 (USB8089.SYS + USBCTL.EXE)：
  * 采用内联 CP0 Status.IE 硬件屏蔽与 Usb8089Isr 原子串行化敲响 EHCI IAA 门铃（规避龙芯 2F 跨段 jalr BTB 总线死锁），并在无待摘链管道时 100 Hz 回收定时器零 MMIO 快速返回；
  * 同步超时/热拔/卸载时若控制器未确认停机，自动将 DMA 置入隔离态 (Quarantine)，杜绝悬空 DMA 踩内存；
  * USB 设备句柄编码 26-bit 代数标识，绑定 S:/U:/V: 单调介质代数 (media_gen) 与卷签名，并在 FAT 镜像写失败时自动回滚校验。
- 板载 RTL8187B Wi-Fi 与 CS5536 音频 (RTL8187B.SYS + CS5536AC.SYS/DLL)：
  * 修复 WPA2 Group Key 重装幂等防重放水位保持及 TKIP S-Box[0xBC]=0xCAAF；
  * 按 AMD CS5536 手册 §6.3.2.7 使用 BM_CTL_PAUSE=0x03 原地暂停硬件 BM0，真实硬件路径严格依据硬件消费指针推进（持续停滞 >=2s 自动锁存 io_error 排空防阻塞）并显式上报短写/I/O 错误。
========================================================================
