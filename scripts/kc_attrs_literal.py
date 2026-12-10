#!/usr/bin/env python3
import sys, struct, re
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
def cstr(vm):
    o = vm_to_off(vm)
    if o is None: return None
    e = data.find(b'\0', o, o + 80)
    return data[o:e].decode('utf-8','replace') if e>=0 else None

TARGETS = {0xfffffff0041786fa, 0xfffffff00418286b, 0xfffffff004182866}
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True
seg = next(s for s in segs if s['name'] == '__PLK_TEXT_EXEC')
code = data[seg['fileoff']:seg['fileoff']+seg['filesize']]
hits = []
for ins in md.disasm(code, seg['va']):
    if ins.mnemonic in ('ldr','ldur') and '[pc' in ins.op_str:
        m = re.search(r'#(-?0x[0-9a-f]+)', ins.op_str)
        if not m: continue
        target = ins.address + int(m.group(1), 16)
        val = q(target)
        if val in TARGETS:
            hits.append((ins.address, val, target))
print('literal hits', [(hex(a), hex(v), hex(t)) for a,v,t in hits][:20])
# also scan all qwords in __PLK_DATA_CONST / __PRELINK_DATA / __DATA_CONST for targets
for s in segs:
    if 'DATA' not in s['name'] and 'PRELINK' not in s['name']:
        continue
    base = data[s['fileoff']:s['fileoff'] + s['filesize']]
    for t in TARGETS:
        pos = base.find(struct.pack('<Q', t))
        while pos >= 0:
            print('ptr', hex(t), s['name'], hex(s['va']+pos), 'value', cstr(t))
            pos = base.find(struct.pack('<Q', t), pos+1)
