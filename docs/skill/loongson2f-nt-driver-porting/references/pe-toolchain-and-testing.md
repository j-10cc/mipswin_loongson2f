# MIPS PE/COFF Toolchain, Atomic Upgrades & Verification

## 1. Building NT 3.51 MIPS Drivers & Utilities

Compile with `mipsel-linux-gnu-gcc` (`-EL -march=mips3 -mabi=32 -msoft-float -G0
-mno-abicalls -fno-pic -Wa,-mfix-loongson2f-nop`) and link/convert via
`src/nt-toolchain/build_nt_driver.py`:

- **Mandatory PE Structures**:
  - `.idata`: Resolved against `src/nt-toolchain/specs/<target>.json` and
    `src/nt-toolchain/ref/` reference DLLs/SYSs.
  - `.pdata`: MIPS function unwind table (required by NT 3.51 MIPS SEH & stack
    unwinder).
  - `.reloc`: Base relocations (`HIGHLOW`, `MIPS_JMPADDR`, `HIGHADJ`/`LOW`)
    cross-verified by linking at multiple image bases.
  - `.bss` file-size trimming: Trim trailing zero-filled `.bss` bytes from
    `.data`'s `SizeOfRawData` while preserving `VirtualSize` and IAT bytes.
  - PE32 header checksum: Mandatory for kernel drivers (`STATUS_IMAGE_CHECKSUM_MISMATCH`
    if wrong!).

## 2. Atomic In-Use Driver Upgrades (Installer Rule)

Windows NT 3.51 locks loaded `.SYS`/`.DLL` images on disk. Overwriting or
truncating an in-use driver can leave a half-written file or fail with sharing
violation, causing boot failure (`STATUS_IMAGE_CHECKSUM_MISMATCH`):

1. `DeleteFileW(L"<dst>.old");`
2. `MoveFileW(dst, L"<dst>.old");` (NT allows renaming a loaded image in place!)
3. `MoveFileExW(L"<dst>.old", NULL, MOVEFILE_DELAY_UNTIL_REBOOT);`
4. Create new `dst`, write full bytes, call **`FlushFileBuffers(hFile)`**, then `CloseHandle(hFile)`.
5. After updating service registry keys, call **`RegFlushKey(HKEY_LOCAL_MACHINE)`** before rebooting.

## 3. Verification Gates

1. **PE Static Audit**:
   ```bash
   python3 docs/skill/loongson2f-nt-driver-porting/scripts/audit_pe_driver.py --dma --dirql <DRIVER.SYS>
   ```
2. **Host-Clang Unit Harnesses**:
   Generate temporary wrappers from live driver C sources (replacing only MIPS
   inline `cache`/`sync`/`mtc0` asm and fixed `KSEG1` MMIO pointers with host
   recorders) and test:
   - Wedged EHCI/OHCI DMA quarantine (`MmFreeContiguousMemory` call count == 0)
   - Hotplug handle generation rejection
   - Register write-order traces (e.g. `PAUSE=0x03`, `RESUME=0x01`)
   - FAT16/FAT32 mirror rollback + `/sbin/fsck_msdos -n`
3. **QEMU & Real Hardware Smoke**:
   Inject built `.SYS` into a test disk image, boot on QEMU/hardware, and verify
   `M0_DIAG`: `freeze == 0`, `bugcheck == 0`, `storm == 0`, and hardware I/O
   functional.
