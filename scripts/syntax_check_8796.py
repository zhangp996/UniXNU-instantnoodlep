#!/usr/bin/env python3
import json, subprocess, sys
from pathlib import Path

REC = '/opt/in2020/out-ufs52e/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/KonaDisplayAudit.cpo.json'
SRC = '/mnt/c/Users/132/orca/workspaces/in2020-work/dab/newdisplays/NativeLegacyDisplay-8796.cpp'
INC = '/opt/in2020/ufs52b-dev/build/native-legacy-display'
text = Path(REC).read_text()
obj, _ = json.JSONDecoder().raw_decode(text)
args = list(obj['arguments'])
# replace the source
out = []
i = 0
while i < len(args):
    if args[i] == '-o':
        i += 2
        continue
    if args[i] == '-c':
        out.append('-fsyntax-only')
        i += 1
        continue
    if args[i] == obj['file']:
        out.append(SRC)
        i += 1
        continue
    out.append(args[i])
    i += 1
out += ['-I', INC, '-I', str(Path(SRC).parent)]
print('clang:', out[0])
r = subprocess.run(out, capture_output=True, text=True, cwd=obj['directory'])
print('rc', r.returncode)
print(r.stdout[-2000:])
print(r.stderr[-8000:])
