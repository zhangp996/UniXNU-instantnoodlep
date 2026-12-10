#!/usr/bin/env python3
"""Skip the APFS system-volume root-hash gate for the UEFI bring-up root.

The board's UEFI boot path has no iBoot-forwarded system-volume-auth-blob, so
AppleAPFS logs "could not retrieve system-volume-auth-blob from device tree"
and refuses to mount the sealed OS volume; vfs_mountroot then falls through to
mockfs (last mountroot handler), which presents the raw device as a fake root
and makes /sbin/launchd a device-sized file (exec reads garbage -> ENOEXEC).

Two word patches in the prelinked AppleAPFS kext, verified against the exact
instructions of this kernel. Bring-up only: no Apple signature is forged; the
root is mounted unverified, so the volume seal is not checked.

  handle_eval_roothash (0xFFFFFFF0054222CC)
      sub sp,sp,#0x110 ; stp x28,x27,[sp,#0xd0]  ->  mov w0,#0 ; ret
  apfs_extract_root_hash_arm error return (0xFFFFFFF0053AB414)
      mov w19,#2 (ENOENT)                        ->  mov w19,#0

Usage: scripts/patch-apfs-ssv-skip.py <kernel.macho> [--dry-run]
"""
import struct
import sys

SITES = [
    # (va, expected word, replacement word, name)
    (0xFFFFFFF0054222CC, 0xD10443FF, 0x52800000, "handle_eval_roothash prologue 1/2 (mov w0,#0)"),
    (0xFFFFFFF0054222D0, 0xA90D6FFC, 0xD65F03C0, "handle_eval_roothash prologue 2/2 (ret)"),
    (0xFFFFFFF0053AB414, 0x52800053, 0x52800013, "apfs_extract_root_hash_arm missing-blob return 0"),
]


def file_offset(data, va):
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x19:
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<QQQQ", data, off + 24)
            if vmaddr <= va < vmaddr + filesize:
                return fileoff + (va - vmaddr)
        off += size
    return None


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    path = sys.argv[1]
    dry = "--dry-run" in sys.argv[2:]
    data = bytearray(open(path, "rb").read())
    for va, expected, replacement, name in SITES:
        off = file_offset(data, va)
        if off is None:
            raise SystemExit(f"0x{va:x} ({name}) is outside the file-backed segments")
        current = struct.unpack_from("<I", data, off)[0]
        if current == replacement:
            print(f"already patched {name} at file 0x{off:x}")
            continue
        if current != expected:
            raise SystemExit(
                f"{name}: unexpected 0x{current:08x} at 0x{va:x} (file 0x{off:x}); kernel differs")
        if not dry:
            struct.pack_into("<I", data, off, replacement)
        print(f"patch {name}: 0x{expected:08x} -> 0x{replacement:08x} at 0x{va:x} (file 0x{off:x})")
    if not dry:
        open(path, "wb").write(data)


if __name__ == "__main__":
    main()
