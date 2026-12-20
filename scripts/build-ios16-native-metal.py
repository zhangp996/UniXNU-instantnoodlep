#!/usr/bin/env python3
"""Build our own A650 / iOS 16.7.16 NativeMetal plugin bundle on macOS CI.

Runs on a macOS runner with Xcode + iPhoneOS SDK. Uses our UniXNU fork's pinned
Mesa compiler sources and build-turnip-darwin.py --target ios16, builds the
NativeMetal Rust static library for aarch64-apple-ios, compiles NativeMetal's
Objective-C++ frontend plus its AIR->NIR->IR3 and PM4 libraries for
arm64-apple-ios16.0, and links a flat iOS bundle.

This target is arm64 (no arm64e PAC rewrite / RustPacBoundary redirection), with the
same post-link Mach-O, strip -x, Info.plist and 4 KiB page-signature checks as the
official builder, adapted to arm64 cputype/subtype.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

MESA_COMPILER_ARCHIVES = (
    'src/freedreno/ir3/libfreedreno_ir3.a',
    'src/freedreno/isa/libir3encode.a',
    'src/freedreno/isa/libir3decode.a',
    'src/freedreno/common/libfreedreno_common.a',
    'src/freedreno/fdl/libfreedreno_layout.a',
    'src/compiler/spirv/libvtn.a',
    'src/compiler/nir/libnir.a',
    'src/compiler/libcompiler.a',
    'src/compiler/isaspec/libisaspec.a',
    'src/util/libmesa_util.a',
    'src/c11/impl/libmesa_util_c11.a',
    'src/util/libmesa_util_simd.a',
    'src/util/blake3/libblake3.a',
    'src/util/libxmlconfig.a',
)
TARGET = 'arm64-apple-ios16.0'
RUST_TRIPLE = 'aarch64-apple-ios'
PAGE_SIZE = 4096

# The contract in UniXNU/LLM-Docs native-metal/MACOS_METAL_BUNDLE_CONTRACT.md requires an
# arm64e MH_BUNDLE. This iOS 16 board uses an arm64 profile (profiles/arch/arm64), so the
# audit mirrors the official post-link checks with arm64 cputype/subtype expectations.
MACH_MAGIC_64 = 0xfeedfacf
CPUTYPE_ARM64 = 0x0100000c
SUBTYPE_ARM64_ALL = 0
MACH_FILE_TYPE_BUNDLE = 8  # MH_BUNDLE; MH_DYLIB is 6

FORBIDDEN_DYLIB_PATTERNS = (
    'libvulkan',
    'metal2vulkan',
    'freedreno',
    'turnip',
    'm2v',
)

FORBIDDEN_SYMBOL_REGEXES = (
    re.compile(r'metal2vulkan_runtime', re.I),
    re.compile(r'^_?vk(Create|Destroy|Allocate|Free|Queue|Cmd|GetInstanceProcAddr|GetDeviceProcAddr|_icd)'),
    re.compile(r'^_?tu_(device|queue|cmd|cs|bo|image|pipeline|shader|shader_compile|vk)'),
)

OBJC_SYNC_SYMBOLS = frozenset(('_objc_sync_enter', '_objc_sync_exit'))
CXX_OBJC_PERSONALITY_SYMBOLS = frozenset(('___gxx_personality_v0', '___objc_personality_v0'))


def require(ok, msg):
    if not ok:
        raise SystemExit('[ERROR] ' + msg)


def run(cmd, **kwargs):
    print('+', ' '.join(str(x) for x in cmd), flush=True)
    subprocess.run([str(x) for x in cmd], check=True, **kwargs)


def capture(cmd, **kwargs):
    return subprocess.check_output([str(x) for x in cmd], text=True, **kwargs).strip()


def audit_post_link_macho(exe: Path, otool: str, nm_tool: str):
    """Mirror the official NativeMetal post-link Mach-O hygiene audit for arm64."""
    header = exe.read_bytes()[:16]
    require(len(header) >= 16, f'Truncated Mach-O header: {exe}')
    magic, cputype, subtype, filetype = struct.unpack('<IIII', header)
    require((magic, cputype, subtype & 0xffffff, filetype) ==
            (MACH_MAGIC_64, CPUTYPE_ARM64, SUBTYPE_ARM64_ALL, MACH_FILE_TYPE_BUNDLE),
            f'Linked executable is not an arm64 MH_BUNDLE: {exe}')

    deps = capture([otool, '-L', exe]).splitlines()[1:]
    bad_deps = []
    for line in deps:
        dep = line.strip().split(' ', 1)[0]
        if any(tok in dep.lower() for tok in FORBIDDEN_DYLIB_PATTERNS):
            bad_deps.append(dep)
        elif not (dep.startswith('/System/Library/') or dep.startswith('/usr/lib/')):
            bad_deps.append(f'non-system dylib: {dep}')
    require(not bad_deps, f'Forbidden dylib linkage in NativeAdrenoMetal: {bad_deps}')

    load_cmds = capture([otool, '-l', exe])
    has_objc_stubs_section = bool(re.search(r'^\s*sectname\s+__objc_stubs\s*$', load_cmds, re.M))

    def extract_syms(lines):
        return [ln.strip().split()[-1] for ln in lines if ln.strip()]

    undef_syms = extract_syms(capture([nm_tool, '-u', exe]).splitlines())
    exported_syms = extract_syms(capture([nm_tool, '-gU', exe]).splitlines())
    all_syms = extract_syms(capture([nm_tool, exe]).splitlines())

    bad_syms = []
    for sym in set(undef_syms) | set(exported_syms) | set(all_syms):
        if any(rx.search(sym) for rx in FORBIDDEN_SYMBOL_REGEXES):
            bad_syms.append(sym)
    require(not bad_syms,
            f'Forbidden m2v-runtime/Vulkan/Turnip symbols in NativeAdrenoMetal: {sorted(bad_syms)[:20]}')

    objc_sync_syms = sorted(s for s in set(undef_syms) if s in OBJC_SYNC_SYMBOLS)
    personality_syms = sorted(s for s in set(undef_syms) if s in CXX_OBJC_PERSONALITY_SYMBOLS)
    selector_stub_syms = sorted(s for s in (set(undef_syms) | set(all_syms)) if s.startswith('_objc_msgSend$'))
    selector_stub_count = len(selector_stub_syms) + (1 if has_objc_stubs_section and not selector_stub_syms else 0)

    require(not objc_sync_syms,
            f'Forbidden @synchronized (_objc_sync_*) imports in release NativeAdrenoMetal: {objc_sync_syms}')
    require(selector_stub_count == 0 and not has_objc_stubs_section,
            f'Forbidden _objc_msgSend$ selector stubs (__objc_stubs={has_objc_stubs_section}) in release '
            f'NativeAdrenoMetal: {selector_stub_syms[:10]}')
    require(not personality_syms,
            f'Forbidden C++/ObjC exception personality imports in release NativeAdrenoMetal: {personality_syms}')

    return {
        'dylibs': [line.strip().split(' ', 1)[0] for line in deps if line.strip()],
        'forbidden_symbols': 0,
        'objc_sync_imports': len(objc_sync_syms),
        'objc_msgsend_stubs': selector_stub_count,
        'cxx_objc_personality_imports': len(personality_syms),
    }


def checkout(path: Path, pin):
    if not path.exists():
        path.mkdir(parents=True)
        run(['git', 'init', '-q', path])
        run(['git', '-C', path, 'fetch', '--depth=1', pin.get('mirror', pin['repository']), pin['commit']])
        run(['git', '-C', path, 'checkout', '--detach', 'FETCH_HEAD'])
        return True
    revision = capture(['git', '-C', path, 'rev-parse', 'HEAD'])
    if revision != pin['commit']:
        raise SystemExit(f'{path}: source revision differs from its pin')
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--unixnu-root', type=Path, default=Path.cwd())
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, default=None)
    parser.add_argument('--work', type=Path, default=None)
    args = parser.parse_args()

    root = args.unixnu_root.resolve()
    source = args.source.resolve()
    work = (args.work or root / 'build/native-metal-v2-work-ios16').resolve()
    out_bundle = (args.out or root / 'build/native-metal-plugin-ios16/NativeAdrenoMetal.bundle').resolve()
    mesa_build = root / 'build/mesa-tu-ios16'
    mesa_src = root / '.cache/mesa-work'

    sdk = capture(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'])
    clang = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'clang'])
    clangxx = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'clang++'])
    ar = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'ar'])
    strip_tool = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'strip'])
    otool = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'otool'])
    nm_tool = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'nm'])
    codesign = capture(['xcrun', '--sdk', 'iphoneos', '--find', 'codesign'])

    base_flags = ['-target', TARGET, '-isysroot', sdk, '-O3', '-DNDEBUG',
                  '-fno-stack-protector']
    c_flags = [*base_flags, '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables']
    cxx_flags = [*c_flags, '-fno-cxx-exceptions', '-fno-rtti', '-fvisibility-inlines-hidden']
    objcxx_flags = [*cxx_flags, '-fno-objc-exceptions', '-fno-objc-arc-exceptions',
                    '-fno-objc-msgsend-selector-stubs']

    # 1. Pinned Mesa source + iOS 16 compiler static archives (our own UniXNU build recipe)
    pins = json.loads((root / 'scripts/data/adreno-compiler-inputs.json').read_text())
    fresh = checkout(mesa_src, pins['mesa'])
    if fresh:
        for patch in pins['patches']:
            run(['git', '-C', mesa_src, 'apply', root / patch])
    sys.path.insert(0, str(root / 'scripts'))
    from mesa_patch_identity import validate_recorded_patches
    validate_recorded_patches(root, mesa_src, pins)

    venv = root / '.cache/mesa-venv'
    if not (venv / 'bin/python').is_file():
        run([sys.executable, '-m', 'venv', venv])
    run([venv / 'bin/python', '-m', 'pip', 'install', '-q', '-r',
         root / 'scripts/requirements-adreno-compiler.txt'])

    if not (mesa_build / 'build.ninja').is_file():
        run([sys.executable, root / 'scripts/build-turnip-darwin.py', '--target', 'ios16',
             '--configure-only'])
    ninja_env = dict(os.environ)
    ninja_env['PATH'] = f"{root / '.cache/mesa-tools/bin'}:{venv / 'bin'}:{ninja_env.get('PATH', '')}"
    run(['ninja', '-C', mesa_build, *MESA_COMPILER_ARCHIVES], env=ninja_env)

    # 2. Rust staticlib (aarch64-apple-ios, panic=unwind std via build-std when rust-src is present)
    work.mkdir(parents=True, exist_ok=True)
    cargo_target = work / 'cargo-target'
    cargo_env = dict(os.environ, RUSTC_BOOTSTRAP='1', SDKROOT=sdk,
                     IPHONEOS_DEPLOYMENT_TARGET='16.0', RUSTUP_TOOLCHAIN='1.98.0')
    run(['cargo', '+1.98.0', 'build', '--release', '-Z', 'build-std=std,panic_unwind',
         '--target', RUST_TRIPLE, '--manifest-path', source / 'Cargo.toml',
         '-p', 'native-metal-v2-ffi', '--target-dir', cargo_target], env=cargo_env)
    rust_lib = cargo_target / RUST_TRIPLE / 'release' / 'libnative_metal_v2_ffi.a'
    if not rust_lib.is_file():
        raise SystemExit(f'missing Rust staticlib: {rust_lib}')

    obj_dir = work / 'objs'
    if obj_dir.exists():
        shutil.rmtree(obj_dir)
    obj_dir.mkdir(parents=True)

    # 3. PM4 C++ library
    pm4_dir = source / 'cpp/pm4-a740'
    schema_inc = source / 'schema/include'
    pm4_objs = []
    pm4_inc = ['-I', schema_inc, '-I', pm4_dir / 'include',
               '-I', pm4_dir / 'third_party/mesa-registers/generated',
               '-I', pm4_dir / 'third_party/mesa-registers']
    for src in sorted((pm4_dir / 'src').glob('*.cpp')):
        obj = obj_dir / f'pm4_{src.stem}.o'
        run([clangxx, *cxx_flags, '-std=c++20', '-Wall', '-Wextra', '-Werror',
             *pm4_inc, '-c', src, '-o', obj])
        pm4_objs.append(obj)
    pm4_lib = work / 'libpm4_a740.a'
    pm4_lib.unlink(missing_ok=True)
    run([ar, 'rcs', pm4_lib, *pm4_objs])

    # 4. compiler-shim + air-to-nir with Mesa compiler headers
    mesa_inc = [
        '-isystem', mesa_src / 'include',
        '-isystem', mesa_src / 'src',
        '-isystem', mesa_src / 'src/compiler',
        '-isystem', mesa_src / 'src/compiler/nir',
        '-isystem', mesa_src / 'src/compiler/spirv',
        '-isystem', mesa_src / 'src/freedreno',
        '-isystem', mesa_src / 'src/freedreno/common',
        '-isystem', mesa_src / 'src/freedreno/ir3',
        '-isystem', mesa_build / 'src',
        '-isystem', mesa_build / 'src/compiler',
        '-isystem', mesa_build / 'src/compiler/nir',
        '-isystem', mesa_build / 'src/compiler/spirv',
        '-isystem', mesa_build / 'src/freedreno/ir3',
        '-isystem', mesa_build / 'src/freedreno/isa',
    ]
    mesa_abi_defs = ['-DHAVE_FUNC_ATTRIBUTE_PACKED=1', '-DNDEBUG',
                     '-DUTIL_ARCH_LITTLE_ENDIAN=1', '-DUTIL_ARCH_BIG_ENDIAN=0',
                     '-DHAVE_PTHREAD=1', '-DHAVE_TIMESPEC_GET=1', '-DHAVE_STRUCT_TIMESPEC=1']

    shim_dir = source / 'cpp/compiler-shim'
    shim_objs = []
    for src in sorted(p for p in (shim_dir / 'src').glob('*') if p.suffix in ('.c', '.cpp')):
        obj = obj_dir / f'shim_{src.stem}.o'
        if src.suffix == '.c':
            run([clang, *c_flags, '-std=c11', '-DNM_COMPILER_HAS_MESA=1', *mesa_abi_defs,
                 '-I', schema_inc, '-I', shim_dir / 'include', *mesa_inc, '-c', src, '-o', obj])
        else:
            run([clangxx, *cxx_flags, '-std=c++20', '-DNM_COMPILER_HAS_MESA=1', *mesa_abi_defs,
                 '-I', schema_inc, '-I', shim_dir / 'include', *mesa_inc, '-c', src, '-o', obj])
        shim_objs.append(obj)
    shim_lib = work / 'libcompiler_shim.a'
    shim_lib.unlink(missing_ok=True)
    run([ar, 'rcs', shim_lib, *shim_objs])

    air_dir = source / 'cpp/air-to-nir'
    air_objs = []
    for src in sorted(p for p in (air_dir / 'src').glob('*.cpp')):
        obj = obj_dir / f'air_{src.stem}.o'
        run([clangxx, *cxx_flags, '-std=c++20', '-Wall', '-Wextra', '-Werror',
             '-DNM_AIR_HAS_MESA=1', *mesa_abi_defs,
             '-I', schema_inc, '-I', air_dir / 'include', '-I', air_dir / 'src',
             *mesa_inc, '-c', src, '-o', obj])
        air_objs.append(obj)
    air_lib = work / 'libair_to_nir.a'
    air_lib.unlink(missing_ok=True)
    run([ar, 'rcs', air_lib, *air_objs])

    # 5. Link flat iOS bundle
    if out_bundle.exists():
        shutil.rmtree(out_bundle)
    out_bundle.mkdir(parents=True)
    exe = out_bundle / 'NativeAdrenoMetal'
    objc_dir = source / 'objc/NativeAdrenoMetalV2'
    mm_files = sorted(objc_dir.glob('*.mm'))
    if not mm_files:
        raise SystemExit('no Objective-C++ sources in NativeMetal')
    link_map = work / 'NativeAdrenoMetal.map'
    link_cmd = [
        clangxx, *objcxx_flags, '-std=c++20', '-fobjc-arc', '-Wno-deprecated-declarations',
        '-bundle',
        '-I', root / 'drivers/Adreno740',
        '-I', root / 'drivers/GopFramebuffer',
        '-I', schema_inc,
        '-I', objc_dir,
        '-I', air_dir / 'include',
        '-x', 'objective-c++', *mm_files,
        '-x', 'none',
        rust_lib, pm4_lib, shim_lib, air_lib,
        *[mesa_build / p for p in MESA_COMPILER_ARCHIVES],
        '-Wl,-dead_strip', f'-Wl,-map,{link_map}',
        '-lobjc', '-lz',
        '-framework', 'Foundation', '-framework', 'Metal', '-framework', 'IOSurface',
        '-framework', 'IOKit',
        '-o', exe,
    ]
    run(link_cmd)

    driver_rev = 'unknown'
    if (source / '.git').exists():
        try:
            driver_rev = capture(['git', '-C', source, 'rev-parse', 'HEAD'])
        except Exception:
            pass
    audit_post_link_macho(exe, otool, nm_tool)
    run([strip_tool, '-x', exe])

    import plistlib
    plist_doc = {
        'CFBundleIdentifier': 'org.blu-sharky.NativeAdrenoMetal',
        'CFBundleExecutable': 'NativeAdrenoMetal',
        'CFBundlePackageType': 'BNDL',
        'CFBundleVersion': '1',
        'CFBundleShortVersionString': '1',
        'MinimumOSVersion': '16.0',
        'NSPrincipalClass': 'NativeAdrenoMetalDevice',
    }
    (out_bundle / 'Info.plist').write_bytes(plistlib.dumps(plist_doc, fmt=plistlib.FMT_XML))
    hygiene = audit_post_link_macho(exe, otool, nm_tool)
    gpu_build = {
        'backend': 'native_adreno650',
        'driver': 'NativeAdrenoMetalV2',
        'driver_rev': driver_rev,
        'target': 'ios16',
        'triple': TARGET,
        'build_mode': 'release',
        'mesa_compiler_commit': pins['mesa']['commit'],
        'm2v_runtime': False,
        'turnip_runtime': False,
        'unsigned_executable_sha256': hashlib.sha256(exe.read_bytes()).hexdigest(),
        'linked_dylibs': hygiene['dylibs'],
        'objc_sync_imports': hygiene['objc_sync_imports'],
        'objc_msgsend_stubs': hygiene['objc_msgsend_stubs'],
        'cxx_objc_personality_imports': hygiene['cxx_objc_personality_imports'],
        'page_size': PAGE_SIZE,
    }
    (out_bundle / 'gpu-build.json').write_text(json.dumps(gpu_build, indent=2) + '\n')
    run([codesign, '--force', '--sign', '-', '--pagesize', str(PAGE_SIZE),
         '--identifier', 'org.blu-sharky.NativeAdrenoMetal', out_bundle])
    run([codesign, '--verify', '--strict', out_bundle])
    detail = subprocess.run([codesign, '--display', '--verbose=4', str(out_bundle)],
                            check=True, capture_output=True, text=True).stderr
    require(bool(re.search(rf'^Page size={PAGE_SIZE}$', detail, re.M)),
            f'Signature must use {PAGE_SIZE}-byte pages')
    cdhash = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M).group(1)
    trust = {
        'cdhash': cdhash,
        'bundle': 'NativeAdrenoMetal.bundle',
        'executable_bytes': exe.stat().st_size,
        'purpose': 'owner-built A650 NativeMetal plugin; trusted only through an extra owner trust module',
    }
    trust_json = out_bundle.parent / 'trust.json'
    trust_json.write_text(json.dumps(trust, indent=2) + '\n')
    published_trust = root / 'build/trust-ios16-native.json'
    shutil.copyfile(trust_json, published_trust)

    addon = root / 'build/gpuaddon-ios16-native.bin'
    addon.unlink(missing_ok=True)
    run([sys.executable, root / 'scripts/make-gpu-addon.py', '--publish', '--no-daemon', addon],
        env=dict(os.environ, ADRENO_PLUGIN_DIR=str(out_bundle.parent)))
    manifest = {
        'profile': 'ios-16.7.16-20H392',
        'target': TARGET,
        'mesa_commit': pins['mesa']['commit'],
        'addon_sha256': hashlib.sha256(addon.read_bytes()).hexdigest(),
        'addon_bytes': addon.stat().st_size,
        'trust': trust,
    }
    (root / 'build/native-metal-addon-ios16.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('PASS - built iOS 16 NativeMetal bundle + NGPUADD2 addon at', addon,
          '(CDHash=' + cdhash + ')', flush=True)


if __name__ == '__main__':
    main()
