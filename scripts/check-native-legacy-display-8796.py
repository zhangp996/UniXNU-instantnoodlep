#!/usr/bin/env python3
"""Parameterized 8796 legacy-display ABI check (no iPadOS 17 constants)."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/native-legacy-display'
abi = json.loads((OUT / 'abi-8796.json').read_text())

assert abi['virtual_entries'] == 338
assert abi['object_size'] == 0x1660
assert abi['owned_entries'] == [0, 1, 7, 14, 21, 44, 79, 85, 86, 87, 111, 141, 155,
                               211, 212, 242, 243, 292, 293, 321, 322, 329]
assert abi['vtable_header'] == [0, 0]
assert len(abi['abstract_slots']) == 9

hdr = (OUT / 'OriginalLegacyFramebufferABI.h').read_text()
assert 'class NativeLegacyDisplay : public IOService' in hdr
assert 'kVirtualEntries = 338' in hdr
assert 'opaque168()' in hdr and 'opaque337()' in hdr
assert 'static_assert(sizeof(NativeLegacyDisplay) == 0x1660' in hdr
assert 'kAbstractSlots' in hdr
print('PASS: virtual_entries=%d owned=%d object_size=0x%x pure=%d header=%s' %
      (abi['virtual_entries'], len(abi['owned_entries']), abi['object_size'],
       len(abi['abstract_slots']), hashlib.sha256(hdr.encode()).hexdigest()[:16]))
