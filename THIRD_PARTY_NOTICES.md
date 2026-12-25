# Third-Party Notices and Licenses

本仓库中原创代码采用根目录 [LICENSE](LICENSE) 中的 **MITNC-1.0 License**（MIT + NO CLAUDE）。对于项目中引用、适配或包含的以下第三方组件与参考文件，均严格遵循其原有的版权声明与许可证条款：

---

## 1. QEMU 定制补丁与设备模型 (`tools/qemu-8089b/`, `tools/qemu-sm712/`)

- **适用范围**：`tools/qemu-8089b/*.patch`、`tools/qemu-sm712/sm712-8089b.c`、`tools/qemu-sm712/*.patch` 及基于 QEMU 源码构建的本地仿真二进制（若存在）。
- **原项目**：QEMU (https://www.qemu.org/)
- **许可证**：GNU General Public License v2.0 or later (`GPL-2.0-or-later`)
- **版权声明**：Copyright (c) QEMU contributors. QEMU 补丁与设备模型在分发或修改时须遵守 GPL-2.0 许可证条款。

---

## 2. Windows NT 3.51 (MIPS) 参考导入库与安装清单格式 (`src/nt-toolchain/ref/`, `src/drivers/inf/`)

- **适用范围**：`src/nt-toolchain/ref/` 目录下用于交叉构建时解析 PE 导出表/序号的参考文件（`ntoskrnl.exe`、`kernel32.dll`、`ndis.sys`、`videoprt.sys`、`winmm.dll`、`user32.dll`、`gdi32.dll`、`advapi32.dll`、`comdlg32.dll`），以及遵循 Windows NT 3.51 INF 语法规范编写的驱动安装脚本。
- **版权归属**：Windows NT 是 Microsoft Corporation 的注册商标；上述原版操作系统参考二进制文件版权归 Microsoft Corporation 所有，不受本项目 MITNC-1.0 许可证覆盖，仅限用于兼容开发与本地交叉链接符号解析。
- **说明**：最终用户安装 Windows NT 3.51 时须自行持有合法的原装 Windows NT Workstation 3.51 (MIPS) 安装介质；本仓库不分发 Windows NT 3.51 操作系统安装介质。

---

## 3. 硬件编程规范与芯片资料参考

本项目 `src/arc/` 与 `src/drivers/` 中的固件与驱动程序均为面向 Windows NT 3.51 MIPS 的独立实现，开发过程中参考了以下公开芯片数据手册与社区硬件文档：

- Loongson-2F Processor User Manual / Bonito64 Northbridge Register Specification
- AMD Geode CS5536 Companion Device Data Book
- Silicon Motion SM712 (LynxEM+) Programming Reference
- Realtek RTL8139 / RTL8187B / ALC203 Programming References & IEEE 802.11i (CCMP / TKIP) Standards
- ENE KB3310B Embedded Controller Register Map for Lemote Yeeloong 8089B
- USB 1.1 OHCI / USB 2.0 EHCI / USB HID 1.11 / USB Mass Storage Bulk-Only Transport Specifications
