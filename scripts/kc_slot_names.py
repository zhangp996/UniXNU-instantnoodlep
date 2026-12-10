#!/usr/bin/env python3
import sys, struct, re, json, subprocess
sys.path.insert(0, '/opt/UniXNU/kits/XnuPrelink')
import native_prelink as np
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

KC = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho'
data = open(KC, 'rb').read()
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
def cstr(vm, n=300):
    o = vm_to_off(vm)
    if o is None:
        return None
    e = data.find(b'\0', o, o + n)
    return data[o:e].decode('utf-8', 'replace') if e >= 0 else None

TEXT = (0xfffffff00419bb40, 0xfffffff00419bb40 + 0x8378)
VT = 0xfffffff006023260
PURE = 0xfffffff0079f6f20
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True

def strings_in(addr, span=0x300):
    off = vm_to_off(addr)
    if off is None:
        return []
    reg, out = {}, []
    for ins in md.disasm(data[off:off + span], addr):
        try:
            if ins.mnemonic == 'adrp':
                reg[ins.op_str.split(',')[0].strip()] = int(ins.op_str.split('#')[-1], 16)
            elif ins.mnemonic == 'add':
                p = [x.strip() for x in ins.op_str.split(',')]
                if len(p) == 3 and p[2].startswith('#') and p[1] in reg:
                    v = reg[p[1]] + int(p[2][1:], 16)
                    reg[p[0]] = v
                    if TEXT[0] <= v < TEXT[1]:
                        s = cstr(v)
                        if s and 'IOMobileFramebufferLegacy' in s:
                            out.append(s)
        except Exception:
            pass
    return out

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

print('slots', len(slots))
# IOService vtable symbols
nm = {}
for line in subprocess.run(['/usr/bin/llvm-nm', '--demangle', KC], capture_output=True, text=True).stdout.splitlines():
    p = line.split(None, 2)
    if len(p) >= 3:
        try:
            nm[int(p[0], 16)] = p[2]
        except ValueError:
            pass
ios_vt = None
raw_nm = subprocess.run(['/usr/bin/llvm-nm', KC], capture_output=True, text=True).stdout
for line in raw_nm.splitlines():
    if line.endswith('__ZTV9IOService'):
        ios_vt = int(line.split()[0], 16)
print('IOService vtable', hex(ios_vt) if ios_vt else None)
ios_slots = []
if ios_vt:
    j = 0
    while j < 400:
        v = q(ios_vt + 16 + j * 8)
        if v == 0 and j >= 8 and q(ios_vt + 16 + (j + 1) * 8) == 0 and q(ios_vt + 16 + (j + 2) * 8) == 0:
            break
        ios_slots.append(v)
        j += 1
    print('IOService slots', len(ios_slots))

print('== 0..167 overrides (original address != IOService address) ==')
for i in range(min(168, len(slots))):
    o = slots[i]
    base = ios_slots[i] if i < len(ios_slots) else None
    if o != base:
        print(f'{i:3d} orig={o:#x} base={base:#x} name={nm.get(base)}')

print('== 168.. class-added signatures ==')
for i in range(168, len(slots)):
    a = slots[i]
    ss = strings_in(a) if a != PURE else []
    sig = ss[0] if ss else None
    if sig:
        sig = sig.replace('virtual ', '').replace('static ', '')
        name = sig.split('(')[0].split('::')[-1] if '::' in sig else sig
        print(f'{i:3d} {a:#x} {name}  <- {sig[:120]}')
