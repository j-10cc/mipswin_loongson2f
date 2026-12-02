# Loongson-2F Memory Boundaries, Address Map & CPU Errata

## 1. MIPS32 / Loongson-2F Virtual & Physical Address Boundaries

| Segment | Virtual Range | Physical Mapping | Caching | Permitted Usage |
|---|---|---|---|---|
| `KUSEG` | `0x00000000 - 0x7FFFFFFF` | TLB mapped | Per-PTE `CCA` | User-mode processes |
| `KSEG0` | `0x80000000 - 0x9FFFFFFF` | Direct `VA - 0x80000000` (`0..512 MiB`) | `CP0 Config.K0` (`3` = WB) | ARC loader, NT kernel, HAL, resident trampoline/locks, same-color zeroing |
| `KSEG1` | `0xA0000000 - 0xBFFFFFFF` | Direct `VA - 0xA0000000` (`0..512 MiB`) | Always Uncached | MMIO, Bonito64/CS5536/EC ports, `M0_DIAG` shared page, DMA descriptor rings |
| `KSEG2` | `0xC0000000 - 0xFFFFFFFF` | TLB mapped | Per-PTE `CCA` | Dynamically loaded NT drivers (`.SYS`), paged/nonpaged pool, `MmMapIoSpace` |

### Hard Physical Address Boundaries on Loongson-2F + Bonito64
- **`0x00000000 - 0x0FFFFFFF` (Low 256 MiB RAM)**:
  - `0x00200000 - 0x002FEFFF`: Resident ARC firmware, SPB, HAL extension trampolines, shared EC spinlock (`ec_lock_kseg0`). Must be reserved in ARC `MemoryDescriptors` as `MemoryFirmwarePermanent`.
  - `0x002FF000 - 0x002FFFFF` (`PFN 0x02ff`): `M0_DIAG` shared blackbox & board-handoff page. **Always `CCA=2`**, accessed via `0xA02FF000`.
  - `0x00300000+`: NT kernel (`NTOSKRNL.EXE` / `NTKRNLMP.EXE`) and `HAL.DLL` load region.
- **`0x10000000 - 0x1FFFFFFF` (PCI / MMIO / Northbridge / Southbridge)**:
  - `0x10000000 - 0x17FFFFFF`: PCI Memory window (SM712 VRAM, EHCI/OHCI/RTL8139 MMIO BARs).
  - `0x1FD00000 - 0x1FDFFFFF`: PCI I/O & ISA legacy I/O window (`i8042`, `8259 PIC`, `IDE`, `EC 0x380`).
  - `0x1FE00000 - 0x1FE0FFFF`: Bonito64 northbridge control & interrupt registers (`BONITO_INTPOL`, `BONITO_INTEN`, `BONITO_PCIMAP_CFG`).
  - `0x1FE80000 - 0x1FEFFFFF`: Bonito64 PCI Type-0/Type-1 configuration space window.
  - **Rule**: Every `PA >= 0x10000000` is strictly non-RAM and MUST NEVER be mapped `CCA=3`.

---

## 2. Loongson-2F CPU Errata (Mandatory Mitigations)

### 2.1 `0x00000000` (`nop`) Pipeline Hang Erratum
- Loongson-2F can hang when executing canonical `0x00000000` (`sll $zero, $zero, 0`) in certain pipeline sequences.
- **Mitigation**:
  - Pass `-Wa,-mfix-loongson2f-nop` to every `mipsel-linux-gnu-gcc` invocation (replaces `nop` with `or $at, $at, $zero` = `0x00200825`).
  - Pass `-Wa,-mfix-loongson2f-jump` for bootloader/trampoline code where indirect jumps occur.
  - Enforce an automated **zero `0x00000000` words** build gate across all executable ELF sections (`SHF_EXECINSTR`).

### 2.2 Cross-Segment BTB Indirect-Jump Hang (`KSEG0 <-> KSEG2`)
- Jumping indirectly via `jalr` from `KSEG0` kernel code into `KSEG2` driver code (or vice versa) inside high-IRQL paths (most notably NT's `KeSynchronizeExecution`) triggers Loongson-2F BTB bus lockups.
- **Mitigation**:
  - Keep all HAL/TLB/IRQ trampolines inside `KSEG0` (`0x80200000..0x802FEFFF`).
  - Never call `KeSynchronizeExecution` from drivers (see `loongson2f-nt-driver-porting`).

### 2.3 64-Bit GPR Preservation in 32-Bit NT Mode
- Even though NT 3.51 MIPS is 32-bit (`O32`-like ABI), Loongson-2F is a 64-bit MIPS III core (`CP0 Status.KX/SX/UX` or 64-bit register ops in kernel/crypto/copy routines).
- **Mitigation**: TLB shootdown and interrupt trampolines MUST save/restore full 64-bit registers (`sd`/`ld`) into a **32-byte aligned** save buffer (`m3_shootdown_save`).

---

## 3. Read-Only Pre-Flight for In-Memory Kernel / HAL Patching (`B01`)

Never write a single patch word into loaded `NTOSKRNL.EXE`, `NTKRNLMP.EXE`, or `HAL.DLL` until a dedicated read-only verification function confirms:
1. Valid PE signature and expected PE checksum (e.g. `HAL8089B.DLL` `csum == 0x7e00`).
2. Exact expected original instruction words at **every single patch RVA** (e.g. all 26 HAL patch sites, `Zw*` stubs, and kernel hook sites).
3. If **any** site mismatches, return `0` with **zero bytes modified** and display a clear diagnostic error instead of booting into silent memory corruption.
