#!/usr/bin/env python3
"""Regenerate package/GpuFirmwareA650.c from the extracted OTA firmware.

Usage: scripts/embed-a650-firmware.py [DIR]   (default /opt/in2020/gpu-firmware)

See scripts/check-a650-firmware.py for the digest assertion that every kernel
build runs.  The output is a generated file; do not hand-edit the arrays.
"""
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OTA = Path(sys.argv[1]) if len(sys.argv) > 1 else Path('/opt/in2020/gpu-firmware')
IMAGES = [
    ('native_gpu_gmu_firmware', 'a650_gmu.bin', 'GMU image'),
    ('native_gpu_sqe_firmware', 'a650_sqe.fw', 'command processor SQE'),
    ('native_gpu_zap_firmware', 'a650_zap.elf', 'TrustZone PAS 13 zap shader, already ELF-laid-out in the OTA'),
]

lines = [
    '/* SPDX-License-Identifier: BSD-2-Clause-Patent */',
    '#include <stdint.h>',
    '',
    '/* Adreno 650 firmware compiled in, so the GPU line never reads a filesystem at boot.',
    ' *',
    ' * Source: IN2020 OTA OnePlus8ProHydrogen 15.H.45 (payload.bin -> vendor.img ->',
    ' * /vendor/firmware); the iOS 16.5 IPSW carries no Adreno firmware. The a650_zap.elf',
    ' * kept in the OTA is already laid out by its own ELF program headers; the .mdt/.b00/',
    ' * .b01/.b02 siblings are the packed form and are not used.',
    ' *',
    ' * Every image is asserted against its OTA md5/sha1 by',
    ' * scripts/check-a650-firmware.py before the archive is built.',
    ' * Regenerate with scripts/embed-a650-firmware.py, do not edit the arrays.',
    ' */',
    '',
]
for symbol, name, note in IMAGES:
    path = OTA / name
    if not path.is_file():
        raise SystemExit(f'missing {path}')
    data = path.read_bytes()
    md5 = hashlib.md5(data).hexdigest()
    sha1 = hashlib.sha1(data).hexdigest()
    lines.append(f'/* {name}: {len(data)} B, {note}. md5 {md5} sha1 {sha1} */')
    lines.append(f'const uint8_t {symbol}[] = {{')
    for at in range(0, len(data), 16):
        lines.append(','.join(str(byte) for byte in data[at:at + 16]) + ',')
    lines.append('};')
    lines.append(f'const uint32_t {symbol}_size = {len(data)};')
    lines.append('')
out = ROOT / 'package/GpuFirmwareA650.c'
out.write_text('\n'.join(lines) + '\n')
print(f'wrote {out} ({out.stat().st_size} B) from {OTA}')
