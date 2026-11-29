# Lemote Yeeloong 8089B — Windows NT Workstation 4.0 MIPS 里程碑 N0 验证与真机部署报告

**日期**：2026-11-29  
**分支**：`NT4`（采用方案 A 独立 ELF，NT 3.51 所有构建与发布文件零改动）  
**目标镜像**：`media/nt4/nt4-workstation-en-69401.iso`（Windows NT Workstation 4.0 English RTM, Build `1381.1`）

---

## 1. N0 核心交付物清单

| 路径 | 说明 |
|---|---|
| `build-nt4.sh` + `arc/Makefile.nt4` | 独立可复现一键编译脚本（零警告，不影响 `build-all.sh` 与 `arc/Makefile`） |
| `release/Yeeloong8089B-NT4/NT4-8089B.ELF` (`NT48089B.ELF`) | 160 KiB 独立 ARC + ECOFF 引导器与 HAL8089B 内核桥接（SHA-256: `2c7733e57c0408350f58bfc1d7c97a5bf4d137880b37f0cf4532bd30fe593d9d`） |
| `release/Yeeloong8089B-NT4/N1_Display/SM712.SYS` + `SM712.INF` | Silicon Motion SM712 `1024x600` 16-bit RGB565 微型端口驱动与 NT 4.0 标准 Display INF |
| `release/Yeeloong8089B-NT4/boot.cfg` + `SHA256SUMS` | 8089B PMON 自动引导菜单与完整校验清单 |
| `tools/nt4/scan_nt4_kernel.py` + `arc/nt4-kernel-offsets-generated.h` | NT 4.0 `OSLOADER.EXE` / `SETUPLDR` / `NTOSKRNL.EXE` / `NTKRNLMP.EXE` 自动化偏移与补丁位点扫描器 |
| `tools/nt4/make_nt4_8089b_disks.py` | 640 MiB 双分区真机/QEMU 安装盘 `media/nt4/nt4-8089b-setup.img` 与桌面测试盘自动生成工具 |
| `tools/nt4/verify_n0_qemu8089b.py` | 纯沙盒化 `QEMU-8089B` 自动化引导、按键注入、QMP 截图与 `M0_DIAG`/`M3_STAT` 采样验证脚本 |

---

## 2. NT 4.0 MIPS 相对 NT 3.51 的关键底层差异与适配结论

1. **64-bit `KTRAP_FRAME` 布局迁移（`arc/nt4-coherency-2f.c`、`arc/nt4-diag.c`）**  
   NT 4.0 MIPS 在异常/中断帧中将全部通用寄存器扩展保存为 64-bit `XInt*`（起始 `+0xe0`，步长 `8`，含 `$s0..$s7`），导致关键字段整体后移：
   - `Fir` (`EPC`): `+0xbc` -> **`+0x1f4`**
   - `Psr` (`SR`): `+0xc0` -> **`+0x1f8`**
   - `XIntSp`: **`+0x1c8`**，`XIntRa`: **`+0x1d8`**
   - `OldIrql`: `+0x114` -> **`+0x24c`**
2. **`KINTERRUPT` 结构体扩容 `+8` 字节（`arc/nt4-entry.S`）**  
   NT 4.0 `sizeof(KINTERRUPT)` 从 `0x44`（68 字节）增至 `0x4c`（76 字节），`DispatchCode[0]` 位于 `+0x3c`（60），`DispatchAddress` 位于 `+0x20`（32）。因此相对于 `$t0 = &DispatchCode[0]`：
   - `DispatchAddress = -28($t0)`（NT 3.51 为 `-24($t0)`，在 NT 4.0 中 `-24($t0)` 是 `Vector`，若沿用会导致首次 IDE IRQ 14 跳向 `0x0000002e` 触发 `STOP 0x0000000A`）；
   - `PKINTERRUPT = $t0 - 60`（NT 3.51 为 `-52`）。
3. **ECOFF 引导器行号表与内核交接寄存器（`arc/nt4-ecoff-format.c`、`arc/nt4-entry.S`）**  
   - `OSLOADER.EXE`（`427,520` B, entry `0x8060091c`, span `0x46a00`）通过 `0x806012d8: jalr $t2` 移交内核；
   - `SETUPLDR`（`404,992` B, entry `0x806017f0`, span `0x44200`）通过 `0x80602ae4: jalr $t4` 移交内核；
   - 两者 COFF `.text` 节均携带非零调试行号偏移（`s_lnnoptr` / `s_nlnno`），独立 `nt4-ecoff-format.c` 允许调试行号元数据并保持严格禁止未解析重定位。
4. **MP `KiTbMiss` 向量偏移与大页栈帧（`arc/nt4-boot.c`、`arc/nt4-entry.S`）**  
   - UP `NTOSKRNL.EXE` 向量钩子位于 `0x8000000c` / `0x24` / `0x2c`；MP `NTKRNLMP.EXE` 因头部多 16 字节前置指令，钩子位于 `0x8000001c` / `0x34` / `0x3c`；
   - `nt4_clear_large_pages` 栈帧偏移上移 `+0x18`（`lw $t7, 0xa4($sp); lw $a1, 0x84($sp)`）。
5. **内核态 `WIN32K.SYS` 显示子系统零重编译直通**  
   现有 `HAL8089B.DLL` 与 `SM712.SYS` 的 PE 导入表 100% 兼容 NT 4.0。`nt4_ensure_sm712_display()` 在 Phase 1 自动写入 `Services\sm712` 并指向 NT 4.0 原生内核态 `framebuf`（严禁覆盖 `System32\framebuf.dll`），直接点亮 `1024x600` 16-bit RGB565 桌面。

---

## 3. `QEMU-8089B` 自动化验证结果

模拟参数：
```bash
tools/qemu-8089b/bin/qemu-system-mips64el \
  -M fuloong2e -cpu Loongson-2F-8089B -m 256 \
  -global Bonito-pcihost.yeeloong-irq=on \
  -global Bonito-pcihost.pmon-8089b=on \
  -device sm712-8089b,addr=08.0,pmon-profile=on
```

### 3.1 Mode 1：已安装系统图形登录与 Explorer 桌面验证
1. **N0 默认安全基线（`[1]` Global `CCA=2`）**：
   - `OSLOADER.EXE` V4.00 正常读取 `\OS\WINNT40\HAL.DLL`（`HAL8089B.DLL` @ `0x80423000`）与 `NTOSKRNL.EXE`（@ `0x80300000`）；
   - 通过 `AUTOCHK`、`WIN32K.SYS`、`SM712.SYS` 初始化，22 秒进入 **`1024x600` RGB565 图形登录框**，发送 `Ctrl+Alt+Delete` 与 `Enter` 后平稳进入 **Windows NT Workstation 4.0 Explorer 桌面**（含 `Start` 菜单、桌面图标、鼠标指针、任务栏时钟）；
   - `M0_DIAG` 实测：`ip7_ticks = 0xab4`（2,740 次看门狗心跳），`ip2_irqs = 0x20537`（132,407 次 IDE + 键盘中断），`bugcheck_code = 0x00000000`，空闲稳定驻留 `KiIdleLoop`（`0x803aafb4`）。
2. **`[C]` M3.2 龙芯 2F 色彩感知 L1+L2 缓存模式预验**：
   - 引导菜单按 `C` 选择 `M3.2 L1/L2 Cache` 模式并登录 Explorer 桌面；
   - `M3_STAT` 实测：`m3_stats_mode = 2`，同色缓存重填 `m3_same_color_cnt = 0x001283a4`（**1,213,348 次**），异色别名规避 `m3_diff_color_cnt = 0x00013349`（78,665 次），**`CCA=3` 同色命中率高达 93.9%**，全程零一致性异常、零蓝屏！

### 3.2 Mode 2：文本安装程序（Text Setup）全链路验证
- 引导 `media/nt4/nt4-8089b-setup.img`，`SETUPLDR` 加载 `NTKRNLMP.EXE`（`0x80320000`）+ `HAL8089B.DLL`（`0x80447000`）+ `SM712.SYS` + `ATDISK.SYS` + `FASTFAT.SYS` + `SETUPDD.SYS`；
- 欢迎页 -> 大容量存储确认 -> `F8` 许可协议 -> **硬件摘要准确识别**：
  - `Computer: Lemote Yeeloong 8089B (Loongson-2F)`
  - `Display: Silicon Motion SM712 1024x600 RGB565`
- **分区列表准确识别**：`640 MB IDE/ESDI Disk` -> `C: FAT 127 MB`（安装源分区）与 `D: FAT 512 MB`（目标系统分区 `\NTDEST.TAG`），正常选中 `D:` 进入 `\WINNT` 拷贝流程，全程零蓝屏。

---

## 4. 逸珑 8089B 真机 N0 验收操作指南

### 4.1 制作测试硬盘 / CF / MSATA 镜像
1. 在开发机生成 640 MiB 双分区安装镜像：
   ```bash
   python3 tools/nt4/make_nt4_8089b_disks.py
   ```
2. 将 `media/nt4/nt4-8089b-setup.img` 写入目标 2.5" IDE 硬盘/转接卡（或在已有双分区盘第 1 分区 FAT16 放入 `NT48089B.ELF`、`boot.cfg`、`CDROM_W.40` 与补丁后的 `\MIPS\` 目录，第 2 分区 FAT16 根目录写入 `8089B SETUP TARGET NT4\n` 到 `NTDEST.TAG`）。

### 4.2 PMON 启动命令
开机按 `Del` 进入 PMON 命令行：
```text
PMON> load /dev/fs/fat@wd0/NT48089B.ELF
PMON> g console=tty
```
（若使用外接 U 盘临时加载 ELF 引导内置硬盘，可执行 `load /dev/fs/fat@usb0/NT48089B.ELF` 后 `g console=tty`。）

### 4.3 真机阶段性验收判据
1. **阶段 1（Text Setup 拷贝重启）**：自动或按 `2` 进入蓝底白字 `1024x600` 安装界面，确认硬件列表显示 `Lemote Yeeloong 8089B (Loongson-2F)` 与 `Silicon Motion SM712 1024x600 RGB565`，选择 `D:` 保持现有 FAT 文件系统，完成 100% 文件拷贝并由 KB3310B EC 自动硬件重启。
2. **阶段 2（Phase 2 GUI Setup -> Explorer 桌面）**：重启后再次加载 `NT48089B.ELF`，默认 `[1]`（`CCA=2`）进入 `OSLOADER.EXE` -> 图形化安装向导（内置 PS/2 键盘与触摸板直接可用）-> 完成计算机名/管理员密码配置 -> 重启进入 `1024x600` 16-bit RGB565 Explorer 桌面。
3. **阶段 3（M3.2 缓存真机对比，为 N4 铺路）**：在 `NT48089B.ELF` 开机 3 秒菜单按下 `C` 键，验证真机 Loongson-2F L1+L2 缓存开启下的桌面响应速度与稳定性。
