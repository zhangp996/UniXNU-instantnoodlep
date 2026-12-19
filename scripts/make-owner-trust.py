#!/usr/bin/env python3
"""Prepend an owner trust module for the iOS 16 Adreno Metal addon to the original trust bundle.

The two original Apple trust modules are kept byte-for-byte; only the plugin,
Turnip and helper daemon CDHashes from the addon trust record join one owner
module, in the strictly ascending order DarwinBoot's ValidTrustCaches checks.
"""
import argparse
import hashlib
import json
import struct
import uuid
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--trust', type=Path, required=True, help='original trust cache bundle')
parser.add_argument('--trust-json', type=Path, required=True, help='trust.json from the Metal addon artifact')
parser.add_argument('-o', '--output', type=Path, required=True)
args = parser.parse_args()

original = args.trust.read_bytes()
count = struct.unpack_from('<I', original, 0)[0]
assert count == 2, f'expected the two original trust modules, got {count}'
starts = struct.unpack_from('<2I', original, 4)
modules = [original[starts[0]:starts[1]], original[starts[1]:]]
for module in modules:
    entries = struct.unpack_from('<I', module, 20)[0]
    assert struct.unpack_from('<I', module)[0] == 2 and len(module) == 24 + entries * 24

trust = json.loads(args.trust_json.read_text())
raw_hashes = [trust[k] for k in ('cdhash', 'daemon_cdhash', 'turnip_cdhash') if trust.get(k)]
hashes = sorted({bytes.fromhex(value) for value in raw_hashes})
assert hashes, 'no CDHash in addon trust record'
assert len(raw_hashes) == len(hashes), 'duplicate CDHashes in addon trust record'
identifier = uuid.uuid5(uuid.NAMESPACE_URL, 'org.blu-sharky.adreno-metal:' + ''.join(h.hex() for h in hashes))
own = struct.pack('<I16sI', 2, identifier.bytes, len(hashes))
own += b''.join(value + bytes([2, 0, 0, 0]) for value in hashes)

all_modules = [own, *modules]
cursor, offsets = 16, []
for module in all_modules:
    offsets.append(cursor)
    cursor += len(module)
bundle = struct.pack('<4I', 3, *offsets) + b''.join(all_modules)

# Match DarwinBootPkg/Driver/DarwinBoot.c ValidTrustCaches.
count = struct.unpack_from('<I', bundle)[0]
assert 0 < count <= 128
for index in range(count):
    start = struct.unpack_from('<I', bundle, 4 + 4 * index)[0]
    end = struct.unpack_from('<I', bundle, 8 + 4 * index)[0] if index + 1 < count else len(bundle)
    assert start >= 4 + 4 * count and start % 4 == 0 and end <= len(bundle) and end - start >= 24
    assert struct.unpack_from('<I', bundle, start)[0] == 2
    entries = struct.unpack_from('<I', bundle, start + 20)[0]
    assert end - start == 24 + entries * 24
    for entry in range(entries):
        at = start + 24 + entry * 24
        assert 1 <= bundle[at + 20] <= 4
        assert not entry or bundle[at - 24:at - 4] < bundle[at:at + 20]

args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_bytes(bundle)
summary = {
    'bundle_sha256': hashlib.sha256(bundle).hexdigest(),
    'own_cdhashes': [h.hex() for h in hashes],
    'original_trust_sha256': hashlib.sha256(original).hexdigest(),
    'original_modules_unchanged': True,
}
args.output.with_suffix(args.output.suffix + '.json').write_text(json.dumps(summary, indent=2) + '\n')
print('PASS: owner trust bundle', summary['bundle_sha256'], 'hashes', len(hashes))
