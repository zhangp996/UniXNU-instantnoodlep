#!/usr/bin/env python3
"""Map GopFramebuffer's reference NativeLegacyDisplay overrides onto the 8796
IOMobileFramebufferLegacy vtable (338 slots), and locate the surface-allocating
slot that the original start() calls (doc: create_default_fb_surface).

Evidence levels: JSON pretty symbol match > vtable call-site slot extraction >
unknown. Nothing is guessed: unmatched entries say unknown.
"""
import json
import re
import struct
import sys
from pathlib import Path

try:
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    from capstone.arm64 import ARM64_OP_MEM
except Exception as exc:  # pragma: no cover
    sys.exit('capstone required: %s' % exc)

ROOT = Path('/opt/in2020/ufs52b-dev')
ABI = json.loads((ROOT / 'docs/display-abi-8796/mobile-graphics-legacy-abi-8796.json').read_text())
SEG = json.loads((ROOT / 'docs/display-abi-8796/com.apple.iokit.IOMobileGraphicsFamily/segments.json').read_text())
SEGDIR = ROOT / 'docs/display-abi-8796/com.apple.iokit.IOMobileGraphicsFamily'
REF = Path('/opt/UniXNU/drivers/GopFramebuffer/NativeLegacyDisplay.cpp')
OUT = ROOT / 'docs/display-abi-8796/reference-slot-map.md'

methods = ABI['methods']
by_index = {m['index']: m for m in methods}
vtable = int(ABI['class']['vtable'], 16)

texts = {}
for name in ('__TEXT', '__TEXT_EXEC'):
    info = SEG['prelink_extents_native'][name]
    data = (SEGDIR / (name + '.bin')).read_bytes()
    texts[name] = (int(info['va'], 16), data)

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True


def seg_for_va(va):
    for name, (base, data) in texts.items():
        if base <= va < base + len(data):
            return name, base, data
    return None, 0, b''


def disasm_at(name, va, count):
    base, data = texts[name]
    off = va - base
    return list(md.disasm(data[off:off + count * 4], va))


# ---- find references to the create_default_fb_surface string ----
string_file_off = None
for name in ('__TEXT',):
    base, data = texts[name]
    off = data.find(b'create_default_fb_surface')
    if off >= 0:
        string_file_off = off
        string_va = base + off
        break
if string_file_off is None:
    string_va = None

xrefs = []
if string_va:
    for name, (base, data) in texts.items():
        insns = list(md.disasm(data, base))
        for i, ins in enumerate(insns[:-1]):
            if ins.mnemonic != 'adrp' or len(ins.operands) < 2:
                continue
            rd = ins.reg_name(ins.operands[0].reg)
            page = ins.operands[1].imm
            nxt = insns[i + 1]
            if nxt.mnemonic not in ('add', 'ldr'):
                continue
            if len(nxt.operands) < 3 or nxt.reg_name(nxt.operands[0].reg) != rd:
                continue
            if nxt.mnemonic == 'add':
                if nxt.reg_name(nxt.operands[1].reg) != rd:
                    continue
                target = page + nxt.operands[2].imm
            else:
                target = page + nxt.operands[2].imm
                if target + 8 > 0 and False:
                    pass
            if target == string_va:
                xrefs.append((ins.address, name))

# nearest vtable method at or before an address (function start heuristic)
addrs = sorted((int(m['address']), m['index']) for m in methods)
def method_before(va):
    best = None
    for a, idx in addrs:
        if a <= va:
            best = (a, idx)
        else:
            break
    return best

# scan near each xref for ldr/ldr/blr with a vtable slot immediate
call_hits = []
for va, name in xrefs:
    base, data = texts[name]
    insns = list(md.disasm(data[va - base - 0x40: va - base + 0x120], va - 0x40))
    for i, ins in enumerate(insns):
        if ins.mnemonic != 'ldr' or len(ins.operands) < 2:
            continue
        ops = ins.operands
        if not (ops[1].type == ARM64_OP_MEM):
            continue
        imm = ops[1].mem.disp
        if imm <= 0 or imm % 8:
            continue
        # look ahead for blr of the loaded register
        reg = ins.reg_name(ops[0].reg)
        for j in range(i + 1, min(i + 4, len(insns))):
            if insns[j].mnemonic in ('blr', 'br') and len(insns[j].operands) == 1 and \
                    insns[j].reg_name(insns[j].operands[0].reg) == reg:
                call_hits.append((va, name, imm // 8, insns[j].address))

# ---- parse reference overrides ----
ref_lines = REF.read_text(errors='replace').splitlines()
start_line = next(i for i, l in enumerate(ref_lines, 1) if l.strip().startswith('class NativeLegacyDisplay :'))
end_line = next((i for i, l in enumerate(ref_lines, 1) if 'OSDefineMetaClassAndStructors(NativeLegacyDisplay' in l), len(ref_lines)) - 1
override_re = re.compile(r'^\s*(?:virtual\s+)?([A-Za-z_][\w:<>,\*&\s]*?)\s+([A-Za-z_]\w*)\s*\([^;]*\)\s*(?:const\s*)?(?:override|APPLE_KEXT_OVERRIDE)')
overrides = []
for ln in range(start_line, end_line + 1):
    line = ref_lines[ln - 1]
    m = override_re.match(line)
    if m:
        ret, name = m.group(1).strip(), m.group(2)
        overrides.append((ln, ret, name))

# known base-slot names for the 8796 vtable (evidence from our kernel's
# IOService vtable, slots verified in earlier rounds)
base_slots = {
    0: '~IOMobileFramebufferLegacy()', 1: '~IOMobileFramebufferLegacy()',
    3: 'release(int) const', 7: 'getMetaClass() const', 14: 'free()',
    21: 'init(OSDictionary *)', 44: 'setProperties(OSObject *)',
    79: 'systemWillShutdown(IOOptionBits)', 85: 'probe(IOService *, SInt32 *)',
    86: 'start(IOService *)', 87: 'stop(IOService *)',
    111: 'getWorkLoop() const', 141: 'newUserClient(task_t, void *, UInt32, IOUserClient **)',
    155: 'setPowerState(unsigned long, IOService *)',
    9: 'retain() const', 10: 'release() const',
}

def find_slot(name, lineno=False):
    # 1) JSON pretty name: "virtual <ret> IOMobileFramebufferLegacy::name("
    pat = re.compile(r'(?:^|[^A-Za-z0-9_])' + re.escape(name) + r'\s*\(')
    for m in methods:
        pretty = m.get('pretty') or ''
        if pat.search(pretty) and 'IOMobileFramebufferLegacy::' in pretty:
            return ('json', m['index'], pretty, m['address'])
    # 2) known base slots
    for idx, nm in base_slots.items():
        if nm.split('(')[0].strip('~') == name:
            return ('base', idx, nm, by_index[idx]['address'])
    return ('unknown', None, '', '')

rows = []
for ln, ret, name in overrides:
    kind, idx, pretty, addr = find_slot(name)
    rows.append((ln, ret, name, kind, idx, pretty, addr))

lines = []
lines.append('# GopFramebuffer reference NativeLegacyDisplay -> 8796 vtable slot map')
lines.append('')
lines.append('Generated by `scripts/gen-reference-slot-map.py` from:')
lines.append('')
lines.append('- reference class: `/opt/UniXNU/drivers/GopFramebuffer/NativeLegacyDisplay.cpp:%d-%d`' % (start_line, end_line))
lines.append('- 8796 ABI: `docs/display-abi-8796/mobile-graphics-legacy-abi-8796.json` (338 slots, vtable `0x%x`)' % vtable)
lines.append('- kext text: `docs/display-abi-8796/com.apple.iokit.IOMobileGraphicsFamily/{__TEXT,__TEXT_EXEC}.bin`')
lines.append('')
lines.append('Evidence levels: `json` = slot pretty symbol in the 8796 JSON; `base` = verified')
lines.append('IOService base slot from earlier rounds; `unknown` = no evidence (do not guess).')
lines.append('')
lines.append('## Reference overrides')
lines.append('')
lines.append('| ref line | return | method | 8796 slot | evidence | pretty/symbol | addr |')
lines.append('| ---: | --- | --- | ---: | --- | --- | --- |')
for ln, ret, name, kind, idx, pretty, addr in rows:
    lines.append('| %d | `%s` | `%s` | %s | %s | `%s` | %s |' % (
        ln, ret, name,
        '' if idx is None else idx, kind, pretty.replace('|', '/'),
        '' if not addr else '0x%x' % int(addr)))
lines.append('')
lines.append('## Surface allocation slot (doc: create_default_fb_surface)')
lines.append('')
if string_va is None:
    lines.append('String not found in __TEXT; unknown.')
else:
    lines.append('String VA: `0x%x` (file offset 0x%x).' % (string_va, string_file_off))
    lines.append('')
    if xrefs:
        lines.append('ADRP+ADD references:')
        lines.append('')
        for va, name in xrefs:
            mb = method_before(va)
            lines.append('- `%s:0x%x`; nearest vtable method: slot %s at 0x%x' % (
                name, va, '' if mb is None else mb[1],
                '' if mb is None else mb[0]))
        lines.append('')
    else:
        lines.append('No direct ADRP+ADD reference found (maybe logged through a string table helper).')
        lines.append('')
    if call_hits:
        lines.append('Nearby `ldr [vtbl,#imm]; blr` call sites:')
        lines.append('')
        for va, name, slot, blr in call_hits:
            lines.append('- near 0x%x: slot **%d** (ldr imm 0x%x, blr 0x%x)' % (va, slot, slot * 8, blr))
        lines.append('')
        lines.append('A slot listed here is the virtual the code calls around the')
        lines.append('create_default_fb_surface logging site; the alloc-surface slot is the one')
        lines.append('whose target method is the caller of this string. Confirm with the next')
        lines.append('disassembly round before implementing.')
    else:
        lines.append('Could not extract a vtable slot at the string references: unknown.')
lines.append('')
lines.append('## Notes')
lines.append('')
lines.append('- The 8796 JSON has pretty symbols only for a subset of slots; all unmatched')
lines.append('  reference overrides are therefore marked `unknown` rather than assigned by')
lines.append('  signature guessing.')
lines.append('- `create_default_fb_surface` is a documentation name: the reference source does')
lines.append('  not contain that identifier. The doc says the slot returns void, so it is one')
lines.append('  of the 338 framebuffer slots, not an IOService slot.')
OUT.write_text('\n'.join(lines) + '\n')
print('wrote', OUT)
print('overrides:', len(overrides), 'xrefs:', len(xrefs), 'call_hits:', len(call_hits))
for r in rows:
    print(r[:5])
