#!/usr/bin/env bash
# Reproducible Pre-Release Verification Runner for Yeeloong 8089B Windows NT 3.51
# Executes G1 (static/ELF/PE integrity) + G2 (direct MIPS III / live C harness tests for
# Round-1 B01..R20 and Round-2 RR01..RR13) + optional G3 (--with-qemu end-to-end smoke).
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
SUITE_DIR="$ROOT_DIR/src/tests"
CAND_DIR="${CAND_DIR:-$ROOT_DIR/release/nt351}"
WITH_QEMU=0

for arg in "$@"; do
    case "$arg" in
        --with-qemu) WITH_QEMU=1 ;;
        --candidate-dir=*) CAND_DIR="${arg#*=}" ;;
        *) echo "Usage: $0 [--with-qemu] [--candidate-dir=PATH]" >&2; exit 2 ;;
    esac
done

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/nt351-gate.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

echo "=== [G1 + G2.1] Bootloader ELF Static Audit & MIPS III Machine-Code Execution (RR01, RR02, B01, B02, R01, R15, R16) ==="
python3 "$SUITE_DIR/test_g1_g2_boot_cache.py" "$CAND_DIR"

echo ""
echo "=== [G2 Prep] Generating Host Wrappers from Live src/drivers/ C Sources ==="
python3 "$SUITE_DIR/build_host_wrappers.py" "$WORK_DIR/inc"
python3 "$SUITE_DIR/format_fat_images.py" "$WORK_DIR/fat"

CC_FLAGS=(-O2 -Wall -Werror -Wno-unused-function)

echo "=== [G2.2] USB8089 HCD / DMA Quarantine / DIRQL IAA / Handle Gen / BOT Residue (RR03, RR04, RR05, RR07, RR08) ==="
clang "${CC_FLAGS[@]}" -I"$WORK_DIR/inc" "$SUITE_DIR/test_g2_usb_hcd_msc.c" -o "$WORK_DIR/test_g2_usb_hcd_msc"
"$WORK_DIR/test_g2_usb_hcd_msc"

echo ""
echo "=== [G2.3] USBCTL FAT16/FAT32 Mirror Rollback, Media Lease & Flush Gating + fsck_msdos (RR06, RR07, RR09, R07, R20) ==="
clang "${CC_FLAGS[@]}" -I"$ROOT_DIR/src/tools/cli" -I"$WORK_DIR/inc" "$SUITE_DIR/test_g2_fat_usbctl.c" -o "$WORK_DIR/test_g2_fat_usbctl"
"$WORK_DIR/test_g2_fat_usbctl" \
    "$WORK_DIR/fat/part_fat32.img" \
    "$WORK_DIR/fat/part_fat32_cardb.img" \
    "$WORK_DIR/fat/part_fat16.img" \
    "$WORK_DIR/fat"

echo ""
echo "=== [G2.4] CS5536AC.SYS Kernel BM0 Port Trace & Pause Encoding (RR12, R06) ==="
clang "${CC_FLAGS[@]}" -I"$WORK_DIR/inc" "$SUITE_DIR/test_g2_cs5536ac_sys.c" -o "$WORK_DIR/test_g2_cs5536ac_sys"
"$WORK_DIR/test_g2_cs5536ac_sys"

echo ""
echo "=== [G2.5] RTL8187B GTK Idempotency, TKIP S-Box GF(2^8) & CS5536AC.DLL Stall/Error Paths (RR10, RR11, RR13, R02, R12, R17-R19) ==="
clang "${CC_FLAGS[@]}" -I"$ROOT_DIR/src/drivers" -I"$WORK_DIR/inc" "$SUITE_DIR/test_g2_wifi_audio.c" -lpthread -o "$WORK_DIR/test_g2_wifi_audio"
"$WORK_DIR/test_g2_wifi_audio"

echo ""
echo "=== [G2.6] YLRAMD Handoff/PA/Strided-Probe/Unmapped-MDL/Transactional-IO/FAT16 & ARC boot_ram_range (P1-01..P2-03) ==="
clang "${CC_FLAGS[@]}" "$SUITE_DIR/test_g2_ramdisk_boot.c" -o "$WORK_DIR/test_g2_ramdisk_boot"
"$WORK_DIR/test_g2_ramdisk_boot"

if [[ "$WITH_QEMU" -eq 1 ]]; then
    echo ""
    echo "=== [G3] QEMU-8089B End-to-End Smoke: Mode 1 Desktop (1024x600) + Mode 2 Setup (800x600) ==="
    python3 "$SUITE_DIR/test_g3_qemu_smoke.py" "$CAND_DIR"

    echo ""
    echo "=== [G4] QEMU-8089B 2-Boot GUI Installer (YLSETUP.EXE) + 5-Tab Control Center (YLPANEL.EXE) ==="
    python3 "$SUITE_DIR/test_g4_gui_suite.py" "$CAND_DIR"
fi

echo ""
echo "=== ALL REQUESTED GATES PASSED ==="
