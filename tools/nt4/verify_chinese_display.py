#!/usr/bin/env python3
"""Verify release contents and imports against the actual NT4 MIPS DLLs."""
import hashlib
import io
import json
from pathlib import Path
import zipfile

import pefile
import pycdlib
from runtime_evidence import runtime_status

ROOT = Path(__file__).resolve().parents[2]


def main():
    package = ROOT/'release/NT4-MIPS-Chinese-Display'
    build = ROOT/'tools/nt4/build'
    manifest = json.loads((package/'MANIFEST.JSON').read_text())
    expected = set(manifest['files']) | {'MANIFEST.JSON'}
    assert {p.name for p in package.iterdir()} == expected
    for name, entry in manifest['files'].items():
        data = (package/name).read_bytes()
        assert len(data) == entry['size']
        assert hashlib.sha256(data).hexdigest() == entry['sha256']
    with zipfile.ZipFile(str(package)+'.zip') as z:
        assert set(z.namelist()) == expected
        for name in expected: assert z.read(name) == (package/name).read_bytes()
    iso = pycdlib.PyCdlib()
    iso.open(str(package)+'.iso')
    try:
        for name in expected:
            b = io.BytesIO()
            iso.get_file_from_iso_fp(b, iso_path='/'+name.replace('-', '_')+';1')
            assert b.getvalue() == (package/name).read_bytes()
    finally:
        iso.close()
    results = {}
    for name, subsystem in [('ZHSETUP.EXE',3),('ZHTEST.EXE',2)]:
        pe = pefile.PE(str(package/name))
        assert pe.FILE_HEADER.Machine == 0x166 and pe.verify_checksum()
        assert pe.OPTIONAL_HEADER.Subsystem == subsystem
        assert pe.OPTIONAL_HEADER.MajorSubsystemVersion <= 4
        imports = {}
        for lib in pe.DIRECTORY_ENTRY_IMPORT:
            dll = lib.dll.decode().upper()
            ref = pefile.PE(str(build/'input'/dll))
            exports = {e.name for e in ref.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
            assert all(i.name in exports for i in lib.imports)
            imports[dll] = [i.name.decode() for i in lib.imports]
        assert pe.OPTIONAL_HEADER.DATA_DIRECTORY[3].Size > 0  # MIPS exception table
        assert pe.OPTIONAL_HEADER.DATA_DIRECTORY[5].Size > 0  # relocations
        results[name] = {'machine':'0x0166', 'subsystem':subsystem,
                         'checksum_valid':True, 'imports_resolved_against_nt4':imports}
    hostlog = (build/'installer-host-test.log').read_text()
    assert 'PASS: installer transaction/ownership host tests (not NT4 runtime)' in hostlog
    runtime = runtime_status(package)
    assert manifest['native_runtime_validation'] == runtime
    report = {'version':manifest['version'], 'nt4_runtime':runtime,
        'static_package_checks':'PASS', 'host_installer_policy_tests':'PASS',
        'host_tests':['install/remove', 'idempotent reinstall/remove', 'preserve shared NLS',
                      'reject conflicting mapping', 'retain partial-copy ownership',
                      'recover GDI load failure', 'preserve ownership after access failure',
                      'refuse deletion of modified files', 'trailing whitespace/redirection',
                      'unregister all resources before deleting locked files',
                      'clear read-only attribute only on owned payload'],
        'pe':results, 'artifacts':{suffix:{'size':Path(str(package)+suffix).stat().st_size,
            'sha256':hashlib.sha256(Path(str(package)+suffix).read_bytes()).hexdigest()}
            for suffix in ('.zip','.iso')}}
    out = ROOT/'docs/nt4-chinese-display-validation.json'
    out.write_text(json.dumps(report,indent=2)+'\n')
    print('PASS: release payloads, ZIP/ISO consistency, MIPS PE/imports, host transaction tests')
    print(runtime)


if __name__ == '__main__':
    main()
