#!/usr/bin/env python3
"""Insert LC_LOAD_DYLIB commands into a thin 64-bit Mach-O using its header padding.

Each new load command is appended after the existing load commands (at
32 + sizeofcmds), inside the zero padding before the first section. Existing load
commands and section data are never moved, so the file size and every offset in the
binary stay unchanged; only ncmds and sizeofcmds in mach_header_64 grow.

--dylib may be given more than once (default: one command each for libhackios-gl.dylib
and libhackios.dylib). If the padding before the first section is too small, or is not
all zero, the script refuses instead of overwriting data. Missing commands are inserted
in the given order; commands already present are reported and not duplicated.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys

MH_MAGIC_64 = 0xFEEDFACF
MH_CIGAM_64 = 0xCFFAEDFE
LC_LOAD_DYLIB = 0xC
LC_SEGMENT_64 = 0x19
LC_CODE_SIGNATURE = 0x1D
ALIGN = 8

DEFAULT_DYLIBS = [
    "/System/Library/Extensions/libhackios-gl.dylib",
    "/System/Library/Extensions/libhackios.dylib",
]


def fail(message: str) -> None:
    raise SystemExit(f"inject_dylib: FAIL: {message}")


def align8(value: int) -> int:
    return (value + ALIGN - 1) // ALIGN * ALIGN


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--dylib", action="append", dest="dylibs", default=None,
                        help="LC_LOAD_DYLIB path to add (repeatable)")
    parser.add_argument("--report", help="write a JSON report here")
    args = parser.parse_args()
    dylibs = args.dylibs if args.dylibs else list(DEFAULT_DYLIBS)
    if len(set(dylibs)) != len(dylibs):
        fail(f"duplicate --dylib paths: {dylibs}")

    original = open(args.input, "rb").read()
    data = bytearray(original)
    if len(data) < 32:
        fail("file shorter than mach_header_64")
    magic = struct.unpack_from("<I", data, 0)[0]
    if magic == MH_CIGAM_64:
        fail("big-endian Mach-O is not supported")
    if magic != MH_MAGIC_64:
        fail(f"not a 64-bit Mach-O (magic {magic:#x})")
    _magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = \
        struct.unpack_from("<IIIIIIII", data, 0)
    if filetype != 2:
        fail(f"not MH_EXECUTE (filetype {filetype})")
    if cputype != 0x0100000C:
        fail(f"not arm64 (cputype {cputype:#x})")

    end = 32 + sizeofcmds
    if end > len(data):
        fail(f"sizeofcmds {sizeofcmds} extends past end of file")

    offset = 32
    first_section = None
    existing = {}
    code_signature = None
    commands = []
    for index in range(ncmds):
        if offset + 8 > end:
            fail(f"load command {index} header crosses sizeofcmds")
        cmd, cmdsize = struct.unpack_from("<II", data, offset)
        if cmdsize < 8 or offset + cmdsize > end:
            fail(f"load command {index} (cmd {cmd:#x}) has invalid size {cmdsize}")
        if cmd == LC_SEGMENT_64:
            if cmdsize < 72:
                fail(f"segment command {index} too small")
            segname = data[offset + 8:offset + 24].split(b"\0")[0].decode("utf-8", "replace")
            nsects = struct.unpack_from("<I", data, offset + 64)[0]
            if 72 + nsects * 80 > cmdsize:
                fail(f"segment {segname}: {nsects} sections overflow the command")
            for section in range(nsects):
                sec = offset + 72 + section * 80
                sectname = data[sec:sec + 16].split(b"\0")[0].decode("utf-8", "replace")
                ssize = struct.unpack_from("<Q", data, sec + 40)[0]
                soff = struct.unpack_from("<I", data, sec + 48)[0]
                if soff > 0 and ssize > 0 and (first_section is None or soff < first_section[0]):
                    first_section = (soff, segname, sectname)
            commands.append({"cmd": "LC_SEGMENT_64", "name": segname, "size": cmdsize})
        elif cmd == LC_LOAD_DYLIB:
            if cmdsize < 24:
                fail(f"LC_LOAD_DYLIB {index} too small")
            name_off = struct.unpack_from("<I", data, offset + 8)[0]
            if not 24 <= name_off < cmdsize:
                fail(f"LC_LOAD_DYLIB {index} bad name offset {name_off}")
            name = data[offset + name_off:offset + cmdsize].split(b"\0", 1)[0].decode("utf-8", "replace")
            existing[name] = (offset, cmdsize)
            commands.append({"cmd": "LC_LOAD_DYLIB", "name": name, "size": cmdsize})
        elif cmd == LC_CODE_SIGNATURE:
            doff, dsize = struct.unpack_from("<II", data, offset + 8)
            code_signature = {"dataoff": doff, "datasize": dsize}
            commands.append({"cmd": "LC_CODE_SIGNATURE", "size": cmdsize,
                             "dataoff": doff, "datasize": dsize})
        else:
            commands.append({"cmd": f"{cmd:#x}", "size": cmdsize})
        offset += cmdsize

    if offset != end:
        fail(f"load commands end at {offset}, header says {end}")
    if first_section is None:
        fail("no section with a file offset found; cannot bound header padding")
    free = first_section[0] - end

    pending = [name for name in dylibs if name not in existing]
    sizes = {}
    for name in pending:
        name_bytes = name.encode("utf-8")
        if len(name_bytes) + 1 > 0xFFFF:
            fail(f"dylib path too long: {len(name_bytes)} bytes")
        sizes[name] = align8(24 + len(name_bytes) + 1)
    total = sum(sizes.values())

    report = {
        "input": args.input,
        "output": args.output,
        "input_sha256": hashlib.sha256(original).hexdigest(),
        "input_size": len(original),
        "dylibs": dylibs,
        "dylib": dylibs[0],
        "ncmds_before": ncmds,
        "sizeofcmds_before": sizeofcmds,
        "load_commands_end": end,
        "first_section_offset": first_section[0],
        "first_section": f"{first_section[1]},{first_section[2]}",
        "header_padding_free": free,
        "new_command_size": total,
        "code_signature": code_signature,
        "already_present": [],
        "inserted": False,
        "insertions": [],
    }
    for name in dylibs:
        if name in existing:
            report["already_present"].append(name)

    if pending:
        if total > free:
            fail(f"header padding too small: need {total} bytes for {pending}, "
                 f"only {free} free before section {first_section}")
        padding = data[end:end + total]
        if any(padding):
            fail(f"header padding is not zero at {end}..{end + total}: {padding.hex()}")
        cursor = end
        current_ncmds = ncmds
        current_sizeofcmds = sizeofcmds
        for name in pending:
            cmdsize = sizes[name]
            name_bytes = name.encode("utf-8")
            command = struct.pack("<IIIIII", LC_LOAD_DYLIB, cmdsize, 24, 0, 0, 0)
            command += name_bytes + b"\0"
            command += b"\0" * (cmdsize - len(command))
            assert len(command) == cmdsize
            data[cursor:cursor + cmdsize] = command
            report["insertions"].append({
                "dylib": name,
                "offset": cursor,
                "cmdsize": cmdsize,
                "ncmds_before": current_ncmds,
                "ncmds_after": current_ncmds + 1,
                "sizeofcmds_before": current_sizeofcmds,
                "sizeofcmds_after": current_sizeofcmds + cmdsize,
            })
            cursor += cmdsize
            current_ncmds += 1
            current_sizeofcmds += cmdsize
        struct.pack_into("<II", data, 16, current_ncmds, current_sizeofcmds)
        open(args.output, "wb").write(data)
        report.update({
            "inserted": True,
            "insert_offset": report["insertions"][0]["offset"],
            "ncmds_after": current_ncmds,
            "sizeofcmds_after": current_sizeofcmds,
            "header_padding_left": free - total,
            "output_sha256": hashlib.sha256(data).hexdigest(),
            "output_size": len(data),
        })
    else:
        open(args.output, "wb").write(original)
        report.update({
            "inserted": False,
            "ncmds_after": ncmds,
            "sizeofcmds_after": sizeofcmds,
            "header_padding_left": free,
            "output_sha256": report["input_sha256"],
            "output_size": len(original),
        })

    report["load_commands"] = commands
    text = json.dumps(report, indent=2)
    if args.report:
        open(args.report, "w", encoding="utf-8").write(text + "\n")
    print(text)
    inserted = ", ".join(f"{i['dylib']} (cmdsize {i['cmdsize']} at {i['offset']})"
                         for i in report["insertions"]) or "none"
    print(f"PASS: LC_LOAD_DYLIB inserted: {inserted}; ncmds {ncmds}->{report['ncmds_after']}, "
          f"sizeofcmds {sizeofcmds}->{report['sizeofcmds_after']}, padding free {free}->{report['header_padding_left']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
