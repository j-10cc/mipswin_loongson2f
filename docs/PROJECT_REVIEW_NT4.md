# NT4 发布前代码检查报告

**2026 年 12 月 4 日最新结论：仍有两项 USB 存储发布阻断。** 当前候选版本、原问题状态与非阻断提示见文末[第二轮整改复核](#第二轮整改复核)。以下为原始审查及 12 月 3 日复核记录。

当前版本建议暂缓正式发布。审查发现 15 项代码问题，其中 9 项列为 P1、6 项列为 P2；另有 1 项缓存设计风险需要专项验证。问题覆盖龙芯 2F 防护、USB DMA 与存储、无线安全、引导兼容性、安装恢复和音频并发。

本报告供后续 Agent 对照源码复核、制定修复方案和记录验收结果。报告中的修复方向不是已经实施的修改，也不替代逐项复核。

## 审查基线与授权边界

| 项目 | 内容 |
| --- | --- |
| 审查日期 | 2026 年 12 月 3 日，Asia/Shanghai |
| 分支 | `NT4` |
| 提交 | `7a43a62a049aae224e8f946997e985a9a5ad917e` |
| 目标 | Yeeloong 8089B，Loongson 2F，Windows NT 4.0 MIPS RTM |
| 入口文档 | `PROJECT_HANDOFF_NT4.md` |
| 发布目录 | `release/Yeeloong8089B-NT4` |
| 方法 | 源码静态审查、发布二进制读取与指令扫描、载荷与校验值核对、相关规范核对 |
| 未完成的验证 | 本轮没有重建，没有运行会写盘的 QEMU 测试，没有执行真机复现或故障注入 |
| 修改情况 | 原审查全程只读；本次仅新增本报告，没有修改实现、发布产物或交接文档 |

用户要求先列出问题，待其确认后再修改实现。生成本报告的授权不等于批准修复代码。后续 Agent 应结合后续对话中的授权执行工作。

所有行号对应以上基线。文件链接使用本次工作区绝对路径；换用其他 checkout 时，以相同仓库相对路径、函数名和基线提交定位。

## 严重程度与证据解释

- **P1**：存在系统稳定性、数据完整性、内存安全或认证完整性风险，建议阻断正式发布。
- **P2**：确定的功能、兼容性或恢复能力问题，建议发布前修复。
- **待验证风险**：能够指出实现未覆盖的条件，但尚未确认当前正常业务路径会触发；不能按已复现故障表述。

下列 R01 至 R15 的源码行为已经检查。其故障后果依据调用路径和接口语义推导，均不宣称本轮已经真机复现。每项验收要求是后续工作，不是已通过的测试。

## 问题索引

| 编号 | 级别 | 范围 | 问题 | 当前状态 |
| --- | --- | --- | --- | --- |
| NT4-R01 | P1 | 2F 防护 | USB 读完成写 Diagnostic 时遗漏 RAS 与 BTB 防护位 | 待复核和修复 |
| NT4-R02 | P1 | USB DMA | EHCI 摘链后未确认硬件回收就复用描述符 | 待复核和修复 |
| NT4-R03 | P1 | 驱动生命周期 | USB 与 Wi-Fi 用固定延时代替线程退出确认 | 待复核和修复 |
| NT4-R04 | P1 | 存储 | 数据短传输及 CSW residue 未纳入成功判定 | 待复核和修复 |
| NT4-R05 | P1 | 存储 | 刷新与安全弹出没有刷新设备写缓存 | 待复核和修复 |
| NT4-R06 | P1 | 无线安全 | 数据接收及 EAPOL 缺少重放保护 | 待复核和修复 |
| NT4-R07 | P1 | 无线安全 | TKIP 组播未校验 Michael MIC | 待复核和修复 |
| NT4-R08 | P1 | 用户态音频 | 录音缓冲区写入与停止重置存在所有权竞态 | 待复核和修复 |
| NT4-R09 | P1 | FAT32 | 文件操作无卷级排他与介质身份绑定 | 待复核和修复 |
| NT4-R10 | P2 | 引导升级 | 每次启动尝试覆盖现有显示 DLL | 待复核和修复 |
| NT4-R11 | P2 | 引导兼容 | 必要挂钩指纹失配后静默继续启动 | 待复核和修复 |
| NT4-R12 | P2 | 安装恢复 | 新文件写入失败仍可能导致旧文件被删除 | 待复核和修复 |
| NT4-R13 | P2 | 音频功能 | WaveOut 暂停和重置没有兑现成功返回的语义 | 待复核和修复 |
| NT4-R14 | P2 | 音频并发 | 多进程共用播放槽而无所有者管理 | 待复核和修复 |
| NT4-R15 | P2 | EC 访问 | 电源与 Wi-Fi 的 EC 索引事务没有共同保护 | 待复核和修复 |
| NT4-V01 | 待验证 | 缓存别名 | PFN 降级未覆盖后续 KSEG0 缓存访问 | 待真机专项验证 |

## 逐项证据与验收要求

### NT4-R01 USB 读完成遗漏 RAS 与 BTB 防护位

**级别：P1。**

位置：[usb8089_msc.h:530](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:530)，函数 `usb_msc_sync_read_caches`。

**证据与影响：**该函数将 `diag_i = 4` 写入 CP0 `$22`，只请求清 ITLB，没有保留其他防护路径使用的 `RAS_DISABLE` 和 `BTB_CLEAR` 位。发布的 `USB8089.SYS` 在 RVA `0x2EB4` 也存在该写入，之前的指令为 `0x24020004`，写寄存器指令为 `0x4082B000`。带 MDL 的 USB 磁盘读取成功后会进入此路径，因此它可能破坏引导器建立的分支预测防护状态，重新暴露后续返回或间接跳转的真机挂死风险。

**修复方向：**统一 CP0 Diagnostic 的写入约定；检查所有运行期写入点，避免某个驱动独立恢复不安全状态。需要依据真实 2F 的寄存器语义核对，不以 QEMU 行为作为充分依据。

**验收要求：**检查新发布二进制中的相关指令；在真机连续读取 USB 文件，并同时进行应用切换、内核调用和显示操作。记录防护状态及长时间运行结果，覆盖缓存模式与安全无缓存模式。

依据：[STLS2F01 手册第 5.18 节](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf#page=69)。手册定义 bit 2 为清 ITLB、bit 1 为清 BTB、bit 0 为禁用 RAS。

### NT4-R02 EHCI 描述符缺少硬件回收确认

**级别：P1。**

位置：[usb8089_hcd.h:1417](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:1417)，`usb_async_reap_all`；[取消路径:1463](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:1463)，`usb_cancel_dev_pipes`；[同步路径:1067](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:1067)。

**证据与影响：**异步 QH 摘链后立即清除 `in_use` 并调用完成回调，取消路径也立即释放槽位。下一次提交会复用同一 QH/qTD。CPU 自旋锁和 `sync` 只能约束软件访问及访存顺序，不能证明控制器已放弃对旧描述符的引用。同步路径虽然发出 Async Advance Doorbell，但轮询约 300 μs 后即使未得到确认也继续执行。

**触发条件：**Wi-Fi 连续接收并在回调中重新提交、端点取消、拔插，以及控制器回收响应较慢的情况。可能出现旧 DMA 与新描述符相互干扰、传输停滞或错误数据。

**修复方向：**为摘链与回收建立独立状态；异步调度应在握手确认后复用，超时必须有受控的停止或复位恢复。周期调度也需要采用对应的停止与安全回收规则，不能把异步 Doorbell 直接套用于周期链。

**验收要求：**在同步传输、Wi-Fi 异步流量和 HID 同时运行时反复取消与拔插；注入 Doorbell 不响应或延迟响应，确认描述符不会提前重写，错误会向上返回。

依据：[EHCI 规范第 4.8.2 节](https://www.intel.com.br/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf#page=83)。

### NT4-R03 驱动卸载没有等待线程真正退出

**级别：P1。**

位置：[usb8089.c:457](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:457)，`Usb8089Unload`；[rtl8187b.c:1806](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b.c:1806)，`Rtl8187Halt`。

**证据与影响：**USB 设置停止标志后只等待 60 ms，就释放 DMA、MMIO 和设备对象；Wi-Fi Halt 对应等待 80 ms。创建线程后关闭了返回句柄，没有保存可用于等待线程退出的引用或等效退出确认。USB 枚举的延时和控制传输可超过此等待时间。仍在执行的线程可能访问已释放资源，或者在驱动卸载后继续执行其代码。

**修复方向：**建立可等待的退出协议；先阻止新工作，再取消或排空传输，等待线程结束，最后释放资源。同步处理定时器、ISR 排队的 DPC 和外部回调，不能把取消定时器等同于所有回调均已结束。

**验收要求：**分别在空闲、枚举延时、USB 传输超时、无线扫描和接收期间停止服务；验证资源释放严格晚于最后一次线程及回调访问。检查使用的等待 API 与 NT4 MIPS 导出兼容，不直接引入较新 Windows 才有的 DDI。

依据：[Microsoft 驱动资源释放说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/releasing-driver-allocated-resources)。

### NT4-R04 存储短传输可能被报为完整成功

**级别：P1。**

位置：[usb8089_msc.h:165](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:165)，`usb_msc_exec_scsi`；[上层累计路径:238](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:238)，`usb_msc_rw_blocks_locked`。

**证据与影响：**数据阶段的实际长度没有保留到完成判定；数据阶段失败后继续接收 CSW，状态变量被覆盖。CSW 只检查签名、Tag 和状态，没有处理 `dCSWDataResidue`。上层按完整请求长度累计已完成扇区。遇到短包或有效 CSW 携带非零 residue 时，读取可能把未更新的尾部数据交给文件系统，写入也可能错误报告完整成功。

**修复方向：**分别记录传输状态、实际长度和 CSW residue；按 SCSI 命令的长度语义判定。READ/WRITE 的完整块请求必须拒绝未完成的数据量；INQUIRY 等允许可变长度响应的命令不能机械要求固定满长。

**验收要求：**覆盖完整成功、短数据加成功 CSW、非零 residue、STALL、超时、错误 Tag 和非法 residue；确认不会把未传输的数据报为有效数据。

依据：[USB Mass Storage BOT 规范](https://www.usb.org/sites/default/files/usbmassbulk_10.pdf#page=20)。

### NT4-R05 刷新和安全弹出没有保证设备数据落盘

**级别：P1。**

位置：[usb8089.c:416](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:416)，`Usb8089FlushShutdown`；[WRITE 命令构造:223](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:223)；[弹出界面:1990](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylpanel.c:1990)。

**证据与影响：**FLUSH 和 SHUTDOWN 直接返回成功。WRITE(10) 的 FUA 为零，没有对应的 `SYNCHRONIZE CACHE`；弹出主要修改软件状态和盘符。带易失写缓存的 USB 硬盘或桥接设备可能在数据尚未落盘时已经返回写成功，因此界面提示安全弹出后立即拔除仍有丢失数据的风险。

**修复方向：**让文件系统刷新、裸盘写入后的刷新、弹出和关机最终执行设备级同步；传播失败，明确处理不支持同步命令的设备。界面只有在完整流程成功后才能报告安全弹出。

**验收要求：**使用启用写缓存的设备或可观测命令的测试设备，确认收到同步命令；注入同步失败时不能继续宣告成功。覆盖 FAT16 文件系统路径和 FAT32 裸写路径。

依据：[SCSI 命令手册关于 FUA 与写缓存的说明](https://www.seagate.com/files/staticfiles/support/docs/manual/Interface%20manuals/100293068j.pdf#page=252)。

### NT4-R06 无线接收与握手缺少重放保护

**级别：P1。**

位置：[rtl8187b_crypto.h:598](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b_crypto.h:598)，`r8187_ccmp_decrypt`；[rtl8187b.c:870](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b.c:870)，`wifi_handle_eapol`。

**证据与影响：**CCMP 从帧中提取 PN 用于解密，但没有保存并比较接收 PN；EAPOL 的 Replay Counter 被复制到回复中，没有相应重放状态检查。有效旧密文仍可以通过 MIC，旧握手或组密钥消息也可能再次被接受。认证标签验证成功不意味着消息是新的。

**修复方向：**实现按密钥及相应接收优先级维护的重放状态，在认证成功后更新；建立明确的握手阶段、重传和重装密钥规则。合法重传不能误触发密钥或计数器重置。

**验收要求：**在隔离测试网络重放已经接收的有效 CCMP 帧和旧 EAPOL 消息，确认不会重复上送数据或回滚密钥；同时覆盖合法握手重传、GTK 更新和重新连接。

参考实现：[Linux mac80211 无线认证与重放状态处理](https://raw.githubusercontent.com/torvalds/linux/master/net/mac80211/wpa.c)。

### NT4-R07 TKIP 组播没有验证 Michael MIC

**级别：P1。**

位置：[rtl8187b_crypto.h:719](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b_crypto.h:719)，`r8187_tkip_decrypt_group`。

**证据与影响：**代码只验证 CRC32，随后直接返回 `no_icv - 8`，把 8 字节 Michael MIC 当作尾部丢弃，没有验证它。CRC32 不能替代消息认证。使用 TKIP 组播的混合模式 AP 会进入这条缺失完整性检查的接收路径。

**修复方向：**实现完整 Michael 校验和失败处理；若暂不实现，应拒绝该密码套件并向用户报告不支持，不能继续宣称完整支持该模式。与 R06 的重放保护分别验收。

**验收要求：**构造 CRC 正确但 Michael MIC 错误的受控测试输入，必须拒绝上送；正常组播、错误 MIC 和重放分别有可观察结果。

参考实现：[Linux 的 Michael MIC 验证](https://raw.githubusercontent.com/torvalds/linux/master/net/mac80211/wpa.c)。

### NT4-R08 录音缓冲区归还与写入竞态

**级别：P1。**

位置：[nt4_cs5536ac_dll.c:1180](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1180)，`wid_worker_thread`；[重置路径:1393](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1393)，`widMessage`。

**证据与影响：**工作线程取出 `q_head` 后立即释放锁，在锁外继续写 `hdr->lpData`。STOP 或 RESET 可以同时移除该缓冲区并发出完成通知。应用收到通知后可释放或重用缓冲区，而工作线程仍持有旧指针，形成释放后使用，也可能重复发送完成通知。外层检查 `capturing` 不能保护已进入的填充循环。

**修复方向：**明确排队、正在填充、已经归还三种所有权状态；停止和重置必须与正在填充的访问同步。完成回调应在适当解锁后调用，避免引入回调重入死锁。

**验收要求：**在填充中反复执行停止、重置、关闭；应用收到回调后立即释放或重用缓冲区。检查无归还后写入、重复回调或关闭后线程访问，并覆盖回调重入。

### NT4-R09 FAT32 文件操作缺少卷级排他和介质绑定

**级别：P1。**

位置：[ylpanel_backend.h:591](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylpanel_backend.h:591)，`yl_fat_alloc_clus`；[文件写入:850](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylpanel_backend.h:850)；[usb8089_defs.h:394](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_defs.h:394)，`USB8089_RAW_IO_HDR`。

**证据与影响：**读取空闲 FAT 项和写入占用标记是不同 IOCTL。内核的槽位锁只覆盖单次请求，没有覆盖完整文件操作。请求头只指定槽位，不携带设备代次或介质身份。两个控制面板，或控制面板与 USBCTL 并发写入时，可同时选择同一空闲簇，产生交叉链接。换盘后，旧操作的后续写入或回滚也没有身份约束。

**修复方向：**为所有写客户端提供共同的卷级排他机制，并在整个操作中绑定介质身份；身份变化后禁止继续写入或向新介质执行旧回滚。只给单个 GUI 进程加锁不足以解决跨进程问题。

**验收要求：**两个客户端并发上传，核验文件哈希和 FAT 链无交叉；在分配、数据写入、目录提交和回滚阶段分别模拟移除或换盘，确认新介质不被旧事务修改。

### NT4-R10 引导器尝试覆盖现有显示 DLL

**级别：P2。**

位置：[nt4-boot.c:430](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:430)，`nt4_apply_8089b_registry_fixes`。

**证据与影响：**`ZwCreateFile` 使用 `CreateDisposition=5`，即 `FILE_OVERWRITE_IF`，不符合交接文档所述的缺失时注入。该路径每次启动都会尝试执行；写入状态和实际字节数也未检查。更新显示 DLL 而保留旧 ELF 时，新 DLL 可能被旧嵌入版本覆盖；写入失败可能留下截断文件，后续仍尝试加载。

**修复方向：**明确引导器与安装器的版本管理职责，只在约定条件下注入；检查文件写入完整性，并避免损坏现有可用文件。

**验收要求：**覆盖文件缺失、已存在同版、已存在新版、只读或占用、磁盘空间不足和写入失败。确认升级后重启不会被旧 ELF 静默降级。

依据：[ZwCreateFile 的覆盖语义](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-zwcreatefile)。

### NT4-R11 必要补丁失配后继续引导

**级别：P2。**

位置：[nt4-boot.c:913](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:913)，pre-IoInit 挂钩；同函数中的 Phase1 显示挂钩。

**证据与影响：**原始指令不匹配时，仅跳过该挂钩并继续安装其他补丁。pre-IoInit 路径承担 System PTE 危险虚拟地址区封锁等工作，缺失它会使后续引导失去必要保护。前面的 timestamp、entry 和 checksum 字段比较不等同于计算并验证整个文件内容，不能保证这些位置必然匹配。

**修复方向：**区分必要补丁与可选诊断挂钩；在修改任何位置之前完整验证必要条件。失败时明确拒绝该内核或 HAL 组合，不留下部分补丁生效的继续引导状态。

**验收要求：**在隔离镜像中只改变必要挂钩的一条指令并保留头字段，确认在交接内核前明确失败；正常支持的 UP、MP 安装路径及缓存模式仍能启动。不得因此放宽对未知 Service Pack 或其他内核版本的检查。

### NT4-R12 安装失败可能连带删除旧文件

**级别：P2。**

位置：[ylsetup.c:486](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylsetup.c:486)，`move_existing_aside`；[写入路径:500](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylsetup.c:500)，`write_verified_buf`。

**证据与影响：**旧文件先被改名为 `.old` 并安排重启删除，然后才创建和写入新文件。新文件创建失败、磁盘满或短写时，没有恢复旧文件，也没有撤销待删除安排。一次升级失败因此可能造成原本可用组件丢失。此外，多处服务和注册表操作错误未进入最终安装成功判定。

**修复方向：**先写入并验证临时文件，再执行可恢复替换；只有新版本安装完成后才清理旧版本。安装结果应包含文件、服务和必要注册表配置的真实状态。

**验收要求：**分别在创建、写入、刷新、替换和服务配置阶段注入失败；重启后旧版本仍可恢复，失败不能报告为全部安装成功。覆盖文件正在使用的情况。

### NT4-R13 WaveOut 暂停和重置未执行实际控制

**级别：P2。**

位置：[nt4_cs5536ac_dll.c:1083](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1083)，`wodMessage`。

**证据与影响：**PAUSE 直接成功返回；RESET 只清除 `bytes_written`，没有停止 DMA、清理待播数据或重置实际流状态。应用暂停或停止后仍可能继续播放，后续位置和排队估算也可能与硬件不符。

**修复方向：**建立一致的播放、暂停、重置和重新开始状态；由硬件位置或受控的流进度维护计数，确保成功返回兑现 API 语义。

**验收要求：**测试先暂停再提交数据、播放中暂停再恢复、重置后立即播放另一段声音；检查音频输出、完成通知和位置报告。

依据：[Microsoft WaveOut 控制语义](https://learn.microsoft.com/en-us/windows/win32/multimedia/stopping-pausing-and-restarting-playback)。

### NT4-R14 多进程音频没有播放槽所有者管理

**级别：P2。**

位置：[nt4_cs5536ac_dll.c:399](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:399)，共享打开音频设备；[内核播放管理:610](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac.c:610)。

**证据与影响：**`g_wod.in_use` 只能限制当前进程，设备允许共享打开，各 WaveOut 客户端均使用 `sid=0`。内核只有全局位掩码，没有按文件句柄记录所有者或引用计数。两个进程可同时向同一流写入，其中一个关闭时会清除另一方仍在使用的播放位，甚至停止并清空 DMA 环。

**修复方向：**选择并明确跨进程独占策略，或者实现真正的客户端流分配与混音。关闭及进程异常退出只能释放该客户端拥有的状态。

**验收要求：**两个播放器同时打开、交错写入和先后关闭；终止一个进程后，另一进程行为应符合明确的独占或混音契约。另测 WaveOut 与 MIDI 并行使用。

### NT4-R15 EC 索引事务没有共同串行化

**级别：P2。**

位置：[ylpower.c:93](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/ylpower.c:93)，`ec_read` 与 `ec_write`；[rtl8187b_hw.h:62](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b_hw.h:62)，`ec_raw_read` 与 `ec_raw_write`。

**证据与影响：**两个驱动都直接分步写 EC 地址高字节、低字节，再读写数据，没有共同锁或等效的事务保护。单核线程也可能在这些步骤之间被抢占。另一驱动修改索引后，原线程继续访问的将是错误地址。`sync` 不保证整笔事务不可打断。

**修复方向：**统一 EC 访问入口或提供所有访问者共同遵守的短事务保护；检查允许的 IRQL、延时以及异常退出路径。两个驱动各自加互不相关的锁不能解决跨驱动问题。

**验收要求：**并发刷新电源状态、调节亮度、切换无线射频；用可观测寄存器访问或受控抢占验证地址与数据配对。该问题涉及复用的 `nt-toolchain` 文件，修复方案还必须满足 NT3.51 边界要求，必要时使用 NT4 独立实现。

## 需要专项验证的缓存设计风险

### NT4-V01 PFN 降级没有自动约束后续 KSEG0 访问

位置：[nt4-entry.S:367](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-entry.S:367)，`m3_promote_pfn_uncached`；[KSEG0 缓存设置:970](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-entry.S:970)，`m3_switch_k0_cached`。

**已知事实：**PFN 位图和降级逻辑控制 TLB 映射；KSEG0 在缓存模式下仍全局使用 CCA=3。已有 CCA=2 映射命中 TLB 时，不会再次执行降级路径中的刷新。2F 的 CCA=2 访问绕过缓存，不能自动观察仅在缓存中存在的新写入。

**待证明的条件：**同一物理页在已经有存活 CCA=2 别名的情况下，是否仍可能被内核或受支持驱动通过 KSEG0 访问。本轮没有确认当前正常业务已触发这一序列，因此该项不计入 15 项已定位代码问题，也不宣称已有真机数据损坏。

**验证要求：**在专用测试环境对同一 PFN 建立受控映射：先触发 CCA=2 降级，再通过 KSEG0 修改，保持映射热驻留后读取别名；反向写入和读取也应覆盖。重复上下文切换、映射撤销和 PFN 回收。若可触发，必须修正访问策略；若依赖某种约束排除，则记录约束及所有相关路径的证据。

验收前不能把“首次降级前刷新”当作“之后所有别名访问均一致”的证明。依据：[2F 手册第 4.5 节](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf#page=52)。

## 已执行检查的结果与范围

| 检查 | 结果 | 结果能够证明的范围 |
| --- | --- | --- |
| NT3.51 保留目录与基线比较 | 无差异 | 指定路径相对 `9b11383` 未被此次 NT4 提交改变 |
| 发布目录 SHA256SUMS | 31 项全部通过 | 文件与当前清单一致，不代表功能正确或来源安全 |
| 发布 PE 函数指令扫描 | 16 个 PE 均通过 | `.pdata` 描述的函数范围内，未出现门禁列出的零字和禁用访存 opcode |
| GUI 栈提交值读取 | YLPANEL 与 YLSETUP 均为 131072 字节 | PE 头设置符合交接约定，不证明所有调用链的栈使用安全 |
| 安装器载荷验证 | 21 项解压或重建后 CRC 与长度通过 | 包内数据完整性；与对应外置发布文件或中文支持文件逐字节一致 |
| 嵌入显示 DLL 比较 | 与发布 SM712FB.DLL 一致 | 当前生成头中的字节与发布 DLL 一致 |
| USB Diagnostic 指令核对 | 在发布 SYS 中确认写入 4 | R01 并非仅存在于未发布源码 |
| 原审查结束时工作区 | 干净 | 审查未修改仓库；新增本报告是后续单独授权的文档工作 |

PE 扫描按异常目录解析函数起止地址，再将 RVA 映射到文件偏移，逐条读取 32 位指令。检查零字及 opcode `26, 27, 34, 38, 42, 44, 45, 46, 53, 55, 61, 63`，覆盖 LDL、LDR、LWL、LWR、SWL、SDL、SDR、SWR、LDC1、LD、SDC1、SD。该结果不覆盖未被函数表描述的区域、运行期生成代码或操作系统原版模块，也不能验证缓存状态及 DMA 生命周期。

原审查使用的边界与清单检查命令如下；在仓库根目录执行。

```sh
git diff 9b11383 -- nt-toolchain arc/Makefile 'arc/pmon-*' build-all.sh release/Yeeloong8089B-NT351 PROJECT_HANDOFF.md
(cd release/Yeeloong8089B-NT4 && shasum -a 256 -c SHA256SUMS)
git status --short
```

本轮没有执行 `build-nt4.sh`，因此没有独立验证可复现重编译，也没有重新执行构建过程中的重定位和异常展开校验。现有哈希或打包成功不能代替这些检查。

## 后续修改与关闭问题的要求

建议先处理 R01、R02、R03，并推进 V01 的验证；随后处理存储完整性、无线安全和录音内存安全，再处理引导、升级及其他功能问题。R02 与 R03、R04 与 R05、R06 与 R07 分别存在关联，但验收不能互相替代。

后续 Agent 对每一项应补充以下记录，不应仅用“已修复”关闭：

| 字段 | 需要记录的内容 |
| --- | --- |
| 问题编号 | 保留 NT4-Rxx 或 NT4-V01，便于对应原始证据 |
| 复核结论 | 确认、部分确认或排除；排除时给出调用路径或硬件语义证据 |
| 修改提交 | 实际提交及受影响文件，不覆盖原审查基线 |
| 修复说明 | 所有权、状态或错误处理如何改变，是否影响 NT3.51 边界 |
| 测试证据 | 环境、构建和镜像版本、测试步骤、结果及日志位置 |
| 产物一致性 | 外置驱动、安装器载荷、嵌入 DLL、生成头和清单是否同步 |
| 遗留限制 | 尚未通过的真机项目、设备兼容限制及不能承诺的行为 |

关闭 P1 需要针对触发条件的证据。QEMU 可以验证协议、状态机和故障路径，但不能单独排除 2F 缓存、分支预测和真实 DMA 时序问题。所有修改还应重新核对英文界面保留、中文显示支持范围、NT4 API 兼容和原有 NT3.51 隔离约束。

## 整改复核

**结论：继续暂缓正式发布。** 整改覆盖了原报告的 16 个编号，但代码仍存在提前复用或释放 USB DMA、真实换卡后继续按旧介质写入、EC 共享锁与仿真缓存重叠，以及正式驱动保留故障注入等问题。QEMU 台账中的通过结果按其记录保留，不能覆盖下列不同的失败路径。

| 项目 | 复核基线 |
| --- | --- |
| 日期 | 2026 年 12 月 3 日，Asia/Shanghai |
| 分支与版本 | `NT4`，HEAD `717ccafe2f08e5d358b91cfef99a4a12dc0e363b`，整改提交 `504c7ba7e0061e736b5af6b6e70971fa34a1c0d4` |
| 整改台账 | [PROJECT_REMEDIATION_NT4.md](/Users/chengyiqun/Documents/Project/loongson_support/PROJECT_REMEDIATION_NT4.md) |
| 证据范围 | 对照源码与发布文件进行独立静态复核。四批 QEMU 数据来自台账。当前可访问的工作区未找到对应的原始 JSON 和测试程序，本轮未重跑 QEMU 或真机测试。 |

### 原问题复核结果

| 编号 | 复核结果 | 当前证据与遗留项 |
| --- | --- | --- |
| R01 | 已核对源码及机器码，待真机 | USB 读后写入值为 `7`。新版 SYS 的实际 RVA 为 `0x2F24`，台账写的是旧位置 `0x2EB4`。独立扫描也确认 ELF 中的 57 处 Diagnostic 写入设有低两位。 |
| R02 | 部分修复，仍阻断 | 有回收状态和硬件握手，但握手代次与实际覆盖范围不一致，OHCI 仍有按软件时间放行路径。见 F01。 |
| R03 | 部分修复，仍阻断 | 正常路径引用并等待系统线程。控制器停机超时、线程引用失败及已排队 DPC 未闭合。见 F02。 |
| R04 | 原短传输问题已核对修复 | BLOCK 读写要求数据阶段成功、实际长度完整、residue 为零。允许短响应的查询按有效长度消费。真实换卡和重试属于 R09，见 F05。 |
| R05 | 部分修复，仍阻断 | 已实际下发 `SYNCHRONIZE CACHE(10)`。不支持命令的设备仍会被直接承诺已安全落盘。见 F06。原版已有 FLUSH/SHUTDOWN 分发表项，但实现为空操作。 |
| R06 | 核心修复已核对，AP 互通待补 | CCMP/TKIP 接收计数只在认证后更新。EAPOL 有单调检查和现役／暂存 PTK。台账测试覆盖递增 Replay Counter 的 Msg 3 重传。真实 AP 的重连、密钥轮换和响应发送失败仍需测试。见 F11。 |
| R07 | 原 MIC 缺失已核对修复，待真机 | 已要求 32 字节 TKIP 组密钥，并在上送前验证 Michael MIC。实际混合模式 AP 与长时间组播仍待复验。 |
| R08 | 原缓冲区归还竞态已核对修复 | 工作线程在同一锁内填充并摘除活动缓冲，停止／重置也以该锁管理所有权。真机录音待验，快速重启录音的会话边界见 F12。 |
| R09 | 部分修复，仍阻断 | 文件操作持有按 FILE_OBJECT 绑定的租约，驱动验证已知介质代次。真实换卡的错误处理仍可让旧请求跨代重试。见 F05。 |
| R10 | 部分修复 | 正常有效文件不再被覆盖，有临时文件和完整写入检查。检测失败与损坏仍混在一起，SM712 回退路径待真机验证。见 F08。 |
| R11 | 原 UP 挂钩静默跳过已修复，预检仍有缺口 | PRE_IOINIT 和 PHASE1 失配现在会拒绝引导。HAL 查验偏移仍小于硬编码覆盖范围。见 F07。 |
| R12 | 部分修复 | 有暂存、CRC 与延后清理。替换回滚失败未处理，多步改名存在断电窗口。见 F10。 |
| R13 | 部分修复 | 已有暂停、继续和重置命令。位置统计仍是软件估算，写入错误及 WaveOut 与 MIDI 共存时的重置仍有缺口。见 F09。 |
| R14 | 原多进程共用槽位问题已核对修复 | 驱动按 FILE_OBJECT 校验播放／录音归属，CLEANUP 只释放所属流。并行混音的控制语义属于 R13。 |
| R15 | 部分修复，仍阻断 | 两个驱动改用同一个锁，NT3.51 共享源未改动。锁的物理地址与仿真缓冲重叠。见 F03。 |
| V01 | 已加固，仍待真机证明 | 已确认 UP／MP 对锁页及 HyperSpace 的快捷路径改走 PTE，并为单页内核池增加 PFN 回收挂钩。仍须证明真实缓存的双向一致性及回收时旧别名已失效。F03 已确认存在一处新的缓存／无缓存物理重叠。 |

### 待处理问题

#### NT4-F01 P1 USB 描述符仍可能提前复用

EHCI 在已有 Doorbell 未确认时允许继续摘链并递增 `async_reclaim_gen`，收到旧 IAA 后却将 **当时最新** 的代次整批视为已确认。这会释放发出该 Doorbell 后才摘链的 QH，包括另一个完成或取消的异步管道。同步等待也接收同一个全局代次，不能补上这层保证。OHCI 另有仅凭两个软件 reaper tick 放行的分支，即使控制器帧号未推进且周期调度仍开着。模式切换也会清空槽位状态，并且没有获取各控制器的 `xfer_lock` 来串行化剩余同步 I/O。

记录发 Doorbell 当下覆盖的最高代次，确认后只释放这一批，剩余代次另发 Doorbell。控制器停滞时必须确认硬件已停，再重新初始化或复用。验收应覆盖两次交错摘链、OHCI 帧号冻结以及同步传输途中切换模式，检查相应 DMA 地址仍被保留。

[EHCI 回收确认](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:928) · [异步摘链](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:1764) · [OHCI 回收](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:909) · [模式切换](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_hcd.h:2618) · [EHCI 规范 4.8.2](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf#page=83)

#### NT4-F02 P1 卸载没有保证硬件和所有后台执行活动停止

USB 卸载等待 EHCI `HCHalted` 约 10 ms 后，无论是否观察到停机位均释放 DMA 内存。OHCI 只发 RESET 并固定等 200 μs。对未停的控制器，内存归还后仍可能被 DMA 使用。另有两条软件收尾缺口：USB 和 Wi-Fi 均忽略线程对象引用失败并关闭最后一个线程句柄。USB 的计数只覆盖已经进入的 DPC，停机仍用 15 ms 延时跨过已排队但尚未进入的回调。

验收应包含永久停机超时、线程引用失败和 ISR/DPC 排队边界，确认控制器无法证明停机时仍保留 DMA，且驱动映像卸载前没有后续执行入口。

[USB 卸载](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:701) · [USB 线程创建](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:884) · [Wi-Fi 线程创建](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b.c:2169) · [驱动资源释放要求](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/releasing-driver-allocated-resources)

#### NT4-F03 P1 EC 共享锁与仿真缓冲占用同一物理地址

`NT4_EC_SHARED_DIAG` 从无缓存地址 `0xa02ff200` 开始。前 64 字节之后的 `sim_regs[0x400]` 占物理区间 `[0x002ff240, 0x002ff640)`。通过 KSEG0 访问的自旋锁位于物理地址 `0x002ff400`，正落在 `sim_regs[0x1c0..0x1c3]` 内。启用诊断方式会在持锁时清整个数组，向同一物理锁字使用无缓存写入。CCA=2 下直接覆盖锁存储，CCA=3 下则形成缓存与无缓存别名的同步风险。这是固定布局错误，具体真机表现仍需验证。

分离物理区间，集中定义常驻页布局并检查区间与缓存行边界。发布驱动中应移除能写仿真区的测试入口，见 F04。重新核对 KSEG0 与 KSEG1 的访问清单，并在两种缓存模式验证共享锁。

[地址与结构定义](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_ec_lock.h:22) · [持锁清零](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_ylpower.c:232) · [引导初始化](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-diag.c:271)

#### NT4-F04 P1 正式驱动保留可改变设备状态的故障注入

USB 管理设备提供可修改全局故障规则及介质代次的 IOCTL，YLPOWER 的诊断 IOCTL 可切换 EC 仿真值和改变事务延时。两处 IOCTL 的访问字段均为 `FILE_ANY_ACCESS`，分发前未见测试构建或固件环境检查。具备设备句柄的调用者即可改变正常设备路径。USB 测试回复另有输出初始化缺口：本地 `req` 被清零，但返回的共享缓冲只填写后四个计数器，却报告整个结构；短输入时首部可能返回未初始化的内核缓冲内容。实际非管理员可访问性未在 NT4 上验证。

将会改变设备状态的注入入口限于独立测试构建，生产镜像保留只读遥测时应清零完整输出并核对接口访问控制。验收检查正式二进制的分发路径无状态注入，并验证所有成功输出字段已初始化。

[USB 注入分发](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:418) · [USB 输出结构](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_defs.h:421) · [电源诊断分发](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_ylpower.c:223)

#### NT4-F05 P1 读卡器报告换卡后旧写请求可能重试

RAW_WRITE 只核对内存中的 `media_id`。物理读卡器保持连接时，更换 SD 卡不会必然触发 USB 热拔出。块读写在失败后读取 sense，如果新卡报告 `UNIT ATTENTION`（sense key `0x06`），这里既不作废介质身份也不终止，而是用旧的 LBA 重试。一旦该报告被消费，下一条 WRITE 可以作用于新卡。台账的测试直接改变软件代次，覆盖的是另一条路径。

发生介质变更或介质身份不确定时，先使旧代次失效，再终止在途的旧事务。应在读卡器仍然连接、无主动 RESCAN、目标报告换卡的情况下，验证旧写入和回滚都不会触及第二张卡。

[RAW_WRITE 检查](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089.c:510) · [块 I/O 重试](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:396) · [主动探测时的 Unit Attention 处理](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:510)

#### NT4-F06 P1 不支持同步命令不能证明已落盘

设备拒绝 `SYNCHRONIZE CACHE(10)` 并返回 `ILLEGAL REQUEST`，驱动便清除 `dirty_writes` 并返回成功。命令不支持或字段不接受并不证明设备无易失缓存。若桥接器吞掉同步命令，曾经写入的扇区仍可能没落盘，而界面已允许安全拔盘。

只有在确知设备没有易失写缓存、采用可验证的其他持久化方式，或同步成功时才可作出安全弹出承诺。用具有写缓存且拒绝该命令的介质或桥接器验证失败传播。台账把不支持视为成功的用例应改为覆盖缓存能力已知和未知两种情况。

[同步结果处理](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/usb8089/usb8089_msc.h:342) · [SCSI 同步命令说明](https://www.seagate.com/files/staticfiles/support/docs/manual/Interface%20manuals/100293068h.pdf#page=178)

#### NT4-F07 P2 HAL 指纹没有覆盖全部固定写入

`verify_hal8089b` 校验一组抽样偏移，而 `hook_common_hal` 会覆盖更多位置。例子包括缓存入口 `+0x55c/+0x564`、PCI 入口 `+0x16c8/+0x18e0` 和多个 `+0x1dxx` 入口。大多数已列项也只校验首字，而替换写两个字。对偏移相同、抽样字一致但其他位置不同的定制 HAL，现有预检仍可能误通过。台账的两次单指令失配测试只验证了选取的内核站点。

从同一受信任的补丁清单生成校验和写入，覆盖所有必要站点及实际覆盖字，或校验支持镜像的强指纹。增加 HAL 站点失配后无补丁写入的测试，继续保留已知 RTM 限定。

[HAL 写入函数](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:818) · [HAL 预检](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:965)

#### NT4-F08 P2 显示回退保留了未经真机确认的帧缓冲路径

存在性检查把共享冲突、读取失败、超出固定 PE 头读取窗口和明确截断都归为同一种 `false`。对前三类结果也会尝试部署内嵌版本。回退时只改 SM712 的 `InstalledDisplayDrivers` 为原版 `framebuf`。如果 SM712 已在 IoInit 阶段加载，这不会自动改用 VGA 设备，可能使原版 GDI 直接访问 SM712 PCI 显存，避开项目为 2F 设计的影子表面。台账的 QEMU 满盘启动无法排除这条路径在真机上的显示和总线风险。

区分缺失、确认损坏和无法判断，明确回退时选择的实际视频设备。在已装 SM712 的 8089B 上触发满盘或文件不可读并冷启动，确认实际使用的设备、驱动和显存访问路径。

[文件有效性判定](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:333) · [回退注册表写入](/Users/chengyiqun/Documents/Project/loongson_support/arc/nt4-boot.c:590)

#### NT4-F09 P2 WaveOut 的位置与完成状态仍可能超前

工作线程在驱动写入前增加 `played_client_bytes` 与 `dma_bytes_sent`，而后忽略写入返回值。所谓 DMA 进度由 `GetTickCount` 推算。因此写失败或真实硬件停顿时，位置仍会前进，最终可以报告完成。有 MIDI 同时运行时，RESET 只调整游标，已混入共享环的旧 Wave 样本没有被移除。

让回报以确认写入的样本和硬件消费位置为依据，明确共同混音时的暂停和重置行为。验收涉及写失败、硬件停顿和 MIDI 与 WaveOut 并行重置。

[位置估算](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:911) · [写入与计数](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1033) · [混音时的 RESET](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac.c:836)

#### NT4-F10 P2 安装器回滚失败时没有恢复正式路径的机制

文件替换分两次改名。第一步移走正式路径后，如果进程异常退出，系统上只有旧备份与暂存文件。若第二步失败，`MoveFileW(bak_path, abs_dst)` 的结果也被忽略。当前故障注入只模拟替换失败且回滚成功，不能证明任一步失败后正式路径必然有完整文件。备份仍可能存在，但调用者没有得到恢复路径。

至少需要检查回滚并报告备份位置，提供下一次运行时的恢复逻辑。验收应覆盖两次改名间中断和恢复改名失败，并检查运行中的旧版本与重启后的文件状态。

[暂存替换及回滚](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/gui/ylsetup.c:544)

#### NT4-F11 P2 WPA2 握手未处理响应发送失败

Msg 3 通过认证后，代码先更新 EAPOL Replay Counter，再发送 Msg 4；发送失败也继续安装 PTK 并报告 CONNECTED。Group Msg 1 的响应也未检查发送结果。AP 若未收到响应，双方的连接状态可能不一致；相同计数的重送仍会在最初的单调检查处被拒绝。台账覆盖的是计数递增且确认回复成功的重传。

把响应失败纳入状态机，分别验证短暂发送失败、合法重传和恢复后的连接状态，同时保留同一密钥不能再次安装或重置 PN 的约束。

[Msg 4 提交与连接状态](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b.c:1101) · [组密钥回复路径](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/wifi/rtl8187b.c:1167)

#### NT4-F12 P2 快速重置再启动可能混入上一轮录音

工作线程在锁外执行 `REC_READ`，随后只凭当前 `capturing` 状态决定是否填充。若线程取得旧样本后被调度出去，应用可以先 RESET 再 START，恢复为 `capturing=TRUE`。旧样本随后会被填入新队列。此处是会话边界问题，原报告的缓冲区归还后写入窗口已由锁保护。

给在途读采样绑定录音代次，停止及重置使上一代失效。测试应在采样读取与落入用户缓冲之间插入暂停，执行 RESET、提交新缓冲和 START，确认新缓冲只含新会话样本。

[录音读取和写入边界](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1388) · [录音重置](/Users/chengyiqun/Documents/Project/loongson_support/tools/nt4/nt4_cs5536ac_dll.c:1652)

### 本轮独立验证

- 发布目录 31 项 SHA256 全部通过，ZIP 的 32 个文件（含清单）逐字节等于发布目录。ZIP、回归 USB 镜像及安装镜像的 SHA256 与整改台账一致。
- 两份镜像中的 `NT48089B.ELF` 和 `YLSETUP.EXE` 均与发布目录对应文件逐字节一致。镜像核对只读。
- 安装器 21 个载荷经解压／重建、长度及 CRC 校验后，逐字节匹配外置发布文件或中文支持文件。USB 导出参考 SYS 与发布 SYS 相同，显示 DLL 的生成头、实际 ELF 内嵌内容和外置文件相同。
- 独立解析 16 个 PE 的 `.pdata` 函数范围，禁止的零字及访存指令均未发现。ELF 中扫描 14,323 个可执行指令字，未发现零字，57 处 `mtc0 $22` 均通过前序立即数检查。该检查核对的是发布二进制与已知编码形式。
- NT3.51 保留目录与 `9b11383` 的边界比较无差异。复核未执行全量重编译。

发布前优先关闭 F01–F06，并用对应场景补齐测试。其后在真实 8089B 上执行 R01 和 V01 的缓存压力用例、USB 热插拔与落盘、SM712 回退以及音频和 EC 并发回归。整改台账可以保留原 QEMU 结果，并新增本次未覆盖的用例与对应构建版本。

## 第二轮整改复核

**2026 年 12 月 4 日结论。当前候选可用于 8089B 试验与回归，仍有两项 USB 存储问题阻断正式发布。** 一项涉及 OHCI 同步传输超时后的 DMA 描述符复用，另一项涉及仍有写入活动时向用户报告安全弹出。其余边缘兼容性和验证证据问题列为提示，允许在知悉限制的情况下延期处理。

复核基线为 `NT4` 分支 `936af699d1a9bafd2f38e7ae31a28f0d7707b61c`，代码整改提交为 `69bf630`。上一轮记录保留供追踪。本轮对照整改台账、源码、测试代码、归档结果与发布二进制，未重新运行 QEMU 或 8089B。归档的 `ALL_PASS=1` 来自启用 `NT4_TEST_INJECT` 的测试构建。 [整改台账](PROJECT_REMEDIATION_NT4.md#L293) · [归档 QEMU 结果](nt4-f01-f12-results.json) · [宿主验证脚本](../src/tools/nt4/verify_f01_f12_nt4.py)

### 上一轮问题状态

| 编号 | 本轮复核结果 |
| --- | --- |
| F01 | EHCI IAA 已按发出 Doorbell 时的目标代次确认。OHCI 周期管道取消后的回收与模式切换也已加固。OHCI **同步**控制和批量路径仍有 G01。 |
| F02 | 已核对正常卸载等待线程、队列屏障和停机证明。线程引用失败先等句柄，停机证据不足则保留 DMA 内存。极端故障后需重启以收回这部分内存，可接受。 |
| F03 | 已核对正式版 EC 诊断区与自旋锁物理区间分离，测试版仿真缓冲也不覆盖锁。归档宿主计数字段标错，见 G03。 |
| F04 | 已核对 USB 故障注入、EC 仿真写命令和安装器故障令牌持续受测试构建控制。USB 测试回复已整体初始化，正式版保留只读计数接口。 |
| F05 | 已核对块 I/O 收到 Unit Attention、Not Ready 或无法读取 sense 时会吊销旧介质代次，并终止重试。归档还记录了目标扇区未被修改。 |
| F06 | 已核对 WCE 已知关闭、开启与未知的分支。脏写且 WCE 开启或未知时，拒绝同步命令会阻止弹出。卷和事务的并发保护仍有 G02。 |
| F07 | 已关闭原 HAL 覆盖缺口。独立比对了 49 个双字指纹，全部与参考 HAL 匹配，并覆盖固定改写及 IRQ 续接所需位置。 |
| F08 | 已移除危险的原版 `framebuf` 绑定，文件探测也区分不可判定与明确损坏。应急显示选择仍有 G04，仅提示。 |
| F09 | 已改为写成功后记账，位置读取硬件游标，并可清除共享环中的 WaveOut 样本。混音时暂停再继续的边界见 G05，仅提示。 |
| F10 | 已增加启动恢复、备份路径提示与回滚失败报告。`/recover` 的退出状态仍有 G06，仅提示。 |
| F11 | 已核对 EAPOL 回复成功后才提交计数和密钥。归档记录了首次发送失败后同计数重传恢复，真实 AP 互通仍属回归项目。 |
| F12 | 已核对 `capture_gen` 在停止、重置和关闭时递增，在途旧录音段会被丢弃。 |

### 发布阻断

#### NT4-G01 OHCI 同步传输未等硬件退出就复用描述符

`usb_ohci_sync_xfer` 的同步控制和批量传输固定复用同一组 ED、TD 与 bounce 区。超时清理会设 `SKIP`、关闭对应调度列表，并立即清 `CurrentED`，只等待 25 μs 就返回。紧接着的控制或批量请求可以覆盖同一组内存。OHCI 规范对运行中的控制和批量列表要求在禁用后等到下一帧开始，再调整 `CurrentED` 并复用。CPU 的传输锁仅串行化软件调用。真机控制器仍可能引用旧描述符或缓冲，导致后续传输出错、设备失联或数据异常。

F01 的归档验证了 OHCI **周期管道**帧号冻结和模式切换，未覆盖此同步清理路径。关闭本项需等待硬件跨帧或确认控制器已停止，确认失败时应保留该同步槽并拒绝复用。验证应覆盖 Force-OHCI 下同步 CONTROL、BULK 超时后紧接新传输，以及帧号不推进的失败路径。两者均应检查 ED/TD 和 bounce 区在确认前保持不变。

[同步区分配](../src/tools/nt4/usb8089/usb8089_hcd.h#L539) · [超时清理](../src/tools/nt4/usb8089/usb8089_hcd.h#L691) · [OpenHCI 1.0a 第 5.2.7.1.2 节](https://dl.xkwy2018.com/downloads/documents/hcir1_0a.pdf#page=70)

#### NT4-G02 安全弹出可跨过仍在写入的卷或事务

F06 已处理设备缓存能力判断，但当前弹出流程没有持续持有写入排他状态。FAT16 路径以共享方式打开卷并调用 `FlushFileBuffers`，先关句柄，再发下一步 IOCTL。其他应用仍可在此期间进行缓存写入。内核弹出只持有单次请求的 `io_lock`，未检查另一个文件句柄持有的 FAT32 写租约。它可以在 FAT32 上传的两个裸扇区请求之间刷盘并将槽位置为离线，造成部分元数据已修改而后续提交或回滚被拒绝。命令和界面均会按该内核成功状态提示用户安全拔盘。

安全弹出需在确认介质代次后拒绝有在途写事务的槽位。对挂载的 FAT 卷，应采用经 NT4 验证的卷锁定或等效写入排空机制，并保持到槽位离线。可用持续写入的已打开 FAT16 文件，以及持有租约正在上传的 FAT32 客户端分别验证。弹出应等操作结束或明确返回忙。若暂不提供排他保护，正式版应禁用此安全弹出承诺。

[卷刷新与句柄关闭](../src/tools/nt4/gui/ylpanel_backend.h#L533) · [内核弹出](../src/tools/nt4/usb8089/usb8089_msc.h#L768) · [界面成功提示](../src/tools/nt4/gui/ylpanel.c#L1987) · [FAT 卷锁定与卸载行为](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/fsctl-dismount-volume)

### 非阻断提示

- **NT4-G03 EC 归档里的宿主计数存在字段标注错误。** `NT4_EC_SHARED_DIAG` 的 word 2/3 为 EC 地址高／低字节影子，4/5 为两驱动的事务计数，6/7 才是重入／配对错误。验证脚本将 4/5 标成错误，因此 JSON 的 `2400/93` 实际是事务计数。该次宿主快照未保存正确的错误字段。来宾经 IOCTL 读取的错误计数仍为 `0/0`，地址区间不重叠另有源码证据。后续归档修正字段映射即可。 [共享布局](../src/tools/nt4/nt4_ec_lock.h#L29) · [归档字段取值](../src/tools/nt4/verify_f01_f12_nt4.py#L926)
- **NT4-G04 显示故障回退取决于已有设备映射。** 删除危险的 `framebuf` 分支后，代码在失败时把 `Video1` 的注册表值复制给 `Video0`，没有验证它确实指向 VgaSave。没有第二个设备映射时也不会保证进入 VGA。归档的 F08 验证只证明 ELF 中无旧回退字符串。若正式说明覆盖满盘或显示 DLL 损坏场景，应实测再承诺自动进入 VGA。 [引导回退](../src/arc/nt4-boot.c#L642) · [F08 检查范围](../src/tools/nt4/verify_f01_f12_nt4.py#L750)
- **NT4-G05 WaveOut 与 MIDI 同播时的暂停恢复仍可能有音频跳变。** MIDI 在暂停期继续写环，恢复会按原物理位置重建 WaveOut 样本，并把写游标挪到混音前沿。代码没有将暂停时未播区间重新对齐到当前硬件游标，因此部分未播内容可能跳过或延迟。可作为混音模式限制提示。 [恢复逻辑](../src/tools/nt4/nt4_cs5536ac.c#L974)
- **NT4-G06 安装器 `/recover` 仍返回固定退出码 0。** 自动恢复逐文件执行，但忽略返回结果，因而脚本不能单靠退出码判断目标都已恢复。备份留存和恢复报告仍可人工核对。 [恢复入口](../src/tools/nt4/gui/ylsetup.c#L1781)
- **NT4-G07 USB 模式切换失败仍显示成功。** 控制器停机失败会保留 DMA 区且停止使用该控制器，但 `usb_hcd_set_mode` 不返回错误，IOCTL 无条件成功。同一模式再次请求也可能因标志已更新而不重试。该异常分支主要影响故障后的可诊断性和恢复，说明中可提示重启。 [停机失败分支](../src/tools/nt4/usb8089/usb8089_hcd.h#L2815) · [IOCTL 状态](../src/tools/nt4/usb8089/usb8089.c#L316)

上一轮已记录的 Loongson 2F 真机验证仍有价值。若发布前只能跑一轮，优先在默认缓存模式验证 USB 连续读写、切换兼容模式、同一 PFN 别名一致性与安全弹出。EC、音频和应急显示的边缘用例可随后补测。

### 本轮独立核对

- 31 项发布文件 SHA256 全部通过。ZIP 的 32 个文件逐字节匹配发布目录。ZIP 和两份镜像的 SHA256 与台账一致。两份镜像内的 ELF、安装器均已核对为当前发布版本。
- 安装器 21 个载荷解压／重建、长度及 CRC 全部通过，内容与外置文件一致。正式 USB SYS 与参考 SYS 一致，两个 ELF 文件一致，外置显示 DLL 在 ELF 内的副本可逐字节找到。
- 扫描了 16 个 PE 文件的 `.pdata` 函数范围及 ELF 的 14,411 个可执行指令字。规定的零字／访存门禁通过，USB SYS 在 RVA `0x2FCC` 写 CP0 Diagnostic 值 7，ELF 的 57 处对应写入均符合前序立即数约定。扫描也核对了 USB 注入 IOCTL 比较值、安装器 UTF-16 故障令牌及 ELF 原版 framebuf 回退串均未出现在各自检查范围内。
- NT3.51 保留目录与 `9b11383` 相比无差异。只更新了本报告。
