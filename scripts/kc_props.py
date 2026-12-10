#!/usr/bin/env python3
import sys, struct, json, bisect, subprocess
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
def cstr(vm, n=200):
    o = vm_to_off(vm)
    if o is None: return None
    e = data.find(b'\0', o, o+n)
    return data[o:e].decode('utf-8','replace') if e>=0 else None

for a in (0xfffffff0041a1712, 0xfffffff0041a1710, 0xfffffff0041a16f7, 0xfffffff0041a1b8):
    print(hex(a), repr(cstr(a)))

syms=[]
for line in subprocess.run(['/usr/bin/llvm-nm','--demangle',KC],capture_output=True,text=True).stdout.splitlines():
    p=line.split(None,2)
    if len(p)>=3:
        try: syms.append((int(p[0],16),p[2]))
        except ValueError: pass
syms.sort(); addrs=[a for a,_ in syms]
def sym_at(a):
    i=bisect.bisect_right(addrs,a)-1
    return syms[i][1] if i>=0 else None

VT=0xfffffff006023260
slots=[];i=0
while i<400:
    s=struct.unpack_from('<Q',data,vm_to_off(VT+i*8))[0]
    if s==0 and i>=8 and struct.unpack_from('<Q',data,vm_to_off(VT+(i+1)*8))[0]==0 and struct.unpack_from('<Q',data,vm_to_off(VT+(i+2)*8))[0]==0: break
    slots.append(s);i+=1
ss=sorted((a,i) for i,a in enumerate(slots)); sa=[a for a,_ in ss]
def slot_at(a):
    i=bisect.bisect_right(sa,a)-1
    return ss[i] if i>=0 else (None,None)

B='com.apple.iokit.IOMobileGraphicsFamily'
d=json.load(open('/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.json'))
ext={e['segment']:(e['va'],e['size']) for e in d['extents'] if e['module']==B}
va,size=ext['__TEXT_EXEC']; off=vm_to_off(va)
code=data[off:off+size]
md=Cs(CS_ARCH_ARM64,CS_MODE_ARM); md.detail=True
insns=list(md.disasm(code,va))
print('== property calls ==')
hits=0
for ins in insns:
    if ins.mnemonic=='bl':
        try:t=int(ins.op_str.lstrip('#'),16)
        except Exception:continue
        name=sym_at(t)
        if name and any(k in name for k in ('setProperty','getProperty','copyProperty','setProperties')):
            si,sa=slot_at(ins.address)
            print(f'{ins.address:#x} -> {name} slot[{si}]={sa:#x}')
            hits+=1
            if hits>15:break
print('== setProperties slot44 first 0x180 ==')
a=slots[44]; o=vm_to_off(a)
for ins in md.disasm(data[o:o+0x180],a):
    note=''
    if ins.mnemonic=='bl':
        try:note=' -> '+str(sym_at(int(ins.op_str.lstrip('#'),16)))
        except Exception:pass
    print(f'  {ins.address:#x}: {ins.mnemonic:8s} {ins.op_str}{note}')
