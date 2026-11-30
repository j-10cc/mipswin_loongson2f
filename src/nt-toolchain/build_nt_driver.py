#!/usr/bin/env python3
"""General NT 3.51 MIPS kernel driver builder supporting multiple import DLLs."""
import argparse, json, struct, subprocess
from pathlib import Path
from pe import PE, pe_checksum

BASE = 0x10000

def align(n, a=4096):
    return (n + a - 1) & -a

class ELF:
    def __init__(self, path):
        self.data = Path(path).read_bytes()
        d = self.data
        assert d[:6] == b'\x7fELF\x01\x01'
        shoff = struct.unpack_from('<I', d, 32)[0]
        size, num, strings = struct.unpack_from('<HHH', d, 46)
        self.sections = [struct.unpack_from('<10I', d, shoff + i * size) for i in range(num)]
        stringdata = self.content(self.sections[strings])
        self.named = {}
        for s in self.sections:
            self.named[self.string(stringdata, s[0])] = s
        sy = self.named['.symtab']
        symstrs = self.content(self.sections[sy[6]])
        self.symbols = []
        for off in range(sy[4], sy[4] + sy[5], 16):
            name, value, sz, info, other, section = struct.unpack_from('<IIIBBH', d, off)
            self.symbols.append((self.string(symstrs, name), value, sz, info, section))

    def content(self, s):
        return self.data[s[4]:s[4] + s[5]]

    @staticmethod
    def string(d, n):
        return d[n:d.index(0, n)].decode()

    def relocs(self):
        for s in self.sections:
            if s[1] != 9 or not (self.sections[s[7]][2] & 2):
                continue
            data = self.content(s)
            yield [(off, info & 255, info >> 8) for off, info in struct.iter_unpack('<II', data)]

def relocation_blocks(entries):
    pages = {}
    for rva, kind, extra in entries:
        page = rva & ~4095
        slots = pages.setdefault(page, [])
        slots.append((kind << 12) | (rva & 4095))
        if extra is not None:
            slots.append(extra & 65535)
    result = b''
    for page, slots in sorted(pages.items()):
        if len(slots) % 2:
            slots.append(0)
        result += struct.pack('<II' + 'H' * len(slots), page, 8 + len(slots) * 2, *slots)
    return result

def rebase(blob, entries, delta):
    b = bytearray(blob)
    for rva, kind, extra in entries:
        if kind == 3:
            struct.pack_into('<I', b, rva, (struct.unpack_from('<I', b, rva)[0] + delta) & 0xffffffff)
        elif kind == 5:
            w = struct.unpack_from('<I', b, rva)[0]
            struct.pack_into('<I', b, rva, (w & 0xfc000000) | (((w & 0x3ffffff) + (delta >> 2)) & 0x3ffffff))
        elif kind in (2, 4):
            w = struct.unpack_from('<H', b, rva)[0]
            v = w + delta if kind == 2 else ((w << 16) + extra + delta + 0x8000) >> 16
            struct.pack_into('<H', b, rva, v & 65535)
        else:
            raise ValueError(kind)
    return b

def build_icon_rsrc(kind, rsrc_rva):
    """Builds a valid PE32 .rsrc section containing a 32x32 16-color NT 3.51 icon (ID=1)."""
    pal = [
        (0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0),
        (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
        (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
        (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255),
    ]
    px = [[-1] * 32 for _ in range(32)]
    if kind == 'setup':
        # Classic NT 3.51 Setup: 3D CRT monitor (top-left) + 3.5" blue floppy disk (bottom-right)
        for y in range(2, 22):
            for x in range(2, 24):
                px[y][x] = 0 if (y in (2, 21) or x in (2, 23)) else (15 if (y == 3 or x == 3) else 7)
        for y in range(5, 18):
            for x in range(5, 21):
                px[y][x] = 0 if (y == 5 or x == 5) else 6
        # Gold chip / lightning emblem on screen
        for y in range(8, 15):
            for x in range(9, 17):
                px[y][x] = 11 if (x + y) % 2 == 0 else 3
        for y in range(22, 25):
            for x in range(9, 17):
                px[y][x] = 8
        for x in range(6, 20):
            px[25][x] = 7; px[26][x] = 0
        # 3.5" Floppy disk overlay (x=14..29, y=13..29)
        for y in range(13, 30):
            for x in range(14, 30):
                if y == 13 and x == 29: continue
                px[y][x] = 0 if (y in (13, 29) or x in (14, 29)) else (12 if y < 22 else 4)
        for y in range(14, 20):
            for x in range(18, 26):
                px[y][x] = 7 if x != 23 else 0
        for y in range(22, 29):
            for x in range(17, 27):
                px[y][x] = 15 if y != 24 else 8
    else:
        # Classic NT 3.51 Laptop + Control Panel Sliders icon
        for y in range(3, 20):
            for x in range(4, 28):
                px[y][x] = 0 if (y in (3, 19) or x in (4, 27)) else (15 if (y == 4 or x == 5) else 7)
        for y in range(6, 17):
            for x in range(7, 25):
                px[y][x] = 4 if y < 9 else 6
        # Mini slider bars inside laptop screen
        for row_y, knob_x in [(10, 14), (13, 19), (15, 11)]:
            for x in range(9, 23):
                px[row_y][x] = 15
            px[row_y - 1][knob_x] = 11; px[row_y][knob_x] = 11; px[row_y + 1][knob_x] = 11
        # Angled 3D keyboard base (y=20..28)
        for dy in range(9):
            y = 20 + dy
            xl = max(1, 4 - dy // 2)
            xr = min(30, 27 + dy // 2)
            for x in range(xl, xr + 1):
                if y >= 27 or x in (xl, xr):
                    px[y][x] = 0 if y == 28 or x in (xl, xr) else 8
                else:
                    px[y][x] = 15 if dy == 0 else (8 if (x + y) % 2 == 0 and 22 <= y <= 25 and xl + 2 < x < xr - 2 else 7)
        px[26][25] = 10; px[26][26] = 10  # Green power LED

    xor_bits = bytearray()
    and_bits = bytearray()
    for y in range(31, -1, -1):
        for x in range(0, 32, 2):
            c0 = 0 if px[y][x] < 0 else px[y][x]
            c1 = 0 if px[y][x + 1] < 0 else px[y][x + 1]
            xor_bits.append(((c0 & 15) << 4) | (c1 & 15))
        mask_row = 0
        for x in range(32):
            if px[y][x] < 0:
                mask_row |= (1 << (31 - x))
        and_bits += struct.pack('>I', mask_row)

    dib = struct.pack('<IIIHHIIIIII', 40, 32, 64, 1, 4, 0, 640, 0, 0, 16, 16)
    for r, g, b in pal:
        dib += struct.pack('<BBBB', b, g, r, 0)
    dib += bytes(xor_bits) + bytes(and_bits)
    assert len(dib) == 744
    grp = struct.pack('<HHHBBBBHHIH', 0, 1, 1, 32, 32, 16, 0, 1, 4, len(dib), 1)
    assert len(grp) == 20

    rsrc = bytearray()
    rsrc += struct.pack('<IIHHHH', 0, 0, 0, 0, 0, 2)
    rsrc += struct.pack('<II', 3, 0x80000020)
    rsrc += struct.pack('<II', 14, 0x80000038)
    rsrc += struct.pack('<IIHHHHII', 0, 0, 0, 0, 0, 1, 1, 0x80000050)
    rsrc += struct.pack('<IIHHHHII', 0, 0, 0, 0, 0, 1, 1, 0x80000068)
    rsrc += struct.pack('<IIHHHHII', 0, 0, 0, 0, 0, 1, 0, 0x00000080)
    rsrc += struct.pack('<IIHHHHII', 0, 0, 0, 0, 0, 1, 0, 0x00000090)
    rsrc += struct.pack('<IIII', rsrc_rva + 0xA0, len(dib), 0, 0)
    rsrc += struct.pack('<IIII', rsrc_rva + 0xA0 + len(dib), len(grp), 0, 0)
    assert len(rsrc) == 0xA0
    rsrc += dib + grp
    return bytes(rsrc)

def build_driver(source, out_dir, out_name, import_spec, subsystem=1, entry_sym='DriverEntry',
                 image_base=0x10000, is_dll=False, export_names=None, icon_kind=None):
    """import_spec: list of (dll_name, ref_pe_path, [func_names])"""
    BASE = image_base
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    commands = []

    def run(*cmd):
        result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        commands.append({'argv': list(cmd), 'exit': result.returncode,
                         'output': result.stdout.decode(errors='replace')})
        if result.returncode:
            raise RuntimeError(result.stdout.decode(errors='replace'))
        return result.stdout

    flags = [
        '-EL', '-mips3', '-mabi=32', '-msoft-float', '-G0', '-mno-abicalls',
        '-fno-pic', '-fno-pie', '-O1', '-fno-inline', '-fno-jump-tables',
        '-fno-shrink-wrap', '-fno-shrink-wrap-separate', '-fno-delayed-branch',
        '-ffreestanding', '-fno-stack-protector', '-fno-unwind-tables',
        '-fno-asynchronous-unwind-tables', '-Wall', '-Wextra', '-Werror',
        '-Wa,-mfix-loongson2f-nop',
    ]

    all_imports = []
    imports_s = '.set noreorder\n.set noat\n.text\n'
    for dll_name, _, funcs in import_spec:
        for n in funcs:
            all_imports.append(n)
            imports_s += (
                f'.globl {n}\n.type {n},@function\n{n}:\n'
                f' lui $25,%hi(iat_{n})\n lw $25,%lo(iat_{n})($25)\n'
                f' jr $25\n or $at,$at,$zero\n.size {n},.-{n}\n'
            )
    imports_s += '.section .data\n.balign 4\n'
    for dll_name, _, funcs in import_spec:
        for n in funcs:
            imports_s += f'.globl iat_{n}\niat_{n}: .word 0\n'
        imports_s += '.word 0\n'
    (out / 'imports.S').write_text(imports_s)

    for src, name in [(Path(source), 'driver'), (out / 'imports.S', 'imports')]:
        run('mipsel-linux-gnu-gcc', *flags, '-c', str(src), '-o', str(out / (name + '.o')))

    ld_script = (
        'PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }\n'
        'SECTIONS {\n'
        '  . = IMAGE_BASE + 0x1000;\n'
        '  .text : { *(.text*) *(.rodata*) } :text\n'
        '  . = ALIGN(4096);\n'
        '  .data : { *(.data*) *(.bss*) *(COMMON) } :data\n'
        '  /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.comment) *(.gnu.attributes) }\n'
        '}\n'
    )
    (out / 'driver.ld').write_text(ld_script)

    def link(base, name):
        run('mipsel-linux-gnu-ld', '-m', 'elf32ltsmip', '--emit-relocs',
            '--defsym', f'IMAGE_BASE={base}', '-T', str(out / 'driver.ld'),
            '-o', str(out / name), str(out / 'driver.o'), str(out / 'imports.o'))
        return ELF(out / name)

    elf = link(BASE, 'driver.elf')
    syms = {n: v for n, v, z, i, s in elf.symbols if n}
    for n, s in elf.named.items():
        assert not (s[2] & 2 and s[5] and n not in ('.text', '.data')), f'unpackaged section {n}'

    sections = []
    for n, sflags in [('.text', 0x60000020), ('.data', 0xc0000040)]:
        s = elf.named[n]
        sections.append((n, s[3] - BASE, bytearray(elf.content(s)), sflags))
    image = bytearray(sections[-1][1] + len(sections[-1][2]))
    for n, rva, data, sflags in sections:
        image[rva:rva + len(data)] = data

    entries = []
    for relocs in elf.relocs():
        for idx, (address, kind, sym) in enumerate(relocs):
            rva = address - BASE
            if kind == 2:
                entries.append((rva, 3, None))
            elif kind == 4:
                entries.append((rva, 5, None))
            elif kind == 5:
                low = next(off for off, k, s in relocs[idx + 1:] if k == 6 and s == sym)
                extra = struct.unpack_from('<h', image, low - BASE)[0]
                entries.append((rva, 4, extra))
            elif kind == 6:
                entries.append((rva, 2, None))
            elif kind != 0:
                raise ValueError(f'unsupported MIPS relocation {kind}')

    for base in [0x80478000, 0x8047f000, 0x80503000]:
        ref = link(base, f'rebase-{base:x}.elf')
        rebased = rebase(image, entries, base - BASE)
        for n, rva, data, sflags in sections:
            assert rebased[rva:rva + len(data)] == ref.content(ref.named[n]), f'{n} reloc @ {base:x}'

    pdata = bytearray()
    mapping = {}
    pdr = {rec[0]: rec for rec in struct.iter_unpack('<8I', elf.content(elf.named['.pdr']))}
    for n, v, size, info, section in sorted(elf.symbols, key=lambda s: s[1]):
        if (info & 15) != 2 or not size:
            continue
        rva = v - BASE
        end = rva + size
        prologue = rva
        saved = 0
        frame_size = 0
        for pos in range(rva, end, 4):
            w = struct.unpack_from('<I', image, pos)[0]
            op = w >> 26
            rs = (w >> 21) & 31
            rt = (w >> 16) & 31
            if op in (2, 3, 4, 5, 6, 7, 1) or (op == 0 and (w & 63) in (8, 9)):
                break
            if (op == 9 and rs == 29 and rt == 29) or (op in (43, 63) and rs == 29 and rt in (*range(16, 24), 30, 31)):
                prologue = pos + 4
                if op == 9:
                    frame_size = -(struct.unpack_from('<h', image, pos)[0])
                else:
                    saved |= 1 << rt
        if v in pdr:
            assert saved == pdr[v][1] and frame_size == pdr[v][5], f'incomplete unwind prologue: {n}'
            assert not pdr[v][3] and pdr[v][6] == 29, f'unsupported frame in {n}'
        else:
            assert n in all_imports and not saved and not frame_size, f'unexpected no-pdr func {n}'
        mapping[n] = {'rva': rva, 'size': size, 'prologue_end': prologue}
        pdata += struct.pack('<5I', BASE + rva, BASE + end, 0, 0, BASE + prologue)

    prva = align(len(image))
    sections.append(('.pdata', prva, pdata, 0x40000040))
    for offset in range(0, len(pdata), 20):
        entries.extend((prva + offset + x, 3, None) for x in (0, 4, 16))

    # Build multi-DLL .idata
    irva = align(prva + len(pdata))
    num_dlls = len(import_spec)
    desc_size = 20 * (num_dlls + 1)
    total_ilt_words = sum(len(funcs) + 1 for _, _, funcs in import_spec)
    ilt_base = irva + desc_size
    str_base = ilt_base + 4 * total_ilt_words

    descs = bytearray()
    ilts = bytearray()
    strings = bytearray()
    data_sec = sections[1][2]
    data_rva = sections[1][1]
    first_iat = syms['iat_' + import_spec[0][2][0]] - BASE
    total_iat_bytes = 4 * total_ilt_words

    cur_ilt_rva = ilt_base
    expected_imports = {}
    for dll_name, ref_pe_path, funcs in import_spec:
        rp = Path(ref_pe_path)
        if not rp.exists():
            rp = Path(__file__).resolve().parent / ref_pe_path
        ref = PE(rp.read_bytes())
        _, exports = ref.exports()
        hints = {n: i for i, n in enumerate(exports)}
        if len(strings) % 2:
            strings.append(0)
        dll_rva = str_base + len(strings)
        strings += dll_name.encode() + b'\0'
        table = bytearray()
        for n in funcs:
            assert n in exports, f'{n} not exported by {dll_name}'
            if len(strings) % 2:
                strings.append(0)
            hint_rva = str_base + len(strings)
            strings += struct.pack('<H', hints[n]) + n.encode() + b'\0'
            table += struct.pack('<I', hint_rva)
        table += bytes(4)
        iat_rva = syms['iat_' + funcs[0]] - BASE
        for i, n in enumerate(funcs):
            assert syms['iat_' + n] - BASE == iat_rva + 4 * i
        descs += struct.pack('<5I', cur_ilt_rva, 0, 0, dll_rva, iat_rva)
        ilts += table
        cur_ilt_rva += len(table)
        off = iat_rva - data_rva
        data_sec[off:off + len(table)] = table
        expected_imports[dll_name] = list(funcs)

    descs += bytes(20)
    idata = bytes(descs) + bytes(ilts) + bytes(strings)
    sections.append(('.idata', irva, idata, 0x40000040))

    cur_rva = align(irva + len(idata))
    erva, edata = 0, b''
    if export_names:
        exp_names = sorted(export_names)
        erva = cur_rva
        nexp = len(exp_names)
        eat_rva = erva + 40
        ent_rva = eat_rva + 4 * nexp
        eot_rva = ent_rva + 4 * nexp
        str_rva = eot_rva + 2 * nexp
        estr = bytearray()
        dll_name_rva = str_rva
        estr += out_name.encode() + b'\0'
        eat = bytearray()
        ent = bytearray()
        eot = bytearray()
        for i, name in enumerate(exp_names):
            assert name in syms, f'export {name} not found in ELF'
            eat += struct.pack('<I', syms[name] - BASE)
            ent += struct.pack('<I', str_rva + len(estr))
            estr += name.encode() + b'\0'
            eot += struct.pack('<H', i)
        ehdr = struct.pack('<IIHHIIIIIII', 0, 0, 0, 0, dll_name_rva, 1, nexp, nexp, eat_rva, ent_rva, eot_rva)
        edata = ehdr + bytes(eat) + bytes(ent) + bytes(eot) + bytes(estr)
        sections.append(('.edata', erva, edata, 0x40000040))
        cur_rva = align(erva + len(edata))

    res_rva, rsrc_data = 0, b''
    if icon_kind:
        res_rva = cur_rva
        rsrc_data = build_icon_rsrc(icon_kind, res_rva)
        sections.append(('.rsrc', res_rva, rsrc_data, 0x40000040))
        cur_rva = align(res_rva + len(rsrc_data))

    rrva = cur_rva
    reloc = relocation_blocks(entries)
    sections.append(('.reloc', rrva, reloc, 0x42000040))

    headers = align(0x80 + 24 + 224 + len(sections) * 40, 512)
    result = bytearray(headers)
    result[:2] = b'MZ'
    struct.pack_into('<I', result, 0x3c, 0x80)
    chars = 0x2102 if is_dll else (0x0306 if subsystem == 1 else 0x0102)
    struct.pack_into('<4sHHIIIHH', result, 0x80, b'PE\0\0', 0x166, len(sections), 0, 0, 0, 224, chars)
    opt = 0x98
    struct.pack_into('<HBB6I', result, opt, 0x10b, 0, 0, align(len(sections[0][2]), 512),
                     sum(align(len(s[2]), 512) for s in sections[1:]), 0,
                     syms[entry_sym] - BASE, 0x1000, sections[1][1])
    struct.pack_into('<3I6H', result, opt + 28, BASE, 4096, 512, 3, 51, 3, 51, 3, 51)
    struct.pack_into('<4I2H6I', result, opt + 52, 0, align(rrva + len(reloc)), headers, 0,
                     subsystem, 0, 0x100000, 0x1000, 0x100000, 0x1000, 0, 16)
    dirs = [(1, irva, desc_size), (3, prva, len(pdata)),
            (5, rrva, len(reloc)), (12, first_iat, total_iat_bytes)]
    if export_names:
        dirs.append((0, erva, len(edata)))
    if icon_kind:
        dirs.append((2, res_rva, len(rsrc_data)))
    for index, rva, sz in dirs:
        struct.pack_into('<II', result, opt + 96 + 8 * index, rva, sz)
    for i, (n, rva, content, sflags) in enumerate(sections):
        if n == '.data':
            iat_end = (first_iat - data_rva) + total_iat_bytes
            trimmed_len = len(bytes(content).rstrip(b'\x00'))
            raw_len = max(trimmed_len, iat_end, 1)
            sz = align(raw_len, 512)
            raw_content = bytes(content[:raw_len])
        else:
            sz = align(len(content), 512)
            raw_content = bytes(content)
        struct.pack_into('<8sIIIIIIHHI', result, opt + 224 + 40 * i,
                         n.encode(), len(content), rva, sz, len(result), 0, 0, 0, 0, sflags)
        result += raw_content + bytes(sz - len(raw_content))
    struct.pack_into('<I', result, opt + 64, pe_checksum(bytes(result), opt + 64))

    check = PE(bytes(result))
    assert check.imports() == expected_imports, (check.imports(), expected_imports)
    if export_names:
        _, got_exp = check.exports()
        assert sorted(got_exp.keys()) == sorted(export_names), (got_exp, sorted(export_names))
    (out / out_name).write_bytes(result)
    (out / 'driver-map.json').write_text(json.dumps({
        'functions': mapping, 'relocations': len(entries), 'imports': expected_imports
    }, indent=2) + '\n')
    print(json.dumps({'file': str(out / out_name), 'size': len(result),
                      'entry': hex(check.entry), 'relocations': len(entries)}))

if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--source', required=True)
    p.add_argument('--output-dir', required=True)
    p.add_argument('--output-name', required=True)
    p.add_argument('--spec', required=True, help='JSON file with [[dll, ref_pe, [funcs]], ...]')
    p.add_argument('--subsystem', type=int, default=1)
    p.add_argument('--entry', default='DriverEntry')
    p.add_argument('--base', type=lambda s: int(s, 0), default=0x10000)
    p.add_argument('--dll', action='store_true')
    p.add_argument('--exports', default='', help='Comma-separated exported function names')
    p.add_argument('--icon', choices=['setup', 'panel'], default=None)
    a = p.parse_args()
    spec = json.loads(Path(a.spec).read_text())
    exps = [x for x in a.exports.split(',') if x] if a.exports else None
    build_driver(a.source, a.output_dir, a.output_name, spec,
                 subsystem=a.subsystem, entry_sym=a.entry, image_base=a.base,
                 is_dll=a.dll, export_names=exps, icon_kind=a.icon)
