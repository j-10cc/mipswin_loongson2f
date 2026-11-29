**8089B Windows NT 3.51 发布前代码审查、修复建议与验收清单**

日期：2026-11-29（Asia/Shanghai）  
状态：待其他 Agent 交叉核对；未实施修复。  
范围：8089B NT 3.51 的 ARC 引导、2F 缓存适配、板载驱动、USB/Wi-Fi 栈、用户态工具及发布包。NT4 独立预研不在本次范围内。

本文将上一轮聊天中的 21 项发现及 2 项验收边界落为项目记录。R01–R21 与原审查编号一致；B01、B02 对应原审查末尾的引导兼容性和 USB 读完成缓存边界。严重性暂沿用原审查，待交叉核对后确认。下述修复方案和测试均为建议，不能解读为已修改、已执行或已验收。

当前建议：在 P1 项得到确认、修复或有证据地排除前，不将当前包标记为稳定发行版。真机基本功能验收与这些边界风险可以同时成立；不能把静态发现直接归因为历史某次死机，也不能以桌面运行正常或一次 ping 成功排除它们。

**一、基线与证据边界**

入口文档为 [PROJECT_HANDOFF.md](/Users/chengyiqun/Documents/Project/loongson_support/PROJECT_HANDOFF.md)。工作树包含原有修改和大量未跟踪文件，Git HEAD `b4f78ccb851851c9fded4f4bba39d3f4ea0518c6` 不能单独代表审查对象；以文末内容哈希定位本次基线。行号也以该基线为准，变更后应按函数名重新定位。

已完成的检查：

- 发布目录 `SHA256SUMS` 中 25 项全部通过；整理本文时再次核验通过。
- 上一轮审查逐项比较 ZIP 与目录，26 个文件相同，包含 `SHA256SUMS`。
- 上一轮审查解析 12 个 PE：机器类型均为 MIPS `0x0166`，PE 校验和均正确，重定位表可解析。
- 音频发布 DLL 的导入表仅含相关文件、IOCTL、Sleep、时钟和 DriverCallback 接口，没有交接文档所述后台工作线程的实现证据。
- 正式及 debug ELF 的 `arc_ecoff_inspect` 在 `0x802030b4` 均有原始零指令 NOP，详见 R16。

尚未完成的检查：

- 没有执行重新构建、三组基址重定位构建自检或新的真机测试；现有校验和检查不证明源码与全部二进制可重复构建一致。
- 没有为并发路径、缓存别名或硬件 DMA 生命周期取得新的运行时轨迹。
- 没有执行无线异常流量测试、磁盘故障注入或破坏性重现。
- 本次是重点静态审查，不是对所有寄存器、原版 NT 内部 ABI 和所有外设组合的穷尽证明。

证据标记：**S** = 源码可直接确认相关实现或缺失；**B** = 另有发布二进制佐证；**C** = 条件性设计/兼容性风险，仍需核对实际调用条件。S/B 不等于已经在真机复现影响。所有条目的交叉复核与修复状态均为“待处理”。

**二、优先级与建议实施顺序**

P1：建议阻断稳定版发布；P2：需要修复，或在发布范围中明确禁用/限制并取得批准。B 项是待关闭的验收边界，不计入 21 项发现清单。

| 顺序 | 工作包 | 条目 | 主要关闭条件 |
|---|---|---|---|
| 0 | 交叉核对与冻结基线 | 全部 | 确认每项成立条件、反证及适用版本；不直接按本文批量改代码 |
| 1 | 2F 缓存及引导不变量 | R01、R15、R16、B01、B02 | 物理页别名策略成立；MMIO 无缓存；勘误覆盖；补丁身份检查完整 |
| 2 | DMA 与驱动生命周期 | R02–R06 | 长度约束、描述符所有权、模式切换、线程和 DMA 停止均可证明 |
| 3 | 文件数据完整性 | R07–R09、R20、R21 | 禁止目录破坏；失败不会留下悬空链；卷级排他；错误准确上报 |
| 4 | 无线协议正确性 | R10–R12 | 接收重放、握手状态、密钥更新及算法向量通过；未实现的套件明确拒绝 |
| 5 | EC、中断及音频语义 | R13、R14、R17–R19 | EC 事务串行；有效负载不会误屏蔽；WaveOut 生命周期正确 |
| 6 | 集成与发布 | 全部已确认项 | 完成文末分层门禁，产物与证据一一对应 |

这里的顺序考虑依赖关系：R15/R16 虽暂为 P2，但与缓存、引导共用底座，宜先关闭；工作包顺序不允许将未关闭的 P1 带入稳定发布。R02 可在底座核对期间独立修复。USB 生命周期应先于依赖 USB 的 Wi-Fi 压力验收。数据完整性用临时磁盘镜像验证，真机验证使用可丢弃介质。

**三、逐项发现、修复方案与验收标准**

**R01 — P1 / S+C：cached 与 uncached 别名共存缺少持续一致性保证**

位置：[pmon-m0-entry.S:38](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:38)，`m3_norm_elo`；关联 B02。

事实与影响：同色映射保留 CCA=3，异色映射只在 TLB 装填前执行整页 L1/L2 写回失效，然后设 CCA=2。代码没有同步改变其他别名，也没有限制之后的 KSEG0 访问。同一物理页若仍可通过 cached 和 uncached 别名访问，装填时的一次 flush 不能保证后续读写可见性。2F 的 CCA=2 绕过缓存，不能假设硬件自动维护这类一致性。

建议方案：先建立 NT 共享页、MDL、系统地址映射和 KSEG0 访问的实际调用证据，再选择物理页级属性一致策略或严格的访问权交接策略。仅修改某次 EntryLo、仅增加 sync，或只把 TLB 映射全部改成 uncached 而保留可访问的 cached KSEG0，均不足以独立证明关闭。诊断用全 uncached 基线只能用于比较，不能自动成为最终修复。

验收标准：

- 列出同一 PFN 的所有可访问别名、属性及切换点，说明何时允许缓存、何时完成写回/失效；若认定原实现安全，必须指出阻止别名并存或交替访问的 NT 不变量及对应证据。
- 覆盖四种页颜色、已有 TLB 映射与重新装填、用户/内核共享映射、MDL、跨页和页回收；双向可见性及页内容校验全部正确。
- 真机执行重复缓存压力与共享页数据校验；QEMU 通过不能代替真实 2F 缓存证据。

交叉核对重点：不要将“颜色冲突被绕开”等同于“缓存属性混用已经安全”；本轮没有证明该条件已在真实负载中触发。

**R02 — P1 / S：无线解密输出容量未在写入前验证**

位置：[rtl8187b.c:1166](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:1166)，`wifi_process_raw_urb`；[rtl8187b_crypto.h:618](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_crypto.h:618)，解密写入循环。

事实与影响：接收入口可容纳的长度大于 `dec_buf[2400]` 的解密结果容量；CCMP、TKIP/WEP 解密接口没有输出容量参数。Ethernet 长度检查和认证结果检查发生在输出写入之后。异常长度可能导致驱动内存越界写。

建议方案：在解密前完成协议长度及减法边界检查；为各解密函数增加输出容量约束，失败时不向后续网络路径发布数据。不能只扩大一个静态数组而不形成接口约束。

验收标准：静态数据流证明每个输出写入均受容量约束；修复后的隔离单元测试覆盖空输入、最小合法长度、容量边界、拒绝路径，保护区不被修改；正常 Open/WEP/CCMP 接收回归通过。不需要向真实无线网络发送用于触发缺陷的帧。

**R03 — P1 / S：RTL8139 发送槽复用前没有确认 DMA 完成**

位置：[rtl8139.c:368](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8139.c:368)，`RtlSend`。

事实与影响：四个 TX 槽循环写入，没有在复用前检查硬件所有权/完成状态，也没有相应的在途发送背压。前一包仍在 DMA 读取时，槽内容可能被后续发送覆盖；`xmit_ok` 在提交时就递增。

建议方案：为每槽建立空闲、已提交、已完成状态，按 NDIS 3.0 规则选择资源不足返回或排队/完成通知。中断及错误恢复负责回收槽，统计成功与提交分开。

验收标准：通过模拟延迟完成证明忙槽不会被重写；队列满、完成失败和复位路径都能恢复；真机持续双向传输并校验数据，无帧内容损坏、槽永久占用或虚假成功计数。

**R04 — P1 / S+C：USB 描述符摘链后过早复用**

位置：[usb8089_hcd.h:1393](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1393)，异步收割；[usb8089_hcd.h:1430](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1430)，取消；同步路径在同文件 1044 行起。

事实与影响：EHCI 异步摘链后马上令槽空闲并调用回调，回调可以重新申请同一槽；控制器尚未确认停止引用旧 QH。同步路径发送 IAAD 后等待有上限，但等待失败没有阻止后续回收。OHCI 取消也应独立核实 SKIP、摘链和控制器引用结束之间的关系。

建议方案：引入摘链待回收状态；EHCI 在 IAA 或确定停机后回收，OHCI 采用该控制器要求的完成/帧边界机制。超时进入明确恢复流程。CPU 自旋锁不作为 DMA 已结束的证据。

验收标准：审查每条完成、取消、错误、拔出路径的硬件所有权；延迟硬件确认时槽不可分配；确认失败不会继续复用；NEC/CS5536 的适用 EHCI/OHCI 路径及回调重新提交场景回归通过。

**R05 — P1 / S：USB 模式切换没有排空同步传输**

位置：[usb8089_hcd.h:2148](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:2148)，`usb_hcd_set_mode`；同步传输使用 `hc->xfer_lock`，见同文件 1105 行起。

事实与影响：模式切换持有 `enum_lock`，却没有在重新初始化控制器和 DMA 区域前排空 `xfer_lock` 保护的请求。MSC 的 `io_lock` 不能覆盖 Wi-Fi 的控制/批量传输。等待锁前解析的设备句柄也可能在重置后过期。

建议方案：停止新请求进入、标记控制器停止中、排空同步与异步请求，再重置和重新枚举；锁取得后复核设备代次。明确锁顺序，避免 enum、设备 I/O、传输和自旋锁之间产生环路。

验收标准：控制请求、批量传输和 Wi-Fi 工作线程活动期间切换模式，请求要么完成、要么返回明确的断开/取消状态；旧代次不能操作新设备；重复切换无死锁、DMA 描述符竞争或资源泄漏。

**R06 — P1 / S：停止/卸载使用固定延时，缺少线程与硬件退出证明**

位置：[usb8089.c:384](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089.c:384)，`Usb8089Unload`；[rtl8187b.c:1719](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:1719)，`Rtl8187Halt`。

事实与影响：设置停止标志后分别等待 60/80 ms，未等待线程实际退出。枚举、扫描或同步 USB 超时可能更久。USB 发出控制器停止命令后立即释放 DMA 区域，未验证停机完成。线程创建失败仍返回初始化成功也是同一生命周期中的错误处理缺口。

建议方案：保留可等待的线程引用或退出事件，停止请求入口、排空在途请求/回调、确认 DMA 停止后再释放资源；初始化失败走对称回滚。具体顺序需结合 NDIS/NT 3.51 的 IRQL 和卸载约束，不可在 DPC 中阻塞等待。

验收标准：线程创建失败、初始化中途失败、长时间 USB 超时、枚举期间停止均不会释放仍被引用的对象；若平台不支持安全热卸载，应明确禁用而不是假成功；所有后台线程、计时器、回调及 DMA 的退出有可核查记录。

**R07 — P1 / S：push 的已有目录目标会被改写为文件簇链**

位置：[usbctl.c:594](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:594)、[usbctl.c:641](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:641)。

事实与影响：已有目录仅跳过“释放旧链”，之后仍更新它的首簇和长度，并保留目录属性。错误目标路径可能破坏目录树可访问性。

建议方案：在任何写盘操作前拒绝目录目标，或明确实现“复制进入目录并生成文件名”的语义；根目录、尾分隔符、普通目录和只读对象需分别判断。

验收标准：在可丢弃 FAT16/FAT32 镜像上验证目标为目录时返回符合设计的结果；拒绝路径前后整个镜像哈希不变；目录及其子文件仍能由独立文件系统工具完整读取。

**R08 — P1 / S：覆盖写先释放旧链，失败后原文件和分配状态不完整**

位置：[usbctl.c:601](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:601)。

事实与影响：旧链早于新数据和新目录项提交被释放；磁盘满、读写失败后，旧目录项可能指向已释放/复用簇，新链也可能泄漏。

建议方案：写入独立新链并检查结果，成功后提交目录项，再回收旧链；建立每阶段失败的回滚。明确 FAT 非日志文件系统下的断电保证边界，不将普通错误回滚宣称为任意断电原子性。

验收标准：对分配、数据写入、FAT 链接、目录提交和清理分别模拟失败；提交前失败保留旧文件完整内容；无交叉链、引用已释放簇或未说明的泄漏；提交后清理失败被明确报告并可恢复。独立工具检查 FAT 镜像一致性。

**R09 — P1 / S+C：原始 FAT 写入绕过挂载卷缓存与事务互斥**

位置：[usbctl.c:574](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:574)、[usb8089.c:302](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089.c:302)。

事实与影响：工具支持 FAT16 原始扇区修改，但没有锁卷/卸载；FASTFAT 可以同时挂载该卷。逐次 IOCTL 的 I/O 锁不等于文件系统事务锁，多个工具实例也可能交错修改 FAT。单纯 FlushFileBuffers 不能解决排他和缓存失效。

建议方案：已挂载 FAT16 优先走 NT 文件 API；原始文件系统写入要求卷级排他，并阻止并发原始写入者。无法取得排他时拒绝写入，不能继续尝试。

验收标准：普通文件访问、缓存回写、两个工具实例与原始写入之间有明确互斥规则；无法排他时无磁盘修改；完成后重新挂载及独立读盘校验一致。复核真实挂载状态以确认此风险的适用条件。

**R10 — P1 / S：CCMP 接收缺少重放状态**

位置：[rtl8187b_crypto.h:585](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_crypto.h:585)、[rtl8187b.c:286](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:286)。

事实与影响：接收 PN 仅用于 nonce/MIC，没有与已接受 PN 比较或保存；状态结构只有发送 PN。认证通过不能代替消息新鲜性判断。

建议方案：按密钥代次、Key ID 和适用接收队列/TID 维护接收 PN，认证成功后再提交新状态；GTK 更新与断开连接时采用明确生命周期。

验收标准：使用离线协议状态测试验证新鲜性检查、认证失败不推进状态、不同队列与密钥隔离；正常关联、组播和重连回归通过。不得将单次联网成功视作安全语义验收。

**R11 — P1 / S：EAPOL 缺少 replay counter 与握手阶段约束**

位置：[rtl8187b.c:826](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:826)，`wifi_handle_eapol`。

事实与影响：计数器仅回显；Message 1 可以覆盖当前 PTK；Message 3 缺少严格阶段和预期 ANonce 检查；组密钥更新也缺少相应计数约束。已有 `was_connected` 判断避免部分重复 Message 3 重置发送 PN，不应错误报告为“每次重复消息均重置 PN”。

建议方案：区分待确认密钥与已安装密钥，建立明确状态机，验证来源、阶段、nonce、Key Info、MIC 和计数；重传处理应幂等，不能破坏运行中的连接状态。

验收标准：通过离线状态转换表覆盖合法握手、重传、乱序、重连与 GTK 更新；未通过认证或状态验证的消息不改变已安装密钥；真实 AP 的正常关联及换钥通过。无需在公共网络实施异常握手注入。

**R12 — P1 / S：Group-TKIP 算法与认证校验不完整**

位置：[rtl8187b_crypto.h:680](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_crypto.h:680)、[rtl8187b_crypto.h:707](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_crypto.h:707)。

事实与影响：Phase 1 对 `u16` 密钥数组采用了不正确的索引换算；S-box 存在与参考实现不符的常量；末尾检查 CRC32 ICV 后直接去掉 Michael MIC，未验证它。影响混合加密热点组播兼容性及完整性。

建议方案：优先明确拒绝尚未完整支持的 TKIP 组密钥协商；若保留支持，完整修复密钥混合、表常量、Michael、重放和密钥生命周期。不能只修到“能解密”。

验收标准：标准已知答案向量覆盖密钥混合与 MIC；非支持套件在关联阶段明确拒绝；若启用 TKIP，完整协议测试与混合热点组播验证均通过。关闭功能可作为范围收缩方案，需经用户确认并同步文档。

**R13 — P2 / S+C：EC 索引/数据事务没有跨驱动互斥**

位置：[ylpower.c:93](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/ylpower.c:93)、[rtl8187b_hw.h:61](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_hw.h:61)。

事实与影响：两个驱动分别写 HIGH、LOW、访问 DATA；抢占可能使一方使用另一方留下的索引。单核、sync 和延时都不独立保证整个事务互斥。

建议方案：统一 EC 访问服务或共享互斥机制，覆盖整个索引/数据事务及必要的读改写；单独给每个驱动加私有锁不能解决交叉访问。

验收标准：列出全部 EC 使用者及 IRQL；模拟交错执行证明事务不可交叉；真机并发状态读取与受控亮度/RF 操作不互相污染。不要用电源关闭或任意敏感寄存器写入进行竞争测试。

**R14 — P2 / S+C：中断频率被用作风暴判据，可能误伤有效负载**

位置：[pmon-m2-hal.c:368](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m2-hal.c:368)。

事实与影响：同一 IRQ 连续 4096 次、间隔小于阈值即翻转极性，后续可屏蔽；没有结合设备处理进度判断中断源是否卡住。计数还会被其他路径重置，因此真实触发条件须结合完整分发流程核对，不能把普通持续流量一概判为必然触发。

建议方案：保持已知板级极性；以源状态、确认结果和无进展时间判断故障；隔离与恢复须有可诊断、可恢复的策略。

验收标准：正常高频且持续有进展的序列不误触发；卡住源的受控模拟仍能被识别；真机长时间网络/USB 负载不发生极性翻转或无理由屏蔽；记录阈值及恢复依据。

**R15 — P2 / S：MMIO uncached 约束被同色分支绕过**

位置：[pmon-m0-entry.S:62](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:62)。

事实与影响：颜色相同先跳转保留 CCA=3，PA 上界检查只在异色分支；与交接文档“PA >= 0x10000000 强制 CCA=2”不符。当前驱动主动申请 uncached 映射，不能证明拦截层已实现该不变量。

建议方案：物理地址分类先于颜色优化；RAM 范围和特殊保留区依据硬件内存图确定，而不是只依赖调用者的 CCA 请求。

验收标准：对 even/odd EntryLo、有效位、各页颜色、RAM 边界及 MMIO 组合做纯逻辑检查；任何有效 MMIO 映射都不能进入 cached 保留路径；现有合法 uncached 映射与无效项不被错误修改。

**R16 — P2 / S+B：引导构建漏用 2F NOP 勘误选项**

位置：[Makefile:58](/Users/chengyiqun/Documents/Project/loongson_support/arc/Makefile:58)，`fat.o`、`ecoff.o`。

事实与影响：这两个目标绕开统一参数，缺少 `-mfix-loongson2f-nop`。正式 ELF 与 debug ELF 中 `arc_ecoff_inspect` 首两条编码为 `10e00016 00000000`，第二条位于 `0x802030b4` 的分支延迟槽。由此确认勘误覆盖遗漏，不据此认定某次死机原因。

建议方案：统一所有适用目标的编译规则，按实际勘误要求核对汇编入口及间接跳转策略；最终二进制检查必须区分指令、填充和数据，避免把数据零值全部报为 NOP。

验收标准：干净构建的所有适用编译命令携带所需选项；已知遗漏指令消除；可执行路径扫描与人工反汇编抽查一致；桌面及安装引导回归通过。

**R17 — P2 / S+B：WaveOut 完成通知和位置统计不对应实际播放**

位置：[cs5536ac_dll.c:170](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:170)、[cs5536ac_dll.c:399](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:399)。

事实与影响：WRITE 同步转换和等待，流控用墙钟估计；数据提交到环形缓冲后就发送 DONE，GETPOS 返回已提交量。应用在 DONE 后关闭可能截断尚未播放的尾部。源码及发布 DLL 均不支持交接文档所述的后台线程/硬件指针流控结论。

建议方案：建立异步缓冲队列，以硬件 DMA 进度和环回计数跟踪播放；区分提交、消费、完成；处理欠载、写入失败和关闭。直接设备写入与多客户端使用的所有权也应一起明确。

验收标准：应用线程提交长缓冲不会等待整段播放；每个缓冲仅在实际消费完成或 reset 归还时通知一次；收到最终 DONE 后关闭无尾音丢失；GETPOS 单调且对应播放进度；欠载不循环播放旧数据。

**R18 — P2 / S：Pause 清空缓冲，Restart 不恢复，Reset 状态不完整**

位置：[cs5536ac_dll.c:418](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:418)、[cs5536ac.c:428](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac.c:428)。

事实与影响：PAUSE 与 RESET 都触发 STOP 并清空 PCM 环；RESTART 直接成功返回；RESET 没有清理全部输出计数/时基。

建议方案：在 R17 队列机制上区分暂停保留位置、恢复、清空及关闭；暂不支持的操作返回明确错误，不能假成功。

验收标准：暂停后位置保持，恢复从原位置继续；重复暂停/恢复行为一致；reset 后旧缓冲各归还一次，新流的计数和节拍从正确状态开始；关闭与回调不存在重复或遗漏。

**R19 — P2 / S：重采样定点总长度溢出**

位置：[cs5536ac_dll.c:212](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:212)。

事实与影响：32 位 `in_frames << 12` 在 `2^20` 帧边界回绕；16-bit 双声道的 4 MiB 单缓冲达到该边界，可能跳过转换仍报告完成。

建议方案：整数帧索引与小数相位分离，或采用有界分块并跨块保留相位；遵守本工具链不隐式依赖 libgcc 的要求。

验收标准：覆盖边界前后、大缓冲、支持的采样率/声道/位深及多块连续输入；输出帧数符合定义的舍入规则，终止性和读写边界正确；无新增未解析运行库辅助符号。

**R20 — P2 / S：长文件名写入与短名唯一性不完整**

位置：[usbctl.c:494](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:494)、[usbctl.c:649](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:649)。

事实与影响：新名称直接截为 8.3，没有 LFN 写入或短名碰撞消解；不同长名可以生成重复短名。读取 LFN 将非 ASCII 字符替换为问号，且链验证不完整。

建议方案：优先对未支持名称明确拒绝并调整功能声明；若保留长名功能，实现合法字符、唯一短名、LFN 顺序/校验和及明确的字符编码转换。目录变更沿用 R08/R09 的提交和排他机制。

验收标准：相同前缀不同长名、大小写、中文、最大允许长度及不合法 LFN 均有确定行为；拒绝路径无磁盘修改；独立 FAT 实现读回名称和内容一致，无重复短名目录项。

**R21 — P2 / S：工具忽略 I/O 失败，可能错误报告成功**

位置：[usbctl.c:565](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:565)、[usbctl.c:629](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:629)、[usbctl.c:676](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:676)；关联 [ecctl.c:197](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/ecctl.c:197)。

事实与影响：pull 忽略 WriteFile 返回和实际长度；push 忽略 ReadFile 结果及部分元数据写入结果；链提前结束仍可能报告完整文件大小。ECCTL 的部分控制操作也不检查 IOCTL，并最终返回 0。

建议方案：逐层返回真实错误与完成长度，区分 EOF、短读写及底层失败；文件完成前核对字节数，结合 R08 回滚；CLI 在失败时使用非零退出码，并只输出与实际结果一致的信息。

验收标准：磁盘满、短读写、提前 EOF、断开、元数据写失败和 IOCTL 拒绝都有对应失败码；不会出现失败后打印成功；成功复制的长度和内容哈希均一致。

**B01 — 发布前待关闭 / C：固定 RVA 补丁的版本约束不完整**

位置：[pmon-m0-boot.c:485](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-boot.c:485)，HAL 签名；`hook_common_hal` 在同文件 364 行起。

风险与方案：少量指令校验后按大量固定 RVA 修改 HAL，不能推导为兼容任意同版本号二进制。核对支持的 NT/HAL/OSLOADER/SETUPLDR 精确版本及全部补丁目标，建立“先验证、后统一应用”的规则，避免部分修改后才发现不兼容。若支持范围仅为配套镜像，应在发行说明中明确。

验收标准：已支持的安装与桌面组合通过；非支持或受损输入在首次补丁写入前得到明确拒绝；补丁目标、长度、原指令、跳转与延迟槽都有记录。不能仅以 PE 头中的声明校验和值代替内容身份验证。

**B02 — 发布前待关闭 / S+C：USB MDL 读完成只维护 L1，L2 可见性需结合别名策略证明**

位置：[usb8089_msc.h:457](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_msc.h:457)，`usb_msc_sync_read_caches`。

风险与方案：该函数只处理 L1 D/I，没有显式 L2 写回。若完成后的消费通过已存在的 uncached 别名进行，仅把脏 L1 写入 L2 并不能保证主存更新。它与 R01 属于同一一致性问题，应联合核对，不能在未核实调用链前重复计为一个已复现故障，也不能无条件对所有 DMA 读完成都使用 writeback（需区分 CPU 拷贝和设备直写的所有权）。

验收标准：证明每种读完成路径的实际写入者、MDL 映射属性、后续读取别名、L1/L2/I-cache 顺序及 NT 上层缓存维护责任；在 R01 的各页颜色/跨页场景下，数据和从介质加载的代码均可见；采用统一且符合所有权的缓存接口。

**四、分层验收与发布门禁（待执行）**

| 门禁 | 内容 | 必须保留的证据 | 通过条件 |
|---|---|---|---|
| G0 交叉复核 | 逐项确认事实、适用条件、严重性和依赖 | 条目编号、源码定位、支持/反证、审核人及日期 | 不以“真机已跑通”或“尚未复现”直接关闭静态缺陷；争议有明确结论或保持未关闭 |
| G1 静态与构建 | 修复审查、ABI/IRQL/锁序/硬件所有权；干净构建 | 源码快照、编译器版本、完整命令、重定位与 pdata 检查日志 | 零未解析符号；勘误选项覆盖；补丁签名和边界成立 |
| G2 隔离逻辑验证 | 缓存属性判定、队列状态、FAT 临时镜像、音频长度、离线协议向量 | 输入范围、预期结果、输出校验、错误路径记录 | 每项验收标准通过；不修改原始发布盘或用户数据 |
| G3 QEMU 集成 | 安装与桌面启动、驱动装载、支持设备模型的正常/错误路径 | 模型版本、配置、产物哈希、日志及结果 | 无新回归；明确标注模型未覆盖的 VIPT、DMA 预取和硬件时序 |
| G4 8089B 真机 | 冷/热启动、缓存可见性、持续网络/USB、HID/音频/EC 并行及拔插 | 硬件/介质/驱动版本、步骤、持续时间、数据校验、诊断记录 | 所有适用专项标准通过；无内容损坏、异常停机、误屏蔽及无法恢复的设备失效 |
| G5 发布封装 | 构建与包一致性、安装说明、禁用功能、未关闭问题 | 源码快照哈希、产物哈希、ZIP 比对、已执行验收清单 | 用户确认发布范围；P1 均有关闭依据；未支持功能不能继续宣称完成 |

建议的 G4 最低规模是冷启动和热重启各 10 次、适用的拔插/模式切换各 20 次、至少 60 分钟混合负载并校验传输内容。此规模是待确认的起点，不是硬件可靠性证明；对 R01/R04 等时序问题，还必须满足各自的不变量及专项覆盖，不能靠运行时长替代。

后续构建应保留当前包，并在批准后的隔离输出目录生成候选版本。现有 `build-all.sh` 会覆盖正式发布目录和 ZIP，不能把它作为无副作用的检查命令直接执行。每个候选版本需要独立源码/产物哈希，避免把修复前的验收记录用于修复后文件。

**五、交叉核对交付格式与关闭规则**

其他 Agent 建议按以下字段返回，保留本文编号，便于合并而不覆盖原始结论：

| 字段 | 要求 |
|---|---|
| ID | R01–R21 或 B01/B02 |
| 复核结论 | 成立 / 条件成立 / 不成立 / 证据不足 |
| 依据 | 精确函数、代码/反汇编、硬件手册条款或可核验的既有日志 |
| 条件与影响 | 哪些状态可到达；是否已有上层或硬件机制排除风险 |
| 优先级 | 确认原级别，或说明升降级理由 |
| 修复建议 | 最小正确修改、涉及模块、兼容性与性能代价 |
| 验收 | 对应本文标准，补充仍缺少的覆盖 |
| 关闭记录 | 修复版本、产物哈希、检查结果与审核人；未执行则明确标注 |

“已修复”需要代码审查及适用验收证据；“不成立”需要反证；“暂不支持”需要实现中确实拒绝/禁用该路径，并由用户确认范围收缩。只修改文档、调大延时、增加一次 flush 或扩大缓冲，不能自动关闭相关根因。

交接描述也应在后续修复确认后同步：音频后台线程/硬件流控、MMIO 强制 uncached、长文件名双向支持和无线协议完整性应与实际代码及验收一致。`ecctl` 的同色装填比例不能作为硬件 cache hit rate；同色路径占比也不能证明 R01 不存在。本轮未修改原交接文档。

**六、参考资料与审查基线哈希**

外部资料用于核对架构或接口语义，不代替当前硬件和 NT 3.51 调用链证据：

- [ST Loongson-2F / STLS2F01 User Guide](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf)：缓存属性、软件一致性责任及 cache 指令行为。
- [Linux EHCI 队列实现](https://raw.githubusercontent.com/torvalds/linux/master/drivers/usb/host/ehci-q.c)：QH 摘链与 IAA 后回收的参考。该链接指向可变分支，交叉核对引用时应记录所用版本。
- [Linux TKIP 实现](https://raw.githubusercontent.com/torvalds/linux/master/net/mac80211/tkip.c)：密钥混合索引及常量参考；同样应固定引用版本。
- [Microsoft WOM_DONE](https://learn.microsoft.com/en-us/windows/win32/multimedia/wom-done)、[waveOutPause](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutpause)：完成通知和暂停/恢复的接口语义；旧版 NT 具体 ABI 仍以项目参考二进制与对应资料核实。

以下 SHA256 于本文整理时读取，用于识别审查基线，不是新发布清单。路径相对项目根目录；本文自身不在其中。

```text
2b1b9a8a7bcdd3b8f0922c76d6dc03349b7834a150f9bf35f454a0224cc94c03  PROJECT_HANDOFF.md
c12bce64846e155d0013a50410bcc03cd163e4512a70c9edccd4726a26035268  release/Yeeloong8089B-NT351/SHA256SUMS
c07e65f1cbfc9d99efe631ee3080b080d3de048323c9e021fe91b51cf07e04f0  release/Yeeloong8089B-NT351/NT8089B.ELF
c8c69e159eef323125f5574045ec88c8f2b1f1c247596a3e34a3bedb6e6bf9e3  release/Yeeloong8089B-NT351.zip
f6eaa6c0e48709d79297350ef77360253b5ed8ec540e027386e74c76367c39b6  arc/pmon-m0-entry.S
dab6853fb60430074004746d04a520231a3c6c0b17a15316062c0b573a7dea98  arc/pmon-m0-boot.c
ea14fb390439db6d524e202af92ac268ece1d3b128034b9862434cf023535c40  arc/pmon-m2-hal.c
173d7a3e67937400808bbc93e3dcefe6ca1b1f7477d3b35d9cdae5ca55e56da5  arc/Makefile
87901ba04bb7c016d4f336f23d939e004e82745900a7809d5e9ef69848a4a935  nt-toolchain/rtl8139.c
22ce0649a147281b7bd3cbd13fa9a5f943377db046175f0119d094f6d9fca6cf  nt-toolchain/usb8089.c
7b2dd5d8b97f5a939ab5a600b316fb4ea985be38fe3bd365df831b59482bb236  nt-toolchain/usb8089_hcd.h
0c9090cdaa715c9daee57b2fc4e37cab89025e6e7d6f7a2c1546c24dcf82eb24  nt-toolchain/usb8089_msc.h
50da4ee379829f05f38bd9c54353f219b76b3d290306674e3f183f93e81ce9ec  nt-toolchain/rtl8187b.c
b73dc574e4434af9bf9593c0404b6735145fd55cfbfdedf9132fb8ba9f7eceea  nt-toolchain/rtl8187b_crypto.h
dc958c0f597b70461167f41fd0f7c0c8694c2fd6302f7da76336b494716caa30  nt-toolchain/rtl8187b_hw.h
38f01425c4546b93cdd7565726b9390857535536821439f65c2e4c3c3b4972eb  nt-toolchain/ylpower.c
7a4125bbfa9d904e2597a9a27d10dd55b1ef882050e4056153425f72c7673aed  nt-toolchain/cs5536ac.c
2977735206fa34c1db559720b76e1996b93cb7b49c0e25fe105d7dddf04d01c5  nt-toolchain/cs5536ac_dll.c
2685f97aabd9cb10cdbc895b242b90137031698c56c2d11b6b89a7757ab72cce  nt-toolchain/usbctl.c
79b3e0ca683de35b2f3454fbd60baa6deb4bf1928510fbd7a5b7056989997159  nt-toolchain/ecctl.c
```


---

**七、修复实施与 G0–G3 闭环核验记录（2026-11-29）**

以下记录保留上文原始审查正文不变，按第五节交付格式逐项登记 `R01–R21` 与 `B01–B02` 的复核结论、代码修复、验证证据与当前门禁状态。正式发布目录 `release/Yeeloong8089B-NT351/` 与 `release/Yeeloong8089B-NT351.zip` 保持基线原状未覆盖；候选版本构建于隔离目录 `scratch/candidate/Yeeloong8089B-NT351/`，待 `G4` 8089B 真机验收与 `G5` 用户签收后再提升至正式发布目录。

### 7.1 逐项复核与修复登记表

| ID | 复核结论 | 依据与修复位置 | 优先级 | 修复实施摘要 | G1–G3 验收结果 | 关闭状态 |
|---|---|---|---|---|---|---|
| R01 | 成立 | `arc/pmon-m0-entry.S` (`m3_norm_elo`, `m3_promote_pfn_uncached`, `m3_hal_change_color_page`), `arc/pmon-m0-boot.c` (`m0_zero_page`) | P0 | 新增 8 KiB 全 PFN 状态位图 `m3_pfn_uncached`；任意异色或显式 `CCA=2` 映射在 `0->1` 首次升级时保存 64 位寄存器上下文 (`sd`/`ld`)，刷清四色 L1-D、L1-I + `DiagI`、`KSEG0` L1/L2，并扫描全部 64 个 JTLB 槽位（含兄弟页 `EntryLo0/1`）将同 PFN `CCA=3` 活动项原地降级为 `CCA=2`；页面回收清零时经四色刷写后通过 `KSEG1` 归零并复位位图 | `G1` 反汇编核验 `sd/ld/tlbr/tlbwi`；`G2` 四色 + 64 槽双页 JTLB 状态机单测通过；`G3` 桌面/安装双模式零死锁通过 | 代码已修复，待 G4 真机闭环 |
| R02 | 成立 | `nt-toolchain/rtl8187b_crypto.h` (`r8187_wep_decrypt`, `r8187_ccmp_decrypt`, `r8187_tkip_decrypt_group`), `nt-toolchain/rtl8187b.c` | P0 | 三个解密函数全部新增 `out_cap` 容量上限参数并在写入前拒绝超长帧，`rtl8187b.c` 接收路径在入密码学层前校验 `body_len <= 2348` | `G2` `0xAA` 金丝雀越界单测验证 WEP/CCMP/TKIP 超限输入零字节越界写入 | 已完成 G1–G2 闭环，待 G4 回归 |
| R03 | 成立 | `nt-toolchain/rtl8139.c`, `nt-toolchain/specs/rtl8139.json` | P1 | 实现 4 槽 FIFO `tx_head/tx_tail/tx_inflight` 状态跟踪、`rtl_reap_tx` (`TOK/TABT/TUN`)，满 4 槽返回 `NDIS_STATUS_RESOURCES` 并在收割后回调 `NdisMSendResourcesAvailable`；`RtlCheckForHang` 超时自愈复位 | `G1` 导入表与编译通过；`G2` >4 包突发背压与 `TOK/TABT` 按序回收单测通过；`G3` QEMU `rtl8139` 加载正常 | 代码已修复，待 G4 真机压测 |
| R04 | 成立 | `nt-toolchain/usb8089_defs.h`, `nt-toolchain/usb8089_hcd.h`, `nt-toolchain/usb8089_hid.h` | P1 | 异步池扩容至 16 槽 (`HC_DMA_BYTES=0x1C000`)；引入 `PIPE_STATE_UNLINKING` 延迟回收状态机，EHCI 通过无竞态 `iaa_isr_seq/iaa_poll_seq` 等待硬件 `IAA` 门铃确认，OHCI 等待 `OHCI_FMNUMBER` SOF 帧推进后再释放重用 | `G1` 构建通过；`G2` IAA/SOF 未推进前禁止复用状态单测通过；`G3` QEMU OHCI+EHCI 挂载通过 | 代码已修复，待 G4 真机拔插验证 |
| R05 | 成立 | `nt-toolchain/usb8089_defs.h`, `nt-toolchain/usb8089_hcd.h`, `nt-toolchain/usb8089.c` | P1 | 确立 `enum_lock -> msc.io_lock -> hc.xfer_lock -> async_lock` 锁序；`usb_hcd_set_mode` 排空全部同步/异步事务并递增设备 `generation`，URB 提交在锁内二次核对 `(addr, generation)` | `G1` 锁序静态核验通过；`G2` 模式切换句柄失效单测通过 | 代码已修复，待 G4 20 次切换验证 |
| R06 | 成立 | `nt-toolchain/usb8089_hcd.h`, `nt-toolchain/usb8089.c`, `nt-toolchain/rtl8187b.c` | P1 | 新增 `usb_hc_halt_hw`（等待 `EHCI_STS_HALT`）、`ObReferenceObjectByHandle` 线程对象 `KeWaitForSingleObject` 同步回收、`DriverEntry`/`Rtl8187Initialize` 失败对称回滚；系统常驻 `USB8089.SYS` 移除不安全运行时 `DriverUnload` 并注册 `IRP_MJ_SHUTDOWN` 停机回调 | `G1` 导入表与构建通过；`G3` 启动加载零异常 | 代码已修复，待 G4 关机/停用回归 |
| R07 | 成立 | `nt-toolchain/usbctl.c` (`cmd_push`) | P1 | `cmd_push` 解析路径尾部 `/` 拒绝目录语义目标，命中已有目录 (`ATTR_DIRECTORY`)、卷标或只读文件 (`ATTR_READ_ONLY`) 时在写盘前直接报错返回非零退出码 | `G2` 目录名、尾部 `/`、只读文件负向测试与 `fsck_msdos` 校验全部通过 | 已完成 G1–G2 闭环 |
| R08 | 成立 | `nt-toolchain/usbctl.c` (`cmd_push`) | P1 | 改为 Copy-on-Write 事务顺序：先分配并写满新簇链 -> 失败则回滚释放新簇链保留旧文件不动 -> 成功后再原子提交目录项 -> 最后释放旧簇链 | `G2` 注入中途扇区写失败后原文件 100% 完好、`fsck_msdos -n` 零孤儿簇通过 | 已完成 G1–G2 闭环 |
| R09 | 成立 | `nt-toolchain/usb8089_msc.h`, `nt-toolchain/usb8089.c`, `nt-toolchain/usbctl.c` | P1 | `USB8089.SYS` 解析分区 BPB 识别 `is_fat32`，拒绝非 `FAT32` 卷扇区裸写（防破坏 NT `FASTFAT` 已挂载的 `FAT16` 卷），并新增按 `FILE_OBJECT` 独占并在 `IRP_MJ_CLOSE` 自动释放的 `IOCTL_USB8089_RAW_LOCK` 写租约 | `G2` FAT16 卷写拒绝与多句柄租约冲突测试全部通过 | 已完成 G1–G2 闭环 |
| R10 | 成立 | `nt-toolchain/rtl8187b.c` | P1 | 实现单播按 QoS TID (`rx_ucast_pn[17]`) 与组播按 KeyID (`rx_mcast_pn[4]`，由 EAPOL `Key RSC` 初始化) 的 48-bit `PN/TSC` 严格递增窗口，且仅在 MIC 校验通过后推进计数 | `G2` 重放帧、乱序旧帧及伪造坏 MIC 高序号帧矩阵单测全部通过 | 代码已修复，待 G4 无线实测 |
| R11 | 成立 | `nt-toolchain/rtl8187b.c` | P1 | 引入 `tentative_ptk` 与运行态 `ptk` 隔离（防已连接态伪造 `Msg 1/4` 破坏密钥），校验 EAPOL 源 MAC == 关联 BSSID，单调递增 `eapol_last_replay` 仅在 MIC 通过后更新，并对 `Msg 3/4` 合法重传避免重置 `tx_pn`（防 KRACK Nonce 复用） | `G2` 伪造 `Msg 1/4`、坏 MIC `Msg 3/4` 与 KRACK `Msg 3/4` 重传矩阵单测通过 | 代码已修复，待 G4 无线实测 |
| R12 | 成立 | `nt-toolchain/rtl8187b_crypto.h` (`r8187_michael_mic`, `r8187_tkip_decrypt_group`), `nt-toolchain/rtl8187b.c` | P1 | 按用户批准的方案 A 完整实现 IEEE 802.11-2012 `Group-TKIP`：修正 Phase-1 `tk16[0/2/4/6 + (i&1)]` 索引，校验 `WEPSeed`，并用 `GTK[16..23]` RX Michael Key 验证 8 字节 `Michael MIC`；RSN 解析严格拒绝未实现套件 | `G2` 通过 IEEE 802.11-2012 Annex M.2.2 全套 6 组级联 `Michael MIC` 标准向量与 Annex M.2.4 `TKIP` 向量及篡改拒绝测试 | 代码已修复，待 G4 混合 AP 回归 |
| R13 | 成立 | `arc/pmon-m0-diag.h`, `arc/pmon-m0-diag.c`, `nt-toolchain/ylpower.c`, `nt-toolchain/rtl8187b_hw.h` | P1 | 在常驻 `KSEG0` `.bss` 分配共享自旋锁并通过 `M0_DIAG->ec_lock_kseg0` 暴露，`YLPOWER.SYS` 与 `RTL8187B.SYS` 统一通过 `KeAcquireSpinLock` + `CP0 Status.IE` 屏蔽串行化 `0x381..0x383` 访问 | `G1` 构建通过；`G3` 实测 `M0_DIAG->ec_lock_kseg0 = 0x802121c0` 有效 | 代码已修复，待 G4 EC+Wi-Fi 并发验证 |
| R14 | 成立 | `arc/pmon-m2-hal.c` (`m2_dispatch_bonito_ip6`) | P1 | 移除运行时翻转 `BONITO_INTPOL` 逻辑（保持固定低电平有效），并将风暴判定收紧为 `< 40 µs` (`delta_cp0 < 16000`) 且 `M0_DIAG->last_epc` 未推进连续达 `16384` 次 | `G1` 构建通过；`G3` 桌面与安装双模式 `storm_events = 0` | 代码已修复，待 G4 高吞吐并发验证 |
| R15 | 成立 | `arc/pmon-m0-entry.S` (`m3_norm_elo`) | P1 | 将 `PA >= 256 MiB` (`srl $k1, $k0, 22`) 与 `PFN == 0x02ff` (`M0_DIAG`) 检查移至颜色比较与 `m3_cache_mode` 分支之前，确保同色 MMIO/VRAM 永远强制 `CCA=2` | `G1` 机器码顺序核验与 `G2` 同色 `0x1fd00000`/`0x002ff000` 装填单测通过 | 已完成 G1–G3 闭环 |
| R16 | 成立 | `arc/Makefile`, `arc/pmon-clean.ld`, `build-all.sh` | P2 | `fat.o`/`ecoff.o` 补齐 `$(PMON_FLAGS)`，链接脚本全部可执行段添加 `=0x25082000` 安全 NOP 填充，`build-all.sh` 增加可执行段零 `0x00000000` 自动门禁 | `G1` 检查 `.text.entry`/`.text.done`/`.text`/`.pde.text` 全部 `zero_words = 0` | 已关闭 |
| R17 | 成立 | `nt-toolchain/cs5536ac.c`, `nt-toolchain/cs5536ac_dll.c`, `nt-toolchain/specs/cs5536ac_dll.json` | P2 | 实现独立后台工作线程 + FIFO `WAVEHDR` 队列，`WODM_WRITE` 立即异步返回，基于 `ACC_BM0_PNTR` 硬件消费字节触发 `WOM_DONE` 与单调 `WODM_GETPOS`，未播完 `WODM_CLOSE` 返回 `WAVERR_STILLPLAYING` | `G2` 多线程异步播放/`WAVERR_STILLPLAYING`/`WODM_GETPOS` 单元测试通过 | 代码已修复，待 G4 真机听感回归 |
| R18 | 成立 | `nt-toolchain/cs5536ac.c`, `nt-toolchain/cs5536ac_dll.c` | P2 | 新增 `IOCTL_CS5536_PAUSE/RESUME` 驱动 CS5536 `BM0` 原地暂停/恢复（不丢缓冲、冻结位置），`WODM_RESET` 停机并按 FIFO 顺序标记 `WHDR_DONE` 派发全部 `WOM_DONE` 后归零位置 | `G2` `PAUSE` 位置冻结、`RESTART` 续播与 `RESET` 队列排空回调单测通过 | 代码已修复，待 G4 真机回归 |
| R19 | 成立 | `nt-toolchain/cs5536ac_dll.c` (`wod_resample_chunk`) | P2 | 改为 `(in_idx, frac_q12)` 分相累加器，彻底消除 `in_frames << 12` 32 位移位溢出且零 64 位 `libgcc` 依赖 | `G2` `1,100,000` 帧 (`> 2^20` 帧，`4.4 MiB`) 重采样单测零截断通过 | 已关闭 |
| R20 | 成立 | `nt-toolchain/usbctl.c`, `PROJECT_HANDOFF.md`, 候选 `README.txt` | P2 | 按用户批准的方案 A：`ls`/`pull` 完整校验 VFAT LFN 序号连续性与 `8.3` 校验和（忽略孤儿残片），`push` 严格校验合法无冲突 `8.3` 短文件名并同步更新文档 | `G2` 有效 LFN、孤儿错校验和 LFN 与非法长名 `push` 拒绝单测全部通过 | 已关闭 |
| R21 | 成立 | `nt-toolchain/usbctl.c`, `nt-toolchain/ecctl.c`, `nt-toolchain/specs/usbctl.json` | P2 | 全面检查 `ReadFile`/`WriteFile`/`DeviceIoControl`/簇链截断错误，`pull` 失败自动 `DeleteFileA` 清理残缺文件并返回非零退出码；`ecctl cache` 明确标注 `same_color_rate` 语义 | `G2` 截断簇链 `pull` 残缺文件自动删除与非零退出码单测通过 | 已关闭 |
| B01 | 成立 | `arc/pmon-m0-boot.c` (`verify_common_hal`, `m0_os_install`, `m0_setup_install`) | 边界 | 提取只读预检阶段：写入前完整校验 `NTOSKRNL.EXE`、`NTKRNLMP.EXE` 与 `HAL.DLL` (`csum=0x7e00` + 全部 26 处补丁 RVA、`Zw*` 桩与 NOP 位点)，并放入 `.pde.text` | `G2` 实盘镜像 `MIPS/HAL8089B.DLL` (`csum=0x1018a`) 及 26 处突变负向测试全部零写入拦截；`G3` 桌面/安装双模式引导通过 | 已关闭 |
| B02 | 成立 | `nt-toolchain/usb8089_msc.h` (`usb_msc_sync_mdl_caches`) | 边界 | 按 `Mdl->PfnArray` (`mdl + 0x1c`) 逐物理页刷新四色 L1-D (`cache 1`)、`KSEG0` L1/L2 (`0x15`+`0x17`) 与读完成路径 L1-I (`cache 0` + `DiagI`)，覆盖跨页与不同虚地址别名 | `G1` 机器码核验包含 `cache 0x00/0x01/0x15/0x17` | 代码已修复，待 G4 U 盘加载执行回归 |

### 7.2 G1–G3 门禁证据与 QEMU 模型覆盖边界说明

1. **`G1` 静态与构建门禁（已通过）**：
   - 执行 `./build-all.sh --candidate-dir .../scratch/candidate`，`arc/` 与全部 12 个 NT PE 目标在 `-Wall -Wextra -Werror` 下零警告构建通过，零 `libgcc` 未解析符号，`.reloc` 三基址校验与 `.pdata` 检查全部通过；
   - `NT8089B.ELF` 全部 `SHF_EXECINSTR` 段（`.text.entry`、`.text.done`、`.text`、`.pde.text`）扫描确认 `zero_words = 0`。
2. **`G2` 隔离逻辑验证（已通过）**：
   - `scratch/test_wp1_boot_cache.py`：实盘提取 `NTOSKRNL.EXE`、`NTKRNLMP.EXE`、`SET899/HAL8089B.DLL` (`csum=0x7e00`) 与不兼容原型 `MIPS/HAL8089B.DLL` (`csum=0x1018a`) 验证 `B01` 只读预检，并验证 `R01`/`R15` 四色 + 64 槽 JTLB 状态机；
   - `scratch/test_wp2_wp4_wp5.c`：直接编译 `rtl8187b_crypto.h` 与 `cs5536ac_dll.c`，通过 IEEE 802.11-2012 Annex M.2.2/M.2.4 官方测试向量、`R02` 金丝雀边界、`R10/R11` 防重放/防 KRACK 矩阵、`R03/R04` 队列回收状态机与 `R17/R18/R19` 多线程异步音频 + `1.1M` 帧重采样测试；
   - `scratch/test_wp3_fat_usbctl.c` + `/sbin/fsck_msdos -n`：直接编译 `usbctl.c` 对临时 `FAT32`/`FAT16` 镜像验证 `R07/R08/R09/R20/R21`，写故障回滚后经 macOS `/sbin/fsck_msdos -n` 独立校验确认零孤儿簇、零目录错误、退出码 `0`。
3. **`G3` QEMU-8089B 集成回归（已通过，附模型边界声明）**：
   - 使用 `tools/qemu-8089b/bin/qemu-system-mips64el` (`-M fuloong2e -cpu Loongson-2F-8089B`, 64-TLB + `sm712-8089b` + `rtl8139` + `pci-ohci` + `usb-ehci`) 在 `snapshot=on` 只读快照模式下完成：
     - **Mode 1 中文桌面启动**：注入候选 `NT8089B.ELF`、`SM712.SYS`、`RTL8139.SYS`、`CS5536AC.SYS`，成功渲染 `1024×600` 16-bit 中文登录界面（`M0_DIAG: magic=0x44494147, ip7=1521, ip6=25, ip2=44452, storm=0, freeze=0, bugcheck=0, ec_lock=0x802121c0`；`M3_CACHE: mode=2, same_color=176402, diff_color=2048, rate=98.85%`）；
     - **Mode 2 中文文本安装启动**：引导 `SM712-R7-SATA.img.gz` 选择菜单 `[2]`，成功进入中文“欢迎使用安装程序”界面（`ip7=1811, ip2=2420, freeze=0, bugcheck=0`）。
   - **QEMU 模型未覆盖边界（必须在 `G4` 8089B 真机执行闭环）**：QEMU TCG 不模拟物理 4-way VIPT L1 脏行驻留冲突（`R01`/`B02` 硬件电学效应）、EHCI 硬件异步预取缓存门铃微架构时序（`R04`）、CS5536 真实 `ACC_BM0_PNTR` 声卡 Codec 输出（`R17`/`R18`）、KB3310B 物理 EC 端口与板载 `0bda:8189` RTL8187B 空中射频交互（`R10`–`R13`）。

### 7.3 候选版本源码与构建产物 SHA256 清单

```text
c93e5337f91c0ccd065d833bb2588c8ee9a15336da3f1ed0d38789ca792fc8c0  PROJECT_HANDOFF.md
052f5175ed4f6b0efa3037528c1cfcbae8bc3f1c650802b4db349ee35ac1b0e0  build-all.sh
35e9c5d5d41aa4954612f68036d7b4b02c506c8a1b94407361f3b710176c1dcd  arc/Makefile
f565d5c7d9d88e7109871e41b0cfd19f27bc9027160af282c7344d1a2c52f66b  arc/pmon-clean.ld
9688b8c5361e212be295ce696118796e8b355b72e5df13b41a0ab9bdd10184f0  arc/pmon-m0-entry.S
9e4f632f7df8d378fb1b8d9c0cb656827d242468fe5aa1ce8483119a093147b3  arc/pmon-m0-boot.c
33c81927042492c76f50b17bf8a5da69888d3fb146399bdbc4999308485cd8a8  arc/pmon-m2-hal.c
2c497fb2f686cd215dbd33b1a751f14e2ff6bd15c92a6d2fa57847eac58707b4  arc/pmon-m0-diag.h
8f10e9d2690d453ce2a8b73152dcd63c815f9332858a807dd63b0747c5585bfd  arc/pmon-m0-diag.c
2fa61814320b3388c439a68a9b159a7210690740f9b5825163b8e43b6732f696  nt-toolchain/rtl8139.c
32ddc9b1930cb230a9b5f6dbf75f78dd5d97db0cb519e8376e872d836fc29e5c  nt-toolchain/usb8089_defs.h
f8af3b61560a466aef92ba4ca55d28e364e5ecbbfc1cad47dec797b47fe32d67  nt-toolchain/usb8089.c
b50e16a2ef050c3768dc4840d44b1a04a35d057d75b365044bee60ed52b5b83c  nt-toolchain/usb8089_hcd.h
72d81d1110ec585c7adf7143e5c4b8e5184e458159548d15cf2357107aa4aad7  nt-toolchain/usb8089_hid.h
eaa51084d4e90162035bf7bd6f4b58952efe21a0c2f245d915d0569d1e641fcd  nt-toolchain/usb8089_msc.h
4285a960f5b03ccfa25c84f62614640360d86c3789af8260a1791023f97ea6bd  nt-toolchain/rtl8187b.c
231090e67ec2be7a7a82624c81660c2c5c969dc7d9ecbde40889c7f91b710bd0  nt-toolchain/rtl8187b_crypto.h
faf6fb0df3609e19be9c0112f5b02da997020233f82f226d3515a10f224c577f  nt-toolchain/rtl8187b_hw.h
55c4cba40b03ad3ec690b156c640fddf1debc12db8c7f178e5bf455cd4860be1  nt-toolchain/ylpower.c
597998af15059e629e255e1ec0d798f47ec9154d5de0b1aed73fbd3dd22c3dad  nt-toolchain/ecctl.c
ca67696f3e23fc85e6cc64718bb69e2b478524e8dba976bb3a5500add005c6aa  nt-toolchain/cs5536ac.c
eb26f0c919c4d5fc9cc7470a6f6526849792b6f476f3c9616370998be899151a  nt-toolchain/cs5536ac_dll.c
6cba330727c6e1abdfaf5bbb32cf25f5593d5cd2c8f20cdab621d77a40abb4a8  nt-toolchain/usbctl.c
66875b01e0c378768a76b9b33d1affde19a124dffd5203b70917f0ff59e9d288  candidate/Yeeloong8089B-NT351/SHA256SUMS
a88d38a70343f464cbe2b42f842cfb3439bb347201e78920feeb64795daa1096  candidate/Yeeloong8089B-NT351/NT8089B.ELF
2cb61f834d0c806227c7751dd60c33b69e4a33157c0356eee2cd40504792a7a1  candidate/Yeeloong8089B-NT351.zip
```

**八、第二轮发布前复审：13 项追加发现与待交叉核对清单（2026-11-29）**

### 8.1 审查范围、证据等级与版本关系

本节追加第二轮审查结果，保留第一至第七节全部原文、结论和哈希记录。第七节是上一轮修复方的实施与验收记录；本节是对该批修复的再次检查。两者存在冲突时，应登记为待交叉核对项，不得仅凭原“已关闭”或“待 G4”状态跳过源码问题。

本轮结论为：**暂不建议将候选版本提升为正式发布版。** 下列问题包含修复引入的回归、旧问题未闭环和新增遗漏，不能全部归为“仅等待 G4 真机验证”。本节编号 `RR01–RR13` 独立于原 `R01–R21`、`B01–B02`，便于交叉核对。追加项的优先级不降低原问题的级别，尤其不降低原 `R01` 的 `P0` 定级。

范围和约束：

- 审查对象为 NT 3.51 的当前修复源码、交接记录及可访问发布文件；工作区新增 NT4 文件不纳入本轮结论。
- 审查期间未修改项目源码或发布产物；本次按用户要求只追加本审查文档，未更新 `PROJECT_HANDOFF.md` 或覆盖第七节记录。
- 本轮未重新执行完整构建、QEMU 启动或 8089B 真机验收，不能据此宣称重新通过 G1、G3、G4。
- “源码确认”指控制流、参数使用、状态更新或规范常量已有直接依据；“隔离验证”指抽取当前函数、替换硬件或系统依赖后的宿主验证，不等同于驱动集成测试或真机 DMA 时序证明；“待核实”指本轮无法取得对应文件或原始结果。

版本与证据核对结果：

| 项目 | 本轮结果 | 可得出的结论及限制 |
|---|---|---|
| 第 7.3 节源码和文档哈希 | 23 项全部匹配当前文件 | 本轮审查对应这 23 项记录；不能推导为整个工作区或最终二进制已认证 |
| 正式发布目录清单 | `SHA256SUMS` 中 25 项全部通过 | 正式目录仍为原基线；清单本身 SHA256 为 `c12bce64846e155d0013a50410bcc03cd163e4512a70c9edccd4726a26035268` |
| 正式目录与 ZIP | 26 个非 `.DS_Store` 文件内容一致 | 原正式包未被候选修复替换 |
| 第 7.3 节候选产物 | 候选 `SHA256SUMS`、`NT8089B.ELF`、ZIP 未取得 | 3 项哈希尚未独立核实；应称“证据缺失”，不能称“哈希不匹配” |
| 第 7.2 节三个 `scratch/test_wp*` 文件 | 本轮未找到 | 未独立复跑原测试；本节指出的是当前代码及已取得证据的缺口，不推断缺失测试脚本的具体实现 |

上一轮审查中生成的临时隔离验证文件位于：

`/var/folders/8k/q6_3pswx3h143y6d42_9c8km0000gn/T/nt351-review-2qsyq4p8/`

其中包括 `fat_partial_write.c`、`usb_timeout_ownership.c`、`audio_stalled_completion.c`。该目录仅用于定位已有临时证据，不属于项目内归档的正式测试资产，可能被系统清理。交叉核对方应审查依赖替身及函数抽取方式，重新验证并归档最终测试源码、命令、输出和 SHA256。以下是当时记录的关键输出；这些是**缺陷行为被观察到**，不是修复验收通过：

```text
FAT second-mirror write failure: returned_cluster=0 FAT1[2]=0fffffff FAT2[2]=00000000 cache_lba=1
EHCI no IAA, ASS still active: after 50 ticks state=0 (0=FREE), iaa=0
OHCI frame fixed, HC still operational: after 3 ticks state=0 (0=FREE)
Audio hardware consumed=0 after 400ms: DLL consumed=4096, submitted=4096
TKIP S-box 256-entry AES/GF derivation discrepancies: [('0xbc', '0xcaad', '0xcaaf')]
```

### 8.2 优先级与原问题对应表

全部追加项当前状态均为“待其他 Agent 交叉核对；尚未实施本节建议修复”。

| 追加 ID | 优先级 | 对应原项 | 问题 | 主要证据 |
|---|---|---|---|---|
| RR01 | P1 | R01 | D-cache 刷新函数以 Length 索引 PFN 状态位图 | 汇编参数及读写路径 |
| RR02 | P1 | R01 / B02 | 显式 CCA=2 RAM 映射绕过 PFN 状态升级 | 汇编分支及第七节声明对照 |
| RR03 | P1 | R04 / R06 | 无硬件释放确认仍按超时回收 DMA 描述符 | 源码 + 当前函数隔离验证 |
| RR04 | P1 | R04 | ISR 与轮询可重复计算同一个 IAA | 中断与轮询交错分析 |
| RR05 | P1 | R05 | 句柄 generation 检查与实际提交之间存在空窗 | 参数传递及锁内校验分析 |
| RR06 | P1 | R08 | FAT 副本部分写入、回滚失败未完整处理 | 源码 + 当前函数隔离验证 |
| RR07 | P1 | R09 | 裸写租约没有绑定介质 generation | 介质刷新与 RAW_WRITE 路径 |
| RR08 | P1 | 新增 | BOT 短传输和 residue 未纳入完成判断 | 数据阶段及 CSW 处理 |
| RR09 | P1 | R21 | 卷刷新失败后仍可报告安全弹出 | 用户态返回值与调用路径 |
| RR10 | P1 | R10 / R11 | 相同 GTK 再安装会降低组播接收序号状态 | 密钥安装与 RSC 更新路径 |
| RR11 | P1 | R12 | TKIP S-box 的 `0xBC` 项常量错误 | 全表独立推导 + 上游实现 |
| RR12 | P2 | R18 | BM0 暂停命令使用保留值 `0x02` | 源码 + AMD 数据手册 |
| RR13 | P2 | R17 / R21 | 音频停滞及写入失败仍可被计为播放完成 | 源码 + 当前函数隔离验证 |

### 8.3 逐项证据、修复方案与验收标准

#### 8.3.1 RR01：缓存刷新错误清除其他 PFN 的状态

**证据与影响：**[arc/pmon-m0-entry.S:484](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:484) 标明 `a0=Color, a1=PageFrame, a2=Length`；函数物理页刷新也使用 `$a1`，但 [516 行后的位图清除](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:516) 使用 `$a2` 计算字索引和位号。长度 4096 会清除 PFN `0x1000` 的状态，而非目标 PFN。若该页仍有非缓存别名，后续同色映射可能重新被允许为 CCA=3。属于新增修复回归，当前为源码确认，未声称已在真机复现由此产生的崩溃。

**修复方案：**核实 HAL 调用 ABI 并消除 Length/PFN 混用；同时明确位图重置的生命周期条件。普通 flush 不能等同于页面已回收，单纯将 `$a2` 改为 `$a1` 不足以闭环。核对 [m3_hal_change_color_page:459](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:459) 的类似清除行为，只有旧映射已退出且完成必要一致性处理后才允许恢复缓存资格。

**验收标准：**

- G1 核对修复后二进制的参数寄存器和位图索引，保留反汇编及输入 HAL 的版本证据。
- G2 使用不同 PageFrame/Length 组合，证明刷新 A 页不会更改 B 页标记；覆盖长度 4096、不同颜色及诊断页保护。
- G2 证明普通 flush、颜色变更和真正页面回收分别遵守定义的状态转换；仍有活动别名时不得提前恢复 CCA=3。
- G4 在页面复用和缓存压力下验证数据一致性，不能以一次桌面启动代替生命周期覆盖。

#### 8.3.2 RR02：显式非缓存 RAM 映射没有进入一致性状态机

**证据与影响：**[arc/pmon-m0-entry.S:43](/Users/chengyiqun/Documents/Project/loongson_support/arc/pmon-m0-entry.S:43) 仅允许有效 CCA=3 进入规范化逻辑，CCA=2 直接跳到出口。第七节“显式 CCA=2 触发升级与 JTLB 降级”的描述因此与源码不一致。同一 RAM PFN 可以已有 CCA=3 映射，再装入不触发升级的 CCA=2 映射。

**修复方案：**先区分 RAM 与 MMIO，将 RAM 显式 CCA=2 纳入 PFN 状态转换和既有映射协调；保留 MMIO/VRAM 禁止缓存规则。另行建立 KSEG0 直接映射访问约束：TLB 位图和 JTLB 降级不能改变 KSEG0 的缓存属性，不能仅凭 TLB 状态机宣称全部别名问题已解决。

**验收标准：**

- G2 覆盖先 CCA=3 后 CCA=2、相反顺序、同色/异色、不同 ASID、双页及兄弟 EntryLo；目标 PFN 状态和全部相关活动项必须符合统一策略。
- G2 验证 MMIO/VRAM 不进入 RAM 位图或缓存刷新范围，诊断页策略保持有效。
- G1 列出 KSEG0 与非缓存访问的所有相关入口及其约束；G4 验证脏行、别名切换和 DMA 并发下的内容一致性。
- 第七节闭环描述必须以实际实现为准；该项与 RR01、B02 合并检查整体不变量。

#### 8.3.3 RR03：USB 超时回收绕过硬件所有权确认

**证据与影响：**[usb8089_hcd.h:1243](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1243) 的 EHCI/OHCI 回收条件包含 `unlink_age >= 3` 或 `>= 50`；[1118 行同步回退](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1118) 等待 ASS 清零后未检查是否超时，仍推进确认计数并可能恢复调度。隔离验证观察到 EHCI 无 IAA 且 ASS 有效时 50 tick 后 FREE；OHCI 保持 Operational 且帧号不动时 3 tick 后 FREE。时间经过不能证明硬件已放弃描述符，提前重用可导致 DMA 内存破坏。

**修复方案：**超时只触发错误恢复，不直接授权回收；描述符和缓冲必须保持隔离，直到取得有效撤链确认或确认控制器已停止/复位。停止失败须返回错误并保持资源所有权，不能伪造 IAA 计数。同步传输、异步传输、初始化失败清理、关机和模式切换共用明确的停止结果。

**验收标准：**

- G2 固定 IAA、ASS、帧号及 HALT 状态，证明无确认时无论等待多久都不进入可复用状态。
- G2 覆盖确认延迟、停止成功、停止失败、复位失败；失败时不释放 DMA 内存，不恢复不安全调度。
- G1 核查各清理调用者确实处理停止失败；G4 在传输中拔插、关机和切换模式，确认不存在停机前重用。

#### 8.3.4 RR04：IAA 事件可能被 ISR 和轮询重复计数

**证据与影响：**[轮询读取与确认:1225](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1225) 和 [ISR:1709](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1709) 都会读取、清除 IAA 并递增各自计数。轮询读到 IAA 后被 ISR 抢占，ISR 处理该位，恢复后轮询仍使用旧读值再计一次。`iaa_isr_seq + iaa_poll_seq` 会重复确认；普通 `async_lock` 未与该 ISR 建立中断级同步。本项证据为静态交错分析，尚无本轮真机时序复现。

**修复方案：**为确认事件指定唯一处理者，或以正确 DIRQL 同步机制完成读取、清除和记账；将确认关联到实际 doorbell/撤链批次。不要通过增加计数器数量替代事件去重。

**验收标准：**

- G2 在轮询读取后、W1C 前后以及计数前后安排 ISR 交错，任何一个硬件事件最多确认一次。
- G2 覆盖旧 pending IAA、新撤链批次和连续 doorbell，旧事件不得释放新批次资源。
- G4 高负载异步传输和撤链期间核对提交、确认、回收的批次对应关系。

#### 8.3.5 RR05：设备句柄校验后的 generation 被重新取值

**证据与影响：**[usb_resolve_handle:1638](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1638) 校验句柄后返回可变 `USB_DEV*`；[下层传输入口:1172](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_hcd.h:1172) 再从对象读取 `expected_gen`。若两步之间拔插并复用槽位，下层会把新 generation 当成期望值，锁内复核仍通过。异步提交与取消入口也应检查同类空窗。静态路径可确认风险，尚未在本轮执行完整热插拔调度测试。

**修复方案：**调用者句柄中的 generation 必须作为不可变期望值传递到最终锁内验证；同时核对设备槽位、控制器和地址。不得使用可变对象当前值替代句柄的身份约束。取消操作同样只能影响对应代次。

**验收标准：**

- G2 在句柄解析与取锁之间替换同槽设备，旧句柄的同步、异步和取消操作均不得作用于新设备。
- G2 模式切换后的旧句柄全部失效，新句柄可正常使用；失败请求不得留下描述符或未完成回调。
- G4 完成反复拔插与原计划模式切换回归，并保存设备代次和完成状态记录。

#### 8.3.6 RR06：FAT 多副本提交与回滚错误不完整

**证据与影响：**[fat_set_clus:315](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:315) 逐份写 FAT，后续副本失败便返回，缓存只在全部成功时失效；分配函数随后返回零，未将部分成功的簇留给调用者处理。[fat_free_chain:360](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:360) 忽略每次 `fat_set_clus` 结果。隔离验证得到 FAT1[2]=EOC、FAT2[2]=0、分配返回零且缓存仍有效。CoW 文件写入顺序尚不足以支持任意失败后的“零孤儿簇”承诺。

**修复方案：**记录部分元数据提交与待清理簇，传播分配及回滚错误，针对可能改变磁盘的写入正确失效缓存；失败后核对副本和目录提交状态。无法确认是否提交时，不得盲目释放可能已被目录引用的新链，也不得宣称已经成功回滚；应保留恢复信息并明确报告需要检查介质。

**验收标准：**

- G2 分别在每份 FAT 写入、簇链接、数据写入、目录提交、旧链释放和回滚写入处注入失败。
- 可恢复失败必须保留旧文件正确内容、无交叉链或丢失引用，FAT 副本一致；使用独立 `fsck_msdos -n` 核验。
- 持续 I/O 故障无法修复时必须返回非零状态并说明未恢复，不能把“报告失败”记为“零错误修复通过”。
- 覆盖写入可能已经到盘但返回失败的目录提交边界，防止释放已被引用的链。

#### 8.3.7 RR07：裸写租约没有随介质更换失效

**证据与影响：**[介质刷新:289](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_msc.h:289) 会响应介质缺失、UNIT ATTENTION 和重新识别，却不撤销旧 `raw_lock_fo`；[RAW_WRITE:349](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089.c:349) 仅按 FAT32 属性与文件对象检查权限。读卡器不拔、只更换 SD 卡时，旧租约可能继续操作新卡，用户态卷参数仍可能来自旧卡。

**修复方案：**为介质增加独立 generation，并绑定裸写租约及卷参数；在移除、介质变化、弹出和重新识别时使旧租约失效。用户态取得有效租约后再读取并绑定 BPB，发生变化即终止旧事务，不能沿用旧参数重试写入。

**验收标准：**

- G2 同一 USB 读卡器更换为另一 FAT32 介质后，旧租约、旧 BPB 和进行中的写事务都不能继续使用。
- G2 覆盖 FAT32/FAT16 互换、相同容量不同内容、UNIT ATTENTION、无介质到重新插入和显式 eject/rescan。
- G4 使用可丢弃测试卡验证只换卡的路径，新卡未被旧操作修改，重新获取租约后才允许写入。

#### 8.3.8 RR08：BOT 数据阶段长度及 residue 未校验

**证据与影响：**[usb8089_msc.h:107](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usb8089_msc.h:107) 不保留数据阶段实际长度用于最终判断；数据阶段错误可被后续读取 CSW 的结果覆盖。`dCSWDataResidue` 未参与完成检查，最终 CSW 状态为零即返回成功。固定块读写可能因此将短传输当成完整完成。

**修复方案：**分别保留数据阶段状态和实际长度，联合 CSW 签名、tag、状态与 residue 作出命令完成判断。区分固定长度 READ/WRITE 与按协议允许较短回复的命令；一致地向上层传播实际完成量或错误。

**验收标准：**

- G2 固定块请求覆盖完整成功、短传输加成功 CSW、非零 residue、residue 超范围、数据阶段错误及不一致 CSW；不完整请求不能报告完整成功。
- G2 验证 INQUIRY 等允许短回复的命令不会因一刀切长度检查产生兼容性回归。
- G4 在可丢弃介质上做读写内容校验及错误恢复验证，不能仅以 I/O 返回成功作为数据正确证据。

#### 8.3.9 RR09：卷刷新失败仍可继续弹出或切换模式

**证据与影响：**[flush_slot_volume:1165](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:1165) 返回 `void`，不传播查询、打开卷和 `FlushFileBuffers` 的失败；[eject 调用:1258](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/usbctl.c:1258) 仍继续弹出并可能输出安全移除提示。`sync` 和模式切换也不能判断必要刷新是否成功。缓存数据可能未持久化便被移除。

**修复方案：**返回明确的成功、无需刷新或失败结果，传播错误和非零退出码；必要刷新失败时停止后续弹出或模式切换。保留 FAT32 未被 FASTFAT 挂载的区别，不能将预期跳过和实际刷新失败混为成功。

**验收标准：**

- G2 分别使卷查询、打开及刷新失败，验证退出码非零且不会调用弹出或切换 IOCTL。
- G2 成功路径仍执行规定顺序；无介质和无需 NT 卷刷新的路径有明确语义。
- G4 在 FAT16 已挂载且有写入缓存的场景验证刷新、弹出与重新插入后的数据内容。

#### 8.3.10 RR10：相同 GTK 再安装降低接收序号状态

**证据与影响：**[wifi_seed_gtk_rsc:842](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:842) 无条件写入接收状态，零 RSC 还清除 valid；[GTK 安装:870](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b.c:870) 没有识别相同密钥后保留已有高水位。PTK 的重复安装保护不覆盖这里。合法握手再次携带相同 GTK 时，EAPOL 计数递增也不能保证数据接收序号不回退。

**修复方案：**使 GTK 安装幂等，按实际密钥身份及其生命周期处理状态；同一密钥保留已有接收高水位，不能仅因 KeyID 或握手实例变化就重置。只有确认安装真正的新密钥时才初始化对应接收状态。

**验收标准：**

- G2 对同一密钥重复安装验证接收状态单调且不被置为无效。
- G2 覆盖 PTK 更新携带不变 GTK、相同密钥的槽位处理及真正组密钥轮换；新密钥初始化不影响其他活动密钥状态。
- G4 在受控 AP 正常重传、组密钥更新和重连流程中验证互通与状态保持。仅采用防御性状态测试，不以对外部网络的主动攻击作为验收步骤。

#### 8.3.11 RR11：TKIP S-box 索引 0xBC 的常量错误

**证据与影响：**[rtl8187b_crypto.h:658](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/rtl8187b_crypto.h:658) 中该项为 `0xCAAD`，独立 AES/GF 推导应为 `0xCAAF`，全 256 项比较发现这一处差异。[Linux TKIP 原始实现](https://raw.githubusercontent.com/torvalds/linux/master/net/mac80211/tkip.c) 的对应表项也是 `0xCAAF`。使用到该项的密钥混合会出错，影响部分合法 Group-TKIP 数据的解密；已通过的有限向量不足以证明整个表正确。

**修复方案：**修正常量；增加基于独立推导或固定版本权威数据的全表一致性检查，避免使用同一错误表生成期望结果。

**验收标准：**

- G2 全 256 项一致，保存推导方法、输入和比对输出。
- G2 重新运行标准 Phase-1/Phase-2、Michael MIC 和完整解密向量，覆盖会访问该表项的合法输入。
- G4 重新验证原计划的混合 AP / Group-TKIP 互通；同一实现的自加密、自解密不能替代独立预期值。

#### 8.3.12 RR12：BM0 暂停命令使用保留值

**证据与影响：**[cs5536ac.c:509](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac.c:509) 向 `ACC_BM0_CMD` 写 `0x02`。AMD《CS5536 Companion Device Data Book》33238G §6.3.2.7、印刷页 253 明确将 BM_CTL 的 `10b` 定义为保留值，`11b` 才为暂停已启用的 bus master。参考：[AMD 原始手册](https://www.amd.com/content/dam/amd/en/documents/archived-tech-docs/datasheets/33238G_cs5536_db.pdf)。软件 paused 标记不能保证硬件已经暂停。

**修复方案：**按寄存器定义使用 `0x03` 暂停并核对恢复语义，保持所需字节序和其他位约束；检查启用、暂停、恢复与停止的状态转换，避免把暂停误当成重新启动。

**验收标准：**

- G2 确认实际寄存器写值，而不仅检查 paused 布尔状态；覆盖已停止、已暂停、播放中暂停及重复恢复。
- G4 在周期中途暂停，硬件播放位置冻结；恢复后从相应位置连续播放，无清空队列、重头播放或越过 PRD 边界。

#### 8.3.13 RR13：音频停滞和写入失败被伪装成正常完成

**证据与影响：**[wod_sync_consumed_locked:282](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:282) 在硬件位置停滞超过 300ms 后使用墙钟推进消费量；[写入路径:421](/Users/chengyiqun/Documents/Project/loongson_support/nt-toolchain/cs5536ac_dll.c:421) 忽略 `WriteFile` 结果与 `written`，按请求量增加提交计数。隔离验证中硬件消费始终为零，400ms 后 DLL 将 4096 字节全部计为已消费。这会使未播放数据被视为完成，影响 `WOM_DONE`、缓冲区重用及位置报告。

**修复方案：**真实硬件路径依据可靠硬件消费量报告正常完成；停滞、查询失败和写入失败进入明确错误处理。若保留模拟后端，应显式区分，不能在真实硬件故障时自动冒充正常进度。提交计数根据实际成功写入量更新，并定义失败时队列的终止和回调语义。

**验收标准：**

- G2 硬件位置固定超过 300ms 时，不得增加正常播放消费量或触发正常完成。
- G2 覆盖短写、写失败、位置查询失败、恢复、暂停及 reset；检查计数、队列归属和回调次数，避免修复后永久等待。
- G4 使用已知声音及硬件位置记录核对实际播放、GETPOS 和完成回调；QEMU 墙钟模拟不能作为真实 Codec 播放完成的证据。

### 8.4 交叉核对顺序与重新关闭要求

建议修复和核对顺序为：

1. **缓存与引导基础：RR01、RR02。** 先确定 PFN 状态生命周期、显式非缓存映射及 KSEG0 约束，再检查 B02 整体一致性结论。
2. **USB 所有权与身份：RR03、RR04、RR05。** 先确保资源不提前释放、请求不跨设备代次，再进行依赖这些基础的存储验收。
3. **介质完整性：RR06、RR07、RR08、RR09。** 使用可丢弃介质或隔离镜像完成失败矩阵及独立文件系统检查。
4. **无线和音频：RR10、RR11、RR12、RR13。** 完成协议状态、常量及错误传播修复，再进行硬件互通和听感回归。
5. **候选产物与 G4/G5。** 固定可访问的候选目录和完整输入清单，补齐测试脚本、构建命令、日志、二进制哈希及对应源码版本，再执行真机验收与用户签收。

交叉核对方对每项填写：

| 字段 | 要求 |
|---|---|
| 核对结论 | 成立 / 部分成立 / 不成立 / 证据不足；不得只填“已修复” |
| 依据 | 对应源码版本、精确函数或机器码、必要规范及测试输入条件 |
| 分歧说明 | 如否定本项，指出哪一个前提不成立，并附能解释控制流或硬件语义的证据 |
| 实施状态 | 未修改 / 已修改待验收 / 已验收；与核对结论分开 |
| 验收记录 | 命令、输入、预期、实际输出、退出码和各门禁覆盖范围 |
| 交付对应关系 | 测试源码、修复源码、构建产物及清单 SHA256，确保验证与交付是同一版本 |
| 剩余边界 | 明确未被宿主单测或 QEMU 模拟的硬件行为及其 G4 结果 |

原 R01、R04–R06、R08–R12、R17–R18、R21 的相关闭环状态需要在本轮追加项核对后重新判定；本节没有改写其历史状态。对于 B01、R02、R07、R15、R16、R19，本轮源码检查未发现前述同类回归，但不据此重新授予候选二进制或真机门禁通过结论。SM712 等其他路径本轮未提出新的已确认缺陷，也不表示对全部输入和硬件状态作出无遗漏保证。

### 8.5 本次文档追加的保全记录

- 追加前本审查文档长度：`50052` 字节。
- 追加前本审查文档 SHA256：`0239b9b56bd8ce8c63f547d5250466e58f3f968db4c2a2b548fd5c6885859d05`。
- 第一至第七节按原始字节保留；新增内容仅位于原文件末尾。
- 本节为审查建议及待核对清单，不表示用户已授权实施修复，也不表示其中任何一项已通过修复后的验收。


---

## 九、第二轮发布前问题（`RR01`–`RR13`）交叉核对、修复闭环与门禁复核记录

- **执行日期**：2026-11-29
- **执行依据**：经用户审阅批准的第二轮修复方案（针对第八节 `RR01`–`RR13` 共 11 项 P1、2 项 P2 及第 8.1 节跨 Agent 可复核交付要求）
- **原文保全声明**：本节严格以文件末尾追加方式写入，第一至第八节（共 `74679` 字节，`SHA256 = 010cc0511fa6e58fb10453f361dae710b0227c3595b234a885c59d5cab911200`）原字节未作任何改动；正式基线目录 `release/Yeeloong8089B-NT351/`（`SHA256SUMS = c12bce64846e155d0013a50410bcc03cd163e4512a70c9edccd4726a26035268`）与 `release/Yeeloong8089B-NT351.zip` 保持原封不动。

### 9.1 仓内可复核候选产物与归档测试套件清单（解决第 8.1 节跨会话可见性问题）

为消除第一轮修复将候选包与测试脚本置于会话私有目录导致跨 Agent 无法直接复核的问题，本轮所有候选产物、带符号调试固件、测试源码、构建包装脚本及执行日志均已归档在当前工作区仓库内：

1. **隔离候选包构建命令与路径**：
   - 构建命令：`./build-all.sh --candidate-dir release/candidate-NT351`（退出码 `0`，`-Wall -Wextra -Werror` 零警告，无 `libgcc`，可执行 ELF 段零 `0x00000000` 机器字，全部 PE 零 `KeSynchronizeExecution` 导入）
   - 候选发布目录：`release/candidate-NT351/Yeeloong8089B-NT351/`
   - 候选清单：`release/candidate-NT351/Yeeloong8089B-NT351/SHA256SUMS`（`7a57e96a791bb878da2a89576132b7a91e513fd2c1f131bd3d8a46f5fb48c3e8`）
   - 候选压缩包：`release/candidate-NT351/Yeeloong8089B-NT351.zip`（`da402076a93c59b256206ea8d9cbd7082dfe79d68253b0fa564710cf9a8b926a`）
   - 候选调试符号固件：`release/candidate-NT351/nt8089b-debug.elf`（`13ab2bf98235ec06806642b85da02017a8c8e3100b4215da8f44376acf7a69a0`）

2. **候选核心二进制与修复源码 SHA256 对照表**：

| 候选产物 | 候选产物 SHA256 | 对应修复源码及 SHA256 |
|---|---|---|
| `NT8089B.ELF` | `1db1ebe546d4fa8237e1644a792d583a4fad773e5c1c8743d5bf8b5b0fe07ca9` | `arc/pmon-m0-entry.S` (`3448d5ea23b97c2d...`), `arc/pmon-m0-boot.c` (`cd64d1811e3c7dd5...`) |
| `M4_USB/USB8089.SYS` | `f3758ddd5451af73a293107773fd1fecbe399f16169d74e30fbc040b789fe925` | `nt-toolchain/usb8089.c` (`37851197a48e25b6...`), `usb8089_defs.h` (`2371960bac39de85...`), `usb8089_hcd.h` (`d4c7b8abfbadbb63...`), `usb8089_hid.h` (`9d9de871810c51f6...`), `usb8089_msc.h` (`3e1864f856e1f60e...`), `specs/usb8089.json` (`f3f66a2d666089a0...`) |
| `M4_USB/USBCTL.EXE` | `6e83dd19150ce68ee04d00edf7a7e335ab937602b66d244fd2537d24c6a13c52` | `nt-toolchain/usbctl.c` (`43e1d7cd9582de44...`), `usb8089_defs.h` (`2371960bac39de85...`) |
| `M4_WiFi_RTL8187B/RTL8187B.SYS` | `f3ea20106ac6c44a18204a6081dcf4a3541530b6762b6f039b56b538fcf231e2` | `nt-toolchain/rtl8187b.c` (`b20251075d8c05ec...`), `rtl8187b_crypto.h` (`d2db8a8ae8da7169...`) |
| `M2_Audio_CS5536AC/CS5536AC.SYS` | `84c91b9715047b218a1b633c00035c7fbcb1bd22506a87491e009876bf5c59bb` | `nt-toolchain/cs5536ac.c` (`bc678989fd2821f8...`) |
| `M2_Audio_CS5536AC/CS5536AC.DLL` | `6a827b09b915281f81b2c9e0955b63f1ae553fa06374755e84c39b1bd568a156` | `nt-toolchain/cs5536ac_dll.c` (`97c8766b0bc09a1a...`) |

3. **仓内归档 `G1`–`G3` 验证套件清单（`tests/nt351-pre-release/`）**：
   - 一键复现入口：`./tests/nt351-pre-release/run_all.sh --with-qemu`（退出码 `0`）
   - `run_all.sh`：`585cde5e48e4571ba86ed69cf361d47b4d5f05e05cc719e5d1dbe126a1ee7919`
   - `test_g1_g2_boot_cache.py`：`30932ac6076f3a46c599d0c7a72337a52585581db0155175262cc07d097827ec`
   - `build_host_wrappers.py`：`7762b798097932c06956fd67af6774c39be256dd00b5be7ec602d8d629eb5228`
   - `format_fat_images.py`：`23b84ab7fe2867b7c932d24606ee7911ae50ce2b74a2c45f4633bdbba22e6982`
   - `test_g2_usb_hcd_msc.c`：`1fdb017876cb96736ab728ca57bf373950b07a2021c2c53bf79e893a51722479`
   - `test_g2_fat_usbctl.c`：`3901a496ee9044db413ffe06654ad22dbbc292a04bf03beffe274f537a749852`
   - `test_g2_cs5536ac_sys.c`：`5d6da09dcba4756487e93dda248186caa522448e29d6694bc3a6003e66886a3f`
   - `test_g2_wifi_audio.c`：`1ddaa6262d54e657c0a282b61400499a0086e670b0bef16e276cc59bf160c283`
   - `test_g3_qemu_smoke.py`：`01e0d76739eb2e98e604c38d4c255176cc9aa96075117ba1bc8c618367c048a6`
   - `latest_gate_results.log`（完整标准输出与哈希存证）：`60145d248c156d8da3f7e56170bbeb567793baa5620e2f5478f61399ad5b04dc`

---

### 9.2 `RR01`–`RR13` 逐项七字段交叉核对与闭环表（按第 8.4 节规范）

#### `RR01`（P1）：`HalFlushDcachePage` 参数契约与 `m3_pfn_uncached` 回收前提

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | NT 3.51 MIPS `HalFlushDcachePage(ColorVa, PageFrame, Length)` 通过 `$a1` 传入 `PageFrame`、`$a2` 传入字节 `Length`（通常为 `4096 = 0x1000`），且 NT 内核在 `MmZeroPageThread`/`MiChangeColorPage` 中传入移位页颜色 `((color & 7) << 12)`；原 `arc/pmon-m0-entry.S` 误将 `$a2` 传给清位函数，且 `HalChangeColorPage`/`m0_zero_page` 未核实全 64 槽 JTLB 是否仍有其他有效 (`V=1`) 映射即清除 `m3_pfn_uncached[PFN]`。修复见 `arc/pmon-m0-entry.S` `m3_hal_flush_dcache_page`、`m3_reclaim_pfn_if_unmapped`、`m3_hal_change_color_page`（直接尾跳不改 `$sp`）及 `arc/pmon-m0-boot.c` `m0_extract_color`、`m0_zero_page`（兼容移位颜色，干净同色页走 `KSEG0` 高速清零，异色或 `is_unc` 页执行四色刷清 + JTLB 核验回收 + `KSEG1` 清零）。 |
| 分歧说明 | 无分歧；第二轮审查对 ABI 寄存器错用及残留别名过早恢复 `CCA=3` 的判定完全成立。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；首次 `G4` 桌面静置死机已根因修复，待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g1_g2_boot_cache.py` 直接加载并执行候选 `NT8089B.ELF` 真实 MIPS III 机器码）：① 置位 `PFN 0x1000` 后调用 `m3_hal_flush_dcache_page(va, 0x0123, 4096)`，`PFN 0x1000` 与 `0x0123` 位图保持原值不变；② 当 JTLB 仍存在同 PFN 有效映射（含奇数页 `EntryLo1` 兄弟项）时调用 `m3_hal_change_color_page` 与 `m0_zero_page`，`m3_pfn_uncached` 保持 `1`，后续同色 TLB 装填强制降为 `CCA=2`；③ 全部 JTLB 映射失效后再调用回收，位图清 `0` 且后续同色装填恢复 `CCA=3`；④ 核验移位颜色 `0x3000/0x1000/0x2000` 解码与同色干净页 `KSEG0` 快速通道。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g1_g2_boot_cache.py` (`30932ac6...`)；源码：`arc/pmon-m0-entry.S` (`3448d5ea...`)、`arc/pmon-m0-boot.c` (`cd64d181...`)；产物：`NT8089B.ELF` (`1db1ebe5...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | QEMU 不模拟真实 Loongson-2F 4-way VIPT L1/L2 硬件缓存行脏写回竞争；待 `G4` 在 8089B 真机执行桌面长时间静置、多轮编译/大文件 I/O 与 `ecctl cache` 验证零冻结零损坏。 |

#### `RR02`（P1）：显式无缓存 (`CCA=2`) RAM 映射升级与 `KSEG0` 直映 DMA 契约

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `m3_norm_elo` 遇到调用方显式请求的 `CCA=2` RAM PTE 时直接放行，未登记 `m3_pfn_uncached` 亦未击落既有同色 `CCA=3` JTLB 项；此外 MIPS `KSEG0` 不经 TLB，必须显式约束连续物理 DMA 缓冲的 `KSEG0` 生命周期。修复见 `arc/pmon-m0-entry.S` `m3_tlb_wi/wr_common`（全程屏蔽 `CP0 Status.IE` 保护蹦床上下文）与 `m3_norm_elo`（所有 `PA < 256 MiB` 且非 `0x02ff`、请求 `CCA != 3` 或异色的有效 PTE 统一进入 `m3_promote_pfn_uncached`，首次 `0->1` 执行四色刷清与 64 槽 JTLB 击落，重复装填跳过冗余刷洗），并在 `PROJECT_HANDOFF.md` 第三节红线 2 明文固化 `KSEG0` 三条契约。 |
| 分歧说明 | 无分歧；对 MIPS 硬件上 `KSEG0` 不受 JTLB 管控的物理事实已在交接文档与 `G1` 静态检查（核验 `RTL8139.SYS`、`CS5536AC.SYS`、`USB8089.SYS` 全部分配点均执行 `cache 0x15` + `cache 0x17` 后仅经 `KSEG1` 访问）中显式闭环。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`：在 `test_g1_g2_boot_cache.py` 中先建立同色 `CCA=3` 映射，再以显式 `CCA=2`（模拟 `MmMapIoSpace(..., FALSE)`）调用 `m3_tlb_wi_common`；实测 `m3_pfn_uncached` 置 `1`，既有 `CCA=3` 槽位被同步原地改写为 `CCA=2`，重复显式 `CCA=2` 装填跳过冗余缓存刷洗，后续同色 `CCA=3` 请求亦被钳制为 `CCA=2`。`G1` 反汇编确认三款 DMA 驱动均含 `cache 0x15` + `0x17`。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g1_g2_boot_cache.py` (`30932ac6...`)；源码：`arc/pmon-m0-entry.S` (`3448d5ea...`)、`PROJECT_HANDOFF.md`；产物：`NT8089B.ELF` (`1db1ebe5...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 `MmMapIoSpace` 驱动并发映射与 PCI 总线主控 DMA 压力需在 `G4` 真机网卡/USB/音频并发负载下验证。 |

#### `RR03`（P1）：USB 同步/异步超时与卸载路径的 DMA 硬件所有权隔离

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `usb8089_hcd.h` / `usb8089.c` 存在 `unlink_age >= 3`/`>= 50` 超时即回退 `PIPE_STATE_FREE`、同步传输超时后仅停调度位但未确认硬件停机即返回、以及 `Usb8089Teardown` 无条件 `MmFreeContiguousMemory`。修复见 `nt-toolchain/usb8089_defs.h`（新增 `PIPE_STATE_QUARANTINED`、`hc->dma_quarantined`）、`usb8089_hcd.h`（彻底移除 `unlink_age` 强制释放分支，新增 `usb_quarantine_hc_locked` 与返回 `BOOLEAN` 的 `usb_hc_halt_hw`，校验 EHCI `HCHalted=1` 及 OHCI `HCR=0 && HCFS != OPERATIONAL`）、`usb8089.c`（`Usb8089Teardown` 与模式切换遇未确认停机或已隔离 HC 时严禁调用 `MmFreeContiguousMemory`）。 |
| 分歧说明 | 无分歧；针对 OHCI 1.0 §7.1.3 硬件复位后 `HCFS` 转入 `SUSPEND` (`3<<6`) 而非 `RESET` (`0`) 的规范细节，`usb_hc_halt_hw` 校验 `hcr_done && (ctrl & OHCI_CTRL_HCFS_MASK) != OHCI_CTRL_HCFS_OPER`，兼顾真实 OHCI 硅片、QEMU 与卡死控制器故障注入。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_usb_hcd_msc.c`）：① 固定 EHCI `ASS=1` 无 `IAA`、固定 OHCI `FMNUMBER` 连续轮询 `200` 次，异步管道始终停留 `UNLINKING` 绝不退回 `FREE`；② 延迟送达 `IAA` 后正常回收为 `FREE`；③ 注入同步传输超时且控制器拒绝停机，管道与 HC 立即进入 `QUARANTINED`，后续提交被拒绝且调用 `Usb8089Teardown` 时 `MmFreeContiguousMemory` 调用计数严格为 `0`；④ 正常停机控制器卸载时正常释放 DMA。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_usb_hcd_msc.c` (`1fdb0178...`)；源码：`usb8089_defs.h` (`2371960b...`)、`usb8089_hcd.h` (`d4c7b8ab...`)、`usb8089.c` (`37851197...`)；产物：`USB8089.SYS` (`f3758ddd...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 NEC `uPD720102` 与 CS5536 控制器在异常拔插劣质 U 盘及 `usbctl mode ohci/auto` 下的硬件停机时序需由 `G4` 验证。 |

#### `RR04`（P1）：EHCI `IAA` 门铃与 ISR 的硬件关中断原子串行化及空闲快速返回

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | `async_lock` 运行在 `DISPATCH_LEVEL`，而 `Usb8089Isr` 运行在 `DIRQL`，原非原子代数对与软件轮询 `USBSTS_IAA` 存在跨 IRQL 竞态及 `iaa_pending` 置位期间新摘链管道漏敲门铃问题。经首次 `G4` 真机验证发现：若通过 `NTOSKRNL!KeSynchronizeExecution` 回调串行化，原版内核 `0x80376590: jalr $t0`（未补丁 `0x00000000` 延迟槽）从 `KSEG0` 跨段跳入 `KSEG2` (`0xFCxxxxxx`) 驱动代码会在 `100 Hz` 回收定时器下触发龙芯 2F BTB 物理总线死锁。故最终采用内联 `usb_irq_save_disable()` / `usb_irq_restore()`（保存并清零 `CP0 Status.IE` 屏蔽 `IP2/IP6` 硬件中断，配安全 NOP `or $1,$1,$0`，`< 0.4 µs` 零跨段间接跳转）包裹 `usb_ehci_iaa_op` 与单核 `Usb8089Isr` 严格硬件原子串行化，并在 `usb_reclaim_unlinking_locked` 顶部增加 `has_unlinking` 纯内存预检（空闲无 `UNLINKING` 管道时零关中断、零 PCI MMIO 立即返回）。 |
| 分歧说明 | 无分歧；单核 Loongson-2F 上屏蔽 `CP0 Status.IE` 物理阻止包括 `DIRQL` 在内的一切外部中断进入 `Usb8089Isr`，与 `KeSynchronizeExecution` 具备等价的 ISR 互斥强度且彻底根除跨段 `jalr` BTB 勘误。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g1_g2_boot_cache.py` + `test_g2_usb_hcd_msc.c`）：① `G1` 确认全套 PE 零 `KeSynchronizeExecution` 导入且 `USB8089.SYS` 含 `mfc0/mtc0 $12` 关中断原语；② 空闲 `200` 次 `10 ms` 回收 tick 零关中断、零 MMIO 快速返回；③ 同一批次摘链多条管道仅触发 `1` 次 `USBCMD_IAAD` 门铃；④ 首批 `IAA` 未完成时追加第二批摘链管道 (`batch_tag = gen + 1`)，首次 `Usb8089Isr` 仅释放第一批并自动续敲第 `2` 次门铃，第二次 `Usb8089Isr` 精确回收第二批。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g1_g2_boot_cache.py` (`30932ac6...`)、`test_g2_usb_hcd_msc.c` (`1fdb0178...`)；源码：`specs/usb8089.json` (`f3f66a2d...`)、`usb8089_defs.h` (`2371960b...`)、`usb8089_hcd.h` (`d4c7b8ab...`)、`usb8089.c` (`37851197...`)；产物：`USB8089.SYS` (`f3758ddd...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机桌面长时间静置（`>= 10` 分钟）及 NEC/CS5536 EHCI 真实 `IAA` 中断回收需在 `G4` 复测验证。 |

#### `RR05`（P1）：外部 USB 导出 API 句柄代数编码与传输锁内二次身份核验

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `Usb8089FindDevice` 返回低位仅含 `dev_idx + 1`，同槽位热拔插重枚举或入口检查后、获取 `xfer_lock`/`async_lock` 前发生设备替换会导致请求发往新设备。修复见 `nt-toolchain/usb8089.c`：`Usb8089FindDevice` 在位 `[30:5]` 编码 26-bit 非零枚举代数、位 `[4:0]` 编码 `idx + 1`（保留位 `31` 专供 `RTL8187B.SYS` `YL8187SIM` 仿真位语义），并在 `Usb8089ControlTransfer`、`Usb8089BulkTransfer`、`Usb8089SubmitAsyncBulk`、`Usb8089CancelEndpoint` 的 `xfer_lock`/`async_lock` 临界区内二次核对 `(expected_gen, hc_idx, usb_addr)` 及 `p->dev_gen`。 |
| 分歧说明 | 无分歧；额外核实了 `nt-toolchain/rtl8187b.c:1578` 使用 `(handle & 0x80000000u)` 判定 `YL8187SIM` 仿真路径，故将代数置于 `[30:5]` 避免将真实硬件误判为仿真模式。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_usb_hcd_msc.c`）：① 验证真实硬件句柄位 `31` 恒为 `0`（含 26-bit 回绕跳过 `0`）；② 同槽重枚举后旧句柄立即返回 `STATUS_NO_SUCH_DEVICE`；③ 通过测试钩子在入口快照后、进入 `xfer_lock`/`async_lock` 前模拟同槽热拔重插，`Control`/`Bulk`/`AsyncBulk` 均拦截拒绝且新设备收到 `0` 个误投递请求；④ 旧句柄 `CancelEndpoint` 绝不误摘新设备同端点管道。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_usb_hcd_msc.c` (`1fdb0178...`)；源码：`usb8089_defs.h` (`2371960b...`)、`usb8089.c` (`37851197...`)；产物：`USB8089.SYS` (`f3758ddd...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 `RTL8187B` 射频开关切换与外接 USB 设备并发插拔交互待 `G4` 验证。 |

#### `RR06`（P1）：`usbctl` FAT 扇区缓存失效、多镜像 FAT 回滚与目录项提交一致性

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `usbctl.c` 在第二份 FAT 镜像写失败时残留 `FAT1` 孤立簇且未失效 `g_fat_cached_lba`，更新文件时目录项写失败盲目释放 `new_first_clus`，回滚自身再次写失败时未向用户报告未恢复风险。修复见 `nt-toolchain/usbctl.c`：`raw_write_secs` 无论成败无条件置 `g_fat_cached_lba = 0xffffffffu`；`fat_set_clus` 备份原扇区并在任意镜像写失败时逆序回滚已改镜像并逐份读回比对；`cmd_push` 目录项写失败时先重读目录扇区核实 `new_first_clus` 是否已落盘，若任何回滚或清理失败则输出显式 `CRITICAL`/`UNVERIFIED` 告警并以退出码 `9` 提示立即运行 `chkdsk / fsck_msdos`。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_fat_usbctl.c` + `/sbin/fsck_msdos -n`）：① 复现第 8.1 节 Trace #1（`FAT1` 成功、`FAT2` 失败），`FAT1` 自动回滚至原字节，`fsck_msdos -n` 返回 `0`；② 多簇分配中途失败自动释放已分簇且两份 FAT 一致，`fsck_msdos -n` 返回 `0`；③ 覆盖更新已有文件时注入：a) 目录项未落盘写失败 -> 保留旧文件并回收新簇；b) 目录项实际已落盘但传输层报错 -> 重读识别已提交新簇绝不误释放；④ 回滚自身再次写失败 -> 返回退出码 `9` 并打印显式未恢复告警。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_fat_usbctl.c` (`3901a496...`)、`format_fat_images.py` (`23b84ab7...`)；源码：`nt-toolchain/usbctl.c` (`43e1d7cd...`)；产物：`USBCTL.EXE` (`6e83dd19...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机真实 SDHC 卡与大容量 FAT32 U 盘上的扇区写入耗时及异常掉电边界待 `G4` 可丢弃测试盘验证。 |

#### `RR07`（P1）：存储槽位介质代数 (`media_gen`)、卷签名与先加锁后读 BPB 绑定

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `RAW_LOCK` 仅绑定槽号与 `FileObject`，未绑定介质实例代数，且 `cmd_push` 先无锁读 BPB 再获取 `RAW_LOCK`，换卡或 `UNIT ATTENTION` 期间可跨卡沿用旧几何写坏新卡。修复见 `nt-toolchain/usb8089_defs.h`、`usb8089_msc.h`、`usb8089.c`、`usbctl.c`：槽位维护单调 `media_gen` 与 MBR/VBR FNV-1a `vol_sig`；检测 `sk == 0x06` (`UNIT ATTENTION`，含 `usb_msc_rw_blocks_locked` 读写路径)、介质消失、`eject`、`rescan` 均立即撤销 `raw_lock_fo` 并递增 `media_gen`；`IOCTL_USB8089_RAW_READ`/`RAW_WRITE` 强制校验 `hdr->media_gen == slot->media_gen`；`cmd_push` 改为**先获取 `RAW_LOCK` 拿到 `locked_gen`，再在该代数绑定下读取 BPB 与卷签名**。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_usb_hcd_msc.c` + `test_g2_fat_usbctl.c`）：① 持锁期间注入 `UNIT ATTENTION` (`06/28/00`) 或换入不同 `spc`/卷签名的新 FAT32 卡，旧 `media_gen` 的 `RAW_WRITE` 立即返回 `STATUS_MEDIA_CHANGED` / `ERROR_WRONG_DISK`，新卡 `0` 扇区被改写且 `fsck_msdos -n` 为 `0`；② 验证 `cmd_push` 首个原始扇区读请求发生于 `IOCTL_USB8089_RAW_LOCK` 成功之后。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_usb_hcd_msc.c` (`1fdb0178...`)、`test_g2_fat_usbctl.c` (`3901a496...`)；源码：`usb8089_defs.h` (`2371960b...`)、`usb8089_msc.h` (`3e1864f8...`)、`usb8089.c` (`37851197...`)、`usbctl.c` (`43e1d7cd...`)；产物：`USB8089.SYS` (`f3758ddd...`)、`USBCTL.EXE` (`6e83dd19...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机板载 `RTS5158` (`0bda:0158`) 热拔插换卡时的硬件 `UNIT ATTENTION` 序列待 `G4` 实测。 |

#### `RR08`（P1）：USB BOT 数据阶段错误保留与 `dCSWDataResidue` 双向校验

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `usb_msc_exec_scsi` 用后续 `CSW` 读取状态覆盖了数据阶段 `st`，且未校验 `dCSWDataResidue` 与传输层实收字节 `data_act`。修复见 `nt-toolchain/usb8089_msc.h`：独立保存 `data_st` 与 `data_act`；若数据阶段非 STALL 传输失败则即使 CSW 返回 `bCSWStatus==0` 仍判定失败；强制校验 `residue <= data_len` 且 `data_len - residue <= data_act`；`READ(10)`、`WRITE(10)`、`READ CAPACITY(10)` 强制要求 `xfer_done == expected_bytes`，`INQUIRY` 允许 `>= 5` 字节合法短响应。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_usb_hcd_msc.c`）：覆盖 ① 数据阶段超时 + CSW `status=0` -> 拒绝；② 实传 `512B`/`1024B` 但 CSW 谎报 `residue=0` -> 拒绝；③ `STALL` + `ClearFeature` 后 CSW 报 `residue=512` -> `READ(10)` 因短读被拒绝且调用方零脏字节冒充有效扇区；④ `residue > data_len` -> 拒绝；⑤ `18B` 短 `INQUIRY` (`residue=18`) -> 正常通过；⑥ 完整 `1024B` `READ(10)`/`WRITE(10)` -> 正常通过。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_usb_hcd_msc.c` (`1fdb0178...`)；源码：`usb8089_msc.h` (`3e1864f8...`)；产物：`USB8089.SYS` (`f3758ddd...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 不同主控芯片 U 盘/读卡器的真实短包与 STALL 恢复兼容表现待 `G4` 真机验证。 |

#### `RR09`（P2）：`usbctl eject / mode / sync` 的卷缓存刷写结果门控

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `flush_slot_volume` 返回 `void`，打开卷句柄失败或 `FlushFileBuffers` 失败时仍继续下发弹出或模式切换 IOCTL。修复见 `nt-toolchain/usbctl.c`：改为三态返回 `FLUSH_VOL_OK (0)`、`FLUSH_VOL_SKIPPED (1)`（空槽或未由 NT 挂载的 `FAT32` 裸分区）、`FLUSH_VOL_ERR (-1)`；`eject`、`mode`、`sync` 遇到 `FLUSH_VOL_ERR` 立即报错中止，绝不下发后续内核 IOCTL。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_fat_usbctl.c`）：① 对已挂载 `FAT16` 槽注入 `CreateFileA(ERROR_SHARING_VIOLATION)` 与 `FlushFileBuffers` 失败，`eject`/`mode`/`sync` 均返回非零且内核收到 `0` 次 `EJECT`/`SET_MODE` IOCTL；② 对 `FAT32` 槽与空槽返回 `SKIPPED` 并正常放行；③ `FlushFileBuffers` 成功后正常放行。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_fat_usbctl.c` (`3901a496...`)；源码：`nt-toolchain/usbctl.c` (`43e1d7cd...`)；产物：`USBCTL.EXE` (`6e83dd19...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 NT 3.51 `FASTFAT` 打开文件句柄占用时的 `FlushFileBuffers` 实机行为待 `G4` 验证。 |

#### `RR10`（P1）：WPA2 Group Key (GTK) 重复安装幂等性与防重放水位保持

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | IEEE 802.11i / KRACK 防护要求：当 AP 重传 Group Key Handshake `1/2`、携带 `RSC == 0` 或携带相同 GTK 的 PTK 重协商 `3/4` 时，不得将已推进的 `rx_mcast_pn` 回退清零，也不得接受跨 KeyID 的相同密钥材料重置重放窗口。修复见 `nt-toolchain/rtl8187b.c` 新增 `wifi_install_gtk_slot`（统一接管 EAPOL `3/4` 与 Group `1/2` 的 GTK 安装：若当前活动槽或其他槽已存在完全相同的非零 GTK 材料，则保持最大已观测 `rx_mcast_pn` 水位幂等不回退；仅当密钥字节真正轮换变化时才按新 `RSC` 初始化该 KeyID 的重放窗口）。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_wifi_audio.c` 直接编译运行 `rtl8187b.c` 提取的真实 `wifi_install_gtk_slot` / `wifi_extract_gtk_kde`）：覆盖 ① 组播 `PN` 推进至 `100` 后重装相同 `GTK_A` + `RSC=0` -> 旧帧 `PN=50/100` 均被拒绝、`PN=101` 放行；② 相同 `GTK_A` + `RSC=80 < 101` -> 水位保持 `101`；③ PTK 重协商携带相同 `GTK_A` -> 水位保持；④ 相同 `GTK_A` 换装到另一 `KeyID` -> 沿用最高水位不接受旧包；⑤ 真正轮换为不同 `GTK_B` (`RSC=5`) -> `PN <= 5` 拒绝、`PN=6` 放行。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_wifi_audio.c` (`1ddaa626...`)；源码：`nt-toolchain/rtl8187b.c` (`b2025107...`)；产物：`RTL8187B.SYS` (`f3ea2010...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机路由器周期性 GTK 重协商及弱信号重传互通待 `G4` 无线实测。 |

#### `RR11`（P1）：TKIP S-Box 索引 `0xBC` 常量修正与全 256 项 GF($2^8$) 独立核验

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | IEEE 802.11-2012 §11.4.2.2 及 Linux `net/mac80211/tkip.c` 规范定义 `TKIP_SBOX_Lower[0xBC] = 0xCAAF`；原 `nt-toolchain/rtl8187b_crypto.h:658` 误写为 `0xCAAD`（低位翻转 `0x0002`）。已修正为 `0xCAAF`。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_wifi_audio.c`）：从有限域 GF($2^8$) 不可约多项式 `0x11B` 与仿射变换从零独立计算 AES `S(x)` 及 `G2(S(x)) / G3(S(x))` 生成全 256 项权威表，与 `g_tkip_sbox[0..255]` 逐项比对 **256/256 完全一致**（含 `g_tkip_sbox[0xBC] == 0xCAAF`）；并构造在 Phase-1/Phase-2 显式命中索引 `0xBC` 的独立 Group-TKIP 测试帧，验证 `tkip_decrypt_mpdu` 解密与 Michael MIC 校验完全通过（若将 `0xBC` 篡改回 `0xCAAD` 则解密立即失败）。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_wifi_audio.c` (`1ddaa626...`)；源码：`nt-toolchain/rtl8187b_crypto.h` (`d2db8a8a...`)；产物：`RTL8187B.SYS` (`f3ea2010...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 WPA2+WPA 混合模式 AP 的真实组播 ARP/DHCP Group-TKIP 流量互通待 `G4` 验证。 |

#### `RR12`（P2）：CS5536 `ACC_BM0_CMD` 硬件暂停编码修正 (`0x03`) 与状态转换校验

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | AMD《CS5536 Companion Device Data Book》33238G §6.3.2.7 规定 `ACC_BM0_CMD` `BM_CTL[1:0]`：`00b` 停止、`01b` 使能、`10b (0x02)` 保留、`11b (0x03)` 暂停。修复见 `nt-toolchain/cs5536ac.c`：定义 `BM_CTL_DIS=0x00`、`BM_CTL_EN=0x01`、`BM_CTL_PAUSE=0x03`；仅当 `d->started && was_running` 时向 `ACC_BM0_CMD (0x20)` 写入 `0x03`，`RESUME` 仅写 `0x01` 原地续播而不重装 `ACC_BM0_PRD`。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_cs5536ac_sys.c` 记录真实 `cs5536ac.c` 的每一次端口写操作）：① 停止态调用 `PAUSE` -> 写端口次数为 `0`；② 启动回放写入 `0x00 -> PRD -> 0x01`，指针推进 `1024B` 后调用 `PAUSE` -> 精确向 `0x20` 写入 1 字节 `0x03`；③ 重复 `PAUSE` -> `0` 次写端口；④ `RESUME` -> 仅向 `0x20` 写入 1 字节 `0x01`（不触碰 `0x24` `ACC_BM0_PRD`）；⑤ 重复 `RESUME` -> `0` 次写端口；⑥ `STOP` -> 写入 `0x00`。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_cs5536ac_sys.c` (`5d6da09d...`)；源码：`nt-toolchain/cs5536ac.c` (`bc678989...`)；产物：`CS5536AC.SYS` (`84c91b97...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 CS5536 + ALC203 硅片在周期中途写 `0x03` 后的物理 DMA 指针冻结与听感连续性待 `G4` 验证。 |

#### `RR13`（P1）：真实硬件音频停滞禁止墙钟伪装完成、短写续传与 I/O 错误收敛

| 字段 | 内容 |
|---|---|
| 核对结论 | 成立 |
| 依据 | 原 `cs5536ac_dll.c` 在 `hw_present != 0` 的真实硬件上若硬件消费指针停滞超过 `300 ms` 会回退用墙钟推进 `consumed_out_bytes`，且忽略 `WriteFile` 返回值与实际 `written` 字节数。修复见 `nt-toolchain/cs5536ac_dll.c`：显式分离 `sim_backend`（仅 `hw_present == 0` 启用）与真实硬件路径；真实硬件短暂停滞时绝不推进 `consumed_out_bytes` 或伪造 `WOM_DONE`，若硬件 DMA 持续死锁 `>= 2000 ms`、`WriteFile` 失败或连续 `GET_HWPOS` 失败则置 `io_error = 1`（不伪造 `consumed_out_bytes` 正常进度）并一次性排空挂起 `WAVEHDR` 防止同步 `PlaySound(..., SND_SYNC)` 等调用线程永久挂起；按实际 `written` 累加 `submitted_out_bytes` 并在短写时保留 `pending_out_off`/`pending_out_bytes` 续写，`WODM_RESET` 清除 `io_error` 恢复可用。 |
| 分歧说明 | 无分歧。 |
| 实施状态 | 已修改待验收（`G1`、`G2`、`G3` 已通过；待复测 `G4` 与签收 `G5`） |
| 验收记录 | 执行 `./tests/nt351-pre-release/run_all.sh --with-qemu`（`test_g2_wifi_audio.c` 挂载真实后台工作线程运行 `cs5536ac_dll.c`）：① `hw_present=1` 固定硬件指针 `0` 停滞 `450 ms` -> `consumed_out_bytes == 0`、`GETPOS == 0`、`WOM_DONE == 0`；② 随后硬件指针推进至 `4096B` -> 立即精确派发 `1` 次 `WOM_DONE`；③ 注入每次仅写 `512B` 的 8 段短写 -> 完整拼合提交 `4096B` 无丢帧无重复计数；④ 注入 `WriteFile` 失败与连续 `GET_HWPOS` 失败 -> 锁存 `io_error`、拒绝新 `WODM_WRITE`、对挂起块精确回调 `1` 次归还所有权且不增加正常消费进度；⑤ 调用 `WODM_RESET` 后恢复正常播放。退出码 `0`。 |
| 交付对应关系 | 测试：`test_g2_wifi_audio.c` (`1ddaa626...`)；源码：`nt-toolchain/cs5536ac_dll.c` (`97c8766b...`)；产物：`CS5536AC.DLL` (`6a827b09...`)；清单：`SHA256SUMS` (`7a57e96a...`)。 |
| 剩余边界 | 真机 ALC203 48 kHz 长时间回放、暂停/恢复与 `GETPOS` 实机曲线待 `G4` 听感与工具验证。 |

---

### 9.3 关联首轮审查项状态复核、`G3` 冒烟输出与首次 `G4` 真机静置死锁闭环记录

1. **关联首轮项状态复核**：
   - 随 `RR01`–`RR13` 及真机桌面静置防冻修复全部合入候选构建并完成仓内归档 `G1`–`G3` 套件验证，第八节第 8.4 节要求重新判定的首轮关联项（`B02`、`R01`、`R04`–`R06`、`R08`–`R12`、`R17`–`R18`、`R21`）以及未回退项（`B01`、`R02`、`R07`、`R15`、`R16`、`R19`、`R20`）均已在同一套候选二进制（`SHA256SUMS = 7a57e96a...`）上重新通过 `G1`–`G3` 自动化门禁；全部项目的统一当前状态为：**代码修复与 `G1`–`G3` 门禁已闭环，处于 `已修改待真机 G4 复测验收` 状态**。
2. **`G3` QEMU-8089B 双模式端到端冒烟实测输出（见 `tests/nt351-pre-release/latest_gate_results.log`）**：
   - **Mode 1（已安装中文版 NT 3.51 桌面，注入候选 `NT8089B.ELF` + `SM712.SYS` + `RTL8139.SYS` + `CS5536AC.SYS`，挂载 OHCI/EHCI 键鼠与 USB 存储）**：
     `M0_DIAG: magic=0x44494147 nt=0x80300000 hal=0x80403000 ip7=1487 ip6=26 ip2=44452 storm=0 freeze=0 bugcheck=0x00000000 ec_lock=0x802121e0`，`M3_CACHE: mode=2 same_color=175968 diff_color=2053 rate=98.85%`，SM712 `1024×600` 桌面正常点亮渲染。
   - **Mode 2（全新中文安装镜像 `SM712-R7-SATA.img.gz`，候选 `NT8089B.ELF` 引导 `SETUPLDR` -> `NTKRNLMP.EXE` + `SET899/HAL8089B.DLL`）**：
     `M0_DIAG: magic=0x44494147 nt=0x80312000 hal=0x80418000 ip7=1022 storm=0 freeze=0 bugcheck=0x00000000`，SM712 `1024×600` 面板中文蓝底安装界面正常渲染。
3. **首次 `G4` 真机测试观测与根因修复记录**：
   - **真机实测现象**：用户在物理逸珑 8089B 上测试前一版候选包时，进入桌面静置片刻后发生整机硬冻结——键盘 `CapsLock` 指示灯无反应，且常驻 CPU `IP7` (`IRQL 28`) 硬件看门狗顶部横幅未弹出（典型龙芯 2F CPU 流水线 / Bonito64 AXI 总线硬死锁特征；QEMU `G3` 未复现是因为测试盘未预装 `USB8089.SYS` 且 TCG 不模拟 2F BTB 硬件勘误）。
   - **定位根因与对应闭环修复**：
     1. **`USB8089.SYS` 跨段 `jalr` BTB 死锁 + `100 Hz` 空闲 PCI MMIO 风暴**：反汇编 `NTOSKRNL.EXE` 证实 `KeSynchronizeExecution` (`RVA 0x76568`) 在 `0x80376590` 执行 `jalr $t0`（配原始 `0x00000000` 延迟槽）从 `KSEG0` 间接跳入 `KSEG2` (`0xFCxxxxxx`)，被 `10 ms` `Usb8089ReapTimerDpc` 在桌面空闲时以 `200 次/秒` 持续调用并伴随每秒 `1,200+` 次 Bonito/CS5536 PCI MMIO 读取。现已彻底移除 `KeSynchronizeExecution` 导入，改为内联 `CP0 Status.IE` 硬件中断屏蔽并在无 `UNLINKING` 管道时直接内存态快速返回。
     2. **`NT8089B.ELF` `MmZeroPageThread` 空闲页清零风暴与页颜色移位 ABI**：反汇编 `NTOSKRNL+0x8f0ec/+0xc0b04` 证实 NT 3.51 MIPS 向 `HalZeroPage` 传递 `((color & 7) << 12)` 移位颜色；进入桌面静置后 `MmZeroPageThread` 批量清零数万空闲页时，旧 `m0_zero_page` 对每个干净同色页执行 `1,280` 次 `cache` 指令 + `1,024` 次 `KSEG1` 写内存。现已修正移位颜色提取、恢复干净同色页 `KSEG0` 突发清零快速通道、为 `m3_tlb_wi/wr_common` 增加 `Status.IE` 关中断保护、跳过已升级无缓存页重复刷洗，并补齐 `safe_nop_rvas` (`0x076594`、`0x08f130`、`0x0bcb40`)。
     3. **`CS5536AC.DLL` 持续硬件停滞保护**：当真机 DMA 指针冻结 `>= 2000 ms` 时升级为 `io_error = 1` 排空挂起缓冲，防止开机音等同步 `PlaySound(..., SND_SYNC)` 无限期阻塞桌面线程。

---

### 9.4 用户最终定稿签收与 `release/NT351` 分支目录归并记录（`G5` 完成）

经用户确认以本版作为最终定稿并执行仓库结构收敛：
- **源码与配套测试归并至 `src/`**：`src/build-all.sh`、`src/arc/`（合入原 `probe/handoff/` 与板级头文件）、`src/nt-toolchain/`、`src/tests/`（最新复现日志 `src/tests/latest_gate_results.log` = `b915005869a51110e704303dc01f0a21de07d7ee6ee4cd84a4f7b9698914b122`）；
- **文档统一归并至 `docs/`**：`docs/PROJECT_HANDOFF.md`、`docs/8089b-hardware.md`、本审查报告及 M3/M4 路线图与验证记录；
- **最终正式交付产物归并至 `release/nt351/`**（移除旧候选与过程目录）：
  - `release/nt351/Yeeloong8089B-NT351/NT8089B.ELF`：`1db1ebe546d4fa8237e1644a792d583a4fad773e5c1c8743d5bf8b5b0fe07ca9`（与修复版候选逐字节完全一致）
  - `release/nt351/Yeeloong8089B-NT351/SHA256SUMS`：`524cea1b53617c27a97323b06a21a864b0b1bd3482dfada46b0cb6e39b8e1717`（25/25 校验通过）
  - `release/nt351/Yeeloong8089B-NT351.zip`：`2a7c7a2b53030c8e5a087ef9f5c11898c09d173543f60fb2ac55e7e8444a3e1b`
  - `release/nt351/nt8089b-debug.elf`：`c45b22e5d47882807ed058d980f872b6ad0a686707e125a75c12c3354d279535`

### 9.5 本次文档追加的保全记录

- 追加前本审查文档（第一至第八节）精确长度：`74679` 字节。
- 追加前本审查文档（第一至第八节）精确 SHA256：`010cc0511fa6e58fb10453f361dae710b0227c3595b234a885c59d5cab911200`。
- 第一至第八节按原始字节完整保留；本节仅追加于文件末尾。
