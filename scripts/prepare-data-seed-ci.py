#!/usr/bin/env python3
"""Build this board's first-install Data seed on a macOS host, without a kernel build.

The seed is installation state: take the IPSW OS volume's initial /private/var,
keep that volume's ownership, apply the port's CoreAnimation preferences, grow
the APFS container to the profile's data_gib and pack the Data seed the payload
takes with --data-ramdisk. Run as root: the ownership copy and the container
grow need it. Nothing is committed; the output is a build artifact.

  sudo python3 scripts/prepare-data-seed-ci.py --unixnu ../UniXNU --gib 100 --output data.dbr
"""
import argparse
import hashlib
import json
import os
import plistlib
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path

MIB = 1024 * 1024
PREF_VALUES = dict(CAEnableDeepFramebuffer=False, CAEnableFramebufferCompression=False,
                   CAEnableIOSurfaceCompression=False)
# Directories every installation Data volume carries. Owners follow the device's
# own /private/var; the ones the OS image does not ship get the values below.
RUNTIME_DIRS = [
    ('keybags', 0o755, 501, 20),
    ('mobile/tmp', 0o755, 501, 501),
    ('tmp', 0o1777, 0, 0),
    ('run', 0o755, 0, 1),
    ('containers/Bundle', 0o755, 0, 0),
    ('containers/Data/System', 0o755, 0, 0),
    ('containers/Shared/SystemGroup', 0o755, 0, 0),
    ('containers/Temp', 0o755, 0, 0),
]


def attach(image, mount, *, owners='on'):
    mount.mkdir(parents=True, exist_ok=True)
    return plistlib.loads(subprocess.check_output(
        ['hdiutil', 'attach', str(image), '-nobrowse', '-owners', owners,
         '-mountpoint', str(mount), '-plist']))


def detach(mount):
    subprocess.run(['hdiutil', 'detach', str(mount)], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def copy_var(source, target):
    """Copy the OS volume's private/var keeping uid/gid, mode, times and symlinks."""
    counts = dict(regular_files=0, directories=0, symlinks=0)
    for dirpath, dirnames, filenames in os.walk(source, followlinks=False):
        relative = os.path.relpath(dirpath, source)
        if relative == '.':
            dirnames[:] = [name for name in dirnames if name != 'staged_system_apps']
        destination = target if relative == '.' else target / relative
        destination.mkdir(parents=True, exist_ok=True)
        current = Path(dirpath).lstat()
        os.chmod(destination, stat.S_IMODE(current.st_mode))
        os.lchown(destination, current.st_uid, current.st_gid)
        counts['directories'] += 1
        for name in list(dirnames) + list(filenames):
            src = Path(dirpath) / name
            dst = destination / name
            info = src.lstat()
            if stat.S_ISLNK(info.st_mode):
                if os.path.lexists(dst):
                    dst.unlink()
                os.symlink(os.readlink(src), dst)
                os.lchown(dst, info.st_uid, info.st_gid)
                counts['symlinks'] += 1
                if name in dirnames:
                    dirnames.remove(name)
            elif stat.S_ISREG(info.st_mode):
                shutil.copy2(src, dst)
                os.lchown(dst, info.st_uid, info.st_gid)
                counts['regular_files'] += 1
    return counts


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as handle:
        while chunk := handle.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def merge_pref(root, home, name, owner):
    path = root / home / 'Library/Preferences' / (name + '.plist')
    path.parent.mkdir(parents=True, exist_ok=True)
    content = plistlib.loads(path.read_bytes()) if path.is_file() else {}
    content.update(PREF_VALUES)
    path.write_bytes(plistlib.dumps(content, fmt=plistlib.FMT_BINARY))
    path.chmod(0o644)
    os.lchown(path, owner, 20 if owner == 501 else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--unixnu', type=Path, required=True, help='UniXNU checkout')
    parser.add_argument('--gib', type=int, default=100, help='Data container size in GiB')
    parser.add_argument('--output', type=Path, required=True, help='packed Data seed (.dbr)')
    parser.add_argument('--work', type=Path, default=None, help='scratch directory')
    args = parser.parse_args()

    if os.geteuid() != 0:
        raise SystemExit('run as root: the ownership copy and diskutil need it')
    unixnu = args.unixnu.resolve()
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        raise SystemExit(f'refuse to overwrite an existing seed: {output}')
    candidates = sorted(unixnu.glob('out/ipsw/*/*.dmg'), key=lambda path: path.stat().st_size)
    if not candidates:
        raise SystemExit('no extracted IPSW disk image; run "unixnu ipsw fetch OS" first')
    os_image = candidates[-1]
    print(f'os image: {os_image} ({os_image.stat().st_size} bytes)', flush=True)

    work = Path(args.work or tempfile.mkdtemp(prefix='data-seed-', dir=output.parent))
    work.mkdir(parents=True, exist_ok=True)
    os_mount = work / 'os-mount'
    seed_mount = work / 'seed-mount'
    raw = work / 'seed-32.cdr'
    base = work / 'seed-32.dbr'
    attached_seed = False
    try:
        attach(os_image, os_mount, owners='on')
        try:
            source = os_mount / 'private/var'
            if not (os_mount / 'sbin/launchd').is_file() or not source.is_dir():
                raise SystemExit('not an IPSW OS volume')
            subprocess.run(['hdiutil', 'create', '-size', '32m', '-layout', 'NONE', '-fs', 'APFS',
                            '-volname', 'Data', '-type', 'UDTO', str(raw)], check=True)
            attach(raw, seed_mount, owners='on')
            attached_seed = True
            counts = copy_var(source, seed_mount)
            print('copied: ' + json.dumps(counts), flush=True)
            for name, mode, uid, gid in RUNTIME_DIRS:
                path = seed_mount / name
                path.mkdir(parents=True, exist_ok=True)
                os.chmod(path, mode)
                os.lchown(path, uid, gid)
            for home, owner in (('root', 0), ('mobile', 501)):
                for name in ('backboardd', '.GlobalPreferences'):
                    merge_pref(seed_mount, home, name, owner)
            # Mirror the reference seed's launchd disabled database: root runs
            # launchd, so the file must be root-owned and readable. The
            # ngpu/daemons watchdogd shadow is NOT written: this port's 16.5
            # kernel has not been confirmed to mount that directory over the
            # sealed LaunchDaemons.
            launchd = seed_mount / 'db/com.apple.xpc.launchd'
            launchd.mkdir(parents=True, exist_ok=True)
            disabled = plistlib.dumps({'com.apple.watchdogd': True}, fmt=plistlib.FMT_XML)
            for name in ('disabled.plist', 'disabled.501.plist'):
                path = launchd / name
                path.write_bytes(disabled)
                path.chmod(0o644)
                os.lchown(path, 0, 0)
            os.chown(launchd, 0, 0)
            os.chmod(launchd, 0o755)
        finally:
            if attached_seed:
                detach(seed_mount)
            detach(os_mount)

        sys.path.insert(0, str(unixnu / 'drivers/DarwinBoot/Test'))
        import packed_ramdisk  # noqa: E402
        packed_ramdisk.pack(raw, base)
        subprocess.run([sys.executable, str(unixnu / 'scripts/seed-data-grow.py'), '--gib', str(args.gib),
                        str(base), str(output)], check=True)
    finally:
        if attached_seed:
            detach(seed_mount)
        detach(os_mount)

    sys.path.insert(0, str(unixnu / 'scripts'))
    from unixnu.runtime import seed_uuid  # noqa: E402
    identity = seed_uuid(unixnu, output)
    report = dict(seed=str(output), bytes=output.stat().st_size, sha256=sha256_file(output),
                  volume_uuid=identity, data_gib=args.gib, os_image=str(os_image),
                  os_image_bytes=os_image.stat().st_size, os_image_sha256=sha256_file(os_image),
                  first_install=True, preserve_for_future_builds=True,
                  launchd_disabled=['com.apple.watchdogd'])
    output.with_suffix(output.suffix + '.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2), flush=True)


if __name__ == '__main__':
    main()
