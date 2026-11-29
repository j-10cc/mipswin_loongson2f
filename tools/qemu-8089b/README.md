# 8089B 阶段 2 的 QEMU IRQ 夹具

基于上游 QEMU **10.0.13**。`bonito-int0.patch` 增加默认关闭的
`-global Bonito-pcihost.yeeloong-irq=on`：将 VIA 设备/PIC 的输出送入
Bonito INT0（bit 11），根据电平、极性和使能更新 INTISR 与 CPU IP2。
设备撤销以及 INTENSET/INTENCLR 写入都会重新计算输出。
未启用时仍走 Fuloong 的原生 IP5。

`cpu-64tlb.patch` 另外增加 `Loongson-2F-8089B` CPU 名称，固定 64 项 TLB、
K0 CCA 3；原 `Loongson-2F` 的 48 项、CCA 2 定义不变。
这不是完整 8089B 模型：南桥仍是 VIA，INT0 只验收电平触发模式，
不支持以本夹具验收边沿锁存、INTSTEER、多中断源竞争或迁移保存恢复。

## 构建

输入来自 [QEMU 官方源码镜像 v10.0.13](https://github.com/qemu/qemu/tree/v10.0.13)。
本地源归档与子模块在 `arc/build/stage2-20261124/`，摘要见
`docs/stage2-inputs-20261124.sha256`。GitHub 源码归档需要补齐以下子模块，
使用 Meson wrap 内固定提交，而非最新分支：

| 子模块 | 提交 |
|---|---|
| keycodemapdb | `f5772a62ec52591ff6870b7e8ef32482371f22c6` |
| berkeley-softfloat-3 | `b64af41c3276f97f0e181920400ee056b9c88037` |
| berkeley-testfloat-3 | `e7af9751d9f9fd3b47911f51a5cfd08af256a9ab` |

分别解包到源码的 `subprojects/` 对应目录；两份 float 子模块还需复制
`subprojects/packagefiles/<名称>/` 下的 Meson 配置文件。
本轮在 macOS arm64 上使用 Apple Clang、Homebrew GLib，以及项目内 venv 的
Meson 1.12.1、Ninja 1.13.2、pkgconf 3.0.7.post0。

在 PATH 中提供这些工具，PKG_CONFIG_PATH 指向依赖的 `.pc` 目录，然后在项目根目录执行：

```sh
sh tools/qemu-8089b/build.sh /path/to/fresh/qemu-10.0.13 /path/to/build
```

脚本要求未打补丁的源码目录。已完成的构建位于
`arc/build/stage2-20261124/qemu-10.0.13/build/qemu-system-mips64el`。

## 设备级验证

```sh
python3 tools/qemu-8089b/test-irq.py /path/to/qemu-system-mips64el
python3 tools/qemu-8089b/test-irq.py /path/to/qemu-system-mips64el --legacy-ip5
```

qtest 仅执行设备总线读写：用 i8042 D2 命令产生键盘数据，用 IDE READ 产生
八笔 IRQ14，不使用 `set_irq`。检查 PIC 两级屏蔽、Bonito 屏蔽后保留 pending、
解除屏蔽、数据确认与 EOI 后撤销、读回扇区内容、复位输出关闭。
qtest 观察的是接到 CPU 的输出引脚；随后 NT 测试验证实际 CPU/HAL 分派。

## NT 验证

`run-guest.py` 在 Mac 启动 QEMU，通过现有 SSH ControlMaster 连接 Linux 的
`gdb-multiarch`。Mac 侧使用 Unix GDB socket，SSH 反向转发避免 Lima 自动
转发与本机 TCP 监听冲突。需要已有 QEMU BIOS 数据目录，默认
`/opt/homebrew/share/qemu`，可用 `--bios-dir` 指定。

```sh
python3 tools/qemu-8089b/run-guest.py \
  --qemu /path/to/qemu-system-mips64el \
  --elf arc/build/ntmem17.elf \
  --disk arc/build/repair-baseline-20261124/dual899-delivery.qcow2 \
  --ssh-socket /path/to/lima/ssh.sock --output /tmp/nt17-observe
```

默认 `observe.gdb` 只读观察五个原版驱动返回与 IoAssignDriveLetters 入口。
冻结 NTMEM15 使用 `--expect-port-fault`，预期在 ATDISK 返回后出现 STOP 2E；
NTMEM16/17 预期五个驱动均成功。

原生文件读取使用独立诊断目标 `make -C arc build/ntirq17.elf`（需已核验的
生成头文件和 MIPS 交叉工具链）。它沿用 NTMEM17 修复，在原
IoAssignDriveLetters 完成后，由 ELF 自身安装的、核对原指令的钩子发起
只读 ZwOpenFile/ZwReadFile/ZwClose 请求，然后停机。介质内 HAL 不变，
该诊断 ELF 的 RAM 钩子须与未修改的 NTMEM17 分开计数。

将命令的 `--elf` 换成诊断 ELF，并指定以下脚本之一：

- `--script tools/qemu-8089b/native-read.gdb`：核对 HAL IAT 确实绑定 NT 原导出，观察同一请求内 FASTFAT、ATDISK 与 IRQ14 EOI，断言 EOF、长度和 CRC。
- `--script tools/qemu-8089b/native-uninterrupted.gdb`：公共 PMON/LCD 夹具完成后断开 GDB，30 秒后只读检查完成记录，NT 启动与读盘期间无调试断点。

公共初始化只提供 PMON 参数、入口寄存器和 RAM LCD，不干预 IRQ、驱动返回
或磁盘内容。源盘始终使用 `snapshot=on` 与 `nt-native-readonly.blkdebug`。
每轮记录输入摘要并复核源盘摘要。完整结果与失败尝试见
[阶段 2 记录](../../docs/8089b-stage2-native-irq-20261124.md)。
