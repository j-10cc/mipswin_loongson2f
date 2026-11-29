#!/usr/bin/env python3
import socket, struct, sys

SOCK = sys.argv[1]
OPEN_PC = int(sys.argv[2], 0)
BEGIN_PC = int(sys.argv[3], 0)

def s64(v):
    return (0xffffffff00000000 | (v & 0xffffffff)) if (v & 0x80000000) else (v & 0xffffffff)

class RSP:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(15.0)
        self.s.connect(path)
    def send(self, body):
        b = body.encode() if isinstance(body, str) else body
        ck = sum(b) & 0xff
        self.s.sendall(b'$' + b + f'#{ck:02x}'.encode())
        buf = b''
        while b'$' not in buf:
            buf += self.s.recv(4096)
        buf = buf[buf.index(b'$')+1:]
        while b'#' not in buf or len(buf) < buf.index(b'#') + 3:
            buf += self.s.recv(4096)
        idx = buf.index(b'#')
        resp = buf[:idx].decode('latin1')
        self.s.sendall(b'+')
        return resp
    def read_reg(self, idx):
        r = self.send(f'p{idx:x}')
        return struct.unpack('<Q', bytes.fromhex(r))[0]
    def write_reg(self, idx, val):
        h = struct.pack('<Q', val & 0xffffffffffffffff).hex()
        assert self.send(f'P{idx:x}={h}') == 'OK'
    def write_mem(self, addr, data):
        assert self.send(f'M{addr:x},{len(data):x}:{data.hex()}') == 'OK'
    def until(self, pc):
        a = s64(pc)
        assert self.send(f'Z1,{a:x},4') == 'OK'
        stop = self.send('c')
        assert self.send(f'z1,{a:x},4') == 'OK'
        cur = self.read_reg(37) & 0xffffffff
        assert cur == (pc & 0xffffffff), f'expected {pc:#x}, got {cur:#x} (stop={stop})'
    def detach(self):
        self.send('D')
        self.s.close()

rsp = RSP(SOCK)
pc0 = rsp.read_reg(37)
print(f'Initial PC={pc0:#x}')
assert (pc0 & 0xffffffff) == 0x80200000
rsp.write_mem(s64(0xafffe000), struct.pack('<2I', 0xafffe020, 0))
rsp.write_mem(s64(0xafffe020), b'memsize=256\0')
for idx, val in [(32, 0x24000000), (6, 0xafffe000), (7, 0x800a6f28), (29, 0xafffe800), (31, 0x8006b508)]:
    rsp.write_reg(idx, s64(val))
rsp.until(OPEN_PC)
ret = rsp.read_reg(31) & 0xffffffff
print(f'Hit pmon_console_open, ra={ret:#x}')
rsp.write_reg(4, s64(0xb4010040))
rsp.write_reg(37, s64(BEGIN_PC))
rsp.until(ret)
rsp.write_reg(2, 0)
rsp.detach()
print('Bootstrapped and detached cleanly!')
