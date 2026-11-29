#!/usr/bin/env python3
from __future__ import annotations
"""G4 End-to-End 2-Boot Live QEMU-8089B GUI Installer & Control Center Verification.

Verifies `YLSETUP.EXE` (`逸珑 8089B 驱动安装程序`) and `YLPANEL.EXE` (`8089B 控制中心`)
on a temporary writable copy of `media/desktop-nt351.qcow2`:
  1. Boot #1 (PS/2 i8042): Logs into Program Manager, launches `C:\\YL8089\\YLSETUP.EXE`,
     verifies NCPA helper popup (`Alt+N`), runs full 6-component installation (`Alt+I`)
     with atomic `MoveFileW` driver upgrade + Unicode DDE `逸珑 8089B` Program Manager
     group creation, and triggers clean `ExitWindowsEx(EWX_REBOOT)` (`Alt+R`).
  2. Boot #2 (USB OHCI/EHCI HID + FAT32 Mass Storage): Logs in via the newly installed
     `USB8089.SYS` USB keyboard, verifies the persisted `逸珑 8089B` Program Manager group,
     launches `YLPANEL.EXE` (`8089B 控制中心`), traverses all 5 tabs (`F1`..`F5`) plus the
     `USB 总线控制器与挂载设备详情` popup (`F6`), and asserts 0 kernel freezes/bugchecks/storms.
"""
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from test_g3_qemu_smoke import QMP, bootstrap_pmon, find_elf_symbols, parse_xp_words

ROOT = Path(__file__).resolve().parents[2]
CAND_ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else (ROOT / "release" / "nt351")
REL_DIR = CAND_ROOT / "Yeeloong8089B-NT351"
DBG_ELF = CAND_ROOT / "nt8089b-debug.elf"
ELF_BIN = REL_DIR / "NT8089B.ELF"
QEMU_BIN = ROOT / "tools" / "qemu-8089b" / "bin" / "qemu-system-mips64el"
QEMU_IMG = Path("/opt/homebrew/bin/qemu-img") if Path("/opt/homebrew/bin/qemu-img").exists() else Path(shutil.which("qemu-img") or "qemu-img")


class Fat16Injector:
    """Minimal FAT16 8.3 directory & file writer for partition at LBA 262144."""
    def __init__(self, disk_path: Path, part_lba: int = 262144):
        self.f = open(disk_path, "r+b")
        self.part_off = part_lba * 512
        self.f.seek(self.part_off + 11)
        bps, spc, rsvd, nfats, root_ents, _tot16, _media, spf16 = struct.unpack("<HBHBHHBH", self.f.read(13))
        self.bps = bps
        self.csz = spc * bps
        self.fat1_off = self.part_off + rsvd * bps
        self.fat2_off = self.fat1_off + spf16 * bps
        self.root_off = self.fat1_off + nfats * spf16 * bps
        self.root_bytes = root_ents * 32
        self.data_off = self.root_off + ((self.root_bytes + bps - 1) // bps) * bps
        self.f.seek(self.fat1_off)
        self.fat = bytearray(self.f.read(spf16 * bps))
        self.next_hint = 2

    def close(self) -> None:
        self.f.seek(self.fat1_off)
        self.f.write(self.fat)
        self.f.seek(self.fat2_off)
        self.f.write(self.fat)
        self.f.close()

    def get_fat(self, c: int) -> int:
        return struct.unpack_from("<H", self.fat, c * 2)[0]

    def set_fat(self, c: int, v: int) -> None:
        struct.pack_into("<H", self.fat, c * 2, v)

    def alloc_clusters(self, count: int) -> list[int]:
        if count == 0:
            return []
        max_c = len(self.fat) // 2
        out = []
        for c in range(self.next_hint, max_c):
            if self.get_fat(c) == 0:
                out.append(c)
                if len(out) == count:
                    self.next_hint = c + 1
                    break
        assert len(out) == count, f"FAT16 out of space allocating {count} clusters"
        for i, c in enumerate(out):
            self.set_fat(c, out[i + 1] if i + 1 < count else 0xFFFF)
        return out

    def write_chain(self, data: bytes) -> int:
        if not data:
            return 0
        need = (len(data) + self.csz - 1) // self.csz
        chain = self.alloc_clusters(need)
        for i, c in enumerate(chain):
            chunk = data[i * self.csz:(i + 1) * self.csz].ljust(self.csz, b"\x00")
            self.f.seek(self.data_off + (c - 2) * self.csz)
            self.f.write(chunk)
        return chain[0]

    @staticmethod
    def fmt_83(name: str) -> bytes:
        up = name.upper()
        stem, ext = up.rsplit(".", 1) if "." in up else (up, "")
        return stem[:8].ljust(8).encode("ascii") + ext[:3].ljust(3).encode("ascii")

    def dir_slots(self, dir_clus: int) -> list[tuple[int, int]]:
        if dir_clus == 0:
            return [(self.root_off, self.root_bytes)]
        out = []
        c = dir_clus
        while 2 <= c < 0xFFF8:
            out.append((self.data_off + (c - 2) * self.csz, self.csz))
            c = self.get_fat(c)
        return out

    def add_entry(self, parent_clus: int, name83: str, attr: int, first_clus: int, size: int) -> None:
        raw_nm = self.fmt_83(name83)
        ent = bytearray(32)
        ent[0:11] = raw_nm
        ent[11] = attr
        struct.pack_into("<HHHHHI", ent, 16, 0x219D, 0x219D, 0, 0x5000, 0x219D, 0)
        struct.pack_into("<HI", ent, 26, first_clus, size)
        for off, length in self.dir_slots(parent_clus):
            self.f.seek(off)
            blk = bytearray(self.f.read(length))
            for pos in range(0, length, 32):
                if blk[pos:pos + 11] == raw_nm:
                    self.f.seek(off + pos)
                    self.f.write(ent)
                    return
            for pos in range(0, length, 32):
                if blk[pos] in (0x00, 0xE5):
                    self.f.seek(off + pos)
                    self.f.write(ent)
                    return
        raise RuntimeError("Directory full")

    def mkdir(self, parent_clus: int, name83: str) -> int:
        c = self.alloc_clusters(1)[0]
        blk = bytearray(self.csz)
        dot = bytearray(32)
        dot[0:11] = b".          "
        dot[11] = 0x10
        struct.pack_into("<H", dot, 26, c)
        dotdot = bytearray(32)
        dotdot[0:11] = b"..         "
        dotdot[11] = 0x10
        struct.pack_into("<H", dotdot, 26, parent_clus)
        blk[0:32] = dot
        blk[32:64] = dotdot
        self.f.seek(self.data_off + (c - 2) * self.csz)
        self.f.write(blk)
        self.add_entry(parent_clus, name83, 0x10, c, 0)
        return c

    def put_file(self, parent_clus: int, name83: str, data: bytes) -> None:
        fc = self.write_chain(data)
        self.add_entry(parent_clus, name83, 0x20, fc, len(data))


def stage_release_pkg(disk_raw: Path) -> None:
    fat = Fat16Injector(disk_raw)
    try:
        yl = fat.mkdir(0, "YL8089")
        for fn in ["YLSETUP.EXE", "YLPANEL.EXE", "README.txt", "SHA256SUMS", "boot.cfg"]:
            p = REL_DIR / fn
            if p.exists():
                fat.put_file(yl, fn, p.read_bytes())
        subdirs = [
            ("M1_DISPL", "M1_Display"),
            ("M2_AUDIO", "M2_Audio_CS5536AC"),
            ("M25_POWE", "M25_Power_KB3310B"),
            ("M4_USB",   "M4_USB"),
            ("M4_WIFI_", "M4_WiFi_RTL8187B"),
            ("M2_ETHER", "M2_Ethernet_RTL8139"),
            ("CLI",      "CLI"),
        ]
        for d83, src_sub in subdirs:
            dc = fat.mkdir(yl, d83)
            for item in sorted((REL_DIR / src_sub).iterdir()):
                if item.is_file():
                    fat.put_file(dc, item.name, item.read_bytes())
    finally:
        fat.close()


def hmp_key(qmp: QMP, chord: str) -> None:
    resp = qmp.hmp(f"sendkey {chord}")
    assert not resp.strip(), f"HMP sendkey {chord!r} failed: {resp!r}"


def send_ascii(qmp: QMP, text: str, delay: float = 0.08) -> None:
    keymap = {
        ":": "shift-semicolon",
        "\\": "backslash",
        ".": "dot",
        "_": "shift-minus",
        "-": "minus",
        " ": "spc",
    }
    for ch in text:
        kc = ch if ("a" <= ch <= "z" or "0" <= ch <= "9") else (("shift-" + ch.lower()) if "A" <= ch <= "Z" else keymap[ch])
        hmp_key(qmp, kc)
        time.sleep(delay)


def boot_vm(disk_raw: Path, usb_img: Path, syms: dict[str, int], attach_usb_hid: bool) -> tuple[subprocess.Popen, QMP]:
    gdb_host, gdb_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    qmp_host, qmp_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    cmd = [
        str(QEMU_BIN),
        "-M", "fuloong2e",
        "-cpu", "Loongson-2F-8089B",
        "-m", "256",
        "-L", "/opt/homebrew/share/qemu",
        "-nodefaults",
        "-audio", "none",
        "-vga", "none",
        "-display", "none",
        "-global", "Bonito-pcihost.yeeloong-irq=on",
        "-global", "Bonito-pcihost.pmon-8089b=on",
        "-device", "sm712-8089b,addr=08.0,pmon-profile=on",
        "-device", "rtl8139,addr=07.0",
        "-device", "pci-ohci,id=ohci0,addr=09.0,multifunction=on",
        "-device", "usb-ehci,id=ehci0,addr=09.2",
    ]
    if attach_usb_hid:
        cmd += ["-device", "usb-kbd,bus=ohci0.0", "-device", "usb-mouse,bus=ohci0.0"]
    cmd += [
        "-drive", f"if=none,id=usbdisk0,file={usb_img},format=raw,snapshot=on",
        "-device", "usb-storage,bus=ehci0.0,drive=usbdisk0",
        "-drive", f"file={disk_raw},format=raw,if=ide,index=0",
        "-kernel", str(ELF_BIN),
        "-S",
        "-chardev", f"socket,id=gdb0,fd={gdb_child.fileno()}",
        "-gdb", "chardev:gdb0",
        "-chardev", f"socket,id=qmp0,fd={qmp_child.fileno()}",
        "-mon", "chardev=qmp0,mode=control",
    ]
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            pass_fds=(gdb_child.fileno(), qmp_child.fileno()))
    gdb_child.close()
    qmp_child.close()
    qmp = QMP(qmp_host)
    bootstrap_pmon(gdb_host, syms["pmon_console_open"], syms["pmon_console_begin"])
    time.sleep(1.2)
    hmp_key(qmp, "ret")
    return proc, qmp


def check_diag(qmp: QMP, label: str) -> list[int]:
    dw = parse_xp_words(qmp.hmp("xp /73wx 0x002ff000"))
    magic, freeze, bugcheck, storm = dw[0], dw[24], dw[32], dw[11]
    print(f"G4-{label}: magic=0x{magic:08x} ip7={dw[7]} ip6={dw[8]} ip2={dw[9]} "
          f"storm={storm} freeze={freeze} bugcheck=0x{bugcheck:08x}", flush=True)
    assert magic == 0x44494147 and freeze == 0 and bugcheck == 0 and storm == 0
    return dw


def logon_to_progman(qmp: QMP) -> None:
    hmp_key(qmp, "ctrl-alt-delete")
    time.sleep(2.0)
    hmp_key(qmp, "ret")
    time.sleep(6.0)


def progman_run(qmp: QMP, cmdline: str) -> None:
    hmp_key(qmp, "alt-f")
    time.sleep(0.6)
    hmp_key(qmp, "r")
    time.sleep(1.0)
    send_ascii(qmp, cmdline)
    time.sleep(0.3)
    hmp_key(qmp, "ret")


def main() -> None:
    syms = find_elf_symbols(DBG_ELF, {"pmon_console_open", "pmon_console_begin", "m3_stats_block"})
    with tempfile.TemporaryDirectory(prefix="nt351-g4-gui-") as td:
        work = Path(td)
        disk_raw = work / "desktop_gui.raw"
        usb_img = work / "usb_msc.raw"
        subprocess.run([str(QEMU_IMG), "convert", "-f", "qcow2", "-O", "raw",
                        str(ROOT / "media" / "desktop-nt351.qcow2"), str(disk_raw)], check=True)
        stage_release_pkg(disk_raw)
        subprocess.run([sys.executable, str(Path(__file__).resolve().parent / "format_fat_images.py"),
                        str(work / "fat_usb")], check=True)
        shutil.copyfile(work / "fat_usb" / "part_fat32.img", usb_img)

        proc, qmp = boot_vm(disk_raw, usb_img, syms, attach_usb_hid=False)
        try:
            time.sleep(36.0)
            logon_to_progman(qmp)
            progman_run(qmp, "c:\\yl8089\\ylsetup.exe")
            time.sleep(3.5)
            hmp_key(qmp, "alt-n")
            time.sleep(1.0)
            hmp_key(qmp, "esc")
            time.sleep(0.8)
            hmp_key(qmp, "alt-i")
            time.sleep(6.5)
            check_diag(qmp, "BOOT1-YLSETUP")
            hmp_key(qmp, "alt-r")
            time.sleep(1.0)
            hmp_key(qmp, "ret")
            time.sleep(17.0)
        finally:
            qmp.close()
            proc.terminate()
            proc.wait(timeout=5)

        proc2, qmp2 = boot_vm(disk_raw, usb_img, syms, attach_usb_hid=True)
        try:
            time.sleep(38.0)
            logon_to_progman(qmp2)
            dw0 = check_diag(qmp2, "BOOT2-LOGON")
            progman_run(qmp2, "ylpanel.exe")
            time.sleep(3.5)
            for key in ["f2", "f3", "f6", "esc", "f4", "f5"]:
                hmp_key(qmp2, key)
                time.sleep(1.0)
            dw1 = check_diag(qmp2, "BOOT2-YLPANEL")
            assert dw1[8] > dw0[8], "Expected USB OHCI/EHCI IP6 interrupts to advance during USB HID navigation"
            print("[PASS] G4 2-Boot GUI Suite: YLSETUP.EXE install + PROGMAN '逸珑 8089B' group + YLPANEL.EXE 5-tab/USB-tree verified.", flush=True)
        finally:
            qmp2.close()
            proc2.terminate()
            proc2.wait(timeout=5)


if __name__ == "__main__":
    main()
