# 8089B Step 2：SM712 设备验证环境

这是 QEMU 10.0.13 的**有限寄存器模型**，用于检查 SM712 线性显存、传统 VGA
窗口、Bonito 地址转换之间的关系。它不是完整的 8089B 或 SM712 硬件模拟器。
本轮不包含 NT 驱动修复，不声称已复现 NT 的自然启动故障。

实现和验收边界见
[第二轮交接](../../docs/8089b-stage4-step2-round2-20261124.md)。

## 构建

使用冻结的 `arc/build/stage2-20261124/qemu-v10.0.13-git.tar.gz` 解包到**新目录**。
按照 [原构建说明](../qemu-8089b/README.md) 补齐固定版本的三个子模块和 Meson
配置；不得直接向冻结的 stage2 源码树打补丁。PATH 中需要 clang、Meson、Ninja
和 pkg-config，PKG_CONFIG_PATH 指向 GLib 等依赖。

```sh
sh tools/qemu-sm712/build.sh /path/to/fresh/qemu-10.0.13 /path/to/new-build
```

脚本依次应用原 CPU/IRQ 补丁、新 Bonito 窗口补丁及显示构建补丁，复制新设备源码。
本轮构建位置：
`arc/build/stage4-step2-round2-20261124/qemu-10.0.13/build/qemu-system-mips64el`。

## 设备配置

在现有 `fuloong2e` / `Loongson-2F-8089B` 配置中，使用以下参数：

```text
-nodefaults -vga none
-global Bonito-pcihost.pmon-8089b=on
-device sm712-8089b,addr=08.0,pmon-profile=on
```

此配置不能同时加入 `-device VGA`。原 `yeeloong-irq` 开关仍独立控制 IRQ 路由。
`pmon-profile` 是明确的固件交接夹具，省略时 BAR/命令寄存器与扩展寄存器为零；
不是声称芯片上电后自动具有 PMON 模式。

`Bonito-pcihost.programmable-windows=on` 单独启用动态 PCIMAP，保持原复位值
`0x6140`；`pmon-8089b=on` 同时启用动态窗口并设置观测到的 `0x2040`。
这两个开关默认关闭，因此标准 VGA 回归继续使用原有固定窗口行为。

## 验证

在仓库根目录执行，输出目录必须尚不存在：

```sh
python3 -B tools/qemu-sm712/check-device.py \
  --qemu arc/build/stage4-step2-round2-20261124/qemu-10.0.13/build/qemu-system-mips64el \
  --output /tmp/sm712-device-new

python3 -B tools/qemu-sm712/check-regression.py \
  --baseline arc/build/stage2-20261124/qemu-10.0.13/build/qemu-system-mips64el \
  --qemu arc/build/stage4-step2-round2-20261124/qemu-10.0.13/build/qemu-system-mips64el \
  --output /tmp/sm712-regression-new
```

测试默认使用本机 `/opt/homebrew/share/qemu` BIOS 数据目录，创建临时 Unix socket。
设备测试不挂磁盘；继承的 IRQ 测试创建自己的临时磁盘。qtest 总线操作、独立
TCG 程序和标准 VGA 对照各自留存命令、日志及 PPM 图像。

实现依据：[SM712 数据手册](https://www2.vgamuseum.info/images/doc/siliconmotion/sm712_lynxemplus.pdf)
的 SCR17/18、VPR00/0C/10；
[Linux sm712fb 驱动](https://codebrowser.dev/linux/linux/drivers/video/fbdev/sm712fb.c.html)
的 BAR 内布局；本仓库真机记录中的 BAR、VPR 和显存写入证据。
