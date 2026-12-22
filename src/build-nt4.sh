#!/usr/bin/env bash
# Standalone reproducible build for Lemote Yeeloong 8089B Windows NT 4.0 MIPS (Branch: release/NT4)
# Builds NT4-8089B.ELF + all NT 4.0 MIPS drivers, MME DLL, GUI installer/panel, and utilities.
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SRC_DIR/.." && pwd)"
REL="$REPO_ROOT/release/nt4/Yeeloong8089B-NT4"
SSH_CFG="${LIMA_SSH_CONFIG:-$HOME/.lima/nt351-r14/ssh.config}"
SSH_HOST="${LIMA_SSH_HOST:-lima-nt351-r14}"

build_inner() {
    local work="$1"
    export TMPDIR="${TMPDIR:-/tmp}"

    local py="python3 $work/nt-toolchain/build_nt_driver.py"
    local tc="$work/nt-toolchain"
    local sp="$work/tools/nt4/specs"
    local out="$work/build-pe-nt4"
    rm -rf "$out" && mkdir -p "$out"

    echo "[1/3] Building NT 4.0 MIPS drivers, MME DLL, and utilities..."
    $py --source "$tc/sm712.c"                     --output-dir "$out/sm712"   --output-name SM712.SYS    --spec "$sp/sm712.json"
    $py --source "$work/tools/nt4/nt4_sm712fb.c"   --output-dir "$out/sm712fb" --output-name SM712FB.DLL  --spec "$work/tools/nt4/sm712fb_spec.json" \
        --subsystem 1 --entry DrvEnableDriver
    $py --source "$tc/rtl8139.c"                   --output-dir "$out/rtl8139" --output-name RTL8139.SYS  --spec "$sp/rtl8139.json"
    $py --source "$work/tools/nt4/nt4_cs5536ac.c"     --output-dir "$out/ac"      --output-name CS5536AC.SYS --spec "$sp/cs5536ac.json"
    $py --source "$work/tools/nt4/nt4_cs5536ac_dll.c" --output-dir "$out/acdll"   --output-name CS5536AC.DLL --spec "$sp/cs5536ac_dll.json" \
        --subsystem 2 --entry DllMain --base 0x10000000 --dll --exports DriverProc,wodMessage,widMessage,mxdMessage,modMessage,auxMessage
    $py --source "$tc/actest.c"                    --output-dir "$out/actest"  --output-name ACTEST.EXE   --spec "$sp/actest.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/nt4_wavtest.c"   --output-dir "$out/wavtest" --output-name WAVTEST.EXE  --spec "$sp/wavtest.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/nt4_ylpower.c"   --output-dir "$out/ylpower" --output-name YLPOWER.SYS  --spec "$sp/ylpower.json"
    $py --source "$work/tools/nt4/nt4_ylramd.c"    --output-dir "$out/ylramd"  --output-name YLRAMD.SYS   --spec "$sp/ylramd.json"
    $py --source "$tc/ecctl.c"                     --output-dir "$out/ecctl"   --output-name ECCTL.EXE    --spec "$sp/ecctl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/usb8089/usb8089.c" --output-dir "$out/usb8089" --output-name USB8089.SYS --spec "$sp/usb8089.json" \
        --exports Usb8089FindDevice,Usb8089ControlTransfer,Usb8089BulkTransfer,Usb8089SubmitAsyncBulk,Usb8089CancelEndpoint
    cp "$out/usb8089/USB8089.SYS" "$work/tools/nt4/refs/usb8089_ref.sys"
    $py --source "$work/tools/nt4/usb8089/usbctl.c"  --output-dir "$out/usbctl"  --output-name USBCTL.EXE  --spec "$sp/usbctl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/usb8089/usbmon.c"  --output-dir "$out/usbmon"  --output-name USBMON.EXE  --spec "$sp/usbmon.json" \
        --subsystem 2 --entry WinMainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/wifi/rtl8187b.c"   --output-dir "$out/rtl8187b" --output-name RTL8187B.SYS --spec "$sp/rtl8187b.json"
    $py --source "$work/tools/nt4/wifi/wifictl.c"    --output-dir "$out/wifictl"  --output-name WIFICTL.EXE  --spec "$sp/wifictl.json" \
        --subsystem 3 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/gui/ylsetup.c"     --output-dir "$out/ylsetup"  --output-name YLSETUP.EXE  --spec "$sp/ylsetup.json" \
        --subsystem 2 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/gui/ylpanel.c"     --output-dir "$out/ylpanel"  --output-name YLPANEL.EXE  --spec "$sp/ylpanel.json" \
        --subsystem 2 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/gui/desktext.c"    --output-dir "$out/desktext" --output-name DESKTEXT.EXE --spec "$sp/desktext.json" \
        --subsystem 2 --entry mainCRTStartup --base 0x00400000
    $py --source "$work/tools/nt4/ime/ylimehk.c"     --output-dir "$out/ylimehk"  --output-name YLIMEHK.DLL  --spec "$sp/ylimehk.json" \
        --subsystem 2 --entry DllMain --base 0x10000000 --dll --exports YlImeInstallHook,YlImeRemoveHook,YlImeCommitWide
    $py --source "$work/tools/nt4/ime/ylshell.c"     --output-dir "$out/ylshell"  --output-name YLSHELL.DLL  --spec "$sp/ylshell.json" \
        --subsystem 2 --entry DllMain --base 0x10040000 --dll
    $py --source "$work/tools/nt4/ime/ylime.c"       --output-dir "$out/ylime"    --output-name YLIME.EXE    --spec "$sp/ylime.json" \
        --subsystem 2 --entry mainCRTStartup --base 0x00400000

    python3 "$work/tools/nt4/pack_nt4_ylsetup.py" inject-icon --pe "$out/ylsetup/YLSETUP.EXE" --kind setup
    python3 "$work/tools/nt4/pack_nt4_ylsetup.py" inject-icon --pe "$out/ylpanel/YLPANEL.EXE" --kind panel

    python3 - "$out" "$work/arc/nt4-sm712fb-generated.h" "$work/nt-toolchain" <<'PY'
import json, struct, sys
from pathlib import Path
sys.path.insert(0, sys.argv[3])
from pe import pe_checksum

out_dir = Path(sys.argv[1])
hdr_path = Path(sys.argv[2])

# 1. Append NT 4.0 DISPLAY_RESOURCE (RT_RCDATA=10, ID=1, Lang=0x0409) to SM712FB.DLL
fb_path = out_dir / "sm712fb" / "SM712FB.DLL"
pe = bytearray(fb_path.read_bytes())
pe_off, = struct.unpack_from("<I", pe, 0x3c)
nsec, = struct.unpack_from("<H", pe, pe_off + 6)
optsz, = struct.unpack_from("<H", pe, pe_off + 20)
opt = pe_off + 24
sh = opt + optsz
assert sh + (nsec + 1) * 40 <= struct.unpack_from("<I", pe, opt + 60)[0]

last_vsz, last_rva = struct.unpack_from("<2I", pe, sh + (nsec - 1) * 40 + 8)
rsrc_rva = (last_rva + last_vsz + 4095) & ~4095
rsrc_payload = struct.pack("<9H", 17, 17, 2, 2, 1, 1, 0, 1, 1)
rsrc = bytearray()
rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
rsrc += struct.pack("<II", 10, 0x80000018)
rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
rsrc += struct.pack("<II", 1, 0x80000030)
rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
rsrc += struct.pack("<II", 0x0409, 0x00000048)
rsrc += struct.pack("<IIII", rsrc_rva + 0x58, len(rsrc_payload), 0, 0)
rsrc += rsrc_payload
rsrc_rsz = (len(rsrc) + 511) & ~511

struct.pack_into("<8sIIIIIIHHI", pe, sh + nsec * 40,
                 b".rsrc\0\0\0", len(rsrc), rsrc_rva, rsrc_rsz, len(pe), 0, 0, 0, 0, 0x40000040)
pe += rsrc + bytes(rsrc_rsz - len(rsrc))
struct.pack_into("<H", pe, pe_off + 6, nsec + 1)
init_data_sz, = struct.unpack_from("<I", pe, opt + 8)
struct.pack_into("<I", pe, opt + 8, init_data_sz + rsrc_rsz)
struct.pack_into("<I", pe, opt + 56, (rsrc_rva + len(rsrc) + 4095) & ~4095)
struct.pack_into("<II", pe, opt + 96 + 8 * 2, rsrc_rva, len(rsrc))
struct.pack_into("<I", pe, opt + 64, 0)
struct.pack_into("<I", pe, opt + 64, pe_checksum(bytes(pe), opt + 64))
fb_path.write_bytes(pe)

lines = [
    "/* Auto-generated from SM712FB.DLL by build-nt4.sh — DO NOT EDIT. */\n",
    f"static const uint8_t nt4_sm712fb_dll[{len(pe)}] = {{\n",
]
for off in range(0, len(pe), 16):
    chunk = ", ".join(f"0x{b:02x}" for b in pe[off:off+16])
    lines.append(f"    {chunk},\n")
lines.append("};\n")
hdr_path.write_text("".join(lines))

# 2. Machine-Code Gate across ALL 9 PE binaries (0 zero-words & 0 64-bit/unaligned ops in all functions!)
FORBIDDEN_OPS = {
    26: "ldl", 27: "ldr", 34: "lwl", 38: "lwr",
    42: "swl", 44: "sdl", 45: "sdr", 46: "swr",
    53: "ldc1", 55: "ld", 61: "sdc1", 63: "sd",
}
targets = [
    ("sm712",   "SM712.SYS",    True),
    ("sm712fb", "SM712FB.DLL",  True),
    ("rtl8139", "RTL8139.SYS",  True),
    ("ac",      "CS5536AC.SYS", True),
    ("acdll",   "CS5536AC.DLL", True),
    ("actest",  "ACTEST.EXE",   True),
    ("wavtest", "WAVTEST.EXE",  True),
    ("ylpower", "YLPOWER.SYS",  True),
    ("ylramd",  "YLRAMD.SYS",   True),
    ("ecctl",   "ECCTL.EXE",    True),
    ("usb8089",  "USB8089.SYS",  True),
    ("usbctl",   "USBCTL.EXE",   True),
    ("usbmon",   "USBMON.EXE",   True),
    ("rtl8187b", "RTL8187B.SYS", True),
    ("wifictl",  "WIFICTL.EXE",  True),
    ("ylsetup",  "YLSETUP.EXE",  True),
    ("ylpanel",  "YLPANEL.EXE",  True),
    ("desktext", "DESKTEXT.EXE", True),
    ("ylimehk",  "YLIMEHK.DLL",  True),
    ("ylshell",  "YLSHELL.DLL",  True),
    ("ylime",    "YLIME.EXE",    True),
]
for subdir, fname, strict_ops in targets:
    b = (out_dir / subdir / fname).read_bytes()
    fmap = json.loads((out_dir / subdir / "driver-map.json").read_text())["functions"]
    po, = struct.unpack_from("<I", b, 0x3c)
    os_sz, = struct.unpack_from("<H", b, po + 20)
    t_vsz, t_rva, t_rsz, t_roff = struct.unpack_from("<4I", b, po + 24 + os_sz + 8)
    assert t_rva == 0x1000
    zeros, bad_ops, bad_diag = [], [], []
    for fn_name, meta in fmap.items():
        prev_imm = {}
        for rva in range(meta["rva"], meta["rva"] + meta["size"], 4):
            w, = struct.unpack_from("<I", b, t_roff + (rva - t_rva))
            if w == 0:
                zeros.append((fn_name, hex(rva)))
            op = w >> 26
            rs = (w >> 21) & 31
            rt = (w >> 16) & 31
            imm = w & 0xffff
            if op in (9, 13) and rs == 0:  # addiu/ori $rt, $zero, imm
                prev_imm[rt] = imm
            elif (w & 0xffe0ffff) == 0x4080b000:  # mtc0 $rt, $22
                val = prev_imm.get(rt)
                if val is None or (val & 0x3) != 0x3:
                    bad_diag.append((fn_name, hex(rva), rt, val))
            elif op not in (0,) and rt != 0:
                prev_imm.pop(rt, None)
            if strict_ops and op in FORBIDDEN_OPS:
                bad_ops.append((fn_name, hex(rva), FORBIDDEN_OPS[op], hex(w)))
    if zeros:
        raise SystemExit(f"ERROR: 0x00000000 words in {fname}: {zeros[:8]}")
    if bad_ops:
        raise SystemExit(f"ERROR: 64-bit/unaligned opcodes in {fname}: {bad_ops[:8]}")
    if bad_diag:
        raise SystemExit(f"ERROR: CP0 $22 write missing RAS_DISABLE|BTB_CLEAR in {fname}: {bad_diag}")
    print(f"  [Gate] {fname:14s} ({len(b):5d} B, {len(fmap):2d} funcs): 0 zero-words, 0 64-bit/unaligned ops, CP0 $22 OK.")

# 3. Production Purity Gate (NT4-F04): ensure zero fault-injection strings/hooks exist in release PEs
setup_bin = (out_dir / "ylsetup" / "YLSETUP.EXE").read_bytes()
for tok in (b"fail:create", b"fail:write", b"fail:replace", b"fail:midrename", b"fail:rollback"):
    if tok in setup_bin:
        raise SystemExit(f"ERROR: Fault-injection token {tok!r} leaked into production YLSETUP.EXE")
usb_bin = (out_dir / "usb8089" / "USB8089.SYS").read_bytes()
# MIPS immediate 0x2438 (IOCTL_USB8089_MSC_INJECT low16) must not appear as ori/addiu in production USB8089.SYS
usb_fmap = json.loads((out_dir / "usb8089" / "driver-map.json").read_text())["functions"]
u_po, = struct.unpack_from("<I", usb_bin, 0x3c)
u_os, = struct.unpack_from("<H", usb_bin, u_po + 20)
_, u_trva, _, u_troff = struct.unpack_from("<4I", usb_bin, u_po + 24 + u_os + 8)
for rva in range(usb_fmap["usb_ctrl_ioctl"]["rva"], usb_fmap["usb_ctrl_ioctl"]["rva"] + usb_fmap["usb_ctrl_ioctl"]["size"], 4):
    w, = struct.unpack_from("<I", usb_bin, u_troff + (rva - u_trva))
    if (w & 0xffff) == 0x2438 and (w >> 26) in (9, 13):
        raise SystemExit(f"ERROR: IOCTL_USB8089_MSC_INJECT (0x80002438) leaked into production USB8089.SYS at {hex(rva)}")
print("  [Gate] Production Purity (NT4-F04): 0 fault-injection hooks/tokens in release binaries.")
PY

    echo "[2/3] Building NT4-8089B.ELF..."
    make -C "$work/arc" -f Makefile.nt4 clean all

    python3 - "$work/arc/build-nt4/nt4-8089b-debug.elf" <<'PY'
import struct, sys
path = sys.argv[1]
with open(path, "rb") as f:
    elf = f.read()
e_shoff, = struct.unpack_from("<I", elf, 32)
e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 46)
shstr_off, = struct.unpack_from("<I", elf, e_shoff + e_shstrndx * e_shentsize + 16)
bad = []
bad_diag = []
for i in range(e_shnum):
    off = e_shoff + i * e_shentsize
    sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size = struct.unpack_from("<IIIIII", elf, off)
    name = elf[shstr_off + sh_name:elf.index(b"\0", shstr_off + sh_name)].decode()
    if (sh_flags & 4) and sh_type == 1:
        words = [struct.unpack_from("<I", elf, sh_offset + j)[0] for j in range(0, sh_size, 4)]
        zeros = [sh_addr + idx * 4 for idx, w in enumerate(words) if w == 0]
        if zeros:
            bad.append((name, len(zeros), hex(zeros[0])))
        prev_imm = {}
        for idx, w in enumerate(words):
            op = w >> 26
            rs = (w >> 21) & 31
            rt = (w >> 16) & 31
            imm = w & 0xffff
            if op in (9, 13) and rs == 0:
                prev_imm[rt] = imm
            elif (w & 0xffe0ffff) == 0x4080b000:
                val = prev_imm.get(rt)
                if val is None or (val & 0x3) != 0x3:
                    bad_diag.append((name, hex(sh_addr + idx * 4), rt, val))
if bad:
    raise SystemExit(f"ERROR: 0x00000000 NOP/word found in executable ELF sections: {bad}")
if bad_diag:
    raise SystemExit(f"ERROR: CP0 $22 write missing RAS_DISABLE|BTB_CLEAR in ELF: {bad_diag}")
print("  [Gate] Zero 0x00000000 words & all CP0 $22 writes preserve RAS_DISABLE|BTB_CLEAR across ELF.")
PY

    echo "[3/3] Staging dist artifacts..."
    mkdir -p "$work/dist-nt4"
    cp "$work/arc/build-nt4/nt4-8089b.elf"       "$work/dist-nt4/NT4-8089B.ELF"
    cp "$work/arc/build-nt4/nt4-8089b-debug.elf" "$work/dist-nt4/nt4-8089b-debug.elf"
    cp "$work/arc/nt4-sm712fb-generated.h"       "$work/dist-nt4/nt4-sm712fb-generated.h"
    cp "$out/sm712/SM712.SYS"                    "$work/dist-nt4/SM712.SYS"
    cp "$out/sm712fb/SM712FB.DLL"                "$work/dist-nt4/SM712FB.DLL"
    cp "$out/rtl8139/RTL8139.SYS"                "$work/dist-nt4/RTL8139.SYS"
    cp "$out/ac/CS5536AC.SYS"                    "$work/dist-nt4/CS5536AC.SYS"
    cp "$out/acdll/CS5536AC.DLL"                 "$work/dist-nt4/CS5536AC.DLL"
    cp "$out/actest/ACTEST.EXE"                  "$work/dist-nt4/ACTEST.EXE"
    cp "$out/wavtest/WAVTEST.EXE"                "$work/dist-nt4/WAVTEST.EXE"
    cp "$out/ylpower/YLPOWER.SYS"                "$work/dist-nt4/YLPOWER.SYS"
    cp "$out/ylramd/YLRAMD.SYS"                  "$work/dist-nt4/YLRAMD.SYS"
    cp "$out/ecctl/ECCTL.EXE"                    "$work/dist-nt4/ECCTL.EXE"
    cp "$out/usb8089/USB8089.SYS"                "$work/dist-nt4/USB8089.SYS"
    cp "$out/usbctl/USBCTL.EXE"                  "$work/dist-nt4/USBCTL.EXE"
    cp "$out/usbmon/USBMON.EXE"                  "$work/dist-nt4/USBMON.EXE"
    cp "$out/rtl8187b/RTL8187B.SYS"              "$work/dist-nt4/RTL8187B.SYS"
    cp "$out/wifictl/WIFICTL.EXE"                "$work/dist-nt4/WIFICTL.EXE"
    cp "$out/ylsetup/YLSETUP.EXE"                "$work/dist-nt4/YLSETUP_RAW.EXE"
    cp "$out/ylpanel/YLPANEL.EXE"                "$work/dist-nt4/YLPANEL.EXE"
    cp "$out/desktext/DESKTEXT.EXE"              "$work/dist-nt4/DESKTEXT.EXE"
    cp "$out/ylimehk/YLIMEHK.DLL"                "$work/dist-nt4/YLIMEHK.DLL"
    cp "$out/ylshell/YLSHELL.DLL"                "$work/dist-nt4/YLSHELL.DLL"
    cp "$out/ylime/YLIME.EXE"                    "$work/dist-nt4/YLIME.EXE"
}

if [[ "${1:-}" == "--inner" ]]; then
    build_inner "$2"
    exit 0
fi

DIST_TMP="$(mktemp -d /tmp/nt4-8089b-dist.XXXXXX)"
trap 'rm -rf "$DIST_TMP"' EXIT

if command -v mipsel-linux-gnu-gcc >/dev/null 2>&1; then
    build_inner "$SRC_DIR"
    cp "$SRC_DIR/dist-nt4/"* "$DIST_TMP/"
    rm -rf "$SRC_DIR/build-pe-nt4" "$SRC_DIR/dist-nt4" "$SRC_DIR/arc/build-nt4"
else
    echo "Using Lima VM ($SSH_HOST) for MIPS cross-compilation..."
    COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$SRC_DIR" \
        build-nt4.sh arc probe \
        tools/nt4/nt4_sm712fb.c tools/nt4/sm712fb_spec.json tools/nt4/win32k_ref.dll \
        tools/nt4/nt4_ec_lock.h tools/nt4/nt4_ylpower.c tools/nt4/nt4_ylramd.c \
        tools/nt4/nt4_cs5536ac.c tools/nt4/nt4_cs5536ac_dll.c tools/nt4/usb8089 tools/nt4/wifi \
        tools/nt4/gui tools/nt4/ime tools/nt4/pack_nt4_ylsetup.py \
        tools/nt4/nt4_wavtest.c tools/nt4/refs tools/nt4/specs nt-toolchain | \
    ssh -F "$SSH_CFG" "$SSH_HOST" '
        set -euo pipefail
        export TMPDIR=/dev/shm
        rm -rf /dev/shm/nt4-8089b-build && mkdir -p /dev/shm/nt4-8089b-build
        tar -xf - -C /dev/shm/nt4-8089b-build
        bash /dev/shm/nt4-8089b-build/build-nt4.sh --inner /dev/shm/nt4-8089b-build >&2
        tar -cf - -C /dev/shm/nt4-8089b-build/dist-nt4 .
        rm -rf /dev/shm/nt4-8089b-build
    ' | tar -xf - -C "$DIST_TMP"
    cp "$DIST_TMP/nt4-sm712fb-generated.h" "$SRC_DIR/arc/nt4-sm712fb-generated.h"
fi

mkdir -p "$REL"
rm -rf "$REPO_ROOT/release/nt4/nt4-8089b-debug.elf" \
       "$REPO_ROOT/release/nt4/DESKTEXT.EXE" \
       "$REL/NT4-8089B.ELF" "$REL/YLPANEL.EXE" \
       "$REL/INST_D1.BAT" "$REL/INST_D2.BAT" "$REL/INST_D3.BAT" \
       "$REL/DISPLAY" "$REL/RTL8139" "$REL/AUDIO" "$REL/POWER" "$REL/USB" "$REL/WIFI"

cp "$DIST_TMP/NT4-8089B.ELF"          "$REL/NT48089B.ELF"
cp "$SRC_DIR/assets/pkg/boot.cfg"      "$REL/boot.cfg"
cp "$SRC_DIR/assets/pkg/README.txt"    "$REL/README.txt"
cp "$SRC_DIR/nt-toolchain/ref/hal.dll" "$REL/HAL8089B.DLL"
cp "$DIST_TMP/SM712.SYS"              "$REL/SM712.SYS"
cp "$DIST_TMP/SM712FB.DLL"            "$REL/SM712FB.DLL"
cp "$DIST_TMP/DESKTEXT.EXE"           "$REL/DESKTEXT.EXE"
cp "$DIST_TMP/USB8089.SYS"            "$SRC_DIR/tools/nt4/refs/usb8089_ref.sys"

python3 - "$SRC_DIR/tools/nt4/inf" "$DIST_TMP" <<'PY'
import re, sys
from pathlib import Path
inf_dir = Path(sys.argv[1])
dist = Path(sys.argv[2])
sys_sz = (dist / "RTL8187B.SYS").stat().st_size
ctl_sz = (dist / "WIFICTL.EXE").stat().st_size
txt = (inf_dir / "OEMNADWL.INF").read_text("ascii")
txt = re.sub(r"1,RTL8187B\.SYS\s*,\s*SIZE=\d+", f"1,RTL8187B.SYS , SIZE={sys_sz}", txt)
txt = re.sub(r"1,WIFICTL\.EXE\s*,\s*SIZE=\d+", f"1,WIFICTL.EXE , SIZE={ctl_sz}", txt)
lines = [ln.rstrip("\r") for ln in txt.splitlines()]
while lines and lines[-1] == "":
    lines.pop()
raw = ("\r\n".join(lines) + "\r\n\r\n").encode("ascii")
(inf_dir / "OEMNADWL.INF").write_bytes(raw)
(dist / "OEMNADWL.INF").write_bytes(raw)
(dist / "OEMSETUP.INF").write_bytes(raw)
PY

ZH_DIR="$SRC_DIR/assets/zh-display"
INF_DIR="$SRC_DIR/tools/nt4/inf"
python3 "$SRC_DIR/tools/nt4/gate_nt4_regressions.py"
python3 "$SRC_DIR/tools/nt4/make_simsun_dlg.py" --base "$ZH_DIR/SIMSUN.TTF" --out "$DIST_TMP/SIMSUNDLG.TTF"
python3 "$SRC_DIR/tools/nt4/pack_nt4_ylsetup.py" pack \
    --exe "$DIST_TMP/YLSETUP_RAW.EXE" \
    --out "$REL/YLSETUP.EXE" \
    --add "SM712.SYS=$DIST_TMP/SM712.SYS" \
    --add "SM712FB.DLL=$DIST_TMP/SM712FB.DLL" \
    --add "CS5536AC.SYS=$DIST_TMP/CS5536AC.SYS" \
    --add "CS5536AC.DLL=$DIST_TMP/CS5536AC.DLL" \
    --add "ACTEST.EXE=$DIST_TMP/ACTEST.EXE" \
    --add "WAVTEST.EXE=$DIST_TMP/WAVTEST.EXE" \
    --add "YLPOWER.SYS=$DIST_TMP/YLPOWER.SYS" \
    --add "YLRAMD.SYS=$DIST_TMP/YLRAMD.SYS" \
    --add "ECCTL.EXE=$DIST_TMP/ECCTL.EXE" \
    --add "USB8089.SYS=$DIST_TMP/USB8089.SYS" \
    --add "USBCTL.EXE=$DIST_TMP/USBCTL.EXE" \
    --add "USBMON.EXE=$DIST_TMP/USBMON.EXE" \
    --add "RTL8139.SYS=$DIST_TMP/RTL8139.SYS" \
    --add "OEMNADRL.INF=$INF_DIR/OEMNADRL.INF" \
    --add "RTL8187B.SYS=$DIST_TMP/RTL8187B.SYS" \
    --add "OEMNADWL.INF=$DIST_TMP/OEMNADWL.INF" \
    --add "OEMSETUP.INF=$DIST_TMP/OEMSETUP.INF" \
    --add "WIFICTL.EXE=$DIST_TMP/WIFICTL.EXE" \
    --add "YLPANEL.EXE=$DIST_TMP/YLPANEL.EXE" \
    --add "SIMSUN.TTF=$ZH_DIR/SIMSUN.TTF" \
    --add "NSIMSUN.TTF@SIMSUN.TTF=$ZH_DIR/NSIMSUN.TTF" \
    --add "SIMSUNDLG.TTF@SIMSUN.TTF=$DIST_TMP/SIMSUNDLG.TTF" \
    --add "C_936.NLS=$ZH_DIR/C_936.NLS" \
    --add "C_10008.NLS=$ZH_DIR/C_10008.NLS" \
    --add "PRC.NLS=$ZH_DIR/PRC.NLS" \
    --add "PRCP.NLS=$ZH_DIR/PRCP.NLS" \
    --add "YLIME.EXE=$DIST_TMP/YLIME.EXE" \
    --add "YLIMEHK.DLL=$DIST_TMP/YLIMEHK.DLL" \
    --add "YLSHELL.DLL=$DIST_TMP/YLSHELL.DLL"

(
    cd "$REL"
    shasum -a 256 \
        NT48089B.ELF boot.cfg HAL8089B.DLL SM712.SYS SM712FB.DLL \
        YLSETUP.EXE DESKTEXT.EXE README.txt > SHA256SUMS
)
find "$REL" -name ".DS_Store" -delete
(
    cd "$REPO_ROOT/release/nt4"
    rm -f Yeeloong8089B-NT4.zip
    COPYFILE_DISABLE=1 zip -qr Yeeloong8089B-NT4.zip Yeeloong8089B-NT4 -x "*.DS_Store"
)

echo "Built successfully:"
cat "$REL/SHA256SUMS"
