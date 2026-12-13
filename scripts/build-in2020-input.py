#!/usr/bin/env python3
"""Build the IN2020 input bring-up diagnostic archive against this tree's own ABI.

The archive is force-loaded into the kernel by CONFIG_XNU_EXTRA_LD_ARCHIVES and
provides in2020_input_diag(), called weakly from bsd_init() by
patches/xnu/zzz-in2020-input-diag.patch. It is stage 1/2 of
docs/porting/input: a device-tree resource check and a read-only pad look; no
I2C transfer, no chip identification and no HID report are performed.

The command line is replayed from the target tree's own pe_kprintf.o.json
record, so the object matches the kernel ABI and toolchain exactly. Run after
the kernel bootstrap pass has left its compile records behind.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# The device repository is not materialised into the build tree for board-only
# drivers; the build exports UNIXNU_DEVICE, so use it and keep a tree fallback.
DEVICE = Path(os.environ['UNIXNU_DEVICE']) if os.environ.get('UNIXNU_DEVICE') else None
MODULE = (DEVICE / 'drivers/In2020Input'
          if DEVICE and (DEVICE / 'drivers/In2020Input/TouchDiag.c').is_file()
          else ROOT / 'drivers/In2020Input')
OUT = ROOT / 'build/in2020-input'
from kernel_target import kernel_config  # noqa: E402

RECORD = (ROOT / 'build/xnu/ios-obj' / (kernel_config() + '_ARM64_BCM2837')
          / 'pexpert' / kernel_config() / 'pe_kprintf.o.json')
SOURCES = ('TouchDiag.c', 'GeniI2c.c', 'S6SY791.c', 'NativeHidInput.c')

if not RECORD.is_file():
    sys.exit('missing compile record ' + str(RECORD) + '; run the kernel bootstrap pass first')

record = json.loads(RECORD.read_text().strip().rstrip(','))
OUT.mkdir(parents=True, exist_ok=True)

prefix = os.environ.get('CLT_PREFIX', '')
toolchain_ar = Path(prefix, 'bin/ar') if prefix else None
ar = shutil.which('llvm-ar') or (str(toolchain_ar) if toolchain_ar and toolchain_ar.is_file()
                                 else shutil.which('ar'))
nm = shutil.which('llvm-nm') or shutil.which('nm')
if not ar or not nm:
    sys.exit('no archiver or nm found')

flags = ['-I', str(MODULE), '-Wall', '-Wextra', '-Wno-unused-parameter']
objects, log = [], []
report = {'module': str(MODULE), 'record': str(RECORD), 'record_file': record['file'],
          'sources': {}, 'hardware_verified': False}


def replay(source, destination):
    command, index, arguments = [], 0, record['arguments']
    while index < len(arguments):
        value = arguments[index]
        if value == record['file']:
            command.append(str(source))
        elif value in ('-MF', '-MT', '-MQ'):
            index += 2
            continue
        elif value == '-o':
            command.extend(['-o', str(destination)])
            index += 1
        else:
            command.append(value)
        index += 1
    return command + flags


failures = 0
for unit in SOURCES:
    source = MODULE / unit
    destination = OUT / (Path(unit).stem + '.o')
    command = replay(source, destination)
    result = subprocess.run(command, cwd=record['directory'], capture_output=True, text=True)
    log.append('== ' + unit + ' rc=' + str(result.returncode) + '\n'
               + command[0] + ' ...\n' + result.stdout + result.stderr)
    if result.returncode:
        failures += 1
        continue
    objects.append(destination)
    report['sources'][unit] = {'sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
                               'object_bytes': destination.stat().st_size}

(OUT / 'compile.log').write_text('\n'.join(log) + '\n')
if failures or len(objects) != len(SOURCES):
    print('\n'.join(log)[-6000:])
    sys.exit(str(failures) + ' input unit(s) failed to compile; see ' + str(OUT / 'compile.log'))

archive = OUT / 'libIn2020Input.a'
archive.unlink(missing_ok=True)
environment = dict(os.environ, ZERO_AR_DATE='1')
for flags_ar in ('rcsD', 'rcs'):
    result = subprocess.run([ar, flags_ar, str(archive), *[str(path) for path in objects]],
                            capture_output=True, text=True, env=environment)
    if result.returncode == 0:
        break
else:
    sys.exit('archiver failed:\n' + result.stdout + result.stderr)

imports, exports = set(), set()
for path in objects:
    undefined = subprocess.run([nm, '-u', str(path)], capture_output=True, text=True)
    for line in undefined.stdout.splitlines():
        fields = line.split()
        if fields and len(fields) <= 2:
            name = fields[-1]
            if name.startswith('_') and not name.startswith('___'):
                imports.add(name)
    defined = subprocess.run([nm, '-g', str(path)], capture_output=True, text=True)
    for line in defined.stdout.splitlines():
        fields = line.split()
        if len(fields) >= 3 and fields[-2] not in ('U', 'u'):
            exports.add(fields[-1])

report.update({'archive': str(archive),
               'archive_sha256': hashlib.sha256(archive.read_bytes()).hexdigest(),
               'archive_bytes': archive.stat().st_size,
               'objects': [path.name for path in objects],
               'external_imports': sorted(imports),
               'exports': sorted(exports)})
(OUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print('In2020Input: ' + str(len(objects)) + ' units, ' + str(archive.stat().st_size)
      + ' B archive, sha256 ' + report['archive_sha256'])
