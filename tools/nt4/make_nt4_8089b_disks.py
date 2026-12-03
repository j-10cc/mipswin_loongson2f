#!/usr/bin/env python3
r"""Builds the two QEMU-8089B / Real-8089B N0 verification disk images for NT 4.0 MIPS:
  1. media/nt4/nt4-8089b-setup.img
     - MBR Part 1 (LBA 2048, 260096 sectors = ~127 MiB FAT16):
       NT48089B.ELF, boot.cfg, CDROM_W.40, and full \MIPS\ setup tree with
       HAL8089B.DLL, SM712.SYS, and 8089B-patched TXTSETUP.SIF.
     - MBR Part 2 (LBA 262144, 2097152 sectors = 1024 MiB FAT16):
       Clean target OS partition with \NTDEST.TAG ("8089B SETUP TARGET NT4\n").
  2. media/nt4/nt4-8089b-desktop-test.qcow2 (via scratch FAT16 injection on inspect.raw)
     - Injects HAL8089B.DLL -> \WINNT\SYSTEM32\HAL.DLL and
       SM712.SYS -> \WINNT\SYSTEM32\DRIVERS\SM712.SYS for immediate Mode 1 Desktop verification.
"""

import shutil
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ISO_PATH = ROOT / "media" / "nt4" / "nt4-workstation-en-69401.iso"
HAL_PATH = ROOT / "nt-toolchain" / "ref" / "hal.dll"
SM712_PATH = ROOT / "release" / "Yeeloong8089B-NT4" / "DISPLAY" / "SM712.SYS"
SM712FB_PATH = ROOT / "release" / "Yeeloong8089B-NT4" / "DISPLAY" / "SM712FB.DLL"
ELF_SRC = ROOT / "release" / "Yeeloong8089B-NT4" / "NT4-8089B.ELF"


def patch_nt4_txtsetup(raw_sif: bytes) -> bytes:
    txt = raw_sif.decode("latin1")

    # 1. Uncomment SetupSourceDevice = \device\harddisk0\partition1
    old_src = ";SetupSourceDevice = \\device\\harddisk0\\partition1"
    new_src = "SetupSourceDevice = \\device\\harddisk0\\partition1"
    if old_src not in txt:
        raise RuntimeError("Could not find SetupSourceDevice comment in TXTSETUP.SIF")
    txt = txt.replace(old_src, new_src, 1)

    # 2. Add hal8089b.dll, sm712.sys, and sm712fb.dll to [SourceDisksFiles.mips]
    marker_sdf = "[SourceDisksFiles.mips]\r\n"
    if marker_sdf not in txt:
        raise RuntimeError("Missing [SourceDisksFiles.mips]")
    txt = txt.replace(
        marker_sdf,
        marker_sdf
        + "hal8089b.dll = 1,,,,,,_x,1,3\r\n"
        + "sm712.sys    = 1,,,,,,_x,4,0,0\r\n"
        + "sm712fb.dll  = 1,,,,,,_x,2,0,0\r\n",
        1,
    )

    # 3. [Map.Computer]
    txt = txt.replace(
        "[Map.Computer]\r\n",
        "[Map.Computer]\r\nloongson_up     = LEMOTE-8089B\r\n",
        1,
    )

    # 4. [hal] and [Hal.Load]
    txt = txt.replace(
        "[hal]\r\n",
        "[hal]\r\nloongson_up     = hal8089b.dll  , ,hal.dll\r\n",
        1,
    )
    txt = txt.replace(
        "[Hal.Load]\r\n",
        "[Hal.Load]\r\nloongson_up     = hal8089b.dll\r\n",
        1,
    )

    # 5. [Map.Display], [Display.Load], [files.sm712]
    txt = txt.replace(
        "[Map.Display]\r\n",
        "[Map.Display]\r\nsm712    = SM712\r\n",
        1,
    )
    txt = txt.replace(
        "[Display.Load]\r\n",
        "[Display.Load]\r\nsm712    = sm712.sys\r\n",
        1,
    )
    txt = txt.replace(
        "[files.video]\r\n",
        "[files.sm712]\r\nsm712.sys,4\r\nsm712fb.dll,2\r\n[files.video]\r\n",
        1,
    )

    # 6. [Computer] and [Display] descriptions
    txt = txt.replace(
        "[Computer]\r\n",
        '[Computer]\r\nloongson_up = "Lemote Yeeloong 8089B (Loongson-2F)",files.none\r\n',
        1,
    )
    txt = txt.replace(
        "[Display]\r\n",
        '[Display]\r\nsm712    = "Silicon Motion SM712 1024x600 RGB565",files.sm712,sm712\r\n',
        1,
    )

    return txt.encode("latin1")


class Fat16Builder:
    """Deterministic in-memory FAT16 formatter & directory tree writer (8.3 short names)."""

    def __init__(self, total_sectors: int, spc: int, label: bytes = b"NT4_8089B  "):
        self.bps = 512
        self.total_sectors = total_sectors
        self.spc = spc
        self.res = 1
        self.nfats = 2
        self.root_entries = 512
        self.root_sectors = (self.root_entries * 32) // self.bps
        data_est = total_sectors - self.res - self.root_sectors
        clusters_est = data_est // spc + 2
        self.spf = (clusters_est * 2 + self.bps - 1) // self.bps
        self.data_start_sec = self.res + self.nfats * self.spf + self.root_sectors
        self.max_clusters = (total_sectors - self.data_start_sec) // spc
        assert 4085 <= self.max_clusters < 65525, f"Not valid FAT16 cluster count: {self.max_clusters}"

        self.buf = bytearray(total_sectors * self.bps)
        self.fat = [0] * (self.max_clusters + 2)
        self.fat[0] = 0xFFF8
        self.fat[1] = 0xFFFF
        self.next_clus = 2
        self.root_used = 0
        self._write_vbr(label)

    def _write_vbr(self, label: bytes) -> None:
        vbr = self.buf
        vbr[0:3] = b"\xeb\x3c\x90"
        vbr[3:11] = b"MSDOS5.0"
        tot16 = self.total_sectors if self.total_sectors < 65536 else 0
        tot32 = 0 if self.total_sectors < 65536 else self.total_sectors
        struct.pack_into(
            "<HBHBHHBHHHII",
            vbr,
            11,
            self.bps,
            self.spc,
            self.res,
            self.nfats,
            self.root_entries,
            tot16,
            0xF8,
            self.spf,
            63,
            255,
            2048,
            tot32,
        )
        vbr[36] = 0x80
        vbr[38] = 0x29
        struct.pack_into("<I", vbr, 39, 0x80890400)
        vbr[43:54] = label[:11].ljust(11, b" ")
        vbr[54:62] = b"FAT16   "
        vbr[510:512] = b"\x55\xaa"

    def alloc_chain(self, data: bytes) -> int:
        clus_bytes = self.spc * self.bps
        if len(data) == 0:
            return 0
        nclus = (len(data) + clus_bytes - 1) // clus_bytes
        if self.next_clus + nclus > self.max_clusters + 2:
            raise RuntimeError("FAT16 partition full")
        first = self.next_clus
        for i in range(nclus):
            c = first + i
            self.fat[c] = (first + i + 1) if (i + 1 < nclus) else 0xFFFF
            off = (self.data_start_sec + (c - 2) * self.spc) * self.bps
            chunk = data[i * clus_bytes : (i + 1) * clus_bytes]
            self.buf[off : off + len(chunk)] = chunk
        self.next_clus += nclus
        return first

    @staticmethod
    def fmt_83(name: str) -> bytes:
        u = name.upper()
        if u in (".", ".."):
            return u.encode("ascii").ljust(11, b" ")
        if "." in u:
            stem, ext = u.rsplit(".", 1)
        else:
            stem, ext = u, ""
        if len(stem) > 8 or len(ext) > 3:
            raise ValueError(f"Non-8.3 filename in setup tree: {name}")
        return stem.encode("latin1").ljust(8, b" ") + ext.encode("latin1").ljust(3, b" ")

    @staticmethod
    def make_de(name: str, attr: int, clus: int, size: int) -> bytes:
        de = bytearray(32)
        de[0:11] = Fat16Builder.fmt_83(name)
        de[11] = attr
        struct.pack_into("<HHHHHI", de, 14, 0, 0x4E7D, 0x4E7D, 0, 0x4E7D, 0)
        struct.pack_into("<HH", de, 22, 0x0000, 0x219D)
        struct.pack_into("<HI", de, 26, clus, size)
        return bytes(de)

    def add_root_entry(self, name: str, attr: int, clus: int, size: int) -> None:
        if self.root_used >= self.root_entries:
            raise RuntimeError("Root directory full")
        off = (self.res + self.nfats * self.spf) * self.bps + self.root_used * 32
        self.buf[off : off + 32] = self.make_de(name, attr, clus, size)
        self.root_used += 1

    def write_tree(self, root_dir: Path) -> None:
        def build_subdir(dir_path: Path, self_clus_placeholder: int, parent_clus: int) -> bytearray:
            entries = bytearray()
            entries.extend(self.make_de(".", 0x10, self_clus_placeholder, 0))
            entries.extend(self.make_de("..", 0x10, parent_clus, 0))
            for item in sorted(dir_path.iterdir(), key=lambda p: p.name.upper()):
                if item.is_dir():
                    # Reserve 1 cluster first if small, or build recursively after reserving start cluster
                    sub_bytes = build_subdir_alloc(item, self_clus_placeholder)
                    entries.extend(sub_bytes)
                else:
                    raw = item.read_bytes()
                    c = self.alloc_chain(raw)
                    entries.extend(self.make_de(item.name, 0x20, c, len(raw)))
            return entries

        def build_subdir_alloc(dir_path: Path, parent_clus: int) -> bytes:
            # Count direct children + 2 to reserve exact contiguous clusters for directory table first!
            children = sorted(dir_path.iterdir(), key=lambda p: p.name.upper())
            dir_bytes_len = (len(children) + 2) * 32
            clus_bytes = self.spc * self.bps
            nclus = max(1, (dir_bytes_len + clus_bytes - 1) // clus_bytes)
            first = self.next_clus
            for i in range(nclus):
                c = first + i
                self.fat[c] = (first + i + 1) if (i + 1 < nclus) else 0xFFFF
            self.next_clus += nclus

            table = bytearray()
            table.extend(self.make_de(".", 0x10, first, 0))
            table.extend(self.make_de("..", 0x10, parent_clus, 0))
            for item in children:
                if item.is_dir():
                    table.extend(build_subdir_alloc(item, first))
                else:
                    raw = item.read_bytes()
                    fc = self.alloc_chain(raw)
                    table.extend(self.make_de(item.name, 0x20, fc, len(raw)))

            for i in range(nclus):
                c = first + i
                off = (self.data_start_sec + (c - 2) * self.spc) * self.bps
                chunk = table[i * clus_bytes : (i + 1) * clus_bytes]
                self.buf[off : off + len(chunk)] = chunk
            return self.make_de(dir_path.name, 0x10, first, 0)

        for item in sorted(root_dir.iterdir(), key=lambda p: p.name.upper()):
            if item.is_dir():
                de = build_subdir_alloc(item, 0)
                off = (self.res + self.nfats * self.spf) * self.bps + self.root_used * 32
                self.buf[off : off + 32] = de
                self.root_used += 1
            else:
                raw = item.read_bytes()
                fc = self.alloc_chain(raw)
                self.add_root_entry(item.name, 0x20, fc, len(raw))

    def finalize(self) -> bytes:
        fat_bytes = struct.pack(f"<{len(self.fat)}H", *self.fat)
        for fidx in range(self.nfats):
            off = (self.res + fidx * self.spf) * self.bps
            self.buf[off : off + len(fat_bytes)] = fat_bytes
        return bytes(self.buf)


def extract_iso_mips_and_tag(iso_path: Path, stage: Path) -> None:
    with open(iso_path, "rb") as iso:
        iso.seek(16 * 2048)
        pvd = iso.read(2048)
        root_rec = pvd[156 : 156 + 34]
        root_lba = struct.unpack_from("<I", root_rec, 2)[0]
        root_len = struct.unpack_from("<I", root_rec, 10)[0]

        def iter_dir(lba: int, length: int):
            iso.seek(lba * 2048)
            buf = iso.read(length)
            pos = 0
            while pos < len(buf):
                rlen = buf[pos]
                if rlen == 0:
                    pos = ((pos // 2048) + 1) * 2048
                    continue
                rec = buf[pos : pos + rlen]
                elba = struct.unpack_from("<I", rec, 2)[0]
                elen = struct.unpack_from("<I", rec, 10)[0]
                flags = rec[25]
                nlen = rec[32]
                raw_name = rec[33 : 33 + nlen]
                pos += rlen
                if raw_name in (b"\x00", b"\x01"):
                    continue
                name = raw_name.decode("latin1").split(";")[0]
                if name.endswith("."):
                    name = name[:-1]
                yield name, bool(flags & 2), elba, elen

        def dump_tree(lba: int, length: int, dst: Path) -> None:
            dst.mkdir(parents=True, exist_ok=True)
            for name, is_dir, elba, elen in iter_dir(lba, length):
                target = dst / name
                if is_dir:
                    dump_tree(elba, elen, target)
                else:
                    iso.seek(elba * 2048)
                    target.write_bytes(iso.read(elen))

        for name, is_dir, elba, elen in iter_dir(root_lba, root_len):
            if name == "CDROM_W.40" and not is_dir:
                iso.seek(elba * 2048)
                (stage / name).write_bytes(iso.read(elen))
            elif name == "MIPS" and is_dir:
                dump_tree(elba, elen, stage / "MIPS")


def build_setup_disk(out_img: Path) -> None:
    stage = ROOT / "tools" / "nt4" / "build" / "setup-stage"
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)

    print("Extracting MIPS/ and CDROM_W.40 from NT4 ISO...")
    extract_iso_mips_and_tag(ISO_PATH, stage)
    shutil.copyfile(HAL_PATH, stage / "MIPS" / "HAL8089B.DLL")
    shutil.copyfile(SM712_PATH, stage / "MIPS" / "SM712.SYS")
    shutil.copyfile(SM712FB_PATH, stage / "MIPS" / "SM712FB.DLL")
    shutil.copyfile(ELF_SRC, stage / "NT48089B.ELF")
    shutil.copyfile(ROOT / "release" / "Yeeloong8089B-NT4" / "boot.cfg", stage / "BOOT.CFG")

    sif_path = stage / "MIPS" / "TXTSETUP.SIF"
    sif_path.write_bytes(patch_nt4_txtsetup(sif_path.read_bytes()))

    p1_lba = 2048
    p1_secs = 260096  # ~127 MiB FAT16
    p2_lba = p1_lba + p1_secs
    p2_secs = 1048576  # 512 MiB FAT16 target partition
    total_secs = p2_lba + p2_secs

    print("Formatting Partition 1 (Setup + NT48089B.ELF)...")
    f1 = Fat16Builder(p1_secs, spc=8, label=b"NT4_SETUP  ")
    f1.write_tree(stage)
    part1_bytes = f1.finalize()

    print("Formatting Partition 2 (Target OS with NTDEST.TAG)...")
    stage2 = ROOT / "tools" / "nt4" / "build" / "target-stage"
    if stage2.exists():
        shutil.rmtree(stage2)
    stage2.mkdir(parents=True)
    (stage2 / "NTDEST.TAG").write_bytes(b"8089B SETUP TARGET NT4\n")
    f2 = Fat16Builder(p2_secs, spc=32, label=b"NT4_SYSTEM ")
    f2.write_tree(stage2)
    part2_bytes = f2.finalize()

    mbr = bytearray(512)
    # Partition 1 (bootable)
    struct.pack_into("<BBBBBBBBII", mbr, 446, 0x80, 1, 1, 0, 0x06, 254, 63, 255, p1_lba, p1_secs)
    # Partition 2
    struct.pack_into("<BBBBBBBBII", mbr, 462, 0x00, 1, 1, 0, 0x06, 254, 63, 255, p2_lba, p2_secs)
    mbr[510:512] = b"\x55\xaa"

    with open(out_img, "wb") as f:
        f.write(mbr)
        f.seek(p1_lba * 512)
        f.write(part1_bytes)
        f.seek(p2_lba * 512)
        f.write(part2_bytes)

    shutil.rmtree(stage)
    shutil.rmtree(stage2)
    print(f"Created {out_img} ({total_secs * 512 // 1048576} MiB)")


def inject_fat16_file(img_path: Path, part_lba: int, rel_parts: list[str], payload: bytes) -> None:
    """Replaces or creates an 8.3 file inside an existing FAT16 partition in-place."""
    with open(img_path, "r+b") as f:
        p0 = part_lba * 512
        f.seek(p0)
        vbr = f.read(512)
        bps, spc, res, nfats, root_ent, tot16, _, spf = struct.unpack_from("<HBHBHHBH", vbr, 11)
        tot_secs = tot16 if tot16 else struct.unpack_from("<I", vbr, 32)[0]
        fat_off = p0 + res * bps
        root_off = fat_off + nfats * spf * bps
        data_off = root_off + root_ent * 32
        clus_bytes = spc * bps
        max_clus = (tot_secs - (res + nfats * spf + (root_ent * 32) // bps)) // spc

        f.seek(fat_off)
        fat = list(struct.unpack(f"<{spf * bps // 2}H", f.read(spf * bps)))

        def clus_pos(c: int) -> int:
            return data_off + (c - 2) * clus_bytes

        def find_in_dir(dir_entries_pos: list[int], target: str):
            t83 = Fat16Builder.fmt_83(target)
            free_pos = None
            for pos in dir_entries_pos:
                f.seek(pos)
                de = f.read(32)
                if de[0] in (0x00, 0xE5):
                    if free_pos is None:
                        free_pos = pos
                    if de[0] == 0x00:
                        break
                    continue
                if de[11] == 0x0F or (de[11] & 0x08):
                    continue
                if de[0:11] == t83:
                    clus, sz = struct.unpack_from("<HI", de, 26)
                    return pos, de, clus, sz
            return free_pos, None, 0, 0

        def dir_positions_from_clus(c: int) -> list[int]:
            positions = []
            while 2 <= c < 0xFFF8:
                base = clus_pos(c)
                for k in range(0, clus_bytes, 32):
                    positions.append(base + k)
                c = fat[c]
            return positions

        cur_positions = [root_off + k * 32 for k in range(root_ent)]
        for depth, seg in enumerate(rel_parts):
            is_last = depth == len(rel_parts) - 1
            pos, de, clus, _ = find_in_dir(cur_positions, seg)
            if not is_last:
                if de is None or not (de[11] & 0x10):
                    raise RuntimeError(f"Directory {seg} not found in {img_path}")
                cur_positions = dir_positions_from_clus(clus)
            else:
                # Free old cluster chain if replacing existing file
                while 2 <= clus < 0xFFF8:
                    nxt = fat[clus]
                    fat[clus] = 0
                    clus = nxt
                # Allocate new cluster chain
                nclus = (len(payload) + clus_bytes - 1) // clus_bytes if payload else 0
                allocated = []
                for cand in range(2, max_clus + 2):
                    if fat[cand] == 0:
                        allocated.append(cand)
                        if len(allocated) == nclus:
                            break
                if len(allocated) != nclus:
                    raise RuntimeError("No free clusters in desktop image")
                for idx, c in enumerate(allocated):
                    fat[c] = allocated[idx + 1] if (idx + 1 < nclus) else 0xFFFF
                    f.seek(clus_pos(c))
                    chunk = payload[idx * clus_bytes : (idx + 1) * clus_bytes]
                    f.write(chunk.ljust(clus_bytes, b"\x00"))
                first_c = allocated[0] if allocated else 0
                if pos is None:
                    raise RuntimeError(f"No free directory slot for {seg}")
                new_de = Fat16Builder.make_de(seg, 0x20, first_c, len(payload))
                f.seek(pos)
                f.write(new_de)

        fat_bytes = struct.pack(f"<{len(fat)}H", *fat)
        for fidx in range(nfats):
            f.seek(fat_off + fidx * spf * bps)
            f.write(fat_bytes)


def read_fat16_file(img_path: Path, part_lba: int, rel_parts: list[str]) -> bytes:
    """Reads an 8.3 file from an existing FAT16 partition."""
    with open(img_path, "rb") as f:
        p0 = part_lba * 512
        f.seek(p0)
        vbr = f.read(512)
        bps, spc, res, nfats, root_ent, tot16, _, spf = struct.unpack_from("<HBHBHHBH", vbr, 11)
        fat_off = p0 + res * bps
        root_off = fat_off + nfats * spf * bps
        data_off = root_off + root_ent * 32
        clus_bytes = spc * bps
        f.seek(fat_off)
        fat = struct.unpack(f"<{spf * bps // 2}H", f.read(spf * bps))

        def clus_pos(c: int) -> int:
            return data_off + (c - 2) * clus_bytes

        cur = [root_off + k * 32 for k in range(root_ent)]
        for depth, seg in enumerate(rel_parts):
            t83 = Fat16Builder.fmt_83(seg)
            found = None
            for pos in cur:
                f.seek(pos)
                de = f.read(32)
                if de[0] == 0x00:
                    break
                if de[0] == 0xE5 or de[11] == 0x0F or (de[11] & 0x08):
                    continue
                if de[0:11] == t83:
                    found = struct.unpack_from("<HI", de, 26)
                    break
            if found is None:
                raise FileNotFoundError(f"{'/'.join(rel_parts)} missing at {seg}")
            c, sz = found
            if depth < len(rel_parts) - 1:
                cur = []
                while 2 <= c < 0xFFF8:
                    base = clus_pos(c)
                    cur.extend(base + k for k in range(0, clus_bytes, 32))
                    c = fat[c]
            else:
                out = bytearray()
                while 2 <= c < 0xFFF8:
                    f.seek(clus_pos(c))
                    out.extend(f.read(clus_bytes))
                    c = fat[c]
                return bytes(out[:sz])
    raise RuntimeError("Unreachable")


def patch_nt4_system_hive_for_ide(raw_hive: bytes) -> bytes:
    """Switches Magnum SCSI/G364 SYSTEM hive boot drivers to 8089B IDE (Atdisk=0, Ncr53c9x=4, Jazzg364=4)."""
    hive = bytearray(raw_hive)
    if hive[0:4] != b"regf":
        raise RuntimeError("Invalid SYSTEM hive signature")
    base = 0x1000
    root_cell = struct.unpack_from("<I", hive, 0x24)[0]

    def nk_name(off: int) -> str:
        p = base + off + 4
        flags = struct.unpack_from("<H", hive, p + 2)[0]
        nlen = struct.unpack_from("<H", hive, p + 0x48)[0]
        raw = bytes(hive[p + 0x4C : p + 0x4C + nlen])
        return raw.decode("latin1") if (flags & 0x20) else raw.decode("utf-16le", "replace")

    def nk_subkeys(off: int) -> list[int]:
        p = base + off + 4
        cnt = struct.unpack_from("<I", hive, p + 0x14)[0]
        lf_off = struct.unpack_from("<I", hive, p + 0x1C)[0]
        if cnt == 0 or lf_off == 0xFFFFFFFF:
            return []

        def parse_list(loff: int) -> list[int]:
            lp = base + loff + 4
            sig = bytes(hive[lp : lp + 2])
            n = struct.unpack_from("<H", hive, lp + 2)[0]
            out: list[int] = []
            if sig in (b"lf", b"lh"):
                for i in range(n):
                    out.append(struct.unpack_from("<I", hive, lp + 4 + i * 8)[0])
            elif sig == b"li":
                for i in range(n):
                    out.append(struct.unpack_from("<I", hive, lp + 4 + i * 4)[0])
            elif sig == b"ri":
                for i in range(n):
                    sub = struct.unpack_from("<I", hive, lp + 4 + i * 4)[0]
                    out.extend(parse_list(sub))
            return out

        return parse_list(lf_off)

    def set_inline_dword(nk_off: int, val_name: str, new_val: int) -> bool:
        p = base + nk_off + 4
        vcnt, vlist = struct.unpack_from("<II", hive, p + 0x24)
        if vcnt == 0 or vlist == 0xFFFFFFFF:
            return False
        vp = base + vlist + 4
        for i in range(vcnt):
            vk_off = struct.unpack_from("<I", hive, vp + i * 4)[0]
            vkp = base + vk_off + 4
            nlen = struct.unpack_from("<H", hive, vkp + 2)[0]
            dlen, doff, dtype, vflags = struct.unpack_from("<IIIH", hive, vkp + 4)
            raw_nm = bytes(hive[vkp + 0x14 : vkp + 0x14 + nlen])
            nm = raw_nm.decode("latin1") if (vflags & 1) else raw_nm.decode("utf-16le", "replace")
            if nm.lower() == val_name.lower() and dtype == 4:
                if dlen & 0x80000000:
                    struct.pack_into("<I", hive, vkp + 8, new_val)
                else:
                    struct.pack_into("<I", hive, base + doff + 4, new_val)
                return True
        return False

    targets = {"atdisk": 0, "ncr53c9x": 4, "jazzg364": 4}
    patched = 0
    for cs_off in nk_subkeys(root_cell):
        cs_name = nk_name(cs_off)
        if not cs_name.lower().startswith("controlset"):
            continue
        for sub_off in nk_subkeys(cs_off):
            if nk_name(sub_off).lower() != "services":
                continue
            for svc_off in nk_subkeys(sub_off):
                svc_nm = nk_name(svc_off).lower()
                if svc_nm in targets:
                    if set_inline_dword(svc_off, "Start", targets[svc_nm]):
                        patched += 1

    # Sync sequence numbers and recompute regf base block XOR checksum at +0x1fc
    seq = struct.unpack_from("<I", hive, 4)[0] + 1
    struct.pack_into("<II", hive, 4, seq, seq)
    csum = 0
    for off in range(0, 0x1FC, 4):
        csum ^= struct.unpack_from("<I", hive, off)[0]
    if csum == 0xFFFFFFFF:
        csum = 0xFFFFFFFE
    elif csum == 0:
        csum = 1
    struct.pack_into("<I", hive, 0x1FC, csum)
    print(f"Patched {patched} service Start entries in SYSTEM hive (checksum={csum:#010x})")
    return bytes(hive)


def build_desktop_test_disk(out_raw: Path) -> None:
    src_raw = ROOT / "media" / "nt4" / "test-vm" / "inspect.raw"
    print(f"Cloning {src_raw} -> {out_raw} ...")
    shutil.copyfile(src_raw, out_raw)
    inject_fat16_file(out_raw, 32, ["OS", "WINNT40", "HAL.DLL"], HAL_PATH.read_bytes())
    inject_fat16_file(out_raw, 32, ["WINNT", "SYSTEM32", "HAL.DLL"], HAL_PATH.read_bytes())
    inject_fat16_file(out_raw, 32, ["WINNT", "SYSTEM32", "DRIVERS", "SM712.SYS"], SM712_PATH.read_bytes())
    sys_hive = read_fat16_file(out_raw, 32, ["WINNT", "SYSTEM32", "CONFIG", "SYSTEM"])
    patched_hive = patch_nt4_system_hive_for_ide(sys_hive)
    inject_fat16_file(out_raw, 32, ["WINNT", "SYSTEM32", "CONFIG", "SYSTEM"], patched_hive)
    print(f"Injected HAL8089B.DLL, SM712.SYS, and IDE-patched SYSTEM hive into {out_raw}")


def main() -> None:
    setup_img = ROOT / "media" / "nt4" / "nt4-8089b-setup.img"
    desk_raw = ROOT / "media" / "nt4" / "nt4-8089b-desktop-test.raw"
    build_setup_disk(setup_img)
    build_desktop_test_disk(desk_raw)


if __name__ == "__main__":
    main()
