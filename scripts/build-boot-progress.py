#!/usr/bin/env python3
"""Build the on-screen BootProgress archive against this kernel's compile records.

The official UniXNU-sheng BootProgress, BootFaultProbe, BootWatchdogPolicy and
BootLatencyTrace sources are compiled unchanged.  The board compatibility TUs
supply only symbols that this iOS 16 / SM8250 build does not define; they paint
no pixels and implement no storage, display or power logic.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = ROOT / 'kits/instantnoodlep'
OUT = ROOT / 'build/boot-progress'
OUT.mkdir(parents=True, exist_ok=True)
RECORD_DIR = ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def find_uefi():
    candidates = []
    env = os.environ.get('UNIXNU_UEFI')
    if env:
        candidates.append(Path(env))
    for directory in (ROOT, *ROOT.parents):
        local = directory / 'unixnu.local.toml'
        if not local.is_file():
            continue
        try:
            import tomllib
            build = tomllib.loads(local.read_text()).get('build', {})
            uefi = build.get('uefi')
            if isinstance(uefi, str):
                candidates.append((directory / uefi).resolve())
        except Exception:
            pass
    candidates += [ROOT / 'uefi-sheng', Path('/root/unixnu/experiments/xnu10063/Mu-Silicium')]
    for candidate in candidates:
        if (candidate / 'Silicon/Silicium/SiliciumPkg/Library/FrameBufferSerialPortLib/Font.h').is_file():
            return candidate
    raise SystemExit('FrameBufferSerialPortLib/Font.h not found; pass UNIXNU_UEFI')


def load_record(relative):
    path = RECORD_DIR / relative
    if not path.is_file():
        raise SystemExit(f'missing compile record: {path}')
    return json.loads(path.read_text().strip().rstrip(','))


def command_for(record, kind, source, obj, compat_header, uefi):
    command = []
    args = record['arguments']
    i = 0
    while i < len(args):
        arg = args[i]
        if arg == record['file']:
            command.append(str(source))
        elif arg in ('-o', '-MF', '-MT', '-MJ'):
            if arg == '-o':
                command += ['-o', str(obj)]
            i += 1
        elif arg == '-Xclang' and i + 1 < len(args) and args[i + 1].startswith('-W'):
            i += 1
        elif kind == 'arm' and arg == '-D' and i + 1 < len(args) and args[i + 1].startswith('XNU_BOOT_PROGRESS='):
            i += 1
        elif kind == 'arm' and not arg.startswith(('-W', '-DXNU_BOOT_PROGRESS=')):
            command.append(arg)
        elif kind == 'bsd' and not arg.startswith('-W'):
            command.append(arg)
        i += 1
    if kind == 'arm':
        command += ['-DXNU_BOOT_PROGRESS=1', '-mgeneral-regs-only', '-Wall', '-Wextra', '-Werror',
                    '-Wno-error=unused-but-set-global', '-include', str(compat_header),
                    '-I', str(ROOT / '.cache/xnu-work/osfmk'),
                    '-I', str(uefi / 'Silicon/Silicium/SiliciumPkg/Library/FrameBufferSerialPortLib')]
    else:
        command += ['-mgeneral-regs-only', '-Wall', '-Wextra', '-Werror',
                    '-Wno-error=unused-but-set-global', '-include', str(compat_header)]
    return command


def ar_tool():
    for candidate in (os.environ.get('AR'), shutil.which('llvm-ar'),
                      '/opt/unixnu-linux/llvm/bin/llvm-ar', shutil.which('ar')):
        if candidate and Path(candidate).is_file():
            return candidate
    raise SystemExit('no ar tool found')


arm_record = load_record('osfmk/DEVELOPMENT/startup.o.json')
bsd_record = load_record('bsd/DEVELOPMENT/kern_exec.o.json')
uefi = find_uefi()
compat_header = PKG / 'BootProgressVnodeCompat.h'

items = [
    ('BootProgress', 'arm', PKG / 'BootProgress.c', True),
    ('BootFaultProbe', 'arm', PKG / 'BootFaultProbe.c', True),
    ('BootWatchdogPolicy', 'bsd', PKG / 'BootWatchdogPolicy.c', True),
    ('BootLatencyTrace', 'arm', PKG / 'BootLatencyTrace.c', True),
    ('BootProgressCompat', 'arm', PKG / 'BootProgressCompat.c', False),
    ('BootProgressWeakProviders', 'arm', PKG / 'BootProgressWeakProviders.c', False),
    ('BootReset', 'arm', PKG / 'BootReset.c', False),
]
report = {
    'official_source_commit': 'a1ce3983c83b9286c6cb4bcf81b217c1b501bdb5',
    'official_sources_modified': False,
    'scope': 'iOS 16.7.16 / xnu-10063 target subset of the official BootProgress layer',
    'objects': {},
}
objects = []
for name, kind, source, official in items:
    if not source.is_file():
        raise SystemExit(f'missing BootProgress source: {source}')
    obj = OUT / (name + '.o')
    record = arm_record if kind == 'arm' else bsd_record
    command = command_for(record, kind, source, obj, compat_header, uefi)
    (OUT / (name + '.command.json')).write_text(json.dumps(command, indent=2) + '\n')
    print('compile', name, flush=True)
    result = subprocess.run(command, cwd=record['directory'], capture_output=True, text=True, timeout=180)
    log_text = result.stdout + result.stderr
    (OUT / (name + '.compiler.txt')).write_text(log_text)
    if log_text.strip():
        print(log_text[-2000:], flush=True)
    report['objects'][name] = {
        'official': official,
        'source': str(source),
        'source_sha256': sha(source),
        'exit': result.returncode,
        'object_bytes': obj.stat().st_size if obj.exists() else None,
        'object_sha256': sha(obj) if obj.exists() else None,
    }
    if result.returncode or not obj.exists():
        raise SystemExit(f'compile failed: {name} ({result.returncode})')
    objects.append(obj)

archive = OUT / 'libBootProgress.a'
archive.unlink(missing_ok=True)
subprocess.run([ar_tool(), 'rcs', str(archive)] + [str(x) for x in objects], check=True, timeout=30)
report['archive_sha256'] = sha(archive)
report['archive_bytes'] = archive.stat().st_size
report['official_header_sha256'] = {
    name: sha(PKG / name) for name in (
        'BootProgressCore.h', 'BootProgressDisplay.h', 'BootProgressPulse.h',
        'BootProgressLifecycle.h', 'BootTime.h', 'BootLatencyUnwind.h',
        'BootLatencyStore.h', 'BootLatencyTrace.h', 'BootLatencyFiles.h')
}
report['compatibility_header_sha256'] = sha(compat_header)
(OUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS: boot progress archive', archive, report['archive_sha256'], flush=True)
