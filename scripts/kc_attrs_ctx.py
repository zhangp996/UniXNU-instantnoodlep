#!/usr/bin/env python3
import sys, struct, re
sys.path.insert(0, '/opt/UniXNU/kits/XnuPrelink')
import native_prelink as np
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

KC = '/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho'
data = open(KC, 'rb').read()
segs = np.macho(data)['segments']
def vm_to_off(vm):
    for s in segs:
        if s['va'] <= vm < s['va'] + s['filesize']:
            return s['fileoff'] + (vm - s['va'])
    return None
def q(vm):
    o = vm_to_off(vm)
    return struct.unpack_from('<Q', data, o)[0] if o is not None else None

pairs = [(0xfffffff0041786fa, 'DisplayAttributes'), (0xfffffff00418286b, 'DisplayAttributes'), (0xfffffff004182866, '_copyDisplayAttributes')]
starts = set()
for vm, label in pairs:
    o = vm_to_off(vm)
    b = data.rfind(b'\0', max(0, o-160), o)
    start = b + 1
    start_vm = vm - (o - start)
    text = data[start:data.find(b'\0', o, o+200)].decode('utf-8','replace')
    print(f'{label} vm={vm:#x} start={start_vm:#x} text={text!r}')
    starts.add(start_vm)

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True
hits = []
for seg in segs:
    if not seg['filesize'] or 'TEXT' not in seg['name']:
        continue
    code = data[seg['fileoff']:seg['fileoff']+seg['filesize']]
    reg = {}
    for ins in md.disasm(code, seg['va']):
        try:
            if ins.mnemonic == 'adrp':
                reg[ins.op_str.split(',')[0].strip()] = int(ins.op_str.split('#')[-1], 16)
            elif ins.mnemonic == 'add':
                p = [x.strip() for x in ins.op_str.split(',')]
                if len(p) == 3 and p[2].startswith('#') and p[1] in reg:
                    v = reg[p[1]] + int(p[2][1:], 16)
                    reg[p[0]] = v
                    if v in starts:
                        hits.append((ins.address, v, seg['name']))
            elif ins.mnemonic in ('ldr','ldur') and '[pc' in ins.op_str:
                m = re.search(r'#(-?0x[0-9a-f]+)', ins.op_str)
                if m:
                    val = q(ins.address + int(m.group(1), 16))
                    if val in starts:
                        hits.append((ins.address, val, seg['name']))
        except Exception:
            pass
print('hits', [(hex(a), hex(v), s) for a,v,s in hits][:40])
