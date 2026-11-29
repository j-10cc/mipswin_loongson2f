========================================================================
龙梦逸珑 8089B (Lemote Yeeloong 8089B) Windows NT Workstation 4.0 MIPS
版本：N0 引导基线与桌面点亮验证版 (Build 1381.1 / 2026-11-29)
========================================================================

一、包含组件 (严格独立于 NT 3.51 发布包)
1. NT4-8089B.ELF / NT48089B.ELF (160 KiB 独立 ARC + ECOFF 引导器 + HAL8089B 桥接)
   - 专为 Windows NT Workstation 4.0 MIPS (Build 1381.1) 64-bit KTRAP_FRAME (+0x1f4 EPC)
     与 76 字节 KINTERRUPT (-28 DispatchAddress / -60 PKINTERRUPT) 适配。
   - 开机 3 秒引导菜单：
       [1] Windows NT Workstation 4.0 (Default - Safe CCA=2) — N0 默认安全非缓存基线
       [2] Windows NT Workstation 4.0 Setup                  — 文本安装模式 (\SETNT4\SETUPLDR 或 \MIPS\SETUPLDR)
       [C] Windows NT Workstation 4.0 (M3.2 L1/L2 Cache)     — 龙芯 2F 色彩感知 L1+L2 缓存预验模式
   - 集成常驻 CPU IP7 (IRQL 28) 看门狗、KeBugCheckEx 蓝屏捕获与 SM712 顶部显存诊断横幅。
   - 集成 Bonito64 PCI 配置读写、IP6 + IP2 双中断路由、KB3310B EC 硬件重启与 GPIO0 软关机。
   - 集成 Phase 1 自动显示注册 (nt4_ensure_sm712_display)，直接对接 NT 4.0 原生内核态 WIN32K + FRAMEBUF.DLL。

2. boot.cfg
   - PMON 自动引导配置文件 (默认加载第 1 分区 FAT16 根目录下的 8.3 文件名 NT48089B.ELF)。

3. N1_Display/ (SM712.SYS + SM712.INF)
   - Silicon Motion SM712 1024x600 16-bit (65,536 色 RGB565, 60 Hz) 视频微型端口驱动。
   - 注意：切勿用 NT 3.51 的用户态 framebuf.dll 覆盖 NT 4.0 System32\framebuf.dll！

二、真机与 QEMU-8089B 部署方法
1. 生成双分区安装盘镜像 (640 MiB: 第 1 分区 FAT16 安装源 + NT48089B.ELF，第 2 分区 FAT16 目标盘)：
     python3 tools/nt4/make_nt4_8089b_disks.py
   生成镜像路径：media/nt4/nt4-8089b-setup.img

2. 8089B 真机 PMON 启动命令：
   - 从内置硬盘第 1 分区启动：
       load /dev/fs/fat@wd0/NT48089B.ELF
       g console=tty
   - 或配置开机自动引导：
       set al /dev/fs/fat@wd0/NT48089B.ELF
       set ShowBootMenu no
========================================================================
