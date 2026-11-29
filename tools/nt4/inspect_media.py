#!/usr/bin/env python3
"""Read NT4 ISO language support and MIPS PE resources without running binaries.

Requires pycdlib, pefile, and bsdtar (CAB support). Extracted files stay local.
"""

import argparse
from collections import Counter
import hashlib
import io
import json
from pathlib import Path
import subprocess

import pefile
import pycdlib


def expand_setup_file(data):
    if data.startswith(b"MSCF"):
        members = subprocess.run(["bsdtar", "-tf", "-"], input=data,
                                 capture_output=True, check=True).stdout.splitlines()
        if len(members) != 1:
            raise ValueError("Expected a single-file setup cabinet")
        return subprocess.run(["bsdtar", "-xOf", "-"], input=data,
                              capture_output=True, check=True).stdout
    if data.startswith(b"SZDD"):
        raise ValueError("SZDD is not used by the inspected NTWKS40A sample; expand it separately")
    return data


def describe_pe(data, inspect_imm=False):
    pe = pefile.PE(data=data)
    resources = Counter()
    resource_dir = getattr(pe, "DIRECTORY_ENTRY_RESOURCE", None)
    for kind in resource_dir.entries if resource_dir else []:
        for name in kind.directory.entries:
            for language in name.directory.entries:
                resources[(str(kind.name or kind.id), f"0x{language.id:04x}")] += 1
    export_dir = getattr(pe, "DIRECTORY_ENTRY_EXPORT", None)
    exports = {
        item.name.decode("ascii"): f"0x{item.address:x}"
        for item in (export_dir.symbols if export_dir else [])
        if item.name
    }
    fixed = getattr(pe, "VS_FIXEDFILEINFO", [])
    version = None
    if fixed:
        ms, ls = fixed[0].FileVersionMS, fixed[0].FileVersionLS
        version = f"{ms >> 16}.{ms & 65535}.{ls >> 16}.{ls & 65535}"
    result = {
        "machine": f"0x{pe.FILE_HEADER.Machine:04x}",
        "version": version,
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "pe_checksum_valid": pe.verify_checksum(),
        "resources": [{"type": kind, "language": lang, "count": count}
                      for (kind, lang), count in sorted(resources.items())],
        "imports": [entry.dll.decode("ascii") for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", [])],
        "relevant_exports": {name: addr for name, addr in exports.items()
                             if any(token in name for token in ("Resource", "Locale", "Language", "Imm"))},
    }
    if inspect_imm:
        result["import_symbols"] = {
            entry.dll.decode("ascii"): [item.name.decode("ascii") if item.name else item.ordinal
                                        for item in entry.imports]
            for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", [])
        }
        result["export_count"] = len(exports)
        result["export_code_44_bytes"] = {
            f"0x{address:x}": pe.get_data(address, 44).hex()
            for address in sorted(set(item.address for item in export_dir.symbols))
        }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--extract-dir", type=Path, required=True)
    args = parser.parse_args()
    digest = hashlib.sha256()
    with args.iso.open("rb") as source:
        for chunk in iter(lambda: source.read(4 * 1024 * 1024), b""):
            digest.update(chunk)
    iso = pycdlib.PyCdlib()
    iso.open(str(args.iso))

    def names(path):
        return sorted(r.file_identifier().decode("ascii")
                      for r in iso.list_children(iso_path=path)
                      if not r.is_dot() and not r.is_dotdot())

    def read(path):
        buffer = io.BytesIO()
        iso.get_file_from_iso_fp(buffer, iso_path=path)
        return buffer.getvalue()

    def save(path, data):
        dest = args.extract_dir / path.lstrip("/")
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)

    report = {
        "iso": str(args.iso), "size": args.iso.stat().st_size,
        "sha256": digest.hexdigest(),
        "volume_id": iso.pvd.volume_identifier.decode("ascii").strip(),
        "root": names("/"), "langpack_files": names("/LANGPACK"),
        "mips_files": names("/MIPS"), "mips_pe": {},
    }
    for name in report["langpack_files"]:
        if name.endswith((".TXT", ".INF")):
            save("/LANGPACK/" + name, read("/LANGPACK/" + name))
    for name in ("LAYOUT.INF", "TXTSETUP.SIF", "INTL.IN_"):
        save("/MIPS/" + name.replace("IN_", "INF"), expand_setup_file(read("/MIPS/" + name)))
    for name, expanded in (
        ("EXPLORER.EX_", "EXPLORER.EXE"), ("SHELL32.DL_", "SHELL32.DLL"),
        ("USER32.DL_", "USER32.DLL"), ("KERNEL32.DL_", "KERNEL32.DLL"),
        ("IMM32.DL_", "IMM32.DLL"), ("INTL.CP_", "INTL.CPL"),
        ("GDI32.DL_", "GDI32.DLL"), ("WIN32K.SY_", "WIN32K.SYS"),
        ("NTDLL.DLL", "NTDLL.DLL"), ("NOTEPAD.EX_", "NOTEPAD.EXE"),
        ("NTOSKRNL.EXE", "NTOSKRNL.EXE"),
    ):
        data = expand_setup_file(read("/MIPS/" + name))
        save("/MIPS/" + expanded, data)
        report["mips_pe"][expanded] = describe_pe(data, inspect_imm=expanded == "IMM32.DLL")
    iso.close()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"Wrote {args.output}; ISO SHA256 {report['sha256']}")


if __name__ == "__main__":
    main()
