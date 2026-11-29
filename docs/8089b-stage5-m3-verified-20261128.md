# Lemote Yeeloong 8089B Windows NT 3.51 MIPS — M0~M3 真机定版记录

- **日期**：2026-11-28
- **状态**：**M0、M1、M2（网卡 + 声卡）、M2.5（软关机 + EC 电源管理）、M3（龙芯 2F L1/L2 缓存 99% 命中率）全部通过 8089B 真机验收并锁定定版！**

---

## 1. 定版发布包与核心产物校验值

- **一键构建脚本**：`./build-all.sh`
- **整包路径**：`release/Yeeloong8089B-NT351.zip`
  - SHA-256：`5ffc8755a3b2266c7373e0352a9cd2e6fcd632f2e21cb00968ed9028318aed31`
- **发布目录**：`release/Yeeloong8089B-NT351/`（内含完整 `SHA256SUMS`）

| 模块 | 文件 | SHA-256 | 真机验收状态 |
|---|---|---|---|
| **M0 / M3 统一引导器** | `NT8089B.ELF` | `597d69a0eaa3de9dae62d0212967b37d1e185d9512b6cdf9127559a92f5fa1d8` | 简洁 3 秒双项菜单（`[1] Windows NT 3.51` 默认启用 M3.2 99% 命中率缓存，`[2] Windows NT 3.51 Setup`）、软关机与 EC 重启通过 |
| **M1 显示驱动** | `M1_Display/SM712.SYS` | `82cf3a62c70e2650b4a8aeba64a0d0c3f1040b166d1e684812f288e145a3f025` | `1024×600` 16-bit（65,536 色 RGB565）60 Hz 稳定无警告 |
| **M2.1 有线网卡** | `M2_Ethernet_RTL8139/RTL8139.SYS` | 见 `SHA256SUMS` | Realtek RTL8139（Bonito IP6 IRQ 37）DHCP 自动获取 IP、局域网通信正常 |
| **M2.2 音频驱动** | `M2_Audio_CS5536AC/CS5536AC.SYS` | `2d9e85fae3ce94fc104c8638f59fc513ace176e1e5dba8622b66e8f226b2fb7a` | CS5536 AC'97 + ALC203 48 kHz DMA 环 + `ACC_BM0_PNTR (0x60)` 正常发声 |
| **M2.2 MME 用户态** | `M2_Audio_CS5536AC/CS5536AC.DLL` | `2d602bb5c59d7769e1e4e983827672f014128f5be78bd1b8443f98f235bebc86` | 任意采样率 WAV 线性重采样至 48 kHz + 192 B/ms 实时流控完整播放 |
| **M2.5 电源与 EC** | `M25_Power_KB3310B/YLPOWER.SYS` | `258961985ab5aebe82a94f46424855d72e5936c35579969a01d94d587a86703d` | KB3310B EC 电池/温度/风扇/背光（`0xF4F5`）+ M3 缓存遥测通过 |
| **M2.5/M3 控制工具** | `M25_Power_KB3310B/ECCTL.EXE` | `511e4e3c221fa34997493beca35f5a563514f7c9b583c719a0a63f9b307a1d1d` | `ecctl status` / `ecctl cache` / `ecctl bright` 全部真机验证通过 |

---

## 2. M3 与 SM712 关键真机工程结论（后续阶段严禁破坏）

1. **M3.2 同色感知缓存（99% 命中率）完整闭环**：
   - `KSEG0` 开启 `CCA=3`（L1+L2 Write-Back）；TLB 装填对比 `VA[13:12]` 与 `PA[13:12]`，同色保留 `CCA=3`，异色先刷 `KSEG0` 别名（`cache 0x15 + 0x17`）再降级 `CCA=2`；MMIO 保持 `CCA=2`。
   - **必须挂全全部 9 个 HAL 缓存维护导出**（`HalSweepDcache +0x514`、`HalSweepIcache +0x538`、`HalSweepDcacheRange +0x55c`、`HalSweepIcacheRange +0x564`、`HalChangeColorPage +0x56c`、`HalFlushIoBuffers +0x590`、`HalFlushDcachePage +0x1d60`、`HalPurgeDcachePage +0x1d78`、`HalPurgeIcachePage +0x1d80`），且全清数据缓存时必须**先刷 64 KiB 4-way L1 D-cache（`cache 1`），再刷 512 KiB 4-way L2（`cache 3`）**。
2. **SM712 显存窗口铁律（严禁越过 2 MiB 边界）**：
   - 真机实验证实：将 SM712 显存映射从 `1024×600×2 = 1.17 MiB (0x12C000)` 扩大至 `32-bit`（`2.34 MiB` / `4 MiB`）并在开启缓存下运行时，会触发 8089B 硬件总线级随机锁死（连 `CapsLock` 指示灯中断都死掉）；撤回回 `1.17 MiB` 16-bit 窗口后立即恢复 100% 稳定。后续所有阶段固定采用 **1024×600 16-bit（65,536 色）** 定版，不再折腾 32-bit 显存扩容。
