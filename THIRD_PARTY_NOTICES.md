# Third-Party Notices and Licenses

本仓库中的原创代码、构建脚本、测试工具与文档采用根目录 [LICENSE](LICENSE) 中的 **MITNC-1.0 License**（MIT + NO CLAUDE）。对于仓库中引用、适配或包含的以下第三方组件与参考资产，均严格保留并遵循其原有的版权声明与原许可证条款：

---

## 1. QEMU 定制补丁与设备模型 (`tools/qemu-8089b/`, `tools/qemu-sm712/`)

- **适用范围**：`tools/qemu-8089b/*.patch`、`tools/qemu-sm712/sm712-8089b.c`、`tools/qemu-sm712/*.patch` 及基于 QEMU 源码本地构建的仿真器二进制（若存在）。
- **上游项目**：QEMU (https://www.qemu.org/)
- **原许可证**：GNU General Public License v2.0 or later (`GPL-2.0-or-later`)
- **版权说明**：Copyright (c) QEMU contributors. 对上述 QEMU 补丁与设备模型的复制、修改与再分发须遵守 `GPL-2.0-or-later` 许可证条款。

---

## 2. 可选简体中文显示字库与代码页组件 (`src/assets/zh-display/` 及内嵌于 `YLSETUP.EXE` 的对应载荷)

- **适用范围**：`src/assets/zh-display/SIMSUN.TTF`、`src/assets/zh-display/NSIMSUN.TTF` 与 `src/assets/zh-display/C_936.NLS`（用于为英文原版 Windows NT Workstation 4.0 MIPS 提供可选的 GBK/Unicode 简体中文字符显示能力）。
- **版权归属**：
  - `SIMSUN.TTF` / `NSIMSUN.TTF`（中易宋体 / 新宋体）：版权归北京中易中标电子信息技术有限公司（Beijing ZhongYi Electronics Co., Ltd.）及相应授权方所有；
  - `C_936.NLS`（ANSI/OEM 936 代码页转换表）：版权归 Microsoft Corporation 所有。
- **许可说明**：上述字库与代码页数据文件不受本项目 MITNC-1.0 许可证覆盖，按其各自原有终端用户许可条款随附供合法持有原版 Windows NT Workstation 4.0 许可的用户在同平台系统上启用中文显示；本仓库不分发 Windows NT Workstation 4.0 操作系统安装介质。
- **说明（导入桩与平台 HAL）**：`src/tools/nt4/refs/` 与 `src/tools/nt4/win32k_ref.dll` 为本项目脚本生成的纯合成 PE 导出名称/序号桩，不含任何原版系统代码字节；`src/nt-toolchain/ref/hal.dll`（发布包中的 `HAL8089B.DLL`）为本项目原创编译的平台基础 HAL。

---

## 3. 硬件编程规范与标准协议参考

本项目 `src/arc/`、`src/probe/`、`src/nt-toolchain/` 与 `src/tools/nt4/` 中的固件、内核驱动、MME 驱动及图形工具均为面向 Windows NT 4.0 MIPS 的独立原创实现，开发过程中参考了以下公开芯片手册与技术规范：

- Loongson-2F Processor User Manual & Bonito64 Northbridge Specification
- AMD Geode CS5536 Companion Device Data Book
- Silicon Motion SM712 (LynxEM+) Databook
- Realtek RTL8139D / RTL8187B / ALC203 Datasheets & IEEE 802.11i-2004 (AES-CCMP / TKIP) Standard
- ENE KB3310B Embedded Controller Register Specification for Lemote Yeeloong 8089B
- OpenHCI 1.0a / Enhanced Host Controller Interface (EHCI) 1.0 / USB HID 1.11 / USB Mass Storage Bulk-Only Transport 1.0 Specifications
