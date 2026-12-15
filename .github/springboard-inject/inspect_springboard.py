#!/usr/bin/env python3
"""Verify the ufs290 SpringBoard inputs (original + injected) and write inputs.json.

Checks:
  - sha256 of SpringBoard.bin and SpringBoard.injected against the pinned values
  - original: ncmds 21, sizeofcmds 1336, header_end 1368, first section at 0x3fa8
  - injected: ncmds 22, sizeofcmds 1408, header_end 1440, same first section
  - injected has LC_LOAD_DYLIB /System/Library/Extensions/libhackios-sb.dylib, original
    does not; both are 112048 bytes and identical from the first section to EOF
    (the 72-byte load command was inserted in header padding only).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys

MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19
LC_LOAD_DYLIB = 0xC
LC_CODE_SIGNATURE = 0x1D
EXPECT_DYLIB = "/System/Library/Extensions/libhackios-sb.dylib"
EXPECT_ORIG_SHA = "7926a1ba0b115cf45102b2c3d8e4eb7bc9c84bcf70b573d2a798690d9148059c"
EXPECT_INJ_SHA = "2ed047e238141cc39387063604e5e32dc50157b60d55a9a4bb958199af92a26b"


def parse(path: str) -> dict:
    data = open(path, "rb").read()
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = \
        struct.unpack_from("<IIIIIIII", data, 0)
    if magic != MH_MAGIC_64:
        raise SystemExit(f"{path}: not MH_MAGIC_64 ({magic:#x})")
    off = 32
    first_section = None
    dylibs = []
    code_signature = None
    segments = []
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == LC_SEGMENT_64:
            segname = data[off + 8:off + 24].split(b"\0")[0].decode("utf-8", "replace")
            nsects = struct.unpack_from("<I", data, off + 64)[0]
            segments.append(segname)
            for s in range(nsects):
                sec = off + 72 + s * 80
                ssize = struct.unpack_from("<Q", data, sec + 40)[0]
                soff = struct.unpack_from("<I", data, sec + 48)[0]
                if soff > 0 and ssize > 0 and (first_section is None or soff < first_section):
                    first_section = soff
        elif cmd == LC_LOAD_DYLIB:
            name_off = struct.unpack_from("<I", data, off + 8)[0]
            dylibs.append(data[off + name_off:off + cmdsize].split(b"\0", 1)[0].decode("utf-8", "replace"))
        elif cmd == LC_CODE_SIGNATURE:
            doff, dsize = struct.unpack_from("<II", data, off + 8)
            code_signature = {"dataoff": doff, "datasize": dsize}
        off += cmdsize
    return {
        "path": path,
        "sha256": hashlib.sha256(data).hexdigest(),
        "bytes": len(data),
        "cputype": cputype,
        "filetype": filetype,
        "ncmds": ncmds,
        "sizeofcmds": sizeofcmds,
        "header_end": 32 + sizeofcmds,
        "first_section_offset": first_section,
        "dylibs": dylibs,
        "segments": segments,
        "code_signature": code_signature,
        "_data": data,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("original")
    ap.add_argument("injected")
    ap.add_argument("--out", required=True)
    ap.add_argument("--expect-orig-sha", default=EXPECT_ORIG_SHA)
    ap.add_argument("--expect-injected-sha", default=EXPECT_INJ_SHA)
    args = ap.parse_args()

    orig = parse(args.original)
    inj = parse(args.injected)
    errors = []
    if orig["sha256"] != args.expect_orig_sha:
        errors.append(f"original sha256 {orig['sha256']} != {args.expect_orig_sha}")
    if inj["sha256"] != args.expect_injected_sha:
        errors.append(f"injected sha256 {inj['sha256']} != {args.expect_injected_sha}")
    if orig["ncmds"] != 21 or orig["sizeofcmds"] != 1336 or orig["header_end"] != 1368:
        errors.append(f"original header unexpected: ncmds={orig['ncmds']} sizeofcmds={orig['sizeofcmds']}")
    if inj["ncmds"] != 22 or inj["sizeofcmds"] != 1408 or inj["header_end"] != 1440:
        errors.append(f"injected header unexpected: ncmds={inj['ncmds']} sizeofcmds={inj['sizeofcmds']}")
    if orig["first_section_offset"] != 0x3FA8 or inj["first_section_offset"] != 0x3FA8:
        errors.append(f"first section moved: orig={orig['first_section_offset']:#x} inj={inj['first_section_offset']:#x}")
    if EXPECT_DYLIB in orig["dylibs"]:
        errors.append("original already contains libhackios-sb.dylib")
    if EXPECT_DYLIB not in inj["dylibs"]:
        errors.append(f"injected lacks LC_LOAD_DYLIB {EXPECT_DYLIB}")
    if len(inj["dylibs"]) != len(orig["dylibs"]) + 1:
        errors.append(f"dylib count delta: orig={len(orig['dylibs'])} inj={len(inj['dylibs'])}")
    if inj["sizeofcmds"] - orig["sizeofcmds"] != 72:
        errors.append(f"sizeofcmds delta {inj['sizeofcmds'] - orig['sizeofcmds']} != 72")
    if orig["bytes"] != inj["bytes"]:
        errors.append(f"file sizes differ: {orig['bytes']} vs {inj['bytes']}")
    first = orig["first_section_offset"] or 0
    tail_identical = orig["_data"][first:] == inj["_data"][first:]
    if not tail_identical:
        errors.append("bytes from the first section to EOF differ between original and injected")
    if orig["_data"][orig["header_end"]:first] != b"\0" * (first - orig["header_end"]) and \
            len(orig["_data"]) >= first:
        # original padding may be nonzero? only info; the injected tail check is what matters
        pass

    report = {
        "ok": not errors,
        "errors": errors,
        "original": {k: v for k, v in orig.items() if k != "_data"},
        "injected": {k: v for k, v in inj.items() if k != "_data"},
        "verification": {
            "sections_identical_from_first_section": tail_identical,
            "header_padding_used_bytes": inj["sizeofcmds"] - orig["sizeofcmds"],
            "lc_load_dylib": EXPECT_DYLIB,
            "file_size_unchanged": orig["bytes"] == inj["bytes"],
        },
    }
    open(args.out, "w", encoding="utf-8").write(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"ok": report["ok"], "errors": errors,
                      "original": {"sha256": orig["sha256"], "ncmds": orig["ncmds"],
                                   "sizeofcmds": orig["sizeofcmds"], "header_end": orig["header_end"],
                                   "first_section_offset": hex(orig["first_section_offset"] or 0)},
                      "injected": {"sha256": inj["sha256"], "ncmds": inj["ncmds"],
                                   "sizeofcmds": inj["sizeofcmds"], "header_end": inj["header_end"],
                                   "first_section_offset": hex(inj["first_section_offset"] or 0),
                                   "dylibs": inj["dylibs"]},
                      "verification": report["verification"]}, indent=2))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
