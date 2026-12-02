# Interrupt Synchronization, BTB Erratum & Handle Lifetime Rules

## 1. Ban `KeSynchronizeExecution` -> Use Inline `CP0 Status.IE` (`RR04`)

### Why `KeSynchronizeExecution` Fails on Loongson-2F
Windows NT's `KeSynchronizeExecution(Interrupt, SynchronizeRoutine, Context)`
executes inside `KSEG0` (`NTOSKRNL.EXE`) and performs an indirect `jalr` to
`SynchronizeRoutine` in `KSEG2` (driver image) at DIRQL. On Loongson-2F, this
cross-segment indirect jump pattern triggers a BTB pipeline/bus lockup under
interrupt load.

### Approved Replacement (Inline `CP0 Status.IE` Critical Section)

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

*(With `-Wa,-mfix-loongson2f-nop`, each `nop` assembles to `or $at, $at, $zero`,
never `0x00000000`.)*

### Rules for Inline `CP0 Status.IE` Sections
- Keep the critical section **strictly bounded** (only pointer swaps, flag
  checks, or ringing a single doorbell register like `EHCI IAAD`).
- Never call pageable code, `KeStallExecutionProcessor` for long waits, or NT
  dispatcher APIs while `Status.IE == 0`.
- Enforce via `audit_pe_driver.py` that `KeSynchronizeExecution\0` never appears
  in any driver PE binary.

---

## 2. Cross-Driver Shared Hardware Spinlock (e.g., EC `0x1fd00380`)

When two independent drivers access the same indexed I/O port pair (e.g.
`YLPOWER.SYS` reading battery/backlight and `RTL8187B.SYS` toggling RF-kill on
ENE KB3310B EC):
1. Allocate a single 32-bit spinlock word in resident `KSEG0` firmware RAM and
   publish its `KSEG0` address via `M0_DIAG->ec_lock_kseg0`.
2. Every driver accessing the shared hardware MUST:
   - `sr = loongson_irq_save_disable();`
   - Acquire the `KSEG0` spinlock (`ll`/`sc` or single-core test-and-set under `IE=0`).
   - Perform the complete index-high / index-low / data transaction.
   - Release the spinlock and `loongson_irq_restore(sr);`.

---

## 3. Hotplug Device Handle Generations & Media Leases (`RR05`, `RR07`)

### 3.1 Generation-Tagged Exported Handles
When a bus driver (e.g. `USB8089.SYS`) exports transfer APIs to client drivers
(e.g. `RTL8187B.SYS`), raw slot numbers `1..16` are unsafe across hotplug:
- Encode `handle = ((gen & 0x03FFFFFFu) << 5) | (slot & 0x1Fu)` (bit 31 reserved
  for simulator/special flags; `gen` is monotonically incremented and never 0).
- Every exported entry (`ControlTransfer`, `BulkTransfer`, `SubmitAsyncBulk`,
  `CancelEndpoint`) MUST re-verify `(handle_gen == slot->gen && slot->present)`
  **inside** `xfer_lock` / `async_lock` before touching any HCD structure.

### 3.2 Removable Storage Media Leases
- Maintain a monotonic `media_gen` counter per storage slot; increment on
  `UNIT ATTENTION`, disconnect, or media change.
- User-mode raw-sector tools (e.g. FAT32 transfer utilities) MUST bind their
  BPB/FAT cache to the current `media_gen` and pass it in every sector R/W
  IOCTL; the kernel rejects stale `media_gen` immediately to prevent corrupting
  a newly inserted card/drive.
