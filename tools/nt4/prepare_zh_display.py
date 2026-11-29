#!/usr/bin/env python3
"""Stage original font/NLS data and display samples; does not install anything."""

import argparse
import hashlib
import io
import json
from pathlib import Path

from fontTools.ttLib import TTCollection, TTFont
import pycdlib


FONT_SHA256 = "c355f6370a345b8dc0b1786fa6540390cf06aad317ea79a1dd67adfbf34449b2"
ISO_SHA256 = "a104c5639a22a5a04fe608c60cbb89b506fbbd5279125712825839d56e60875a"
SAMPLE = "NT4 MIPS - Simplified Chinese display test\r\n简体中文显示测试：龙芯电脑，文件与目录。\r\n中文与 English 12345 混排。\r\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso", type=Path, default=Path("media/nt4/nt4-workstation-en-69401.iso"))
    parser.add_argument("--font", type=Path, default=Path("media/nt4/extracted/sc_winnt_4.0_wks/I386/simsun.ttc"))
    parser.add_argument("--output", type=Path, default=Path("media/nt4/zh-display-prep"))
    args = parser.parse_args()
    font_data = args.font.read_bytes()
    if hashlib.sha256(font_data).hexdigest() != FONT_SHA256:
        raise ValueError("Font differs from the inspected NT4 SimSun v2.00 collection")
    digest = hashlib.sha256()
    with args.iso.open("rb") as source:
        for chunk in iter(lambda: source.read(4 * 1024 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != ISO_SHA256:
        raise ValueError("ISO differs from the inspected English NTWKS40A baseline")

    collection = TTCollection(io.BytesIO(font_data), checkChecksums=2)
    fonts = []
    for font in collection.fonts:
        cmap = font.getBestCmap()
        missing = sorted({ch for ch in SAMPLE if ord(ch) >= 32 and ord(ch) not in cmap})
        if missing:
            raise ValueError(f"Missing sample glyphs: {missing}")
        fonts.append({"family": font['name'].getDebugName(1),
                      "version": font['name'].getDebugName(5),
                      "unicode_mappings": len(cmap), "missing_sample_glyphs": missing})
    collection.close()

    payload = {"SIMSUN.TTC": font_data,
               "TEST-U.TXT": b"\xff\xfe" + SAMPLE.encode("utf-16-le"),
               "TEST-GBK.TXT": SAMPLE.encode("gbk")}
    # English NT4 MIPS rejects this TTC. Standalone sfnt files load correctly.
    # Copy raw tables, retaining outlines, hinting, maps, names and timestamps.
    collection = TTCollection(io.BytesIO(font_data), lazy=True)
    for font, name in zip(collection.fonts, ("SIMSUN.TTF", "NSIMSUN.TTF")):
        font.recalcTimestamp = False
        buffer = io.BytesIO()
        font.save(buffer)
        data = buffer.getvalue()
        result = TTFont(io.BytesIO(data), lazy=True, checkChecksums=2)
        assert set(font.reader.keys()) == set(result.reader.keys())
        for tag in font.reader.keys():
            original, extracted = font.reader[tag], result.reader[tag]
            if tag == 'head':
                # checkSumAdjustment is container-dependent, bytes 8..11.
                assert original[:8] == extracted[:8] and original[12:] == extracted[12:]
            else:
                assert original == extracted, f"Font table changed: {name}/{tag}"
        result.close()
        payload[name] = data
    collection.close()
    iso = pycdlib.PyCdlib()
    iso.open(str(args.iso))
    try:
        for name in ("C_936.NLS", "C_10008.NLS", "PRC.NLS", "PRCP.NLS"):
            buffer = io.BytesIO()
            iso.get_file_from_iso_fp(buffer, iso_path="/LANGPACK/" + name)
            payload[name] = buffer.getvalue()
    finally:
        iso.close()
    manifest = {
        "status": "Prepared assets; native runtime acceptance is recorded separately in docs/nt4-chinese-display-runtime.json",
        "scope": "Simplified Chinese display; keep English system UI",
        "font_source": "https://archive.org/details/sc_winnt_4.0_wks",
        "font_source_iso_path": "/I386/SIMSUN.TT_ (CAB member simsun.ttc)",
        "ttf_preparation": "Split TTC into two standalone TTFs; all table bytes preserved except head.checkSumAdjustment",
        "nls_source_iso_sha256": ISO_SHA256,
        "fonts": fonts,
        "files": {name: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
                  for name, data in payload.items()},
    }
    args.output.mkdir(parents=True, exist_ok=True)
    for name, data in payload.items():
        (args.output / name).write_bytes(data)
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Prepared {len(payload)} files in {args.output}; font tables and sample glyph coverage verified.")


if __name__ == "__main__":
    main()
