---
name: loongson2f-nt-driver-porting
description: >-
  Develop, port, and verify Windows NT 3.51 (MIPS) kernel drivers (.SYS),
  multimedia DLLs, and Win32 utilities on Loongson-2F machines (Bonito64 +
  CS5536 / VIA southbridges). Use whenever writing or modifying a display,
  network, audio, power/EC, USB HCD/HID/MSC, or Wi-Fi driver for Loongson-2F NT.
---

# Loongson-2F Windows NT Driver Porting

This skill codifies the mandatory DMA cache-coherency, MMIO/Posted-Write,
interrupt-synchronization (BTB erratum), hotplug lifetime, and MIPS PE build
rules for Windows NT drivers running on Loongson-2F hardware.

## Mandatory Hard Invariants (Never Violate)

1. **PCI DMA Window & Dual-Layer Cache Discipline**:
   - Never assume PCI bus DMA address == CPU physical address. On Bonito64, read
     `BONITO_PCIMAP_CFG` (`0xbfe00010`) and compute `dma_bus = phys | 0x80000000`.
   - **Descriptors & Rings** (PRD, TD, QH, TX/RX Ring): allocate via
     `MmAllocateContiguousMemory` and access **exclusively through `KSEG1`
     (`0xa0000000 | phys`)** + `sync` barrier.
   - **`KSEG0` Data Buffers**:
     - Before DMA Write (RAM -> Device): flush range with `cache 0x15` (L1 Hit
       WB-Inv D) + `cache 0x17` (L2 Hit WB-Inv S) + `sync`.
     - Before & after DMA Read (Device -> RAM): WB-Inv before submit (prevent
       dirty-line eviction clobbering DMA), Invalidate after completion before
       CPU read.
2. **Hardware DMA Ownership Quarantine (`RR03`)**:
   - **NEVER** call `MmFreeContiguousMemory` based on a retry counter or timeout
     while hardware may still reference a TD/QH/ring!
   - Wait for explicit hardware confirmation (EHCI `IAA` doorbell, OHCI
     `FMNUMBER` SOF advance, or controller halt `HCHalted=1`). If hardware is
     wedged, transition the pipe/controller to `QUARANTINED` and permanently
     leak/retain the DMA buffer rather than corrupting kernel memory.
3. **Posted-Write Flushing Before & Inside Interrupts**:
   - Before registering an ISR (`NdisMRegisterInterrupt` / `IoConnectInterrupt`)
     and before returning from an ISR after masking/acking hardware IRQs,
     **always read back a register on the same PCI device** to flush Bonito/PCI
     posted writes and prevent ghost interrupt storms.
4. **NEVER Import `KeSynchronizeExecution` (Loongson-2F BTB Erratum)**:
   - `KeSynchronizeExecution` performs a cross-segment `KSEG0 -> KSEG2` indirect
     `jalr` at DIRQL that triggers Loongson-2F BTB bus lockups.
   - Serialize ISR-shared state using **inline `CP0 Status.IE` save/disable/restore**
     (`mfc0`/`mtc0` + 3 hazard nops), keeping critical sections tiny and
     non-blocking.
5. **Cross-Driver Shared Hardware & Hotplug Handle Generations**:
   - Shared port-indexed hardware (e.g. EC `0x1fd00380`) MUST serialize through
     a resident `KSEG0` spinlock (`M0_DIAG->ec_lock_kseg0`) + `CP0 Status.IE`.
   - Exported device handles MUST encode a non-zero enumeration `generation`
     re-validated under lock (`RR05`); removable media swaps MUST immediately
     revoke stale `media_gen` raw leases (`RR07`).
6. **MIPS PE Integrity & Atomic In-Use Driver Upgrades**:
   - Every `.SYS`/`.DLL`/`.EXE` MUST have valid `.pdata` (MIPS unwind), `.reloc`
     (multi-base verified `REFHI/REFLO/JMPADDR`), and PE32 checksum.
   - Replacing an in-use driver on disk MUST `MoveFileW(dst, .old)` +
     `MoveFileExW(.old, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)` before writing the
     new file + `FlushFileBuffers` + `RegFlushKey`.

## Standard Porting Workflow

1. **Design DMA & MMIO Layer**:
   Follow [dma-cache-mmio-rules.md](./references/dma-cache-mmio-rules.md) for
   Bonito64 DMA address translation, `KSEG1` descriptor rings, `KSEG0` `0x15/0x17`
   flushes, Posted-Write readbacks, and `QUARANTINED` teardown.
2. **Design IRQ, Locking & Device Lifetimes**:
   Follow [irq-sync-btb-rules.md](./references/irq-sync-btb-rules.md) for inline
   `CP0 Status.IE` DIRQL critical sections, `M0_DIAG->ec_lock_kseg0`, and
   generation-tagged handles.
3. **Build MIPS PE & Verify Gates**:
   Follow [pe-toolchain-and-testing.md](./references/pe-toolchain-and-testing.md),
   then run the PE audit gate on every built driver:
   ```bash
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   ```
   (Omit `--dma` for PIO-only drivers and `--dirql` for drivers without inline
   DIRQL `CP0 Status.IE` serialization.)
4. **Host Unit Tests + QEMU Smoke**:
   Wrap live C sources with host-clang harnesses to test wedged-HCD quarantine,
   register-write ordering, and error recovery before booting on QEMU/hardware.
