# MIPS PE/COFF 工具链、在用驱动热升级与验证规范

## 1. NT 3.51 MIPS 驱动与工具编译规范

使用 `mipsel-linux-gnu-gcc`（`-EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -Wa,-mfix-loongson2f-nop`）编译，经 `src/nt-toolchain/build_nt_driver.py` 生成标准 PE32：

- **强制 PE 结构**：
  - `.idata`：依据 `src/nt-toolchain/specs/<target>.json` 与 `src/nt-toolchain/ref/` 解析导入表。
  - `.pdata`：MIPS 函数展开表（NT 3.51 MIPS SEH 与栈回溯必需）。
  - `.reloc`：基址重定位块（含 `HIGHLOW`、`MIPS_JMPADDR`、`HIGHADJ`/`LOW`），通过多基址链接交叉比对验证。
  - `.bss` 文件体积裁剪：裁去 `.data` 尾部全零 `.bss` 文件占用，保留 `VirtualSize` 与 IAT 完整字节。
  - PE32 校验和：内核驱动强校验项（错误会直接触发 `STATUS_IMAGE_CHECKSUM_MISMATCH`）。

## 2. 在用驱动事务性原子热升级与服务/注册表快照回滚规范（安装程序必守）

Windows NT 3.51 会锁定已加载的 `.SYS`/`.DLL` 磁盘文件。直接覆盖或半途失败遗留悬空服务/注册表项会引发下次开机蓝屏（`STATUS_IMAGE_CHECKSUM_MISMATCH`）或无效驱动加载：

1. **安装前快照**：通过 `OpenServiceW` + `QueryServiceConfigW` 独立读取目标服务在 SCM 中的原始配置（服务类型、启动方式、错误控制、`BinaryPathName`、`LoadOrderGroup`、`DisplayName`），并独立读取注册表 `Services\<drv>`、`Services\<drv>\Parameters` 的原始存在状态、类型与字节值（任一读取非 `NOT_FOUND` 失败或已有服务缺少可恢复路径时必须零修改中止）。
2. **同目录 `.new` 暂存与原子切换**：
   - 先将完整新文件写入同目录 `<目标>.new`，调用 **`FlushFileBuffers(hFile)`** 后关闭句柄。
   - 若原 `dst` 存在，先 `DeleteFileW(<目标>.old)`，再 `MoveFileW(dst, <目标>.old)`（保留备份直至事务提交）。
   - 执行 `MoveFileW(<目标>.new, dst)` 完成原子落盘。
3. **服务与注册表配置 → 延迟提交**：
   - 若驱动仅接受 `REG_SZ` 参数值（如 `DriveLetter`），可在安装提交前将合法的 `REG_EXPAND_SZ` 规范化为 `REG_SZ`（若规范化写失败，回滚须精确恢复原类型与字节）。
   - 仅当文件落盘、SCM 服务配置与 `Parameters` 注册表项**全部成功**并 `RegFlushKey(HKEY_LOCAL_MACHINE)` 后，才对 `<目标>.old` 执行清理或 `MoveFileExW(<目标>.old, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)`。
4. **失败完整回滚与失败显式告警**：
   - 若服务或注册表配置中途失败：回滚文件时**必须校验 `DeleteFileW(dst)` 与 `MoveFileW(<目标>.old, dst)` 的返回值**（全新安装若新落盘文件被锁删除失败，须显式告警具体残留路径）；同时回滚服务与注册表（全新安装删除 `Parameters`/`Security`/`Enum` 子键并调用 `DeleteService` 注销服务；覆盖安装调用 `ChangeServiceConfigW` 恢复 SCM 快照——原服务无加载组时**必须传空串 `L""` 而非 `NULL`** 以清除新写入的加载组——再按快照独立恢复或删除注册表各值，任一回滚 API 失败均须置位回滚失败告警）。

## 3. 三级验证门禁

1. **PE 静态门禁**：
   ```bash
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   # 高位内存/滑窗驱动（如 YLRAMD.SYS）附加 --strict-32bit 校验 0 MmMapLockedPages 与 0 ld/sd/lwl/lwr/swl/swr：
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --strict-32bit <YLRAMD.SYS>
   ```
2. **宿主 Clang 边界单测**：
   从真实驱动 C 源码生成临时宿主封装（仅将 MIPS 内联 `cache`/`sync`/`mtc0` 与固定 `KSEG1` MMIO 指针替换为宿主记录钩子），直接验证：
   - 硬件卡死时的 DMA 隔离（`MmFreeContiguousMemory` 调用次数严格为 0）
   - 热插拔句柄代数拒绝
   - 寄存器写序追踪（如音频 BM0 `PAUSE=0x03`、`RESUME=0x01`）
   - FAT16/FAT32 镜像回滚与 `/sbin/fsck_msdos -n` 校验
3. **QEMU 与真机冒烟**：
   将产物注入测试镜像启动，确认 `M0_DIAG`：`freeze == 0`、`bugcheck == 0`、`storm == 0` 且硬件功能正常。
