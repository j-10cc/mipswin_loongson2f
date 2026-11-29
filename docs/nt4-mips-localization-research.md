# NT4 Workstation MIPS 语言机制与中文显示准备

日期：2026-11-29。分支：`feature/nt4`。

**当前用户决策：先寻找原生中文 MIPS 发行介质；若未找到，采用英文 NT4 MIPS，只增加简体中文显示支持，不做界面汉化。** 早期提出的记事本、Explorer、Shell32 资源汉化路线已取消。此处将用户的“连体中文”按“简体中文”理解。

## 结论

**NT4 MIPS 有 Unicode/NLS 和 PE 多语言资源机制，但没有可直接安装并切换整个桌面语言的系统 MUI 语言包机制。** 本项目采用原版英文界面，后续只处理中文字体与字符显示。完整中文输入法是独立问题，不属于当前显示支持范围。

已生成并在英文 NT4 Workstation MIPS 上验证 **0.1 中文显示支持包**：Unicode/CP936 绘制、原版记事本中文混排、重启保留和卸载恢复均有运行记录。字体与代码页数据由原始介质提取，界面保持英文。验证平台是 QEMU Magnum，不代表 NT4 已在 8089B 真机完成移植。

微软的 [MUI 平台支持说明](https://learn.microsoft.com/en-us/windows/win32/intl/overview-of-mui) 列出的系统 MUI 支持从 Windows 2000 开始；[MUI 演进说明](https://learn.microsoft.com/en-us/windows/win32/intl/evolution-of-mui-support-across-windows-versions) 区分了单语言系统镜像和后来的语言资源分离机制。不能把较新的 `.mui` 文件加载方式直接套到 NT4。

## 已下载的介质

| 项目 | 内容 |
| --- | --- |
| 来源 | [Internet Archive：Microsoft Windows NT Workstation 4.0 [69401]](https://archive.org/details/microsoft-windows-nt-workstation-4.0-69401) |
| 本地位置 | `media/nt4/nt4-workstation-en-69401.iso` |
| 大小 | 605,513,728 字节，约 577.46 MiB |
| 卷标 | `NTWKS40A` |
| 安装架构目录 | `I386`、`MIPS`、`ALPHA`、`PPC` |
| MIPS 目录 | 2,426 个直接子项，包含 `SETUPLDR`、`TXTSETUP.SIF`、`NTOSKRNL.EXE` 等 |
| SHA-256 | `a104c5639a22a5a04fe608c60cbb89b506fbbd5279125712825839d56e60875a` |

文件大小和 SHA-256 与来源公布值一致；这证明下载完整且与该归档一致，不等于获得微软签名认证。完整来源和其他哈希在 `media/nt4/source.json`。ISO 和提取的微软文件已加入 Git 忽略规则。

**版本注意**：归档页面标注“Build 1381: Service Pack 1”，但抽查 MIPS 的 `NTOSKRNL.EXE`、`USER32.DLL`、`WIN32K.SYS` 均为 `4.0.1381.1`，其他组件还保留各自的早期 build 号。本轮不凭网页标签认定 MIPS 已集成 SP1；后续升级与资源匹配以实际文件版本及哈希为准。

## 三种容易混淆的语言支持

| 层次 | 本轮证据 | 对中文化的意义 |
| --- | --- | --- |
| 字符、代码页、区域 | `LANGPACK` 的 NLS 文件、字体，以及 MIPS `INTL.INF` 的中文区域安装段 | 有显示和编码转换的基础，但仍需运行验证 |
| 程序内部多语言资源 | MIPS `KERNEL32.DLL` 导出 `FindResourceExA/W`、`EnumResourceLanguagesA/W`、`UpdateResourceA/W` | 可定位、枚举和修改带语言编号的资源 |
| 整个系统的 MUI 切换 | 文档未提供 NT4 的系统 MUI 支持，抽查系统模块仅有英文资源 | 没有现成的中文桌面语言包安装入口，需要做本地化补丁 |

微软的[资源加载说明](https://learn.microsoft.com/en-us/windows/win32/menurc/finding-and-loading-resources)明确区分普通资源查找和按语言查找。这里以介质中的真实导出表确认 NT4 接口存在；现代 API 文档中涉及 MUI 的行为不能据此倒推到 NT4。

### LANGPACK 实际内容

这张光盘的 `LANGPACK/README.TXT` 将其用途描述为给 IE 3.0、Exchange 4.0 增加语言支持。`TCHINESE.INF` 做的事情是：

- 复制 `C_950.NLS`、`C_10002.NLS`、`BIG5.NLS` 和 `MINGLIU.TTF`。
- 注册代码页 950/10002、区域 0404/0c04、字体和 IE 中文字体设置。
- 不替换 Explorer、菜单或对话框；不安装中文 IME。

这与微软旧 [KB160028 的 LANGPACK 说明存档](https://mskb.pkisolutions.com/kb/160028)一致。

**本盘没有 `SCHINESE.INF` 或 `SIMSUN.TTF`。** 虽然后期 [KB177561](https://ftp.zx.net.nz/pub/Patches/ftp.microsoft.com/MISC/KB/en-us/177/561.HTM)列出了 `SCHINESE.INF`，不能假设所有 NT4 光盘都带有相同文件。

但本盘已有 `C_936.NLS`、`C_10008.NLS`、`PRC.NLS`、`PRCP.NLS`；`EXCHSRVR.INF` 包含它们的安装/注册信息。MIPS `INTL.INF` 还包含 `00000804`（中国）和 `00001004`（新加坡）段，以及将 ACP/OEMCP 配置为 936 的设置。这些是后续制作简体中文支持安装包的素材，**不能仅凭 INF 就判定英文版对所有 GBK/DBCS 应用完整兼容**。实验阶段应先用 Unicode 显示中文，再单独测试系统代码页变更。

### 界面资源

11 个抽查文件的 PE Machine 都为 `0x0166`（MIPS R4000），PE 校验和全部正确；其资源语言编号都只有 `0x0409`（英语，美国）。部分可汉化资源如下：

| 文件 | 文件版本 | 菜单资源 | 对话框资源 | 字符串表块 |
| --- | --- | ---: | ---: | ---: |
| `NOTEPAD.EXE` | 4.0.1371.1 | 1 | 3 | 4 |
| `EXPLORER.EXE` | 4.0.1377.1 | 6 | 4 | 21 |
| `SHELL32.DLL` | 4.0.1374.1 | 41 | 61 | 93 |
| `USER32.DLL` | 4.0.1381.1 | 5 | 1 | 1 |
| `INTL.CPL` | 4.0.1371.1 | 0 | 8 | 6 |

字符串表按块统计，每块最多容纳 16 条字符串，不代表上表数字就是字符串条数。

以上保留为语言机制调查证据。根据用户决策，不继续实现资源替换、中文菜单、中文对话框或自制 MUI；原版 MIPS EXE/DLL 保持不变。

### 输入法存在实质缺口

本盘 MIPS `IMM32.DLL` 只有 9,488 字节。静态检查发现：

- 73 个命名导出最终落到 6 个入口。
- 这 6 个入口的 44 字节 MIPS 指令完全相同。
- 唯一导入函数是 `KERNEL32!SetLastError`；各入口传入 120（`ERROR_CALL_NOT_IMPLEMENTED`），然后返回 0。

因此这张英文介质里的 IMM32 是占位实现，而不是可直接配套中文输入法的完整实现。原始入口字节、导入和导出信息已记录在检查 JSON 中。

这不阻碍使用现成 Unicode 文本做中文显示测试。当前不实现输入法，也不搬用 NT 3.51 或 x86 的 IME/系统 DLL。

## “MIPS 没有中文版”的证据边界

继续检索后，直接通过 HTTP Range 读取以下 ISO 的 ISO9660 主卷描述符、根目录和架构目录：

| 候选介质 | 卷标 | 实际安装架构目录 |
| --- | --- | --- |
| [简体 Workstation](https://archive.org/details/sc_winnt_4.0_wks) | `NTWKS40XT` | `I386`、`ALPHA`、`PPC` |
| [繁体 Workstation](https://archive.org/details/WinNTWorkstation40CHT) | `NTWKS40CHT` | `I386`、`ALPHA`、`PPC` |
| [Pan-Chinese Workstation](https://archive.org/details/windows-nt-4.0-pc) | `NTWKS40PC` | `I386`、`ALPHA`、`PPC` |
| [简体 Server](https://archive.org/details/sc_winnt_4.0_svr) | `NTSRV40XT` | `I386`、`ALPHA`、`PPC` |
| [繁体 Server](https://archive.org/details/WinNTServer40CHT) | `NTSRV40ZH` | `I386`、`ALPHA`、`PPC` |

**5 张介质都没有 MIPS 安装目录。** 对存在的架构目录也读取了文件清单，记录了 `SETUPLDR`、`NTOSKRNL.EXE`、`TXTSETUP.SIF` 等核心条目，避免仅凭网页标题或产品通用架构说明推断。

微软旧 [KB166425](https://jeffpar.github.io/kbarchive/kb/166/Q166425/)虽然列出 MIPS R4x00 硬件要求，实际找到的 Pan-Chinese 镜像却不含 MIPS。该硬件要求不能证明对应介质发行过。[BetaArchive 另有 Pan-Chinese MSDN 介质目录记录](https://www.betaarchive.com/database/view_release.php?uuid=c96c8a01-e2b2-4a72-8abd-a5a388547b39)，下载需要登录，本轮未核验其中的镜像内容。

结论限定为：**本轮公开检索和 5 张实际介质检查未找到可用的中文/Pan-Chinese NT4 MIPS 安装源**，不是声称穷尽了所有历史发行物。按用户约定转向英文系统上的简体中文显示支持。

候选列表保存在 `media/nt4/chinese-candidates.json`，实测结果在 `docs/nt4-chinese-media-probes.json`。候选 ISO 只读取了必要区段，没有完整下载；报告记录每次读取的偏移、长度、Content-Range 和区段 SHA-256。报告中完整镜像的 MD5/SHA-1 仅来自归档元数据，不代表本轮重新校验过整张候选 ISO。

## 中文显示素材准备

从简体 Workstation 和 Pan-Chinese 的 `/I386/SIMSUN.TT_` 分别读取 CAB 并提取 `simsun.ttc`。两份 CAB 哈希不同，但解出的字体完全一致：

- 字体集合：`SimSun`（宋体）、`NSimSun`（新宋体），版本 `v2.00`。
- 大小：8,610,804 字节。
- SHA-256：`c355f6370a345b8dc0b1786fa6540390cf06aad317ea79a1dd67adfbf34449b2`。
- 每个字体的 Unicode cmap 有 21,982 项；测试句的全部可打印字符均有映射。静态字形检查不等于 NT4 上的渲染验证，也不意味着覆盖现代 Unicode 全部汉字。

字体是 TrueType Collection 数据，不含 x86 可执行代码；从 I386 目录提取不意味着它只能供 x86 使用。原始来源、区段和提取后哈希记录在 `media/nt4/chinese-font-sources.json`。

已生成 `media/nt4/zh-display-prep/`，其中包括：

| 文件 | 用途 |
| --- | --- |
| `SIMSUN.TTC` | 原始宋体/新宋体集合，保留作来源校验；不直接用于英文 MIPS 安装 |
| `SIMSUN.TTF`、`NSIMSUN.TTF` | 从 TTC 提取的独立字体，供实际安装 |
| `C_936.NLS`、`C_10008.NLS`、`PRC.NLS`、`PRCP.NLS` | 来自已完整校验的英文光盘 LANGPACK，供后续代码页配置实验 |
| `TEST-U.TXT` | 带 BOM 的 UTF-16LE 中英文测试文本 |
| `TEST-GBK.TXT` | 同内容的 GBK 测试文本 |
| `manifest.json` | 每个文件的大小、SHA-256 和字形覆盖检查结果 |

这是构建素材目录，实际使用下面的发布包。运行验证在独立 NT4 测试盘进行；原版记事本打开 `TEST-U.TXT`，通过 Edit → Set Font 选择 SimSun 后，中英文文本正常显示。GBK 样本需显式按 CP936 解码；英文系统的默认 ANSI 代码页不会因为装了字体就自动变成 936。

应用文本、Explorer 中文文件名和控制台是不同的显示路径，需要分别验证。只安装字体不保证所有程序自动回退到中文字体。当前准备过程没有修改 ACP/OEMCP、系统区域、系统界面字体或系统资源。

## 第一版支持包：0.1

本地产物：

- `release/NT4-MIPS-Chinese-Display.zip`：可解压安装的文件包。
- `release/NT4-MIPS-Chinese-Display.iso`：卷标 `NT4ZH01`，可挂载到测试机的光盘。
- `release/NT4-MIPS-Chinese-Display/README.TXT`：英文操作说明，未安装中文字体也能阅读。
- `docs/nt4-chinese-display-validation.json`：检查结果、导入函数、ZIP/ISO SHA-256。

包含原生 MIPS R4000 PE32 程序 `ZHSETUP.EXE`（控制台安装/状态/卸载）和 `ZHTEST.EXE`（图形测试），以及由原版 TTC 提取的 `SIMSUN.TTF`、`NSIMSUN.TTF`、原版 `C_936.NLS` 和两种编码的样本文本。不安装其余区域数据，不修改 ACP/OEMCP、系统二进制、界面文字或输入法。

以 Administrator 登录，在解压目录或光盘目录执行：

```bat
ZHSETUP install
```

重启后运行：

```bat
ZHSETUP status
ZHTEST
```

测试窗口分别以 SimSun、NSimSun 绘制 Unicode 中文，并以显式 CP936 解码后的文本绘制第三行。预期三行都显示“简体中文显示测试：龙芯电脑。”，字体选择及 GBK 往返转换均为 PASS。日志写入 `%TEMP%\NT4ZH-TEST.TXT`。API 返回成功仍需结合截图检查实际字形。

安装器复制两种字体到 `%WinDir%\Fonts\YLCHS01.TTF`、`YLCHS02.TTF`，分别添加专用 Fonts 注册项；复制/复用 `%SystemRoot%\System32\c_936.nls` 并添加/复用代码页 936 映射。安装前校验载荷大小、CRC32；遇到不同的现有文件或注册映射即拒绝操作。`%WinDir%\NT4ZH01.DAT` 记录本包创建了哪些文件和注册项，以临时文件写入、刷新后重命名的方式保存。

卸载命令为 `ZHSETUP remove`，只删除有所有权记录且内容未变的项目，保留安装前已有的相同 NLS 文件/映射。先取消全部自有注册项，再尝试删除全部自有文件；文件占用时保留待删除记录，重启后再次运行 remove。光盘复制带来的只读属性仅在本包新建文件上清除，不修改共用文件属性。拷贝中断留下的残缺文件或被外部修改的文件会阻止自动删除，需要先核对并恢复为包内原始载荷，再继续卸载；不要直接删除状态文件强行重装。

**能力边界：** 这一版面向能够显式选择中文字体的 Unicode 应用，以及显式调用 CP936 转换的应用。它不让使用西文默认 ANSI 代码页的旧程序自动支持 GBK，不提供全系统字体回退，也不承诺 Explorer 中文文件名和控制台中文显示。保留英文 UI 是预定行为。

### 字体容器兼容性

实际运行发现：原始 `SIMSUN.TTC` 经 CRC 验证无损，但本盘英文 MIPS GDI 的 `AddFontResourceA` 返回 0；将其两个字体分别提取为独立 TTF 后，均返回 1，并能正确绘制中文。这是实测兼容处理，不泛化为所有 NT4 平台都不支持 TTC。

`prepare_zh_display.py` 使用惰性读取保留原始表数据；保存后逐表比对，仅允许 `head` 表的 `checkSumAdjustment` 字段改变，其余字节完全一致，包括字形、hinting、cmap 和名称。不是字体重绘或字符集替换。

早期 TTC preview 的状态格式为 1，当前格式为 2。若安装过旧包，应先用旧包自己的安装器卸载，不直接删除状态文件进行覆盖升级。

### 已完成的验证

- 两个 EXE 经现有 MIPS 交叉工具链编译，`-Wall -Wextra -Werror` 通过。
- Machine `0x0166`、PE 校验和、GUI/控制台子系统、MIPS 异常表与重定位表检查通过。
- 所有导入函数与这张英文 NT4 安装盘的 MIPS DLL 导出表逐项匹配。
- ZIP 和 ISO 内每个文件与发布目录逐字节一致；manifest 大小、SHA-256 检查通过。
- 将实际安装器源码链接到宿主 Win32 模拟函数，验证安装/卸载、重复操作、保留共享 NLS、配置冲突拒绝、残缺拷贝保留所有权、GDI 失败清理、访问失败保留状态、修改后的文件不删除。该测试不验证 MIPS ABI、真实注册表或 NT4 GDI。

### 构建与复核

在仓库根目录运行（依赖见后面的静态检查环境）：

```sh
/tmp/loongson-nt4-inspect-venv/bin/python tools/nt4/build_chinese_display.py
clang -Wall -Wextra -Werror -Itools/nt4/build/input \
  tools/nt4/test_installer_host.c -o tools/nt4/build/test-installer
tools/nt4/build/test-installer media/nt4/zh-display-prep \
  > tools/nt4/build/installer-host-test.log
/tmp/loongson-nt4-inspect-venv/bin/python tools/nt4/verify_chinese_display.py
```

默认复用 Lima `nt351-r14` 中的 `mipsel-linux-gnu-gcc`；可通过 `--ssh-config` 和 `--host` 指定其他 Linux 构建机。远端使用独立临时目录，结束后清理，不改 NT3.51 的构建产物。原始字体、安装盘、构建中间物和包含微软载荷的发布包均不进入 Git。

### NT4 运行验收

测试机使用 Homebrew QEMU 11.1.3、`-M magnum -m 128`，独立磁盘 `media/nt4/test-vm/nt4-wks.qcow2`，2000 MB FAT 分区，网络禁用。ARC 固件来自 [MIPS Magnum ARC firmware](https://archive.org/details/MIPS-Magnum-ARC-firmware)，`NTPROM.RAW` SHA-256 为 `93e41c72f77dcb7271e60c124d793e70800b6536cd8e1adf6d41372ed60e0e30`。安装使用用户提供的匹配密钥，密钥不写入源码、说明或发布包。

- 安装前：测试显示缺字、字体选择失败、CP936 转换失败。
- 安装后：两种字体选择正确，三行中文可读，CP936 往返转换和 TextOutW 均为 PASS。
- 正常关机后冷启动：字体和 CP936 继续有效；ACP 保持 1252，系统 UI 为英文。
- 原版记事本：打开 UTF-16LE 样本文本并选择 SimSun，中文、英文、数字混排正确。
- 卸载：移除自有字体和注册项；使用过 CP936 后，NLS 文件可能返回 Win32 5，状态文件只保留该待删除文件，重启后可完成清理。
- 完成卸载后：字体选择和 CP936 测试重新失败，恢复预期基线；重复卸载为空操作。

证据在 `docs/nt4-display-evidence/`；运行记录 `docs/nt4-chinese-display-runtime.json` 绑定测试过的 EXE、字体、NLS 文件和证据 SHA-256。构建与复核脚本检查这些哈希，修改二进制或载荷后不会沿用旧的运行通过结论。

本次还修复了 CMD 重定向前尾随空格导致命令误判，以及 CD-ROM CopyFile 保留只读属性导致卸载失败的问题，增加了对应宿主回归检查。首轮系统启动即出现过与本包无关的 `ntvdm.exe` Dr. Watson 提示，原生 MIPS 显示测试正常；DOS 模拟不在当前验收范围。Magnum 的软重启不稳定，因此持久性检查采用 Windows 正常关机至“安全关闭”后重新启动 QEMU 的方式。

测试盘保留 `clean-desktop`、`validated-removed`、`validated-installed-shutdown` 和 `validated-display` 等快照。验收后已保存显示窗口快照并退出 QEMU；重新启动时可使用 QMP 地址 `/tmp/nt4-zh-qmp.sock`。磁盘和固件只保存在 Git 忽略的本地测试目录中。

## 复现静态检查

macOS 自带的 `bsdtar` 用于读取本盘单文件 CAB；Python 依赖安装在独立虚拟环境：

```sh
python3 -m venv /tmp/loongson-nt4-inspect-venv
/tmp/loongson-nt4-inspect-venv/bin/pip install -r tools/nt4/requirements.txt
/tmp/loongson-nt4-inspect-venv/bin/python tools/nt4/inspect_media.py \
  media/nt4/nt4-workstation-en-69401.iso \
  --output docs/nt4-media-inspection.json \
  --extract-dir media/nt4/extracted
```

脚本只读 ISO、提取样本并生成 JSON，不运行微软程序。提取结果中包含 `LANGPACK/*.INF`、`LANGPACK/README.TXT`、MIPS 的 `INTL.INF`/`LAYOUT.INF`/`TXTSETUP.SIF` 和被检查的 11 个 PE 文件。

复核中文候选介质目录，以及从现有本地文件重新生成显示素材：

```sh
python3 tools/nt4/probe_chinese_media.py
/tmp/loongson-nt4-inspect-venv/bin/python tools/nt4/prepare_zh_display.py
```

第二条命令需要先按 `chinese-font-sources.json` 中的来源取得 `simsun.ttc`；脚本校验字体和英文 ISO 的固定 SHA-256 后才生成目录。原始字体、NLS 和生成素材均留在 Git 忽略的本地目录中。
