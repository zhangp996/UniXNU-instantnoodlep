#!/usr/bin/env python3
import sys, struct, subprocess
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
def cstr(vm, n=240):
    o = vm_to_off(vm)
    if o is None:
        return None
    e = data.find(b'\0', o, o + n)
    return data[o:e].decode('utf-8', 'replace') if e >= 0 else None

VT = 0xfffffff006023260
PURE = 0xfffffff0079f6f20
IOS_VT = 0xfffffff0071c08a8
slots, i = [], 0
while i < 400:
    s = q(VT + i * 8)
    if s is None:
        break
    if s == 0 and i >= 8 and q(VT + (i + 1) * 8) == 0 and q(VT + (i + 2) * 8) == 0:
        break
    slots.append(s); i += 1
base, j = [], 0
while j < 400:
    s = q(IOS_VT + 16 + j * 8)
    if s == 0 and j >= 8 and q(IOS_VT + 16 + (j + 1) * 8) == 0 and q(IOS_VT + 16 + (j + 2) * 8) == 0:
        break
    base.append(s); j += 1
print('slots', len(slots), 'ioservice', len(base))

nm = {}
for line in subprocess.run(['/usr/bin/llvm-nm', '--demangle', KC], capture_output=True, text=True).stdout.splitlines():
    p = line.split(None, 2)
    if len(p) >= 3:
        try:
            nm[int(p[0], 16)] = p[2]
        except ValueError:
            pass

# kext text string range: find via extents
import json
J = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.json'
d = json.load(open(J))
B = 'com.apple.iokit.IOMobileGraphicsFamily'
ext = {e['segment']: (e['va'], e['size']) for e in d['extents'] if e['module'] == B}
TEXT = (ext['__TEXT'][0], ext['__TEXT'][0] + ext['__TEXT'][1])
TEXTEXEC = (ext['__TEXT_EXEC'][0], ext['__TEXT_EXEC'][0] + ext['__TEXT_EXEC'][1])
print('text', tuple(hex(x) for x in TEXT), 'textexec', tuple(hex(x) for x in TEXTEXEC))

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True

def analyze(addr, span=0x500):
    off = vm_to_off(addr)
    if off is None:
        return [], []
    reg, strings, calls = {}, [], []
    for ins in md.disasm(data[off:off + span], addr):
        try:
            if ins.mnemonic == 'adrp':
                reg[ins.op_str.split(',')[0].strip()] = int(ins.op_str.split('#')[-1], 16)
            elif ins.mnemonic == 'add':
                p = [x.strip() for x in ins.op_str.split(',')]
                if len(p) == 3 and p[2].startswith('#') and p[1] in reg:
                    v = reg[p[1]] + int(p[2][1:], 16)
                    reg[p[0]] = v
                    if TEXT[0] <= v < TEXT[1] or TEXTEXEC[0] <= v < TEXTEXEC[1]:
                        s = cstr(v)
                        if s and len(s) > 3:
                            strings.append(s)
            elif ins.mnemonic == 'bl':
                try:
                    t = int(ins.op_str.lstrip('#'), 16)
                    if t in nm:
                        calls.append(nm[t])
                except Exception:
                    pass
        except Exception:
            pass
    return strings, calls

OVR = [(0, 'IOService::~IOService'), (1, 'IOService::~IOService'),
       (7, 'IOService::getMetaClass'), (14, 'IOService::free'),
       (21, 'IOService::init'), (44, 'IORegistryEntry::setProperties'),
       (79, 'IOService::systemWillShutdown'), (85, 'IOService::probe'),
       (86, 'IOService::start'), (87, 'IOService::stop'),
       (111, 'IOService::getWorkLoop'), (141, 'IOService::newUserClient'),
       (155, 'IOService::setPowerState')]
for i, name in OVR:
    a = slots[i]
    ss, cc = analyze(a)
    ss = [s for s in ss if 'IOMobileFramebuffer' in s or 'IOFramebuffer' in s or 'IOFB' in s or 'Display' in s]
    print(f'slot[{i:03d}] {a:#x} base={base[i]:#x} ({name})')
    print('   strings:', ss[:4])
    print('   calls  :', cc[:6])
