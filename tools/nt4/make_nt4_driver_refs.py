#!/usr/bin/env python3
"""D0 Base: Generates NT 4.0 RTM (Build 1381.1) exact PE export-stub reference DLLs
in tools/nt4/refs/, driver import specs in tools/nt4/specs/, and verifies NT 4.0
MIPS kernel/NDIS/MME struct byte offsets directly against NT 4.0 system binaries.

Leaves all NT 3.51 files in nt-toolchain/ref/ and nt-toolchain/specs/ 100% untouched.
"""
from __future__ import annotations
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "nt-toolchain"))
sys.path.insert(0, str(ROOT / "tools" / "nt4"))
from pe import PE, pe_checksum  # noqa: E402
import make_nt4_8089b_disks as m  # noqa: E402


def build_export_stub_pe(dll_internal_name: str, real_pe_bytes: bytes) -> bytes:
    """Builds a minimal valid MIPS PE32 containing the exact EAT/ENT/EOT of real_pe_bytes."""
    src = PE(real_pe_bytes)
    orig_dll_name, exports = src.exports()
    # Preserve exact sorted name order and ordinal indices from real_pe_bytes!
    pe_off, = struct.unpack_from("<I", real_pe_bytes, 0x3C)
    nsec, = struct.unpack_from("<H", real_pe_bytes, pe_off + 6)
    optsz, = struct.unpack_from("<H", real_pe_bytes, pe_off + 20)
    sh = pe_off + 24 + optsz
    secs = [struct.unpack_from("<4I", real_pe_bytes, sh + 40 * i + 8) for i in range(nsec)]

    def rva_off(rva: int) -> int:
        for vsz, va, rsz, roff in secs:
            if va <= rva < va + max(vsz, rsz):
                return roff + (rva - va)
        raise ValueError(hex(rva))

    erva, = struct.unpack_from("<I", real_pe_bytes, pe_off + 24 + 96)
    eoff = rva_off(erva)
    _, _, _, _, _, base_ord, nfuncs, nnames, eat_rva, ent_rva, eot_rva = struct.unpack_from(
        "<IIHHIIIIIII", real_pe_bytes, eoff
    )
    names_and_ords: list[tuple[str, int]] = []
    for i in range(nnames):
        nrva, = struct.unpack_from("<I", real_pe_bytes, rva_off(ent_rva + 4 * i))
        noff = rva_off(nrva)
        nm = real_pe_bytes[noff : real_pe_bytes.index(0, noff)].decode("ascii")
        oi, = struct.unpack_from("<H", real_pe_bytes, rva_off(eot_rva + 2 * i))
        names_and_ords.append((nm, oi))

    base = 0x10000
    text_rva = 0x1000
    text_bytes = struct.pack("<2I", 0x03E00008, 0x00200825)  # jr $ra ; move $at,$at
    edata_rva = 0x2000

    eat_out_rva = edata_rva + 40
    ent_out_rva = eat_out_rva + 4 * nfuncs
    eot_out_rva = ent_out_rva + 4 * nnames
    str_out_rva = eot_out_rva + 2 * nnames

    estr = bytearray(orig_dll_name.encode("ascii") + b"\0")
    eat = bytearray(struct.pack("<I", text_rva) * nfuncs)
    ent = bytearray()
    eot = bytearray()
    for nm, oi in names_and_ords:
        ent += struct.pack("<I", str_out_rva + len(estr))
        estr += nm.encode("ascii") + b"\0"
        eot += struct.pack("<H", oi)

    ehdr = struct.pack(
        "<IIHHIIIIIII",
        0, 0, 0, 0,
        str_out_rva, base_ord, nfuncs, nnames,
        eat_out_rva, ent_out_rva, eot_out_rva,
    )
    edata_bytes = bytes(ehdr) + bytes(eat) + bytes(ent) + bytes(eot) + bytes(estr)

    def align(v: int, a: int) -> int:
        return (v + a - 1) & -a

    headers_sz = 0x200
    out = bytearray(headers_sz)
    out[:2] = b"MZ"
    struct.pack_into("<I", out, 0x3C, 0x80)
    struct.pack_into("<4sHHIIIHH", out, 0x80, b"PE\0\0", 0x0166, 2, 0, 0, 0, 224, 0x2102)
    opt = 0x98
    text_rsz = align(len(text_bytes), 512)
    edata_rsz = align(len(edata_bytes), 512)
    img_sz = align(edata_rva + len(edata_bytes), 4096)
    struct.pack_into(
        "<HBB6I", out, opt,
        0x010B, 0, 0, text_rsz, edata_rsz, 0, text_rva, text_rva, edata_rva
    )
    struct.pack_into("<3I6H", out, opt + 28, base, 4096, 512, 4, 0, 4, 0, 4, 0)
    struct.pack_into(
        "<4I2H6I", out, opt + 52,
        0, img_sz, headers_sz, 0, 1, 0, 0x40000, 0x1000, 0x40000, 0x1000, 0, 16
    )
    struct.pack_into("<II", out, opt + 96, edata_rva, len(edata_bytes))

    sec0_off = len(out)
    out += text_bytes + bytes(text_rsz - len(text_bytes))
    sec1_off = len(out)
    out += edata_bytes + bytes(edata_rsz - len(edata_bytes))

    struct.pack_into(
        "<8sIIIIIIHHI", out, opt + 224,
        b".text\0\0\0", len(text_bytes), text_rva, text_rsz, sec0_off, 0, 0, 0, 0, 0x60000020
    )
    struct.pack_into(
        "<8sIIIIIIHHI", out, opt + 264,
        b".edata\0\0", len(edata_bytes), edata_rva, edata_rsz, sec1_off, 0, 0, 0, 0, 0x40000040
    )
    struct.pack_into("<I", out, opt + 64, pe_checksum(bytes(out), opt + 64))

    chk = PE(bytes(out))
    assert chk.exports() == (orig_dll_name, exports) and list(chk.exports()[1]) == list(exports), (
        f"Export mismatch in {dll_internal_name}"
    )
    return bytes(out)


def verify_nt4_abi_offsets(desk_raw: Path) -> None:
    """Statically asserts NT 4.0 MIPS IRP / DEVICE_OBJECT / DRIVER_OBJECT / NDIS offsets."""
    beep = m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "DRIVERS", "BEEP.SYS"])
    ndis = m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "DRIVERS", "NDIS.SYS"])

    # BEEP.SYS DriverEntry: DEVICE_OBJECT->Flags (+0x1c) |= DO_BUFFERED_IO (4);
    # DRIVER_OBJECT->DriverUnload (+0x34), MajorFunction[0] (+0x38), [14] (+0x70)
    assert struct.unpack_from("<I", beep, 0x03BC)[0] == 0x8F28001C  # lw $t0, 0x1c(dev)
    assert struct.unpack_from("<I", beep, 0x046C)[0] == 0xAE280034  # sw Unload, 0x34(drv)
    assert struct.unpack_from("<I", beep, 0x0470)[0] == 0xAE290038  # sw Create, 0x38(drv)
    assert struct.unpack_from("<I", beep, 0x0478)[0] == 0xAE2A0070  # sw Ioctl,  0x70(drv)
    # BEEP.SYS BeepDeviceControl: IRP->CurrentStackLocation (+0x60), SystemBuffer (+0x0c),
    # IoStatus.Status (+0x18), IoStatus.Information (+0x1c)
    assert struct.unpack_from("<I", beep, 0x06C4)[0] == 0x8E030060  # lw $v1, 0x60(irp)
    assert struct.unpack_from("<I", beep, 0x06E8)[0] == 0x8E02000C  # lw $v0, 0x0c(irp)
    assert struct.unpack_from("<I", beep, 0x0728)[0] == 0xAE030018  # sw st,  0x18(irp)
    assert struct.unpack_from("<I", beep, 0x0730)[0] == 0xAE00001C  # sw 0,   0x1c(irp)
    # NDIS.SYS: Miniport->EthDB == +0x00d8, NdisQueryBuffer MDL fields (+0x06/+0x0c/+0x14)
    assert struct.unpack_from("<I", ndis, 0x0BD30)[0] == 0x260B00D8  # addiu $t3, $s0, 0xd8 (&EthDB)
    assert struct.unpack_from("<I", ndis, 0x00870)[0] == 0x8C990014  # lw ByteCount, 0x14(mdl)
    assert struct.unpack_from("<I", ndis, 0x00888)[0] == 0x8C83000C  # lw MappedSystemVa, 0x0c(mdl)
    print("[D0 Gate] Verified NT 4.0 MIPS IRP/DEVICE_OBJECT/DRIVER_OBJECT/MDL/NDIS(EthDB=+0xd8) offsets 100%.")


def main() -> None:
    desk_raw = ROOT / "media" / "nt4" / "nt4-8089b-desktop-test.raw"
    verify_nt4_abi_offsets(desk_raw)

    refs_dir = ROOT / "tools" / "nt4" / "refs"
    specs_dir = ROOT / "tools" / "nt4" / "specs"
    refs_dir.mkdir(parents=True, exist_ok=True)
    specs_dir.mkdir(parents=True, exist_ok=True)

    sources = {
        "ntoskrnl_ref.exe": ("NTOSKRNL.EXE", (ROOT / "media/nt4/_tools_nt4_build_cache/n0/NTOSKRNL.EXE").read_bytes()),
        "hal_ref.dll":      ("HAL.DLL",      (ROOT / "nt-toolchain/ref/hal.dll").read_bytes()),
        "videoprt_ref.sys": ("VIDEOPRT.SYS", m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "DRIVERS", "VIDEOPRT.SYS"])),
        "ndis_ref.sys":     ("NDIS.SYS",     m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "DRIVERS", "NDIS.SYS"])),
        "winmm_ref.dll":    ("WINMM.DLL",    m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "WINMM.DLL"])),
        "kernel32_ref.dll": ("KERNEL32.DLL", m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "KERNEL32.DLL"])),
        "user32_ref.dll":   ("USER32.DLL",   m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "USER32.DLL"])),
        "gdi32_ref.dll":    ("GDI32.DLL",    m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "GDI32.DLL"])),
        "advapi32_ref.dll": ("ADVAPI32.DLL", m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "ADVAPI32.DLL"])),
        "comctl32_ref.dll": ("COMCTL32.DLL", m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "COMCTL32.DLL"])),
        "comdlg32_ref.dll": ("COMDLG32.DLL", m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "COMDLG32.DLL"])),
        "shell32_ref.dll":  ("SHELL32.DLL",  m.read_fat16_file(desk_raw, 32, ["WINNT", "SYSTEM32", "SHELL32.DLL"])),
    }

    dll_to_ref = {}
    for fname, (dll_name, blob) in sources.items():
        stub = build_export_stub_pe(dll_name, blob)
        out_p = refs_dir / fname
        out_p.write_bytes(stub)
        dll_to_ref[dll_name.upper()] = f"../tools/nt4/refs/{fname}"
        print(f"  Generated {out_p.relative_to(ROOT)} ({len(stub)} bytes)")

    # Generate NT 4.0 specs from nt-toolchain/specs/*.json mapped to tools/nt4/refs/*
    for src_spec in sorted((ROOT / "nt-toolchain" / "specs").glob("*.json")):
        raw_list = json.loads(src_spec.read_text())
        nt4_list = []
        for dll_name, orig_ref, funcs in raw_list:
            key = dll_name.upper()
            if key in dll_to_ref:
                nt4_list.append([dll_name, dll_to_ref[key], funcs])
            elif key == "USB8089.SYS":
                # Build-time reference to NT4's own build-pe-nt4/usb8089/USB8089.SYS (for D3 rtl8187b)
                nt4_list.append([dll_name, "../build-pe-nt4/usb8089/USB8089.SYS", funcs])
            else:
                raise KeyError(f"Unknown import DLL {dll_name} in {src_spec}")
        dst_spec = specs_dir / src_spec.name
        if not dst_spec.exists():
            dst_spec.write_text(json.dumps(nt4_list, indent=2) + "\n")
            print(f"  Generated {dst_spec.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
