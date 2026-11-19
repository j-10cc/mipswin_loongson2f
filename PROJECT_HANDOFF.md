# Loongson 2F / Windows NT 4.0 项目交接

更新日期：2026-11-19（Asia/Shanghai）。

## 目标与用户确认的信息

- 研究在龙芯 2F 笔记本上原生启动 MIPS 版 Windows NT 4.0 的可行性。
- 真机型号：龙梦 Yeeloong 8089B。
- 固件：PMON。
- 现有系统：Debian 8。
- 用户计划将开发工作从 Windows 迁至 Mac mini；Mac 的处理器型号和系统版本尚未确认。
- 希望主要使用交叉编译和模拟测试，降低真机重启与调试频率。

## 当前实际进度

截至本次交接，只进行了方案讨论和资料检索，尚未实现兼容层、探针、HAL 或驱动。
编译环境、QEMU 启动环境及测试流水线均尚未搭建或验证。
写入本文件前项目目录为空，未初始化 Git，也未配置远程仓库。
尚未取得或核验 NT 安装介质、ARC ROM、NT/MIPS 开发工具。
尚未取得真机 cpuinfo、PCI 列表、PMON 版本及实际内存配置。

## 暂定技术路线（尚未经实验验证）

启动链：PMON → ELF 格式的 ARC 适配程序 → NT/MIPS 加载器 → NT 内核及定制 HAL → 必要驱动。

编译分两部分：

1. PMON 探针和 ARC 适配程序：MIPS 小端 GCC/Binutils，生成不依赖 Linux libc 的 ELF。
2. NT HAL 和驱动：单独验证能生成 NT4/MIPS 兼容产物的编译器、链接器、DDK、头文件及库。
   Linux MIPS GCC 可用，不代表 NT 工具链已解决。

测试分层：

1. PC 主机测试公共逻辑，包括 ARC 数据结构、磁盘读取、路径与可执行文件解析。
2. QEMU 系统模拟测试 MIPS 入口、异常、TLB 和加载流程。
3. 在已验证的 Magnum/Pica 参照环境中测试 NT 加载器交互及 NT 驱动。
4. 真机验证 PMON、实际设备、中断、DMA、缓存及 CPU 硬件缺陷。

QEMU 有 Loongson-2F CPU 模型，但不能据此认定具有完整或准确的 8089B 整机模型。
Fuloong 2E 模型不能直接代替 8089B。自定义最小虚拟板只是候选方案，尚未开发。
模拟通过不证明实际硬件缺陷、缓存或 DMA 已正确处理。
GNU 汇编器有 2F nop/jump 缺陷规避选项；真机是否受影响需要进一步核查。

## 简体中文版本：尚未解决

尚不能确认存在正式发行、具有简体中文界面的 NT4/MIPS 安装版。
网络收藏目录和安装记录存在冲突；未检查实际安装介质，不应断言存在或不存在。
微软 Q166425 的 Pan-Chinese 版主要采用英文界面，不等于简体中文界面版。
暂以英文 NT4/MIPS 作为候选开发基线；用户尚未确认是否接受英文作为最终系统界面。

## Mac 接续步骤

1. 将本项目目录复制到 Mac 并在 Codex 中打开，首先阅读本文件。
2. 检查 Mac 的 CPU 架构、macOS 版本和现有开发工具，选择 Linux VM 或容器作为可复现构建环境。
3. 安装并验证 MIPS 交叉工具链、QEMU 系统模拟和 GDB；固定实际通过测试的版本。
4. 优先跑通一份 NT4/MIPS 参照环境，并验证最小 ELF 的构建和模拟执行，再推进真机探针。
5. 收集真机信息，确定 8089B 的实际硬件和 PMON 入口约定。

原 Windows 路径为 D:\Documents\Project\C++\loongson_support；Mac 不应沿用该绝对路径。
源码、构建脚本和必要文档适合通过 Git 管理；ISO、固件和虚拟机磁盘应单独复制并记录 SHA-256。
本项目尚没有上述大文件。编译器、凭据、权限和后台进程需要在目标机配置或重建。

如果使用 Codex 原生 Handoff，先连接目标主机，并在两端保存同一 Git 仓库的项目。
目前没有 Git 仓库，也没有已连接的 Mac 目标，因此尚未执行 Handoff。

## 已查阅的资料入口

- [Codex 跨主机连接及 Handoff](https://learn.chatgpt.com/docs/remote-connections)
- [龙芯 2F 用户手册](https://dl.romanrm.net/loongson/info/Loongson2FUserGuide.pdf)
- [ARC 规范](https://www.netbsd.org/docs/Hardware/Machines/ARC/riscspec.pdf)
- [NetBSD 的 Loongson / PMON 启动说明](https://wiki.netbsd.org/ports/evbmips/loongson/)
- [QEMU MIPS 系统模拟](https://www.qemu.org/docs/master/system/target-mips.html)
- [QEMU GDB 调试](https://www.qemu.org/docs/master/system/gdb.html)
- [QEMU CPU 模型源码](https://github.com/qemu/qemu/blob/master/target/mips/cpu-defs.c.inc)
- [GNU 汇编器 MIPS 选项](https://sourceware.org/binutils/docs/as/MIPS-Options.html)
- [微软 Q166425 存档](https://jeffpar.github.io/kbarchive/kb/166/Q166425/)

## 在新聊天中继续的提示

请先阅读 PROJECT_HANDOFF.md，继续 Yeeloong 8089B 上原生启动 NT4/MIPS 的项目。
当前处于可行性研究阶段，没有已实现代码或已验证环境。
先核对这台 Mac 的环境，再搭建可复现的交叉编译和 QEMU 测试环境；将原生硬件验证留给阶段验收。
不要把先前讨论的候选方案当作已经实现，也不要把简体中文 MIPS 发行版当作已确认存在。
