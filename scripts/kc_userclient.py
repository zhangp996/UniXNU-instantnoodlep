#!/usr/bin/env python3
import sys, struct, json, bisect, subprocess, re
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
def cstr(vm, n=240):
    o = vm_to_off(vm)
    if o is None: return None
    e = data.find(b'\0', o, o+n)
    return data[o:e].decode('utf-8','replace') if e>=0 else None

# nm symbols
syms = []
for line in subprocess.run(['/usr/bin/llvm-nm', '--demangle', KC], capture_output=True, text=True).stdout.splitlines():
    p = line.split(None, 2)
    if len(p) >= 3:
        try: syms.append((int(p[0],16), p[2]))
        except ValueError: pass
syms.sort(); addrs=[a for a,_ in syms]
def sym_at(a):
    i=bisect.bisect_right(addrs,a)-1
    return syms[i][1] if i>=0 else None

# vtable slots
VT=0xfffffff006023260
slots=[]; i=0
while i<400:
    s=q(VT+i*8)
    if s is None: break
    if s==0 and i>=8 and q(VT+(i+1)*8)==0 and q(VT+(i+2)*8)==0: break
    slots.append(s); i+=1
ss=sorted((a,i) for i,a in enumerate(slots)); sa=[a for a,_ in ss]
def slot_at(a):
    i=bisect.bisect_right(sa,a)-1
    return ss[i] if i>=0 else (None,None)

# kext text exec
B='com.apple.iokit.IOMobileGraphicsFamily'
d=json.load(open('/opt/in2020/out-ufs52d/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.json'))
ext={e['segment']:(e['va'],e['size']) for e in d['extents'] if e['module']==B}
va,size=ext['__TEXT_EXEC']; off=vm_to_off(va)
code=data[off:off+size]
md=Cs(CS_ARCH_ARM64,CS_MODE_ARM); md.detail=True
insns=list(md.disasm(code,va))

# calls to IOSurface/IOGraphics/IOFramebuffer symbols
print('== kext calls to IOSurface/IOGraphics/IOFramebuffer ==')
count=0
for ins in insns:
    if ins.mnemonic=='bl':
        try: t=int(ins.op_str.lstrip('#'),16)
        except Exception: continue
        name=sym_at(t)
        if name and any(k in name for k in ('IOSurface','IOGraphics','IOFramebuffer')):
            si,sa=slot_at(ins.address)
            print(f'call {ins.address:#x} -> {name}  owner_slot[{si}]={sa:#x}')
            count+=1
            if count>=30: break

# xrefs to IOMobileFramebufferUserClient string
print('== IOMobileFramebufferUserClient string refs ==')
for needle in (b'IOMobileFramebufferUserClient', b'IOMobileFramebufferLegacy'):
    o=data.find(needle)
    if o<0: continue
    vm,_=next(((s['va']+ (o-s['fileoff']), s['name']) for s in segs if s['fileoff']<=o<s['fileoff']+s['filesize']), (None,None))
    print(needle.decode(), hex(vm) if vm else None)
    if not vm: continue
    reg={}
    for ins in insns:
        try:
            if ins.mnemonic=='adrp': reg[ins.op_str.split(',')[0].strip()]=int(ins.op_str.split('#')[-1],16)
            elif ins.mnemonic=='add':
                p=[x.strip() for x in ins.op_str.split(',')]
                if len(p)==3 and p[2].startswith('#') and p[1] in reg:
                    v=reg[p[1]]+int(p[2][1:],16); reg[p[0]]=v
                    if v==vm:
                        si,sa=slot_at(ins.address)
                        print(f'  ref {ins.address:#x} slot[{si}]={sa:#x}')
        except Exception: pass

# newUserClient disassembly
print('== newUserClient slot141 0xfffffff004e44840 ==')
a=slots[141]; o=vm_to_off(a)
for ins in md.disasm(data[o:o+0x180],a):
    note=''
    if ins.mnemonic=='bl':
        try: note=' -> '+str(sym_at(int(ins.op_str.lstrip('#'),16)))
        except Exception: pass
    print(f'  {ins.address:#x}: {ins.mnemonic:8s} {ins.op_str}{note}')
