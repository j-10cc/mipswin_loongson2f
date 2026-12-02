# PCI DMA, Cache Maintenance & MMIO Boundary Rules (Loongson-2F)

## 1. Bonito64 PCI Bus-Master DMA Address Translation

On Loongson-2F + Bonito64 boards, physical RAM at `0x00000000..0x0FFFFFFF` is
mapped into PCI bus space at `0x80000000..0x8FFFFFFF` (controlled by
`BONITO_PCIMAP_CFG` at `0xbfe00010`):

```c
static inline ULONG phys_to_pci_dma(ULONG phys) {
    /* Verify board pcimap_cfg if porting to a non-8089B northbridge */
    return phys | 0x80000000u;
}
```

- Always pass `phys_to_pci_dma(phys)` into PCI DMA descriptor/ring base
  registers (`RTL8139` `RBSTART`/`TSAD0..3`, `CS5536` `ACC_BM0_PRD`, `EHCI`
  `ASYNCLISTADDR`/`PERIODICLISTBASE`, `OHCI` `HcHCCA`).
- Keep DMA allocations strictly below `256 MiB` (`max_addr.LowPart = 0x0FFFFFFFu`).

---

## 2. Descriptor Rings (`KSEG1`) vs Data Buffers (`KSEG0`)

### 2.1 Hardware Descriptors / Rings -> `KSEG1` Only
- Allocate contiguous physical memory via `MmAllocateContiguousMemory`.
- Convert the physical address to `KSEG1`:
  `volatile UCHAR *ring_kseg1 = (volatile UCHAR *)(uintptr_t)(0xA0000000u | phys);`
- After writing descriptor fields (`next`, `buf_ptr`, `status`/`OWN` bit last),
  issue `__asm__ volatile("sync" ::: "memory");` before ringing the hardware
  doorbell.
- **Why**: Eliminates any possibility of VIPT L1 or L2 write-back aliasing
  between CPU descriptor updates and PCI bus-master reads/writes.

### 2.2 Large Data Buffers via `KSEG0` -> Explicit `0x15` + `0x17` Cache Ops
When using `KSEG0` (`0x80000000 | phys`) for bulk DMA payloads:

```c
static inline void dma_flush_kseg0_range(ULONG phys, ULONG len) {
    ULONG start = (0x80000000u | phys) & ~31u;
    ULONG end   = ((0x80000000u | phys) + len + 31u) & ~31u;
    for (ULONG a = start; a < end; a += 32u) {
        __asm__ volatile(
            "cache 0x15, 0(%0)\n\t"   /* L1-D Hit Writeback Invalidate */
            "cache 0x17, 0(%0)\n\t"   /* L2   Hit Writeback Invalidate */
            :: "r"(a) : "memory"
        );
    }
    __asm__ volatile("sync" ::: "memory");
}
```

- **DMA Write (CPU -> Device)**: Fill buffer -> `dma_flush_kseg0_range(phys, len)` -> arm hardware descriptor.
- **DMA Read (Device -> CPU)**:
  1. `dma_flush_kseg0_range(phys, len)` **before** arming hardware (prevents
     stale dirty lines from evicting into RAM while DMA is in flight).
  2. Wait for hardware completion.
  3. `dma_flush_kseg0_range(phys, len)` **again** before CPU reads received bytes.

---

## 3. DMA Hardware Ownership Quarantine (`RR03`)

**Never free a DMA buffer unless hardware has proven it stopped referencing it.**

| Controller / Engine | Mandatory Hardware Release Proof | If Proof Fails (Timeout / Wedged HW) |
|---|---|---|
| **EHCI Async QH** | `USBCMD.IAAD` doorbell rung -> `USBSTS.IAA` asserted in ISR | Mark `PIPE_STATE_QUARANTINED`; **do NOT call `MmFreeContiguousMemory`** |
| **OHCI ED/TD** | `HcFmNumber` strictly advances across >= 2 SOF frames after unlink | Mark `PIPE_STATE_QUARANTINED`; retain DMA |
| **EHCI / OHCI Halt** | `USBSTS.HCHalted == 1` (EHCI) or `HCR == 0` & non-`OPERATIONAL` (OHCI) | Set `hc->dma_quarantined = 1`; retain entire controller DMA pool |
| **Audio BM0 / NIC Ring** | Stop command written + status register confirms halted | Retain ring until clean stop |

- **Anti-Pattern (Forbidden)**: `if (++retries > 20) MmFreeContiguousMemory(...)`.
  A wedged controller can still DMA-write into freed kernel pool pages seconds
  later and cause random bugchecks.

---

## 4. MMIO Access & PCI Posted-Write Readback

- Map MMIO BARs strictly uncached (`MmMapIoSpace(pa, size, FALSE)` or direct
  `KSEG1`).
- PCI writes through Bonito64 are **posted** (buffered in the bridge).
- **Mandatory IRQ Ordering**:
  1. Mask device interrupts (`IMR = 0` / `USBINTR = 0`) and clear pending status.
  2. **Read back a register on the same device** (`(void)READ_REG(dev, REG_ISR)` + `sync`) to flush the posted write.
  3. Register ISR (`NdisMRegisterInterrupt` / `IoConnectInterrupt`).
  4. Enable interrupts.
- Inside an ISR: ack/mask the hardware source and **read back** before returning
  so the level-triggered line deasserts before the CPU re-enables interrupts.
