# Third-Party Notices and Licenses

本仓库中原创代码采用根目录 [LICENSE](LICENSE) 中的 MIT 许可证。对于项目中引用、适配或包含的以下第三方组件与参考文件，均严格遵循其原有的版权声明与许可证条款：

---

## 1. QEMU 定制补丁与设备模型 (`tools/qemu-8089b/`, `tools/qemu-sm712/`)

- **适用范围**：`tools/qemu-8089b/*.patch`、`tools/qemu-sm712/sm712-8089b.c`、`tools/qemu-sm712/*.patch` 及基于 QEMU 源码构建的本地仿真二进制（若存在）。
- **原项目**：QEMU (https://www.qemu.org/)
- **许可证**：GNU General Public License v2.0 or later (`GPL-2.0-or-later`)
- **版权声明**：Copyright (c) QEMU contributors. QEMU 补丁与设备模型在分发或修改时须遵守 GPL-2.0 许可证条款。

---

## 2. Windows NT 4.0 (MIPS) 符号解析桩、引导 HAL 基线与可选中文显示资源 (`src/tools/nt4/refs/`, `src/nt-toolchain/ref/`, `src/assets/zh-display/`)

- **适用范围**：`src/tools/nt4/refs/` 与 `src/tools/nt4/win32k_ref.dll` 为本项目构建脚本生成的纯合成 PE 导出符号桩（不含任何原版系统代码字节）；`src/nt-toolchain/ref/hal.dll` 与 `src/assets/zh-display/`（`SIMSUN.TTF`、`NSIMSUN.TTF`、`C_936.NLS`）仅用于本地安装盘构建与可选简体中文显示支持。
- **版权归属**：Windows NT 是 Microsoft Corporation 的注册商标；上述原版参考二进制与字库/代码页资产版权归各自权利人所有（Microsoft Corporation / 中易中标电子信息技术有限公司），不受本项目 MIT 许可证覆盖。
- **说明**：最终用户安装 Windows NT Workstation 4.0 时须自行持有合法的原装 Windows NT Workstation 4.0 (MIPS) 安装介质；本仓库不分发 Windows NT 4.0 操作系统安装介质。

---

## 3. 硬件编程规范与芯片资料参考

本项目 `src/arc/`、`src/nt-toolchain/` 与 `src/tools/nt4/` 中的引导固件、驱动程序与图形工具均为面向 Windows NT 4.0 MIPS 的独立实现，开发过程中参考了以下公开芯片数据手册与标准规范：

- Loongson-2F Processor User Manual / Bonito64 Northbridge Register Specification
- AMD Geode CS5536 Companion Device Data Book
- Silicon Motion SM712 (LynxEM+) Programming Reference
- Realtek RTL8139 / RTL8187B / ALC203 Programming References & IEEE 802.11i (CCMP / TKIP) Standards
- ENE KB3310B Embedded Controller Register Map for Lemote Yeeloong 8089B
- USB 1.1 OHCI / USB 2.0 EHCI / USB HID 1.11 / USB Mass Storage Bulk-Only Transport Specifications
