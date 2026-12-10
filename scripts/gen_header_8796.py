#!/usr/bin/env python3
import json
from pathlib import Path

ROOT = Path('/opt/in2020/ufs52b-dev')
ABI = json.loads((ROOT / 'docs/display-abi-8796/mobile-graphics-legacy-abi-8796.json').read_text())
c = ABI['class']
methods = ABI['methods']
pure = c['abstract_slots']
size = c['class_size']
vptr = int(c['vtable'], 16)
slots = [int(m['address']) for m in methods]

OUT = ROOT / 'build/native-legacy-display'
OUT.mkdir(parents=True, exist_ok=True)
h = []
h.append('// SPDX-License-Identifier: BSD-2-Clause-Patent')
h.append('// 8796 IOMobileFramebufferLegacy ABI (generated from the fixed kernelcache).')
h.append('// virtual_entries=338 object_size=0x1660 vtable header 0/0.')
h.append('#pragma once')
h.append('#include <IOKit/IOService.h>')
h.append('#include <IOKit/IOUserClient.h>')
h.append('#include <libkern/libkern.h>')
h.append('class IOMobileFramebufferLegacy : public IOService {')
h.append(' OSDeclareAbstractStructors(IOMobileFramebufferLegacy)')
h.append(' unsigned char originalPrivate[0x%x-sizeof(IOService)];' % size)
h.append('public:')
h.append(' static constexpr uintptr_t kOriginalVtable = 0x%x;' % vptr)
h.append(' static constexpr unsigned kVirtualEntries = %d;' % len(slots))
h.append(' static constexpr unsigned kAbstractSlots[] = {%s};' % ', '.join(str(i) for i in pure))
h.append(' static constexpr uintptr_t kOriginalSlots[%d] = {%s};' % (len(slots), ', '.join('0x%x' % s for s in slots)))
h.append(' void free() override;')
h.append(' bool init(OSDictionary *properties) override;')
h.append(' IOReturn setProperties(OSObject *properties) override;')
h.append(' void systemWillShutdown(IOOptionBits options) override;')
h.append(' IOService *probe(IOService *provider, SInt32 *score) override;')
h.append(' bool start(IOService *provider) override;')
h.append(' void stop(IOService *provider) override;')
h.append(' IOWorkLoop *getWorkLoop() const override;')
h.append(' IOReturn newUserClient(task_t task, void *security, UInt32 type, IOUserClient **client) override;')
h.append(' IOReturn setPowerState(unsigned long ordinal, IOService *device) override;')
for i in range(168, len(slots)):
    if i in pure:
        h.append(' virtual void opaque%d() = 0;' % i)
    else:
        h.append(' virtual void opaque%d();' % i)
h.append('};')
h.append('static_assert(sizeof(IOMobileFramebufferLegacy) == 0x%x, "8796 legacy framebuffer size");' % size)
(OUT / 'OriginalLegacyFramebufferABI-8796.h').write_text('\n'.join(h) + '\n')

cfg = {
    'virtual_entries': len(slots),
    'owned_entries': [0, 1, 7, 14, 21, 44, 79, 85, 86, 87, 111, 141, 155] + pure,
    'object_size': size,
    'vtable': hex(vptr),
    'vtable_header': [0, 0],
    'abstract_slots': pure,
}
(OUT / 'abi-8796.json').write_text(json.dumps(cfg, indent=1) + '\n')
print('wrote', OUT / 'OriginalLegacyFramebufferABI-8796.h')
print('wrote', OUT / 'abi-8796.json')
