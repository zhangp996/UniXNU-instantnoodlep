#!/usr/bin/env python3
"""Adapt the SM8250 S6SY791 HID publisher to the iOS 16.7.16 IOHIDFamily ABI.

Original IOHIDDevice facts for iPhone10,3 20H392 (kernelcache
2ec297bac95bcba01046fd0148e97e7e5885c05a6c18827f39f534ba375c1221):
  208-byte instance, 207-slot vtable, pure slot 180.
The prelinked kernel applies slide -0xdc4000 to the original kext addresses.
"""
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = ROOT / 'kits/instantnoodlep'
OUT = ROOT / 'build/sheng-hid-input'
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from native_prelink import macho, backed_offset

SLIDE = -0xdc4000
# Original unslid 20H392 IOHIDDevice facts from the audited Apple facts.
UNSLID_VPTR = 0xfffffff006cbe2d0
UNSLID_META = 0xfffffff007a128e0
UNSLID_CTOR = 0xfffffff005726b9c
UNSLID_DTOR = 0xfffffff005726bbc
SLOTS = 207
# Verify original constructor bytes after slide.
CTOR_BYTES = bytes.fromhex('fd7bbfa9fd030091c2d60094c8ac009008410b91080000f9fd7bc1a8c0035fd6')

kernel_path = ROOT.parent / 'kernel/kernel.macho'
if not kernel_path.is_file():
    raise SystemExit('missing prelinked kernel.macho for HID ABI qualification')
kernel = kernel_path.read_bytes()
image = macho(kernel)


def read(va, size):
    at = backed_offset(image['segments'], va, size, len(kernel))
    return kernel[at:at + size]


vptr = UNSLID_VPTR + SLIDE
meta = UNSLID_META + SLIDE
ctor = UNSLID_CTOR + SLIDE
dtor = UNSLID_DTOR + SLIDE
if read(ctor, len(CTOR_BYTES)) != CTOR_BYTES:
    raise SystemExit('unexpected original IOHIDDevice constructor bytes')
methods = struct.unpack('<%dQ' % SLOTS, read(vptr, SLOTS * 8))
if not all(methods) or read(vptr + SLOTS * 8, 24) != bytes(24):
    raise SystemExit('unexpected 207-slot IOHIDDevice vtable extent')
print('IOHIDDevice 20H392 ABI: vptr=%#x meta=%#x ctor=%#x dtor=%#x slots=%d' %
      (vptr, meta, ctor, dtor, SLOTS), flush=True)

# Generate the opaque original IOHIDDevice declaration (same 207-slot layout).
header = '''// Generated from the audited original iPhone 20H392 IOHIDDevice facts.
#pragma once
#include <IOKit/IOService.h>
#include <IOKit/IOMemoryDescriptor.h>
class IOHIDDevice : public IOService {
 OSDeclareAbstractStructors(IOHIDDevice)
 unsigned char originalPrivate[0xd0-sizeof(IOService)];
public:
 using IOService::setProperty;
 IOReturn Dispatch(IORPC) override;
 void free() override;
 bool init(OSDictionary *properties=nullptr) override;
 bool setProperty(const OSSymbol *,OSObject *) override;
 bool willTerminate(IOService *,IOOptionBits) override;
 IOReturn configureReport(IOReportChannelList *,IOReportConfigureAction,void *,void *) override;
 IOReturn updateReport(IOReportChannelList *,IOReportUpdateAction,void *,void *) override;
 bool start(IOService *) override;
 void stop(IOService *) override;
 bool handleOpen(IOService *,IOOptionBits,void *) override;
 void handleClose(IOService *,IOOptionBits) override;
 bool handleIsOpen(const IOService *) const override;
 bool matchPropertyTable(OSDictionary *,SInt32 *) override;
 IOReturn message(UInt32,IOService *,void *) override;
 IOReturn newUserClient(task_t,void *,UInt32,OSDictionary *,IOUserClient **) override;
'''
for i in range(168, SLOTS):
    if i == 171:
        header += ' virtual OSString *newTransportString() const;\n'
    elif i == 173:
        header += ' virtual OSString *newProductString() const;\n'
    elif i == 180:
        header += ' virtual IOReturn newReportDescriptor(IOMemoryDescriptor **) const=0;\n'
    elif i == 181:
        header += ' virtual IOReturn handleReport(IOMemoryDescriptor *,unsigned,IOOptionBits);\n'
    else:
        header += ' virtual __attribute__((deprecated("Unqualified prototype: never call from source"))) void opaque%d();\n' % i
header += '};\nstatic_assert(sizeof(IOHIDDevice)==0xd0,"Original device instance size");\n'
(OUT / 'OriginalHidDeviceABI.h').write_text(header)

recipe = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
                    .read_text().strip().rstrip(','))


def compile_source(src, obj):
    args = recipe['arguments']
    cmd = []
    i = 0
    while i < len(args):
        value = args[i]
        if value == recipe['file']:
            cmd.append(str(src))
        elif value in ('-o', '-MF', '-MT', '-MJ'):
            if value == '-o':
                cmd += ['-o', str(obj)]
            i += 1
        elif value == '-Xclang' and i + 1 < len(args) and args[i + 1].startswith('-W'):
            i += 1
        elif not value.startswith('-W'):
            cmd.append(value)
        i += 1
    cmd += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
            '-Wno-c99-designator', '-Wno-reorder-init-list',
            '-Wno-deprecated-enum-enum-conversion', '-Wno-unnecessary-virtual-specifier',
            '-Wno-missing-designated-field-initializers',
            '-I', str(OUT), '-I', str(PKG), '-I', str(ROOT / '.cache/xnu-work/osfmk'),
            '-mgeneral-regs-only']
    log = OUT / (Path(obj).stem + '.log')
    result = subprocess.run(cmd, cwd=recipe['directory'], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, timeout=180)
    log.write_text(result.stdout)
    (OUT / (Path(obj).stem + '.command.json')).write_text(json.dumps(cmd, indent=2) + '\n')
    if result.returncode:
        raise SystemExit(result.stdout[-6000:])
    return obj


native_src = PKG / 'NativeHidInput.cpp'
board_src = PKG / 'Sm8250TouchHid.cpp'
native_obj = compile_source(native_src, OUT / 'NativeHidInput.o')
board_obj = compile_source(board_src, OUT / 'Sm8250TouchHid.o')

raw = native_obj.read_bytes()
obj_image = macho(raw)
symtab = next(p for c, p, _ in obj_image['commands'] if c == 2)
symoff, nsyms, stroff, _ = struct.unpack_from('<4I', raw, symtab + 8)
symbols = []
for i in range(nsyms):
    ix, kind, section, _, va = struct.unpack_from('<IBBHQ', raw, symoff + i * 16)
    end = raw.index(b'\0', stroff + ix)
    symbols.append((raw[stroff + ix:end].decode(), va, kind))
vt = next(va for name, va, _ in symbols if name == '__ZTV14NativeHidInput')
relocations = {}
for segment in obj_image['segments']:
    for sec in segment['sections']:
        if sec['va'] <= vt < sec['va'] + sec['size']:
            ro, rc = struct.unpack_from('<2I', raw, sec['command_offset'] + 56)
            for i in range(rc):
                offset, bits = struct.unpack_from('<2I', raw, ro + i * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                    relocations[sec['va'] + offset] = symbols[bits & 0xffffff][0]
compiled = [relocations.get(vt + 16 + i * 8) for i in range(SLOTS)]
if not all(compiled) or vt + 16 + SLOTS * 8 in relocations:
    raise SystemExit('compiled NativeHidInput vtable is not 207 slots')

bindings = {
    '__ZN11IOHIDDeviceC2EPK11OSMetaClass': ctor,
    '__ZN11IOHIDDeviceD2Ev': dtor,
    '__ZN11IOHIDDevice10gMetaClassE': meta,
    '__ZTV11IOHIDDevice': vptr - 16,
}
owned = []
for i, name in enumerate(compiled):
    if name.startswith(('__ZN14NativeHidInput', '__ZNK14NativeHidInput')):
        owned.append(i)
    elif name in bindings:
        continue
    elif '11IOHIDDevice' in name:
        if i >= SLOTS or methods[i] == 0:
            raise SystemExit('unqualifiable IOHID slot %d: %s' % (i, name))
        old = bindings.get(name)
        if old is not None and old != methods[i]:
            raise SystemExit('ambiguous HID binding %s: %#x vs %#x' % (name, old, methods[i]))
        bindings[name] = methods[i]
    # Inherited IOService/IORegistryEntry methods stay bound to the native XNU symbols.
print('NativeHidInput owned slots:', owned, flush=True)
print('HID bindings:', len(bindings), flush=True)

asm = OUT / 'hid-original-bindings.S'
asm.write_text(''.join('.globl %s\n.set %s, %#x\n' % (n, n, a) for n, a in sorted(bindings.items())))
clang = '/opt/unixnu-linux/llvm/bin/clang-24'
bind_obj = OUT / 'hid-original-bindings.o'
subprocess.run([clang, '--target=arm64-apple-ios16.0.0', '-c', str(asm), '-o', str(bind_obj)],
               check=True, timeout=60)

# Deferred metaclass registration: strip the constructor entry and export the initializer.
late_data = bytearray(raw)
ncmds = struct.unpack_from('<I', late_data, 16)[0]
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
            name = bytes(late_data[st + ix:end]).decode()
            if name == '__GLOBAL__sub_I_NativeHidInput.cpp':
                late_data[sy + i * 16 + 4] = typ | 1
    off += cmdsize
late_obj = OUT / 'NativeHidInput.late.o'
late_obj.write_bytes(late_data)

archive = ROOT / 'build/native-legacy-display/libNativeLegacyDisplay.late.a'
if not archive.is_file():
    raise SystemExit('missing display late archive; build-display.py must run first')
subprocess.run(['llvm-ar', 'r', str(archive), str(late_obj), str(bind_obj), str(board_obj)], check=True)
report_path = archive.with_name('build-report.json')
if report_path.is_file():
    display_report = json.loads(report_path.read_text())
    display_report['archive_sha256'] = hashlib.sha256(archive.read_bytes()).hexdigest()
    for path in (native_src, PKG / 'Sm8250TouchFrame.h', board_src):
        display_report.setdefault('source_sha256', {})[str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
    report_path.write_text(json.dumps(display_report, indent=2) + '\n')
report = {
    'abi': {
        'product': 'iPhone10,3', 'build': '20H392',
        'original_kernelcache_sha256': '2ec297bac95bcba01046fd0148e97e7e5885c05a6c18827f39f534ba375c1221',
        'instance_bytes': 208, 'vtable_slots': SLOTS,
        'vptr': hex(vptr), 'metaclass': hex(meta),
        'constructor': hex(ctor), 'destructor': hex(dtor),
    },
    'owned_slots': owned,
    'bindings': {n: hex(a) for n, a in sorted(bindings.items())},
    'source_sha256': {
        str(native_src): hashlib.sha256(native_src.read_bytes()).hexdigest(),
        str(board_src): hashlib.sha256(board_src.read_bytes()).hexdigest(),
        str(PKG / 'Sm8250TouchFrame.h'): hashlib.sha256((PKG / 'Sm8250TouchFrame.h').read_bytes()).hexdigest(),
    },
    'runtime_qualified': False,
}
(OUT / 'abi-audit.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS: S6SY791 HID publication compiled for iOS16 IOHIDDevice 207-slot ABI', flush=True)
