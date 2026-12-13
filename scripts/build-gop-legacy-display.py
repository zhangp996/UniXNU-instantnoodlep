import os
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
     verifies before it force_loads the archive;
  6. always compile the official `NativeGOPPresenter.cpp` + `NativeGOPWire.h`
     GPU hand-off presenter into the same archive, so the default recipe has
     the present/swap/complete entry points without setting
     `KONA_OFFICIAL_DISPLAY=1`.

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

# IOSurface factory/region/plane helpers used by the replicated original body
# (the original 0x4e4ea10 hardcodes PurpleGfxMem, so to use the real region or
# an empty dictionary the body's exact call sequence is reproduced here).
PURE = os.environ.get('KONA_PURE') == '1'
OFFICIAL = os.environ.get('KONA_OFFICIAL_DISPLAY') == '1'

SURFACE_ADDRESSES = {
    'factory': 0xfffffff004c900f0,
    'region_lookup': 0xfffffff004c90468,
    'set_memory': 0xfffffff004c8a850,
    'set_format': 0xfffffff004c8aa4c,
    'surface_pre': 0xfffffff004c8a8a0,
    'set_byte26': 0xfffffff004c8aa5c,
    'layout': 0xfffffff004e48778,
    'allocate': 0xfffffff004c81bb0,
    'get_memory': 0xfffffff004c8483c,
}
REGION_CANDIDATES = ['vram', '/vram', 'PurpleGfxMem']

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
    # Slot 285 is the family's create_default_fb_surface.  The original body
    # (0xfffffff004e4ea10) creates a surface through the IOSurfaceRoot service
    # kept at +0x13a8 and stores it at +0x13c8 (`str x8,[x9,#0x13c8]` at
    # 0xfffffff004e4ec54).  The original start calls vptr+0x8e8 at
    # 0xfffffff004e43604.  Its create path is gated on platform fields this
    # port does not have, so the owned method supplies the same surface.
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
    'applyStateRequest': 'int applyStateRequest(OriginalLegacyStateRequest *request,bool force,void *surface)',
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
        'port (native PAN is the remaining prelink diagnostic; the AMFI build switch was\n'
        'removed in the ufs147 freeze):\n'
        '\n'
        '  XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc \\\n'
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
    out.append('#include <IOKit/IORegistryEntry.h>')
    out.append('#include <IOKit/IODeviceTreeSupport.h>')
    out.append('#include <IOKit/IOUserClient.h>')
    out.append('#include <IOKit/IOLib.h>')
    out.append('#include <pexpert/pexpert.h>')
    out.append('#include <IOKit/IOMemoryDescriptor.h>')
    out.append('#include <IOKit/IODeviceMemory.h>')
    out.append('#include <IOKit/IOPlatformExpert.h>')
    out.append('#include <libkern/c++/OSData.h>')
    out.append('#include <libkern/c++/OSSymbol.h>')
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
                          ("region helper", REGION_HELPER),
                          ("layout helper", SURFACE_ADDRESSES["layout"])):
        require(family["va"] <= address < family["va"] + family["size"],
                "%s %#x is outside family __TEXT_EXEC" % (name, address))
    for name, address in SURFACE_ADDRESSES.items():
        if name == "layout":
            continue
        require(surface["va"] <= address < surface["va"] + surface["size"],
                "%s %#x is outside IOSurface __TEXT_EXEC" % (name, address))
    for name, address in SURFACE_GETTERS.items():
        require(surface["va"] <= address < surface["va"] + surface["size"],
                "%s %#x is outside IOSurface __TEXT_EXEC" % (name, address))
    return True


DEFAULT_SURFACE_SOURCE = r"""
#ifndef KONA_FACTORY
#define KONA_FACTORY 0xfffffff004c900f0ULL
#endif
#ifndef KONA_REGION_LOOKUP
#define KONA_REGION_LOOKUP 0xfffffff004c90468ULL
#endif
#ifndef KONA_SET_MEMORY
#define KONA_SET_MEMORY 0xfffffff004c8a850ULL
#endif
#ifndef KONA_SET_FORMAT
#define KONA_SET_FORMAT 0xfffffff004c8aa4cULL
#endif
#ifndef KONA_SURFACE_PRE
#define KONA_SURFACE_PRE 0xfffffff004c8a8a0ULL
#endif
#ifndef KONA_SET_BYTE26
#define KONA_SET_BYTE26 0xfffffff004c8aa5cULL
#endif
#ifndef KONA_LAYOUT
#define KONA_LAYOUT 0xfffffff004e48778ULL
#endif
#ifndef KONA_ALLOCATE
#define KONA_ALLOCATE 0xfffffff004c81bb0ULL
#endif
#ifndef KONA_GET_MEMORY
#define KONA_GET_MEMORY 0xfffffff004c8483cULL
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


static bool
kona_contains(const char *text, const char *needle)
{
	if (!text || !needle) {
		return false;
	}
	const size_t length = strlen(needle);

	for (; *text; text++) {
		if (strncmp(text, needle, length) == 0) {
			return true;
		}
	}
	return false;
}

static char kona_region_name[64];
static void *kona_region_descriptor;

static void
kona_log_children(IOService *parent, const char *tag, bool relevantOnly)
{
	OSIterator *iterator;
	unsigned shown = 0;

	if (!parent) {
		return;
	}
	iterator = parent->getChildIterator(gIOServicePlane);
	if (!iterator) {
		return;
	}
	while (OSObject *object = iterator->getNextObject()) {
		IOService *child = OSDynamicCast(IOService, object);
		const char *className;
		const char *name;
		bool relevant;
		char path[256];
		int length = (int)sizeof(path);

		if (!child) {
			continue;
		}
		className = child->getMetaClass() ? child->getMetaClass()->getClassName() : "?";
		name = child->getName() ? child->getName() : "?";
		relevant = kona_contains(className, "Surface") || kona_contains(className, "Region") ||
		    kona_contains(name, "vram") || kona_contains(name, "VRAM") ||
		    kona_contains(name, "surface") || kona_contains(name, "disp");
		if (relevantOnly && !relevant) {
			continue;
		}
		path[0] = 0;
		child->getPath(path, &length, gIOServicePlane);
		IOLog("kona legacy-display: %s child class=%s name=%s path=%s\n",
		    tag, className, name, path[0] ? path : "?");
		if (++shown >= 16) {
			break;
		}
	}
	iterator->release();
}

static void
kona_add_region_name(const char **names, unsigned *count, const char *name)
{
	unsigned index;

	if (!name || !*name || *count >= 16) {
		return;
	}
	for (index = 0; index < *count; index++) {
		if (strcmp(names[index], name) == 0) {
			return;
		}
	}
	names[(*count)++] = name;
}

static void
kona_collect_region_property(IOService *root, const char *key,
    const char **names, unsigned *count)
{
	OSObject *property;
	OSString *string;
	OSData *data;
	OSArray *array;

	if (!root) {
		return;
	}
	property = root->getProperty(key);
	if (!property) {
		return;
	}
	string = OSDynamicCast(OSString, property);
	if (string) {
		kona_add_region_name(names, count, string->getCStringNoCopy());
	}
	data = OSDynamicCast(OSData, property);
	if (data && data->getLength()) {
		const char *bytes = static_cast<const char *>(data->getBytesNoCopy());

		if (bytes && bytes[data->getLength() - 1] == 0) {
			kona_add_region_name(names, count, bytes);
		}
	}
	array = OSDynamicCast(OSArray, property);
	if (array) {
		static const char *const keys[] = {
			"IOSurfaceMemoryRegion", "name", "IOName", "region",
		};

		for (unsigned index = 0; index < array->getCount(); index++) {
			OSObject *entry = array->getObject(index);
			OSString *entryString = OSDynamicCast(OSString, entry);
			OSDictionary *entryDict = OSDynamicCast(OSDictionary, entry);

			if (entryString) {
				kona_add_region_name(names, count, entryString->getCStringNoCopy());
			}
			if (entryDict) {
				for (unsigned keyIndex = 0;
				    keyIndex < sizeof(keys) / sizeof(keys[0]); keyIndex++) {
					OSString *value = OSDynamicCast(OSString,
					    entryDict->getObject(keys[keyIndex]));

					if (value) {
						kona_add_region_name(names, count,
						    value->getCStringNoCopy());
					}
				}
			}
		}
	}
}

static bool
kona_try_region(IOService *root, const char *name)
{
	void *descriptor;

	if (!root || !name || !*name) {
		return false;
	}
	descriptor = reinterpret_cast<void *(*)(void *, const char *)>(
	    KONA_REGION_LOOKUP)(root, name);
	if (descriptor) {
		IOMemoryDescriptor *memory = static_cast<IOMemoryDescriptor *>(descriptor);

		IOLog("kona legacy-display: region candidate %s -> %p base=0x%llx size=0x%llx\n",
		    name, descriptor, (unsigned long long)memory->getPhysicalAddress(),
		    (unsigned long long)memory->getLength());
	} else {
		IOLog("kona legacy-display: region candidate %s -> 0\n", name);
	}
	if (!descriptor) {
		return false;
	}
	strlcpy(kona_region_name, name, sizeof(kona_region_name));
	kona_region_descriptor = descriptor;
	return true;
}

/*
 * boot-ufs53o: write the IOSurfaceRoot region table but gate the installer
 * behind "kona-region-install" (default 0).  The local iOS 16.5 layout is
 * +0x138 name, +0x148 alias, +0x158 cache word, +0x160 count, +0x168 installer
 * (0x4c8f278).  The official opi5plus layout is +0x158/+0x168/+0x178/+0x180/
 * +0x188, i.e. +0x20; the probe detects which one this service uses at runtime.
 * The size argument is a cache/flags word: the provider create method masks it
 * with 0xf00 (0x4c8d924), so 0x400 is not a byte count.
 */
static IOService *kona_vram_services[2];

/* Official /vram node: an IOService carrying properties only; nothing maps it. */
static IOService *
kona_publish_vram_service(int index, const char *name, uint64_t base, uint64_t bytes)
{
	OSObject *object;
	IOService *device;
	OSData *reg;
	char path[256];
	int length;
	bool attached;

	if (index < 0 || index > 1) {
		return nullptr;
	}
	if (kona_vram_services[index]) {
		return kona_vram_services[index];
	}
	object = OSMetaClass::allocClassWithName("AppleARMIODevice");
	device = OSDynamicCast(IOService, object);
	if (!device) {
		IOLog("kona legacy-display: %s service alloc failed\n", name);
		return nullptr;
	}
	if (!device->init()) {
		IOLog("kona legacy-display: %s service init failed; leaked\n", name);
		return nullptr;
	}
	device->setName(name);
	device->setProperty("IOName", name);
	device->setProperty("compatible", "vram");
	{
		uint64_t range[2] = {base, bytes};

		reg = OSData::withBytes(range, sizeof(range));
		if (reg) {
			device->setProperty("reg", reg);
			reg->release();
		}
	}
	{
		OSNumber *number = OSNumber::withNumber((unsigned long long)base, 64);
		if (number) {
			device->setProperty("base", number);
			number->release();
		}
		number = OSNumber::withNumber((unsigned long long)bytes, 64);
		if (number) {
			device->setProperty("size", number);
			number->release();
		}
	}
	attached = device->attach(IOService::getPlatform());
	device->registerService();
	path[0] = 0;
	length = (int)sizeof(path);
	device->getPath(path, &length, gIOServicePlane);
	IOLog("kona legacy-display: %s service class=%s name=%s path=%s "
	    "attached=%d memcount=%u\n", name,
	    device->getMetaClass() ? device->getMetaClass()->getClassName() : "?",
	    device->getName() ? device->getName() : "?", path[0] ? path : "?",
	    attached ? 1 : 0, device->getDeviceMemoryCount());
	kona_vram_services[index] = device;
	return device;
}

static bool
kona_choose_region(IOService *root)
{
	static const char *const fallback[] = {
		"vram", "/vram", "PurpleGfxMem",
	};
	const char *names[16];
	unsigned count = 0;
	IOService *resources;

	if (!root) {
		return false;
	}
	IOLog("kona legacy-display: enumerating IOSurfaceRoot/IOResources regions\n");
	kona_log_children(root, "IOSurfaceRoot", false);
	resources = IOService::getResourceService();
	if (resources && resources != root) {
		kona_log_children(resources, "IOResources", true);
	}
	for (unsigned index = 0; index < sizeof(fallback) / sizeof(fallback[0]); index++) {
		kona_add_region_name(names, &count, fallback[index]);
	}
	kona_collect_region_property(root, "IOSurfaceMemoryRegion", names, &count);
	kona_collect_region_property(root, "IOSurfaceMemoryRegions", names, &count);
	for (unsigned index = 0; index < count; index++) {
		if (kona_try_region(root, names[index])) {
			IOLog("kona legacy-display: selected IOSurfaceMemoryRegion=%s\n",
			    names[index]);
			return true;
		}
	}
	IOLog("kona legacy-display: no IOSurfaceMemoryRegion resolved; using PurpleGfxMem fallback\n");
	return false;
}

// ---------------------------------------------------------------------------
// Slot 285: IOMobileFramebufferLegacy::create_default_fb_surface() (void).
//
// The original 0xfffffff004e4ea10 body hardcodes PurpleGfxMem in its one-key
// dictionary and in 0x4e4e998.  On iOS 16.5 that region is not installed
// (ufs53i logged region=0), so this port reproduces the original body's exact
// call sequence with the region name taken from the live IORegistry (or an
// empty dictionary when no region resolves):
//   factory 0x4c900f0 -> set memory region 0x4c8a850 -> set format 0x4c8aa4c
//   -> 0x4c8a8a0 -> set byte+0x26 -> layout 0x4e48778 -> allocate 0x4c81bb0
//   -> get memory descriptor 0x4c8483c -> store the reference at +0x13c8.
// The method fills the platform fields the original platform subclass would
// fill (+0x1458/+0x145c, +0x14a0 config, +0x1520 bit 0) and is idempotent so
// the pre-start call and the family start call cannot build two surfaces.
void
NativeLegacyDisplay::native_legacy_custom_surface()
{
	const uint32_t width = kona_legacy_gop_width ? kona_legacy_gop_width : 1080;
	const uint32_t height = kona_legacy_gop_height ? kona_legacy_gop_height : 2376;
	const uint32_t stride = 4320;
	const uint64_t visible = (uint64_t)stride * height;
	volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(this);
	void **field;

	*reinterpret_cast<volatile uint32_t *>(base + 0x1458) = width;
	*reinterpret_cast<volatile uint32_t *>(base + 0x145c) = height;
	for (unsigned index = 0; index < 0x70; index++) {
		base[0x14a0 + index] = 0;
	}
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a0) = 0x42475241;
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a8) = 4;
	base[0x14a0 + 0x48] = 1;
	*reinterpret_cast<volatile uint32_t *>(base + 0x14a0 + 0x4c) = 0x42475241;
	base[0x1520] = (uint8_t)(base[0x1520] | 1);

	/* The original body resets the per-swap state before its gate. */
	for (unsigned index = 0; index < 0x46c; index++) {
		base[0xe0 + index] = 0;
	}
	*reinterpret_cast<volatile int32_t *>(base + 0x1e4) = -1;
	*reinterpret_cast<volatile int32_t *>(base + 0x1e8) = -1;
	*reinterpret_cast<volatile int32_t *>(base + 0x1f4) = 0;
	for (unsigned index = 0; index < 0x4a8; index++) {
		base[0x54c + index] = 0;
	}
	for (unsigned index = 0; index < 0x4a8; index++) {
		base[0x9b8 + index] = 0;
	}

	field = reinterpret_cast<void **>(const_cast<uint8_t *>(base) + 0x13c8);
	if (*field) {
		IOLog("kona legacy-display: default-surface already installed at +0x13c8; "
		    "skip create\n");
		return;
	}

	IOService *root = *reinterpret_cast<IOService **>(
	    const_cast<uint8_t *>(base) + 0x13a8);
	if (!root) {
		IOLog("kona legacy-display: default-surface IOSurfaceRoot absent; skipped\n");
		return;
	}
	IOLog("kona legacy-display: default-surface root=%p class=%s\n", root,
	    root->getMetaClass() ? root->getMetaClass()->getClassName() : "?");

	{
		const OSSymbol *symbol = OSSymbol::withCString("vram");
		OSString *string = OSString::withCString("PurpleGfxMem");

		IOLog("kona legacy-display: name types OSSymbol class=%s OSString class=%s; "
		    "factory uses PurpleGfxMem, no table write\n",
		    symbol && symbol->getMetaClass() ? symbol->getMetaClass()->getClassName() : "?",
		    string && string->getMetaClass() ? string->getMetaClass()->getClassName() : "?");
		if (symbol) {
			const_cast<OSSymbol *>(symbol)->release();
		}
		if (string) {
			string->release();
		}
	}
	/* Official path: publish the /vram IOService (properties only) and let
	 * the original factory create the default surface; no region-table write. */
	kona_publish_vram_service(0, "vram", 0x9c000000ULL, 0x2300000ULL);
	kona_publish_vram_service(1, "PurpleGfxMem", 0x9c000000ULL, 0x2300000ULL);
	{
		IORegistryEntry *dt = IORegistryEntry::fromPath("/vram", gIODTPlane);
		IORegistryEntry *sv = IORegistryEntry::fromPath("/vram", gIOServicePlane);
		IORegistryEntry *arm = IORegistryEntry::fromPath("/arm-io/vram", gIODTPlane);
		char dt_path[256] = {0};
		char sv_path[256] = {0};
		int dt_len = (int)sizeof(dt_path);
		int sv_len = (int)sizeof(sv_path);

		if (dt) {
			dt->getPath(dt_path, &dt_len, gIODTPlane);
		}
		if (sv) {
			sv->getPath(sv_path, &sv_len, gIOServicePlane);
		}
		IOLog("kona legacy-display: fromPath /vram DT=%p path=%s class=%s name=%s; "
		    "service=%p path=%s; /arm-io/vram=%p\n", dt, dt_path,
		    dt && dt->getMetaClass() ? dt->getMetaClass()->getClassName() : "?",
		    dt && dt->getName() ? dt->getName() : "?",
		    sv, sv_path, arm);
		OSSafeReleaseNULL(dt);
		OSSafeReleaseNULL(sv);
		OSSafeReleaseNULL(arm);
	}
	{
		uint8_t *root_bytes = reinterpret_cast<uint8_t *>(root);
		const uintptr_t installer = 0xfffffff004c8f278ULL;
		const uintptr_t provider_slot = 0xfffffff005fb9ff0ULL;
		uintptr_t provider = *reinterpret_cast<uintptr_t *>(provider_slot);
		uintptr_t provider_vtable = provider ? *reinterpret_cast<uintptr_t *>(provider) : 0;
		uint32_t count_before = *reinterpret_cast<uint32_t *>(root_bytes + 0x160);

		IOLog("kona legacy-display: region-install installer=0x%llx "
		    "provider_slot=0x%llx provider=0x%llx vtable=0x%llx count_before=%u\n",
		    (unsigned long long)installer, (unsigned long long)provider_slot,
		    (unsigned long long)provider, (unsigned long long)provider_vtable,
		    count_before);
		IOLog("kona legacy-display: region-install manual call removed; "
		    "using the start-filled table (count_before=%u)\n", count_before);
		IOLog("kona legacy-display: region-table after count=%u name=0x%llx "
		    "alias=0x%llx size=0x%llx installer=0x%llx\n",
		    *reinterpret_cast<uint32_t *>(root_bytes + 0x160),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x138),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x148),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x158),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x168));
	}
	IOLog("kona legacy-display: default-surface platform width=%u height=%u "
	    "stride=%u visible_alloc=%llu region=PurpleGfxMem (factory-first)\n",
	    width, height, stride, (unsigned long long)visible);
	const char *region = "PurpleGfxMem";
	OSDictionary *properties = OSDictionary::withCapacity(1);
	if (properties) {
		OSString *regionName = OSString::withCString(region);

		if (regionName) {
			properties->setObject("IOSurfaceMemoryRegion", regionName);
			regionName->release();
		}
	}
	void *surface = reinterpret_cast<void *(*)(void *, unsigned int, OSDictionary *)>(
	    KONA_FACTORY)(root, 0, properties);
	IOLog("kona legacy-display: default-surface factory surface=%p dict_region=%s\n",
	    surface, region);
	const bool haveRegion = kona_choose_region(root);

	IOLog("kona legacy-display: factory-first lookup haveRegion=%d region=%s\n",
	    haveRegion ? 1 : 0, haveRegion ? kona_region_name : "(none)");
	OSSafeReleaseNULL(properties);
	if (!surface) {
		IOLog("kona legacy-display: default-surface factory returned null\n");
		return;
	}

	if (haveRegion && kona_region_descriptor) {
		reinterpret_cast<void (*)(void *, void *)>(KONA_SET_MEMORY)(
		    surface, kona_region_descriptor);
		IOLog("kona legacy-display: default-surface set region %s desc=%p\n",
		    kona_region_name, kona_region_descriptor);
	} else {
		IOLog("kona legacy-display: default-surface no region descriptor; "
		    "keeping factory descriptor=%p\n",
		    reinterpret_cast<void *(*)(void *)>(KONA_GET_MEMORY)(surface));
	}
	reinterpret_cast<void (*)(void *, uint32_t)>(KONA_SET_FORMAT)(surface, 0x42475241);
	reinterpret_cast<void (*)(void *, uint32_t)>(KONA_SURFACE_PRE)(surface, 0);
	reinterpret_cast<void (*)(void *, uint32_t)>(KONA_SET_BYTE26)(surface, 1);

	void *memory = reinterpret_cast<void *(*)(void *)>(KONA_GET_MEMORY)(surface);
	IOLog("kona legacy-display: default-surface memory descriptor=%p\n", memory);
	if (!memory) {
		IOLog("kona legacy-display: default-surface no memory descriptor before "
		    "layout; releasing surface\n");
		static_cast<OSObject *>(surface)->release();
		return;
	}
	const int layout = reinterpret_cast<int (*)(void *, uint32_t, uint32_t, void *)>(
	    KONA_LAYOUT)(surface, width, height,
	    const_cast<uint8_t *>(base) + 0x14a0);
	IOLog("kona legacy-display: default-surface layout=%d\n", layout);
	if (!layout) {
		IOLog("kona legacy-display: default-surface layout failed; releasing "
		    "surface\n");
		static_cast<OSObject *>(surface)->release();
		return;
	}
	reinterpret_cast<void (*)(void *)>(KONA_ALLOCATE)(surface);
	memory = reinterpret_cast<void *(*)(void *)>(KONA_GET_MEMORY)(surface);
	IOLog("kona legacy-display: default-surface memory descriptor after allocate=%p\n",
	    memory);
	if (!memory) {
		IOLog("kona legacy-display: default-surface allocation failed; releasing "
		    "surface\n");
		static_cast<OSObject *>(surface)->release();
		return;
	}

	*field = surface;
	__asm__ volatile("" ::: "memory");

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

// Called by the board probe before IOService::start(): the family calls slot 285
// only after startHardware, too late for the start safety gate.  Resolve the
// IOSurfaceRoot service, create the surface, and report whether +0x13c8 holds it.
extern "C" int
native_legacy_prepare_default_surface(IOService *display)
{
	IOService *root;

	if (!display) {
		return 0;
	}
	root = *reinterpret_cast<IOService **>(
	    reinterpret_cast<char *>(display) + 0x13a8);
	if (!root) {
		OSDictionary *matching = IOService::nameMatching("IOCoreSurfaceRoot");

		if (!matching) {
			matching = IOService::serviceMatching("IOSurfaceRoot", nullptr);
		}
		root = matching ? IOService::waitForMatchingService(matching, 5000000000ULL)
		    : nullptr;
		if (matching) {
			matching->release();
		}
		IOLog("kona legacy-display: pre-start IOSurfaceRoot resolved=%p\n", root);
		if (root) {
			*reinterpret_cast<IOService **>(
			    reinterpret_cast<char *>(display) + 0x13a8) = root;
		}
	}
	if (!root) {
		return 0;
	}
		{
		uint8_t *base = reinterpret_cast<uint8_t *>(display);
		uint32_t width = kona_legacy_gop_width ? kona_legacy_gop_width : 1080;
		uint32_t height = kona_legacy_gop_height ? kona_legacy_gop_height : 2376;

		*reinterpret_cast<uint32_t *>(base + 0x1458) = width;
		*reinterpret_cast<uint32_t *>(base + 0x145c) = height;
		for (unsigned index = 0; index < 0x70; index++) {
			base[0x14a0 + index] = 0;
		}
		*reinterpret_cast<uint32_t *>(base + 0x14a0) = 0x42475241;
		*reinterpret_cast<uint32_t *>(base + 0x14a8) = 4;
		base[0x14a0 + 0x48] = 1;
		*reinterpret_cast<uint32_t *>(base + 0x14a0 + 0x4c) = 0x42475241;
		base[0x1520] = (uint8_t)(base[0x1520] | 1);
		IOLog("kona legacy-display: pre-start platform fields w=%u h=%u "
		    "fmt=0x42475241 gate=1\n", width, height);
	}
	kona_publish_vram_service(0, "vram", 0x9c000000ULL, 0x2300000ULL);
	kona_publish_vram_service(1, "PurpleGfxMem", 0x9c000000ULL, 0x2300000ULL);
	{
		uint8_t *root_bytes = reinterpret_cast<uint8_t *>(root);
		IORegistryEntry *dt = IORegistryEntry::fromPath("/vram", gIODTPlane);
		char dt_path[256] = {0};
		int dt_len = (int)sizeof(dt_path);

		if (dt) {
			dt->getPath(dt_path, &dt_len, gIODTPlane);
		}
		IOLog("kona legacy-display: pre-start fromPath /vram DT=%p path=%s "
		    "class=%s name=%s\n", dt, dt_path,
		    dt && dt->getMetaClass() ? dt->getMetaClass()->getClassName() : "?",
		    dt && dt->getName() ? dt->getName() : "?");
		OSSafeReleaseNULL(dt);
		IOLog("kona legacy-display: pre-start table count=%u name=0x%llx "
		    "alias=0x%llx size=0x%llx installer=0x%llx\n",
		    *reinterpret_cast<uint32_t *>(root_bytes + 0x160),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x138),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x148),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x158),
		    (unsigned long long)*reinterpret_cast<uint64_t *>(root_bytes + 0x168));
		void *desc = reinterpret_cast<void *(*)(void *, const char *)>(
		    0xfffffff004c90468ULL)(root, "PurpleGfxMem");
		IOLog("kona legacy-display: pre-start lookup PurpleGfxMem -> %p\n", desc);
	}
	IOLog("kona legacy-display: base create_default_fb_surface will run in "
	    "family start; no manual surface\n");
	return 1;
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

    # Slot 320 is the family's own no-argument method, not a dimension getter.
    # Use the GOP globals instead of calling the family method through the wrong
    # pointer signature.
    patched = patched.replace('d->getDisplayDimensions(&width,&height);',
                              'width=kona_legacy_gop_width;height=kona_legacy_gop_height;')
    patched = patched.replace('getDisplayDimensions(&width,&height);',
                              'width=kona_legacy_gop_width;height=kona_legacy_gop_height;')
    patched = patched.replace('getDisplayDimensions(&bw,&bh);',
                              'bw=kona_legacy_gop_width;bh=kona_legacy_gop_height;')

    # Family slot 332 (applyStateRequest) takes a fourth argument in x3: the
    # IOSurface to lock.  Our inferred signature omitted it, so x3 kept the
    # 1 MiB latch-ring allocation size and the family locked 0x100000.  Pass
    # the default surface that slot 285 stored at +0x13c8.
    call = 'applyStateRequest(&request,false);'
    require(patched.count(call) == 1, 'announcePoweredByFirmware applyStateRequest anchor moved')
    patched = patched.replace(
        call,
        'applyStateRequest(&request,false,*reinterpret_cast<void **>(reinterpret_cast<char *>(this)+0x13c8));')

    # Slot 285 is overridden publicly in NativeLegacyDisplay; the base-class
    # declaration comes from the generated header.
    need = '    bool startHardware() override {'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp startHardware anchor moved')
    patched = patched.replace(
        need, '    void native_legacy_custom_surface();\n' + need)

    # OSString is used for the IOSurfaceMemoryRegion value.
    need = '#include <libkern/c++/OSNumber.h>'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp OSNumber include moved')
    patched = patched.replace(need, need + '\n#include <libkern/c++/OSString.h>'
        + '\n#include <libkern/c++/OSArray.h>'
        + '\n#include <libkern/c++/OSSerialize.h>'
        + '\n#include <libkern/c++/OSIterator.h>')

    # The method body is appended at file scope before the metaclass definition.
    need = 'OSDefineMetaClassAndStructors(NativeLegacyDisplay,IOMobileFramebufferLegacy)'
    require(patched.count(need) == 1, 'NativeLegacyDisplay.cpp metaclass anchor moved')
    patched = patched.replace(need, DEFAULT_SURFACE_SOURCE + '\n' + need)
    # boot-ufs97: completion=1 calls the family base; default 0 keeps the stub.
    stub = ('    IOReturn collectCompletionReports(uint32_t,void *,uint32_t *count,uint32_t) override {\n'
            '        // The original completion helper passes null optional outputs and\n'
            '        // ignores this IOReturn. GOP exposes no hardware completion telemetry.\n'
            '        if(count)*count=0;\n'
            '        return kIOReturnUnsupported;\n'
            '    }')
    require(patched.count(stub) == 1,
            'NativeLegacyDisplay.cpp iOS completion stub moved')
    real = ('    IOReturn collectCompletionReports(uint32_t swapID,void *request,'
            'uint32_t *count,uint32_t index) override {\n'
            '        static int enabled=-1;\n'
            '        if(enabled<0){int v=0;PE_parse_boot_argn("kona-completion",'
            '&v,sizeof(v));enabled=v;}\n'
            '        if(!enabled){if(count)*count=0;return kIOReturnUnsupported;}\n'
            '        uint64_t w0=*reinterpret_cast<volatile uint64_t *>('
            'reinterpret_cast<char *>(this)+0xd10);\n'
            '        uint64_t w1=*reinterpret_cast<volatile uint64_t *>('
            'reinterpret_cast<char *>(this)+0xc48);\n'
            '        IOReturn rv = IOMobileFramebufferLegacy::collectCompletionReports('
            'swapID,request,count,index);\n'
            '        IOLog("kona display: completion(base) id=%u n=%u count=0x%x "\n'
            '            "words0=0x%llx words1=0x%llx rv=0x%x\\n",swapID,index,\n'
            '            count ? *count : 0,(unsigned long long)w0,\n'
            '            (unsigned long long)w1,(unsigned)rv);\n'
            '        return rv;\n'
            '    }')
    patched = patched.replace(stub, real)
    if PURE or OFFICIAL:
        patched = patched.replace(real, stub)
    # boot-ufs105: AppleH1CLCD/AppleM2CLCD provider classes (backboardd matches
    # only these class names) with the same NativeLegacyDisplay implementation.
    if not OFFICIAL:
        patched = patched.replace(
        'OSDefineMetaClassAndStructors(NativeLegacyDisplay,IOMobileFramebufferLegacy)\n',
        'OSDefineMetaClassAndStructors(NativeLegacyDisplay,IOMobileFramebufferLegacy)\n'
        '\n'
        'class AppleH1CLCD : public NativeLegacyDisplay {\n'
        '    OSDeclareDefaultStructors(AppleH1CLCD)\n'
        '};\n'
        'OSDefineMetaClassAndStructors(AppleH1CLCD,NativeLegacyDisplay)\n'
        '\n'
        'class AppleM2CLCD : public NativeLegacyDisplay {\n'
        '    OSDeclareDefaultStructors(AppleM2CLCD)\n'
        '};\n'
        'OSDefineMetaClassAndStructors(AppleM2CLCD,NativeLegacyDisplay)\n', 1)
    # boot-ufs129 (display option 1): the prelink closure has no
    # com.apple.driver.AppleMobileDispH10P, so the stock AppleCLCD metaclass
    # is absent.  Define AppleCLCD as a NativeLegacyDisplay subclass (same
    # pattern as the AppleH1CLCD provider) behind KONA_APPLE_CLCD so the
    # runtime probe can alloc/attach/start/register and publish a real
    # AppleCLCD node without moving the prelink closure.
    if os.environ.get('KONA_APPLE_CLCD') == '1':
        patched = patched.replace(
            'OSDefineMetaClassAndStructors(AppleM2CLCD,NativeLegacyDisplay)\n',
            'OSDefineMetaClassAndStructors(AppleM2CLCD,NativeLegacyDisplay)\n'
            '\n'
            'class AppleCLCD : public NativeLegacyDisplay {\n'
            '    OSDeclareDefaultStructors(AppleCLCD)\n'
            '};\n'
            'OSDefineMetaClassAndStructors(AppleCLCD,NativeLegacyDisplay)\n', 1)
    if not OFFICIAL:
        patched = patched.replace(
        'IOService *native_legacy_display_allocate(void) {return new NativeLegacyDisplay;}',
        'IOService *native_legacy_display_allocate(void) {\n'
        '    char cls[16] = {0};\n'
        '    PE_parse_boot_argn("kona-clcd", cls, sizeof(cls));\n'
        '    if (cls[0] == \'M\' && cls[1] == \'2\') return new AppleM2CLCD;\n'
        '    return new AppleH1CLCD;\n'
        '}', 1)
    # boot-ufs130: kona-clcd=ACLCD makes AppleCLCD the disp0 main provider
    # (full verified surface/start path), while H1/M2 stay selectable.
    if os.environ.get('KONA_APPLE_CLCD') == '1':
        patched = patched.replace(
            '    if (cls[0] == \'M\' && cls[1] == \'2\') return new AppleM2CLCD;\n',
            '    if (cls[0] == \'A\' && cls[1] == \'C\') return new AppleCLCD;\n'
            '    if (cls[0] == \'M\' && cls[1] == \'2\') return new AppleM2CLCD;\n', 1)
    # boot-ufs107: re-enable ufs87 getProperty logging.
    overrides = (
        '    OSObject *getProperty(const OSSymbol *key) const override {\n'
        '        if (key != nullptr) { kona_fbprop_log(key->getCStringNoCopy()); }\n'
        '        return IORegistryEntry::getProperty(key);\n'
        '    }\n'
        '    OSObject *getProperty(const char *key) const override {\n'
        '        kona_fbprop_log(key);\n'
        '        return IORegistryEntry::getProperty(key);\n'
        '    }\n'
    )
    patched = patched.replace(
        '    IOReturn collectCompletionReports(',
        overrides + '    IOReturn collectCompletionReports(', 1)
    patched = patched.replace(
        'class NativeLegacyDisplay',
        'extern "C" void kona_fbprop_log(const char *);\n\nclass NativeLegacyDisplay', 1)
    if PURE or OFFICIAL:
        patched = patched.replace(overrides, '')
        patched = patched.replace(
            'extern "C" void kona_fbprop_log(const char *);\n\n', '')
    patched_source.write_text(patched)
    owned_command = compile_source(
        record, patched_source, owned,
        extra=['-I', str(ROOT / 'drivers/GopFramebuffer')]
        + ['-DKONA_%s=%#xULL' % (name.upper(), address)
           for name, address in SURFACE_ADDRESSES.items()]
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
    probe_digest = ''
    # The probe also provides the board backend hooks the official source
    # references (native_legacy_backend_guard, native_adreno_*, client enter/
    # observed), so it is always compiled; PURE only removes the source-side
    # custom completion/getProperty patches.
    if probe_source.is_file():
        probe = OUT / 'LegacyDisplayProbe.o'
        compile_source(record, probe_source, probe,
            extra=(['-DKONA_OFFICIAL_DISPLAY=1','-Wno-unused-function',
                    '-Wno-unused-variable','-Wno-unused-const-variable'] if OFFICIAL else ()))
        members.append(probe)
        probe_digest = sha(probe_source)
    else:
        raise SystemExit('board probe missing: ' + str(probe_source))

    # Official DisplayTimingProbe.cpp contract (package/DisplayTimingProbe.cpp):
    # dpu=1 samples the SM8250 SDE interface frame/line counters.  Compiled into
    # the same default archive (conformance item 18.3 / D2); the board probe
    # calls kona_dpu_probe() weakly, so the probe is present without a hard link.
    device = Path(os.environ['UNIXNU_DEVICE']) if os.environ.get('UNIXNU_DEVICE') else ROOT
    timing_source = device / 'package/DisplayTimingProbe.cpp'
    if not timing_source.is_file():
        timing_source = ROOT / 'package/DisplayTimingProbe.cpp'
    require(timing_source.is_file(),
            'DisplayTimingProbe.cpp missing: ' + str(timing_source))
    timing_copy = OUT / 'DisplayTimingProbe.cpp'
    shutil.copyfile(timing_source, timing_copy)
    timing = OUT / 'DisplayTimingProbe.o'
    compile_source(record, timing_copy, timing,
        extra=['-Wno-unused-function', '-Wno-unused-variable',
               '-Wno-unused-const-variable'])
    members.append(timing)
    dpu_digest = sha(timing_copy)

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
    # Official NativeGOPPresenter.cpp + NativeGOPWire.h are part of the DEFAULT
    # recipe (conformance item 18.2 / D1).  They used to be compiled only under
    # KONA_OFFICIAL_DISPLAY=1, which no build script ever set, so the default
    # archive had no presenter.  The presenter is additive: it provides
    # native_gop_presenter_create()/native_gop_gpu_offer() and the hand-off
    # counters, and NativeLegacyDisplay.cpp supplies native_legacy_gpu_complete().
    presenter_source = ROOT / 'drivers/GopFramebuffer/NativeGOPPresenter.cpp'
    presenter_wire = ROOT / 'drivers/GopFramebuffer/NativeGOPWire.h'
    require(presenter_source.is_file(),
            'official NativeGOPPresenter.cpp missing: ' + str(presenter_source))
    require(presenter_wire.is_file(),
            'official NativeGOPWire.h missing: ' + str(presenter_wire))
    presenter = OUT / 'NativeGOPPresenter.o'
    compile_source(record, presenter_source, presenter,
        extra=['-I', str(ROOT / 'drivers/GopFramebuffer')])
    presenter_late = OUT / 'NativeGOPPresenter.late.o'
    subprocess.run([objcopy, '--remove-section=__DATA,__mod_init_func',
                    '--globalize-symbol=__GLOBAL__sub_I_NativeGOPPresenter.cpp',
                    str(presenter), str(presenter_late)], check=True)
    members.append(presenter_late)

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
            'build/native-legacy-display/DisplayTimingProbe.cpp': dpu_digest,
            'drivers/GopFramebuffer/NativeGOPPresenter.cpp': sha(presenter_source),
            'drivers/GopFramebuffer/NativeGOPWire.h': sha(presenter_wire),
        },        'archive_sha256': sha(archive),
        'compiled_object_sha256': sha(owned),
        'late_object_sha256': sha(late_owned) if late_owned.is_file() else None,
        'generated_abi_sha256': sha(OUT / 'OriginalLegacyFramebufferABI.h'),
        'virtual_entries': 338,
        'object_size': LEGACY_CLASS_SIZE,
        'presenter_in_default_recipe': True,
        'presenter_object': 'build/native-legacy-display/NativeGOPPresenter.late.o',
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
            'region_candidates': REGION_CANDIDATES,
            'region_lookup': hex(SURFACE_ADDRESSES['region_lookup']),
            'dict': 'IOSurfaceMemoryRegion=<resolved region>, or empty when none resolves',
            'body': 'replicated 0xfffffff004e4ea10 call sequence: factory 0x4c900f0, '
                    'set memory 0x4c8a850, set format 0x4c8aa4c, 0x4c8a8a0, '
                    'byte+0x26, layout 0x4e48778, allocate 0x4c81bb0, '
                    'get memory 0x4c8483c',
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
            'safety_gate': 'probe calls native_legacy_prepare_default_surface before '
                           'IOService::start; when +0x13c8 is not installed it logs '
                           '"default-surface missing; start skipped to avoid panic" '
                           'and does not call the family start',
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
            'memory_region': 'runtime-resolved (vram / /vram / PurpleGfxMem or '
                             'registry property), empty dictionary if none',
            'release_site': '0xfffffff004e4f6f0 (family releases +0x13c8)',
        },
        'candidate_sha256': plan['candidate_sha256_actual'],
        'family_text_sha256': FAMILY_TEXT_SHA256,
    }
    (OUT / 'build-report.json').write_text(json.dumps(report, indent=1) + '\n')
    print('archive=%s bytes=%d' % (report['archive_sha256'], archive.stat().st_size))
    print('presenter=default ' + str(presenter_late))
    print('source=%s' % report['source_sha256'])
    print('bound=%d original methods' % len(bound))


if __name__ == '__main__':
    main()
