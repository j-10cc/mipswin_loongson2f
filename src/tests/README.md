# Windows NT 3.51 (Yeeloong 8089B) Verification Suite

This directory contains the self-contained, reproducible `G1`–`G4` verification suite for `release/NT351`.

## Quick Start

```bash
# Run G1 (ELF/PE static & disassembly gates) + G2 (direct MIPS III / live C harnesses)
./src/tests/run_all.sh

# Run G1 + G2 + G3 (QEMU-8089B Mode 1 Desktop + Mode 2 Setup) + G4 (2-Boot GUI YLSETUP/YLPANEL)
./src/tests/run_all.sh --with-qemu
```

By default, `run_all.sh` validates `<workspace>/release/nt351`. Override with `--candidate-dir=/path/to/dir`.

## Suite Inventory & Issue Coverage

| File | Gate | Covered Findings | Method |
| --- | --- | --- | --- |
| `test_g1_g2_boot_cache.py` | `G1` + `G2` | `RR01`, `RR02`, `B01`, `B02`, `R01`, `R15`, `R16` | Audits `NT8089B.ELF` (`0x00000000` scan, PE checksums) and executes the actual compiled MIPS III machine code of `m3_tlb_wi_common`, `m3_hal_flush_dcache_page`, `m3_hal_change_color_page`, `m0_zero_page`, `pmon_clean_ip3`, and `m2_ec_wait_ibf_clear` against a modeled 64-entry R4000 JTLB + `m3_pfn_uncached` bitmap. |
| `build_host_wrappers.py` | `G2` helper | `RR03`–`RR13` | Generates temporary host-clang `.inc` wrappers directly from live `src/drivers/` & `src/tools/cli/` C sources (replacing only MIPS inline `cache`/`sync` asm and KSEG1 base macros with host recorder hooks). |
| `test_g2_usb_hcd_msc.c` | `G2` | `RR03`, `RR04`, `RR05`, `RR07`, `RR08` | Compiles live `src/drivers/usb8089.c` + headers; exercises wedged EHCI/OHCI DMA quarantine (`MmFreeContiguousMemory` never called on unhalted HC), DIRQL `KeSynchronizeExecution` IAA batch chaining, 26-bit device handle generation across `YL8187SIM` bit 31, `UNIT ATTENTION` lease revocation, and BOT `dCSWDataResidue` / transport byte accounting. |
| `format_fat_images.py` + `test_g2_fat_usbctl.c` | `G2` | `RR06`, `RR07`, `RR09`, `R07`, `R20` | Compiles live `src/tools/cli/usbctl.c` against formatted FAT32 (`>= 65525` clusters) and FAT16 (`>= 4085` clusters) images; injects deterministic sector-write faults across FAT2 mirror writes, multi-cluster allocation, directory-commit ambiguity, and unrecoverable rollback failure, verifying every recoverable image with `/sbin/fsck_msdos -n`. |
| `test_g2_cs5536ac_sys.c` | `G2` | `RR12`, `R06` | Compiles live `src/drivers/cs5536ac.c` with an I/O port write log; proves `IOCTL_CS5536_PAUSE` writes `BM_CTL_PAUSE` (`0x03` = `11b` per AMD CS5536 §6.3.2.7) only while BM0 is actively running, and `RESUME` writes `0x01` in-place. |
| `test_g2_wifi_audio.c` | `G2` | `RR10`, `RR11`, `RR13`, `R02`, `R12`, `R17`–`R19` | Compiles live `src/drivers/rtl8187b.c` GTK helpers, `rtl8187b_crypto.h`, and `cs5536ac_dll.c`; verifies GTK re-installation idempotency (`RSC==0`, `RSC<cur`, PTK rekey, cross-KeyID), all 256 `g_tkip_sbox` entries against GF($2^8$) (`0xBC == 0xCAAF`), real-HW DMA stall freezing (`0` wall-clock advance), short `WriteFile` tracking, and I/O error drain + `WODM_RESET` recovery. |
| `test_g2_ramdisk_boot.c` | `G2.6` | Crossbar, RAMDisk, SetupTarget, `YLSETUP` | Compiles live `src/drivers/ylramd.c`, `src/arc/ls2f-xbar.h`, `src/arc/setup-target.h`, and `src/tools/gui/ylsetup_atomic.h` (106 checks); verifies §2.1.6 full-window 40-bit/64-bit crossbar validation & zero-overlap rollback, all-pairs anti-alias probe, Loongson-2F KSEG0/L1/L2 MDL cache sync, strict Mode 2 Setup target selection, and transactional file + SCM/Registry (`LoadOrderGroup` / `DriveLetter`) rollback. |
| `test_g3_qemu_smoke.py` | `G3` | End-to-end Boot + Drivers | Boots candidate `NT8089B.ELF` + candidate `.SYS` drivers in `qemu-system-mips64el` (`-M fuloong2e -cpu Loongson-2F-8089B`) for **Mode 1 Desktop (`1024x600`)** and **Mode 2 Setup (`800x600`)**, verifying `M0_DIAG`, `m3_stats_block` (`>= 95%` same-color rate), zero freeze/bugcheck/IRQ-storm, and rendered SM712 framebuffers. |
| `test_g4_gui_suite.py` | `G4` | 2-Boot GUI `YLSETUP` + `YLPANEL` | Executes two-boot QEMU acceptance of single-file `YLSETUP.EXE` installation, Program Manager `逸珑 8089B` group creation, and 5-tab `YLPANEL.EXE` Control Center. |
