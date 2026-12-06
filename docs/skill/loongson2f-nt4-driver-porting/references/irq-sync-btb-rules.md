# 中断同步、共享锁与 NT 4.0 子系统边界规范

## 1. 禁用 `KeSynchronizeExecution` 与内联 `CP0 Status.IE` 临界区

### 1.1 硬件死锁根因
Windows NT 4.0 内核的 `KeSynchronizeExecution` 位于 `KSEG0`（`NTOSKRNL.EXE`），在 DIRQL 下通过 `jalr` 间接调用位于 `KSEG2` 驱动映像中的 `SynchronizeRoutine`。在龙芯 2F 高频中断抢占下，该跨段间接调用会触发 BTB 硬件勘误导致整机硬锁死。

### 1.2 标准替代方案
驱动中严禁导入 `KeSynchronizeExecution`，统一使用内联 `CP0 Status.IE` 保存/关中断/恢复原语保护与 ISR 共享的极短临界区：

```c
static inline ULONG loongson_irq_save_disable(void) {
    ULONG sr;
    __asm__ volatile(
        "mfc0 %0, $12\n\t"
        "ori  $at, %0, 1\n\t"
        "xori $at, $at, 1\n\t"
        "mtc0 $at, $12\n\t"
        "nop\n\tnop\n\tnop\n\t"
        : "=&r"(sr) :: "at", "memory"
    );
    return sr;
}

static inline void loongson_irq_restore(ULONG sr) {
    __asm__ volatile(
        "mtc0 %0, $12\n\t"
        "nop\n\tnop\n\tnop\n\t"
        :: "r"(sr) : "memory"
    );
}
```
- **约束**：关中断期间仅执行寄存器标志读写、环形队列指针推进或门铃置位，严禁调用任何可能分页、等待或长延时的内核 API。
- **卸载屏障**：驱动卸载停止后台系统线程时，若 `ObReferenceObjectByHandle` 失败仍须先 `ZwWaitForSingleObject` 等句柄退出；断开中断与取消定时器后须向目标处理器插入同步 DPC 屏障排空在途 DPC。

---

## 2. 跨驱动共享页与 `KSEG0` 自旋锁物理隔离边界（`NT4-F03`）

当多个驱动共享同一组硬件索引/数据端口（例如 `YLPOWER.SYS` 与 `RTL8187B.SYS` 共用 KB3310B EC 端口 `0x1fd00380..0x383`）时：
1. **物理区间与缓存行严格分离**：
   在共享物理页（如 `0x002ff000`）中，经 `KSEG1`（`0xA02FF000`，`CCA=2`）访问的公共诊断/遥测区（如 `[0x200..0x23F)`）与经 `KSEG0`（`0x802FF000`，`CCA=3`）原子 `ll`/`sc` 访问的跨驱动自旋锁（如 `[0x800..0x83F)` 独立 `64 B` 对齐区）**必须保持零字节重叠且相隔独立缓存行**！否则 `KSEG0` 缓存行回写会直接抹平 `KSEG1` 写入的遥测数据或锁字。
2. **原子事务闭环**：
   每次 EC 读写必须在 `loongson_irq_save_disable()` + 获取 `KSEG0` 自旋锁的保护下一次性完成 `HIGH_ADDR → LOW_ADDR → DATA` 全序列，再释放自旋锁并恢复 `Status.IE`。

---

## 3. NT 4.0 专有驱动子系统契约与状态提交边界

### 3.1 NDIS 4.0 无线/有线微端口（`RTL8187B.SYS` / `RTL8139.SYS`）
1. **`NDIS_MINIPORT_BLOCK` 关键偏移变化**：
   在 Windows NT 4.0 MIPS（NDIS 4.0）中，`EthDB` 过滤数据库指针从 NT 3.51 的 `+0xAC` 后移至 **`+0xD8`**！若误用旧偏移指示收包，进入桌面收到首帧广播包即触发 `IRQL_NOT_LESS_OR_EQUAL` 蓝屏。
2. **轮询型 USB 无线网卡中断句柄契约**：
   未调用 `NdisMRegisterInterrupt` 注册硬件中断线的微端口，`MiniportCharacteristics` 中的 `DisableInterruptHandler` 与 `EnableInterruptHandler` **必须填 `NULL`**，且 `EthFilterDprIndicateReceive` 必须在 `NdisSetTimer` DPC 上下文中调用。
3. **WPA2-PSK EAPOL 握手状态延后提交边界（`NT4-F11`）**：
   处理 AP 发来的 EAPOL 4-Way Msg 3/4 或 Group Key Msg 1/2 时，**必须先构造并确认 EAPOL 回复帧底层 USB Bulk 发送成功，随后才提交新的 `eapol_replay_counter` 并安装 PTK/GTK 密钥**！若在发送前提前递增重放计数器，一旦瞬时发送失败，AP 按同一 Replay Counter 重传的握手帧将被本机当作重放攻击丢弃导致死锁失联。
4. **开机零卡顿契约**：
   `CS5536AC`、`YLPOWER`、`USB8089` 服务保持 `Start = 1 (SERVICE_SYSTEM_START), Group = "Base"`；`Services\Dhcp\Group` 保持空串 `""`（严禁设为 `"TDI"` 导致未插网线时进桌面阻塞等待 60 秒）。

### 3.2 全双工音频与 MME 四合一驱动（`CS5536AC.SYS` + `CS5536AC.DLL`）
1. **点亮 NT 4.0 Explorer 任务栏小喇叭**：
   `SYSTRAY.EXE` 在登录时通过 `mxdMessage` 枚举混音器线路；只有同时暴露合法的 `MIXERLINE_COMPONENTTYPE_DST_SPEAKERS` 及绑定的音量（`VOLUME`）+ 静音（`MUTE`）控制项时，任务栏托盘才会显示小喇叭图标。
2. **缓冲推进、混音清理与录音会话隔离（`NT4-F09` / `NT4-F12`）**：
   - `wodMessage(WODM_WRITE)` 仅在内核 `WRITE_STREAM` IOCTL 返回成功后才推进应用写计数；位置查询基于真实硬件 DMA 游标推进（硬件停滞时不虚增位置）；
   - 当 WaveOut 与软波表 MIDI 共用内核环形缓冲时，`WODM_RESET` 必须从共享环中精确剥离尚未播放的 WaveOut 样本而不切断正在发声的 MIDI 流；
   - WaveIn 录音在 `WIDM_STOP` / `WIDM_RESET` / `WIDM_CLOSE` 时必须递增会话代次 `capture_gen`，丢弃工作线程在途读回的上一轮残留音频块，防止旧录音串入新会话。

### 3.3 USB 协议栈、热插拔盘符与可移动存储安全边界（`USB8089.SYS` + `USBMON.EXE`）
1. **原生滚轮鼠标与多端口键鼠共存**：
   解析 HID 报告滚轮位移 `dz != 0` 时设置 `MOUSE_INPUT_DATA.ButtonFlags |= 0x0400 (MOUSE_WHEEL)`、`ButtonData = (USHORT)(SHORT)(dz * 120)`；在 `Mouclass\Parameters` 与 `Kbdclass\Parameters` 开启 `ConnectMultiplePorts = 1`，使内置 PS/2 键鼠与外接 USB 键鼠无缝共存。
2. **带代次的设备句柄与 Explorer 动态盘符**：
   导出给 `RTL8187B.SYS` 的 USB 句柄必须内嵌单调递增非零代次 `gen` 并在锁内二次核验；外接 U 盘 `U:`/`V:` 不在内核静态挂死符号链接，而由登录自启的 `USBMON.EXE` 阻塞等待 `IOCTL_USB8089_WAIT_VOL_CHANGE`（须配妥 `IoSetCancelRoutine`），热插拔时调用 `DefineDosDeviceA` 并广播 `WM_DEVICECHANGE` 实时刷新 Explorer 图标。
3. **换卡零误写与安全弹出排他边界（`NT4-F05` / `NT4-F06` / `NT4-G02`）**：
   - 块读写收到 SCSI `UNIT ATTENTION (SK=06)`、`NOT READY (SK=02)` 或 `REQUEST SENSE` 失败时，**必须立即递增/吊销槽位 `media_id` 并直接返回错误，严禁自动重试把旧卡挂起写请求落到新换入的存储卡扇区上**！
   - 挂载时通过 `MODE SENSE(6)` Page `0x08` 探测设备写缓存状态（`WCE=0`、`WCE=1` 或 `UNKNOWN`）；若槽位发生过写操作且 `WCE != 0`，安全弹出时 `SYNCHRONIZE CACHE(10)` 一旦失败必须拒绝弹出。
   - 安全弹出全流程必须确保无并发写入竞争：对挂载的 FAT16 卷应持有排他卷锁（`FSCTL_LOCK_VOLUME`）刷新缓存并保持到内核槽位下线，对用户态 FAT32 原始扇区写租约若存在在途事务必须返回设备忙拒绝弹出。
