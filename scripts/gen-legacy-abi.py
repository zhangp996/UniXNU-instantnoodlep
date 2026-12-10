#!/usr/bin/env python3
"""Turn a boot-ufs52c (or newer) serial log into the 8796 legacy display ABI audit.

Usage:
    python3 scripts/gen-legacy-abi.py audit.log

Reads the "kona audit: ..." lines emitted by iokit/Kernel/KonaDisplayAudit.cpp
and writes, under build/display-analysis/ and build/native-legacy-display/:

  * mobile-graphics-legacy-abi-8796.json : class meta/size/vptr, every vtable
    slot, the abstract (___cxa_pure_virtual) slots and the slot count;
  * OriginalLegacyFramebufferABI-8796.h  : a DRAFT header with the real 8796
    class size / vtable pointer / slot table / abstract slots (the request
    layout offsets are marked TODO: they still need the original-method
    qualification, e.g. offline-legacy-validate=1);
  * original-bindings-8796.txt           : slot index -> original address.

No iPadOS 17 address is substituted: everything comes from the captured log.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT_JSON = ROOT / 'build/display-analysis/mobile-graphics-legacy-abi-8796.json'
OUT_HDR = ROOT / 'build/native-legacy-display/OriginalLegacyFramebufferABI-8796.h'
OUT_BIND = ROOT / 'build/native-legacy-display/original-bindings-8796.txt'

RE_META = re.compile(r'kona audit: class=(\S+) meta=0x([0-9a-fA-F]+) size=0x([0-9a-fA-F]+) '
                     r'name=(\S+) super=0x([0-9a-fA-F]+) supername=(\S+)')
RE_PURE = re.compile(r'kona audit: class=(\S+) pure_virtual=0x([0-9a-fA-F]+)')
RE_INST = re.compile(r'kona audit: class=(\S+) instance=0x([0-9a-fA-F]+) vptr=0x([0-9a-fA-F]+)')
RE_SLOT = re.compile(r'kona audit: class=(\S+) slot\[(\d+)\]=0x([0-9a-fA-F]+)( pure)?')
RE_SUM = re.compile(r'kona audit: class=(\S+) slots=(\d+) pure=(\d+)')


def parse(lines):
    classes = {}
    for line in lines:
        m = RE_META.search(line)
        if m:
            name, meta, size, cname, sup, supname = m.groups()
            classes.setdefault(name, {}).update(
                meta=int(meta, 16), class_size=int(size, 16), class_name=cname,
                super=int(sup, 16), super_name=supname, slots=[], slot_count=0)
            continue
        m = RE_PURE.search(line)
        if m:
            name, addr = m.groups()
            classes.setdefault(name, {})['pure_virtual'] = int(addr, 16)
            continue
        m = RE_INST.search(line)
        if m:
            name, obj, vptr = m.groups()
            classes.setdefault(name, {}).update(instance=int(obj, 16), vptr=int(vptr, 16))
            continue
        m = RE_SLOT.search(line)
        if m:
            name, idx, addr, pure = m.groups()
            classes.setdefault(name, {}).setdefault('slots', []).append(
                {'index': int(idx), 'address': int(addr, 16), 'pure': bool(pure)})
            continue
        m = RE_SUM.search(line)
        if m:
            name, count, pure = m.groups()
            classes.setdefault(name, {}).update(slot_count=int(count), pure_count=int(pure))
    return classes


def build_json(classes, log_name):
    out = {'source': log_name, 'kernel': '8796 (boot-ufs52c audit probe)', 'classes': {}}
    for name, c in classes.items():
        if not c.get('slots'):
            continue
        pure = [s['index'] for s in c['slots'] if s['pure']]
        c = dict(c)
        c['abstract_slots'] = pure
        c['virtual_entries'] = c.get('slot_count') or (max(s['index'] for s in c['slots']) + 1)
        out['classes'][name] = c
    return out


def build_header(name, c):
    size = c.get('class_size', 0)
    vptr = c.get('vptr', 0)
    n = c.get('virtual_entries', 0)
    pure = c.get('abstract_slots', [])
    slots = ', '.join(f'0x{s["address"]:x}' for s in c['slots'])
    leaves = ', '.join(f'LEAF({i})' for i in pure) or ''
    return f'''// SPDX-License-Identifier: BSD-2-Clause-Patent
// DRAFT 8796 ABI header generated from the boot-ufs52c runtime audit.
// Class size, vtable pointer and slots are real 8796 values.  The
// OriginalLegacyStateRequest fields and the legacy request offsets below are
// still the reference values and are marked TODO: qualify them against the
// original methods (offline-legacy-validate=1) before shipping.
#pragma once
#include <IOKit/IOService.h>
#include <libkern/libkern.h>

struct OriginalLegacySwapRequest;
struct OriginalLegacyStateRequest {{uint32_t skipRequested,requested,skipPowered,powered;uint8_t changed;uint8_t pad[11];}};

// TODO 8796: verify these request-layout offsets against the original methods.
static constexpr unsigned kLegacyVsyncClients=5592;
static constexpr unsigned kRequestRect0=17,kRequestRect1=81,kRequestMasks=792,kRequestOptions=804,kRequestDims=816,kRequestSurfaces=2624;

#define NATIVE_LEGACY_LEAVES(LEAF) {leaves}
class {name} : public IOService {{
 OSDeclareAbstractStructors({name})
 unsigned char originalPrivate[{size:#x}-sizeof(IOService)];
public:
 // Audit evidence (8796): original class meta, vtable and slot extent.
 static constexpr uintptr_t kOriginalMeta = {c.get('meta',0):#x};
 static constexpr uintptr_t kOriginalVtable = {vptr:#x};
 static constexpr uintptr_t kPureVirtual = {c.get('pure_virtual',0):#x};
 static constexpr unsigned kVirtualEntries = {n};
 static constexpr unsigned kAbstractSlots[] = {{{', '.join(str(i) for i in pure)}}};
 static constexpr uintptr_t kOriginalSlots[{n}] = {{{slots}}};
}};
'''


def main():
    if len(sys.argv) != 2:
        sys.exit('usage: gen-legacy-abi.py audit.log')
    log = Path(sys.argv[1]).read_text(errors='replace').splitlines()
    classes = parse(log)
    if not classes:
        sys.exit('no "kona audit:" lines found')
    data = build_json(classes, str(sys.argv[1]))
    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_HDR.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(data, indent=2) + '\n')
    lines = ['# slot table (8796)']
    for name, c in data['classes'].items():
        hdr = OUT_HDR if 'Legacy' in name else OUT_HDR.with_name(
            f'OriginalMobileFramebufferABI-8796-{name}.h')
        hdr.write_text(build_header(name, c))
        for s in c['slots']:
            lines.append(f'{name}\tslot[{s["index"]:03d}]\t0x{s["address"]:016x}'
                         + ('\tpure' if s['pure'] else ''))
    OUT_BIND.write_text('\n'.join(lines) + '\n')
    for name, c in data['classes'].items():
        print(f'{name}: meta={c.get("meta",0):#x} size={c.get("class_size",0):#x} '
              f'vptr={c.get("vptr",0):#x} slots={c.get("virtual_entries",0)} '
              f'pure={len(c.get("abstract_slots",[]))} super={c.get("super_name")}')
    print(f'wrote {OUT_JSON}')
    print(f'wrote {OUT_HDR}')
    print(f'wrote {OUT_BIND}')


if __name__ == '__main__':
    main()
