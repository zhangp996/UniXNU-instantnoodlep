#!/usr/bin/env python3
"""Build build/adreno650/libAdreno650.a for the SM8250 Adreno 650 GPU line.

E4: the component and its kit output use the A650 name.  The kernel's
CONFIG_XNU_NATIVE_ADRENO path still names build/adreno740/libAdreno740.a (the
official Adreno740 interface path), so a byte-identical copy is left there as
the compatibility alias; the two paths are one archive.  Sources:

  * kits/ArmSmmu4K, kits/AdrenoPM4, kits/AdrenoFirmware (selected components)
  * drivers/Adreno650 @ 6effc7352a8f1d3d20ec400a22db21813863c369, the A6xx device
    branch of Adreno740 (GPU context, ring, CP start, GMU context, user client)
  * package/A650Gmu.c (board A650 cold start and HFI votes)
  * package/GpuProbe.cpp (board GPU probe, default-off, alioth-gpu=<mode> style)
  * package/GpuFirmwareA650.c (the three OTA images compiled in)

The OTA digests are asserted before anything is compiled: see
scripts/check-a650-firmware.py.  The staged IOAcceleratorES accelerator that the
Metal userspace path needs is deliberately not built here: its base addresses
are audited for the 10063/sheng kernelcache (scripts/data/ioaccelerator-base-abi.json),
not for xnu-8796, so it must be re-audited before it can be linked.  The probe is
compiled with PIPA_GPU_ACCELERATOR=0, i.e. the kernel driver path up to mode 11.
"""
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEVICE = Path(os.environ['UNIXNU_DEVICE']) if os.environ.get('UNIXNU_DEVICE') else None

# The OTA-proven bytes are a build input; fail before compiling when they drift.
subprocess.run([sys.executable, str(ROOT / 'scripts/check-a650-firmware.py')], check=True)

config_target = os.environ.get('CONFIG_XNU_KERNEL_CONFIG') or 'DEVELOPMENT'
c_recipe_path = ROOT / ('build/xnu/ios-obj/%s_ARM64_BCM2837/bsd/%s/bsd_init.o.json'
                        % (config_target, config_target))
cxx_recipe_path = ROOT / ('build/xnu/ios-obj/%s_ARM64_BCM2837/iokit/%s/IOPlatformExpert.cpo.json'
                          % (config_target, config_target))
if not c_recipe_path.is_file() or not cxx_recipe_path.is_file():
    raise SystemExit('compile records missing; run the kernel bootstrap pass first')
c_recipe = json.loads(c_recipe_path.read_text().strip().rstrip(','))
cxx_recipe = json.loads(cxx_recipe_path.read_text().strip().rstrip(','))

out = ROOT / 'build/adreno650'
out.mkdir(parents=True, exist_ok=True)

driver_candidates = [Path(os.environ['ADRENO650_DRIVER'])] if os.environ.get('ADRENO650_DRIVER') else []
if DEVICE:
    driver_candidates.append(DEVICE / 'drivers/Adreno650')
driver_candidates.append(ROOT / 'drivers/Adreno650')
driver = next((path for path in driver_candidates if (path / 'NativeAdrenoGpuContext.cpp').is_file()), None)
if driver is None:
    raise SystemExit('no Adreno650 source; tried: ' + ', '.join(str(path) for path in driver_candidates))

KITS = ROOT / 'kits'
BOARD = next((path.parent for path in sorted(KITS.glob('*/GpuProbe.cpp'))), None)
if BOARD is None and DEVICE:
    BOARD = DEVICE / 'package'
if BOARD is None or not (BOARD / 'GpuProbe.cpp').is_file():
    raise SystemExit('no board GPU package (GpuProbe.cpp) in the tree or the device repository')
PIPA = next(iter(sorted(KITS.glob('*/pipa/A650Gmu.c'))), BOARD / 'pipa/A650Gmu.c')
if not PIPA.is_file():
    raise SystemExit('no A650Gmu.c board cold start')

sources = sorted(KITS.joinpath('ArmSmmu4K').glob('ArmSmmu4K*.c')) + [KITS / 'AdrenoPM4' / 'AdrenoPM4.c']
sources += [KITS / 'AdrenoFirmware' / (name + '.c') for name in
            ('AdrenoFirmware', 'AdrenoHfi', 'AdrenoHfiStartup', 'AdrenoHfiVotes')]
sources += [driver / (name + '.cpp') for name in (
    'NativeAdrenoGpuContext', 'NativeAdrenoSmmuContext', 'NativeAdrenoSmmuMemory',
    'NativeAdrenoMemory', 'NativeAdrenoCpu', 'NativeAdrenoVm', 'NativeAdrenoRing',
    'NativeAdrenoSubmit', 'NativeAdrenoTimer', 'NativeAdrenoUserClient',
    'NativeAdrenoPublish', 'NativeAdrenoCpInit', 'NativeAdrenoIrq',
    'NativeAdrenoGmuContext', 'NativeAdrenoGmuMemory', 'NativeAdrenoPreempt')]
sources += [PIPA, BOARD / 'GpuProbe.cpp', BOARD / 'GpuFirmwareA650.c', BOARD / 'A650Stubs.c']

missing = [str(source) for source in sources if not source.is_file()]
if missing:
    raise SystemExit('missing A650 build inputs:\n  ' + '\n  '.join(missing))

COMMON_INCLUDES = [
    '-I', str(KITS / 'AdrenoPM4'), '-I', str(KITS / 'ArmSmmu4K'), '-I', str(KITS / 'AdrenoFirmware'),
    '-I', str(PIPA.parent), '-I', str(driver), '-I', str(BOARD),
    '-I', str(ROOT / '.cache/xnu-work/osfmk'),
]
WARNINGS = [
    '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-incompatible-sysroot',
    '-Wno-c99-designator', '-Wno-missing-field-initializers',
    '-Wno-missing-designated-field-initializers', '-Wno-reorder-init-list',
    '-Wno-deprecated-enum-enum-conversion', '-Wno-unnecessary-virtual-specifier',
    '-Wno-unused-but-set-variable', '-Wno-unused-function', '-Wno-missing-prototypes',
]


def command_for(source, recipe, obj):
    command, index = [], 0
    arguments = recipe['arguments']
    while index < len(arguments):
        value = arguments[index]
        if value == recipe['file']:
            command.append(str(source))
        elif value == '-o':
            command += ['-o', str(obj)]
            index += 1
        elif value in ('-MF', '-MJ'):
            index += 1
        elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not value.startswith('-W') and value not in ('-MD', '-MP'):
            command.append(value)
        index += 1
    command += COMMON_INCLUDES + WARNINGS
    return command


objects = []
for source in sources:
    recipe = c_recipe if source.suffix == '.c' else cxx_recipe
    obj = out / (source.stem + ('.kit.o' if source.suffix == '.c' else '.o'))
    command = command_for(source, recipe, obj)
    if source.name == 'GpuProbe.cpp':
        command.append('-DPIPA_GPU_ACCELERATOR=0')
    result = subprocess.run(command, cwd=recipe['directory'], capture_output=True, text=True)
    if result.returncode:
        sys.exit(str(source) + ':\n' + result.stderr[-4000:])
    objects.append(obj)

archive = out / 'libAdreno650.a'
archive.unlink(missing_ok=True)
subprocess.run(['xcrun', 'ar', 'rcs', archive, *objects], check=True)
legacy = ROOT / 'build/adreno740'
legacy.mkdir(parents=True, exist_ok=True)
shutil.copyfile(archive, legacy / 'libAdreno740.a')
print('PASS: %d Adreno 650 objects archived into %s (alias %s)'
      % (len(objects), archive, legacy / 'libAdreno740.a'))

nm = subprocess.run(['xcrun', 'nm', '-gP', str(archive)], capture_output=True, text=True, check=True).stdout.splitlines()
defined = {fields[0] for fields in (line.split() for line in nm) if len(fields) > 1 and fields[1] in 'TSDBC'}
undefined = {fields[0] for fields in (line.split() for line in nm) if len(fields) > 1 and fields[1] == 'U'}
missing_native = sorted(symbol for symbol in undefined - defined
                        if re.search(r'NativeAdreno|native_adreno|ArmSmmu4K|AdrenoPM4|AdrenoHfi|AdrenoFirmware|A650Gmu', symbol))
if missing_native:
    sys.exit('NativeAdreno symbols used but not built here: ' + ', '.join(missing_native))
required = ('_NativeAdrenoGpuContextBringup', '_NativeAdrenoGpuContextBuffers', '_NativeAdrenoGpuContextVm',
            '_native_adreno_publish', '_ArmSmmu4KAttachStreams', '_AdrenoPM4Type7',
            '_NativeAdrenoGmuContextBringupRoutes', '_NativeAdrenoGmuContextPayloads',
            '_A650GmuColdStart', '_A650GmuBuildStartup')
absent = [symbol for symbol in required if symbol not in defined]
if absent:
    sys.exit('Required definitions absent: ' + ', '.join(absent))
print('PASS: Adreno 650 archive verified with %d objects' % len(objects))
