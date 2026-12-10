#!/usr/bin/env python3
"""Stub AMFI's start so its "AMFI: No PMGR?" init never runs.

The board has no PMGR provider. The reference port (zhangp996/UniXNU-instantnoodlep-10-27)
patches the single AMFI panic call with scripts/patch-amfi-nopmgr.py, but those
addresses are for its kernel. Here the AMFI kmod start is a trampoline:

    adrp x8, ...
    add  x8, x8, #off
    ldr  x2, [x8]
    cbz  x2, +8          ; null -> mov w0,#0; ret
    br   x2              ; real start (panics with No PMGR)
    mov  w0, #0
    ret

Replacing `br x2` with `b +4` sends the start straight to the return-0 path, so
OSKext marks AMFI started without running its ConfigurationSettings init. The
prelink closure is untouched, so the sandbox/IOMobileGraphics/IOGPU pointers into
AMFI stay resolvable.

Usage: scripts/patch-amfi-skip-init.py <kernel.macho> [--dry-run]
"""
import struct
import sys

# AMFI kmod start (kernel.json module_entrypoints start_va) on the refpre13 kernel.
START_VA = 0xFFFFFFF004942774
BR_X2 = 0xD61F0040  # br x2 at START_VA + 0x10
B_RET0 = 0x14000001  # b START_VA + 0x14 (the mov w0,#0; ret pair)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    path = sys.argv[1]
    dry = "--dry-run" in sys.argv[2:]
    data = bytearray(open(path, "rb").read())
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    target = None
    patch_va = START_VA + 0x10
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x19:
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<QQQQ", data, off + 24)
            if vmaddr <= patch_va < vmaddr + filesize:
                target = fileoff + (patch_va - vmaddr)
                break
        off += size
    if target is None:
        raise SystemExit("start address is outside the backed kernel segments")
    current = struct.unpack_from("<I", data, target)[0]
    if current == B_RET0:
        print(f"already stubbed at 0x{target:x}")
        return
    if current != BR_X2:
        raise SystemExit(f"unexpected instruction 0x{current:08x} at 0x{target:x}; kernel differs")
    print(f"0x{target:x}: 0x{current:08x} -> 0x{B_RET0:08x} (skip AMFI init, return 0)")
    if dry:
        return
    struct.pack_into("<I", data, target, B_RET0)
    open(path, "wb").write(data)
    print("patched", path)


if __name__ == "__main__":
    main()
