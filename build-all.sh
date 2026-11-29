#!/usr/bin/env bash
# Reproducible full-stack build for Lemote Yeeloong 8089B Windows NT 3.51 MIPS
# Builds:
#   - NT8089B.ELF (Unified ARC bootloader + HAL PCI/IRQ + M3.2 Color-Aware L1/L2 Cache)
#   - SM712.SYS   (1024x600 16-bit RGB565 Display Miniport)
#   - RTL8139.SYS (Realtek RTL8139 NDIS 3.0 Ethernet Miniport)
#   - CS5536AC.SYS, CS5536AC.DLL, ACTEST.EXE, WAVTEST.EXE (CS5536 AC'97 + ALC203 Audio)
#   - YLPOWER.SYS, ECCTL.EXE (KB3310B EC Power/Battery/Brightness + M3 Cache Telemetry)
#   - USB8089.SYS, USBCTL.EXE (OHCI 1.0 + EHCI 1.0 + USB HID + USB/SD Mass Storage)
#   - RTL8187B.SYS, WIFICTL.EXE (Onboard Realtek RTL8187B USB 2.0 802.11b/g WPA2-PSK Wi-Fi)
#
# Runs natively if mipsel-linux-gnu-gcc is in PATH, or automatically via Lima VM (nt351-r14).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
REL="$ROOT/release/Yeeloong8089B-NT351"
SSH_CFG="${LIMA_SSH_CONFIG:-$HOME/.lima/nt351-r14/ssh.config}"
SSH_HOST="${LIMA_SSH_HOST:-lima-nt351-r14}"

build_inner() {
    local work="$1"
    export TMPDIR="${TMPDIR:-/tmp}"

    echo "[1/3] Building NT8089B.ELF..."
    make -C "$work/arc" clean all

    echo "[2/3] Building NT 3.51 MIPS drivers, MME DLL, and utilities..."
    local py="python3 $work/nt-toolchain/build_nt_driver.py"
    local tc="$work/nt-toolchain"
    local out="$work/build-pe"
    rm -rf "$out" && mkdir -p "$out"

    $py --source "$tc/sm712.c"        --output-dir "$out/sm712"   --output-name SM712.SYS    --spec "$tc/specs/sm712.json"
    $py --source "$tc/rtl8139.c"      --output-dir "$out/rtl8139" --output-name RTL8139.SYS  --spec "$tc/specs/rtl8139.json"
    $py --source "$tc/cs5536ac.c"     --output-dir "$out/ac"      --output-name CS5536AC.SYS --spec "$tc/specs/cs5536ac.json"
    $py --source "$tc/cs5536ac_dll.c" --output-dir "$out/acdll"   --output-name CS5536AC.DLL --spec "$tc/specs/cs5536ac_dll.json" \
        --subsystem 2 --entry DllMain --base 0x10000000 --dll --exports DriverProc,wodMessage
    $py --source "$tc/actest.c"       --output-dir "$out/actest"  --output-name ACTEST.EXE   --spec "$tc/specs/actest.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$tc/wavtest.c"      --output-dir "$out/wavtest" --output-name WAVTEST.EXE  --spec "$tc/specs/wavtest.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$tc/ylpower.c"      --output-dir "$out/ylpower" --output-name YLPOWER.SYS  --spec "$tc/specs/ylpower.json"
    $py --source "$tc/ecctl.c"        --output-dir "$out/ecctl"   --output-name ECCTL.EXE    --spec "$tc/specs/ecctl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$tc/usb8089.c"      --output-dir "$out/usb8089"  --output-name USB8089.SYS  --spec "$tc/specs/usb8089.json" \
        --exports Usb8089FindDevice,Usb8089ControlTransfer,Usb8089BulkTransfer,Usb8089SubmitAsyncBulk,Usb8089CancelEndpoint
    $py --source "$tc/usbctl.c"       --output-dir "$out/usbctl"   --output-name USBCTL.EXE   --spec "$tc/specs/usbctl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$tc/rtl8187b.c"     --output-dir "$out/rtl8187b" --output-name RTL8187B.SYS --spec "$tc/specs/rtl8187b.json"
    $py --source "$tc/wifictl.c"      --output-dir "$out/wifictl"  --output-name WIFICTL.EXE  --spec "$tc/specs/wifictl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000

    mkdir -p "$work/dist"
    cp "$work/arc/build/nt8089b.elf"       "$work/dist/NT8089B.ELF"
    cp "$work/arc/build/nt8089b-debug.elf" "$work/dist/nt8089b-debug.elf"
    cp "$out/sm712/SM712.SYS"              "$work/dist/SM712.SYS"
    cp "$out/rtl8139/RTL8139.SYS"          "$work/dist/RTL8139.SYS"
    cp "$out/ac/CS5536AC.SYS"              "$work/dist/CS5536AC.SYS"
    cp "$out/acdll/CS5536AC.DLL"           "$work/dist/CS5536AC.DLL"
    cp "$out/actest/ACTEST.EXE"            "$work/dist/ACTEST.EXE"
    cp "$out/wavtest/WAVTEST.EXE"          "$work/dist/WAVTEST.EXE"
    cp "$out/ylpower/YLPOWER.SYS"          "$work/dist/YLPOWER.SYS"
    cp "$out/ecctl/ECCTL.EXE"              "$work/dist/ECCTL.EXE"
    cp "$out/usb8089/USB8089.SYS"          "$work/dist/USB8089.SYS"
    cp "$out/usbctl/USBCTL.EXE"            "$work/dist/USBCTL.EXE"
    cp "$out/rtl8187b/RTL8187B.SYS"        "$work/dist/RTL8187B.SYS"
    cp "$out/wifictl/WIFICTL.EXE"          "$work/dist/WIFICTL.EXE"
}

if [[ "${1:-}" == "--inner" ]]; then
    build_inner "$2"
    exit 0
fi

DIST_TMP="$(mktemp -d /tmp/nt8089b-dist.XXXXXX)"
trap 'rm -rf "$DIST_TMP"' EXIT

if command -v mipsel-linux-gnu-gcc >/dev/null 2>&1; then
    build_inner "$ROOT"
    cp "$ROOT/dist/"* "$DIST_TMP/"
    rm -rf "$ROOT/build-pe" "$ROOT/dist" "$ROOT/arc/build"
else
    echo "Using Lima VM ($SSH_HOST) for MIPS cross-compilation..."
    COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$ROOT" \
        build-all.sh arc probe tools/qemu-malta-ata.h tools/qemu-malta-uart.h nt-toolchain | \
    ssh -F "$SSH_CFG" "$SSH_HOST" '
        set -euo pipefail
        export TMPDIR=/dev/shm
        rm -rf /dev/shm/nt8089b-build && mkdir -p /dev/shm/nt8089b-build
        tar -xf - -C /dev/shm/nt8089b-build
        bash /dev/shm/nt8089b-build/build-all.sh --inner /dev/shm/nt8089b-build >&2
        tar -cf - -C /dev/shm/nt8089b-build/dist .
        rm -rf /dev/shm/nt8089b-build
    ' | tar -xf - -C "$DIST_TMP"
fi

echo "[3/3] Updating release/Yeeloong8089B-NT351 and ZIP archive..."
cp "$DIST_TMP/NT8089B.ELF"       "$REL/NT8089B.ELF"
cp "$DIST_TMP/nt8089b-debug.elf" "$ROOT/release/nt8089b-debug.elf"
cp "$DIST_TMP/SM712.SYS"         "$REL/M1_Display/SM712.SYS"
cp "$DIST_TMP/RTL8139.SYS"       "$REL/M2_Ethernet_RTL8139/RTL8139.SYS"
cp "$DIST_TMP/CS5536AC.SYS"      "$REL/M2_Audio_CS5536AC/CS5536AC.SYS"
cp "$DIST_TMP/CS5536AC.DLL"      "$REL/M2_Audio_CS5536AC/CS5536AC.DLL"
cp "$DIST_TMP/ACTEST.EXE"        "$REL/M2_Audio_CS5536AC/ACTEST.EXE"
cp "$DIST_TMP/WAVTEST.EXE"       "$REL/M2_Audio_CS5536AC/WAVTEST.EXE"
cp "$DIST_TMP/YLPOWER.SYS"       "$REL/M25_Power_KB3310B/YLPOWER.SYS"
cp "$DIST_TMP/ECCTL.EXE"         "$REL/M25_Power_KB3310B/ECCTL.EXE"
mkdir -p "$REL/M4_USB" "$REL/M4_WiFi_RTL8187B"
cp "$DIST_TMP/USB8089.SYS"       "$REL/M4_USB/USB8089.SYS"
cp "$DIST_TMP/USBCTL.EXE"        "$REL/M4_USB/USBCTL.EXE"
cp "$DIST_TMP/RTL8187B.SYS"      "$REL/M4_WiFi_RTL8187B/RTL8187B.SYS"
cp "$DIST_TMP/WIFICTL.EXE"       "$REL/M4_WiFi_RTL8187B/WIFICTL.EXE"

(cd "$REL" && shasum -a 256 \
    NT8089B.ELF boot.cfg README.txt INSTALL-M22-M25.BAT INSTALL-M4-USB.BAT INSTALL-M4-WIFI.BAT \
    M1_Display/SM712.SYS M1_Display/SM712.INF \
    M2_Ethernet_RTL8139/RTL8139.SYS M2_Ethernet_RTL8139/OEMNADRL.INF \
    M2_Audio_CS5536AC/CS5536AC.SYS M2_Audio_CS5536AC/CS5536AC.DLL M2_Audio_CS5536AC/CS5536AC.REG \
    M2_Audio_CS5536AC/ACTEST.EXE M2_Audio_CS5536AC/WAVTEST.EXE \
    M25_Power_KB3310B/YLPOWER.SYS M25_Power_KB3310B/YLPOWER.REG M25_Power_KB3310B/ECCTL.EXE \
    M4_USB/USB8089.SYS M4_USB/USB8089.REG M4_USB/USBCTL.EXE \
    M4_WiFi_RTL8187B/RTL8187B.SYS M4_WiFi_RTL8187B/OEMNADWL.INF \
    M4_WiFi_RTL8187B/OEMSETUP.INF M4_WiFi_RTL8187B/WIFICTL.EXE > SHA256SUMS)

find "$REL" -name ".DS_Store" -delete
rm -f "$ROOT/release/Yeeloong8089B-NT351.zip"
(cd "$ROOT/release" && COPYFILE_DISABLE=1 zip -qr Yeeloong8089B-NT351.zip Yeeloong8089B-NT351 -x "*.DS_Store")

echo "Done! Package: $ROOT/release/Yeeloong8089B-NT351.zip"
shasum -a 256 "$REL/NT8089B.ELF" "$ROOT/release/Yeeloong8089B-NT351.zip"
