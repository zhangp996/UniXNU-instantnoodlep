#!/usr/bin/env python3
"""Build the IN2020 A650 GMU/GX bring-up objects into the Legacy display archive.

The A650 driver subset and ArmSmmu4K/AdrenoFirmware kits are kept under
package/a650 and compiled against the iOS 16.7.16 kernel recipes. The three
GMU/SQE/ZAP firmware inputs are verified against proprietary-files.txt hashes
and embedded into the archive for the R54/R55 GMU cold start and GX power tests.
"""
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = ROOT / 'kits/instantnoodlep'
A650 = PKG / 'a650'
DRIVER = A650 / 'Adreno650'
KITS = A650 / 'kits'
OUT = ROOT / 'build/native-legacy-display'
OBJ_DIR = ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
FIRMWARE = ROOT / '.cache/firmware/SM8250_A650_REFERENCE'
ARCHIVE = OUT / 'libNativeLegacyDisplay.late.a'
OUT.mkdir(parents=True, exist_ok=True)

if not ARCHIVE.is_file():
    raise SystemExit('missing display late archive; build-display.py must run first')


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def recipe(name):
    return json.loads((OBJ_DIR / name).read_text().strip().rstrip(','))


def compile_source(source, obj, compiler):
    args = iter(compiler['arguments'])
    command = []
    for value in args:
        if value == compiler['file']:
            command.append(str(source))
        elif value == '-o':
            next(args)
            command += ['-o', str(obj)]
        elif value in ('-MF', '-MJ', '-MT'):
            next(args)
        elif value == '-Xclang':
            arg = next(args)
            if not arg.startswith('-W'):
                command += [value, arg]
        elif not value.startswith('-W') and value not in ('-MD', '-MP'):
            command.append(value)
    for directory in (PKG, A650, DRIVER, KITS / 'ArmSmmu4K', KITS / 'AdrenoFirmware',
                      KITS / 'AdrenoPM4', ROOT / '.cache/xnu-work/osfmk'):
        command += ['-I', str(directory)]
    result = subprocess.run(command, cwd=compiler['directory'], capture_output=True, text=True)
    (OUT / ('a650-' + Path(obj).stem + '.log')).write_text(result.stdout + result.stderr)
    if result.returncode:
        raise SystemExit((result.stdout + result.stderr)[-6000:])


c = recipe('bsd/DEVELOPMENT/bsd_init.o.json')
cxx = recipe('iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')

firmware_inputs = {
    'gmu': ('a650_gmu.bin', 'df79fa8482fcc7587bb239b9c9e2b24bce4729893b990fe3f82b30da8175b01c'),
    'sqe': ('a650_sqe.fw', '2a6a0a8390434de2f27df2ec9d6fa7a30a31b32aa4e799aa75c809167c228a3f'),
    'zap': ('a650_zap.elf', 'b43bd7a7a93f2c488dad27ef550ffe8d1b5c5d098d1637d73e8c7b4c04cad058'),
}
assembly = OUT / 'Sm8250A650Firmware.S'
firmware = []
sections = ['.section __TEXT,__const\n']
for name, (filename, digest) in firmware_inputs.items():
    path = FIRMWARE / filename
    data = path.read_bytes()
    actual = hashlib.sha256(data).hexdigest()
    if actual != digest:
        raise SystemExit(f'{filename}: SHA-256 mismatch {actual} != {digest}')
    if name == 'zap':
        assert data[:6] == b'\x7fELF\x01\x01' and struct.unpack_from('<I', data, 28)[0] == 52
        assert struct.unpack_from('<HH', data, 42) == (32, 3)
        assert struct.unpack_from('<8I', data, 52) == (0, 0, 0, 0, 0x94, 0, 0x7000000, 0)
        assert struct.unpack_from('<8I', data, 84) == (0, 0x1000, 0x6000, 0x6000, 0x1a38, 0x2000, 0x2200000, 0x1000)
        assert struct.unpack_from('<8I', data, 116) == (1, 0x3000, 0x5000, 0x5000, 0x68c, 0x68c, 0x8000007, 0x100000)
    firmware.append(path)
    symbol = f'_native_gpu_{name}_firmware'
    sections.append(f'''
.p2align 2
.globl {symbol}
{symbol}:
.incbin "{path}"
.globl {symbol}_size
{symbol}_size:
.long {symbol}_size - {symbol}
''')
assembly.write_text(''.join(sections))
firmware_obj = assembly.with_suffix('.o')
run = subprocess.run([c['arguments'][0], '--target=arm64-apple-ios16.0.0', '-c', assembly,
                      '-o', firmware_obj], capture_output=True, text=True)
if run.returncode:
    raise SystemExit((run.stdout + run.stderr)[-6000:])

c_sources = sorted((KITS / 'ArmSmmu4K').glob('ArmSmmu4K*.c'))
c_sources += [KITS / 'AdrenoFirmware' / (name + '.c') for name in (
    'AdrenoFirmware', 'AdrenoHfi', 'AdrenoHfiStartup', 'AdrenoHfiVotes',
)]
c_sources += [KITS / 'AdrenoPM4' / 'AdrenoPM4.c']
c_sources += [A650 / 'A650Gmu.c']

vm_patched = OUT / 'NativeAdrenoVm.cpp'
patch = subprocess.run(['patch', '--binary', '--batch', '--forward', '--fuzz=0', '-o', str(vm_patched),
                        str(DRIVER / 'NativeAdrenoVm.cpp'), str(PKG / 'adreno650-upstream-import-alias.patch')],
                       capture_output=True, text=True)
if patch.returncode:
    raise SystemExit((patch.stdout + patch.stderr)[-6000:])
cpp_sources = [vm_patched]
cpp_sources += [DRIVER / (name + '.cpp') for name in (
    'NativeAdrenoMemory', 'NativeAdrenoCpu', 'NativeAdrenoGmuMemory', 'NativeAdrenoSmmuMemory',
    'NativeAdrenoSmmuContext', 'NativeAdrenoGmuContext', 'NativeAdrenoGpuContext',
    'NativeAdrenoRing', 'NativeAdrenoCpInit', 'NativeAdrenoIrq', 'NativeAdrenoSubmit',
    'NativeAdrenoTimer', 'NativeAdrenoUserClient', 'NativeAdrenoPublish',
)]
cpp_sources += [A650 / 'A650GpuState.cpp', PKG / 'Sm8250AliothCold.cpp', PKG / 'Sm8250AliothCp.cpp',
                PKG / 'Sm8250AliothZap.cpp', PKG / 'Sm8250AliothPublish.cpp', PKG / 'Sm8250AliothMetal.cpp']

objects = [firmware_obj]
for source in c_sources:
    obj = OUT / ('a650-' + source.stem + '.o')
    compile_source(source, obj, c)
    objects.append(obj)
for source in cpp_sources:
    obj = OUT / ('a650-' + source.stem + '.o')
    compile_source(source, obj, cxx)
    objects.append(obj)

# Staged accelerator class for the original IOGPUFamily discovery. Its static
# initializer is exported instead of running in __mod_init_func; the board
# register call runs it after IOGPUFamily is available. The base constructor,
# destructor and metaclass bindings come from the iOS 16 20H392 ABI record.
abi = json.loads((PKG / 'ioaccelerator-base-abi.json').read_text())
BASE = 'IOAcceleratorES'
mangled = f'{len(BASE)}{BASE}'
bindings = {
    f'__ZN{mangled}C2EPK11OSMetaClass': int(abi['protected_compatible_constructor_aliases'][0], 16),
    f'__ZN{mangled}D2Ev': int(abi['nondeleting_destructor'], 16),
    f'__ZN{mangled}10gMetaClassE': int(abi['metaclass'], 16),
}
accelerator_src = DRIVER / 'NativeAdrenoAccelerator.cpp'
accelerator_obj = OUT / 'a650-NativeAdrenoAccelerator.o'
compile_source(accelerator_src, accelerator_obj, cxx)
raw_obj = accelerator_obj.read_bytes()
ncmds = struct.unpack_from('<I', raw_obj, 16)[0]
off, symtab = 32, None
for _ in range(ncmds):
    cmd, cmdsize = struct.unpack_from('<II', raw_obj, off)
    if cmd == 2:
        symtab = struct.unpack_from('<4I', raw_obj, off + 8)
    off += cmdsize
if not symtab:
    raise SystemExit('NativeAdrenoAccelerator.o has no symbol table')
sy, count, st, _ = symtab
undefined = set()
for i in range(count):
    ix, typ = struct.unpack_from('<IB', raw_obj, sy + i * 16)
    end = raw_obj.index(0, st + ix)
    name = raw_obj[st + ix:end].decode()
    if (typ & 0xe) == 0 and BASE in name:
        undefined.add(name)
if undefined != set(bindings):
    raise SystemExit('unexpected IOAcceleratorES imports: %r' % sorted(undefined))
late_data = bytearray(raw_obj)
off = 32
for _ in range(ncmds):
    cmd, cmdsize = struct.unpack_from('<II', late_data, off)
    if cmd == 0x19:
        nsects = struct.unpack_from('<I', late_data, off + 64)[0]
        for j in range(nsects):
            sec = off + 72 + j * 80
            sectname = bytes(late_data[sec:sec + 16]).split(b'\0', 1)[0].decode()
            if sectname == '__mod_init_func':
                struct.pack_into('<Q', late_data, sec + 40, 0)
                struct.pack_into('<I', late_data, sec + 48, 0)
                struct.pack_into('<I', late_data, sec + 56, 0)
                struct.pack_into('<I', late_data, sec + 60, 0)
    elif cmd == 2:
        sy, count, st, _ = struct.unpack_from('<4I', late_data, off + 8)
        for i in range(count):
            ix, typ = struct.unpack_from('<IB', late_data, sy + i * 16)
            end = late_data.index(0, st + ix)
            if bytes(late_data[st + ix:end]).decode() == '__GLOBAL__sub_I_NativeAdrenoAccelerator.cpp':
                late_data[sy + i * 16 + 4] = typ | 1
    off += cmdsize
late_accel = OUT / 'a650-NativeAdrenoAccelerator.late.o'
late_accel.write_bytes(late_data)
asm = OUT / 'a650-accelerator-bindings.S'
asm.write_text(''.join(f'.globl {n}\n.set {n}, {a:#x}\n' for n, a in sorted(bindings.items())))
bind_obj = OUT / 'a650-accelerator-bindings.o'
run = subprocess.run([c['arguments'][0], '--target=arm64-apple-ios16.0.0', '-c', asm,
                      '-o', bind_obj], capture_output=True, text=True)
if run.returncode:
    raise SystemExit((run.stdout + run.stderr)[-6000:])
objects += [late_accel, bind_obj]

subprocess.run(['llvm-ar', 'rcs', str(ARCHIVE), *map(str, objects)], check=True)

report_path = ARCHIVE.with_name('build-report.json')
if report_path.is_file():
    report = json.loads(report_path.read_text())
    report['archive_sha256'] = sha(ARCHIVE)
    tracked = [PKG / 'Sm8250AliothGmu.h', PKG / 'Sm8250AliothCold.cpp',
               PKG / 'Sm8250AliothCp.cpp', PKG / 'Sm8250AliothCpTables.h',
               PKG / 'Sm8250AliothZap.cpp', PKG / 'Sm8250AliothPublish.cpp', PKG / 'Sm8250AliothMetal.cpp',
               PKG / 'ioaccelerator-base-abi.json', A650 / 'AdrenoMetal/OriginalAcceleratorABI.h',
               DRIVER / 'NativeAdrenoAccelerator.cpp',
               PKG / 'adreno650-upstream-import-alias.patch',
               A650 / 'A650Gmu.c', A650 / 'A650Gmu.h', A650 / 'A650GpuState.cpp', *firmware]
    tracked += [KITS / 'ArmSmmu4K' / p.name for p in (KITS / 'ArmSmmu4K').glob('ArmSmmu4K*.h')]
    tracked += [KITS / 'AdrenoFirmware' / p.name for p in (KITS / 'AdrenoFirmware').glob('*.h')]
    tracked += [KITS / 'AdrenoPM4' / p.name for p in (KITS / 'AdrenoPM4').glob('AdrenoPM4.h')]
    tracked += [DRIVER / p.name for p in DRIVER.glob('*.h')]
    for path in tracked:
        if path.is_file():
            report.setdefault('source_sha256', {})[str(path)] = sha(path)
    report_path.write_text(json.dumps(report, indent=2) + '\n')

print('PASS: A650 GMU/GX objects linked into %s' % ARCHIVE, flush=True)
