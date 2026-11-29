"""Bind manual native-NT4 acceptance evidence to exact release binaries/data."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TESTED_FILES = {'ZHSETUP.EXE', 'ZHTEST.EXE', 'SIMSUN.TTF', 'NSIMSUN.TTF', 'C_936.NLS'}


def runtime_status(package):
    report = ROOT/'docs/nt4-chinese-display-runtime.json'
    if not report.exists():
        return 'PENDING: native NT4 acceptance report is absent'
    data = json.loads(report.read_text())
    if data.get('status') != 'PASS' or set(data.get('tested_files', {})) != TESTED_FILES:
        return 'PENDING: native NT4 acceptance is incomplete'
    for name, digest in data['tested_files'].items():
        if hashlib.sha256((package/name).read_bytes()).hexdigest() != digest:
            return 'PENDING: current payload differs from native NT4 acceptance build'
    for name, digest in data['evidence_sha256'].items():
        if hashlib.sha256((ROOT/'docs/nt4-display-evidence'/name).read_bytes()).hexdigest() != digest:
            return 'PENDING: native NT4 evidence differs from recorded hashes'
    return 'PASS: native NT4 MIPS Unicode/CP936 rendering, Notepad, reboot persistence and removal'
