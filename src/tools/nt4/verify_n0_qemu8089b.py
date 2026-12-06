#!/usr/bin/env python3
from __future__ import annotations
"""Automated QEMU-8089B verification harness for NT4-8089B.ELF (Mode 2 Text Setup & Mode 1 Desktop).
Uses anonymous socketpair() + QEMU fd chardevs so it runs 100% inside the macOS sandbox.
"""

import argparse
import json
import socket
import struct
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
QEMU_BIN = ROOT / "tools" / "qemu-8089b" / "bin" / "qemu-system-mips64el"
ELF_BIN = ROOT / "release" / "nt4" / "Yeeloong8089B-NT4" / "NT48089B.ELF"
DBG_ELF = (ROOT / "release" / "nt4" / "nt4-8089b-debug.elf") if (ROOT / "release" / "nt4" / "nt4-8089b-debug.elf").exists() else ELF_BIN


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
            strtab = b[str_off : str_off + str_sz]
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
            buf += self.s.recv(4096)
        buf = buf[buf.index(b"$") + 1 :]
        while b"#" not in buf or len(buf) < buf.index(b"#") + 3:
            buf += self.s.recv(4096)
        idx = buf.index(b"#")
        resp = buf[:idx].decode("latin1")
        self.s.sendall(b"+")
        return resp

    def read_reg(self, idx: int) -> int:
        r = self.send(f"p{idx:x}")
        return struct.unpack("<Q", bytes.fromhex(r))[0]

    def write_reg(self, idx: int, val: int) -> None:
        h = struct.pack("<Q", val & 0xFFFFFFFFFFFFFFFF).hex()
        assert self.send(f"P{idx:x}={h}") == "OK"

    def write_mem(self, addr: int, data: bytes) -> None:
        assert self.send(f"M{addr:x},{len(data):x}:{data.hex()}") == "OK"

    def until(self, pc: int) -> None:
        a = s64(pc)
        assert self.send(f"Z1,{a:x},4") == "OK"
        stop = self.send("c")
        assert self.send(f"z1,{a:x},4") == "OK"
        cur = self.read_reg(37) & 0xFFFFFFFF
        assert cur == (pc & 0xFFFFFFFF), f"expected {pc:#x}, got {cur:#x} (stop={stop})"

    def detach(self) -> None:
        self.send("D")
        self.s.close()


class QMP:
    def __init__(self, sock: socket.socket):
        self.s = sock
        self.s.settimeout(10.0)
        self.f = self.s.makefile("r", encoding="utf-8")
        greeting = json.loads(self.f.readline())
        assert "QMP" in greeting
        self.cmd("qmp_capabilities")

    def cmd(self, execute: str, arguments: dict | None = None) -> dict:
        req = {"execute": execute}
        if arguments is not None:
            req["arguments"] = arguments
        self.s.sendall((json.dumps(req) + "\n").encode("utf-8"))
        while True:
            line = self.f.readline()
            if not line:
                raise RuntimeError("QMP closed")
            msg = json.loads(line)
            if "return" in msg or "error" in msg:
                return msg

    def hmp(self, line: str) -> str:
        res = self.cmd("human-monitor-command", {"command-line": line})
        return res.get("return", "")

    def screendump(self, ppm_path: Path, png_path: Path | None = None) -> None:
        self.cmd("screendump", {"filename": str(ppm_path)})
        if png_path is not None and ppm_path.exists():
            subprocess.run(
                ["sips", "-s", "format", "png", str(ppm_path), "--out", str(png_path)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )

    def send_key(self, key: str) -> None:
        chord = [{"type": "qcode", "data": part} for part in key.split("+")]
        self.cmd("send-key", {"keys": chord})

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
    # Match real Yeeloong 8089B PMON i8042 state: command byte 0x65 (translated Set 1)
    rsp.write_mem(s64(0xBFD00064), b"\x60")
    rsp.write_mem(s64(0xBFD00060), b"\x65")
    for idx, val in [(37, 0x80200000), (32, 0x24000000), (6, 0xAFFFE000), (7, 0x800A6F28), (29, 0xAFFFE800), (31, 0x8006B508)]:
        rsp.write_reg(idx, s64(val))
    rsp.until(open_pc)
    ret = rsp.read_reg(31) & 0xFFFFFFFF
    rsp.write_reg(4, s64(0xB401C040))
    rsp.write_reg(37, s64(begin_pc))
    rsp.until(ret)
    rsp.write_reg(2, 0)
    rsp.detach()
    print(f"PMON handoff bootstrapped cleanly (open={open_pc:#x}, begin={begin_pc:#x})")


def run_test(
    disk: Path,
    keys: list[tuple[float, str]],
    wait_sec: int,
    out_dir: Path,
    extra_cps: list[int] | None = None,
    snapshot: bool = True,
) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    syms = find_elf_symbols(DBG_ELF, {"pmon_console_open", "pmon_console_begin", "m3_stats_block"})
    open_pc = syms["pmon_console_open"]
    begin_pc = syms["pmon_console_begin"]
    m3_va = syms["m3_stats_block"]

    gdb_host, gdb_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    qmp_host, qmp_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)

    drive_opt = f"file={disk},format=raw,if=ide,index=0"
    if snapshot:
        drive_opt += ",snapshot=on"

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
        "-drive", drive_opt,
        "-kernel", str(ELF_BIN),
        "-S",
        "-chardev", f"socket,id=gdb0,fd={gdb_child.fileno()}",
        "-gdb", "chardev:gdb0",
        "-chardev", f"socket,id=qmp0,fd={qmp_child.fileno()}",
        "-mon", "chardev=qmp0,mode=control",
    ]

    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        pass_fds=(gdb_child.fileno(), qmp_child.fileno()),
    )
    gdb_child.close()
    qmp_child.close()

    try:
        qmp = QMP(qmp_host)
        bootstrap_pmon(gdb_host, open_pc, begin_pc)

        start_t = time.monotonic()
        key_idx = 0
        base_cps = [5, 12, 22, 35, wait_sec] + (extra_cps or [])
        checkpoints = sorted({c for c in base_cps if c <= wait_sec})
        cp_idx = 0

        while True:
            now = time.monotonic() - start_t
            while key_idx < len(keys) and now >= keys[key_idx][0]:
                k = keys[key_idx][1]
                print(f"[+{now:5.1f}s] Sending key: {k}")
                qmp.send_key(k)
                key_idx += 1
            if cp_idx < len(checkpoints) and now >= checkpoints[cp_idx]:
                cp = checkpoints[cp_idx]
                cp_idx += 1
                ppm = out_dir / f"t{cp:03d}s.ppm"
                png = out_dir / f"t{cp:03d}s.png"
                qmp.screendump(ppm, png)
                diag_dump = qmp.hmp("xp /28wx 0x002ff000")
                m3_dump = qmp.hmp(f"xp /5wx 0x{m3_va - 0x80000000:08x}")
                regs_line = ""
                for ln in qmp.hmp("info registers").splitlines():
                    if "pc=" in ln.lower() or "cause" in ln.lower():
                        regs_line += ln.strip() + " "
                print(f"[+{cp:3d}s] {regs_line}")
                print("  M0_DIAG:", " | ".join(diag_dump.strip().splitlines()[:4]))
                print("  M3_STAT:", m3_dump.strip())
            if cp_idx >= len(checkpoints) and key_idx >= len(keys):
                break
            time.sleep(0.1)

        qmp.close()
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--disk", type=Path, required=True)
    ap.add_argument("--keys", type=str, default="", help="Comma-separated time:qcode pairs, e.g. 1.0:2,30.0:ret")
    ap.add_argument("--wait", type=int, default=45)
    ap.add_argument("--checkpoints", type=str, default="", help="Extra checkpoint seconds, comma-separated")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    keys = []
    if args.keys:
        for item in args.keys.split(","):
            t_s, kc = item.split(":", 1)
            keys.append((float(t_s), kc))
    extra_cps = [int(x) for x in args.checkpoints.split(",") if x] if args.checkpoints else []
    run_test(args.disk, keys, args.wait, args.out, extra_cps=extra_cps)


if __name__ == "__main__":
    main()
