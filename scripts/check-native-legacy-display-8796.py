#!/usr/bin/env python3
"""Parameterized 8796 legacy-display ABI check (no iPadOS 17 constants)."""
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/native-legacy-display'
abi = json.loads((OUT / 'abi-8796.json').read_text())

VIRTUAL = abi['virtual_entries']
OWNED = abi['owned_entries']
SIZE = abi['object_size']
PURE = abi['abstract_slots']

assert VIRTUAL == 338, '8796 virtual_entries'
assert SIZE == 0x1660, '8796 object_size'
assert OWNED == [0, 1, 7, 14, 21, 44, 79, 85, 86, 87, 111, 141, 155,
                 211, 212, 242, 243, 292, 293, 321, 322, 329], '8796 owned_entries'
assert abi['vtable_header'] == [0, 0], '8796 vtable header'
assert len(PURE) == 9, '8796 pure slot count'

hdr = (OUT / 'OriginalLegacyFramebufferABI-8796.h').read_text()
assert 'kVirtualEntries = 338' in hdr
assert 'kOriginalSlots[338]' in hdr
assert 'static_assert(sizeof(IOMobileFramebufferLegacy) == 0x1660' in hdr
print('PASS: virtual_entries=%d owned=%d object_size=0x%x pure=%d header=%s' %
      (VIRTUAL, len(OWNED), SIZE, len(PURE),
       hashlib.sha256(hdr.encode()).hexdigest()[:16]))
