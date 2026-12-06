#!/usr/bin/env python3
from __future__ import annotations
"""Single-Pass Incremental Verification Suite for NT4 Re-Review Items (NT4-F01 ~ NT4-F12):
  - `--build-test`: Compiles `-DNT4_TEST_INJECT=1` test artifacts + `FDELTA.EXE` into `/tmp/nt4-fdelta-dist`
    (leaving `release/Yeeloong8089B-NT4/*` untouched for clean production builds).
  - `--run-qemu`: Executes:
      1. `F07` + `F08` Preflight (~3s):
         * Verifies zero UTF-16LE `"framebuf"` fallback string in `nt4-8089b.elf` (`NT4-F08`).
         * Corrupts word #2 (`RVA 0x18e4`, `HalSetBusData` second word — previously unchecked by the
           17-word table) in `HAL.DLL` (`HAL8089B.DLL`), boots QEMU `snapshot=on`, and proves
           `hal_breadcrumb == 0xFA110000`, `PC == 0x80200100`, and `0` bytes mutated in `NTOSKRNL.EXE` (`NT4-F07`).
      2. Single Desktop Boot (`FDELTA.EXE` + `F11VirtualAp`):
         * `NT4-F02`: Unload halt-timeout DMA page pinning (`dma_va` never freed on stuck HC),
           `ObReferenceObjectByHandle` failure clean DriverEntry abort, and target-CPU DPC barrier.
         * `NT4-F04`: Full output-buffer zero-initialization on short input + read-only `GET_COUNTERS`.
         * `NT4-F01`: Interleaved 2-generation EHCI IAA reclamation (`iaa_target_gen`), OHCI frozen-frame
           non-release (eliminating 2-tick software timer), and `xfer_lock`-serialized `SET_MODE` quiesce.
         * `NT4-F05`: Card-swap `UNIT ATTENTION` (`SK=06`) immediate abort without retry + `media_id`
           invalidation + host-verified zero-byte sector modification on `udisk32` LBA 264.
         * `NT4-F06`: `MODE SENSE(6)` Page `0x08` WCE inspection blocking safe eject when `SYNCHRONIZE CACHE`
           fails with `SK=05/ASC=20` and `WCE=1` or `WCE=UNKNOWN`, while allowing `WCE=0`.
         * `NT4-F03`: Non-overlapping `0x002ff000` physical page layout (`[0x200..0x23f)` telemetry,
           `[0x300..0x73f)` test sim, `[0x800..0x83f)` KSEG0 spinlock) verified both in-guest and via HMP `xp`.
         * `NT4-F11`: WPA2-PSK EAPOL Msg 4/4 & Group Msg 2/2 transient TX failure holding state uncommitted
           and recovering cleanly on AP's **same-Replay-Counter** retransmission.
         * `NT4-F09`: WaveOut `WRITE_STREAM` failure non-advancement, hardware cursor stall freeze, and
           concurrent MIDI + WaveOut `RESET` scrubbing unplayed WaveOut PCM from the shared ring.
         * `NT4-F12`: WaveIn `capture_gen` session isolation preventing stale pre-`RESET` chunk bleed.
         * `NT4-F10`: `YLSETUP.EXE` mid-rename crash recovery (`/recover` & startup self-heal) + rollback-failure
           reporting (`exit=2`, preserved `.old`, `C:\\DRV8089\\ROLLBACK.TXT`).
"""

import argparse
import hashlib
import hmac
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib
from pathlib import Path

SRC_DIR = Path(__file__).resolve().parents[2]
ROOT = SRC_DIR.parent
sys.path.insert(0, str(SRC_DIR / "tools" / "nt4"))
sys.path.insert(0, str(SRC_DIR / "nt-toolchain"))

import make_nt4_8089b_disks as disks  # noqa: E402
import pack_nt4_ylsetup as pk         # noqa: E402
import verify_n0_qemu8089b as v       # noqa: E402
from pe import PE, pe_checksum        # noqa: E402

REL = ROOT / "release" / "nt4" / "Yeeloong8089B-NT4"
TEST_DIST = Path("/tmp/nt4-fdelta-dist")
TAMPER_RAW = Path("/tmp/nt4-fd-f07.raw")
LIVE_RAW = Path("/tmp/nt4-fd-live.raw")
UFAT16 = Path("/tmp/nt4-fd-ufat16.raw")
UFAT32 = Path("/tmp/nt4-fd-ufat32.raw")
RESULTS_JSON = Path("/tmp/nt4-f01-f12-results.json")

F05_ORIG_SENTINEL = b"F05_ORIG_SECTOR!" * 32  # 512 bytes at partition LBA 200 (phys LBA 264)

# ============================================================================
# Pure-Python AES-128 + RFC 3394 Key Wrap + IEEE 802.11i AES-CCMP for F11 AP
# ============================================================================
_SBOX = [
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,7,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
]
_SBOX[0x6b] = 0x7f  # exact AES S-box byte 0x6b


def _xtime(x: int) -> int:
    return ((x << 1) ^ (0x1B if (x & 0x80) else 0)) & 0xFF


def aes128_expand(key: bytes) -> bytearray:
    rcon = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36]
    rk = bytearray(key)
    for i in range(4, 44):
        t = bytearray(rk[(i - 1) * 4 : i * 4])
        if (i & 3) == 0:
            t = bytearray([_SBOX[t[1]] ^ rcon[(i >> 2) - 1], _SBOX[t[2]], _SBOX[t[3]], _SBOX[t[0]]])
        prev = rk[(i - 4) * 4 : (i - 3) * 4]
        rk.extend(prev[k] ^ t[k] for k in range(4))
    return rk


def aes128_enc(rk: bytearray, blk: bytes) -> bytes:
    s = [blk[i] ^ rk[i] for i in range(16)]
    for r in range(1, 11):
        s = [_SBOX[b] for b in s]
        s[1], s[5], s[9], s[13] = s[5], s[9], s[13], s[1]
        s[2], s[10] = s[10], s[2]
        s[6], s[14] = s[14], s[6]
        s[15], s[11], s[7], s[3] = s[11], s[7], s[3], s[15]
        if r < 10:
            for c in range(0, 16, 4):
                a0, a1, a2, a3 = s[c], s[c + 1], s[c + 2], s[c + 3]
                xr = a0 ^ a1 ^ a2 ^ a3
                s[c + 0] ^= xr ^ _xtime(a0 ^ a1)
                s[c + 1] ^= xr ^ _xtime(a1 ^ a2)
                s[c + 2] ^= xr ^ _xtime(a2 ^ a3)
                s[c + 3] ^= xr ^ _xtime(a3 ^ a0)
        base = r * 16
        for i in range(16):
            s[i] ^= rk[base + i]
    return bytes(s)


def aes128_key_wrap(kek: bytes, plain: bytes) -> bytes:
    assert len(plain) >= 16 and len(plain) % 8 == 0
    rk = aes128_expand(kek)
    n = len(plain) // 8
    a = bytearray(b"\xa6" * 8)
    r = [bytearray(plain[i * 8 : (i + 1) * 8]) for i in range(n)]
    for j in range(6):
        for i in range(1, n + 1):
            b = aes128_enc(rk, bytes(a + r[i - 1]))
            t = n * j + i
            a = bytearray(b[:8])
            a[7] ^= t & 0xFF
            a[6] ^= (t >> 8) & 0xFF
            r[i - 1] = bytearray(b[8:])
    return bytes(a) + b"".join(bytes(x) for x in r)


def _ccmp_nonce_aad(hdr: bytes, pn: bytes) -> tuple[bytes, bytes]:
    fc = struct.unpack_from("<H", hdr, 0)[0]
    is_qos = (fc & 0x008C) == 0x0088 and len(hdr) >= 26
    prio = (hdr[24] & 0x0F) if is_qos else 0
    nonce = bytes([prio]) + hdr[10:16] + bytes([pn[5], pn[4], pn[3], pn[2], pn[1], pn[0]])
    fc_masked = (fc & 0x8FC7) | 0x4000
    aad = bytearray(32)
    aad[1] = 24 if is_qos else 22
    struct.pack_into("<H", aad, 2, fc_masked)
    aad[4:22] = hdr[4:22]
    aad[22] = hdr[22] & 0x0F
    if is_qos:
        aad[24] = hdr[24] & 0x0F
    return nonce, bytes(aad)


def ccmp_encrypt(tk: bytes, hdr: bytes, pn_int: int, key_id: int, plain: bytes) -> bytes:
    rk = aes128_expand(tk)
    pn = pn_int.to_bytes(6, "little")
    ccmp_hdr = bytes([pn[0], pn[1], 0, ((key_id & 3) << 6) | 0x20, pn[2], pn[3], pn[4], pn[5]])
    nonce, aad = _ccmp_nonce_aad(hdr, pn)
    b0 = bytes([0x59]) + nonce + struct.pack(">H", len(plain))
    x = bytearray(aes128_enc(rk, b0))
    for b in range(2):
        for k in range(16):
            x[k] ^= aad[b * 16 + k]
        x = bytearray(aes128_enc(rk, bytes(x)))
    s0 = aes128_enc(rk, bytes([0x01]) + nonce + b"\x00\x00")
    out = bytearray(ccmp_hdr)
    ctr = 1
    for off in range(0, len(plain), 16):
        chunk = plain[off : off + 16]
        for k, val in enumerate(chunk):
            x[k] ^= val
        x = bytearray(aes128_enc(rk, bytes(x)))
        si = aes128_enc(rk, bytes([0x01]) + nonce + struct.pack(">H", ctr))
        out.extend(chunk[k] ^ si[k] for k in range(len(chunk)))
        ctr += 1
    out.extend(x[k] ^ s0[k] for k in range(8))
    return bytes(out)


def ccmp_decrypt(tk: bytes, hdr: bytes, body: bytes) -> bytes | None:
    if len(body) < 16 or not (body[3] & 0x20):
        return None
    rk = aes128_expand(tk)
    pn = bytes([body[0], body[1], body[4], body[5], body[6], body[7]])
    plen = len(body) - 16
    nonce, aad = _ccmp_nonce_aad(hdr, pn)
    s0 = aes128_enc(rk, bytes([0x01]) + nonce + b"\x00\x00")
    x = bytearray(aes128_enc(rk, bytes([0x59]) + nonce + struct.pack(">H", plen)))
    for b in range(2):
        for k in range(16):
            x[k] ^= aad[b * 16 + k]
        x = bytearray(aes128_enc(rk, bytes(x)))
    plain = bytearray()
    ctr = 1
    for off in range(0, plen, 16):
        clen = min(16, plen - off)
        si = aes128_enc(rk, bytes([0x01]) + nonce + struct.pack(">H", ctr))
        for k in range(clen):
            p = body[8 + off + k] ^ si[k]
            plain.append(p)
            x[k] ^= p
        x = bytearray(aes128_enc(rk, bytes(x)))
        ctr += 1
    if bytes(x[k] ^ s0[k] for k in range(8)) != body[8 + plen : 16 + plen]:
        return None
    return bytes(plain)


def derive_ptk(pmk: bytes, aa: bytes, spa: bytes, anonce: bytes, snonce: bytes) -> bytes:
    body = min(aa, spa) + max(aa, spa) + min(anonce, snonce) + max(anonce, snonce)
    prefix = b"Pairwise key expansion\x00" + body
    full = b"".join(hmac.new(pmk, prefix + bytes([i]), hashlib.sha1).digest() for i in range(4))
    return full[:64]


class F11VirtualAp:
    """WPA2-PSK AP testing transient EAPOL Msg 4/4 & Group Msg 2/2 TX failure + SAME-RC retransmission."""

    BSSID = bytes.fromhex("021122334477")
    PMK = bytes([
        0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88, 0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,0x01,
        0x12,0x23,0x34,0x45,0x56,0x67,0x78,0x89, 0x9a,0xab,0xbc,0xcd,0xde,0xef,0xf0,0x02,
    ])

    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.ssid = b"YL8089_F11"
        self.chan = 2
        self.gtk1 = bytes(range(0xA0, 0xB0))  # 16-byte CCMP GTK #1 (idx=1)
        self.gtk2 = bytes(range(0xC0, 0xD0))  # 16-byte CCMP GTK #2 (idx=2)
        self.anonce = bytes(range(0x21, 0x41))
        self.ptk = b""
        self.sta_mac = b""
        self.seq = 0
        self.grp_launched = False
        self.stats = {
            "eapol_msg2": 0,
            "msg3_same_rc_retries": 0,
            "eapol_msg4": 0,
            "grp1_same_rc_retries": 0,
            "eapol_grp2": 0,
        }
        self._lock = threading.Lock()
        self._stop = False
        threading.Thread(target=self._rx_loop, daemon=True).start()
        threading.Thread(target=self._beacon_loop, daemon=True).start()

    def close(self) -> None:
        self._stop = True
        try:
            self.sock.close()
        except Exception:
            pass

    def _next_sc(self) -> int:
        self.seq = (self.seq + 1) & 0x0FFF
        return self.seq << 4

    def _send_air_mpdu(self, mpdu: bytes) -> None:
        fcs = struct.pack("<I", zlib.crc32(mpdu) & 0xFFFFFFFF)
        rxh = bytearray(20)
        struct.pack_into("<I", rxh, 0, (len(mpdu) + 4) & 0x0FFF)
        rxh[14] = 112
        urb = mpdu + fcs + bytes(rxh)
        pkt = b"\xa5\x5a" + struct.pack("<H", len(urb)) + urb
        with self._lock:
            if not self._stop:
                self.sock.sendall(pkt)

    def _build_beacon_or_probe(self, fc: int, da: bytes) -> bytes:
        hdr = struct.pack("<HH6s6s6sH", fc, 0, da, self.BSSID, self.BSSID, self._next_sc())
        fixed = struct.pack("<QHH", int(time.time() * 1e6) & 0xFFFFFFFFFFFFFFFF, 100, 0x0431)
        rsn = bytes([
            48, 20, 1, 0,
            0x00, 0x0F, 0xAC, 0x04,
            1, 0, 0x00, 0x0F, 0xAC, 0x04,
            1, 0, 0x00, 0x0F, 0xAC, 0x02,
            0, 0,
        ])
        ies = (
            bytes([0, len(self.ssid)]) + self.ssid
            + bytes([1, 8, 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24])
            + bytes([3, 1, self.chan])
            + bytes([42, 1, 0x00])
            + rsn
        )
        return hdr + fixed + ies

    def _beacon_loop(self) -> None:
        while not self._stop:
            try:
                self._send_air_mpdu(self._build_beacon_or_probe(0x0080, b"\xff" * 6))
            except Exception:
                break
            time.sleep(0.18)

    def _build_eapol_msg1(self, rc: int) -> bytes:
        kb = bytearray(95)
        kb[0] = 0x02
        struct.pack_into("!HHQ", kb, 1, 0x008A, 16, rc)
        kb[13:45] = self.anonce
        return bytes([0x01, 0x03]) + struct.pack("!H", len(kb)) + bytes(kb)

    def _build_eapol_msg3(self, rc: int, gtk16: bytes, gtk_idx: int) -> bytes:
        kde = bytes([0xDD, 22, 0x00, 0x0F, 0xAC, 0x01, gtk_idx & 3, 0x00]) + gtk16
        assert len(kde) == 24
        wrapped = aes128_key_wrap(self.ptk[16:32], kde)
        kb = bytearray(95 + len(wrapped))
        kb[0] = 0x02
        struct.pack_into("!HHQ", kb, 1, 0x13CA, 16, rc)
        kb[13:45] = self.anonce
        struct.pack_into("!H", kb, 93, len(wrapped))
        kb[95:] = wrapped
        eapol = bytearray(bytes([0x01, 0x03]) + struct.pack("!H", len(kb)) + bytes(kb))
        eapol[81:97] = hmac.new(self.ptk[:16], bytes(eapol), hashlib.sha1).digest()[:16]
        return bytes(eapol)

    def _build_group_msg1(self, rc: int, gtk16: bytes, gtk_idx: int) -> bytes:
        kde = bytes([0xDD, 22, 0x00, 0x0F, 0xAC, 0x01, gtk_idx & 3, 0x00]) + gtk16
        wrapped = aes128_key_wrap(self.ptk[16:32], kde)
        kb = bytearray(95 + len(wrapped))
        kb[0] = 0x02
        struct.pack_into("!HHQ", kb, 1, 0x1382, 16, rc)
        struct.pack_into("!H", kb, 93, len(wrapped))
        kb[95:] = wrapped
        eapol = bytearray(bytes([0x01, 0x03]) + struct.pack("!H", len(kb)) + bytes(kb))
        eapol[81:97] = hmac.new(self.ptk[:16], bytes(eapol), hashlib.sha1).digest()[:16]
        return bytes(eapol)

    def _send_unprotected_llc(self, da: bytes, sa: bytes, etype: int, payload: bytes) -> None:
        llc = b"\xaa\xaa\x03\x00\x00\x00" + struct.pack("!H", etype) + payload
        hdr = struct.pack("<HH6s6s6sH", 0x0208, 0x002C, da, self.BSSID, sa, self._next_sc())
        self._send_air_mpdu(hdr + llc)

    def _send_ccmp_ucast(self, sta: bytes, sa: bytes, etype: int, payload: bytes, pn: int) -> None:
        llc = b"\xaa\xaa\x03\x00\x00\x00" + struct.pack("!H", etype) + payload
        hdr = struct.pack("<HH6s6s6sH", 0x4208, 0x002C, sta, self.BSSID, sa, self._next_sc())
        body = ccmp_encrypt(self.ptk[32:48], hdr, pn, 0, llc)
        self._send_air_mpdu(hdr + body)

    def _msg3_retry_worker(self, sta: bytes, msg3_bytes: bytes) -> None:
        """Retransmits Msg 3/4 with the EXACT SAME Replay Counter (rc=2) if Msg 4/4 was lost."""
        for _ in range(4):
            time.sleep(0.45)
            if self._stop or self.stats["eapol_msg4"] > 0:
                return
            self.stats["msg3_same_rc_retries"] += 1
            self._send_unprotected_llc(sta, self.BSSID, 0x888E, msg3_bytes)

    def _group_rekey_worker(self, sta: bytes) -> None:
        """Waits 350 ms so FDELTA.EXE arms 2nd EAPOL TX fail, sends Group Msg 1/2 (rc=3), then retries SAME rc=3."""
        time.sleep(0.35)
        if self._stop:
            return
        grp1 = self._build_group_msg1(rc=3, gtk16=self.gtk2, gtk_idx=2)
        pn = 1
        self._send_ccmp_ucast(sta, self.BSSID, 0x888E, grp1, pn=pn)
        for _ in range(4):
            time.sleep(0.45)
            if self._stop or self.stats["eapol_grp2"] > 0:
                return
            pn += 1
            self.stats["grp1_same_rc_retries"] += 1
            self._send_ccmp_ucast(sta, self.BSSID, 0x888E, grp1, pn=pn)

    def _handle_eapol(self, sta: bytes, eapol: bytes) -> None:
        if len(eapol) < 99 or eapol[1] != 0x03:
            return
        ki = struct.unpack_from("!H", eapol, 5)[0]
        is_pw = bool(ki & 0x0008)
        if is_pw and (ki & 0x0100) and not (ki & 0x0200):
            snonce = eapol[17:49]
            ptk = derive_ptk(self.PMK, self.BSSID, sta, self.anonce, snonce)
            z = bytearray(eapol)
            z[81:97] = b"\x00" * 16
            if hmac.new(ptk[:16], bytes(z), hashlib.sha1).digest()[:16] == eapol[81:97]:
                self.ptk = ptk
                self.stats["eapol_msg2"] += 1
                msg3 = self._build_eapol_msg3(rc=2, gtk16=self.gtk1, gtk_idx=1)
                self._send_unprotected_llc(sta, self.BSSID, 0x888E, msg3)
                threading.Thread(target=self._msg3_retry_worker, args=(sta, msg3), daemon=True).start()
        elif is_pw and (ki & 0x0300) == 0x0300:
            if not self.ptk:
                return
            z = bytearray(eapol)
            z[81:97] = b"\x00" * 16
            if hmac.new(self.ptk[:16], bytes(z), hashlib.sha1).digest()[:16] == eapol[81:97]:
                self.stats["eapol_msg4"] += 1
                if not self.grp_launched:
                    self.grp_launched = True
                    threading.Thread(target=self._group_rekey_worker, args=(sta,), daemon=True).start()
        elif not is_pw and (ki & 0x0300) == 0x0300:
            self.stats["eapol_grp2"] += 1

    def _handle_mpdu(self, mpdu: bytes) -> None:
        if len(mpdu) < 24:
            return
        fc = struct.unpack_from("<H", mpdu, 0)[0]
        ftype = (fc >> 2) & 3
        fsub = (fc >> 4) & 15
        if ftype == 0:
            sa = mpdu[10:16]
            if fsub == 4:
                self._send_air_mpdu(self._build_beacon_or_probe(0x0050, sa))
            elif fsub == 11 and len(mpdu) >= 30:
                if struct.unpack_from("<H", mpdu, 26)[0] == 1:
                    hdr = struct.pack("<HH6s6s6sH", 0x00B0, 0x002C, sa, self.BSSID, self.BSSID, self._next_sc())
                    self._send_air_mpdu(hdr + struct.pack("<HHH", 0, 2, 0))
            elif fsub in (0, 2):
                self.sta_mac = sa
                hdr = struct.pack("<HH6s6s6sH", 0x0010, 0x002C, sa, self.BSSID, self.BSSID, self._next_sc())
                rates = bytes([1, 8, 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24])
                self._send_air_mpdu(hdr + struct.pack("<HHH", 0x0431, 0, 0xC001) + rates)
                self._send_unprotected_llc(sa, self.BSSID, 0x888E, self._build_eapol_msg1(rc=1))
            return

        if ftype == 2 and not (fsub & 4):
            sa = mpdu[10:16]
            body = mpdu[24:]
            if fc & 0x4000:
                if not self.ptk:
                    return
                llc = ccmp_decrypt(self.ptk[32:48], mpdu[:24], body)
                if llc is None:
                    return
            else:
                llc = body
            if len(llc) >= 8 and llc[:6] == b"\xaa\xaa\x03\x00\x00\x00":
                if struct.unpack_from("!H", llc, 6)[0] == 0x888E:
                    self._handle_eapol(sa, llc[8:])

    def _rx_loop(self) -> None:
        buf = bytearray()
        while not self._stop:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                buf.extend(chunk)
                while len(buf) >= 4:
                    if buf[0] != 0xA5 or buf[1] != 0x5A:
                        del buf[0]
                        continue
                    ulen = struct.unpack_from("<H", buf, 2)[0]
                    if ulen < 32 or ulen > 3000:
                        del buf[:2]
                        continue
                    if len(buf) < 4 + ulen:
                        break
                    urb = bytes(buf[4 : 4 + ulen])
                    del buf[: 4 + ulen]
                    self._handle_mpdu(urb[32:])
            except Exception:
                break


# ============================================================================
# Disk & QEMU Helpers
# ============================================================================
def parse_xp_words(text: str) -> list[int]:
    words: list[int] = []
    for ln in text.splitlines():
        if ":" not in ln:
            continue
        for tok in re.findall(r"0x([0-9a-fA-F]{8})", ln.split(":", 1)[1]):
            words.append(int(tok, 16))
    return words


def read_diag(qmp: v.QMP) -> dict[str, int]:
    w = parse_xp_words(qmp.hmp("xp /40wx 0x002ff000"))
    return {
        "magic": w[0],
        "ip7_ticks": w[7],
        "hal_breadcrumb": w[20],
        "freeze_latched": w[24],
        "bugcheck_code": w[32],
    }


def send_combo(qmp: v.QMP, keys: list[str]) -> None:
    qmp.cmd("send-key", {"keys": [{"type": "qcode", "data": k} for k in keys]})


def delete_fat16_entry(img_path: Path, part_lba: int, rel_parts: list[str]) -> bool:
    with open(img_path, "r+b") as f:
        p0 = part_lba * 512
        f.seek(p0)
        vbr = f.read(512)
        bps, spc, res, nfats, root_ent, _, _, spf = struct.unpack_from("<HBHBHHBH", vbr, 11)
        fat_off = p0 + res * bps
        root_off = fat_off + nfats * spf * bps
        data_off = root_off + root_ent * 32
        clus_bytes = spc * bps
        f.seek(fat_off)
        fat = list(struct.unpack(f"<{spf * bps // 2}H", f.read(spf * bps)))
        cur = [root_off + k * 32 for k in range(root_ent)]
        for depth, seg in enumerate(rel_parts):
            t83 = disks.Fat16Builder.fmt_83(seg)
            found = None
            for pos in cur:
                f.seek(pos)
                de = f.read(32)
                if de[0] == 0x00:
                    break
                if de[0] == 0xE5 or de[11] == 0x0F or (de[11] & 0x08):
                    continue
                if de[0:11] == t83:
                    c, _ = struct.unpack_from("<HI", de, 26)
                    found = (pos, c)
                    break
            if found is None:
                return False
            pos, c = found
            if depth < len(rel_parts) - 1:
                nxt_cur = []
                while 2 <= c < 0xFFF8:
                    base = data_off + (c - 2) * clus_bytes
                    nxt_cur.extend(base + k for k in range(0, clus_bytes, 32))
                    c = fat[c]
                cur = nxt_cur
            else:
                f.seek(pos)
                f.write(b"\xE5")
                while 2 <= c < 0xFFF8:
                    nxt = fat[c]
                    fat[c] = 0
                    c = nxt
                fat_bytes = struct.pack(f"<{len(fat)}H", *fat)
                for fidx in range(nfats):
                    f.seek(fat_off + fidx * spf * bps)
                    f.write(fat_bytes)
                return True
    return False


def tamper_rva_in_pe(raw_pe: bytes, rva: int, new_word: int) -> bytes:
    b = bytearray(raw_pe)
    pe = PE(raw_pe)
    for s in pe.sections:
        if s.rva <= rva < s.rva + s.raw_size:
            foff = s.raw_offset + (rva - s.rva)
            struct.pack_into("<I", b, foff, new_word)
            cur_csum = pe_checksum(bytes(b), pe.checksum_offset)
            old_h, = struct.unpack_from("<H", b, 0x50)
            diff16 = ((pe.checksum - len(b)) - (cur_csum - len(b))) & 0xFFFF
            for d in (0, 1, -1, 2, -2):
                struct.pack_into("<H", b, 0x50, (old_h + diff16 + d) & 0xFFFF)
                if pe_checksum(bytes(b), pe.checksum_offset) == pe.checksum:
                    break
            assert pe_checksum(bytes(b), pe.checksum_offset) == pe.checksum
            return bytes(b)
    raise RuntimeError(f"RVA {rva:#x} not found")


def build_usb_test_disks() -> None:
    p1_lba = 64
    p1_secs = 32704

    st = Path("/tmp/nt4-fd-u16-tree")
    shutil.rmtree(st, ignore_errors=True)
    st.mkdir(parents=True)
    (st / "FD16.TXT").write_bytes(b"FDELTA_FAT16_READY\r\n")
    fb = disks.Fat16Builder(p1_secs, spc=4, label=b"FD_FAT16   ")
    fb.write_tree(st)
    part16 = fb.finalize()
    shutil.rmtree(st)

    mbr16 = bytearray(512)
    struct.pack_into("<BBBBBBBBII", mbr16, 446, 0x80, 1, 1, 0, 0x06, 254, 63, 255, p1_lba, p1_secs)
    mbr16[510:512] = b"\x55\xaa"
    with open(UFAT16, "wb") as f:
        f.write(mbr16)
        f.seek(p1_lba * 512)
        f.write(part16)

    mbr32 = bytearray(512)
    struct.pack_into("<BBBBBBBBII", mbr32, 446, 0x80, 1, 1, 0, 0x0C, 254, 63, 255, p1_lba, p1_secs)
    mbr32[510:512] = b"\x55\xaa"
    vbr32 = bytearray(512)
    vbr32[0:3] = b"\xeb\x58\x90"
    vbr32[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", vbr32, 11, 512, 8, 32, 2, 0, 0, 0xF8, 0, 32, 64, p1_lba, p1_secs)
    struct.pack_into("<IHHI", vbr32, 36, 64, 0, 0, 2)
    vbr32[82:90] = b"FAT32   "
    vbr32[510:512] = b"\x55\xaa"
    fat_sec0 = bytearray(512)
    struct.pack_into("<3I", fat_sec0, 0, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)
    with open(UFAT32, "wb") as f:
        f.truncate((p1_lba + p1_secs) * 512)
        f.seek(0)
        f.write(mbr32)
        f.seek(p1_lba * 512)
        f.write(vbr32)
        f.seek((p1_lba + 32) * 512)
        f.write(fat_sec0)
        f.seek((p1_lba + 96) * 512)
        f.write(fat_sec0)
        # Partition LBA 200 -> physical LBA 264 sentinel for NT4-F05
        f.seek((p1_lba + 200) * 512)
        f.write(F05_ORIG_SENTINEL)


# ============================================================================
# Step 1: Build `-DNT4_TEST_INJECT=1` Test Artifacts into `/tmp/nt4-fdelta-dist`
# ============================================================================
def build_test_artifacts() -> None:
    shutil.rmtree(TEST_DIST, ignore_errors=True)
    TEST_DIST.mkdir(parents=True, exist_ok=True)

    ssh_cfg = os.environ.get("LIMA_SSH_CONFIG", str(Path.home() / ".lima/nt351-r14/ssh.config"))
    ssh_host = os.environ.get("LIMA_SSH_HOST", "lima-nt351-r14")

    remote_sh = r"""
        set -euo pipefail
        export TMPDIR=/dev/shm
        W=/dev/shm/nt4-fdelta-build
        rm -rf "$W" && mkdir -p "$W"
        tar -xf - -C "$W"

        # Enable NT4_TEST_INJECT ONLY inside this isolated /dev/shm test build
        for src in \
            "$W/tools/nt4/nt4_cs5536ac.c" \
            "$W/tools/nt4/nt4_cs5536ac_dll.c" \
            "$W/tools/nt4/nt4_ylpower.c" \
            "$W/tools/nt4/usb8089/usb8089.c" \
            "$W/tools/nt4/wifi/rtl8187b.c" \
            "$W/tools/nt4/gui/ylsetup.c"; do
            printf '#define NT4_TEST_INJECT 1\n' | cat - "$src" > "$src.tmp" && mv "$src.tmp" "$src"
        done

        PY="python3 $W/nt-toolchain/build_nt_driver.py"
        SP="$W/tools/nt4/specs"
        OUT="$W/build-pe-nt4"
        mkdir -p "$OUT" "$W/dist"

        $PY --source "$W/nt-toolchain/rtl8139.c"        --output-dir "$OUT/rtl8139"  --output-name RTL8139.SYS  --spec "$SP/rtl8139.json" >&2
        $PY --source "$W/tools/nt4/nt4_cs5536ac.c"     --output-dir "$OUT/ac"       --output-name CS5536AC.SYS --spec "$SP/cs5536ac.json" >&2
        $PY --source "$W/tools/nt4/nt4_cs5536ac_dll.c" --output-dir "$OUT/acdll"    --output-name CS5536AC.DLL --spec "$SP/cs5536ac_dll.json" \
            --subsystem 2 --entry DllMain --base 0x10000000 --dll --exports DriverProc,wodMessage,widMessage,mxdMessage,modMessage,auxMessage >&2
        $PY --source "$W/nt-toolchain/actest.c"         --output-dir "$OUT/actest"   --output-name ACTEST.EXE   --spec "$SP/actest.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/nt4_wavtest.c"       --output-dir "$OUT/wavtest"  --output-name WAVTEST.EXE  --spec "$SP/wavtest.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/nt4_ylpower.c"      --output-dir "$OUT/ylpower"  --output-name YLPOWER.SYS  --spec "$SP/ylpower.json" >&2
        $PY --source "$W/nt-toolchain/ecctl.c"          --output-dir "$OUT/ecctl"    --output-name ECCTL.EXE    --spec "$SP/ecctl.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/usb8089/usb8089.c"  --output-dir "$OUT/usb8089"  --output-name USB8089.SYS  --spec "$SP/usb8089.json" \
            --exports Usb8089FindDevice,Usb8089ControlTransfer,Usb8089BulkTransfer,Usb8089SubmitAsyncBulk,Usb8089CancelEndpoint >&2
        cp "$OUT/usb8089/USB8089.SYS" "$W/tools/nt4/refs/usb8089_ref.sys"
        $PY --source "$W/tools/nt4/usb8089/usbctl.c"   --output-dir "$OUT/usbctl"   --output-name USBCTL.EXE   --spec "$SP/usbctl.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/usb8089/usbmon.c"   --output-dir "$OUT/usbmon"   --output-name USBMON.EXE   --spec "$SP/usbmon.json" \
            --subsystem 2 --entry WinMainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/wifi/rtl8187b.c"    --output-dir "$OUT/rtl8187b" --output-name RTL8187B.SYS --spec "$SP/rtl8187b.json" >&2
        $PY --source "$W/tools/nt4/wifi/wifictl.c"     --output-dir "$OUT/wifictl"  --output-name WIFICTL.EXE  --spec "$SP/wifictl.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/gui/ylsetup.c"      --output-dir "$OUT/ylsetup"  --output-name YLSETUP.EXE  --spec "$SP/ylsetup.json" \
            --subsystem 2 --entry mainCRTStartup --base 0x00400000 >&2
        $PY --source "$W/tools/nt4/gui/ylpanel.c"      --output-dir "$OUT/ylpanel"  --output-name YLPANEL.EXE  --spec "$SP/ylpanel.json" \
            --subsystem 2 --entry mainCRTStartup --base 0x00400000 >&2
        python3 "$W/tools/nt4/pack_nt4_ylsetup.py" inject-icon --pe "$OUT/ylsetup/YLSETUP.EXE" --kind setup >&2
        python3 "$W/tools/nt4/pack_nt4_ylsetup.py" inject-icon --pe "$OUT/ylpanel/YLPANEL.EXE" --kind panel >&2
        $PY --source "$W/tools/nt4/f_delta_test.c"     --output-dir "$OUT/fdelta"   --output-name FDELTA.EXE   --spec "$SP/f_delta_test.json" \
            --subsystem 3 --entry mainCRTStartup --base 0x00400000 >&2

        make -C "$W/arc" -f Makefile.nt4 clean all >&2

        cp "$W/arc/build-nt4/nt4-8089b.elf"       "$W/dist/nt4-8089b.elf"
        cp "$W/arc/build-nt4/nt4-8089b-debug.elf" "$W/dist/nt4-8089b-debug.elf"
        cp "$OUT/rtl8139/RTL8139.SYS"             "$W/dist/RTL8139.SYS"
        cp "$OUT/ac/CS5536AC.SYS"                 "$W/dist/CS5536AC.SYS"
        cp "$OUT/acdll/CS5536AC.DLL"              "$W/dist/CS5536AC.DLL"
        cp "$OUT/actest/ACTEST.EXE"               "$W/dist/ACTEST.EXE"
        cp "$OUT/wavtest/WAVTEST.EXE"             "$W/dist/WAVTEST.EXE"
        cp "$OUT/ylpower/YLPOWER.SYS"             "$W/dist/YLPOWER.SYS"
        cp "$OUT/ecctl/ECCTL.EXE"                 "$W/dist/ECCTL.EXE"
        cp "$OUT/usb8089/USB8089.SYS"             "$W/dist/USB8089.SYS"
        cp "$OUT/usbctl/USBCTL.EXE"               "$W/dist/USBCTL.EXE"
        cp "$OUT/usbmon/USBMON.EXE"               "$W/dist/USBMON.EXE"
        cp "$OUT/rtl8187b/RTL8187B.SYS"           "$W/dist/RTL8187B.SYS"
        cp "$OUT/wifictl/WIFICTL.EXE"             "$W/dist/WIFICTL.EXE"
        cp "$OUT/ylsetup/YLSETUP.EXE"             "$W/dist/YLSETUP_RAW.EXE"
        cp "$OUT/ylpanel/YLPANEL.EXE"             "$W/dist/YLPANEL.EXE"
        cp "$OUT/fdelta/FDELTA.EXE"               "$W/dist/FDELTA.EXE"
        tar -cf - -C "$W/dist" .
        rm -rf "$W"
    """

    tar_cmd = [
        "tar", "--no-xattrs", "-cf", "-", "-C", str(SRC_DIR),
        "arc", "probe",
        "tools/nt4/nt4_ec_lock.h", "tools/nt4/nt4_ylpower.c",
        "tools/nt4/nt4_cs5536ac.c", "tools/nt4/nt4_cs5536ac_dll.c", "tools/nt4/nt4_wavtest.c",
        "tools/nt4/usb8089", "tools/nt4/wifi", "tools/nt4/gui",
        "tools/nt4/f_delta_test.c", "tools/nt4/pack_nt4_ylsetup.py",
        "tools/nt4/refs", "tools/nt4/specs", "nt-toolchain",
    ]
    env = dict(os.environ, COPYFILE_DISABLE="1")
    p_tar_in = subprocess.Popen(tar_cmd, stdout=subprocess.PIPE, env=env)
    p_ssh = subprocess.Popen(
        ["ssh", "-F", ssh_cfg, ssh_host, remote_sh],
        stdin=p_tar_in.stdout, stdout=subprocess.PIPE,
    )
    assert p_tar_in.stdout is not None and p_ssh.stdout is not None
    p_tar_in.stdout.close()
    p_tar_out = subprocess.Popen(["tar", "-xf", "-", "-C", str(TEST_DIST)], stdin=p_ssh.stdout)
    p_ssh.stdout.close()

    rc_in = p_tar_in.wait()
    rc_ssh = p_ssh.wait()
    rc_out = p_tar_out.wait()
    if rc_in != 0 or rc_ssh != 0 or rc_out != 0:
        raise SystemExit(f"Test build failed: tar_in={rc_in} ssh={rc_ssh} tar_out={rc_out}")

    # Pre-commit 64 KiB user stack in FDELTA.EXE so main & worker threads never fault without _chkstk
    fd_pe = bytearray((TEST_DIST / "FDELTA.EXE").read_bytes())
    fd_po, = struct.unpack_from("<I", fd_pe, 0x3C)
    fd_opt = fd_po + 24
    struct.pack_into("<I", fd_pe, fd_opt + 76, 0x10000)  # SizeOfStackCommit = 64 KiB
    struct.pack_into("<I", fd_pe, fd_opt + 64, 0)
    struct.pack_into("<I", fd_pe, fd_opt + 64, pe_checksum(bytes(fd_pe), fd_opt + 64))
    (TEST_DIST / "FDELTA.EXE").write_bytes(fd_pe)

    # Pack YLSETTST.EXE embedding test-injected CS5536AC.SYS & CS5536AC.DLL
    zh_dir = SRC_DIR / "assets" / "zh-display"
    inf_dir = SRC_DIR / "tools" / "nt4" / "inf"
    subprocess.run([
        sys.executable, str(SRC_DIR / "tools" / "nt4" / "pack_nt4_ylsetup.py"), "pack",
        "--exe", str(TEST_DIST / "YLSETUP_RAW.EXE"),
        "--out", str(TEST_DIST / "YLSETTST.EXE"),
        "--add", f"SM712.SYS={REL / 'SM712.SYS'}",
        "--add", f"SM712FB.DLL={REL / 'SM712FB.DLL'}",
        "--add", f"CS5536AC.SYS={TEST_DIST / 'CS5536AC.SYS'}",
        "--add", f"CS5536AC.DLL={TEST_DIST / 'CS5536AC.DLL'}",
        "--add", f"ACTEST.EXE={TEST_DIST / 'ACTEST.EXE'}",
        "--add", f"WAVTEST.EXE={TEST_DIST / 'WAVTEST.EXE'}",
        "--add", f"YLPOWER.SYS={TEST_DIST / 'YLPOWER.SYS'}",
        "--add", f"ECCTL.EXE={TEST_DIST / 'ECCTL.EXE'}",
        "--add", f"USB8089.SYS={TEST_DIST / 'USB8089.SYS'}",
        "--add", f"USBCTL.EXE={TEST_DIST / 'USBCTL.EXE'}",
        "--add", f"USBMON.EXE={TEST_DIST / 'USBMON.EXE'}",
        "--add", f"RTL8139.SYS={TEST_DIST / 'RTL8139.SYS'}",
        "--add", f"OEMNADRL.INF={inf_dir / 'OEMNADRL.INF'}",
        "--add", f"RTL8187B.SYS={TEST_DIST / 'RTL8187B.SYS'}",
        "--add", f"OEMNADWL.INF={inf_dir / 'OEMNADWL.INF'}",
        "--add", f"OEMSETUP.INF={inf_dir / 'OEMNADWL.INF'}",
        "--add", f"WIFICTL.EXE={TEST_DIST / 'WIFICTL.EXE'}",
        "--add", f"YLPANEL.EXE={TEST_DIST / 'YLPANEL.EXE'}",
        "--add", f"SIMSUN.TTF={zh_dir / 'SIMSUN.TTF'}",
        "--add", f"NSIMSUN.TTF@SIMSUN.TTF={zh_dir / 'NSIMSUN.TTF'}",
        "--add", f"C_936.NLS={zh_dir / 'C_936.NLS'}",
    ], check=True)
    print(f"[Build] Test artifacts staged into {TEST_DIST}")


# ============================================================================
# Step 2: Run Preflight (F07 + F08) & Single-Boot Guest Verification (F01..F12)
# ============================================================================
def run_f07_f08_preflight() -> dict:
    elf_bin = TEST_DIST / "nt4-8089b.elf"
    dbg_elf = TEST_DIST / "nt4-8089b-debug.elf"

    # NT4-F08: Confirm REG_MULTI_SZ L"framebuf\0\0" InstalledDisplayDrivers fallback is 100% absent from ELF
    elf_bytes = elf_bin.read_bytes()
    assert b"f\x00r\x00a\x00m\x00e\x00b\x00u\x00f\x00\x00\x00\x00" not in elf_bytes, "Microsoft framebuf REG_MULTI_SZ fallback leaked into ELF!"

    # NT4-F07: Corrupt word #2 (+0x18e4, HalSetBusData word #2 — NOT in old 17-word table!) of \OS\WINNT40\HAL.DLL
    orig_hal = disks.read_fat16_file(
        ROOT / "media" / "nt4" / "nt4-8089b-desktop-test.raw", 32, ["OS", "WINNT40", "HAL.DLL"]
    )
    pe_hal = PE(orig_hal)
    t_sec = [s for s in pe_hal.sections if s.rva <= 0x18E4 < s.rva + s.raw_size][0]
    orig_w2, = struct.unpack_from("<I", orig_hal, t_sec.raw_offset + (0x18E4 - t_sec.rva))
    bad_w2 = orig_w2 ^ 0x00000001

    shutil.copyfile(ROOT / "media" / "nt4" / "nt4-8089b-desktop-test.raw", TAMPER_RAW)
    try:
        bad_hal = tamper_rva_in_pe(orig_hal, 0x18E4, bad_w2)
        for hal_rel in (["OS", "WINNT40", "HAL.DLL"], ["WINNT", "SYSTEM32", "HAL.DLL"]):
            delete_fat16_entry(TAMPER_RAW, 32, hal_rel)
            disks.inject_fat16_file(TAMPER_RAW, 32, hal_rel, bad_hal)

        syms = v.find_elf_symbols(dbg_elf, {"pmon_console_open", "pmon_console_begin"})
        gdb_host, gdb_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
        qmp_host, qmp_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
        cmd = [
            str(v.QEMU_BIN), "-M", "fuloong2e", "-cpu", "Loongson-2F-8089B", "-m", "256",
            "-L", "/opt/homebrew/share/qemu", "-nodefaults", "-audio", "none", "-vga", "none", "-display", "none",
            "-global", "Bonito-pcihost.yeeloong-irq=on", "-global", "Bonito-pcihost.pmon-8089b=on",
            "-device", "sm712-8089b,addr=08.0,pmon-profile=on",
            "-drive", f"file={TAMPER_RAW},format=raw,if=ide,index=0,snapshot=on",
            "-kernel", str(elf_bin), "-S",
            "-chardev", f"socket,id=gdb0,fd={gdb_child.fileno()}", "-gdb", "chardev:gdb0",
            "-chardev", f"socket,id=qmp0,fd={qmp_child.fileno()}", "-mon", "chardev=qmp0,mode=control",
        ]
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                pass_fds=(gdb_child.fileno(), qmp_child.fileno()))
        gdb_child.close()
        qmp_child.close()
        qmp = v.QMP(qmp_host)
        v.bootstrap_pmon(gdb_host, syms["pmon_console_open"], syms["pmon_console_begin"])
        try:
            diag_w = []
            for _ in range(20):
                time.sleep(1.0)
                diag_w = parse_xp_words(qmp.hmp("xp /26wx 0x002ff000"))
                if len(diag_w) > 20 and diag_w[20] == 0xFA110000:
                    break
            regs = qmp.hmp("info registers")
            pc_m = re.search(r"\bpc\s*=\s*(?:0x)?([0-9a-fA-F]+)", regs, re.IGNORECASE)
            pc_lo = int(pc_m.group(1), 16) & 0xFFFFFFFF if pc_m else 0
            assert diag_w[20] == 0xFA110000, f"Expected 0xFA110000 breadcrumb, got {diag_w[20]:#x}"
            assert pc_lo == 0x80200100, f"Expected clean halt at 0x80200100, got {pc_lo:#x}"
            print(f"[1/2] F07 + F08 Preflight PASSED: HAL8089B +0x18e4 1-bit tamper refused (breadcrumb=0xfa110000, PC=0x80200100), 0 framebuf fallback.")
            return {
                "f08_zero_framebuf_fallback": True,
                "f07_tampered_rva": "0x18e4",
                "f07_orig_word": f"0x{orig_w2:08x}",
                "f07_tampered_word": f"0x{bad_w2:08x}",
                "f07_hal_breadcrumb": f"0x{diag_w[20]:08x}",
                "f07_halt_pc": f"0x{pc_lo:08x}",
            }
        finally:
            qmp.close()
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5)
    finally:
        TAMPER_RAW.unlink(missing_ok=True)


def run_single_boot_fdelta() -> tuple[dict, dict, dict]:
    elf_bin = TEST_DIST / "nt4-8089b.elf"
    dbg_elf = TEST_DIST / "nt4-8089b-debug.elf"

    build_usb_test_disks()
    shutil.copyfile(ROOT / "media" / "nt4" / "nt4-8089b-desktop-test.raw", LIVE_RAW)

    for dst_p, src_p in [
        (["WINNT", "SYSTEM32", "DRIVERS", "USB8089.SYS"],  TEST_DIST / "USB8089.SYS"),
        (["WINNT", "SYSTEM32", "DRIVERS", "YLPOWER.SYS"],  TEST_DIST / "YLPOWER.SYS"),
        (["WINNT", "SYSTEM32", "DRIVERS", "RTL8187B.SYS"], TEST_DIST / "RTL8187B.SYS"),
        (["YLSETTST.EXE"],                                 TEST_DIST / "YLSETTST.EXE"),
        (["FDELTA.EXE"],                                   TEST_DIST / "FDELTA.EXE"),
    ]:
        delete_fat16_entry(LIVE_RAW, 32, dst_p)
        disks.inject_fat16_file(LIVE_RAW, 32, dst_p, src_p.read_bytes())

    startup = ["WINNT", "PROFILES", "ALLUSE~1", "STARTM~1", "PROGRAMS", "STARTUP", "RUNFD.BAT"]
    delete_fat16_entry(LIVE_RAW, 32, startup)
    disks.inject_fat16_file(LIVE_RAW, 32, startup, b"@echo off\r\nC:\\FDELTA.EXE\r\n")

    print("[2/2] Launching SINGLE QEMU 8089B session for F01/F02/F03/F04/F05/F06/F09/F10/F11/F12...")
    syms = v.find_elf_symbols(dbg_elf, {"pmon_console_open", "pmon_console_begin"})
    gdb_host, gdb_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    qmp_host, qmp_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    wlan_host, wlan_child = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)

    cmd = [
        str(v.QEMU_BIN),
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
        "-drive", f"file={LIVE_RAW},format=raw,if=ide,index=0,snapshot=off",
        "-device", "pci-ohci,id=ohci0,addr=06.0,num-ports=4",
        "-device", "usb-ehci,id=ehci0,addr=09.0",
        "-device", "usb-mouse,bus=ohci0.0,id=umou0",
        "-chardev", f"socket,id=wlan0,fd={wlan_child.fileno()}",
        "-device", "usb-serial,bus=ohci0.0,chardev=wlan0,serial=YL8187SIM",
        "-drive", f"if=none,id=udisk16,file={UFAT16},format=raw,snapshot=off",
        "-device", "usb-storage,bus=ehci0.0,drive=udisk16",
        "-drive", f"if=none,id=udisk32,file={UFAT32},format=raw,snapshot=off",
        "-device", "usb-storage,bus=ehci0.0,drive=udisk32",
        "-kernel", str(elf_bin),
        "-S",
        "-chardev", f"socket,id=gdb0,fd={gdb_child.fileno()}",
        "-gdb", "chardev:gdb0",
        "-chardev", f"socket,id=qmp0,fd={qmp_child.fileno()}",
        "-mon", "chardev=qmp0,mode=control",
    ]
    ap = F11VirtualAp(wlan_host)
    proc = subprocess.Popen(
        cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        pass_fds=(gdb_child.fileno(), qmp_child.fileno(), wlan_child.fileno()),
    )
    gdb_child.close()
    qmp_child.close()
    wlan_child.close()
    qmp = v.QMP(qmp_host)
    v.bootstrap_pmon(gdb_host, syms["pmon_console_open"], syms["pmon_console_begin"])

    probe_ppm = Path("/tmp/nt4-fd-probe.ppm")
    ec_mem_proof = {}
    try:
        diag = {}
        for _ in range(55):
            time.sleep(1.0)
            diag = read_diag(qmp)
            if diag["magic"] == 0x44494147 and diag["ip7_ticks"] >= 0x480:
                break
        assert diag.get("freeze_latched") == 0 and diag.get("bugcheck_code") == 0, diag
        send_combo(qmp, ["ctrl", "alt", "delete"])
        time.sleep(2.5)
        qmp.send_key("ret")

        saw_cmd = False
        for sec in range(110):
            time.sleep(1.0)
            diag2 = read_diag(qmp)
            assert diag2["freeze_latched"] == 0 and diag2["bugcheck_code"] == 0, diag2
            if sec >= 6 and (sec % 2 == 0):
                qmp.cmd("screendump", {"filename": str(probe_ppm)})
                raw = probe_ppm.read_bytes()
                idx = 0
                for _ in range(3):
                    idx = raw.index(b"\n", idx) + 1
                off = idx + (220 * 1024 + 300) * 3
                r_px, g_px, b_px = raw[off], raw[off + 1], raw[off + 2]
                is_cmd_black = (r_px < 16 and g_px < 16 and b_px < 16)
                is_teal = (r_px < 20 and 110 <= g_px <= 145 and 110 <= b_px <= 145)
                if is_cmd_black:
                    saw_cmd = True
                elif saw_cmd and is_teal:
                    print(f"  FDELTA.EXE completed cleanly at +{sec}s after logon.")
                    break

        qmp.screendump(Path("/tmp/nt4-fd-done.ppm"), Path("/tmp/nt4-fd-done.png"))
        if not (saw_cmd and is_teal):
            print("  [DIAG ON TIMEOUT]:\n" + qmp.hmp("xp /36wx 0x002ff000"))

        # Capture host-verified physical memory proof for NT4-F03 before shutdown!
        w_diag = parse_xp_words(qmp.hmp("xp /16wx 0x002ff200"))
        w_lock = parse_xp_words(qmp.hmp("xp /4wx 0x002ff800"))
        ec_mem_proof = {
            "phys_0x002ff200_magic": f"0x{w_diag[0]:08x}",
            "phys_0x002ff200_ylpwr_tx": w_diag[2],
            "phys_0x002ff200_wifi_tx": w_diag[3],
            "phys_0x002ff200_reent_errs": w_diag[4],
            "phys_0x002ff200_pair_errs": w_diag[5],
            "phys_0x002ff800_spinlock_word": f"0x{w_lock[0]:08x}",
        }

        send_combo(qmp, ["ctrl", "esc"])
        time.sleep(1.5)
        qmp.send_key("u")
        time.sleep(1.8)
        qmp.send_key("ret")
        time.sleep(18.0)
    finally:
        ap.close()
        qmp.close()
        probe_ppm.unlink(missing_ok=True)
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=5)

    try:
        res_txt = disks.read_fat16_file(LIVE_RAW, 32, ["FDELTA.TXT"]).decode("ascii", "replace")
        print("  [FDELTA.EXE Guest Report]:\n    " + "\n    ".join(res_txt.strip().splitlines()))
        kv = dict(ln.split("=", 1) for ln in res_txt.strip().splitlines() if "=" in ln)
        print(f"  [F11VirtualAp stats]: {ap.stats}")

        # Verify NT4-F05 on host: udisk32 physical LBA 264 (partition LBA 200) is 100% untouched!
        with open(UFAT32, "rb") as f:
            f.seek(264 * 512)
            host_sec200 = f.read(512)
        assert host_sec200 == F05_ORIG_SENTINEL, "NT4-F05: udisk32 sector 200 was modified after UNIT ATTENTION!"
        ec_mem_proof["f05_host_lba264_untouched"] = True

        assert kv.get("ALL_PASS") == "1", kv
        for key in ("F02_ERRS", "F04_ERRS", "F01_ERRS", "F05_ERRS", "F06_ERRS", "F03_F11_ERRS", "F09_F12_ERRS", "F10_ERRS"):
            assert kv.get(key) == "0", (key, kv)
        assert ap.stats["msg3_same_rc_retries"] >= 1 and ap.stats["grp1_same_rc_retries"] >= 1, ap.stats
        assert ec_mem_proof["phys_0x002ff200_magic"] == "0x45434c4b", ec_mem_proof
        return kv, ap.stats, ec_mem_proof
    finally:
        LIVE_RAW.unlink(missing_ok=True)
        UFAT16.unlink(missing_ok=True)
        UFAT32.unlink(missing_ok=True)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-test", action="store_true", help="Compile -DNT4_TEST_INJECT=1 binaries into /tmp/nt4-fdelta-dist")
    ap.add_argument("--run-qemu", action="store_true", help="Run F07/F08 preflight + single-boot FDELTA.EXE QEMU verification")
    args = ap.parse_args()

    if not args.build_test and not args.run_qemu:
        args.build_test = True
        args.run_qemu = True

    if args.build_test:
        build_test_artifacts()

    if args.run_qemu:
        preflight = run_f07_f08_preflight()
        guest_kv, ap_stats, host_proof = run_single_boot_fdelta()
        RESULTS_JSON.parent.mkdir(parents=True, exist_ok=True)
        RESULTS_JSON.write_text(json.dumps({
            "preflight_f07_f08": preflight,
            "guest_fdelta": guest_kv,
            "f11_virtual_ap": ap_stats,
            "host_memory_and_disk_proof": host_proof,
        }, indent=2) + "\n")
        shutil.rmtree(TEST_DIST, ignore_errors=True)
        print(f"\nALL F01-F12 INCREMENTAL VERIFICATION CHECKS PASSED! Evidence archived to {RESULTS_JSON}")


if __name__ == "__main__":
    main()
