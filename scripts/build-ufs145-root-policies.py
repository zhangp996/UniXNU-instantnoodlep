#!/usr/bin/env python3
"""Build the owner-signed VerifiedRoot policies for the IN2020 boot windows.

This is the device-side use of the official `kits/VerifiedRoot` tooling:

  * `tools/manifest.py` signs the ordered 4096-byte block hashes of the complete
    original window image with a local 3072-bit RSA owner key;
  * `tools/verify_image.py` reopens the signature with the compiled C provider
    (`src/verified_root.c` + the OpenSSL host adapter) and verifies every block.

The images are the exact window bytes of the userdata image the device was
flashed with (`userdata-root.json`: offset/size/sha256), not a rebuilt copy.
The owner key is a local installation anchor: it is created under
`build/verified-root-host/keys` and is never committed.

Run in the device repository:
    python3 scripts/build-ufs145-root-policies.py
"""
import argparse
import hashlib
import importlib.util
import json
import shutil
import struct
import subprocess
import sys
import tomllib
import uuid
from pathlib import Path

MIB = 1 << 20
UNIXNU = Path('/opt/UniXNU')
KIT = UNIXNU / 'kits/VerifiedRoot'

# The owner windows and their UUID/image digests come from board.toml [root];
# nothing is hardcoded here (D4).

class Bounded:
    """A read-only, exact-length view of a slice of an open file."""

    def __init__(self, stream, size):
        self.stream = stream
        self.left = size

    def read(self, amount):
        if self.left <= 0:
            return b''
        amount = min(amount, self.left)
        data = self.stream.read(amount)
        self.left -= len(data)
        return data


def load_manifest():
    spec = importlib.util.spec_from_file_location('verified_root_manifest', KIT / 'tools/manifest.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def build_host_verifier(tree):
    out = tree / 'build/verified-root-host'
    out.mkdir(parents=True, exist_ok=True)
    library = out / 'verified-root.so'
    command = ['cc', '-shared', '-fPIC', '-O2',
               '-I', str(KIT / 'include'),
               str(KIT / 'src/verified_root.c'), str(KIT / 'tests/openssl_provider.c'),
               '-lcrypto', '-o', str(library)]
    subprocess.run(command, check=True)
    dylib = out / 'verified-root.dylib'
    shutil.copyfile(library, dylib)
    print(f'host verifier: {library} (+ {dylib.name})')
    return library


def owner_key(tree):
    keys = tree / 'build/verified-root-host/keys'
    keys.mkdir(parents=True, exist_ok=True)
    private, public = keys / 'owner.pem', keys / 'owner-public.pem'
    if not private.exists():
        subprocess.run(['openssl', 'genpkey', '-algorithm', 'RSA',
                        '-pkeyopt', 'rsa_keygen_bits:3072', '-out', str(private)],
                       check=True, capture_output=True)
    private.chmod(0o600)
    subprocess.run(['openssl', 'pkey', '-in', str(private), '-pubout', '-out', str(public)],
                   check=True, capture_output=True)
    anchor = subprocess.check_output(
        ['openssl', 'rsa', '-pubin', '-in', str(public), '-modulus', '-noout'], text=True).strip().split('=', 1)[1]
    modulus = bytes.fromhex(anchor)
    if len(modulus) != 384:
        raise SystemExit(f'owner key is not 3072-bit: modulus {len(modulus)} bytes')
    print(f'owner key: {private} (modulus sha256 {hashlib.sha256(modulus).hexdigest()[:16]})')
    return private, public


def extract_window(userdata, offset, size, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.is_file() and target.stat().st_size == size:
        digest = hashlib.sha256()
        with target.open('rb') as stream:
            for chunk in iter(lambda: stream.read(16 * MIB), b''):
                digest.update(chunk)
        return digest.hexdigest()
    digest = hashlib.sha256()
    with userdata.open('rb') as source, target.open('wb') as destination:
        source.seek(offset)
        remaining = size
        while remaining:
            chunk = source.read(min(16 * MIB, remaining))
            if not chunk:
                raise SystemExit(f'short read at {offset + size - remaining:#x}')
            digest.update(chunk)
            destination.write(chunk)
            remaining -= len(chunk)
    if target.stat().st_size != size:
        raise SystemExit(f'{target}: window extraction size mismatch')
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--userdata', type=Path, default=Path('/opt/in2020/boot/userdata.img'))
    parser.add_argument('--report', type=Path, default=Path('/opt/in2020/boot/userdata-root.json'))
    parser.add_argument('--board', type=Path, default=None,
                        help='board.toml with [root] (default: TREE/board.toml)')
    parser.add_argument('--windows', type=Path, default=None,
                        help='where the exact-size window images are staged (default: TREE/build/ufs145-windows)')
    parser.add_argument('--generation', type=int, default=1)
    parser.add_argument('--assembled-tree', type=Path,
                        default=Path('/opt/in2020/out-ufs52y/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree'),
                        help='resolved tree where root_policies.prepare looks for build/verified-root-<window>')
    args = parser.parse_args()
    tree = args.tree.resolve()
    if not args.report.is_file():
        raise SystemExit(f'{args.report}: missing userdata report')
    if not args.userdata.is_file():
        raise SystemExit(f'{args.userdata}: missing userdata image (the flashed window bytes)')
    report = json.loads(args.report.read_text())
    board_path = (args.board or tree / 'board.toml').resolve()
    if not board_path.is_file():
        raise SystemExit(f'{board_path}: missing board definition')
    board = tomllib.loads(board_path.read_text())
    root = board.get('root', {})
    if not root:
        raise SystemExit('[root] missing from board.toml; add the window UUIDs/digests')
    staged = (args.windows or tree / 'build/ufs145-windows').resolve()
    manifest = load_manifest()
    library = build_host_verifier(tree)
    private, public = owner_key(tree)
    policies = {}
    for window in report['windows']:
        name = window['name']
        if name not in ('OS', 'SystemOS'):
            continue
        prefix = name.lower()
        if f'{prefix}_volume_uuid' not in root or f'{prefix}_image_sha256' not in root:
            raise SystemExit(f'[root] {prefix}_volume_uuid/{prefix}_image_sha256 is required')
        volume = str(uuid.UUID(root[f'{prefix}_volume_uuid'])).upper()
        expected_image = root[f'{prefix}_image_sha256']
        image = staged / (name + '.img')
        print(f'{name}: extracting {window["size"]} bytes at {window["offset"]:#x} -> {image}')
        observed = extract_window(args.userdata, window['offset'], window['size'], image)
        if observed != window['sha256']:
            raise SystemExit(f'{name}: extracted window sha256 {observed} != recorded {window["sha256"]}')
        if observed != expected_image:
            raise SystemExit(f'{name}: extracted window sha256 {observed} != [root] {expected_image}')
        work = tree / f'build/verified-root-{name}'
        record = manifest.make(image.open('rb'), window['size'], private, public,
                               uuid.UUID(volume), args.generation, work)
        envelope = (work / 'manifest.bin').read_bytes()
        (work / 'manifest.header.bin').write_bytes(envelope[:544])
        verification = subprocess.run(
            ['python3', str(KIT / 'tools/verify_image.py'), '--library', str(library),
             '--manifest', str(work / 'manifest.bin'), '--trusted-key', str(work / 'trusted-key.bin'),
             '--image', str(image), '--volume-uuid', volume,
             '--minimum-generation', str(args.generation),
             '--output', str(work / 'verification.json')],
            check=True, capture_output=True, text=True)
        verified = json.loads((work / 'verification.json').read_text())
        if not verified['real_c_signature_and_block_verification']:
            raise SystemExit(f'{name}: the C provider did not verify the policy')
        if verified['image_sha256'] != window['sha256']:
            raise SystemExit(f'{name}: verified sha256 {verified["image_sha256"]} != userdata {window["sha256"]}')
        if verified['volume_uuid'] != volume:
            raise SystemExit(f'{name}: verified UUID {verified["volume_uuid"]} != {volume}')
        block_count = verified['blocks_verified']
        indices = [0, 1, block_count // 2, block_count - 1]
        lengths = [4096] * 3 + [(((window['size'] - 1) % 4096) + 1)]
        samples = staged / (name + '-samples.bin')
        with image.open('rb') as stream, samples.open('wb') as selected:
            for index, length in zip(indices, lengths):
                stream.seek(index * 4096)
                data = stream.read(length)
                if len(data) != length:
                    raise SystemExit(f'{name}: short sample read at block {index}')
                selected.write(data)
        policies[name] = dict(volume_uuid=volume, image=name + '.img', image_bytes=window['size'],
                              image_sha256=window['sha256'], generation=args.generation,
                              blocks_verified=block_count,
                              manifest=str(work / 'manifest.bin'),
                              header=str(work / 'manifest.header.bin'),
                              manifest_sha256=hashlib.sha256((work / 'manifest.bin').read_bytes()).hexdigest(),
                              trusted_key=str(work / 'trusted-key.bin'),
                              trusted_key_sha256=verified['trusted_key_sha256'],
                              samples=str(samples), sample_indices=indices, sample_lengths=lengths,
                              verifier=verification.stdout.strip())
        print(f'{name}: {block_count} blocks verified, image {verified["image_sha256"]}, uuid {volume}')
    if sorted(policies) != ['OS', 'SystemOS']:
        raise SystemExit(f'expected both OS and SystemOS policies, got {sorted(policies)}')
    anchors = {p['trusted_key_sha256'] for p in policies.values()}
    if len(anchors) != 1:
        raise SystemExit('the two windows are not signed by one owner key')
    headers = [(tree / f'build/verified-root-{name}' / 'manifest.header.bin').read_bytes()
               for name in ('OS', 'SystemOS')]
    if any(len(header) != 544 for header in headers):
        raise SystemExit('a policy header is not 544 bytes')
    cursor = 32 + 16 * len(headers)
    table = bytearray()
    for header in headers:
        table += struct.pack('<QQ', cursor, len(header))
        cursor += len(header)
    bundle = struct.pack('<8sQQQ', b'VROOTB01', 1, len(headers), cursor) + bytes(table) + b''.join(headers)
    bundle_path = tree / 'build/ufs145-root-policies.bundle'
    bundle_path.write_bytes(bundle)
    record = dict(version=1, generation=args.generation, owner='local installation test anchor',
                  userdata=str(args.userdata), userdata_report=str(args.report),
                  userdata_image_sha256=report['image_sha256'],
                  policy_bundle=str(bundle_path),
                  policy_bundle_sha256=hashlib.sha256(bundle).hexdigest(),
                  windows=policies, root_window=report.get('root_window'))
    out = tree / 'build/ufs145-root-policies.json'
    out.write_text(json.dumps(record, indent=2) + '\n')
    # The official preflight (scripts/unixnu/root_policies.prepare) looks under
    # ctx.tree/build, while this script runs in the device repository.  Mirror the
    # full verified policies, the owner anchor, the host verifier and the
    # header-only bundle into the resolved tree.
    assembled = args.assembled_tree.resolve()
    if (assembled / 'build').is_dir():
        host = assembled / 'build/verified-root-host'
        host.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(library, host / 'verified-root.dylib')
        for name in ('OS', 'SystemOS'):
            source = tree / f'build/verified-root-{name}'
            destination = assembled / 'build' / f'verified-root-{name}'
            destination.mkdir(parents=True, exist_ok=True)
            for entry in ('manifest.bin', 'manifest.header.bin', 'hashes.bin',
                          'trusted-key.bin', 'verification.json'):
                shutil.copyfile(source / entry, destination / entry)
        shutil.copyfile(bundle_path, assembled / 'build/ufs145-root-policies.bundle')
        print(f'assembled-tree mirror: {assembled / "build"}')
    else:
        print(f'assembled-tree mirror skipped (not present): {assembled}')
    print(f'policies: {out}')
    print(json.dumps({name: {k: p[k] for k in ('image_bytes', 'image_sha256', 'volume_uuid', 'blocks_verified')}
                      for name, p in policies.items()}, indent=2))


if __name__ == '__main__':
    main()
