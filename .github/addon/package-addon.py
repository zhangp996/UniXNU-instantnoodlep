#!/usr/bin/env python3
"""Assemble the payload-ready NativeAdrenoMetal GPU addon archive.

The per-arch CI jobs produce one artifact each (NativeAdrenoMetal.bundle-ios16.5-<arch>).
This script takes those downloads, verifies them, and writes one directory plus one
tar.gz that a payload can consume directly:

    NativeAdrenoMetal-gpuaddon-ios16.5/
        arm64/NativeAdrenoMetal.bundle
        arm64e/NativeAdrenoMetal.bundle
        NativeAdrenoMetalABI.h            plugin <-> kernel selector 0/1 contract
        manifest.json                     cdhash / sha256 / files / Info.plist per arch
        cdhashes.txt                      the AMFI-side CDHash list
        UNPACK.md                         what this is and how to install it
        SHA256SUMS                        sums of everything above

Checks (CI fails on mismatch, so the archive cannot ship a stale cdhash):
  - both architectures built, Mach-O bundle of that exact arch, minos 16.5
  - codesign --verify --strict passes; CDHash matches the per-arch manifest
  - executable and Info.plist sha256 match the per-arch manifest
  - Info.plist MetalPluginName / MetalPluginClassName are the expected values
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import time

ARCHS = ("arm64", "arm64e")
PLUGIN = "NativeAdrenoMetal"
CLASS_NAME = "NativeAdrenoMetalDevice"
BUNDLE = f"{PLUGIN}.bundle"
VARIANT = "NativeAdrenoMetal-gpuaddon-ios16.5"
DEPLOYMENT_TARGET = "16.5"
GPUTEST_ARTIFACT = "in2020-gputest-ios16.5-arm64"
GPUTEST_LABEL = "org.blu-sharky.in2020-gputest"
GPUTEST_PROGRAM = "/private/var/ngpu/bin/in2020-gputest"
GPUTEST_LOG = "/dev/console"


def fail(message: str):
    raise SystemExit(f"package-addon: FAIL: {message}")


def run(*command: str) -> str:
    """Run a macOS tool and return its combined output; stderr carries codesign's."""
    result = subprocess.run(command, text=True, capture_output=True)
    if result.returncode != 0:
        fail(
            f"{' '.join(command)} exited {result.returncode}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        )
    return result.stdout + result.stderr


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def bundle_files(bundle: str) -> list[dict]:
    files = []
    for root, _dirs, names in os.walk(bundle):
        for name in names:
            path = os.path.join(root, name)
            files.append(
                {
                    "path": os.path.relpath(path, bundle).replace(os.sep, "/"),
                    "size": os.path.getsize(path),
                }
            )
    return sorted(files, key=lambda entry: entry["path"])


def cdhashes(bundle: str) -> tuple[str, str]:
    """The 20-byte CDHash AMFI names and the full 32-byte sha256 candidate."""
    detail = run("codesign", "--display", "--verbose=4", bundle)
    short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
    full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
    if not short:
        fail(f"{bundle}: codesign printed no CDHash")
    return short.group(1), full.group(1) if full else ""


def build_version(executable: str) -> dict:
    """platform/minos/sdk from LC_BUILD_VERSION, the triple the payload expects."""
    text = run("otool", "-l", executable)
    version: dict = {}
    in_block = False
    for line in text.splitlines():
        flat = line.strip()
        if "cmd LC_BUILD_VERSION" in flat:
            in_block = True
            continue
        if not in_block:
            continue
        match = re.match(r"(platform|minos|sdk)\s+(\S+)", flat)
        if match:
            version[match.group(1)] = match.group(2)
        if "platform" in version and "minos" in version and "sdk" in version:
            break
    return version


def load_json(path: str) -> dict:
    with open(path, "r", encoding="utf-8") as handle:
        return json.load(handle)


def one_arch(dist: str, arch: str) -> dict:
    """Verify one per-arch artifact and return its manifest entry."""
    artifact = os.path.join(dist, f"{BUNDLE}-ios16.5-{arch}")
    built = os.path.join(artifact, "build", arch)
    bundle = os.path.join(built, BUNDLE)
    executable = os.path.join(bundle, PLUGIN)
    manifest_path = os.path.join(built, "addon-manifest.json")
    for path in (bundle, executable, manifest_path):
        if not os.path.exists(path):
            fail(f"{arch}: missing {path}")
    per_arch = load_json(manifest_path)
    if per_arch.get("architecture") != arch:
        fail(f"{arch}: per-arch manifest says {per_arch.get('architecture')!r}")

    archs = run("lipo", "-archs", executable).strip()
    if archs != arch:
        fail(f"{arch}: lipo reports {archs!r}")
    run("codesign", "--verify", "--strict", "--verbose=2", bundle)

    with open(os.path.join(bundle, "Info.plist"), "rb") as handle:
        info = plistlib.load(handle)
    if info.get("MetalPluginName") != PLUGIN:
        fail(f"{arch}: MetalPluginName is {info.get('MetalPluginName')!r}")
    if info.get("MetalPluginClassName") != CLASS_NAME:
        fail(f"{arch}: MetalPluginClassName is {info.get('MetalPluginClassName')!r}")

    versions = build_version(executable)
    if versions.get("minos") != DEPLOYMENT_TARGET:
        fail(f"{arch}: LC_BUILD_VERSION minos is {versions.get('minos')!r}")

    short, full = cdhashes(bundle)
    if per_arch.get("cdhash") and per_arch["cdhash"] != short:
        fail(f"{arch}: CDHash {short} != per-arch manifest {per_arch['cdhash']}")
    exe_sha = sha256_file(executable)
    if per_arch.get("executable_sha256") and per_arch["executable_sha256"] != exe_sha:
        fail(f"{arch}: executable sha256 mismatch with per-arch manifest")
    plist_sha = sha256_file(os.path.join(bundle, "Info.plist"))
    if per_arch.get("info_plist_sha256") and per_arch["info_plist_sha256"] != plist_sha:
        fail(f"{arch}: Info.plist sha256 mismatch with per-arch manifest")

    print(
        f"{arch}: cdhash={short} sha256={exe_sha} minos={versions.get('minos')} "
        f"sdk={versions.get('sdk')} files={len(bundle_files(bundle))}"
    )
    return {
        "bundle": f"{arch}/{BUNDLE}",
        "cdhash": short,
        "cdhash_full": full,
        "sha256": {"executable": exe_sha, "info_plist": plist_sha},
        "executable_bytes": os.path.getsize(executable),
        "minos": versions.get("minos", ""),
        "sdk": versions.get("sdk", ""),
        "files": bundle_files(bundle),
        "info_plist": {
            key: info.get(key)
            for key in (
                "CFBundleIdentifier",
                "CFBundleExecutable",
                "CFBundlePackageType",
                "MinimumOSVersion",
                "MetalPluginName",
                "MetalPluginClassName",
                "NSPrincipalClass",
                "CFBundleSupportedPlatforms",
            )
        },
        "per_arch_manifest": per_arch.get("archive", ""),
    }


def one_gputest(dist: str) -> dict:
    """Verify the in2020-gputest artifact: signed binary, entitlements, three jobs."""
    artifact = os.path.join(dist, GPUTEST_ARTIFACT)
    built = os.path.join(artifact, "build", "gputest")
    binary = os.path.join(built, "bin", "in2020-gputest")
    manifest_path = os.path.join(built, "addon-manifest.json")
    for path in (binary, manifest_path):
        if not os.path.exists(path):
            fail(f"gputest: missing {path}")
    per_arch = load_json(manifest_path)

    archs = run("lipo", "-archs", binary).strip()
    if archs != "arm64":
        fail(f"gputest: lipo reports {archs!r}")
    run("codesign", "--verify", "--strict", "--verbose=2", binary)

    # The entitlements on the binary must match the checked-in source, and the keys the
    # daemon relies on must be there (no-container, both IOKit user client classes, the
    # logging set). A mismatch is a hard failure: the kernel side trusts this binary.
    entitlements_path = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "gputest", "in2020-gputest.entitlements"
    )
    with open(entitlements_path, "rb") as handle:
        source_entitlements = plistlib.load(handle)
    signed = subprocess.run(
        ["codesign", "-d", "--entitlements", ":-", binary], text=True, capture_output=True
    )
    if signed.returncode != 0:
        fail(f"gputest: could not read entitlements: {signed.stderr.strip()}")
    signed_entitlements = plistlib.loads(signed.stdout.encode())
    if signed_entitlements != source_entitlements:
        fail("gputest: entitlements on the binary differ from in2020-gputest.entitlements")
    if source_entitlements.get("com.apple.private.security.no-container") is not True:
        fail("gputest: com.apple.private.security.no-container is not true")
    classes = source_entitlements.get("com.apple.security.iokit-user-client-class", [])
    for required in ("AGXDeviceUserClient", "IOAcceleratorES"):
        if required not in classes:
            fail(f"gputest: iokit-user-client-class is missing {required}")
    for key in (
        "com.apple.private.logging.admin",
        "com.apple.private.logging.diagnostic",
        "com.apple.private.logging.stream",
    ):
        if source_entitlements.get(key) is not True:
            fail(f"gputest: entitlement {key} is not true")

    versions = build_version(binary)
    if versions.get("minos") != DEPLOYMENT_TARGET:
        fail(f"gputest: LC_BUILD_VERSION minos is {versions.get('minos')!r}")
    short, full = cdhashes(binary)
    if per_arch.get("cdhash") and per_arch["cdhash"] != short:
        fail(f"gputest: CDHash {short} != artifact manifest {per_arch['cdhash']}")
    exe_sha = sha256_file(binary)
    if per_arch.get("executable_sha256") and per_arch["executable_sha256"] != exe_sha:
        fail("gputest: executable sha256 mismatch with artifact manifest")

    # Three launchd jobs run the same binary. The two hijacked labels exist because launchd
    # may enumerate /System/Library/LaunchDaemons without the overlay's new names; the
    # reference make-gpu-addon.py offers the job under existing non-essential RunAtLoad
    # jobs for the same reason.
    jobs = {
        "org.blu-sharky.in2020-gputest.plist": {
            "label": "org.blu-sharky.in2020-gputest",
            "keys": {
                "RunAtLoad": True,
                "KeepAlive": False,
                "ThrottleInterval": 30,
                "UserName": "root",
            },
        },
        "com.apple.iomfb_fdr_loader.plist": {
            "label": "com.apple.iomfb_fdr_loader",
            "keys": {
                "RunAtLoad": True,
                "KeepAlive": False,
                "LimitLoadToSessionType": "System",
                "ProcessType": "Interactive",
            },
        },
        "com.apple.bluetoothd.plist": {
            "label": "com.apple.bluetoothd",
            "keys": {
                "RunAtLoad": True,
                "KeepAlive": False,
                "ProcessType": "Interactive",
            },
        },
    }
    daemon_plists = {}
    for name, expected in jobs.items():
        plist_path = os.path.join(built, "daemons", name)
        if not os.path.exists(plist_path):
            fail(f"gputest: missing {plist_path}")
        with open(plist_path, "rb") as handle:
            job = plistlib.load(handle)
        if job.get("Label") != expected["label"]:
            fail(f"gputest: {name}: Label is {job.get('Label')!r}")
        if (job.get("ProgramArguments") or [""])[0] != GPUTEST_PROGRAM:
            fail(f"gputest: {name}: ProgramArguments[0] is not {GPUTEST_PROGRAM}")
        if job.get("StandardErrorPath") != "/dev/null":
            fail(f"gputest: {name}: StandardErrorPath is {job.get('StandardErrorPath')!r}")
        for key, value in expected["keys"].items():
            if job.get(key) != value:
                fail(f"gputest: {name}: {key} is {job.get(key)!r}, expected {value!r}")
        daemon_plists[name] = {
            "label": job.get("Label"),
            "sha256": sha256_file(plist_path),
            "job": job,
        }

    if per_arch.get("daemon_plists") and len(per_arch["daemon_plists"]) != len(jobs):
        fail("gputest: artifact manifest does not list three daemon plists")

    print(
        f"gputest: cdhash={short} sha256={exe_sha} minos={versions.get('minos')} "
        f"sdk={versions.get('sdk')} entitlements=ok jobs={len(daemon_plists)}"
    )
    return {
        "architecture": "arm64",
        "binary": "bin/in2020-gputest",
        "cdhash": short,
        "cdhash_full": full,
        "sha256": {"executable": exe_sha},
        "executable_bytes": os.path.getsize(binary),
        "minos": versions.get("minos", ""),
        "sdk": versions.get("sdk", ""),
        "program": GPUTEST_PROGRAM,
        "log": GPUTEST_LOG,
        "output_prefix": "[in2020-gputest]",
        "entitlements": {
            "file": "in2020-gputest.entitlements",
            "sha256": sha256_file(entitlements_path),
            "keys": sorted(source_entitlements),
            "iokit_user_client_class": classes,
        },
        "daemon_plists": daemon_plists,
    }


def one_unlock(dist: str) -> dict:
    """Verify the in2020-unlock helper that the gputest artifact also carries."""
    built = os.path.join(dist, GPUTEST_ARTIFACT, "build", "unlock")
    binary = os.path.join(built, "bin", "in2020-unlock")
    plist = os.path.join(built, "daemons", "org.blu-sharky.in2020-unlock.plist")
    manifest_path = os.path.join(built, "addon-manifest.json")
    for path in (binary, plist, manifest_path):
        if not os.path.exists(path):
            fail(f"unlock: missing {path}")
    per_arch = load_json(manifest_path)

    archs = run("lipo", "-archs", binary).strip()
    if archs != "arm64":
        fail(f"unlock: lipo reports {archs!r}")
    run("codesign", "--verify", "--strict", "--verbose=2", binary)

    with open(plist, "rb") as handle:
        daemon = plistlib.load(handle)
    if daemon.get("Label") != "org.blu-sharky.in2020-unlock":
        fail(f"unlock: Label is {daemon.get('Label')!r}")
    if (daemon.get("ProgramArguments") or [""])[0] != "/private/var/ngpu/bin/in2020-unlock":
        fail("unlock: ProgramArguments[0] is wrong")
    if daemon.get("RunAtLoad") is not True:
        fail("unlock: RunAtLoad is not true")
    if daemon.get("ThrottleInterval") != 30:
        fail("unlock: ThrottleInterval is not 30")
    if daemon.get("StandardErrorPath") != "/dev/null":
        fail("unlock: StandardErrorPath is not /dev/null")

    versions = build_version(binary)
    if versions.get("minos") != DEPLOYMENT_TARGET:
        fail(f"unlock: LC_BUILD_VERSION minos is {versions.get('minos')!r}")
    short, full = cdhashes(binary)
    if per_arch.get("cdhash") and per_arch["cdhash"] != short:
        fail(f"unlock: CDHash {short} != artifact manifest {per_arch['cdhash']}")
    exe_sha = sha256_file(binary)
    if per_arch.get("executable_sha256") and per_arch["executable_sha256"] != exe_sha:
        fail("unlock: executable sha256 mismatch with artifact manifest")
    plist_sha = sha256_file(plist)

    print(f"unlock: cdhash={short} sha256={exe_sha} minos={versions.get('minos')}")
    return {
        "binary": "bin/in2020-unlock",
        "daemon_plist": "daemons/org.blu-sharky.in2020-unlock.plist",
        "label": "org.blu-sharky.in2020-unlock",
        "program": "/private/var/ngpu/bin/in2020-unlock",
        "cdhash": short,
        "cdhash_full": full,
        "sha256": {"executable": exe_sha, "daemon_plist": plist_sha},
        "bytes": os.path.getsize(binary),
        "minos": versions.get("minos", ""),
        "sdk": versions.get("sdk", ""),
    }


def write_readme(path: str) -> None:
    lines = [
        f"# {PLUGIN} GPU addon for iOS {DEPLOYMENT_TARGET}",
        "",
        f"插件名 `{PLUGIN}`，主类 `{CLASS_NAME}`；由 GitHub Actions 构建、ad-hoc 签名",
        "（4 KiB 页）。两个切片分开签名，装载时按目标进程选一个，不要合并成 fat。",
        "",
        "## 解压",
        "",
        f"    tar -xzf {VARIANT}.tar.gz",
        f"    cd {VARIANT}",
        "",
        "## 内容",
        "",
        "    arm64/NativeAdrenoMetal.bundle       render server / 32 位指针进程用",
        "    arm64e/NativeAdrenoMetal.bundle      arm64e 进程用（cpusubtype 0x80000002）",
        "    bin/in2020-gputest                   Metal 探测程序（arm64，直接在 /private/var/ngpu/bin 执行）",
        "    bin/in2020-unlock                    SpringBoardServices 解锁请求 helper（odin 配方）",
        "    daemons/org.blu-sharky.in2020-unlock.plist  它的 launchd job（RunAtLoad，每 30 s 重试）",
        "    daemons/org.blu-sharky.in2020-gputest.plist     自己的 launchd 作业（RunAtLoad）",
        "    daemons/com.apple.iomfb_fdr_loader.plist        同一二进制，借用已有非关键 job 名",
        "    daemons/com.apple.bluetoothd.plist              同一二进制，同上",
        "    manifest.json                        每个切片的 cdhash、sha256、文件列表、Info.plist 摘要",
        "    cdhashes.txt                         AMFI 用的 CDHash 清单",
        "    NativeAdrenoMetalABI.h               插件↔内核 selector 0/1 约定（ufs187 对齐）",
        "    SHA256SUMS                           以上文件的 sha256",
        "",
        "## 装载",
        "",
        "- 最终放到 Metal 查找路径由内核侧决定（`/Library/GPUBundles` 或",
        "  `/System/Library/Extensions`），本产物只提供 bundle 与 cdhash。",
        "- 用 `manifest.json` 里对应切片的 `cdhash`（20 字节，AMFI 的 CDHash）或",
        "  `cdhash_full`（32 字节 sha256 候选）做 owner trust。",
        "- bundle 名必须是 `NativeAdrenoMetal.bundle`，Info.plist 的 `MetalPluginName` /",
        "  `MetalPluginClassName` 与内核 `IOAcceleratorES` 属性一致。",
        "- `bin/` 不挂载，launchd 直接执行 `/private/var/ngpu/bin/in2020-gputest`；`daemons/`",
        "  整个目录对应 `/System/Library/LaunchDaemons`（addon mount 的映射）。",
        "- 三个 plist 跑同一个二进制：`org.blu-sharky.in2020-gputest.plist` 是我们自己的名字，",
        "  另两个借用已有的非关键 RunAtLoad job（`com.apple.iomfb_fdr_loader`、",
        "  `com.apple.bluetoothd`），因为 launchd 可能不会枚举 overlay 新增的名字。",
        "",
        "## 校验",
        "",
        "    shasum -a 256 -c SHA256SUMS",
        "    codesign --verify --strict arm64/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict arm64e/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict bin/in2020-gputest",
        "    codesign --verify --strict bin/in2020-unlock",
        "    codesign -d --entitlements :- bin/in2020-gputest",
        "",
        "## gputest",
        "",
        "launchd 执行 `/private/var/ngpu/bin/in2020-gputest`（三个 plist 都指向它）；程序",
        "自己 `open(\"/dev/console\")` 并 dup2 到 stdout/stderr，所以输出直接进 USB CDC",
        "串口控制台（/var/log 在实机读不到）；plist 的 StandardErrorPath 都是 `/dev/null`。",
        "二进制带 entitlements：`com.apple.private.security.no-container`、",
        "`com.apple.security.iokit-user-client-class = [AGXDeviceUserClient, IOAcceleratorES]`、",
        "`com.apple.private.logging.admin/diagnostic/stream`。每行前缀 `[in2020-gputest]`，",
        "最后一行 `done rc=N`。",
        "",
        "它调 `MTLCreateSystemDefaultDevice`（这就是触发插件发现的那一步）、打印",
        "class/name/registryID/supportsFamily、试 `newCommandQueue` 与从 MSL 源码建",
        "compute pipeline；device 为 nil 时，上面的 `[NativeAdrenoMetal]` 行给出原因。",
        "gputest 的 cdhash 也要加进 owner trust cache（`manifest.json.gputest.cdhash`）。",
        "",
        "## 说明",
        "",
        "插件在 `-initWithAcceleratorPort:` 里打开自建 `IOAcceleratorES` 服务，调 selector 0",
        "（ABI 版本）和 selector 1（能力位）；服务缺失或探测失败时打印原因并返回 nil，",
        "不会崩。当前 `MTLDevice` 仍是骨架，metal2vulkan/Turnip 之后接入。",
        "",
    ]
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dist", default="dist", help="downloaded per-arch artifacts")
    parser.add_argument("--out", default="out", help="output root")
    args = parser.parse_args()

    entries = {arch: one_arch(args.dist, arch) for arch in ARCHS}
    gputest = one_gputest(args.dist)
    unlock = one_unlock(args.dist)

    stage = os.path.join(args.out, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    for arch in ARCHS:
        source = os.path.join(
            args.dist, f"{BUNDLE}-ios16.5-{arch}", "build", arch, BUNDLE
        )
        destination = os.path.join(stage, arch, BUNDLE)
        os.makedirs(os.path.dirname(destination), exist_ok=True)
        shutil.copytree(source, destination, symlinks=True)
        shutil.copy2(
            os.path.join(args.dist, f"{BUNDLE}-ios16.5-{arch}", "build", arch,
                         "NativeAdrenoMetalABI.h"),
            os.path.join(stage, "NativeAdrenoMetalABI.h"),
        )

    # bin/ is not mounted: launchd executes /private/var/ngpu/bin/in2020-gputest directly.
    # daemons/ maps to /System/Library/LaunchDaemons and carries three jobs running that
    # binary (our own name plus two existing non-essential RunAtLoad jobs, because launchd
    # may not enumerate the overlay's new names).
    os.makedirs(os.path.join(stage, "bin"), exist_ok=True)
    os.makedirs(os.path.join(stage, "daemons"), exist_ok=True)
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "gputest", "bin",
                     "in2020-gputest"),
        os.path.join(stage, "bin", "in2020-gputest"),
    )
    for plist_name in gputest["daemon_plists"]:
        shutil.copy2(
            os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "gputest", "daemons",
                         plist_name),
            os.path.join(stage, "daemons", plist_name),
        )
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "unlock", "bin", "in2020-unlock"),
        os.path.join(stage, "bin", "in2020-unlock"),
    )
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "unlock", "daemons",
                     "org.blu-sharky.in2020-unlock.plist"),
        os.path.join(stage, "daemons", "org.blu-sharky.in2020-unlock.plist"),
    )

    source = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (
            f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
            f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"
        ),
    }
    manifest = {
        "format": 1,
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "name": PLUGIN,
        "bundle_name": BUNDLE,
        "metal_plugin_name": PLUGIN,
        "metal_plugin_class": CLASS_NAME,
        "ios_deployment_target": DEPLOYMENT_TARGET,
        "kernel_abi": {
            "version_selector": 0,
            "capabilities_selector": 1,
            "abi_version": 1,
            "reply_size": 32,
            "header": "NativeAdrenoMetalABI.h",
            "open_types": [0, 0x4147],
        },
        "source": source,
        "architectures": entries,
        "gputest": gputest,
        "unlock": unlock,
        "notes": (
            "The two slices and in2020-gputest are ad-hoc signed with 4 KiB pages; the "
            "probe carries no-container, ios iokit-user-client-class "
            "[AGXDeviceUserClient, IOAcceleratorES] and the logging entitlements, writes "
            "to /dev/console, and is offered under three launchd jobs because launchd may "
            "not enumerate the overlay's new names. The kernel side (ufs187) decides the "
            "plugin lookup path and trusts the cdhashes, including the probe's."
        ),
    }
    manifest_path = os.path.join(stage, "manifest.json")
    with open(manifest_path, "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhash_lines = ["# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)"]
    for arch in ARCHS:
        entry = entries[arch]
        cdhash_lines.append(f"{arch}  {entry['cdhash']}  {entry['cdhash_full']}")
    cdhash_lines.append(f"gputest  {gputest['cdhash']}  {gputest['cdhash_full']}")
    cdhash_lines.append(f"unlock  {unlock['cdhash']}  {unlock['cdhash_full']}")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhash_lines) + "\n")

    write_readme(os.path.join(stage, "UNPACK.md"))

    # SHA256SUMS covers every shipped file except itself.
    sums = []
    for root, _dirs, names in os.walk(stage):
        for name in sorted(names):
            path = os.path.join(root, name)
            if os.path.basename(path) == "SHA256SUMS":
                continue
            sums.append(
                f"{sha256_file(path)}  {os.path.relpath(path, stage).replace(os.sep, '/')}"
            )
    sums.sort(key=lambda line: line.split("  ", 1)[1])
    sums_path = os.path.join(stage, "SHA256SUMS")
    with open(sums_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(sums) + "\n")
    print(f"manifest: {manifest_path}")
    for line in cdhash_lines[1:]:
        print(f"cdhash: {line}")

    archive = os.path.join(args.out, f"{VARIANT}.tar.gz")
    with tarfile.open(archive, "w:gz") as tar:
        tar.add(stage, arcname=VARIANT)
    archive_sha = sha256_file(archive)
    with open(archive + ".sha256", "w", encoding="utf-8") as handle:
        handle.write(f"{archive_sha}  {os.path.basename(archive)}\n")
    print(f"archive: {archive} ({os.path.getsize(archive)} B)")
    print(f"archive sha256: {archive_sha}")

    with tarfile.open(archive, "r:gz") as tar:
        members = sorted(member.name for member in tar.getmembers() if member.isfile())
    print(f"members: {len(members)}")
    print(
        "PASS: payload archive assembled with cdhash and sha256 for arm64, arm64e and "
        "in2020-gputest"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
