# MIPS PE/COFF 工具链、可恢复热升级与三级验证规范（NT 4.0）

## 1. NT 4.0 MIPS 编译参数与 PE 结构规范

### 1.1 标准交叉编译参数
统一使用 `mipsel-linux-gnu-gcc` 独立编译（`-ffreestanding -fno-builtin`，零 `libgcc` 依赖），再经 `src/nt-toolchain/build_nt_driver.py` 链接转换：
```text
-EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -fno-pie -Wa,-mfix-loongson2f-nop
```
- **纯合成导出参考桩（`src/tools/nt4/refs/`）**：链接时使用仅含导出名称与序号表的纯合成 PE32 桩文件（零原版系统代码字节），确保仓库无第三方系统二进制版权污染。
- **必需 PE 目录**：
  - `.idata`：标准导入描述符与 IAT；
  - `.pdata`：MIPS 函数展开表（`BeginAddress`、`EndAddress`、`PrologueEnd`，必须与实际栈帧保存指令严格一致，否则 NT 4.0 内核异常派发直接崩溃）；
  - `.reloc`：完整基址重定位块（支持 `KSEG2` 动态基址重定位）；
  - **PE32 Header Checksum**：内核 `.SYS` 驱动与 `WIN32K.SYS` 加载的图形 `.DLL` 强制校验项（失配报 `STATUS_IMAGE_CHECKSUM_MISMATCH`）。

### 1.2 NT 4.0 用户态 EXE / GUI 专有头部要求
1. **`SubsystemVersion = 4.0` 窗口样式门控**：
   Windows NT 4.0 的 `USER32.DLL` 会检查可执行文件头的 `MajorSubsystemVersion`：若 `< 4`（例如沿用 `3.51`），系统将关闭 `WFWIN40COMPAT`，导致窗口、按钮与列表框退化为老式平面粗黑框风格！所有面向 NT 4.0 的原生 GUI 工具必须在 Optional Header 设置 `OSVersion = 4.0, SubsystemVersion = 4.0` 并链接 `COMCTL32.DLL`。
2. **`SizeOfStackCommit` 栈预提交（防缺 `_chkstk` 崩溃）**：
   独立编译（无 MSVC CRT `_chkstk` 栈探针）的用户态程序若单次调用链栈消耗超过 `4 KiB`（单页警戒页），直接访问栈底会触发 `STATUS_ACCESS_VIOLATION`！必须控制单函数局部数组体积（大缓冲移至静态区或 `VirtualAlloc`），并在 PE Optional Header 将 `SizeOfStackCommit` 调大至 `64 KiB`（`0x10000`）或 `128 KiB`（`0x20000`）。

---

## 2. 在用驱动崩溃可恢复原子热升级规范（`YLSETUP.EXE` 必守）

Windows NT 4.0 会锁定正在运行的 `.SYS`、系统正在使用的 `CS5536AC.DLL` 与已映射字体文件。安装程序升级文件必须遵守**四阶段可恢复事务协议（`NT4-F10`）**：

1. **校验暂存写盘（`.new`）**：
   解压载荷后先计算并核对 **CRC32 与原始长度**，无误后完整写入同目录 `<目标>.new` 并调用 **`FlushFileBuffers`** 落盘关闭（绝不在原文件名上直接截断写入！）。
2. **在用原文件安全退让（`.old`）**：
   若 `<目标>` 已存在，先清理陈旧 `<目标>.old`，调用 `MoveFileW(<目标>, <目标>.old)`（NT 允许对已加载锁定的内核/DLL 映像原地重命名），并登记 `MoveFileExW(<目标>.old, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)`。
3. **原子切入与崩溃自愈**：
   调用 `MoveFileW(<目标>.new, <目标>)` 原子就位；完成后调用 `RegFlushKey(HKEY_LOCAL_MACHINE)` 刷盘。若在步骤 2 与步骤 3 之间意外断电（磁盘出现 `<目标>.old` 或 `<目标>.new` 但缺 `<目标>`），安装程序下次启动时必须在入口自动扫描并完成前滚或回滚自愈。
4. **失败回滚透明报告**：
   若多文件组件中途某一步失败，按逆序将 `.old` 恢复为原文件；若极端情况下回滚本身失败，**必须保留 `.old` 备份文件不删除**、写入明确诊断日志（如 `C:\DRV8089\ROLLBACK.TXT`）并返回非零退出码告警。

### 2.2 简体中文 NLS / 字体部署、可移动介质绑定与原生输入法规范
1. **NLS 结构校验与三阶段注册表回滚（`YLSETUP.EXE`）**：
   - 写入 `CodePage\936` / `ACP` / `OEMCP` 前必须验证 `System32\c_936.nls` 与 `c_10008.nls` 的 `CPTABLEINFO` 头、码页号、`MaxCharSize`、LeadByte 范围及全部 256 项 DBCS 子表边界，发现截断或损坏立即从 `YLPK` 载荷自愈覆盖；
   - 安装器事务自动回滚（`yl_tx_rollback`）与 `/restore-zh` 共用三阶段依赖安全顺序：① 先回滚用户项与活动指针并回读核验；② 读取实时 `ACP`/`OEMCP`/`Default`/`MS Shell Dlg`，只要任一活动指针仍指向 `936`/`10008`/`0804`/`SimSun`，严禁删除其依赖映射；③ 仅当全部回滚项验证通过且 `RegFlushKey(HKLM/HKCU)` 成功后才清理本次新建的备份标记；若任一步失败须置独立注册表回滚失败标志并保留 `ZhLocaleBackup`/`ZhUserBackup`；
   - 无 `ImeRun` 备份的重复 `/restore-zh` 仅清理指向本套件 `System32\YLIME.EXE` 的启动项，严禁误删用户同名自定义 `Run` 命令。
2. **用户态可移动存储浏览快照绑定（`YLPANEL.EXE`）**：
   - 每个槽位维护 `YL_FAT_BROWSE_CTX { media_id, dir_clus, dir_path }`；FAT32/FAT16 首次写出、覆盖确认、首次拷入与覆盖拷入均须校验实时 `media_id`、自卷根重解析 `dir_path` 验证每级为 `ATTR_DIRECTORY (0x10)` 且首簇匹配，拷入时同步比对源目录项（`wname`、`raw_83`、`first_clus`、`file_size`、`dir_lba/off`）；
   - 严禁在 `FindFirstFileW` 失败时退化为仅凭属性覆盖；本地拷入统一采用 `CREATE_NEW` 唯一同目录临时文件 + `FlushFileBuffers` + `MoveFileExW` 发布。
3. **原生智能拼音输入法焦点与上屏契约（`YLIME.EXE` + `YLIMEHK.DLL`）**：
   - 全局 `WH_KEYBOARD` 钩子须带 `SendMessageTimeoutW(SMTO_BLOCK | SMTO_ABORTIFHUNG, 120ms)` 防卡死边界，英文态仅拦截 `Ctrl+Space`；ANSI 目标窗口按 `CP936` 双字节拆分上屏时若前导字节成功而尾字节失败须返回 `YLIME_COMMIT_PARTIAL_DBCS` 并立即清空组合态；
   - 全局 `WH_CBT` 钩子同步监听 `HCBT_ACTIVATE`/`HCBT_SETFOCUS`/`HCBT_MINMAX`/`HCBT_DESTROYWND`，与 `50ms` 焦点巡检协同监控 `(comp_top_hwnd, comp_hwnd, comp_tid)`；弹出窗隐藏统一用 `SetWindowPos(..., SWP_HIDEWINDOW | SWP_NOACTIVATE)`；鼠标点击候选框或状态条在 `WM_LBUTTONUP` 阶段先执行过期点击拦截，通过校验后再经 `SendMessageTimeoutW(WM_NULL, SMTO_ABORTIFHUNG, 80ms)` + `AttachThreadInput` 同步调用 `SetForegroundWindow` 并核验 `GetFocus()`，确保不拉起后台旧窗且正常点击后编辑器保持深蓝激活态与连续键盘输入焦点。

---

## 3. 生产纯净度与三级递进验证门禁

1. **第一级：PE 机器码与结构静态门禁（每次构建必跑）**
   ```bash
   # 检查单个内核/显示驱动
   python3 docs/skill/loongson2f-nt4-driver-porting/scripts/audit_pe_driver.py --dma --dirql --pure <DRIVER.SYS>

   # 一键解包并审计单文件安装包 YLSETUP.EXE 及其内嵌的全部 MIPS PE 载荷
   python3 docs/skill/loongson2f-nt4-driver-porting/scripts/audit_pe_driver.py --ylpk release/nt4/Yeeloong8089B-NT4/YLSETUP.EXE
   ```
2. **第二级：编译期隔离的单轮 QEMU 故障注入回归**
   - 所有故障注入钩子（如模拟控制器停机超时、SCSI 换卡 `UNIT ATTENTION`、EAPOL 首包发送失败、安装器半途重命名崩溃）必须严格包裹在 `#ifdef NT4_TEST_INJECT` 内，仅在内存盘 `/dev/shm` 临时测试构建中开启，**严禁污染正式发布二进制**。
   - **增量验证纪律**：仅针对本次修改涉及的模块运行单次合并引导验证，避免无意义的重复全量跑批。
3. **第三级：真机核心验收清单**
   - 默认 `M3.2` 同色缓存模式下连续读写 USB 存储、在线切换 EHCI/OHCI、安全弹出、播放音频与录音、WPA2 联网、软关机自动断电全程零蓝屏、零卡死、看门狗 `Storm=0 / Freeze=0`。
