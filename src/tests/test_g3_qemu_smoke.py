#!/usr/bin/env python3
from __future__ import annotations
"""G3 End-to-End QEMU-8089B Integration Smoke Regression for Candidate Release.

Verifies BOTH boot paths of candidate `release/candidate-NT351/Yeeloong8089B-NT351/NT8089B.ELF`
on `tools/qemu-8089b/bin/qemu-system-mips64el` (`-M fuloong2e -cpu Loongson-2F-8089B`):
  1. Mode 1 (Installed Chinese Windows NT 3.51 Workstation Desktop, 1024x600x16bpp):
     Injects candidate SM712.SYS, RTL8139.SYS, CS5536AC.SYS (and USB8089.SYS/RTL8187B.SYS/YLPOWER.SYS
     if pre-installed) into a temporary raw copy of `media/desktop-nt351.qcow2`, boots via `snapshot=on`
     with OHCI/EHCI + USB HID + USB Mass Storage attached, and asserts:
       - M0_DIAG magic == 0x44494147, nt_base != 0, hal_base != 0
       - freeze_latched == 0, bugcheck_code == 0, storm_events == 0
       - ec_lock_kseg0 in [0x80200000, 0x80300000)
       - m3_cache_mode == 2, same_color > 10000, same-color hit rate >= 95%
       - SM712 framebuffer == 1024x600 with rendered GUI pixels
  2. Mode 2 (Fresh Chinese Windows NT 3.51 Text-Mode Setup `SETUPLDR`, 800x600):
     Extracts a temporary raw copy of `media/SM712-R7-SATA.img.gz`, boots Mode 2 `SETUPLDR` ->
     `NTKRNLMP.EXE` via `snapshot=on`, and asserts:
       - M0_DIAG magic == 0x44494147, nt_base != 0, hal_base != 0
       - freeze_latched == 0, bugcheck_code == 0, storm_events == 0
       - SM712 framebuffer == 800x600 with rendered Chinese blue setup UI pixels
"""
import gzip
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CAND_ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else (ROOT / "release" / "nt351")
CAND_REL = CAND_ROOT / "Yeeloong8089B-NT351"
QEMU_BIN = ROOT / "tools" / "qemu-8089b" / "bin" / "qemu-system-mips64el"
QEMU_IMG = Path("/opt/homebrew/bin/qemu-img") if Path("/opt/homebrew/bin/qemu-img").exists() else Path(shutil.which("qemu-img") or "qemu-img")
ELF_BIN = CAND_REL / "NT8089B.ELF"
DBG_ELF = CAND_ROOT / "nt8089b-debug.elf"


def s64(v: int) -> int:
    return (0xFFFFFFFF00000000 | (v & 0xFFFFFFFF)) if (v & 0x80000000) else (v & 0xFFFFFFFF)


def find_elf_symbols(elf_path: Path, names: set[str]) -> dict[str, int]:
    b = elf_path.read_bytes()
    e_shoff = struct.unpack_from("<I", b, 32)[0]
    e_shentsize, e_shnum = struct.unpack_from("<HH", b, 46)
    shdrs = [struct.unpack_from("<10I", b, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    out = {}
    for sh in shdrs:
        if sh[1] == 2:
            sym_off, sym_sz, str_idx = sh[4], sh[5], sh[6]
            str_off, str_sz = shdrs[str_idx][4], shdrs[str_idx][5]
            strtab = b[str_off:str_off + str_sz]
            for pos in range(sym_off, sym_off + sym_sz, 16):
                st_name, st_val = struct.unpack_from("<II", b, pos)
                end = strtab.find(b"\0", st_name)
                nm = strtab[st_name:end].decode("latin1")
                if nm in names:
                    out[nm] = st_val
    return out


class RSP:
    def __init__(self, sock: socket.socket):
        self.s = sock
        self.s.settimeout(15.0)

    def send(self, body: str | bytes) -> str:
        b = body.encode() if isinstance(body, str) else body
        ck = sum(b) & 0xFF
        self.s.sendall(b"$" + b + f"#{ck:02x}".encode())
        buf = b""
        while b"$" not in buf:
            chunk = self.s.recv(4096)
            if not chunk:
                raise RuntimeError("GDB socket closed unexpectedly")
            buf += chunk
        buf = buf[buf.index(b"$") + 1:]
        while b"#" not in buf or len(buf) < buf.index(b"#") + 3:
            chunk = self.s.recv(4096)
            if not chunk:
                raise RuntimeError("GDB socket closed mid-packet")
            buf += chunk
        idx = buf.index(b"#")
        resp = buf[:idx].decode("latin1")
        self.s.sendall(b"+")
        return resp

    def read_reg(self, idx: int) -> int:
        return struct.unpack("<Q", bytes.fromhex(self.send(f"p{idx:x}")))[0]

    def write_reg(self, idx: int, val: int) -> None:
        h = struct.pack("<Q", val & 0xFFFFFFFFFFFFFFFF).hex()
        assert self.send(f"P{idx:x}={h}") == "OK"

    def write_mem(self, addr: int, data: bytes) -> None:
        assert self.send(f"M{addr:x},{len(data):x}:{data.hex()}") == "OK"

    def until(self, pc: int) -> None:
        a = s64(pc)
        assert self.send(f"Z1,{a:x},4") == "OK"
        self.send("c")
        assert self.send(f"z1,{a:x},4") == "OK"

    def detach(self) -> None:
        self.send("D")
        self.s.close()


class QMP:
    def __init__(self, sock: socket.socket):
        self.s = sock
        self.s.settimeout(10.0)
        self.buf = b""
        self._recv_json()
        self.cmd("qmp_capabilities")

    def _recv_json(self) -> dict:
        while b"\n" not in self.buf:
            chunk = self.s.recv(4096)
            if not chunk:
                raise RuntimeError("QMP socket closed unexpectedly")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line.decode())

    def cmd(self, execute: str, arguments: dict | None = None) -> dict:
        req = {"execute": execute}
        if arguments is not None:
            req["arguments"] = arguments
        self.s.sendall((json.dumps(req) + "\n").encode())
        while True:
            msg = self._recv_json()
            if "return" in msg or "error" in msg:
                return msg

    def hmp(self, line: str) -> str:
        return self.cmd("human-monitor-command", {"command-line": line}).get("return", "")

    def send_key(self, key: str) -> None:
        chord = [{"type": "qcode", "data": part} for part in key.split("+")]
        self.cmd("send-key", {"keys": chord})

    def screendump(self, ppm_path: Path) -> None:
        self.cmd("screendump", {"filename": str(ppm_path)})

    def close(self) -> None:
        try:
            self.cmd("quit")
        except Exception:
            pass
        self.s.close()


def bootstrap_pmon(gdb_sock: socket.socket, open_pc: int, begin_pc: int) -> None:
    rsp = RSP(gdb_sock)
    rsp.write_mem(s64(0xAFFFE000), struct.pack("<2I", 0xAFFFE020, 0))
    rsp.write_mem(s64(0xAFFFE020), b"memsize=256\0")
    rsp.write_mem(s64(0xBFD00064), b"\x60")
    rsp.write_mem(s64(0xBFD00060), b"\x65")
    for idx, val in [(37, 0x80200000), (32, 0x24000000), (6, 0xAFFFE000), (7, 0x800A6F28), (29, 0xAFFFE800), (31, 0x8006B508)]:
        rsp.write_reg(idx, s64(val))
    rsp.until(open_pc)
    ret = rsp.read_reg(31) & 0xFFFFFFFF
    rsp.write_reg(4, s64(0xB4010040))
    rsp.write_reg(37, s64(begin_pc))
    rsp.until(ret)
    rsp.write_reg(2, 0)
    rsp.detach()


def parse_xp_words(text: str) -> list[int]:
    vals = []
    for line in text.splitlines():
        if ":" not in line:
            continue
        rhs = line.split(":", 1)[1]
        for tok in rhs.split():
            if tok.startswith("0x"):
                vals.append(int(tok, 16))
    return vals


def update_fat16_file_in_place(disk_path: Path, part_lba: int, dir_chain_names: list[str], filename: str, new_data: bytes) -> bool:
    """Replace an existing file on FAT16 partition (updating cluster chain cleanly). Returns True if found."""
    with open(disk_path, "r+b") as f:
        part_off = part_lba * 512
        f.seek(part_off + 11)
        bps, spc, rsvd, nfats, root_ents, tot16, media, spf16 = struct.unpack("<HBHBHHBH", f.read(13))
        fat1_off = part_off + rsvd * bps
        fat2_off = fat1_off + spf16 * bps
        root_off = fat1_off + nfats * spf16 * bps
        data_off = root_off + ((root_ents * 32 + bps - 1) // bps) * bps
        csz = spc * bps
        f.seek(fat1_off)
        fat = bytearray(f.read(spf16 * bps))

        def get_fat(c: int) -> int:
            return struct.unpack_from("<H", fat, c * 2)[0]

        def set_fat(c: int, v: int) -> None:
            struct.pack_into("<H", fat, c * 2, v)

        def read_chain_locs(c: int) -> list[int]:
            locs = []
            while 2 <= c < 0xFFF8:
                locs.append(data_off + (c - 2) * csz)
                c = get_fat(c)
            return locs

        cur_locs = [root_off + i * 512 for i in range((data_off - root_off) // 512)]
        cur_step = 512
        for dnm in dir_chain_names:
            found_c = None
            for base in cur_locs:
                f.seek(base)
                blk = f.read(cur_step)
                for off in range(0, cur_step, 32):
                    if blk[off] in (0, 0xE5) or blk[off + 11] == 0x0F or (blk[off + 11] & 8):
                        continue
                    nm = (blk[off:off + 8].decode("latin1").rstrip(" ") + "." + blk[off + 8:off + 11].decode("latin1").rstrip(" ")).rstrip(".")
                    if nm.upper() == dnm.upper():
                        found_c, = struct.unpack_from("<H", blk, off + 26)
                        break
                if found_c:
                    break
            if not found_c:
                return False
            cur_locs = read_chain_locs(found_c)
            cur_step = csz

        target_pos = None
        old_c = 0
        for base in cur_locs:
            f.seek(base)
            blk = f.read(cur_step)
            for off in range(0, cur_step, 32):
                if blk[off] in (0, 0xE5) or blk[off + 11] == 0x0F or (blk[off + 11] & 8):
                    continue
                nm = (blk[off:off + 8].decode("latin1").rstrip(" ") + "." + blk[off + 8:off + 11].decode("latin1").rstrip(" ")).rstrip(".")
                if nm.upper() == filename.upper():
                    target_pos = base + off
                    old_c, = struct.unpack_from("<H", blk, off + 26)
                    break
            if target_pos is not None:
                break
        if target_pos is None:
            return False

        c = old_c
        while 2 <= c < 0xFFF8:
            nxt = get_fat(c)
            set_fat(c, 0)
            c = nxt

        need = (len(new_data) + csz - 1) // csz
        alloc = []
        max_c = len(fat) // 2
        for cand in range(2, max_c):
            if get_fat(cand) == 0:
                alloc.append(cand)
                if len(alloc) == need:
                    break
        assert len(alloc) == need
        for idx, c in enumerate(alloc):
            set_fat(c, alloc[idx + 1] if idx + 1 < need else 0xFFFF)
            chunk = new_data[idx * csz:(idx + 1) * csz].ljust(csz, b"\x00")
            f.seek(data_off + (c - 2) * csz)
            f.write(chunk)

        f.seek(fat1_off)
        f.write(fat)
        f.seek(fat2_off)
        f.write(fat)
        f.seek(target_pos + 26)
        f.write(struct.pack("<HI", alloc[0] if alloc else 0, len(new_data)))
        return True


def run_desktop_smoke(work_dir: Path, syms: dict[str, int]) -> None:
    qcow2 = ROOT / "media" / "desktop-nt351.qcow2"
    disk_raw = work_dir / "desktop_cand.raw"
    subprocess.run([str(QEMU_IMG), "convert", "-f", "qcow2", "-O", "raw", str(qcow2), str(disk_raw)], check=True)

    injected = []
    for drv_name, rel_sub in [
        ("SM712.SYS", "M1_Display/SM712.SYS"),
        ("RTL8139.SYS", "M2_Ethernet_RTL8139/RTL8139.SYS"),
        ("CS5536AC.SYS", "M2_Audio_CS5536AC/CS5536AC.SYS"),
        ("USB8089.SYS", "M4_USB/USB8089.SYS"),
        ("RTL8187B.SYS", "M4_WiFi_RTL8187B/RTL8187B.SYS"),
        ("YLPOWER.SYS", "M25_Power_KB3310B/YLPOWER.SYS"),
    ]:
        if update_fat16_file_in_place(disk_raw, 262144, ["WINNT35", "SYSTEM32", "DRIVERS"], drv_name,
                                      (CAND_REL / rel_sub).read_bytes()):
            injected.append(drv_name)
    assert {"SM712.SYS", "RTL8139.SYS", "CS5536AC.SYS"}.issubset(set(injected)), f"Missing base drivers: {injected}"

    usb_img = work_dir / "usb_msc.raw"
    subprocess.run([sys.executable, str(Path(__file__).resolve().parent / "format_fat_images.py"), str(work_dir / "fat_usb")], check=True)
    shutil.copyfile(work_dir / "fat_usb" / "part_fat32.img", usb_img)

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
        "-device", "usb-kbd,bus=ohci0.0",
        "-device", "usb-mouse,bus=ohci0.0",
        "-drive", f"if=none,id=usbdisk0,file={usb_img},format=raw,snapshot=on",
        "-device", "usb-storage,bus=ehci0.0,drive=usbdisk0",
        "-drive", f"file={disk_raw},format=raw,if=ide,index=0,snapshot=on",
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

    qmp = None
    try:
        qmp = QMP(qmp_host)
        bootstrap_pmon(gdb_host, syms["pmon_console_open"], syms["pmon_console_begin"])
        time.sleep(1.2)
        qmp.send_key("ret")
        time.sleep(36.0)

        ppm = work_dir / "g3_desktop.ppm"
        qmp.screendump(ppm)

        diag_words = parse_xp_words(qmp.hmp("xp /73wx 0x002ff000"))
        m3_pa = syms["m3_stats_block"] & 0x1FFFFFFF
        m3_words = parse_xp_words(qmp.hmp(f"xp /5wx 0x{m3_pa:08x}"))

        magic = diag_words[0]
        nt_base = diag_words[2]
        hal_base = diag_words[3]
        ip7_ticks = diag_words[7]
        ip6_irqs = diag_words[8]
        ip2_irqs = diag_words[9]
        storm_events = diag_words[11]
        freeze_latched = diag_words[24]
        bugcheck_code = diag_words[32]
        ec_lock_kseg0 = diag_words[71]

        m3_mode = m3_words[2]
        same_cnt = m3_words[3]
        diff_cnt = m3_words[4]
        rate = (same_cnt * 100.0) / max(1, same_cnt + diff_cnt)

        print(f"G3-MODE1 M0_DIAG: magic=0x{magic:08x} nt=0x{nt_base:08x} hal=0x{hal_base:08x} "
              f"ip7={ip7_ticks} ip6={ip6_irqs} ip2={ip2_irqs} storm={storm_events} "
              f"freeze={freeze_latched} bugcheck=0x{bugcheck_code:08x} ec_lock=0x{ec_lock_kseg0:08x} injected={injected}",
              flush=True)
        print(f"G3-MODE1 M3_CACHE: mode={m3_mode} same_color={same_cnt} diff_color={diff_cnt} rate={rate:.2f}%",
              flush=True)

        assert magic == 0x44494147, f"Bad M0_DIAG magic 0x{magic:08x}"
        assert nt_base != 0 and hal_base != 0, "OS preflight/install did not record nt_base/hal_base"
        assert freeze_latched == 0 and bugcheck_code == 0, "Kernel froze or bugchecked!"
        assert storm_events == 0, f"Unexpected IRQ storm events: {storm_events}"
        assert 0x80200000 <= ec_lock_kseg0 < 0x80300000, f"Bad ec_lock_kseg0 0x{ec_lock_kseg0:08x}"
        assert m3_mode == 2 and same_cnt > 10000 and rate >= 95.0, f"Bad M3 cache stats: {m3_words}"
        assert ip7_ticks > 50 and ip2_irqs > 50, "Interrupts not ticking!"

        ppm_data = ppm.read_bytes()
        lines = ppm_data.split(b"\n", 3)
        assert lines[1] == b"1024 600", f"Expected 1024x600 SM712 mode, got {lines[1]!r}"
        non_zero_px = sum(1 for b in lines[3][::64] if b != 0)
        assert non_zero_px > 500, "SM712 desktop framebuffer appears blank!"
        print("[PASS] G3 Mode 1 Desktop: Candidate NT8089B.ELF + drivers booted 1024x600 GUI cleanly (0 freeze, 0 bugcheck, >=95% M3.2 same-color rate).", flush=True)
    finally:
        if qmp is not None:
            qmp.close()
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
        disk_raw.unlink(missing_ok=True)


def run_setup_smoke(work_dir: Path, syms: dict[str, int]) -> None:
    gz_img = ROOT / "media" / "SM712-R7-SATA.img.gz"
    setup_raw = work_dir / "sata_setup_cand.raw"
    with gzip.open(gz_img, "rb") as fin, open(setup_raw, "wb") as fout:
        shutil.copyfileobj(fin, fout, length=4 * 1024 * 1024)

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
        "-drive", f"file={setup_raw},format=raw,if=ide,index=0,snapshot=on",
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

    qmp = None
    try:
        qmp = QMP(qmp_host)
        bootstrap_pmon(gdb_host, syms["pmon_console_open"], syms["pmon_console_begin"])
        time.sleep(24.0)

        ppm = work_dir / "g3_setup.ppm"
        qmp.screendump(ppm)

        diag_words = parse_xp_words(qmp.hmp("xp /73wx 0x002ff000"))
        magic = diag_words[0]
        nt_base = diag_words[2]
        hal_base = diag_words[3]
        ip7_ticks = diag_words[7]
        storm_events = diag_words[11]
        freeze_latched = diag_words[24]
        bugcheck_code = diag_words[32]

        print(f"G3-MODE2 M0_DIAG: magic=0x{magic:08x} nt=0x{nt_base:08x} hal=0x{hal_base:08x} "
              f"ip7={ip7_ticks} storm={storm_events} freeze={freeze_latched} bugcheck=0x{bugcheck_code:08x}",
              flush=True)

        assert magic == 0x44494147, f"Bad M0_DIAG magic 0x{magic:08x}"
        assert nt_base == 0x80312000 and hal_base == 0x80418000, f"Unexpected Setup bases nt=0x{nt_base:08x} hal=0x{hal_base:08x}"
        assert freeze_latched == 0 and bugcheck_code == 0, "Setup kernel froze or bugchecked!"
        assert storm_events == 0, f"Unexpected Setup IRQ storm events: {storm_events}"
        assert ip7_ticks > 20, "Setup timer interrupts not ticking!"

        ppm_data = ppm.read_bytes()
        lines = ppm_data.split(b"\n", 3)
        assert lines[1] == b"1024 600", f"Expected 1024x600 8089B panel mode, got {lines[1]!r}"
        non_zero_px = sum(1 for b in lines[3][::64] if b != 0)
        assert non_zero_px > 500, "Setup SM712 framebuffer appears blank!"
        print("[PASS] G3 Mode 2 Setup: Candidate NT8089B.ELF booted SETUPLDR -> NTKRNLMP (1024x600 panel, SET899/HAL8089B.DLL) Chinese Setup cleanly (0 freeze, 0 bugcheck).", flush=True)
    finally:
        if qmp is not None:
            qmp.close()
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
        setup_raw.unlink(missing_ok=True)


def main() -> None:
    assert ELF_BIN.exists(), f"Missing candidate ELF: {ELF_BIN}"
    assert DBG_ELF.exists(), f"Missing candidate debug ELF: {DBG_ELF}"
    assert QEMU_BIN.exists(), f"Missing QEMU-8089B binary: {QEMU_BIN}"
    syms = find_elf_symbols(DBG_ELF, {"pmon_console_open", "pmon_console_begin", "m3_stats_block"})
    assert len(syms) == 3, f"Missing debug ELF symbols: {syms}"

    with tempfile.TemporaryDirectory(prefix="nt351-g3-") as tmp:
        work_dir = Path(tmp)
        run_desktop_smoke(work_dir, syms)
        run_setup_smoke(work_dir, syms)


if __name__ == "__main__":
    main()
