#!/usr/bin/env python3
"""Build the IN2020 Legacy display archive against the exact iOS 16.7.16 ABI."""
import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/native-legacy-display'
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from native_prelink import macho, backed_offset, exports


def run(cmd, label, cwd=None):
    r = subprocess.run(list(map(str, cmd)), cwd=cwd, capture_output=True, text=True)
    (OUT / (label + '.log')).write_text(r.stdout + r.stderr)
    (OUT / (label + '.command.json')).write_text(json.dumps(list(map(str, cmd)), indent=2) + '\n')
    if r.returncode != 0:
        raise SystemExit((r.stdout + r.stderr)[-6000:])


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def require(v, why):
    if not v:
        raise SystemExit(why)


# Exact iOS 16.7.16 original IOMobileGraphicsFamily ABI.
SLIDE = 0xdc4000
LEGACY_VPTR = 0xfffffff006def8e0 - SLIDE
LEGACY_SLOTS = 338
PURE = [211, 212, 242, 243, 292, 293, 321, 322, 329]
GUARDED = [211, 242, 243, 292, 293, 322, 329]
BASE_SLOTS = 252
SERVICE_SLOTS = 252
OBJECT_SIZE = 0x1660

kernel_path = ROOT.parent / 'kernel/kernel.macho'
require(kernel_path.is_file(), 'missing previous native kernel.macho')
old = kernel_path.read_bytes()
old_image = macho(old)
def read(va, n):
    at = backed_offset(old_image['segments'], va, n, len(old))
    return old[at:at + n]

legacy = struct.unpack('<%dQ' % LEGACY_SLOTS, read(LEGACY_VPTR, LEGACY_SLOTS * 8))
require(all(legacy), 'legacy vtable has null slots')
require(len(set(legacy[i] for i in PURE)) == 1, 'abstract leaf address changed')
# The constructor must still store this exact legacy vptr.
a, b, c = struct.unpack('<3I', read(0xfffffff005c0bbc8 - SLIDE, 12))
imm = ((a >> 5) & 0x7ffff) * 4 + ((a >> 29) & 3)
if imm & (1 << 20):
    imm -= 1 << 21
calc_pc = 0xfffffff005c0bbc8 - SLIDE
calc_vptr = (calc_pc & ~4095) + (imm << 12) + ((b >> 10) & 4095) + 16
require(a & 0x9f00001f == 0x90000008 and b & 0xffc003ff == 0x91000108 and c == 0x91004108 and
        calc_vptr == LEGACY_VPTR, 'iOS16 Legacy vtable/constructor changed')

names = {}
for va, group in exports(old, old_image).items():
    for n in group:
        names[n] = va

# Exact surface getter aliases found in the original iOS16 IOSurface executable.
SURFACE_GETTERS = [
    ('width', 0xfffffff005a4e7f4 - SLIDE, 0xb9409000),
    ('height', 0xfffffff005a4e7fc - SLIDE, 0xb9409400),
    ('stride', 0xfffffff005a4e80c - SLIDE, 0xb9409800),
]
for name, addr, insn in SURFACE_GETTERS:
    require(read(addr, 8) == struct.pack('<2I', insn, 0xd65f03c0),
            'surface getter instruction mismatch: ' + name)

# The unchanged original vsync sender: walks the client queue at display+0x1380 and sends the six-word
# frame timestamp/continuous time/interval message. The platform subclass normally calls it at vblank.
VSYNC_NOTIFY = 0xfffffff004e57838
require(read(VSYNC_NOTIFY, 16) == bytes.fromhex('ff0302d1fd7b07a9fdc30191a0831ff8') and
        read(0xfffffff004e57948, 4) == bytes.fromhex('08c149f9') and
        read(0xfffffff004e57974, 16) == bytes.fromhex('e2230091c300805224008052368aff97'),
        'original vsync sender differs')

header = '''// SPDX-License-Identifier: BSD-2-Clause-Patent
// Opaque ABI storage for the exact original iOS 16.7.16 class.
#pragma once
#include <IOKit/IOService.h>
#include <libkern/libkern.h>
struct OriginalLegacySwapRequest;
class IOMobileFramebufferLegacy : public IOService {
 OSDeclareAbstractStructors(IOMobileFramebufferLegacy)
 unsigned char originalPrivate[%d-sizeof(IOService)];
public:
 void installBootDimensions(uint32_t width,uint32_t height) {
  *reinterpret_cast<uint32_t *>(reinterpret_cast<unsigned char *>(this)+5208)=width;
  *reinterpret_cast<uint32_t *>(reinterpret_cast<unsigned char *>(this)+5212)=height;
 }
 const OriginalLegacySwapRequest *pendingSwapRequest() const {
  const OriginalLegacySwapRequest *request=nullptr;
  memcpy(&request,reinterpret_cast<const unsigned char *>(this)+4880,sizeof(request));return request;
 }
 bool activateOnlyPendingSwap(const OriginalLegacySwapRequest *request) {
  auto self=reinterpret_cast<unsigned char *>(this);
  auto bytes=reinterpret_cast<const unsigned char *>(request);
  const void *current=nullptr,*head=nullptr,*tail=nullptr,*next=nullptr,*previous=nullptr;
  memcpy(&current,self+4872,8);memcpy(&head,self+4880,8);memcpy(&tail,self+4888,8);
  if(!request || current || head!=request)return false;
  memcpy(&next,bytes+2408,8);memcpy(&previous,bytes+2416,8);
  if(previous!=self+4880)return false;
  if(next) {
   const void *link=self+4880;
   memcpy(const_cast<unsigned char *>(reinterpret_cast<const unsigned char *>(next))+2416,&link,8);
  } else if(tail!=bytes+2408)return false;
  memcpy(self+4872,&request,8);
  if(next) {memcpy(self+4880,&next,8);}
  else {const void *empty=nullptr,*emptyTail=self+4880;memcpy(self+4880,&empty,8);memcpy(self+4888,&emptyTail,8);}
  return true;
 }
 void free() override;
 bool init(OSDictionary *properties=nullptr) override;
 IOReturn setProperties(OSObject *) override;
 void systemWillShutdown(IOOptionBits) override;
 IOService *probe(IOService *,SInt32 *) override;
 bool start(IOService *) override;
 void stop(IOService *) override;
 IOWorkLoop *getWorkLoop() const override;
 IOReturn newUserClient(task_t,void *,UInt32,IOUserClient **) override;
 IOReturn setPowerState(unsigned long,IOService *) override;
''' % OBJECT_SIZE
for i in range(168, LEGACY_SLOTS):
    if i == 184: header += ' virtual bool isMainDisplay();\n'
    elif i == 188: header += ' virtual IOReturn getDotPitch(uint32_t *);\n'
    elif i == 212: header += ' virtual IOReturn supportedFrameInfo(uint32_t,uint32_t *,char *)=0;\n'
    elif i == 246: header += ' virtual void getDisplayDimensions(uint32_t *,uint32_t *);\n'
    elif i == 276: header += ' virtual void kickSwapQueue();\n'
    elif i == 282: header += ' virtual bool validateSwap(const OriginalLegacySwapRequest *);\n'
    elif i == 281: header += ' virtual void completeCurrentSwap();\n'
    elif i == 321: header += ' virtual IOReturn collectCompletionReports(uint32_t,void *,uint32_t *,uint32_t)=0;\n'
    elif i == 274: header += ' virtual bool startHardware();\n'
    elif i == 287: header += ' virtual bool getRefreshAttributes(uint64_t *,bool);\n'
    elif i in PURE: header += f' virtual __attribute__((noreturn)) void opaque{i}()=0;\n'
    else: header += f' virtual __attribute__((deprecated("Unclassified ABI: never call from source"))) void opaque{i}();\n'
header += '};\nstatic_assert(sizeof(IOMobileFramebufferLegacy)==0x1660,"Actual original instance extent");\n'
(OUT / 'OriginalLegacyFramebufferABI.h').write_text(header)

recipe = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
    .read_text().strip().rstrip(','))
pkg = ROOT / 'kits/instantnoodlep'
keystore_src = pkg / 'KeyStoreProbe.cpp'
keystore_driver = ROOT / 'drivers/AppleKeyStoreState'
keystore_events = ROOT / 'build/apple-key-store-state/NativeKeyStoreEvents.o'
require(keystore_src.is_file(), 'missing KeyStoreProbe.cpp in package')
require(keystore_events.is_file(), 'missing AppleKeyStoreState NativeKeyStoreEvents.o; build component:AppleKeyStoreState first')
sources = [
    (pkg / 'GopFramebufferR20/NativeLegacyDisplay.cpp', OUT / 'NativeLegacyDisplay.o'),
    (pkg / 'GopFramebufferR20/NativeGOPPresenter.cpp', OUT / 'NativeGOPPresenter.o'),
    (pkg / 'NativeLegacyBoard.cpp', OUT / 'NativeLegacyBoard.o'),
    (pkg / 'In2020BacklightBoard.cpp', OUT / 'In2020BacklightBoard.o'),
    (keystore_src, OUT / 'KeyStoreProbe.o'),
]
for src, obj in sources:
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
            '-I', str(OUT), '-I', str(src.parent), '-I', str(keystore_driver),
            '-I', str(ROOT / 'drivers/QcomXnuUsbDebug/include'),
            '-I', str(ROOT / '.cache/xnu-work/osfmk'), '-mgeneral-regs-only',
            '-include', str(pkg / 'BootProgressVnodeCompat.h')]
    run(cmd, src.stem, recipe['directory'])

obj = OUT / 'NativeLegacyDisplay.o'
raw = obj.read_bytes()
image = macho(raw)
st = next(p for c, p, _ in image['commands'] if c == 2)
sy, count, strings, _ = struct.unpack_from('<4I', raw, st + 8)
symbols = []
for i in range(count):
    ix, kind, section, _, va = struct.unpack_from('<IBBHQ', raw, sy + i * 16)
    symbols.append((raw[strings + ix:raw.index(b'\0', strings + ix)].decode(), va, kind))
vtable = next(va for name, va, _ in symbols if name == '__ZTV19NativeLegacyDisplay')
relocations = {}
for segment in image['segments']:
    for sec in segment['sections']:
        if sec['va'] <= vtable < sec['va'] + sec['size']:
            ro, rc = struct.unpack_from('<2I', raw, sec['command_offset'] + 56)
            for i in range(rc):
                offset, bits = struct.unpack_from('<2I', raw, ro + i * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                    relocations[sec['va'] + offset] = symbols[bits & 0xffffff][0]
compiled = [relocations.get(vtable + 16 + i * 8) for i in range(LEGACY_SLOTS)]
require(all(compiled) and vtable + 16 + LEGACY_SLOTS * 8 not in relocations,
        'Exact owned 338-slot derived vtable')

bindings = {
    '__ZN25IOMobileFramebufferLegacyC2EPK11OSMetaClass': 0xfffffff005c0bbbc - SLIDE,
    '__ZN25IOMobileFramebufferLegacyD2Ev': 0xfffffff005c0bc08 - SLIDE,
    '__ZN25IOMobileFramebufferLegacy10gMetaClassE': 0xfffffff007a45540 - SLIDE,
    '__ZTV25IOMobileFramebufferLegacy': LEGACY_VPTR - 16,
}
for name, addr, _ in SURFACE_GETTERS:
    bindings['_native_legacy_surface_' + name] = addr
bindings['_native_legacy_vsync_notify'] = VSYNC_NOTIFY

owned = []
native = []
for i, name in enumerate(compiled):
    expected = legacy[i]
    if name.startswith(('__ZN19NativeLegacyDisplay', '__ZNK19NativeLegacyDisplay')):
        owned.append(i)
    elif '25IOMobileFramebufferLegacy' in name:
        require(i not in PURE, 'unresolved original abstract backend target at slot %d' % i)
        bindings[name] = expected
    else:
        require(i < 168 and names.get(name) == expected,
                'inherited native base slot mismatch %d: %s' % (i, name))
        native.append(i)

# Base-qualified calls from NativeLegacyDisplay.cpp point at these exact slots.
base_slot_map = {
    '4freeEv': 1,
    '5startEP9IOService': 86,
    '4stopEP9IOService': 87,
    '13registerServiceEj': 84,
    '13newUserClientEP4taskPvjPP12IOUserClient': 141,
    '12setPowerStateEmP9IOService': 155,
    '19completeCurrentSwapEv': 281,
    '20getDisplayDimensionsEPjS0_': 246,
    '20getRefreshAttributesEPmb': 287,
}
undefined = {n for n, _, k in symbols if k == 1 and 'IOMobileFramebufferLegacy' in n}
for n in sorted(undefined):
    if n in bindings:
        continue
    hit = None
    for suffix, slot in base_slot_map.items():
        if n.endswith(suffix):
            hit = slot
            break
    require(hit is not None, 'unmapped Legacy import: ' + n)
    bindings[n] = legacy[hit]

allowed_owned = set([0, 1, 7, 14, 84, 86, 87, 141, 155, 184, 188, 274, 276, 281, 282, 287, 212, 321] + PURE)
require(all(i in allowed_owned for i in owned), 'unexpected owned override slots: %r' % owned)

asm = OUT / 'bindings.S'
asm.write_text(''.join(f'.globl {n}\n.set {n}, {v:#x}\n' for n, v in sorted(bindings.items())))
clang = '/opt/unixnu-linux/llvm/bin/clang-24'
run([clang, '--target=arm64-apple-ios16.0.0', '-c', asm, '-o', OUT / 'bindings.o'], 'bindings')
def strip_mod_init_and_globalize(src, dst, section, symbol):
    data = bytearray(Path(src).read_bytes())
    magic, _, _, filetype, ncmds, sizeofcmds, _, _ = struct.unpack_from('<8I', data, 0)
    require(magic == 0xfeedfacf, 'not a 64-bit Mach-O object')
    off = 32
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from('<II', data, off)
        if cmd == 0x19:
            nsects = struct.unpack_from('<I', data, off + 64)[0]
            for j in range(nsects):
                sec = off + 72 + j * 80
                sectname = bytes(data[sec:sec + 16]).split(b'\0', 1)[0].decode()
                if sectname == section:
                    struct.pack_into('<Q', data, sec + 40, 0)
                    struct.pack_into('<I', data, sec + 48, 0)
                    struct.pack_into('<I', data, sec + 56, 0)
                    struct.pack_into('<I', data, sec + 60, 0)
        elif cmd == 2:
            symoff, nsyms, stroff, strsize = struct.unpack_from('<4I', data, off + 8)
            for i in range(nsyms):
                n_strx, n_type, n_sect, n_desc, n_value = struct.unpack_from('<IBBHQ', data, symoff + i * 16)
                end = data.index(0, stroff + n_strx)
                name = bytes(data[stroff + n_strx:end]).decode()
                if name == symbol:
                    struct.pack_into('<B', data, symoff + i * 16 + 4, n_type | 1)
        off += cmdsize
    Path(dst).write_bytes(data)

strip_mod_init_and_globalize(obj, OUT / 'NativeLegacyDisplay.late.o', '__mod_init_func',
                             '__GLOBAL__sub_I_NativeLegacyDisplay.cpp')
strip_mod_init_and_globalize(OUT / 'In2020BacklightBoard.o', OUT / 'In2020BacklightBoard.late.o',
                             '__mod_init_func', '__GLOBAL__sub_I_In2020BacklightBoard.cpp')
strip_mod_init_and_globalize(keystore_events, OUT / 'NativeKeyStoreEvents.late.o',
                             '__mod_init_func', '__GLOBAL__sub_I_NativeKeyStoreEvents.cpp')
archive = OUT / 'libNativeLegacyDisplay.late.a'
archive.unlink(missing_ok=True)
run(['llvm-ar', 'rcs', archive, OUT / 'NativeLegacyDisplay.late.o',
     OUT / 'NativeGOPPresenter.o', OUT / 'NativeLegacyBoard.o', OUT / 'In2020BacklightBoard.late.o',
     OUT / 'KeyStoreProbe.o', OUT / 'NativeKeyStoreEvents.late.o', OUT / 'bindings.o'], 'archive')

source_files = [
    pkg / 'GopFramebufferR20/NativeLegacyDisplay.cpp',
    pkg / 'GopFramebufferR20/NativeLegacyRequest.h',
    pkg / 'GopFramebufferR20/NativeGOPPresenter.cpp',
    pkg / 'GopFramebufferR20/NativeGOPWire.h',
    pkg / 'NativeLegacyBoard.cpp',
    pkg / 'GpuPowerBoard.h',
    pkg / 'Sm8250GpuReadOnly.h',
    pkg / 'Sm8250GpuCx.h',
    pkg / 'In2020BacklightBoard.cpp',
    pkg / 'In2020BacklightService.h',
    pkg / 'In2020BacklightTransport.h',
    pkg / 'KeyStoreProbe.cpp',
    pkg / 'AksDiagExport.h',
    keystore_driver / 'NativeKeyStoreEvents.cpp',
    keystore_driver / 'NativeKeyStoreIdentityFile.h',
    keystore_driver / 'NativeKeyStoreRefKey.h',
]
report = {
    'passed': True,
    'archive_sha256': sha(archive),
    'source_sha256': {str(p): sha(p) for p in source_files},
    'bindings': {n: hex(v) for n, v in sorted(bindings.items())},
    'owned_entries': owned,
    'original_kernel_sha256': sha(kernel_path),
    'hardware_tested': False,
}
(OUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print('iOS16 Legacy display archive built: %s' % archive)
