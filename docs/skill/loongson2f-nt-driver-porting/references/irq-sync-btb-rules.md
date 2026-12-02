# 中断同步、BTB 勘误与句柄生命周期规范

## 1. 禁用 `KeSynchronizeExecution` → 改用内联 `CP0 Status.IE`（`RR04`）

### 为何龙芯 2F 上必须禁用 `KeSynchronizeExecution`
Windows NT 的 `KeSynchronizeExecution(Interrupt, SynchronizeRoutine, Context)` 运行在 `KSEG0`（`NTOSKRNL.EXE`）内，会在 DIRQL 通过间接跳转 `jalr` 跳入 `KSEG2`（驱动映像）中的回调。在龙芯 2F 上，该跨段间接跳转模式在高并发中断下会触发 BTB 流水线/总线死锁。

### 标准替代实现（内联 `CP0 Status.IE` 临界区）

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

*（配合 `-Wa,-mfix-loongson2f-nop`，每条 `nop` 自动汇编为 `or $at, $at, $zero`，绝不会产生 `0x00000000`。）*

### 使用约束
- 临界区必须**极短且无阻塞**（仅做链表指针摘挂、标志位更新或敲响单个门铃寄存器如 `EHCI IAAD`）。
- `Status.IE == 0` 期间严禁调用分页代码、长延时 `KeStallExecutionProcessor` 或 NT 调度器 API。
- 通过 `audit_pe_driver.py` 强制门禁校验：任意驱动二进制中绝不允许出现 `KeSynchronizeExecution\0`。

---

## 2. 跨驱动共享硬件自旋锁（如 EC `0x1fd00380`）

当多个独立驱动共享同一组索引/数据 I/O 端口（例如 `YLPOWER.SYS` 读写电池/背光、`RTL8187B.SYS` 切换无线射频开关）时：
1. 在常驻 `KSEG0` 固件内存中分配唯一 32 位自旋锁字，经 `M0_DIAG->ec_lock_kseg0` 发布地址。
2. 每个访问该硬件的驱动必须遵循：
   - `sr = loongson_irq_save_disable();`
   - 获取 `KSEG0` 自旋锁；
   - 完成完整的高字节索引 / 低字节索引 / 数据读写事务；
   - 释放自旋锁并 `loongson_irq_restore(sr);`。

---

## 3. 热插拔设备句柄代数与存储介质租约（`RR05`、`RR07`）

### 3.1 带代数的跨驱动设备句柄
总线驱动（如 `USB8089.SYS`）向客户端驱动（如 `RTL8187B.SYS`）导出传输 API 时，绝不能直接暴露裸槽位号 `1..16`：
- 句柄编码格式：`handle = ((gen & 0x03FFFFFFu) << 5) | (slot & 0x1Fu)`（第 31 位保留作仿真标记；`gen` 单调递增且永不为 0）。
- 所有导出入口（`ControlTransfer`、`BulkTransfer`、`SubmitAsyncBulk`、`CancelEndpoint`）都必须在 `xfer_lock` / `async_lock` 内二次校验 `(handle_gen == slot->gen && slot->present)`。

### 3.2 可移动存储介质租约
- 每个存储槽位维护单调递增的 `media_gen`，在收到 `UNIT ATTENTION`、拔出或换卡时立即递增。
- 用户态裸扇区工具（如 FAT32 传输工具）必须将 BPB/FAT 缓存绑定到当前 `media_gen` 并在每次扇区读写 IOCTL 中传回；内核检测到过期 `media_gen` 立即拒绝，防止旧盘偏移写入新插卡片。
