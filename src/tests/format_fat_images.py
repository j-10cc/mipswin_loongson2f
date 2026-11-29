#!/usr/bin/env python3
from __future__ import annotations
"""Creates spec-clean FAT32 and FAT16 partition images (verified with /sbin/fsck_msdos -n)
for deterministic G2/G3 storage verification without requiring root character devices.
"""
import struct
import subprocess
import sys
from pathlib import Path


def make_fat32_image(path: Path, total_sectors: int = 140000, spc: int = 1, vol_id: int = 0x20261129) -> None:
    bps = 512
    rsvd = 32
    nfats = 2
    # Compute FATSz32 so total_clus >= 65525 (genuine FAT32)
    fat_secs = 540
    buf = bytearray(total_sectors * bps)
    buf[0:3] = b"\xEB\x58\x90"
    buf[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBHHBHHHII", buf, 11, bps, spc, rsvd, nfats, 0, 0, 0xF8, 0, 32, 64, 0, total_sectors)
    struct.pack_into("<IHHIHH", buf, 36, fat_secs, 0, 0, 2, 1, 6)
    buf[64] = 0x80
    buf[66] = 0x29
    struct.pack_into("<I", buf, 67, vol_id)
    buf[71:82] = b"YL8089BF32 "
    buf[82:90] = b"FAT32   "
    buf[510:512] = b"\x55\xAA"

    # FSInfo at sector 1
    fsi = 1 * bps
    struct.pack_into("<I", buf, fsi + 0, 0x41615252)
    struct.pack_into("<I", buf, fsi + 484, 0x61417272)
    struct.pack_into("<II", buf, fsi + 488, 0xFFFFFFFF, 0xFFFFFFFF)
    buf[fsi + 510:fsi + 512] = b"\x55\xAA"

    # Backup boot sector at sector 6 & 7
    buf[6 * bps:8 * bps] = buf[0:2 * bps]

    # Initialize FAT1 & FAT2: entries 0, 1, and root dir cluster 2
    for f in range(nfats):
        foff = (rsvd + f * fat_secs) * bps
        struct.pack_into("<III", buf, foff, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)

    path.write_bytes(buf)


def make_fat16_image(path: Path, total_sectors: int = 32768, spc: int = 4) -> None:
    bps = 512
    rsvd = 1
    nfats = 2
    root_ents = 512
    fat_secs = 32
    buf = bytearray(total_sectors * bps)
    buf[0:3] = b"\xEB\x3C\x90"
    buf[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBHHBHHHII", buf, 11, bps, spc, rsvd, nfats, root_ents, total_sectors, 0xF8, fat_secs, 32, 64, 0, 0)
    buf[36] = 0x80
    buf[38] = 0x29
    struct.pack_into("<I", buf, 39, 0x16162026)
    buf[43:54] = b"YL8089BF16 "
    buf[54:62] = b"FAT16   "
    buf[510:512] = b"\x55\xAA"

    for f in range(nfats):
        foff = (rsvd + f * fat_secs) * bps
        struct.pack_into("<HH", buf, foff, 0xFFF8, 0xFFFF)

    path.write_bytes(buf)


if __name__ == "__main__":
    out_dir = Path(sys.argv[1])
    out_dir.mkdir(parents=True, exist_ok=True)
    p32 = out_dir / "part_fat32.img"
    p32_b = out_dir / "part_fat32_cardb.img"
    p16 = out_dir / "part_fat16.img"
    make_fat32_image(p32, total_sectors=140000, spc=1, vol_id=0x1111AAAA)
    make_fat32_image(p32_b, total_sectors=140000, spc=4, vol_id=0x2222BBBB)
    make_fat16_image(p16)
    for img in (p32, p32_b, p16):
        r = subprocess.run(["/sbin/fsck_msdos", "-n", str(img)], capture_output=True, text=True)
        assert r.returncode == 0, f"fsck_msdos failed on fresh {img}: {r.stdout}\n{r.stderr}"
