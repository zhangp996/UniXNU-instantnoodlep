#!/usr/bin/env python3
"""Build the iOS 16.7.16 guarded original-PMGR integration (ShengPlatformPower).

The bridge publishes the unchanged original ApplePMGRNub for AMFI using the exact
iOS 16.7.16 ApplePMGR/ApplePMGRNub ABI qualified from the previous prelinked kernel.
"""
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/sheng-platform-power'
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from native_prelink import macho, backed_offset, exports

CLANG = '/opt/unixnu-linux/llvm/bin/clang-24'
EXPECTED_PMGR_SHA256 = '74ac53a277da51806f323e8c7d765d4ce9baa443adf4e513be2cff52a245db0e'
EXPECTED_AMFI_SHA256 = '6cbea28deab02a2b848dfac28f11c3c00745b55e7b2a896bac3cf9a600a4c7b1'


def run(cmd, label, cwd=None):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, capture_output=True, text=True)
    (OUT / (label + '.log')).write_text(r.stdout + r.stderr)
    (OUT / (label + '.command.json')).write_text(json.dumps([str(c) for c in cmd], indent=2) + '\n')
    if r.returncode != 0:
        raise SystemExit((r.stdout + r.stderr)[-6000:])


def require(v, why):
    if not v:
        raise SystemExit(why)


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


kernel_path = ROOT.parent / 'kernel/kernel.macho'
require(kernel_path.is_file(), 'missing previous native kernel.macho for PMGR ABI qualification')
candidate = kernel_path.read_bytes()
meta = macho(candidate)


def read(va, n):
    at = backed_offset(meta['segments'], va, n, len(candidate))
    return candidate[at:at + n]


def ptr(va):
    return struct.unpack_from('<Q', read(va, 8))[0]


def words(va, expected):
    got = struct.unpack('<' + 'I' * len(expected), read(va, 4 * len(expected)))
    require(got == expected, f'instruction contract changed at {va:#x}: {got}')


def adrp_target(a, pc):
    immlo = (a >> 29) & 3
    immhi = (a >> 5) & 0x7ffff
    imm = (immhi << 2) | immlo
    if imm & (1 << 20):
        imm -= 1 << 21
    return (pc & ~0xfff) + (imm << 12)


def address_pair(pc, reg):
    first, second = struct.unpack('<2I', read(pc, 8))
    require((first & 0x9f00001f) == (0x90000000 | reg) and
            (second & 0xffc003ff) == (0x91000000 | (reg << 5) | reg),
            f'ADRP/ADD register pair differs at {pc:#x}')
    return adrp_target(first, pc) + ((second >> 10) & 4095)


def branch(pc):
    word = struct.unpack('<I', read(pc, 4))[0]
    require(word & 0xfc000000 in (0x14000000, 0x94000000), f'not an unconditional branch at {pc:#x}')
    value = word & 0x3ffffff
    return pc + 4 * (value - (1 << 26) if value & (1 << 25) else value)


def constructor_vptr(reader, pc):
    first, second, store = struct.unpack('<3I', reader(pc, 12))
    require((first & 0x9f00001f) == 0x90000008 and
            (second & 0xffc003ff) == 0x91000108 and store == 0xf9000008,
            'constructor must form x8 with ADRP/ADD and store it at this+0')
    return adrp_target(first, pc) + ((second >> 10) & 4095)

# Exact original iOS 16.7.16 modules from the candidate prelinked kernel.
require(hashlib.sha256(read(0xfffffff004893000, 0x38bec)).hexdigest() == EXPECTED_PMGR_SHA256,
        'original ApplePMGR executable differs')
require(hashlib.sha256(read(0xfffffff004937000, 0x1d788)).hexdigest() == EXPECTED_AMFI_SHA256,
        'original AppleMobileFileIntegrity executable differs')

# ApplePMGR MetaClass constructor: class name "ApplePMGR", size 0x36968; gMetaClass at 0x6c47410.
require(read(0xfffffff004893000, 32).hex() ==
        'fd7bbfa9fd030091c1bcffb021582d9142b20090424044f9032d8d526300a072',
        'ApplePMGR MetaClass constructor differs')
require(address_pair(0xfffffff004893170, 0) == 0xfffffff006c47410, 'ApplePMGR gMetaClass address differs')
# ApplePMGR C2/D2 and instance vptr.
require(branch(0xfffffff004893054) == 0xfffffff0048cb9c4, 'ApplePMGR constructor base call differs')
require(constructor_vptr(read, 0xfffffff004893058) == 0xfffffff005edbaf8, 'ApplePMGR vptr differs')
require(branch(0xfffffff004893164) == 0xfffffff0048cb9d0, 'ApplePMGR destructor differs')

# ApplePMGRNub MetaClass constructor (size 0x740) and gMetaClass at 0x6c47780.
require(read(0xfffffff0048bf0e4, 32).hex() ==
        'fd7bbfa9fd030091c1bbff90213c2b91e2b00090427044f903e88052b9310094',
        'ApplePMGRNub MetaClass constructor differs')
require(address_pair(0xfffffff0048bf1a8, 0) == 0xfffffff006c47780, 'ApplePMGRNub gMetaClass address differs')

# AMFI read/OR-bit-2/write contract and the original nub helpers it calls through GOT.
require(ptr(0xfffffff005ef16b8) == 0xfffffff0048c1734 and
        ptr(0xfffffff005ef16c0) == 0xfffffff0048bfdbc, 'AMFI PMGR import pointers differ')
words(0xfffffff00493a790, (0x940065a9, 0x321e0015, 0xaa1403e0, 0xaa1503e1, 0x940065a8))
require(branch(0xfffffff00493a790) == 0xfffffff004953e34 and
        branch(0xfffffff00493a7a0) == 0xfffffff004953e40, 'AMFI PMGR stub calls differ')
words(0xfffffff0048c1734, (0xf9404400, 0xb4000080, 0xf9400008, 0xf944e101,
                           0xd61f0020, 0x12800000, 0xd65f03c0))
words(0xfffffff0048bfdbc, (0xf9404400, 0xb4000080, 0xf9400008, 0xf944e502,
                           0xd61f0040, 0xd65f03c0))
# Original provider-vtable readAon/writeAon entries: read returns 0xffffffff, write returns immediately.
require(ptr(0xfffffff005edbaf8 + 312 * 8) == 0xfffffff0048bde04 and
        ptr(0xfffffff005edbaf8 + 313 * 8) == 0xfffffff0048bde0c,
        'original ApplePMGR read/write AON slots differ')
words(0xfffffff0048bde04, (0x12800000, 0xd65f03c0))
require(read(0xfffffff0048bde0c, 4).hex() == 'c0035fd6', 'original writeAon body differs')

# Original ApplePMGRNub factory (IORegistryEntry *, ApplePMGR *).
require(read(0xfffffff0048bf2d4, 8).hex() == 'f657bda9f44f01a9', 'PMGR nub factory prologue differs')
words(0xfffffff0048bf2f4, (0x5280e801, 0x9400311d))
require(branch(0xfffffff0048bf2f8) == 0xfffffff0048cb76c, 'PMGR nub factory allocator differs')
require(address_pair(0xfffffff0048bf300, 22) == 0xfffffff006c47780, 'PMGR nub factory metaclass differs')

header = '''// Generated exact storage/slot ABI for the iOS 16.7.16 ApplePMGR class.
#pragma once
#include <IOKit/IOPMGR.h>
class ApplePMGR : public IOPMGR {
 OSDeclareAbstractStructors(ApplePMGR)
 unsigned char originalPrivate[0x36968-sizeof(IOPMGR)];
public:
'''
guards = ''
for i in range(177, 325):
    if i == 312:
        header += ' virtual uint32_t readAon();\n'
    elif i == 313:
        header += ' virtual void writeAon(uint64_t);\n'
    else:
        header += f' virtual void opaque{i}() = 0;\n'
        guards += f' void opaque{i}() override {{ unavailable({i}); }}\n'
header += '};\nstatic_assert(sizeof(ApplePMGR)==0x36968,"Original provider storage");\n'
(OUT / 'OriginalPMGRABI.h').write_text(header)
(OUT / 'GuardedPMGRSlots.inc').write_text(guards)

source = ROOT / 'kits/instantnoodlep/ShengPlatformPower.cpp'
recipe = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
    .read_text().strip().rstrip(','))
cmd = []
args = recipe['arguments']
i = 0
while i < len(args):
    value = args[i]
    if value == recipe['file']:
        cmd.append(str(source))
    elif value in ('-o', '-MF', '-MT', '-MJ'):
        if value == '-o':
            cmd += ['-o', str(OUT / 'ShengPlatformPower.o')]
        i += 1
    elif value == '-Xclang' and i + 1 < len(args) and args[i + 1].startswith('-W'):
        i += 1
    elif not value.startswith('-W'):
        cmd.append(value)
    i += 1
cmd += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-c99-designator', '-Wno-reorder-init-list',
        '-Wno-deprecated-enum-enum-conversion', '-Wno-unnecessary-virtual-specifier',
        '-Wno-missing-designated-field-initializers',
        '-I', str(OUT), '-I', str(ROOT / '.cache/xnu-work/osfmk')]
run(cmd, 'compile', recipe['directory'])

raw = (OUT / 'ShengPlatformPower.o').read_bytes()
image = macho(raw)
st = next(p for c, p, _ in image['commands'] if c == 2)
sy, count, strings, _ = struct.unpack_from('<4I', raw, st + 8)
symbols = []
for i in range(count):
    ix, kind, section, _, va = struct.unpack_from('<IBBHQ', raw, sy + i * 16)
    symbols.append((raw[strings + ix:raw.index(b'\0', strings + ix)].decode(), va, kind))
vtable = next(va for name, va, _ in symbols if name == '__ZTV18ShengPlatformPower')
relocations = {}
for segment in image['segments']:
    for sec in segment['sections']:
        if sec['va'] <= vtable < sec['va'] + sec['size']:
            ro, rc = struct.unpack_from('<2I', raw, sec['command_offset'] + 56)
            for i in range(rc):
                offset, bits = struct.unpack_from('<2I', raw, ro + i * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                    relocations[sec['va'] + offset] = symbols[bits & 0xffffff][0]
TOTAL_SLOTS = 325
entries = [relocations.get(vtable + 16 + i * 8) for i in range(TOTAL_SLOTS)]
require(all(entries) and vtable + 16 + TOTAL_SLOTS * 8 not in relocations,
        'Exact owned 325-entry provider table')

by_name = {name: va for va, names in exports(candidate, meta).items() for name in names}
iopmgr_vtable = by_name['__ZTV6IOPMGR']
bindings = {
    '__ZN9ApplePMGRC2EPK11OSMetaClass': 0xfffffff00489303c,
    '__ZN9ApplePMGRD2Ev': 0xfffffff004893164,
    '__ZN9ApplePMGR10gMetaClassE': 0xfffffff006c47410,
}
for slot, name in enumerate(entries):
    if slot in (0, 1, 7) or (168 <= slot < TOTAL_SLOTS and slot not in (312, 313)):
        require('18ShengPlatformPower' in name, f'own guard/lifecycle required at slot {slot}: {name}')
    elif slot in (312, 313):
        require('9ApplePMGR' in name, f'original AON implementation must be inherited at slot {slot}')
        bindings[name] = ptr(0xfffffff005edbaf8 + slot * 8)
    else:
        require(by_name.get(name) == ptr(iopmgr_vtable + 16 + slot * 8),
                f'native IOPMGR/IOService entry differs at {slot}: {name}')
undefined = {n for n, _, k in symbols if k == 1 and 'ApplePMGR' in n}
require(undefined == set(bindings), f'All and only audited original base imports: {sorted(undefined)}')
bindings.update({
    '_sheng_original_pmgr_nub_create': 0xfffffff0048bf2d4,
    '_sheng_original_pmgr_nub_read': 0xfffffff0048c1734,
    '_sheng_original_pmgr_nub_write': 0xfffffff0048bfdbc,
})

asm = OUT / 'original-bindings.S'
asm.write_text(''.join(f'.globl {n}\n.set {n}, {v:#x}\n' for n, v in sorted(bindings.items())))
run([CLANG, '--target=arm64-apple-ios16.0.0', '-c', asm, '-o', OUT / 'original-bindings.o'], 'bindings')


def strip_mod_init_and_globalize(src, dst, section, symbol):
    data = bytearray(Path(src).read_bytes())
    magic, _, _, filetype, ncmds, sizeofcmds, _, _ = struct.unpack_from('<8I', data, 0)
    require(magic == 0xfeedfacf, 'not a 64-bit Mach-O object')
    off = 32
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from('<II', data, off)
        if cmd == 0x19:
            nsects = struct.unpack_from('<I', data, off + 64)[0]
            for j in range(nsects):
                sec = off + 72 + j * 80
                sectname = bytes(data[sec:sec + 16]).split(b'\0', 1)[0].decode()
                if sectname == section:
                    struct.pack_into('<Q', data, sec + 40, 0)
                    struct.pack_into('<I', data, sec + 48, 0)
                    struct.pack_into('<I', data, sec + 56, 0)
                    struct.pack_into('<I', data, sec + 60, 0)
        elif cmd == 2:
            symoff, nsyms, stroff, strsize = struct.unpack_from('<4I', data, off + 8)
            for i in range(nsyms):
                n_strx, n_type, n_sect, n_desc, n_value = struct.unpack_from('<IBBHQ', data, symoff + i * 16)
                end = data.index(0, stroff + n_strx)
                name = bytes(data[stroff + n_strx:end]).decode()
                if name == symbol:
                    struct.pack_into('<B', data, symoff + i * 16 + 4, n_type | 1)
        off += cmdsize
    Path(dst).write_bytes(data)


strip_mod_init_and_globalize(OUT / 'ShengPlatformPower.o', OUT / 'ShengPlatformPower.late.o',
                             '__mod_init_func', '__GLOBAL__sub_I_ShengPlatformPower.cpp')
archive = OUT / 'libShengPlatformPower.a'
archive.unlink(missing_ok=True)
run(['llvm-ar', 'rcs', archive, OUT / 'ShengPlatformPower.late.o', OUT / 'original-bindings.o'], 'archive')

report = {
    'passed': True,
    'source_sha256': sha(source),
    'archive_sha256': sha(archive),
    'bindings': {n: hex(v) for n, v in sorted(bindings.items())},
    'virtual_entries': TOTAL_SLOTS,
    'original_kernel_sha256': sha(kernel_path),
    'hardware_tested': False,
}
(OUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print('iOS16 PMGR bridge archive built: %s' % archive)
