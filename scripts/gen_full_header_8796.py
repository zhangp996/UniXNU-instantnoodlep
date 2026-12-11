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
h.append('// boot-ufs52m: kernel-owned class-name chain')
h.append('// IOMobileFramebuffer : IOService -> IOMobileFramebufferService')
h.append('// -> IOMobileFramebufferLegacy (0x1660, 338 slots).')
h.append('#pragma once')
h.append('#include <stdint.h>')
h.append('#include <IOKit/IOService.h>')
h.append('#include <IOKit/IOUserClient.h>')
h.append('#include <libkern/libkern.h>')
h.append('extern "C" uintptr_t kona_legacy_guard(unsigned slot, uintptr_t callee);')
h.append('extern "C" uintptr_t kona_legacy_abstract(unsigned slot);')
h.append('class IOMobileFramebuffer : public IOService {')
h.append(' OSDeclareDefaultStructors(IOMobileFramebuffer)')
h.append('};')
h.append('class IOMobileFramebufferService : public IOMobileFramebuffer {')
h.append(' OSDeclareDefaultStructors(IOMobileFramebufferService)')
h.append('};')
h.append('class IOMobileFramebufferLegacy : public IOMobileFramebufferService {')
h.append(' OSDeclareDefaultStructors(IOMobileFramebufferLegacy)')
h.append(' unsigned char originalPrivate[0x%x-sizeof(IOMobileFramebufferService)];' % size)
h.append('public:')
h.append(' static constexpr uintptr_t kOriginalVtable = 0x%x;' % vptr)
h.append(' static constexpr unsigned kVirtualEntries = %d;' % len(slots))
h.append(' static constexpr unsigned kAbstractSlots[] = {%s};' % ', '.join(str(i) for i in pure))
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
        h.append(' virtual uintptr_t opaque%d() { return kona_legacy_abstract(%d); }' % (i, i))
    else:
        h.append(' virtual uintptr_t opaque%d() { return kona_legacy_guard(%d, (uintptr_t)__builtin_return_address(0)); }' % (i, i))
h.append('};')
h.append('static_assert(sizeof(IOMobileFramebufferLegacy) == 0x%x, "8796 legacy framebuffer object size");' % size)
h.append('static_assert(338 == 168 + 170, "8796 vtable slot count");')
h.append('static_assert(sizeof(IOMobileFramebufferLegacy::kAbstractSlots)/sizeof(unsigned) == 9, "8796 pure slot count");')
(OUT / 'OriginalLegacyFramebufferABI.h').write_text('\n'.join(h) + '\n')

cfg = {
    'virtual_entries': len(slots),
    'owned_entries': [0, 1, 7, 14, 21, 44, 79, 85, 86, 87, 111, 141, 155] + pure,
    'object_size': size,
    'vtable_header': [0, 0],
    'abstract_slots': pure,
}
(OUT / 'abi-8796.json').write_text(json.dumps(cfg, indent=1) + '\n')
print('wrote class-chain header/config')
