#!/usr/bin/env bash
# Standalone reproducible build for Lemote Yeeloong 8089B Windows NT 4.0 MIPS (Branch: NT4)
# Leaves NT 3.51 build-all.sh and release/Yeeloong8089B-NT351 100% untouched.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
REL="$ROOT/release/Yeeloong8089B-NT4"
SSH_CFG="${LIMA_SSH_CONFIG:-$HOME/.lima/nt351-r14/ssh.config}"
SSH_HOST="${LIMA_SSH_HOST:-lima-nt351-r14}"

build_inner() {
    local work="$1"
    export TMPDIR="${TMPDIR:-/tmp}"

    echo "[1/2] Building NT4-8089B.ELF..."
    make -C "$work/arc" -f Makefile.nt4 clean all

    echo "[2/2] Building SM712.SYS (1024x600 RGB565 Video Miniport)..."
    local py="python3 $work/nt-toolchain/build_nt_driver.py"
    local tc="$work/nt-toolchain"
    local out="$work/build-pe-nt4"
    rm -rf "$out" && mkdir -p "$out"

    $py --source "$tc/sm712.c" --output-dir "$out/sm712" --output-name SM712.SYS --spec "$tc/specs/sm712.json"

    mkdir -p "$work/dist-nt4"
    cp "$work/arc/build-nt4/nt4-8089b.elf"       "$work/dist-nt4/NT4-8089B.ELF"
    cp "$work/arc/build-nt4/nt4-8089b-debug.elf" "$work/dist-nt4/nt4-8089b-debug.elf"
    cp "$out/sm712/SM712.SYS"                    "$work/dist-nt4/SM712.SYS"
}

if [[ "${1:-}" == "--inner" ]]; then
    build_inner "$2"
    exit 0
fi

DIST_TMP="$(mktemp -d /tmp/nt4-8089b-dist.XXXXXX)"
trap 'rm -rf "$DIST_TMP"' EXIT

if command -v mipsel-linux-gnu-gcc >/dev/null 2>&1; then
    build_inner "$ROOT"
    cp "$ROOT/dist-nt4/"* "$DIST_TMP/"
    rm -rf "$ROOT/build-pe-nt4" "$ROOT/dist-nt4" "$ROOT/arc/build-nt4"
else
    echo "Using Lima VM ($SSH_HOST) for MIPS cross-compilation..."
    COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$ROOT" \
        build-nt4.sh arc probe tools/qemu-malta-ata.h tools/qemu-malta-uart.h nt-toolchain | \
    ssh -F "$SSH_CFG" "$SSH_HOST" '
        set -euo pipefail
        export TMPDIR=/dev/shm
        rm -rf /dev/shm/nt4-8089b-build && mkdir -p /dev/shm/nt4-8089b-build
        tar -xf - -C /dev/shm/nt4-8089b-build
        bash /dev/shm/nt4-8089b-build/build-nt4.sh --inner /dev/shm/nt4-8089b-build >&2
        tar -cf - -C /dev/shm/nt4-8089b-build/dist-nt4 .
        rm -rf /dev/shm/nt4-8089b-build
    ' | tar -xf - -C "$DIST_TMP"
fi

mkdir -p "$REL/N1_Display"
cp "$DIST_TMP/NT4-8089B.ELF"       "$REL/NT4-8089B.ELF"
cp "$DIST_TMP/NT4-8089B.ELF"       "$REL/NT48089B.ELF"
cp "$DIST_TMP/nt4-8089b-debug.elf" "$ROOT/release/nt4-8089b-debug.elf"
cp "$DIST_TMP/SM712.SYS"           "$REL/N1_Display/SM712.SYS"

(
    cd "$REL"
    shasum -a 256 NT4-8089B.ELF NT48089B.ELF boot.cfg README.txt N1_Display/SM712.SYS N1_Display/SM712.INF > SHA256SUMS
)

echo "Built successfully:"
ls -lh "$REL/NT4-8089B.ELF" "$REL/NT48089B.ELF" "$ROOT/release/nt4-8089b-debug.elf" "$REL/N1_Display/SM712.SYS"
cat "$REL/SHA256SUMS"
