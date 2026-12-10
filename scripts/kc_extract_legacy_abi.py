#!/usr/bin/env python3
import sys, struct, json, subprocess, hashlib
from pathlib import Path
sys.path.insert(0, '/opt/UniXNU/kits/XnuPrelink')
import native_prelink as np
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

KC = '/opt/UniXNU/out/ipsw/20F66/kernelcache.decompressed'
NATIVE = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho'
J = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.json'
OUT = Path('/opt/in2020/ufs52b-dev/build/display-analysis')
OUT.mkdir(parents=True, exist_ok=True)
B = 'com.apple.iokit.IOMobileGraphicsFamily'

d = json.load(open(J))
ext = {e['segment']: (e['va'], e['size']) for e in d['extents'] if e['module'] == B}
data = open(NATIVE, 'rb').read()
img = np.macho(data)
segs = img['segments']

def vm_to_off(vm):
    for s in segs:
        if s['va'] <= vm < s['va'] + s['filesize']:
            return s['fileoff'] + (vm - s['va'])
    return None

def q(vm):
    o = vm_to_off(vm)
    return struct.unpack_from('<Q', data, o)[0] if o is not None else None

def u32(vm):
    o = vm_to_off(vm)
    return struct.unpack_from('<I', data, o)[0] if o is not None else None

def cstr(vm, n=200):
    o = vm_to_off(vm)
    if o is None:
        return None
    e = data.find(b'\0', o, o + n)
    return data[o:e].decode('utf-8', 'replace') if e >= 0 else None

PURE = 0xfffffff0079f6f20
VT = 0xfffffff006023260
VT_STORE = 0xfffffff004e41bf8
CLASS_SIZE = 0x1660
SUPER = 0xfffffff006c70000
META_VTABLE = 0xfffffff006023d08
META_OBJ = 0xfffffff006c74540

slots = []
i = 0
while i < 400:
    s = q(VT + i * 8)
    if s is None:
        break
    if s == 0 and i >= 8 and q(VT + (i + 1) * 8) == 0 and q(VT + (i + 2) * 8) == 0:
        break
    slots.append(s)
    i += 1
pure_idx = [k for k, s in enumerate(slots) if s == PURE]

nm = {}
for line in subprocess.run(['/usr/bin/llvm-nm', '--demangle', NATIVE], capture_output=True, text=True).stdout.splitlines():
    parts = line.split(None, 2)
    if len(parts) >= 3:
        try:
            nm[int(parts[0], 16)] = parts[2]
        except ValueError:
            pass

text = (0xfffffff00419bb40, 0xfffffff00419bb40 + 0x8378)
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True
def pretty_for(addr, span=0x180):
    off = vm_to_off(addr)
    if off is None:
        return None
    reg, best = {}, None
    for ins in md.disasm(data[off:off + span], addr):
        try:
            if ins.mnemonic == 'adrp':
                reg[ins.op_str.split(',')[0].strip()] = int(ins.op_str.split('#')[-1], 16)
            elif ins.mnemonic == 'add':
                p = [x.strip() for x in ins.op_str.split(',')]
                if len(p) == 3 and p[2].startswith('#') and p[1] in reg:
                    v = reg[p[1]] + int(p[2][1:], 16)
                    reg[p[0]] = v
                    if text[0] <= v < text[1]:
                        s = cstr(v)
                        if s and 'IOMobileFramebuffer' in s:
                            best = s
        except Exception:
            pass
    return best

methods = []
for k, s in enumerate(slots):
    methods.append({'index': k, 'address': s,
                    'symbol': nm.get(s),
                    'pretty': pretty_for(s) if s != PURE else None,
                    'pure': s == PURE})
first10 = methods[:10]
print('slot count', len(methods), 'pure', len(pure_idx), 'pure_idx', pure_idx)
for m in first10:
    print(f"slot[{m['index']:03d}] {m['address']:#x} pure={m['pure']} sym={m['symbol']} pretty={m['pretty']}")

# metaclass object: found from the __kmod_init_func thunk
#   0xfffffff004e41b48: adrp x0, 0xfffffff006c74000
#   0xfffffff004e41b4c: add  x0, x0, #0x540
#   0xfffffff004e41b50: bl   0xfffffff004e41b5c -> 0xfffffff004e41c6c (MetaClass ctor)
meta_obj = META_OBJ
print('meta_obj', hex(meta_obj))

result = {
    'source': {
        'kernelcache': KC,
        'kernelcache_sha256': hashlib.sha256(open(KC, 'rb').read()).hexdigest(),
        'prelinked_kernel': NATIVE,
        'prelinked_kernel_sha256': hashlib.sha256(data).hexdigest(),
        'kext_bundle': B,
        'kext_path': '/System/Library/Extensions/IOMobileGraphicsFamily.kext',
        'prelink_extents_native': {k: {'va': hex(v[0]), 'size': hex(v[1])} for k, v in ext.items()},
    },
    'class': {
        'name': 'IOMobileFramebufferLegacy',
        'super': 'IOMobileFramebuffer',
        'super_size': 0x90,
        'class_size': CLASS_SIZE,
        'metaclass_object': hex(meta_obj),
        'metaclass_vtable': hex(META_VTABLE),
        'class_size_site': '0xfffffff004e41ca4: mov w3, #0x1660',
        'super_size_site': '0xfffffff004e3775c: mov w3, #0x90',
        'vtable': hex(VT),
        'vtable_store_site': hex(VT_STORE),
        'virtual_entries': len(methods),
        'abstract_slots': pure_idx,
        'pure_virtual': hex(PURE),
        'stripped_symbols': True,
        'conventional_symbol': '__ZTV25IOMobileFramebufferLegacy',
    },
    'methods': methods,
}
jout = OUT / 'mobile-graphics-legacy-abi-8796.json'
jout.write_text(json.dumps(result, indent=1) + '\n')
print('wrote', jout, jout.stat().st_size)

# header
hdr = OUT / 'OriginalLegacyFramebufferABI-8796.h'
slot_init = ', '.join(f'0x{m["address"]:x}' for m in methods)
pure_init = ', '.join(str(x) for x in pure_idx)
hdr.write_text(f'''// SPDX-License-Identifier: BSD-2-Clause-Patent
// GENERATED from the fixed 8796 kernelcache.  Do not edit.
// kernelcache {result['source']['kernelcache_sha256']}
// kext {B} (__TEXT {ext['__TEXT'][0]:#x}/{ext['__TEXT'][1]:#x},
//       __TEXT_EXEC {ext['__TEXT_EXEC'][0]:#x}/{ext['__TEXT_EXEC'][1]:#x})
// The kext symbol table is stripped; the vtable address comes from the
// constructor store at {VT_STORE:#x}, and slot names from the XNU core symbols
// plus the kext __PRETTY_FUNCTION__ strings.
#pragma once
#include <IOKit/IOService.h>
#include <libkern/libkern.h>

struct OriginalLegacySwapRequest;
struct OriginalLegacyStateRequest {{uint32_t skipRequested,requested,skipPowered,powered;uint8_t changed;uint8_t pad[11];}};

class IOMobileFramebufferLegacy : public IOService {{
 OSDeclareAbstractStructors(IOMobileFramebufferLegacy)
 unsigned char originalPrivate[{CLASS_SIZE:#x}-sizeof(IOService)];
public:
 static constexpr uintptr_t kOriginalMetaclass = {meta_obj:#x};
 static constexpr uintptr_t kOriginalVtable = {VT:#x};
 static constexpr uintptr_t kPureVirtual = {PURE:#x};
 static constexpr unsigned kVirtualEntries = {len(methods)};
 static constexpr unsigned kAbstractSlots[] = {{{pure_init}}};
 static constexpr uintptr_t kOriginalSlots[{len(methods)}] = {{{slot_init}}};
 static_assert(sizeof(IOMobileFramebufferLegacy) == {CLASS_SIZE:#x}, "8796 legacy framebuffer size");
}};
''')
print('wrote', hdr, hdr.stat().st_size)

# extract segments from the prelinked kernel as evidence
kext_dir = OUT / B
kext_dir.mkdir(exist_ok=True)
for name, (va, size) in ext.items():
    off = vm_to_off(va)
    (kext_dir / f'{name}.bin').write_bytes(data[off:off + size])
(kext_dir / 'segments.json').write_text(json.dumps(result['source'], indent=1) + '\n')
print('wrote', kext_dir)
