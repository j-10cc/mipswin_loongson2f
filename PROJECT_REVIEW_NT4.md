# NT4 发布前代码检查报告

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
