# Yeeloong 8089B 真机基线

依据用户提供的 `8089.txt`（Debian 8.11，`4.1.0-1-loongson-2f`，`mips64`）和 PMON `about` 照片。下列 PCI 资源分配和 IRQ 编号来自这次 Linux 启动，供板级适配对照。

## 固件、处理器和内存

| 项目 | 实测 |
| --- | --- |
| 机型 | `lemote-yeeloong-2f-8.9inches`，来自 `/proc/cpuinfo` 和内核命令行 |
| PMON | `PMON_VER=LM8089-1.4.9a`，来自 `/proc/cmdline` 和 `dmesg`。照片中的 `about` 输出标识为 PMON2000。固件编译日期待补。 |
| 嵌入式控制器 | `EC_VER=PQ1D28`，来自内核命令行。PMON 照片中的板级调试菜单标有 `KB3310`。 |
| CPU 和 FPU | 单核 Loongson-2F，CPU PRId `0x00006303`（V0.3），FPU `0x00000501`（V0.1）。日志报告 CPU 时钟 797 MHz、64 项 TLB。 |
| 内存 | `memsize=256`、`highmemsize=768`。低段 256 MiB 在 `0x00000000–0x0fffffff`，高段 768 MiB 在 `0x90000000–0xbfffffff`。 |
| PCI MMIO | `/proc/iomem` 将 `0x40000000–0x7fffffff` 列为 PCI 内存窗口。 |
| 中断和时钟 | Linux 记录了 MIPS CPU、`bonito_irq` 和 `XT-PIC` 三层来源。CP0 定时器是 CPU 中断输入 7（Linux IRQ 23）。 |
| 串口 | Linux 加载了 8250 驱动，四个端口均显示 `uart:unknown`。可用的真机串口调试链仍待确认。 |

## 设备及 NT 验收项

| 设备 | 实测识别及资源 | NT 侧验收 |
| --- | --- | --- |
| ISA 桥和 RTC | AMD CS5536 `1022:2090`，`00:0e.0`。CMOS RTC 使用端口 `0x70/0x71`，Linux IRQ 8。 | 时钟、中断路由、RTC 读写和重启后的时间。 |
| 启动存储 | CS5536 PATA `1022:209a`，`00:0e.2`，Linux `pata_amd`。主通道命令口 `0x1f0`、控制口 `0x3f6`、IRQ 14，已协商 UDMA/100。内置 KingDian S400 120 GB SSD，512 字节扇区，MBR 分区表。 | 独立测试盘上验证启动和 PIO 读写，再验证 DMA、读回校验、重启和关机后的数据一致性。 |
| 内屏 | Silicon Motion SM712 LynxEM+ `126f:0712`，`00:08.0`，Rev B0。Linux `smtcfb` 以 `1024×600`、16 位色启动，BAR0 是 `0x40000000–0x40ffffff`。 | 早期诊断输出，原生分辨率桌面及持续重绘。 |
| 键盘和触摸板 | `i8042`，KBD/AUX 使用端口 `0x60/0x64` 和 IRQ 1/12。键盘为 AT Translated Set 2，触摸板为 Sentelic Finger Sensing Pad（PS/2）。 | 本机键盘、指针、点击和连续输入。 |
| 有线网 | Realtek RTL8139 `10ec:8139`，`00:07.0`，Rev 10，Linux `8139too`，`bonito_irq` 37。 | 链路、收发、长传输和断开重连。 |
| 音频 | CS5536 AC’97 控制器 `1022:2093`，`00:0e.3`，Linux `snd_cs5535audio`，I/O 基址 `0x4880`，IRQ 9。 | 播放、录音及持续工作时的 IRQ 和 DMA。 |
| USB | NEC OHCI/EHCI `1033:0035` / `1033:00e0`，`00:09.0/1` 共用 `bonito_irq` 39。CS5536 OHCI/EHCI `1022:2094` / `1022:2095`，`00:0e.4/5` 共用 `XT-PIC` IRQ 11。 | 分别验证两组控制器、端口对应关系、枚举、热插拔和目标设备类别。 |
| 无线网和读卡器 | 两者均经 CS5536 EHCI 枚举。RTL8187B 无线网 `0bda:8189` 位于 USB `2-4`，驱动 `rtl8187`。Realtek USB2.0-CRW `0bda:0158` 位于 `2-1`，驱动 `ums-realtek`。 | USB 路径稳定后验证无线开关和连接、读卡器插拔及读写。 |
| 电池、背光和风扇 | 当次 Linux 的 `power_supply` 和 `backlight` 类目录为空。PMON 菜单显示 KB3310 电池和风扇读寄存器调试项。 | 实机逐项确认电池状态、背光调节、热键、风扇和关机。 |

现有 Debian 存储以 `/dev/sda1`（ext3）挂载 `/boot`，以 `/dev/sda2`（ext4）挂载根目录。后续真机写盘验证使用独立测试盘，保留当前 Debian 盘作为回退介质。日志中的 `lsusb` 未安装，USB 枚举和控制器对应关系来自 `dmesg` 与 sysfs。

## PMON 探针真机记录

依据用户提供的两张真机照片。U 盘上的 `8089b.elf` 显示为 70,896 字节，与项目产物大小一致。PMON 将 ELF 载入低地址 RAM，报告入口 `0x80200000`。

| 验收项 | 真机观察 |
| --- | --- |
| 默认入口 | `g -b 0x80200200` 停在 `probe_done`。`0xa0201000` 的快照为模式 `0`、完成标记 `0x444f4e45`，保存的 `EPC` 为 `0x80200000`。 |
| 固件交接 | 两次快照均为 `a0=0x00000004`、`a1=0xaff7fcd8`、`a2=0xaff7fcec`、`a3=0x800a6f28`，进入时 `sp=0xaff7fcb8`、`gp=0`、`ra=0x8006b508`。 |
| 固件函数 | `0x800a6f3c` 首字为 `0x80089c3c`，函数首四条指令为 `ffa40000 ffa50008 ffa60010 ffa70018`，符合探针的调用前检查。 |
| 内屏入口 | `g -e 0x80200020 -b 0x80200200` 在内屏打印 `8089B PMON PROBE DONE`，随后停在相同断点并回到 `PMON>`。模式 `1`，完成标记 `0x444f4e45`，保存的 `EPC` 为 `0x80200020`。状态 `3` 代表 `printf` 已返回，返回值为 `0x16`。 |
| CP0 基线 | 两次快照均为 `PRId=0x00006303`、`Status=0x24000000`、`Cause=0x00008c00`、`Config=0x00030933`、`PageMask=0x00006000`、`Wired=0`。 |

两张照片覆盖 PMON 加载、两次执行、快照、固件控制台输出和断点返回。用户另行确认测试后重启能正常进入 Debian。内屏输出使用 PMON 已初始化的控制台。

## Malta 与真机的移植差异

已验收的 QEMU 桌面使用 Malta 主板、Loongson-2F CPU 模型、64 MiB RAM 和实验 ARC。现有 `HAL8089B.DLL` 的板级实现针对这套 Malta 配置。8089B 的板级部分单独移植，继续保留 Malta 的回归入口。 [QEMU Malta 硬件](https://qemu.googlesource.com/qemu/+/baa79455fa92984ff0f4b9ae94bed66823177a27/hw/mips/malta.c) · [QEMU 安装验收](../arc/nt351-install.md)

| 模块 | QEMU Malta | 8089B 待验证和实现 |
| --- | --- | --- |
| ARC 入口与 RAM | QEMU 通用加载器直接设置 PC，固件内存图固定为 64 MiB。 | 从 PMON 接收启动参数和栈，保留低地址固件与异常向量区、低 RAM 末尾的固件活动区。第一版只发布确认可用的低段 RAM。768 MiB 高段的映射和 DMA 单独验收。 |
| HAL 的 CPU 与时钟 | 回归 HAL 使用 48 个 TLB 条目和 160 MHz CP0 Count。TLB refill 的 `LLAddr` 改用 `TagHi` 来绕过 QEMU 模型差异。 | 实机日志报告 64 个 TLB 条目和约 797 MHz CPU 时钟。单独测 Count、Compare 中断和缓存行为。先用自制异常探针验证实际 TLB refill、4 KiB 页与 2F 地址回绕，再决定两类兼容代码各自的真机启用条件。PMON 的 `PageMask=0x6000` 只是交接读数。 |
| HAL 的 PCI、IRQ 与 RTC | GT64120 配置窗口、PIIX4、接 CPU IP2 的 i8259，使用 Malta FPGA 串口和 SOFTRES。 | 实现 Bonito PCI 配置访问及 I/O、MMIO 地址转换，实测 Bonito 和 CS5536 后面 i8259 的中断路由。先通定时器和 i8042，再验 PATA IRQ14。RTC 需走真机 ISA 窗口，重启与关机需核对板级路径。早期诊断先沿用 PMON 内屏输出。 |
| 存储与安装源 | PIIX4 IDE 上已验证 `ATDISK`、`FASTFAT` 和 `C:\MIPS` 源目录。 | USB 先交给 PMON 加载 ELF。后续用独立的 CS5536 PATA 测试盘验证兼容通道、LBA 和 PIO 读回，再验证 ARC FAT 分区路径及 NT 原生驱动接管。先验收读回，再测试写入、重启与 DMA。 |
| 显示与输入 | `VIDEOSIM` 的 640×480 索引色缓冲由宿主查看器读出，键鼠事件进入模拟 i8042。 | SM712 的 BAR0 在 PMON 下为 `0x04000000`，Debian 重分配为 `0x40000000`。先按 Bonito 窗口核实 CPU 地址，再确认 PMON 当前模式、帧缓冲偏移、步幅和 RGB 位布局，最后验证固定模式绘制。NT 阶段补 SM712 miniport、帧缓冲映射，并核对原版显示 DLL 的模式支持。单独验键盘和 PS/2 触摸板 IRQ。 |

Bonito I/O 基址和中断路由按真机读数复核。Linux 和 NetBSD 的板级实现可用于确定首批探测范围。 [Linux Yeeloong 中断实现](https://cos.googlesource.com/third_party/kernel/+/cos-5.15/arch/mips/loongson2ef/lemote-2f/irq.c) · [NetBSD Bonito 地址窗口](https://mail-index.netbsd.org/source-changes-hg/2020/04/06/msg171868.html) · [Linux SM712 驱动](https://cos.googlesource.com/third_party/kernel/+/4ff12049d6b6cc79ad8ee092ae226434687062ec/drivers/video/fbdev/sm712fb.c) · [MIPS R4000 用户手册，表 4-9](https://people.freebsd.org/~jmallett/MIPS/%28SGI%29%20MIPS%20R4K%20User%20Guide.pdf)

## USB 最小真机验证

这一轮只从之前已验证的 ext2 测试 U 盘运行 ELF。探针在物理 `[0x00200000, 0x00208000)` 使用自己的程序区、报告和栈，对 PMON 参数的读取限于物理 `[0x0ff00000, 0x10000000)`。它只记录 `argc`、指针、解析状态、项目计数和有限的数字环境项。全程使用 PMON 的 `load`、临时断点和内存查看，不启动 NT，不发起磁盘或设备寄存器 I/O。

1. 将 [8089b-usb.elf](../probe/handoff/build/8089b-usb.elf) 和 [SHA-256 清单](../probe/handoff/build/8089b-usb.elf.sha256) 复制到测试 U 盘根目录。在能访问该 U 盘的宿主上核对复制后的文件。ELF 大小为 87,184 字节。无需重建分区或修改启动菜单。
2. 插 U 盘，进入 `PMON>`，执行下列前两条命令。若实际 U 盘设备名不同，替换 `(usb0,0)`。只有 `load` 成功且回显入口 `80200000`（也可能显示为 `ffffffff80200000`）才继续后两条。

```text
dir (usb0,0)/
load (usb0,0)/8089b-usb.elf
g -b 0x80200100
d -w 0xa0202000 4
```

3. 拍下装载回显、断点和四行报告。验收为命中 `0x80200100`、回到 `PMON>`，报告前三字为 `55534231 00000001 444f4e45`，末字 PRId 为 `00006303`。

| PMON 行地址 | 四个 32 位字的顺序 |
| --- | --- |
| `a0202000` | 标识 `55534231`、版本 `00000001`、完成标记 `444f4e45`、`argc` |
| `a0202010` | `a1` 即 `argv`、`a2` 即 `envp`、`a3`、原始 `sp` |
| `a0202020` | `argv` 状态和计数、`envp` 状态和计数 |
| `a0202030` | `memsize`、`highmemsize`、`cpuclock`、PRId |

状态 `0` 表示该列表通过解析，`4` 表示指针不在允许的 RAM 窗口。两个列表独立验收。三个环境项按十进制解析并以十六进制显示，`ffffffff` 表示缺失、值无效或该列表解析失败。如环境项被拒绝但已出现完成标记，仍记录为 USB 启动通过，后续根据实测调整交接范围。若未命中断点，记录 PMON 可见的 EPC、Cause 和最后输出，停在 PMON 或关机。

若 `dir` 列出文件而 `load` 失败，记录完整命令和报错所在行。同版号归档 PMON 在打开路径成功后才打印 `Loading file:`。原 U 盘上仍有旧探针时，可用 `load (usb0,0)/8089b.elf` 对照。也可把新 ELF 复制为短文件名 `u.elf` 后使用 `load (usb0,0)/u.elf`，保留原字节与同一校验值。两项对照只装载到 RAM。 [PMON 归档依据](../probe/hardware/README.md#构建和-qemu-验证)

构建机运行 `make -C probe/handoff check-usb`。本轮交付 ELF 已在 QEMU 验证有效交接、越界环境指针，以及缺失、零值和数值溢出的区分。测试前后核对合成交接 RAM 内容一致。 [构建目标](../probe/handoff/Makefile) · [交接解析器](../probe/handoff/README.md) · [QEMU 验收脚本](../probe/handoff/usb-check.gdb)

### 真机结果

PMON 从 `(usb0,0)/8089b2.elf` 装载 87,184 字节的探针，报告入口 `0x80200000`，到达 `usb_handoff_done`（`0x80200100`）后回到 `PMON>`。第一次查看报告时误用了 `0x00202000`，PMON 的查看命令触发 TLB miss，错误 PC 为 `0x8003ff88`。随后直接读取 KSEG1 地址 `0xa0202000`，得到原报告。

```text
a0202000  55534231 00000001 444f4e45 00000004
a0202010  aff7fcd8 aff7fcec 800a6f28 aff7fcb8
a0202020  00000000 00000004 00000000 00000020
a0202030  00000100 00000300 2f80f320 00006303
```

本次 `argv` 和 `envp` 均成功解析，分别有 4 项和 32 项。两个向量及入栈地址与前一轮基线一致。PMON 报告低段 256 MiB、高段 768 MiB，`cpuclock` 为 796,980,000 Hz，PRId 为 `0x00006303`。这次读数验证了所选交接读取窗口，CP0 Count 的速率仍需单独实测。

## 最小真机 ARC

`arc89.elf` 沿用真机 USB 探针的装载范围和独立栈。它复用有边界检查的 PMON 环境解析器，确认 `memsize=256` 后构造低段内存表。SPB 位于本 ELF 自己的 `0x80203000` 页，并通过参数传给独立链接、随 ELF 装载的客户程序。客户程序通过 ARC 向量的 `GetMemoryDescriptor` 逐项核对内存表，然后返回 `0x434c4e54`。ARC 保存返回值并恢复 PMON 的 SP、RA 后到达临时断点。标准 SPB 所在的物理 `0x1000` 页和异常向量页保留给当前固件。本轮只观测内存描述，程序运行时仅写自身装载区。

| 物理范围（左闭右开） | ARC 类型 |
| --- | --- |
| `[0x00000000, 0x00001000)` | ExceptionBlock |
| `[0x00001000, 0x00201000)` | FirmwarePermanent，含 PMON 低地址保留区和 ARC 代码 |
| `[0x00201000, 0x00202000)` | LoadedProgram，客户程序实际占 1 页 |
| `[0x00202000, 0x00203000)` | FirmwarePermanent，含报告和内存表 |
| `[0x00203000, 0x00204000)` | SystemParameterBlock，原型的私有 SPB 和服务向量 |
| `[0x00204000, 0x00208000)` | FirmwarePermanent，含 ARC 栈 |
| `[0x00208000, 0x0ff00000)` | FreeMemory，共 `0xfcf8` 个 4 KiB 页 |
| `[0x0ff00000, 0x10000000)` | FirmwarePermanent，覆盖已观测到的 PMON 交接区 |

QEMU 使用 Malta/Loongson-2F 的 256 MiB RAM 和模拟的 PMON 交接参数，未挂载磁盘。GDB 命中客户程序和 ARC 完成断点，核对八条描述符、客户程序返回值、PMON 栈恢复，以及固定 SPB 页、异常页和交接数据的原字节。越界 `envp` 和容量不符时，原型在调用客户程序前退出，清除报告中的有效映射状态。恢复正确输入后可重新通过。构建与验收命令为 `make -C arc qemu-pmon-check`。 [QEMU 验收脚本](../arc/check-pmon-minimal.gdb)

将 [arc89.elf](../arc/build/arc89.elf) 和 [SHA-256 清单](../arc/build/arc89.elf.sha256) 复制到已验证的 ext2 测试 U 盘根目录。先确认 PMON 从 `usb0,0` 列出了正确文件，且 `load` 给出入口 `80200000`，再运行并在返回 `PMON>` 后读取报告。

```text
dir (usb0,0)/
load (usb0,0)/arc89.elf
g -b 0x80200100
d -w 0xa0202000 3
```

成功时的三行报告如下。首行末字为整体状态 `0`，末行末字 `434c4e54` 是客户程序返回值。读报告时保留地址 `0x` 后的字母 `a`。

```text
a0202000  41524331 00000001 444f4e45 00000000
a0202010  00000000 00000100 00000008 0000fcf8
a0202020  80203000 80201000 00000001 434c4e54
```

可追加 `d -w 0xa0202040 7` 查看原始内存表。首字是描述符数量，随后每三个字依次为类型、起始页号和页数。整体状态 `1` 对应 `envp` 解析失败，具体状态见第二行首字。状态 `2` 表示 PMON 未报告 256 MiB 低段内存，`3` 表示内存表构造失败，`4` 表示客户程序未给出预期返回值。验收至 PMON 断点回到提示符为止。

### ARC 真机结果

照片上的 PMON 装载范围为 `0x80200000/4576`、`0x80202000/272` 和从 `0x80202110` 开始的 24,304 字节零填充，与 QEMU 核对过的 ELF 相符。入口为 `0x80200000`，到达 `pmon_arc_done`（`0x80200100`）并返回 `PMON>`。报告的三行与上面的预期完全一致。ARC 收到客户程序的 `434c4e54` 返回值，确认它读完了 8 条低段描述符，其中 1 页是客户程序映像。

## 只读板级探针

`board89.elf`（79,060 字节）复用已验证的 PMON 装载地址。它从 CP0 采集 CPU、分页和定时器快照，再校验 PRId `0x6303` 和 PMON 向量 `0x800a6f28`。匹配后通过 KSEG1 读取 Bonito 本地桥头和一组固定的映射、中断寄存器。探针只写自己的栈和报告 RAM，保留现有 PCI 选择器、CP0 设置和外设状态。两次 Count 读数供观察计数是否推进，速率校准将在后续独立验证。 [龙芯 2F 手册第 5、11 章](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf)

在 QEMU 的 Fuloong/Bonito 模型上已验证同一个 ELF。用 Loongson-2F 和与实机一致的模拟 PMON 向量运行，报告与 GDB 读取的本地桥寄存器一致，采样的寄存器前后保持相同。用错误 PMON 向量和 Loongson-2E 分别验证了拒绝路径。测试没有挂载磁盘。构建及验收命令为 `make -C probe/handoff check-board`。 [QEMU 日志](../probe/handoff/build/qemu-board-check.log) · [Bonito 模拟实现](https://git.zx2c4.com/qemu/tree/hw/pci-host/bonito.c)

将 [board89.elf](../probe/handoff/build/board89.elf) 和 [SHA-256 清单](../probe/handoff/build/board89.elf.sha256) 复制到 ext2 测试 U 盘根目录。确认入口 `80200000` 后才执行 `g`。

```text
dir (usb0,0)/
load (usb0,0)/board89.elf
g -b 0x80200100
d -w 0xa0202000 6
```

成功时回到 `PMON>`，首行应为 `42524431 00000001 444f4e45 00000000`，第二行首字为 `00006303`。整体状态 `1` 表示 CPU 不匹配，`2` 表示 PMON 向量不匹配，这两种情况下 Bonito 字段置零。

| PMON 行地址 | 四个 32 位字的顺序 |
| --- | --- |
| `a0202000` | 标识、版本、完成标记、整体状态 |
| `a0202010` | CP0 PRId、Status、Cause、Config |
| `a0202020` | CP0 PageMask、Wired、Count 起点、Count 终点 |
| `a0202030` | CP0 Compare、Bonito GENCFG、PCIMAP、PCIMAP_CFG |
| `a0202040` | Bonito INTEDGE、INTPOL、INTEN、INTISR |
| `a0202050` | Bonito PCI ID、Command/Status、Class/Revision、PMON 向量 |

CS5536 和 SM712 的 PCI 配置头作为下一项独立验证。访问下游配置空间需要操作桥的选择器，归档 PMON 的 `pcicfg -d` 也会在后台执行这类操作。本轮 PMON 命令限于上面的 ELF 装载、执行和 RAM 报告查看。 [2F 配置访问机制](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf#page=129) · [PMON 归档依据](../probe/hardware/README.md#构建和-qemu-验证)

### 板级探针真机结果

PMON 从 U 盘装载 `board89.elf`，文件段大小为 768 和 96 字节，零填充 24,480 字节。入口为 `0x80200000`，命中 `0x80200100` 后回到 `PMON>`。完成标记、整体状态 `0`、PRId `0x6303` 和 PMON 向量 `0x800a6f28` 均符合预期。

```text
a0202000  42524431 00000001 444f4e45 00000000
a0202010  00006303 24000000 00008c00 00030933
a0202020  00006000 00000000 1f5b5b9f 1f5b6101
a0202030  00000000 00000001 00002040 00000200
a0202040  00000300 00000700 00007800 00001800
a0202050  0000104a 02b00046 0b300001 800a6f28
```

Count 两次读数相差 `0x562`（1,378），确认采样期间有推进。Bonito 本地 PCI ID 为 `0000104a`、`PCIMAP=00002040`、`PCIMAP_CFG=00000200`。本地 PCI ID 依据放大后的原始照片更正。真机 Count 随后由 RTC 校准为约 398.5 MHz。 [补测结果](8089b-probe-recheck.md#本轮真机结果)

## CS5536 和 SM712 的 PCI 配置读取

真机执行 `pcicfg -d` 时，PMON 输出 `ffffffff: non 32 bit aligned register` 并返回提示符。同版号归档 ROM 显示，转储分支跳过偏移字段的初始化（`0x80040ac4`），却在进入读取循环前用这个栈槽做对齐检查（`0x80040b00` 至 `0x80040b1c`）。这里的 `ffffffff` 是报错所显示的偏移值，PCI 读取循环尚未运行。

`pci89.elf` 先校验 CPU、PMON 向量和归档固件的读取代码指纹，再用 O64 跳板调用固件的 32 位配置读取例程（`0x80075090`），绕过 shell 参数解析。它只访问 `00:08.0`、`00:0e.0` 和 `00:0e.2` 的标准配置头，匹配设备 ID 后才读取剩余字段。SM712 经 Bonito 配置窗口读取，CS5536 使用 PMON 的南桥配置例程。固件内部按读取需要设置索引和清除桥错误位，测试没有设备配置写入、BAR 写入探测或磁盘扇区访问。 [PMON 归档依据](../probe/hardware/README.md#构建和-qemu-验证) · [2F PCI 配置访问](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf#page=129)

QEMU 带入归档固件的实际读取代码，在到达 Bonito 与 CS5536 硬件访问边界时注入模拟响应。已验证三个目标的地址和偏移、O64 跳板与栈、报告布局、设备缺失和固件保护。模拟未覆盖真机的外设响应。复现用 `make -C probe/handoff check-pci PMON_UNPACKED=/path/to/pmon-unpacked.bin`。 [QEMU 验收脚本](../probe/handoff/pci-check.gdb) · [QEMU 日志](../probe/handoff/build/qemu-pci-check.log)

把 [pci89.elf](../probe/handoff/build/pci89.elf)（80,160 字节）和 [SHA-256 清单](../probe/handoff/build/pci89.elf.sha256) 复制到 ext2 测试 U 盘根目录。确认 ELF 入口为 `80200000` 再执行 `g`。回到 `PMON>` 后分三次读取报告并拍照。

```text
load (usb0,0)/pci89.elf
g -b 0x80200100
d -w 0xa0202000 6
d -w 0xa0202060 4
d -w 0xa02020a0 4
```

首行预期为 `50434931 00000001 444f4e45 00000000`。第二行依次为 PRId、PMON 向量、已尝试和已匹配位图，后两字成功时均为 `00000007`。状态 `1` 表示 CPU 或 PMON 向量不匹配，`2` 表示固件指纹不匹配，`3` 表示至少一个设备 ID 与预期不同。这时仍保留各设备的原始 ID 和独立结果。

| 目标 | PCI 配置头首址及预期首字 | 本轮记录 |
| --- | --- | --- |
| `00:08.0` SM712 | `a0202020`，`0712126f` | Command/Status、Class/Revision、BAR0（`0x10`）、Interrupt Line/Pin（`0x3c`）。 |
| `00:0e.0` CS5536 ISA | `a0202060`，`20901022` | Command/Status、Class/Revision、六个 BAR（`0x10–0x24`）。 |
| `00:0e.2` CS5536 IDE | `a02020a0`，`209a1022` | Command/Status、ProgIF（`0x08` 的 bits 15:8）、BAR4（`0x20`）、Interrupt Line/Pin（`0x3c`）。 |

既有 Debian 读数中的 SM712 BAR0 基址 `0x40000000`、IDE ProgIF `0x80`、BAR4 I/O 基址 `0x4c60` 和 IRQ 14 用于对照。Linux 记录中存在重新分配 BAR 的过程，因此基址差异先记录下来。IDE 兼容通道端口与 IRQ 的实际工作状态留待后续板级验证。 [AMD CS5536 数据手册，第 5.4 节](https://www.amd.com/content/dam/amd/en/documents/archived-tech-docs/datasheets/33238G_cs5536_db.pdf)

### PCI 真机结果

`pci89.elf` 从 U 盘加载，入口为 `0x80200000`，命中 `0x80200100` 后返回 `PMON>`。报告头和三个设备 ID 全部通过。状态为 `0`，尝试和匹配位图均为 `0x7`。

```text
a0202000  50434931 00000001 444f4e45 00000000
a0202010  00006303 800a6f28 00000007 00000007
```

| BDF | PCI ID | PMON 配置读数 |
| --- | --- | --- |
| `00:08.0` SM712 | `126f:0712` | Command `0x0007`，BAR0 `0x04000000`（PCI 地址），配置头的 Interrupt Line/Pin 字为 `0x00000100`。 |
| `00:0e.0` CS5536 ISA | `1022:2090` | Command `0x0049`，BAR0 到 BAR5 的原始值依次为 `b391 b001 b301 b361 b281 b341`，均为 I/O BAR。 |
| `00:0e.2` CS5536 IDE | `1022:209a` | Command `0x0005`，ProgIF `0x80`（两个兼容通道，支持总线主控），BAR4 `0x0000b381`（I/O 基址 `0xb380`）。 |

Debian 日志记录了对 SM712 BAR0 和 IDE BAR4 的重新分配。真机 HAL 需要基于当次 PCI 配置和 Bonito 窗口换算 SM712 的 CPU 可访问地址。中断路由仍需实测，SM712 配置头内的 Interrupt Line 值为 `0`。

## RTC 与 CP0 Count 探针

`clk89.elf` 校验 2F PRId 和 PMON 向量后，通过 Bonito 的 ISA I/O 窗口 `0xbfd00000` 访问 RTC `0x70/0x71`。它连续捕捉三个 RTC 秒沿，记录每个秒沿的 CP0 Count，并用无符号减法得到两次每秒计数。相邻秒值必须连续，支持 `59 → 0`。每次等待受 Count 增量和轮询次数共同限制。

探针只读 RTC 数据与 CP0 Count。向 `0x70` 写入选择索引时保留原来的 NMI 屏蔽位，退出前写回初始选择器并复读。QEMU 的 RTC 模型索引口固定读出 `0xff`，因此模拟验收覆盖秒沿和计数，实机报告用于核查 CS5536 的选择器读回。 [CS5536 数据手册，表 4-6](https://www.amd.com/content/dam/amd/en/documents/archived-tech-docs/datasheets/33238G_cs5536_db.pdf) · [QEMU RTC 实现](https://github.com/qemu/qemu/blob/v10.0.0/hw/rtc/mc146818rtc.c) · [龙芯 2F 手册，第 5.8 节](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf#page=60)

将 [clk89.elf](../probe/handoff/build/clk89.elf) 复制到已验证的 ext2 U 盘根目录。可用 [SHA-256 清单](../probe/handoff/build/clk89.elf.sha256) 核对文件。确认 `load` 成功且报告入口 `80200000` 后，执行 `g`，等返回 `PMON>` 再查看报告。

```text
load (usb0,0)/clk89.elf
g -b 0x80200100
d -w 0xa0202000 6
```

拍下六行报告。成功时首行为 `434c4b31 00000001 444f4e45 00000000`，第三行第三字为 `00000003`。末行前两字是两次每秒 Count 增量。按 PMON 此前报告的约 797 MHz 主频及 2F 手册的 Count 分频估算，实机读数约为每秒 3.985 亿，实际频率以报告为准。

| PMON 行地址 | 四个 32 位字的顺序 |
| --- | --- |
| `a0202000` | 标识、版本、完成标记、状态 |
| `a0202010` | PRId、PMON 向量、RTC B、RTC D |
| `a0202020` | 初始 RTC 选择器、恢复后读回值、已捕捉秒沿数、初始秒值 |
| `a0202030` | 三个秒沿的秒值、保留字 |
| `a0202040` | 三个秒沿的 Count 读数、保留字 |
| `a0202050` | 两次每秒 Count 增量、两个保留字 |

状态 `1` 表示平台检查失败，`2` 表示 RTC 停表或供电有效位未置位，`3` 表示等待超时，`4` 表示秒值跳变，`5` 表示 Count 增量为零，`6` 表示测量完成但选择器复读值与初始值不同。异常时保留原报告供诊断。

构建和 QEMU 验收用 `make -C probe/handoff check-clock`。机器配置为 Fuloong/Bonito 和 Loongson-2F，未挂载磁盘。 [QEMU 脚本](../probe/handoff/clock-check.gdb) · [QEMU 日志](../probe/handoff/build/qemu-clock-check.log)

## 真机后续验收顺序

1. **从 U 盘进入真机 ARC 原型。** 已在 8089B 验证低段内存描述、自制客户程序返回和 SM712 内屏文字输出。新一批用 `arckbd89.elf` 验证 ARC 键盘输入和内屏回显。 [ARC 内屏文字控制台](../arc/pmon-console.md#真机结果) · [键盘和存储执行单](8089b-keyboard-sata.md)
2. **在独立小探针中确认板级接口。** CP0、Bonito、CS5536 和 SM712 配置读数已在 8089B 验证。RTC/Count、Compare/IP7、键盘缓冲、CPU 4 KiB 映射和 SM712 VPR 读取均已通过。真机内屏已确认 PMON 模式下的 RGB565 绘制和像素恢复。当前优先推进使用键盘交互的启动路径，触摸板位移和 IRQ12 保留为后续验收项。 [批量真机结果](8089b-probe-batch.md#8089b-真机核验) · [内屏绘制和 AUX 真机验收](8089b-display-aux.md#真机验收结果)
3. **备用 SATA 盘的 IDE 兼容路径已通过。** `sata89.elf` 在 8089B 上识别独立 SATA 盘，以 PIO 读取扇区，经 ARC FAT16 分区路径读回合成测试文件，长度和 CRC32 一致。USB 转 SATA 可作为固件阶段的安装源候选。 [SATA 真机结果](8089b-keyboard-sata.md#8089b-真机结果)
4. **备用 SATA 盘自制 ECOFF 已通过。** `eco89.elf` 在 8089B 通过 PIO/FAT16 装入程序，验证节、BSS、SPB 和内存描述，客户程序返回 `35100100`。 [ECOFF 真机结果](8089b-ecoff.md#8089b-真机结果)
5. **真实 MIPS 安装源与静态装载已通过。** 8089B 从独立备用盘读回四个原版文件，将 `SETUPLDR` 装到 68 页范围内，驻留内容 CRC32 和边界哨兵符合预期。 [真实安装源与静态装载](8089b-setupldr.md#8089b-真机结果)
6. **板级中断和 ARC 读盘已通过，准备 NT 原生只读接管。** 真机已证实 Bonito INT0 高电平有效，IRQ1、IRQ14 经 CP0 IP2 分派、确认并经 `eret` 返回。只读停机诊断和 Malta 源镜像已准备，后续验收真机 HAL 两阶段初始化和 NT 原生读盘。 [板级 HAL 中断分派真机结果](8089b-hal-dispatch.md#8089b-真机结果) · [NT 原生只读验证准备](8089b-native-readonly.md)
7. **验收真机安装与首次重启。** 在独立目标盘上验证文本阶段、从目标盘装载 `OSLOADER` 和进入 SM712 图形安装界面。

参考 [NetBSD 的 8089B 和 PMON 启动记录](https://wiki.netbsd.org/ports/evbmips/loongson/) · [龙芯 2F 处理器用户手册](https://mirrors4.qlu.edu.cn/loongson/docs/2F/Loongson2F_UM_CN_V1.5_20130820.pdf) · [GNU 汇编器 MIPS 选项](https://sourceware.org/binutils/docs/as/MIPS-Options.html)
