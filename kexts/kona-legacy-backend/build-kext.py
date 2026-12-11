#!/usr/bin/env python3
"""Build the KonaLegacyBackend kext skeleton (boot-ufs52r step 1).

Reuses the exact compile flags recorded for the force-linked display archive
(build/native-legacy-display/compile-command.json) so the kext sees the same
8796 kernel headers, then links with cctools ld -r -kext.
"""
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path('/opt/in2020/ufs52b-dev')
TREE = Path('/opt/in2020/out-ufs52f/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree')
BUILD = TREE / 'build/kona-legacy-backend'
SRC = ROOT / 'kexts/kona-legacy-backend'
LD = Path('/opt/unixnu-linux/CommandLineTools/usr/bin/ld')

BUILD.mkdir(parents=True, exist_ok=True)
obj = BUILD / 'KonaLegacyBackend.o'
binary = BUILD / 'KonaLegacyBackend'
kext = BUILD / 'KonaLegacyBackend.kext'

cmd = json.loads((TREE / 'build/native-legacy-display/compile-command.json').read_text())
out = []
i = 0
while i < len(cmd):
    if i == 1:
        out.append('-DKEXT=1')
        out.append('-I')
        out.append('/opt/in2020/out-ufs52f/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT')
    if cmd[i] == '-o':
        out.extend(['-o', str(obj)])
        i += 2
        continue
    if cmd[i].endswith('NativeLegacyDisplay.cpp'):
        out.append(str(SRC / 'KonaLegacyBackend.cpp'))
        i += 1
        continue
    if cmd[i].endswith('NativeLegacyDisplay.o'):
        out.append(str(obj))
        i += 1
        continue
    out.append(cmd[i])
    i += 1

print('compile:', ' '.join(out[:4]), '...')
r = subprocess.run(out, capture_output=True, text=True, cwd=str(TREE))
if r.returncode != 0:
    print(r.stdout)
    print(r.stderr)
    sys.exit('compile failed')

link = [str(LD), '-r', '-kext', '-arch', 'arm64', '-o', str(binary), str(obj)]
print('link:', ' '.join(link))
r = subprocess.run(link, capture_output=True, text=True)
if r.returncode != 0:
    print(r.stdout)
    print(r.stderr)
    sys.exit('kext link failed')

if kext.exists():
    shutil.rmtree(kext)
(kext / 'Contents/MacOS').mkdir(parents=True)
shutil.copy2(SRC / 'Info.plist', kext / 'Contents/Info.plist')
shutil.copy2(binary, kext / 'Contents/MacOS/KonaLegacyBackend')

for p in (binary, kext / 'Contents/MacOS/KonaLegacyBackend'):
    h = hashlib.sha256(p.read_bytes()).hexdigest()
    print('%s %s %d bytes' % (h, p, p.stat().st_size))
print('kext:', kext)
