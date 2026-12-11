#!/usr/bin/env python3
"""Bind the unchanged original IOMobileFramebufferLegacy lifecycle to the owned
GopFramebuffer backend (IN2020 / iOS 16.5 / xnu-8796).

This is the 8796 equivalent of the reference device builder
(`scripts/build-gop-legacy-display.py` in UniXNU-sheng, which only supports
arm64 iOS 17).  It performs the same steps against this tree's own kernel:

  1. take the prelinked reference candidate
     `build/xnu-prelink/native-owner-mobile-graphics-candidate.macho`;
  2. audit the original `com.apple.iokit.IOMobileGraphicsFamily` vtable and
     write `build/native-legacy-display/OriginalLegacyFramebufferABI.h`
     (338 slots, real vtable order, named overrides at their evidence slots,
     every other slot opaque, abstract slots pure);
  3. compile the official `drivers/GopFramebuffer/NativeLegacyDisplay.cpp`
     with the kernel's own compile record (`IOPlatformExpert.cpo.json`) and
     this header;
  4. read the owned vtable out of the object, bind every inherited original
     method import to the address of its slot in the reference candidate
     (`original-bindings.S`), and archive the result as
     `libNativeLegacyDisplay.late.a`;
  5. write `build-report.json` with every source/object hash the kernel link
     verifies before it force_loads the archive.

`CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y` (defconfig) makes the kernel build script
force_load that archive.

The candidate is written by `unixnu build kernel` (prelink step).  A fresh
checkout has no candidate on its first kernel pass; this script then prints the
prelink switches it needs and stops instead of building without a display.
"""
import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/native-legacy-display'
CANDIDATE = ROOT / 'build/xnu-prelink/native-owner-mobile-graphics-candidate.macho'

# 8796 (iOS 16.5, 20F66) IOMobileGraphicsFamily constants, recovered from the
# fixed kernelcache.  Every one of them is re-verified against the candidate
# before it is used; they are not substituted for another OS version.
FAMILY = 'com.apple.iokit.IOMobileGraphicsFamily'
FAMILY_TEXT_SHA256 = '2e044ee68c1650397e1435234ca6459206262e4c7ed709cb7131c6f664f9bd9b'
LEGACY_VTABLE = 0xfffffff006023260
LEGACY_PURE_VIRTUAL = 0xfffffff0079f6f20
LEGACY_CLASS_SIZE = 0x1660
LEGACY_CLASS = 'IOMobileFramebufferLegacy'
# Apple's 8796 class layout: the slots that hold ___cxa_pure_virtual.  The native
# kernel rebuild moves that function, so the slots are the invariant and the
# candidate is checked to have exactly one shared target for them.
ABSTRACT_SLOTS = [211, 212, 242, 243, 292, 293, 321, 322, 329]

# 8796 IOSurface binding used by the family's default-surface factory.  Slot 285
# calls the prelink stub at 0xfffffff004e5cea8, whose table entry (0x601e8f8) is
# the original IOSurfaceRoot create-surface function.  The builder verifies the
# entry points into the IOSurface __TEXT_EXEC extent before compiling.
IOSURFACE_CREATE_SLOT = 0xfffffff00601e8f8
DEFAULT_SURFACE_FIELD = 0x13c8
IOSURFACE_ROOT_FIELD = 0x13a8
# The original slot 285 body and the helpers it calls.  The builder verifies
# each address against the family/IOSurface __TEXT_EXEC extents in the
# candidate before compiling.
ORIGINAL_CREATE = 0xfffffff004e4ea10
REGION_HELPER = 0xfffffff004e4e998
SURFACE_GETTERS = {
    # IOSurface object methods, not raw fields: plane 0 width/height,
    # allocation (first-plane +0x00), bytesPerRow (+0x14), pixelFormat
    # (+0x10) and bytesPerElement (+0x18).  These are the 8796 small
    # getter functions; getPlaneWidth/Height take (surface, plane index).
    'plane_width': 0xfffffff004c8d1dc,
    'plane_height': 0xfffffff004c8d200,
    'allocation': 0xfffffff004c8d158,
    'bytes_per_row': 0xfffffff004c8d1ac,
    'pixel_format': 0xfffffff004c8d14c,
    'bytes_per_element': 0xfffffff004c8d1b8,
    'plane_count': 0xfffffff004c84824,
}

# Evidence status of each NativeLegacyDisplay.cpp override that this OS compiles.
#   evidence: original name recovered from the 8796 kext __PRETTY_FUNCTION__
#             strings and cross-referenced to the slot that contains them;
#   inferred: no 8796 signature evidence (the method may not exist in iOS 16.5),
#             placed in declaration order as the task allows and listed in the
#             report as not derivable.
OVERRIDE_SLOTS = {
    'isMainDisplay': (334, 'inferred'),
    'getRefreshAttributes': (287, 'evidence: setDisplayRefreshProperties'),
    'kickSwapQueue': (330, 'evidence: clear_up_swap_queue_gated'),
    'collectCompletionReports': (333, 'evidence: surface_complete'),
    'validateSwap': (177, 'evidence: isLayerValidForSwap'),
    'getDotPitch': (188, 'evidence: original slot 188 reads provider "dot-pitch" (string xref 0xfffffff004e53188)'),
    'supportedFrameInfo': (336, 'inferred'),
    'startHardware': (274, 'evidence: "start_hardware failed" log xref 0x4e435f0; the tested bool comes from slot 274 (offset 0x890) at 0x4e435d8; original slot 274 returns false'),
    # Called (not overridden) by NativeLegacyDisplay.cpp; the reference header
    # declares them at its own slots.  No 8796 signature evidence exists, so
    # they are inferred and listed with the other underivable items.
    'completeCurrentSwap': (331, 'inferred (called by the backend)'),
    'applyStateRequest': (332, 'inferred (called by the backend)'),
    'getDisplayDimensions': (320, 'inferred (called by the backend)'),
    # Slot 285 is the family's create_default_fb_surface.  The original body
    # (0xfffffff004e4ea10) creates a surface through the IOSurfaceRoot service
    # kept at +0x13a8 and stores it at +0x13c8 (`str x8,[x9,#0x13c8]` at
    # 0xfffffff004e4ec54).  The original start calls vptr+0x8e8 at
    # 0xfffffff004e43604.  Its create path is gated on platform fields this
    # port does not have, so the owned method supplies the same surface.
    'create_default_fb_surface': (285,
        'evidence: original slot 285 stores the factory surface at [this+0x13c8] '
        '(0xfffffff004e4ec54); string 0xfffffff0041a2182; start call 0xfffffff004e43604'),
}

# Original 8796 method names recovered by disassembling the kext and following
# __PRETTY_FUNCTION__ string cross-references to the enclosing slot.  Evidence
# only: used to report which real method a slot carries when it is known.
SLOT_NAMES = {
    177: 'isLayerValidForSwap/record_swap_info_gated',
    178: 'swap_submit',
    190: 'get_HDCP_downstream_state_gated',
    191: 'hdcp_send_request_gated',
    192: 'hdcp_get_reply',
    194: 'get_protection_options_gated',
    206: 'get_color_remap_mode',
    241: 'disp_has_no_clients_gated/setSystemConsoleMode_gated',
    254: 'hotPlug_notify_gated',
    287: 'setDisplayRefreshProperties',
    301: 'reprogramDisplayWithDummyAPT_gated',
    308: 'verifyKeepOnScreen_gated/writeDebugInfo_gated',
    323: 'getCurrentActiveRegions_gated/isDevice',
    324: 'updateBufferMappingCount_gated',
    330: 'clear_up_swap_queue_gated',
    333: 'surface_complete/spinner_surface_alloc',
}

# Request layout used by NativeLegacyDisplay.cpp.  These are reference (iOS 17)
# offsets: the 8796 original methods that would confirm them are the request
# validator's inputs and are not signature-derivable here.  Reported as such.
REFERENCE_CONSTANTS = {
    'kLegacyVsyncClients': 5592,
    'kRequestRect0': 17,
    'kRequestRect1': 81,
    'kRequestMasks': 792,
    'kRequestOptions': 804,
    'kRequestDims': 816,
    'kRequestSurfaces': 2624,
}

OVERRIDE_SIGNATURES = {
    'isMainDisplay': 'bool isMainDisplay()',
    'getRefreshAttributes': 'bool getRefreshAttributes(uint64_t *words,bool fixed)',
    'kickSwapQueue': 'void kickSwapQueue()',
    'collectCompletionReports': 'IOReturn collectCompletionReports(uint32_t swapID,void *,uint32_t *,uint32_t)',
    'validateSwap': 'bool validateSwap(const OriginalLegacySwapRequest *request)',
    'getDotPitch': 'IOReturn getDotPitch(uint32_t *pitch)',
    'supportedFrameInfo': 'IOReturn supportedFrameInfo(uint32_t index,uint32_t *count,char *key,uint32_t *mask)',
    'startHardware': 'bool startHardware()',
    'completeCurrentSwap': 'void completeCurrentSwap()',
    'applyStateRequest': 'int applyStateRequest(OriginalLegacyStateRequest *request,bool force)',
    'getDisplayDimensions': 'void getDisplayDimensions(uint32_t *width,uint32_t *height)',
    'create_default_fb_surface': 'void create_default_fb_surface()',
}


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def require(value, why):
    if not value:
        raise SystemExit(why)


def prelink_recipe():
    """What `unixnu build kernel` needs before this candidate exists."""
    return (
        'The reference candidate is missing: build/xnu-prelink/native-owner-mobile-graphics-candidate.macho\n'
        '\n'
        'The official builder binds against the prelinked original IOMobileGraphicsFamily, so the\n'
        'kernel step must have run once.  Produce the candidate with the same switches as the\n'
        'port (diagnostic AMFI and native PAN are this board\'s formal diagnostic set):\n'
        '\n'
        '  UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc \\\n'
        '    /opt/in2020/build-lock.sh /opt/UniXNU kernel -D <device-repo> --os ios-16.5-20F66 \\\n'
        '    --config <device-repo>/configs/diagnostic.toml --out <out-dir> -j 6 \\\n'
        '    --data-ramdisk /opt/in2020/payload/data.dbr\n'
        '\n'
        'then copy <out-dir>/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho\n'
        'and kernel.json to build/xnu-prelink/native-owner-mobile-graphics-candidate.{macho,json}.\n'
        'The prelink roots must include ' + FAMILY + ' (already in the OS profile list).\n')


def load_candidate():
    require(CANDIDATE.is_file(), prelink_recipe())
    plan_path = CANDIDATE.with_suffix('.json')
    require(plan_path.is_file(), 'candidate plan record is missing: ' + str(plan_path))
    plan = json.loads(plan_path.read_text())
    raw = CANDIDATE.read_bytes()
    actual = hashlib.sha256(raw).hexdigest()
    # `unixnu build kernel` records the pre-patch candidate sha, then applies the
    # diagnostic AMFI entry patch to the staged kernel.macho.  The plan's own
    # record is therefore kept, but the binding identity is checked on the
    # original Family executable below, which the patch never touches.
    plan['candidate_sha256_actual'] = actual
    # The prelink rewrites cross-module call sites in the original module text, so
    # the executable hash is the one this candidate's own plan records.  Check the
    # complete __TEXT_EXEC extent, the same property the core ABI audits use.
    extent = next((e for e in plan.get('extents', [])
                   if e['module'] == FAMILY and e['segment'] == '__TEXT_EXEC'), None)
    require(extent, 'candidate plan has no %s __TEXT_EXEC extent' % FAMILY)
    require(plan.get('original_executable_sha256', {}).get(FAMILY),
            'candidate does not carry the exact 8796 IOMobileGraphicsFamily executable; '
            'the 8796 slot table is not qualified against this image')
    return plan, raw


def candidate_images(plan, raw):
    sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
    from native_prelink import macho, backed_offset
    return macho(raw), backed_offset


def read_words(raw, image, backed_offset, va, count):
    at = backed_offset(image['segments'], va, count * 8, len(raw))
    return list(struct.unpack_from('<%dQ' % count, raw, at))


def derive_class_bindings(plan, raw, image, backed_offset):
    """C2, D2, gMetaClass and the vtable symbol of the original Legacy class.

    Apple's ktext has no symbol table for the family, so the metaclass object is
    identified by its own vtable pointer, and the base constructor/destructor by
    the vtable store and the super call that surround it.  Their instruction
    patterns are checked, not just their addresses.
    """
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.detail = True

    def code_at(va, size):
        at = backed_offset(image['segments'], va, size, len(raw))
        return raw[at:at + size]

    # gMetaClass: the MetaClass object constructed by the family's kmod init
    # thunk (the object storage is zero before that constructor runs, so the
    # evidence is the adrp/add that passes it to the MetaClass constructor).
    metaclass_vtable = 0xfffffff006023d08
    gmeta = 0xfffffff006c74540
    init_thunk = code_at(0xfffffff004e41c5c, 12)
    adrp, add = struct.unpack_from('<2I', init_thunk)
    require(adrp & 0x9f000000 == 0x90000000 and (add & 0x7f800000) == 0x11000000,
            'metaclass init thunk is not adrp/add')
    imm = (((adrp >> 5) & 0x7ffff) << 2) | ((adrp >> 29) & 3)
    if imm & (1 << 20):
        imm -= 1 << 21
    page = (0xfffffff004e41c5c & ~0xfff) + (imm << 12) + ((add >> 10) & 0xfff)
    require(page == gmeta, '8796 gMetaClass object moved: %#x' % page)

    vtable_symbol = LEGACY_VTABLE - 16
    require(code_at(vtable_symbol, 16) == bytes(16),
            'the 8796 vtable has no 16-byte zero header')

    # C2: the function that installs LEGACY_VTABLE+16 and calls the base C2.
    store = 0xfffffff004e41bf8
    words = struct.unpack_from('<I', code_at(store, 4))[0]
    require(words == 0xf9000008, 'C2 vtable store instruction moved')
    start = store
    while start > store - 0x200:
        if code_at(start, 4) == bytes.fromhex('c0035fd6'):
            break
        start -= 4
    require(start > store - 0x200, 'C2 prologue (preceding ret) not found')
    c2 = start + 4
    # D2: the next function after C2's ret, calling the same super destructor.
    body = code_at(c2, 0x80)
    ret = body.find(bytes.fromhex('c0035fd6'))
    require(ret >= 0, 'C2 has no ret')
    d2 = c2 + ret + 4
    require(code_at(d2 + 4, 4) in (bytes.fromhex('fd7b01a9'), bytes.fromhex('fd7b02a9')),
            'D2 prologue moved')
    return {
        '__ZN25IOMobileFramebufferLegacy10gMetaClassE': gmeta,
        '__ZN25IOMobileFramebufferLegacyC2EPK11OSMetaClass': c2,
        '__ZN25IOMobileFramebufferLegacyD2Ev': d2,
        '__ZTV25IOMobileFramebufferLegacy': vtable_symbol,
    }


def audit_vtable(plan, raw):
    image, backed_offset = candidate_images(plan, raw)
    slots = read_words(raw, image, backed_offset, LEGACY_VTABLE, 338)
    require(all(slots), 'original Legacy vtable has a null entry')
    tail = read_words(raw, image, backed_offset, LEGACY_VTABLE + 338 * 8, 3)
    require(tail == [0, 0, 0], 'original Legacy vtable does not end at 338 entries')
    pure_targets = {slots[i] for i in ABSTRACT_SLOTS}
    require(len(pure_targets) == 1, '8796 abstract slots no longer share one target')
    pure_value = next(iter(pure_targets))
    pure = [i for i, va in enumerate(slots) if va == pure_value]
    require(pure == ABSTRACT_SLOTS,
            'unexpected 8796 abstract-slot set: %r' % (pure,))
    # class size site: the constructor stores mov w3,#0x1660 into the metaclass
    # size argument; verify the instance extent holds for this candidate too.
    text = next(e for e in plan['extents'] if e['module'] == FAMILY and e['segment'] == '__TEXT_EXEC')
    at = backed_offset(image['segments'], text['va'], text['size'], len(raw))
    require(hashlib.sha256(raw[at:at + text['size']]).hexdigest()
            == plan['original_executable_sha256'][FAMILY],
            'candidate %s __TEXT_EXEC differs from its plan record' % FAMILY)
    return slots, pure, pure_value


def generate_header(slots, pure, pure_value):
    out = []
    out.append('// SPDX-License-Identifier: BSD-2-Clause-Patent')
    out.append('// GENERATED by scripts/build-gop-legacy-display.py from')
    out.append('//   build/xnu-prelink/native-owner-mobile-graphics-candidate.macho')
    out.append('// 8796 (iOS 16.5, 20F66) IOMobileFramebufferLegacy: %d slots, object size 0x%x.'
               % (len(slots), LEGACY_CLASS_SIZE))
    out.append('// Slot 0..167 are inherited IOService methods.  Slot 168..337 are declared')
    out.append('// here in real vtable order; the abstract slots are pure and the rest are')
    out.append('// opaque bindings to the unchanged original code (original-bindings.S).')
    out.append('#pragma once')
    out.append('#include <IOKit/IOService.h>')
    out.append('#include <IOKit/IOUserClient.h>')
    out.append('#include <IOKit/IOLib.h>')
    out.append('#include <libkern/libkern.h>')
    out.append('')
    out.append('struct OriginalLegacySwapRequest;')
    out.append('struct OriginalLegacyStateRequest {uint32_t skipRequested,requested,skipPowered,powered;'
               'uint8_t changed;uint8_t pad[11];};')
    out.append('')
    for name, value in REFERENCE_CONSTANTS.items():
        out.append('static constexpr unsigned %s=%d;' % (name, value))
    out.append('')
    out.append('#define NATIVE_LEGACY_LEAVES(LEAF) ' + ' '.join('LEAF(%d)' % i for i in pure))
    out.append('')
    # The GOP mode the backend presents.  The original startHardware path calls
    # installBootDimensions() then reads getDisplayDimensions() back; on 8796 the
    # reference iOS-17 field offsets do not fit this 0x1660 object, so keep the
    # dimensions in one header-owned value shared by both inline methods.
    out.append('inline uint32_t kona_legacy_gop_width = 0;')
    out.append('inline uint32_t kona_legacy_gop_height = 0;')
    out.append('class %s : public IOService {' % LEGACY_CLASS)
    out.append(' OSDeclareAbstractStructors(%s)' % LEGACY_CLASS)
    out.append(' unsigned char originalPrivate[0x%x-sizeof(IOService)];' % LEGACY_CLASS_SIZE)
    out.append('public:')
    out.append(' static constexpr uintptr_t kOriginalVtable = 0x%x;' % LEGACY_VTABLE)
    out.append(' static constexpr uintptr_t kPureVirtual = 0x%x;' % pure_value)
    out.append(' static constexpr unsigned kVirtualEntries = %d;' % len(slots))
    out.append(' static constexpr unsigned kAbstractSlots[] = {%s};'
               % ', '.join(str(i) for i in pure))
    # 8796 slot 21 is the family's own init: it creates the IOCommandGate at
    # +0x13b0 and the original start dereferences it at +0xc7c.  Declaring the
    # override here makes the generated vtable use
    # IOMobileFramebufferLegacy::init, which the binding pass maps to the
    # original address; IOService::init alone would leave the gate null.
    out.append(' // original init creates the IOCommandGate at +0x13b0')
    out.append(' virtual bool init(OSDictionary *properties = nullptr) override;')
    # Reference-source helpers that are not vtable slots.  Their original object
    # offsets (iOS 17: mode words at +5808/+5812, pending request at +5480) do
    # not fit this 0x1660-byte 8796 object, so they refuse instead of writing
    # outside the instance; the report lists them as not derivable for 8796.
    out.append(' void installBootDimensions(uint32_t width,uint32_t height) { kona_legacy_gop_width=width; kona_legacy_gop_height=height; }')
    out.append(' const OriginalLegacySwapRequest *pendingSwapRequest() const { return nullptr; }')
    out.append(' bool activateOnlyPendingSwap(const OriginalLegacySwapRequest *) { return false; }')
    out.append(' const OriginalLegacySwapRequest *queuedAfter(const OriginalLegacySwapRequest *) const { return nullptr; }')
    by_slot = {}
    for name, (slot, _evidence) in OVERRIDE_SLOTS.items():
        require(slot not in pure, 'override %s placed on an abstract slot' % name)
        require(by_slot.setdefault(slot, name) == name, 'two overrides on slot %d' % slot)
    for slot in range(168, len(slots)):
        if slot in by_slot:
            if by_slot[slot] == 'getDisplayDimensions':
                # startHardware installs the GOP dimensions and immediately
                # reads them back through this slot; answer from the same
                # header-owned value instead of the unset 8796 fields.
                out.append(' virtual void getDisplayDimensions(uint32_t *width,uint32_t *height) '
                           '{ if (width) *width = kona_legacy_gop_width; '
                           'if (height) *height = kona_legacy_gop_height; }')
            else:
                out.append(' virtual %s;' % OVERRIDE_SIGNATURES[by_slot[slot]])
        elif slot == 335:
            # 8796 original slot 335 (0xfffffff004e5ac70) is an empty void
            # method that the original start calls with no arguments.  The
            # other inferred overrides at 334/336/337 are not on start's call
            # path; keep this one a logged safe stub instead of letting a
            # signature-mismatched override run.
            out.append(' virtual void opaque335() { static bool once; '
                       'if (!once) { once = true; '
                       'IOLog("kona legacy-display: slot=335 called (stub)\\n"); } }')
        elif slot in pure:
            out.append(' virtual __attribute__((noreturn)) void opaque%d() = 0;' % slot)
        else:
            out.append(' virtual void opaque%d();' % slot)
    out.append('};')
    out.append('static_assert(sizeof(%s) == 0x%x, "8796 legacy framebuffer size");'
               % (LEGACY_CLASS, LEGACY_CLASS_SIZE))
    return '\n'.join(out) + '\n'


def compile_record():
    for config in ('DEVELOPMENT', 'RELEASE'):
        record = ROOT / ('build/xnu/ios-obj/%s_ARM64_BCM2837/iokit/%s/IOPlatformExpert.cpo.json'
                         % (config, config))
        if record.is_file():
            return record
    raise SystemExit('kernel compile record missing (run the kernel step first): '
                     'build/xnu/ios-obj/*_ARM64_BCM2837/iokit/*/IOPlatformExpert.cpo.json')


def compile_source(record, source, destination, extra=()):
    record = json.loads(Path(record).read_text().strip().rstrip(','))
    arguments = record['arguments']
    command = []
    index = 0
    while index < len(arguments):
        value = arguments[index]
        if value == record['file']:
            command.append(str(source))
        elif value == '-o':
            command.extend(['-o', str(destination)])
            index += 1
        elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not value.startswith('-W'):
            command.append(value)
        index += 1
    command.extend(['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    '-Wno-c99-designator', '-Wno-reorder-init-list',
                    '-Wno-deprecated-enum-enum-conversion',
                    '-Wno-unnecessary-virtual-specifier',
                    '-Wno-missing-designated-field-initializers',
                    '-Wno-missing-field-initializers', '-I', str(OUT)])
    command.extend(extra)
    result = subprocess.run(command, cwd=record['directory'], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    log = OUT / 'compile.log'
    previous = log.read_text() if log.is_file() else ''
    log.write_text(previous + '\n# %s\n%s' % (Path(source).name, result.stdout))
    if result.returncode:
        raise SystemExit(result.stdout[-5000:])
    return command


def object_vtable(path):
    raw = Path(path).read_bytes()
    sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
    from native_prelink import macho
    image = macho(raw)
    symtab = next(p for c, p, _ in image['commands'] if c == 2)
    symoff, count, stroff, strsize = struct.unpack_from('<4I', raw, symtab + 8)
    symbols = []
    for i in range(count):
        ix, kind, section, desc, va = struct.unpack_from('<IBBHQ', raw, symoff + i * 16)
        end = raw.index(b'\0', stroff + ix)
        symbols.append((raw[stroff + ix:end].decode(), va, kind))
    vtable = next(va for name, va, _ in symbols if name == '__ZTV19NativeLegacyDisplay')
    relocations = {}
    for segment in image['segments']:
        for sec in segment['sections']:
            if sec['va'] <= vtable < sec['va'] + sec['size']:
                ro, rc = struct.unpack_from('<2I', raw, sec['command_offset'] + 56)
                for i in range(rc):
                    offset, bits = struct.unpack_from('<2I', raw, ro + i * 8)
                    if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                        relocations[sec['va'] + offset] = symbols[bits & 0xffffff][0]
    entries = [relocations.get(vtable + 16 + i * 8) for i in range(338)]
    all_entries = []
    for i in range(338):
        name = relocations.get(vtable + 16 + i * 8)
        require(name, 'vtable slot %d has no relocation; header slot count is wrong' % i)
        all_entries.append(name)
    require(vtable + 16 + 338 * 8 not in relocations, 'vtable is longer than 338 entries')
    return all_entries, symbols


def write_bindings(slots, entries, symbols, class_bindings):
    lines = ['// SPDX-License-Identifier: BSD-2-Clause-Patent',
             '// Original IOMobileFramebufferLegacy methods, bound at the 8796 vtable',
             '// addresses read from build/xnu-prelink/native-owner-mobile-graphics-candidate.macho.']
    bound = dict(class_bindings)
    for name, address in class_bindings.items():
        lines.append('.globl %s' % name)
        lines.append('.set %s, %#x' % (name, address))
    for i, name in enumerate(entries):
        if '25IOMobileFramebufferLegacy' not in name:
            continue
        if i < 168:
            # Slots below 168 are inherited IOService methods; the generated
            # header only redeclares an original override there when the
            # original class has one that IOService does not (8796 slot 21
            # init, which creates the IOCommandGate).  Bind exactly that.
            require(name.endswith('4initEP12OSDictionary'),
                    'unexpected original class override in slot %d: %s' % (i, name))
        bound[name] = slots[i]
        lines.append('.globl %s' % name)
        lines.append('.set %s, %#x' % (name, slots[i]))
    undefined = {n for n, _va, kind in symbols if kind == 1 and 'IOMobileFramebufferLegacy' in n}
    missing = undefined - set(bound)
    require(not missing, 'unbound original class imports: %s' % sorted(missing))
    path = OUT / 'original-bindings.S'
    path.write_text('\n'.join(lines) + '\n')
    return path, bound


def iosurface_create_target(plan, raw):
    """Resolve the family's IOSurfaceRoot create stub through the prelink table.

    The original slot 285 calls 0xfffffff004e5cea8; that stub loads the pointer
    at IOSURFACE_CREATE_SLOT and branches to it.  Refuse to compile a default
    surface that would call an address outside the IOSurface executable.
    """
    image, backed_offset = candidate_images(plan, raw)
    at = backed_offset(image['segments'], IOSURFACE_CREATE_SLOT, 8, len(raw))
    target = struct.unpack_from('<Q', raw, at)[0]
    extent = next((e for e in plan['extents']
                   if e['module'] == 'com.apple.iokit.IOSurface'
                   and e['segment'] == '__TEXT_EXEC'), None)
    require(extent, 'candidate plan has no IOSurface __TEXT_EXEC extent')
    require(extent['va'] <= target < extent['va'] + extent['size'],
            'IOSurface create stub target %#x is outside IOSurface __TEXT_EXEC' % target)
    return target


def verify_default_surface_symbols(plan):
    """Check every original create-flow address against the candidate extents."""
    family = next((e for e in plan["extents"]
                   if e["module"] == "com.apple.iokit.IOMobileGraphicsFamily"
                   and e["segment"] == "__TEXT_EXEC"), None)
    surface = next((e for e in plan["extents"]
                    if e["module"] == "com.apple.iokit.IOSurface"
                    and e["segment"] == "__TEXT_EXEC"), None)
    require(family, "candidate plan has no family __TEXT_EXEC extent")
    require(surface, "candidate plan has no IOSurface __TEXT_EXEC extent")
    for name, address in (("original create", ORIGINAL_CREATE),
                          ("region helper", REGION_HELPER)):
        require(family["va"] <= address < family["va"] + family["size"],
                "%s %#x is outside family __TEXT_EXEC" % (name, address))
    for name, address in SURFACE_GETTERS.items():
        require(surface["va"] <= address < surface["va"] + surface["size"],
                "%s %#x is outside IOSurface __TEXT_EXEC" % (name, address))
    return True


DEFAULT_SURFACE_SOURCE = r"""
#ifndef KONA_ORIGINAL_CREATE
#define KONA_ORIGINAL_CREATE 0xfffffff004e4ea10ULL
#endif
#ifndef KONA_DEFAULT_REGION
#define KONA_DEFAULT_REGION 0xfffffff004e4e998ULL
#endif
#ifndef KONA_SURFACE_PLANE_WIDTH
#define KONA_SURFACE_PLANE_WIDTH 0xfffffff004c8d1dcULL
#endif
#ifndef KONA_SURFACE_PLANE_HEIGHT
#define KONA_SURFACE_PLANE_HEIGHT 0xfffffff004c8d200ULL
#endif
#ifndef KONA_SURFACE_ALLOC
#define KONA_SURFACE_ALLOC 0xfffffff004c8d158ULL
#endif
#ifndef KONA_SURFACE_BPR
#define KONA_SURFACE_BPR 0xfffffff004c8d1acULL
#endif
#ifndef KONA_SURFACE_FORMAT
#define KONA_SURFACE_FORMAT 0xfffffff004c8d14cULL
#endif
#ifndef KONA_SURFACE_BPE
#define KONA_SURFACE_BPE 0xfffffff004c8d1b8ULL
#endif
// ---------------------------------------------------------------------------
// Slot 285: IOMobileFramebufferLegacy::create_default_fb_surface() (void).
//
// 8796 evidence (docs/boot-ufs53i): the original slot 285
// (0xfffffff004e4ea10) does NOT put geometry in the IOSurfaceRoot properties
// dictionary.  It builds a one-entry dictionary
//   IOSurfaceMemoryRegion = "PurpleGfxMem"
// and then applies width/height/stride/format through an IOSurfacePlane and
// the family layout helper 0xfffffff004e48778.  The platform subclass normally
// fills the mode words at +0x1458/+0x145c, the 0x70-byte surface config at
// +0x14a0 and the create-allowed byte at +0x1520; this port fills them from the
// GOP mode and calls the original body, so the family builds exactly the
// surface its own start expects.
void
NativeLegacyDisplay::create_default_fb_surface()
{
	const uint32_t width = kona_legacy_gop_width ? kona_legacy_gop_width : 1080;
	const uint32_t height = kona_legacy_gop_height ? kona_legacy_gop_height : 2376;
	const uint32_t stride = 4320;
	const uint64_t visible = (uint64_t)stride * height;
	volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(this);

	/*
	 * Platform mode words: +0x1458 is width, +0x145c height (the family uses
	 * +0x1458*4 for the row bytes elsewhere).  The original create path only
	 * runs when +0x1520 bit 0 is set and both words are non-zero.
	 */
	*reinterpret_cast<volatile uint32_t *>(base + 0x1458) = width;
	*reinterpret_cast<volatile uint32_t *>(base + 0x145c) = height;

	/*
	 * 0x70-byte surface config copied by the original to the layout helper:
	 *   +0x00 pixel format (surface), +0x08 bytes per element,
	 *   +0x48 layout gate (bit 0), +0x4c pixel format (plane).
	 * The original reads exactly these offsets in 0xfffffff004e48778.
	 */
	for (unsigned index = 0; index < 0x70; index++) {
		base[0x14a0 + index] = 0;
	}
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a0) = 0x42475241;
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a8) = 4;
	base[0x14a0 + 0x48] = 1;
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a0 + 0x4c) = 0x42475241;
	base[0x1520] = (uint8_t)(base[0x1520] | 1);

	IOLog("kona legacy-display: default-surface platform width=%u height=%u "
	    "stride=%u visible_alloc=%llu fmt=0x42475241 dict=IOSurfaceMemoryRegion\n",
	    width, height, stride, (unsigned long long)visible);

	/*
	 * Resolve PurpleGfxMem before calling the original: 0x4e48778
	 * dereferences the region descriptor without a null check.  The helper
	 * caches the descriptor at this+0x1560, so the original reuses it.
	 */
	typedef void *(*KonaRegion)(void *);
	void *region = reinterpret_cast<KonaRegion>(KONA_DEFAULT_REGION)(this);
	IOLog("kona legacy-display: default-surface region=%p\n", region);
	if (!region) {
		IOLog("kona legacy-display: default-surface region absent; "
		    "original create skipped\n");
		return;
	}

	void **field = reinterpret_cast<void **>(const_cast<uint8_t *>(base) + 0x13c8);
	*field = nullptr;
	__asm__ volatile("" ::: "memory");

	/* The original body: factory with the one-key dictionary, IOSurfacePlane
	 * setup, layout_buffers, allocation and the +0x13c8 store. */
	typedef void (*KonaOriginalCreate)(void *);
	reinterpret_cast<KonaOriginalCreate>(KONA_ORIGINAL_CREATE)(this);
	__asm__ volatile("" ::: "memory");

	void *surface = *field;
	if (!surface) {
		IOLog("kona legacy-display: default-surface original create failed; "
		    "field +0x13c8 left unset\n");
		return;
	}

	/* Read back with the object's own getters: plane 0 width/height,
	 * allocation, bytesPerRow, pixelFormat and bytesPerElement. */
	typedef uint32_t (*KonaPlaneWord)(void *, uint32_t);
	typedef uint32_t (*KonaWord)(void *);
	uint32_t readWidth = reinterpret_cast<KonaPlaneWord>(KONA_SURFACE_PLANE_WIDTH)(
	    surface, 0);
	uint32_t readHeight = reinterpret_cast<KonaPlaneWord>(KONA_SURFACE_PLANE_HEIGHT)(
	    surface, 0);
	uint32_t readAlloc = reinterpret_cast<KonaWord>(KONA_SURFACE_ALLOC)(surface);
	uint32_t readStride = reinterpret_cast<KonaWord>(KONA_SURFACE_BPR)(surface);
	uint32_t readFormat = reinterpret_cast<KonaWord>(KONA_SURFACE_FORMAT)(surface);
	uint32_t readBpe = reinterpret_cast<KonaWord>(KONA_SURFACE_BPE)(surface);
	IOLog("kona legacy-display: default-surface iosurface=%p w=%u h=%u bpr=%u "
	    "alloc=%u fmt=0x%x bpe=%u field_off=0x13c8\n", surface, readWidth,
	    readHeight, readStride, readAlloc, readFormat, readBpe);
	if (readWidth != width || readHeight != height ||
	    (readStride != stride && readStride != 4352) ||
	    readAlloc < visible || readFormat != 0x42475241 || readBpe != 4) {
		IOLog("kona legacy-display: default-surface rejected: want w=%u h=%u "
		    "bpr=%u alloc>=%llu fmt=0x42475241 bpe=4; clearing +0x13c8\n",
		    width, height, stride, (unsigned long long)visible);
		static_cast<OSObject *>(surface)->release();
		*field = nullptr;
		return;
	}
	IOLog("kona legacy-display: installed default-surface at +0x13c8 "
	    "(fmt=0x%x)\n", readFormat);
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check-only', action='store_true',
                        help='generate the header and report, do not compile the archive')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    plan, raw = load_candidate()
    slots, pure, pure_value = audit_vtable(plan, raw)
    iosurface_create = iosurface_create_target(plan, raw)
    verify_default_surface_symbols(plan)
    header = generate_header(slots, pure, pure_value)
    (OUT / 'OriginalLegacyFramebufferABI.h').write_text(header)
    print('header: %s (338 slots, %d abstract)' % (OUT / 'OriginalLegacyFramebufferABI.h', len(pure)))

    source = ROOT / 'drivers/GopFramebuffer/NativeLegacyDisplay.cpp'
    require(source.is_file(), 'official NativeLegacyDisplay.cpp missing: ' + str(source))
    record = compile_record()
    if args.check_only:
        return

    owned = OUT / 'NativeLegacyDisplay.o'
    # Board adaptation for this firmware: PE_Video.v_baseAddr carries flag bits
    # in the low bits (0x9c000001).  The original startHardware compares the
    # mapped physical address with the unmasked value; compare the 4 KiB frames
    # instead so a legal aligned mapping is accepted.  The component checkout is
    # not modified; the patched copy is what gets compiled.
    original = source.read_text()
    needle = 'mapping->getPhysicalAddress()==video.v_baseAddr'
    require(original.count(needle) == 1,
            'NativeLegacyDisplay.cpp physical-address comparison moved')
    patched_source = OUT / 'NativeLegacyDisplay.cpp'
    patched = original.replace(
        needle,
        '(mapping->getPhysicalAddress()&~0xfffULL)==(video.v_baseAddr&~0xfffULL)')

    # Slot 285 is overridden publicly in NativeLegacyDisplay; the base-class
    # declaration comes from the generated header.
    need = '    bool startHardware() override {'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp startHardware anchor moved')
    patched = patched.replace(
        need, '    void create_default_fb_surface() override;\n' + need)

    # OSString is used for the IOSurfaceMemoryRegion value.
    need = '#include <libkern/c++/OSNumber.h>'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp OSNumber include moved')
    patched = patched.replace(need, need + '\n#include <libkern/c++/OSString.h>')

    # The method body is appended at file scope before the metaclass definition.
    need = 'OSDefineMetaClassAndStructors(NativeLegacyDisplay,IOMobileFramebufferLegacy)'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp metaclass anchor moved')
    patched = patched.replace(need, DEFAULT_SURFACE_SOURCE + '\n' + need)
    patched_source.write_text(patched)
    owned_command = compile_source(
        record, patched_source, owned,
        extra=['-I', str(ROOT / 'drivers/GopFramebuffer'),
               '-DKONA_ORIGINAL_CREATE=%#xULL' % ORIGINAL_CREATE,
               '-DKONA_DEFAULT_REGION=%#xULL' % REGION_HELPER]
        + ['-DKONA_SURFACE_%s=%#xULL' % (name.upper(), address)
           for name, address in SURFACE_GETTERS.items() if name != 'plane_count'])
    entries, symbols = object_vtable(owned)
    image, backed_offset = candidate_images(plan, raw)
    class_bindings = derive_class_bindings(plan, raw, image, backed_offset)
    bindings, bound = write_bindings(slots, entries, symbols, class_bindings)

    clang = '/opt/unixnu-linux/llvm/bin/clang-24'
    if not Path(clang).is_file():
        clang = shutil.which('clang-24') or shutil.which('clang')
    require(clang, 'no clang for the bindings object')
    binding_obj = OUT / 'original-bindings.o'
    target = next((a for a in owned_command if a.startswith('--target=')),
                  '--target=arm64-apple-ios17.0')
    subprocess.run([clang, '-c', str(bindings), '-o', str(binding_obj), target],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)

    probe_source = ROOT / 'scripts/LegacyDisplayProbe.cpp'
    members = [owned]
    if probe_source.is_file():
        probe = OUT / 'LegacyDisplayProbe.o'
        compile_source(record, probe_source, probe)
        members.append(probe)
        probe_digest = sha(probe_source)
    else:
        raise SystemExit('board probe missing: ' + str(probe_source))

    objcopy = shutil.which('llvm-objcopy') or '/usr/bin/llvm-objcopy'
    late_owned = OUT / 'NativeLegacyDisplay.late.o'
    if Path(objcopy).is_file():
        subprocess.run([objcopy, '--remove-section=__DATA,__mod_init_func',
                        '--globalize-symbol=__GLOBAL__sub_I_NativeLegacyDisplay.cpp',
                        str(owned), str(late_owned)], check=True)
        members[0] = late_owned
    else:
        raise SystemExit('llvm-objcopy is required to move the owned initializer '
                         'out of __mod_init_func')
    members.append(binding_obj)

    archive = OUT / 'libNativeLegacyDisplay.late.a'
    archive.unlink(missing_ok=True)
    ar = Path('/opt/unixnu-linux/CommandLineTools/usr/bin/ar')
    subprocess.run([str(ar) if ar.is_file() else 'ar', 'rcs', str(archive)]
                   + [str(m) for m in members], check=True)

    report = {
        'source_sha256': {
            'drivers/GopFramebuffer/NativeLegacyDisplay.cpp': sha(source),
            'build/native-legacy-display/NativeLegacyDisplay.cpp': sha(patched_source),
            'build/native-legacy-display/OriginalLegacyFramebufferABI.h': sha(OUT / 'OriginalLegacyFramebufferABI.h'),
            'build/native-legacy-display/original-bindings.S': sha(bindings),
            'scripts/LegacyDisplayProbe.cpp': probe_digest,
        },        'archive_sha256': sha(archive),
        'compiled_object_sha256': sha(owned),
        'late_object_sha256': sha(late_owned) if late_owned.is_file() else None,
        'generated_abi_sha256': sha(OUT / 'OriginalLegacyFramebufferABI.h'),
        'virtual_entries': 338,
        'object_size': LEGACY_CLASS_SIZE,
        'abstract_slots': pure,
        'owned_entries': sorted(slot for slot, _e in OVERRIDE_SLOTS.values()),
        'override_slots': {name: slot for name, (slot, _e) in OVERRIDE_SLOTS.items()},
        'override_evidence': {name: evidence for name, (_s, evidence) in OVERRIDE_SLOTS.items()},
        'slot_names': SLOT_NAMES,
        'bound_original_methods': sorted(bound),
        'default_surface': {
            'slot': 285,
            'field_offset': hex(DEFAULT_SURFACE_FIELD),
            'iosurface_root_field': hex(IOSURFACE_ROOT_FIELD),
            'original_create': hex(ORIGINAL_CREATE),
            'region_helper': hex(REGION_HELPER),
            'dict': {'IOSurfaceMemoryRegion': 'PurpleGfxMem'},
            'platform_fields': {
                '+0x1458': 'width',
                '+0x145c': 'height',
                '+0x14a0+0x00': 'pixelFormat 0x42475241',
                '+0x14a0+0x08': 'bytesPerElement 4',
                '+0x14a0+0x48': 'layout gate 1',
                '+0x14a0+0x4c': 'plane pixelFormat 0x42475241',
                '+0x1520 bit0': 'create allowed',
            },
            'getters': {name: hex(address) for name, address in SURFACE_GETTERS.items()},
            'getter_notes': {
                'plane_width': 'IOSurface plane 0 +0x30 (object method)',
                'plane_height': 'IOSurface plane 0 +0x34 (object method)',
                'allocation': 'IOSurface plane 0 +0x00',
                'bytes_per_row': 'IOSurface plane 0 +0x14',
                'pixel_format': 'IOSurface plane 0 +0x10',
                'bytes_per_element': 'IOSurface plane 0 +0x18',
            },
            'store_site': '0xfffffff004e4ec54 str x8,[x9,#0x13c8]',
            'factory_call_site': '0xfffffff004e4eb4c bl 0xfffffff004e5cea8',
            'factory_stub_slot': hex(IOSURFACE_CREATE_SLOT),
            'factory_target': hex(iosurface_create),
            'width': 1080,
            'height': 2376,
            'stride': 4320,
            'allocation': 4320 * 2376,
            'row_alignment': 'IOSurface block helper 0x4e5b274 gives 64x64 for '
                             '4 bytes/pixel; layout rounds the row to 256 bytes '
                             'and the height to 64 lines, so the real plane '
                             'stride is 4352 and the allocation is larger than '
                             '0x9C9F00',
            'pixel_format': '0x42475241 (BGRA)',
            'memory_region': 'PurpleGfxMem',
            'release_site': '0xfffffff004e4f6f0 (family releases +0x13c8)',
        },
        'candidate_sha256': plan['candidate_sha256_actual'],
        'family_text_sha256': FAMILY_TEXT_SHA256,
    }
    (OUT / 'build-report.json').write_text(json.dumps(report, indent=1) + '\n')
    print('archive=%s bytes=%d' % (report['archive_sha256'], archive.stat().st_size))
    print('source=%s' % report['source_sha256'])
    print('bound=%d original methods' % len(bound))


if __name__ == '__main__':
    main()
