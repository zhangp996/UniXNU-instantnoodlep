#!/usr/bin/env python3
"""Build the device VerifiedRoot consumer archive for the IN2020 owner root.

The official owner path consumes an independently signed policy.  This board
links the policy into the kernel (as the source-storage profile does) instead
of using `XNU_VERIFIED_ROOT_PROBE`: the probe forces the prelinked crypto
bootstrap, while this board runs the official source corecrypto profile
(`CONFIG_XNU_SOURCE_CORECRYPTO14=y`, `CONFIG_XNU_CRYPTO_BOOTSTRAP=source`).

The archive carries the owner anchor and the signed OS/SystemOS manifests
produced by `scripts/build-ufs145-root-policies.py`, and compiles the
unmodified `kits/VerifiedRoot/src/verified_root.c` and
`kits/VerifiedRoot/adapters/xnu_crypto.c`.  `NativeUfs` selects the one policy
whose signed image size equals a window and verifies every 4 KiB read.

Runs as a `[kernel].archives` recipe in the resolved build tree.
"""
import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEVICE = Path(os.environ.get('UNIXNU_DEVICE', '/opt/in2020/ufs52b-dev'))
OUT = ROOT / 'build/ufs145-verified-root'
POLICY_RECORD = DEVICE / 'build/ufs145-root-policies.json'


def fail(message):
    raise SystemExit(f'ufs145 verified root: {message}')


def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for chunk in iter(lambda: stream.read(8 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    if not POLICY_RECORD.is_file():
        fail(f'{POLICY_RECORD} missing; run scripts/build-ufs145-root-policies.py first')
    record = json.loads(POLICY_RECORD.read_text())
    windows = record.get('windows', {})
    if sorted(windows) != ['OS', 'SystemOS']:
        fail(f'expected the OS and SystemOS policies, got {sorted(windows)}')
    anchors = {entry['trusted_key_sha256'] for entry in windows.values()}
    if len(anchors) != 1:
        fail('the policies were not signed by one owner key')
    key = Path(windows['OS']['trusted_key'])
    if sha256(key) != windows['OS']['trusted_key_sha256']:
        fail('the owner anchor changed after policy generation')
    for name, entry in windows.items():
        manifest = Path(entry['manifest'])
        if not manifest.is_file():
            fail(f'{name}: {manifest} missing')
        if sha256(manifest) != entry['manifest_sha256']:
            fail(f'{name}: signed manifest digest changed')
        body = manifest.read_bytes()
        if len(body) < 544 or struct.unpack_from('<Q', body, 24)[0] != entry['image_bytes']:
            fail(f'{name}: signed manifest does not describe the window size')
        if body[56:88].hex() != entry['image_sha256']:
            fail(f'{name}: signed manifest does not describe the window image')
    OUT.mkdir(parents=True, exist_ok=True)
    config = os.environ.get('UNIXNU_XNU_CONFIG') or 'DEVELOPMENT'
    obj = ROOT / 'build/xnu/ios-obj' / (config + '_ARM64_BCM2837')
    recipe = obj / 'bsd' / config / 'bsd_init.o.json'
    if not recipe.is_file():
        fail(f'{recipe} missing (run the kernel bootstrap pass first)')
    compile_record = json.loads(recipe.read_text().strip().rstrip(','))
    os_manifest, cache_manifest = Path(windows['OS']['manifest']), Path(windows['SystemOS']['manifest'])
    assembly = OUT / 'inputs.S'
    assembly.write_text(
        '// Generated owner policy inputs; the local installation anchor signs these windows.\n'
        '.section __DATA_CONST,__const\n'
        '.balign 8\n'
        '.globl _verified_root_manifest, _verified_root_manifest_bytes\n'
        '_verified_root_manifest:\n'
        f'.incbin "{os_manifest}"\n'
        '_verified_root_manifest_bytes:\n'
        '.quad . - _verified_root_manifest\n'
        '.balign 8\n'
        '.globl _verified_root_systemos_manifest\n'
        '_verified_root_systemos_manifest:\n'
        f'.incbin "{cache_manifest}"\n'
        '.balign 8\n'
        '.globl _verified_root_key\n'
        '_verified_root_key:\n'
        f'.incbin "{key}"\n'
        '.balign 8\n'
        '.globl _verified_root_policies, _verified_root_policy_count\n'
        '_verified_root_policies:\n'
        f'.quad _verified_root_manifest, {os_manifest.stat().st_size}\n'
        f'.quad _verified_root_systemos_manifest, {cache_manifest.stat().st_size}\n'
        '_verified_root_policy_count:\n'
        '.quad 2\n')
    sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
    subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-isysroot', sdk, '-c',
                    str(assembly), '-o', str(OUT / 'inputs.o')], check=True)
    objects = [OUT / 'inputs.o']
    for source in (ROOT / 'kits/VerifiedRoot/src/verified_root.c',
                   ROOT / 'kits/VerifiedRoot/adapters/xnu_crypto.c'):
        destination = OUT / (source.stem + '.o')
        arguments = compile_record['arguments']
        command, index = [], 0
        while index < len(arguments):
            value = arguments[index]
            if value == compile_record['file']:
                command.append(str(source))
            elif value == '-o':
                command += ['-o', str(destination)]
                index += 1
            elif value in ('-MF', '-MJ'):
                index += 1
            elif value not in ('-MD', '-MP'):
                command.append(value)
            index += 1
        # The official probe builder uses -Werror.  The five -Wno-* flags are
        # the toolchain-specific warnings the kit sources trigger on this Linux
        # clang (missing include dirs, unsafe-buffer, shadow-header,
        # declaration-after-statement); everything else is an error again.
        command += ['-I', str(ROOT / 'kits/VerifiedRoot/include'),
                    '-Wno-missing-include-dirs', '-Wno-unsafe-buffer-usage',
                    '-Wno-shadow-header', '-Wno-declaration-after-statement',
                    '-Wno-reserved-identifier', '-Werror']
        result = subprocess.run(command, cwd=compile_record['directory'],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        (OUT / (source.stem + '.log')).write_text(result.stdout)
        if result.returncode:
            fail(f'{source.name} compile failed:\n{result.stdout[-4000:]}')
        objects.append(destination)
    archive = OUT / 'libVerifiedRootProbe.a'
    archive.unlink(missing_ok=True)
    subprocess.run(['xcrun', 'ar', 'rcs', archive, *objects], check=True)
    inputs = dict(version=1, archive=str(archive), archive_sha256=sha256(archive),
                  trusted_key_sha256=windows['OS']['trusted_key_sha256'],
                  userdata_image_sha256=record.get('userdata_image_sha256'),
                  policies={name: dict(image_bytes=entry['image_bytes'],
                                       image_sha256=entry['image_sha256'],
                                       volume_uuid=entry['volume_uuid'],
                                       blocks_verified=entry['blocks_verified'],
                                       manifest_sha256=entry['manifest_sha256'])
                            for name, entry in windows.items()},
                  crypto='source corecrypto (CONFIG_XNU_SOURCE_CORECRYPTO14)',
                  verified_root_probe=False)
    (OUT / 'inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    print(f'ufs145 verified root: {archive} ({archive.stat().st_size} bytes)')


if __name__ == '__main__':
    main()
