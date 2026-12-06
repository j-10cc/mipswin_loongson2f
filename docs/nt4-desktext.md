# NT 4.0 MIPS 桌面图标文字背景

将 `release/nt4/DESKTEXT.EXE` 复制到 Windows NT 4.0 MIPS。双击去掉桌面图标文字背后的色块，再双击可恢复原来的底色。程序应用设置后立即退出。

设置保存在当前 Explorer 桌面中。注销、重启 Explorer 或重新应用桌面外观后，系统可能恢复原来的底色，双击工具即可再次开启。NT 3.51 默认的 Program Manager 桌面不适用。

## 登录时自动开启

在「启动」组里给新版 `DESKTEXT.EXE` 建一个快捷方式，把目标设为 `"C:\TOOLS\DESKTEXT.EXE" /on`，路径按实际位置填写。工具会等待 Explorer 桌面就绪，最多重试约 30 秒。重复运行 `/on` 会保持透明，超时则静默退出。

## 构建

在装有 `mipsel-linux-gnu-gcc`、`mipsel-linux-gnu-ld` 和 Python 3 的环境中，从仓库根目录运行。

```sh
python3 src/nt-toolchain/build_nt_driver.py \
  --source src/tools/nt4/gui/desktext.c \
  --spec src/tools/nt4/specs/desktext.json \
  --output-dir /tmp/desktext-build --output-name DESKTEXT.EXE \
  --subsystem 2 --entry mainCRTStartup --base 0x00400000
```
