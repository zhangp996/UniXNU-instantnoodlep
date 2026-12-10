#!/usr/bin/env python3
"""Skip AMFI's ConfigurationSettings "No PMGR?" panic branch.

The executed path is the AMFI ConfigurationSettings init: at the cold tail
0xFFFFFFF004935914 it tail-calls the fatal helper 0xFFFFFFF00494E640, which
panics at ConfigurationSettings.cpp:152 with "AMFI: No PMGR?". The kmod-start
trampoline is not on this path. Replace the tail BL with a branch to the
enclosing function's epilogue at 0xFFFFFFF00493586C, so the init returns as if
the PMGR check had passed. The prelink closure is untouched.

Usage: scripts/patch-amfi-skip-init.py <kernel.macho> [--dry-run]
"""
import struct
import sys

PATCH_VA = 0xFFFFFFF004935914
EPILOGUE_VA = 0xFFFFFFF00493586C
EXPECTED = 0x9400634B  # bl 0xfffffff00494e640
BRANCH = 0x14000000 | (((EPILOGUE_VA - PATCH_VA) >> 2) & 0x03FFFFFF)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    path = sys.argv[1]
    dry = "--dry-run" in sys.argv[2:]
    data = bytearray(open(path, "rb").read())
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    target = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x19:
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<QQQQ", data, off + 24)
            if vmaddr <= PATCH_VA < vmaddr + filesize:
                target = fileoff + (PATCH_VA - vmaddr)
                break
        off += size
    if target is None:
        raise SystemExit("patch address is outside the backed kernel segments")
    current = struct.unpack_from("<I", data, target)[0]
    if current == BRANCH:
        print(f"already patched at 0x{target:x} (0x{BRANCH:08x})")
        return
    if current != EXPECTED:
        raise SystemExit(f"unexpected instruction 0x{current:08x} at 0x{target:x}; kernel differs")
    print(f"0x{target:x}: 0x{current:08x} -> 0x{BRANCH:08x} (b 0x{EPILOGUE_VA:x})")
    if dry:
        return
    struct.pack_into("<I", data, target, BRANCH)
    open(path, "wb").write(data)
    print("patched", path)


if __name__ == "__main__":
    main()
