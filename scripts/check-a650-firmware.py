#!/usr/bin/env python3
"""Assert the embedded Adreno 650 firmware bytes against the OTA-proven digests.

The board carries three images compiled into package/GpuFirmwareA650.c so the
GPU line never depends on a filesystem read at boot.  This check is run by
scripts/build-adreno650.py before it compiles anything, so every kernel build
re-proves the bytes it will ship.  Expected values come from the IN2020 OTA
(OnePlus8ProHydrogen 15.H.45 / payload.bin -> vendor.img -> /vendor/firmware):

  a650_gmu.bin 41548 B md5 a2b9504e3d1cb8686ae7fcca21a11e1a sha1 c744acb10afb7c980d333c5b6521e2a18993ff14
  a650_sqe.fw  31488 B md5 540773bd30e4713fa32b9eb2b869ef8c sha1 12a8b97c9dd9de7eb759dada1ae11c5cdc08a2a2
  a650_zap.elf 13964 B md5 3824a0ef7c15ff463e1a74492b18f7d9 sha1 25d57492dd337189b1041d4bfa5cb7cad63b20e2
"""
import hashlib
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OTA_DIR = Path('/opt/in2020/gpu-firmware')


def locate_firmware():
    candidates = [ROOT / 'package' / 'GpuFirmwareA650.c']
    candidates += sorted(ROOT.glob('kits/*/GpuFirmwareA650.c'))
    if os.environ.get('UNIXNU_DEVICE'):
        candidates.append(Path(os.environ['UNIXNU_DEVICE']) / 'package' / 'GpuFirmwareA650.c')
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise SystemExit('FAIL GpuFirmwareA650.c not found; tried: ' + ', '.join(str(c) for c in candidates))


FIRMWARE_C = locate_firmware()

EXPECTED = {
    'native_gpu_gmu_firmware': (
        'a2b9504e3d1cb8686ae7fcca21a11e1a',
        'c744acb10afb7c980d333c5b6521e2a18993ff14', 41548, 'a650_gmu.bin'),
    'native_gpu_sqe_firmware': (
        '540773bd30e4713fa32b9eb2b869ef8c',
        '12a8b97c9dd9de7eb759dada1ae11c5cdc08a2a2', 31488, 'a650_sqe.fw'),
    'native_gpu_zap_firmware': (
        '3824a0ef7c15ff463e1a74492b18f7d9',
        '25d57492dd337189b1041d4bfa5cb7cad63b20e2', 13964, 'a650_zap.elf'),
}


def array_bytes(text, name):
    match = re.search(r'const\s+uint8_t\s+' + name + r'\[\]\s*=\s*\{(.*?)\};', text, re.S)
    if not match:
        raise SystemExit(f'FAIL {name}: array not found in {FIRMWARE_C}')
    body = re.sub(r'/\*.*?\*/', '', match.group(1), flags=re.S)
    body = re.sub(r'//[^\n]*', '', body)
    values = re.findall(r'\d+', body)
    return bytes(int(value, 10) for value in values)


def size_constant(text, name):
    match = re.search(r'const\s+uint32_t\s+' + name + r'_size\s*=\s*(\d+)\s*;', text)
    if not match:
        raise SystemExit(f'FAIL {name}_size: constant not found in {FIRMWARE_C}')
    return int(match.group(1))


def main():
    if not FIRMWARE_C.is_file():
        raise SystemExit(f'FAIL missing {FIRMWARE_C}')
    text = FIRMWARE_C.read_text()
    failures = 0
    for name, (want_md5, want_sha1, want_size, ota_name) in EXPECTED.items():
        data = array_bytes(text, name)
        declared = size_constant(text, name)
        md5 = hashlib.md5(data).hexdigest()
        sha1 = hashlib.sha1(data).hexdigest()
        problems = []
        if len(data) != want_size:
            problems.append(f'length {len(data)} != {want_size}')
        if declared != want_size:
            problems.append(f'{name}_size {declared} != {want_size}')
        if md5 != want_md5:
            problems.append(f'md5 {md5} != {want_md5}')
        if sha1 != want_sha1:
            problems.append(f'sha1 {sha1} != {want_sha1}')
        source = OTA_DIR / ota_name
        if source.is_file():
            raw = source.read_bytes()
            if hashlib.md5(raw).hexdigest() != want_md5 or hashlib.sha1(raw).hexdigest() != want_sha1:
                problems.append(f'{source} does not match the expected digests')
            if raw != data:
                problems.append(f'embedded bytes differ from {source}')
        if problems:
            failures += 1
            print(f'FAIL {ota_name}: ' + '; '.join(problems))
        else:
            print(f'PASS {ota_name}: {len(data)} B md5 {md5} sha1 {sha1}')
    if failures:
        raise SystemExit(f'{failures} A650 firmware image(s) failed the digest assertion')
    print('PASS a650 firmware: all three embedded images match the OTA md5/sha1')


if __name__ == '__main__':
    main()
