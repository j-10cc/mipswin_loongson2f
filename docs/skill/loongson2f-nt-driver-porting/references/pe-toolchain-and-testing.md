# MIPS PE/COFF 工具链、在用驱动热升级与验证规范

## 1. NT 3.51 MIPS 驱动与工具编译规范

使用 `mipsel-linux-gnu-gcc`（`-EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -Wa,-mfix-loongson2f-nop`）编译，经 `src/nt-toolchain/build_nt_driver.py` 生成标准 PE32：

- **强制 PE 结构**：
  - `.idata`：依据 `src/nt-toolchain/specs/<target>.json` 与 `src/nt-toolchain/ref/` 解析导入表。
  - `.pdata`：MIPS 函数展开表（NT 3.51 MIPS SEH 与栈回溯必需）。
  - `.reloc`：基址重定位块（含 `HIGHLOW`、`MIPS_JMPADDR`、`HIGHADJ`/`LOW`），通过多基址链接交叉比对验证。
  - `.bss` 文件体积裁剪：裁去 `.data` 尾部全零 `.bss` 文件占用，保留 `VirtualSize` 与 IAT 完整字节。
  - PE32 校验和：内核驱动强校验项（错误会直接触发 `STATUS_IMAGE_CHECKSUM_MISMATCH`）。

## 2. 在用驱动原子热升级规范（安装程序必守）

Windows NT 3.51 会锁定已加载的 `.SYS`/`.DLL` 磁盘文件。直接覆盖或截断在用映像会导致写入失败或半写损坏，引发下次开机蓝屏（`STATUS_IMAGE_CHECKSUM_MISMATCH`）：

1. `DeleteFileW(L"<目标>.old");`
2. `MoveFileW(dst, L"<目标>.old");`（NT 允许对已加载映像原地重命名）
3. `MoveFileExW(L"<目标>.old", NULL, MOVEFILE_DELAY_UNTIL_REBOOT);`
4. 创建新 `dst`，写入完整字节，调用 **`FlushFileBuffers(hFile)`** 后关闭句柄。
5. 修改注册表服务项后调用 **`RegFlushKey(HKEY_LOCAL_MACHINE)`** 确保立即落盘。

## 3. 三级验证门禁

1. **PE 静态门禁**：
   ```bash
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   ```
2. **宿主 Clang 边界单测**：
   从真实驱动 C 源码生成临时宿主封装（仅将 MIPS 内联 `cache`/`sync`/`mtc0` 与固定 `KSEG1` MMIO 指针替换为宿主记录钩子），直接验证：
   - 硬件卡死时的 DMA 隔离（`MmFreeContiguousMemory` 调用次数严格为 0）
   - 热插拔句柄代数拒绝
   - 寄存器写序追踪（如音频 BM0 `PAUSE=0x03`、`RESUME=0x01`）
   - FAT16/FAT32 镜像回滚与 `/sbin/fsck_msdos -n` 校验
3. **QEMU 与真机冒烟**：
   将产物注入测试镜像启动，确认 `M0_DIAG`：`freeze == 0`、`bugcheck == 0`、`storm == 0` 且硬件功能正常。
