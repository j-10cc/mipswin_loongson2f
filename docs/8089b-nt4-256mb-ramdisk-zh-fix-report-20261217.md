# 8089B Windows NT 4.0 审查整改与复检报告（2026-12-17）

对照审查报告 [8089b-nt4-256mb-ramdisk-zh-review-20261217.md](8089b-nt4-256mb-ramdisk-zh-review-20261217.md)（基线提交 `4402752`），已完成全部 **11 项问题**（3 项 P1 阻断、6 项 P2、2 项 P3）的代码修复、交叉编译、静态门禁、主机侧单元测试与 QEMU-8089B 实机仿真回归。

## 1. 逐项修复清单

| 编号 | 级别 | 状态 | 修改文件 | 修复摘要 |
| --- | --- | --- | --- | --- |
| **RAM-01** | P1 阻断 | 已修复 | `src/arc/pmon-m0-diag.h`<br>`src/arc/nt4-boot.c`<br>`src/tools/nt4/nt4_ylramd.c` | 在 `M0_DIAG`（`0xA02FF11C..0xA02FF138`）增加带独立魔数 `HMEM`（`0x484D454D`）、版本号（`0x00010000`）、有效标志与校验和的高段交接记录；驱动在任何映射/探测前严格校检签名、校验和、`memsize==256`、`base>=0x90000000` 且 4 KiB 页对齐、无 64 位溢出且末地址 `<= 36-bit PA (0x10_00000000)`；`MaxSizeMB` 仅允许缩小；硬件探测扩为最多 16 个同步映射点（首页、中点、步长内点、尾页），双反码互验防空洞与回绕，探毕按逆序恢复原值。 |
| **RAM-02** | P1 阻断 | 已修复 | `src/tools/nt4/nt4_ylramd.c`<br>`src/tools/nt4/specs/ylramd.json` | 引入 64 KiB 块级懒清零位图 `g_blk_init[2048]`（静态 8 KiB 覆盖 4096 MiB）及同步事件锁 `init_lock`：读取未初始化块直接返回全 0（零总线访存、彻底杜绝暖重启旧数据残留）；首次写未初始化块时自动清零块内未写前缀/后缀、写入并 `sync` 后置位；FAT16 元数据通过同一写路径初始化，开机仍保持 `< 5 ms`。 |
| **RAM-03** | P1 阻断 | 已修复 | `src/tools/nt4/nt4_ylramd.c` | `irp_get_buffer()` 对未映射 MDL 在调用 `MmMapLockedPages(mdl, 0)` 前临时置位 `MDL_MAPPING_CAN_FAIL (0x2000)`，返回后仅恢复 `0x2000` 原值（保留内核写入的 `MDL_MAPPED_TO_SYSTEM_VA` 等标志）；返回 `NULL` 时以 `STATUS_INSUFFICIENT_RESOURCES` 优雅完成 IRP，避免原版 MIPS `NTOSKRNL.EXE` 触发 `BugCheck 0x3F`。 |
| **BOOT-01** | P2 | 已修复 | `src/arc/nt4-boot.c` | 将 `boot_ram(addr)` 替换为无溢出的 `boot_ram_range(addr, len)`，上界收紧至 `0x8FF00000`（避开顶部 1 MiB PMON 保留区）；`extract_loader_bases()` 按块/节点实际跨度（`0x20`/`0x28`）及 `NTOSKRNL`/`HAL` 镜像尺寸逐层校验后再解引用。 |
| **RAM-04** | P2 | 已修复 | `src/tools/nt4/nt4_ylramd.c` | 自动 FAT16 模式严格限定有效容量为 `3..4095 MiB`（`< 3 MiB` 拒绝挂载、`> 4095 MiB` 统一钳位至 `4095 MiB`），BPB、`IOCTL_DISK_GET_DRIVE_GEOMETRY`、`IOCTL_DISK_GET_PARTITION_INFO` 与读写扇区上界统一使用同一容量，消除 1–2 MiB 落入 FAT12 簇数阈值及超限不一致。 |
| **RAM-05** | P2 | 已修复 | `src/tools/nt4/nt4_ylramd.c` | `ramd_transfer()` 新增 `*bytes_done_out` 累计已完成的窗口字节数，`YlRamdReadWrite()` 失败时将真实已完成字节数写入 `IRP.IoStatus.Information`。 |
| **ZH-01** | P2 | 已修复 | `src/tools/nt4/gui/ylsetup.c` | `/apply-fonts` 改为先 `SPI_GETNONCLIENTMETRICS` 读取当前实时配置，仅当 5 个字体字段仍为原值或产品写入值时才局部更新字体（绝不覆盖边框/菜单尺寸等非字体项或用户自定义字体）；`IconFont` 同理；`/restore-fonts` 独立恢复 NCM 与 `IconFont`，且仅在对应 `SystemParametersInfoW` 成功后才删除对应备份。 |
| **ZH-02** | P2 | 已修复 | `src/tools/nt4/gui/ylsetup.c` | 新增 `migrate_legacy_ms_shell_dlg()`：校验 `OrigMsShellDlg` 为合法 `NUL` 终止 `REG_SZ`；仅当实时 HKLM `FontSubstitutes\MS Shell Dlg`（或 `MS Shell Dlg 2`）确为 `SimSun` 时才写回/清理；写入失败或权限不足时保留备份以供重试。 |
| **ZH-03** | P2 | 已修复 | `src/tools/nt4/gui/ylsetup.c`<br>`src/tools/nt4/gui/yl_win32_gui.h` | `HKCU\...\Run\Yeeloong8089B_UiFonts` 改为带双引号的 `"<dst_setup>" /apply-fonts`；校验 `copy_verified_file`、`SystemParametersInfoW` 与 `reg_set_sz` 结果并计入 `step_install_chinese_display()` 返回值（复制失败不写 Run 项）；`yl_whas_flag_ci()` 跳过 `argv[0]`（兼容带引号路径），仅按空白分隔的独立 token 匹配 `/flag` 或 `-flag`。 |
| **RAM-06** | P3 | 已修复 | `src/tools/nt4/gui/ylsetup.c` | `step_install_ramdisk()` 先读取 `Parameters\DriveLetter`，仅当缺省或非法时写入默认 `"R:"`，重装保留用户自定义盘符；`recover_all_interrupted_targets()` 补入 `System32\drivers\ylramd.sys` 与 `System32\YLSETUP.EXE`。 |
| **RAM-07** | P3 | 已修复 | `src/tools/nt4/nt4_ylramd.c` | 移除 `IOCTL_DISK_FORMAT_TRACKS` 与 `IOCTL_DISK_FORMAT_TRACKS_EX` 的空成功分支，显式返回 `STATUS_INVALID_DEVICE_REQUEST`。 |

## 2. 复检验证证据

### 2.1 编译与静态门禁
- `./src/build-nt4.sh` 全量交叉编译零警告通过：
  - `NT48089B.ELF`：`sha256 = b57ec39431f6bb6f0ff8498b3603005dd0aef3a58c54af8fe037542b401f72d9`
  - `YLSETUP.EXE`：`5,099,860 B`（内嵌 22 载荷，含 `YLRAMD.SYS` `12,800 B` / 39 funcs），`sha256 = 9308063372577b28db2da233e79f864736a086d1f1089ecaa6be22a3605b48ce`
- `docs/skill/loongson2f-nt4-boot-kernel/scripts/audit_elf_2f.py`：**PASS**（380 符号、0 零字、57 处 CP0 `$22` 保位正常、32B 保存区对齐、刷页零误回收）。
- `docs/skill/loongson2f-nt4-driver-porting/scripts/audit_pe_driver.py --ylpk`：**PASS**（宿主 `YLSETUP.EXE` + 全部 16 个内嵌 MIPS PE 均 0 零字、0 64-bit/非对齐指令、Pure 通过）。

### 2.2 主机侧单元测试（直引 `src/tools/nt4/nt4_ylramd.c`）
- **RAM-01 & RAM-04**：错误 `HMEM` 魔数、损坏校验和、`<0x90000000`、未页对齐、`>36-bit PA`、以及 1/2 MiB 均在 **0 次 `MmMapIoSpace` 探测写** 之前直接拒绝返回 `STATUS_NO_SUCH_DEVICE`。
- **RAM-02**：模拟 4 MiB 高段内存预填 `0xA7`（模拟暖重启残留），挂载后读 2 MiB 处未分配数据扇区返回全 `0x00`；在 `2 MiB + 512` 写入 512 B `0x5C` 后，同 64 KiB 块内前缀/后缀均返回 `0x00`、目标区返回 `0x5C`。
- **RAM-03**：未映射 MDL 在 `MmMapLockedPages` 回调中实测 `MDL_MAPPING_CAN_FAIL (0x2000)` 已置位；模拟 PTE 耗尽返回 `NULL` 时驱动返回 `STATUS_INSUFFICIENT_RESOURCES` 且恢复 `0x2000` 原值；映射成功时保留 `MDL_MAPPED_TO_SYSTEM_VA (0x0001)` 并清除临时 `0x2000`。
- **RAM-05**：跨 128 KiB 写在第 2 个 64 KiB 窗口注入映射失败，返回 `STATUS_INSUFFICIENT_RESOURCES` 且 `bytes_done == 65536`。
- **RAM-07**：`IOCTL_DISK_FORMAT_TRACKS` 与 `IOCTL_DISK_FORMAT_TRACKS_EX` 均返回 `STATUS_INVALID_DEVICE_REQUEST`。

### 2.3 QEMU-8089B 实机仿真回归（`memsize=256` + `highmemsize=768`）
- `M0_DIAG` `0x002FF11C..0x002FF138` 实测签名交接块：
  `0x00000100 0x00000300 0x90000000 0x00000000 | 0x484d454d 0x00010000 0x00000001 0x7683c105`（与 `m0_hmem_checksum()` 逐位一致）。
- `YLSETUP.EXE` 8 项界面正常安装 `C:\WINNT\System32\drivers\ylramd.sys`（`12,800 B`）。
- `net start ylramd` 通过 `HMEM` 签名校验并执行多点探测，在 QEMU 无物理高段内存后端下干净返回 `System error 20`（`STATUS_NO_SUCH_DEVICE`），`M0_DIAG` `freeze=0 / bugcheck=0 / storm=0`。

### 2.4 真机验收要点（待上机执行）
- 1 GiB 龙芯 8089B 真机冷启动与暖重启：验证 `R:`（`768 MiB` `LOONGSONRAM`）自动挂载、原始卷未写区域全零、`CHKDSK R:` 与文件读写/运行正常。
- 256 MiB 机型（或 `highmemsize=0`）：验证正常进入桌面且无 `ylramd` 启动报错弹窗。
- 中文显示：安装后修改菜单高度/图标字体并重启登录，验证 `/apply-fonts` 不覆盖用户改动、`/restore-fonts` 仅还原产品写入项。
