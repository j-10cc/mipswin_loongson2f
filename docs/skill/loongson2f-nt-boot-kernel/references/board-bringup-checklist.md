# New Loongson-2F Board Bring-Up Checklist

Use this checklist when porting `NT8089B.ELF` to another Loongson-2F machine
(e.g., Fuloong 2F, Yeeloong 8101B, LynLoong, Gdium).

## 1. PMON2000 Handoff & Memory Map
- [ ] Verify PMON entry registers (`$a0=argc`, `$a1=argv`, `$a2=envp`, `$a3=callvec`) and `memsize` / `highmemsize` parsing.
- [ ] Confirm safe low-RAM reservation window (default `0x80200000 - 0x802FFFFF`) does not collide with PMON resident code or `SETUPLDR` (`0x80600000`).
- [ ] Confirm `M0_DIAG` physical page (`0x002ff000`) is reserved and mapped uncached (`CCA=2`).

## 2. Northbridge (Bonito64) & Southbridge PCI Topology
- [ ] Enumerate Bus 0 PCI devices via PMON `pcicfg` / Linux `lspci -nnvv` and record exact `(dev, fn)` and BARs for:
  - Display controller (e.g., SM712 `00:08.0` or SiS315E on Fuloong 2F)
  - Ethernet controller (e.g., RTL8139 / RTL8111)
  - Southbridge (`CS5536` `00:0e.0` or `VIA VT82C686B`)
  - IDE/SATA controller (legacy `0x1F0/0x3F6` vs PCI native BARs)
  - USB OHCI / EHCI controllers (`NEC uPD720102`, `CS5536 00:0e.4/5`, etc.)
- [ ] If the southbridge uses virtual/hidden PCI headers (like CS5536 VSA2 `00:0e.4/5`), capture their 64-byte config headers during ARC init into `M0_DIAG` so NT's built-in PCI probe is undisturbed while the USB driver consumes them directly.

## 3. Dual Interrupt Routing (`IP6` + `IP2`)
- [ ] Map every onboard PCI device to its exact Bonito64 IRQ line (`IP6`) or Southbridge 8259 PIC IRQ line (`IP2`).
- [ ] Set `BONITO_INTPOL` (active-low for PCI) **once** during init; never toggle `BONITO_INTPOL` at runtime.
- [ ] For shared level-triggered 8259 IRQs (e.g., `IRQ 11` for CS5536 AC'97 + USB), explicitly set the corresponding bit in `ELCR2` (`0x4d1`) to level-triggered mode.
- [ ] Keep storm-guard threshold conservative (only mask an IRQ if `< 40 us` tight loop with zero `EPC` progress for `>= 16384` consecutive interrupts).

## 4. Board Power-Off, EC & Display Console
- [ ] Implement board-specific `HalReturnToFirmware` power-off sequence (e.g. Loongson-2F GPIO0 low on Yeeloong 8089B, or ACPI/PM1_CNT on Fuloong 2F).
- [ ] If an EC (like KB3310B) is present, allocate a resident `KSEG0` spinlock (`M0_DIAG->ec_lock_kseg0`) shared across power/RF-kill drivers.
- [ ] Configure framebuffer geometry (`width`, `height`, `stride`, `bpp`, VRAM phys) for ARC console and resident `IP7` watchdog banner.

## 5. Resident Watchdog & Dual-Mode Verification
- [ ] Hook `CP0 IP7` (`CLOCK2_LEVEL = 28`) and `KeBugCheckEx`; read preempted `OldIrql` from `KTRAP_FRAME + 0x114` and exclude `KiIdleLoop` range.
- [ ] Run `audit_elf_2f.py` -> MIPS III cache/TLB unit tests -> Mode 1 Desktop + Mode 2 Setup boot tests.
