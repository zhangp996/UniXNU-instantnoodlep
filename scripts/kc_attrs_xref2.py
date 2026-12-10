#!/usr/bin/env python3
import sys, struct, json, bisect, subprocess
sys.path.insert(0, '/opt/UniXNU/kits/XnuPrelink')
import native_prelink as np
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

KC = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho'
data = open(KC, 'rb').read()
img = np.macho(data)
segs = img['segments']
print('segments:')
for s in segs:
    print(f"  {s['name']:14s} va={s['va']:#x} size={s['size']:#x} file={s['fileoff']:#x}/{s['filesize']:#x} prot={s['maxprot']:#x}/{s['initprot']:#x}")

def off_to_vm(off):
    for s in segs:
        if s['fileoff'] <= off < s['fileoff'] + s['filesize']:
            return s['va'] + (off - s['fileoff']), s['name']
    return None, None
def vm_to_off(vm):
    for s in segs:
        if s['va'] <= vm < s['va'] + s['filesize']:
            return s['fileoff'] + (vm - s['va'])
    return None
def cstr(vm, n=120):
    o = vm_to_off(vm)
    if o is None:
        return None
    e = data.find(b'\0', o, o + n)
    return data[o:e].decode('utf-8', 'replace') if e >= 0 else None

targets = {}
for name in (b'DisplayAttributes', b'_copyDisplayAttributes'):
    arr, st = [], 0
    while True:
        i = data.find(name, st)
        if i < 0:
            break
        vm, seg = off_to_vm(i)
        arr.append((vm, seg))
        st = i + 1
    targets[name.decode()] = arr
    print(name.decode(), [(hex(v), s) for v, s in arr])

# scan every segment whose name suggests code (even if initprot lies)
scan = [s for s in segs if 'TEXT' in s['name'] and s['filesize']]
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True
target_vms = {v for arr in targets.values() for v, _ in arr}
print('scan', [(s['name'], hex(s['va']), hex(s['filesize'])) for s in scan])

hits = []
for seg in scan:
    off = seg['fileoff']
    code = data[off:off + seg['filesize']]
    reg = {}
    for ins in md.disasm(code, seg['va']):
        m, ops = ins.mnemonic, ins.op_str
        try:
            if m == 'adrp':
                reg[ops.split(',')[0].strip()] = int(ops.split('#')[-1], 16)
            elif m == 'add':
                p = [x.strip() for x in ops.split(',')]
                if len(p) == 3 and p[2].startswith('#') and p[1] in reg:
                    v = reg[p[1]] + int(p[2][1:], 16)
                    reg[p[0]] = v
                    if v in target_vms:
                        hits.append((ins.address, v, seg['name']))
        except Exception:
            pass
print('xrefs', [(hex(a), cstr(v), s) for a, v, s in hits][:30])

# literal pointer scan in data segments
print('== data pointers ==')
for name, arr in targets.items():
    for vm, _ in arr:
        needle = struct.pack('<Q', vm)
        for s in segs:
            if 'DATA' not in s['name'] and 'PRELINK' not in s['name']:
                continue
            base = data[s['fileoff']:s['fileoff'] + s['filesize']]
            pos = base.find(needle)
            if pos >= 0:
                print(name, hex(vm), 'ptr in', s['name'], hex(s['va'] + pos))
