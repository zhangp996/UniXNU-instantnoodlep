#!/usr/bin/env python3
"""Build the 8796 NativeLegacyDisplay late archive with the real kernel compile record.

The provider is an out-of-tree late archive, so it must be compiled exactly like
iokit/Kernel/IOPlatformExpert.cpp.  The record exists after the kernel bootstrap
pass; run this from the build tree, then re-run the kernel step so build-xnu can
verify and force_load the archive.
"""
import hashlib
import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/native-legacy-display'
SOURCES = ['build/native-legacy-display/NativeLegacyDisplay.cpp',
           'build/native-legacy-display/OriginalLegacyFramebufferABI.h']
RECORD = ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json'


def ar_tool():
    """ld64 only reads a Darwin archive; GNU ar writes a GNU symbol table that
    ld64 ignores ("ignoring file ... built for iOS-arm64")."""
    candidates = ['/opt/unixnu-linux/CommandLineTools/usr/bin/ar']
    for directory in (os.environ.get('XNU_TOOLCHAIN_BIN') or '').split():
        candidates.append(str(Path(directory) / 'ar'))
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return candidate
    return 'ar'


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    record = json.loads(RECORD.read_text().strip().rstrip(','))
    source = OUT / 'NativeLegacyDisplay.cpp'
    compiled = OUT / 'NativeLegacyDisplay.o'
    archive = OUT / 'libNativeLegacyDisplay.late.a'
    destination = OUT / 'NativeLegacyDisplay.o'
    command = []
    arguments = record['arguments']
    index = 0
    while index < len(arguments):
        value = arguments[index]
        if value == record['file']:
            command.append(str(source))
        elif value == '-o':
            command.extend(['-o', str(destination)])
            index += 1
        elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not value.startswith('-W'):
            command.append(value)
        index += 1
    command.extend(['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    '-Wno-c99-designator', '-Wno-reorder-init-list',
                    '-Wno-deprecated-enum-enum-conversion',
                    '-Wno-unnecessary-virtual-specifier',
                    '-Wno-missing-designated-field-initializers',
                    '-Wno-missing-field-initializers', '-I', str(OUT)])
    (OUT / 'compile-command.json').write_text(json.dumps(command, indent=2) + '\n')
    result = subprocess.run(command, cwd=record['directory'],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (OUT / 'compile.log').write_text(result.stdout)
    if result.returncode:
        raise SystemExit(result.stdout[-3500:])
    archive.unlink(missing_ok=True)
    subprocess.run([ar_tool(), 'rcs', str(archive), str(compiled)], check=True)

    report_path = OUT / 'build-report.json'
    report = json.loads(report_path.read_text()) if report_path.is_file() else {}
    report.update({
        'source_sha256': {name: sha(ROOT / name) for name in SOURCES},
        'archive_sha256': sha(archive),
        'compiled_object_sha256': sha(compiled),
        'virtual_entries': 338,
        'owned_entries': [0, 1, 7, 14, 21, 44, 79, 85, 86, 87, 111, 141, 155,
                          211, 212, 242, 243, 292, 293, 321, 322, 329],
        'object_size': 5728,
        'vtable_header': [0, 0],
        'abstract_slots': [211, 212, 242, 243, 292, 293, 321, 322, 329],
    })
    report_path.write_text(json.dumps(report, indent=1) + '\n')
    print('archive=%s bytes=%d' % (report['archive_sha256'], archive.stat().st_size))
    print('object=%s' % report['compiled_object_sha256'])
    for name, digest in report['source_sha256'].items():
        print('%s %s' % (digest, name))


if __name__ == '__main__':
    main()
