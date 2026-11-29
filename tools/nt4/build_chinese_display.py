#!/usr/bin/env python3
"""Build the native NT4 MIPS display package using the project's PE builder.

Run in the repository root with requirements.txt installed. A Linux MIPS GCC
host is required; default is the existing nt351-r14 Lima toolchain VM.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tarfile
import zipfile
import zlib

import pefile
import pycdlib
from inspect_media import expand_setup_file
from prepare_zh_display import FONT_SHA256
from runtime_evidence import runtime_status

ROOT = Path(__file__).resolve().parents[2]


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--ssh-config', default=str(Path.home()/'.lima/nt351-r14/ssh.config'))
    ap.add_argument('--host', default='lima-nt351-r14')
    args = ap.parse_args()
    build = ROOT/'tools/nt4/build'
    stage = build/'input'
    stage.mkdir(parents=True, exist_ok=True)
    prep = ROOT/'media/nt4/zh-display-prep'
    run(__import__('sys').executable, str(ROOT/'tools/nt4/prepare_zh_display.py'), cwd=ROOT)
    for name in ('zhsetup.c', 'zhtest.c', 'win32_min.h'):
        shutil.copyfile(ROOT/'tools/nt4'/name, stage/name)
    for name in ('build_nt_driver.py', 'pe.py'):
        shutil.copyfile(ROOT/'nt-toolchain'/name, stage/name)
    defs = []
    for tag, name in (('FONT', 'SIMSUN.TTF'), ('NFONT', 'NSIMSUN.TTF'), ('NLS', 'C_936.NLS')):
        data = (prep/name).read_bytes()
        defs += [f'#define {tag}_SIZE {len(data)}u', f'#define {tag}_CRC 0x{zlib.crc32(data):08x}u']
    assert hashlib.sha256((prep/'SIMSUN.TTC').read_bytes()).hexdigest() == FONT_SHA256
    (stage/'payload.h').write_text('\n'.join(defs)+'\n')
    sample = '简体中文显示测试：龙芯电脑。'
    wide = ','.join(str(ord(c)) for c in sample)
    gbk = ','.join(f'(char)0x{c:02x}' for c in sample.encode('gbk'))
    (stage/'sample.h').write_text(f'static const WCHAR sample[]={{ {wide} }};\n'
        f'static const char gbk[]={{ {gbk} }};\n#define SAMPLE_LEN {len(sample)}\n'
        f'#define GBK_LEN {len(sample.encode("gbk"))}\n')
    iso = pycdlib.PyCdlib()
    iso.open(str(ROOT/'media/nt4/nt4-workstation-en-69401.iso'))
    dlls = {}
    try:
        for name in ('KERNEL32', 'ADVAPI32', 'GDI32', 'USER32'):
            b = io.BytesIO()
            iso.get_file_from_iso_fp(b, iso_path=f'/MIPS/{name}.DL_')
            data = expand_setup_file(b.getvalue())
            (stage/(name+'.DLL')).write_bytes(data)
            pe = pefile.PE(data=data)
            assert pe.FILE_HEADER.Machine == 0x166
            dlls[name] = {e.name.decode() for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
    finally:
        iso.close()
    specs = {}
    for app in ('zhsetup', 'zhtest'):
        source = (stage/'win32_min.h').read_text() + (stage/(app+'.c')).read_text()
        symbols = set(re.findall(r'extern\s+\w+\s*\*?\s*(\w+)\s*\(', source))
        spec = []
        for dll, exports in dlls.items():
            names = sorted(symbols & exports)
            if names:
                spec.append([dll+'.dll', dll+'.DLL', names])
                symbols -= set(names)
        if symbols:
            raise ValueError(f'No NT4 MIPS export for {symbols}')
        specs[app] = spec
    (stage/'imports.json').write_text(json.dumps(specs, indent=2)+'\n')
    (stage/'compile.py').write_text('''import json
from build_nt_driver import build_driver
specs=json.load(open('imports.json'))
for app,subsystem in [('zhsetup',3),('zhtest',2)]:
    build_driver(app+'.c','output/'+app,app.upper()+'.EXE',specs[app],
                 subsystem=subsystem,entry_sym='mainCRTStartup',image_base=0x00400000)
''')
    ssh = ['ssh', '-F', args.ssh_config, args.host]
    remote = subprocess.check_output(ssh+['mktemp -d /tmp/nt4zh-build.XXXXXXXX'], text=True).strip()
    try:
        archive = io.BytesIO()
        with tarfile.open(fileobj=archive, mode='w') as tf:
            for p in sorted(stage.iterdir()):
                tf.add(p, arcname=p.name)
        run(*ssh, 'tar -xf - -C '+shlex.quote(remote), input=archive.getvalue())
        run(*ssh, 'cd '+shlex.quote(remote)+' && python3 compile.py')
        packed = subprocess.check_output(ssh+['tar -cf - -C '+shlex.quote(remote)+' output'])
        with tarfile.open(fileobj=io.BytesIO(packed)) as tf:
            for member in tf.getmembers():
                path = Path(member.name)
                if path.is_absolute() or '..' in path.parts or not (member.isfile() or member.isdir()):
                    raise ValueError('Unexpected build archive member: '+member.name)
            tf.extractall(build)
    finally:
        run(*ssh, 'rm -rf -- '+shlex.quote(remote))
    package = ROOT/'release/NT4-MIPS-Chinese-Display'
    package.mkdir(parents=True, exist_ok=True)
    for name in ('ZHSETUP.EXE', 'ZHTEST.EXE'):
        src = build/'output'/name[:-4].lower()/name
        pe = pefile.PE(str(src))
        assert pe.FILE_HEADER.Machine == 0x166 and pe.verify_checksum()
        shutil.copyfile(src, package/name)
    for name in ('SIMSUN.TTF','NSIMSUN.TTF','C_936.NLS','TEST-U.TXT','TEST-GBK.TXT'):
        shutil.copyfile(prep/name, package/name)
    for name in ('INSTALL.CMD', 'REMOVE.CMD', 'STATUS.CMD', 'SIMSUN.TTC'):
        stale = package/name
        if stale.exists(): stale.unlink()
    # Original NT4 Notepad requires CRLF for a readable plain-text manual.
    (package/'README.TXT').write_bytes(
        (ROOT/'tools/nt4/PACKAGE-README.txt').read_text().replace('\n', '\r\n').encode('ascii'))
    manifest = {'version':'0.1', 'target':'Windows NT Workstation 4.0 MIPS',
        'native_runtime_validation':runtime_status(package),
        'scope':'Simplified Chinese Unicode and explicit CP936 display; English UI retained',
        'font_source':'https://archive.org/details/sc_winnt_4.0_wks',
        'font_processing':'TTC split into two TTFs; raw tables identical except head.checkSumAdjustment',
        'nls_source':'https://archive.org/details/microsoft-windows-nt-workstation-4.0-69401',
        'files':{p.name:{'size':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}
                 for p in sorted(package.iterdir()) if p.name != 'MANIFEST.JSON'}}
    (package/'MANIFEST.JSON').write_text(json.dumps(manifest,indent=2)+'\n')
    with zipfile.ZipFile(str(package)+'.zip','w',zipfile.ZIP_DEFLATED) as z:
        for p in sorted(package.iterdir()): z.write(p,p.name)
    cd = pycdlib.PyCdlib()
    cd.new(interchange_level=3, vol_ident='NT4ZH01')
    for p in sorted(package.iterdir()):
        cd.add_file(str(p),iso_path='/'+p.name.replace('-', '_')+';1')
    cd.write(str(package)+'.iso')
    cd.close()
    print('Built '+str(package)+'.zip and .iso')


if __name__ == '__main__':
    main()
