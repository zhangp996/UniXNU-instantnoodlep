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
GPUTEST_LOG = "/var/log/in2020-gputest.log"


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
    """Verify the in2020-gputest artifact (binary + daemon plist) and describe it."""
    artifact = os.path.join(dist, GPUTEST_ARTIFACT)
    built = os.path.join(artifact, "build", "gputest")
    binary = os.path.join(built, "bin", "in2020-gputest")
    plist = os.path.join(built, "daemons", "in2020-gputest.plist")
    manifest_path = os.path.join(built, "addon-manifest.json")
    for path in (binary, plist, manifest_path):
        if not os.path.exists(path):
            fail(f"gputest: missing {path}")
    per_arch = load_json(manifest_path)

    archs = run("lipo", "-archs", binary).strip()
    if archs != "arm64":
        fail(f"gputest: lipo reports {archs!r}")
    run("codesign", "--verify", "--strict", "--verbose=2", binary)

    with open(plist, "rb") as handle:
        daemon = plistlib.load(handle)
    if daemon.get("Label") != GPUTEST_LABEL:
        fail(f"gputest: Label is {daemon.get('Label')!r}")
    program = (daemon.get("ProgramArguments") or [""])[0]
    if program != GPUTEST_PROGRAM:
        fail(f"gputest: ProgramArguments[0] is {program!r}")
    if daemon.get("RunAtLoad") is not True:
        fail("gputest: RunAtLoad is not true")
    for key in ("StandardOutPath", "StandardErrorPath"):
        if daemon.get(key) != GPUTEST_LOG:
            fail(f"gputest: {key} is {daemon.get(key)!r}")

    versions = build_version(binary)
    if versions.get("minos") != DEPLOYMENT_TARGET:
        fail(f"gputest: LC_BUILD_VERSION minos is {versions.get('minos')!r}")
    short, full = cdhashes(binary)
    if per_arch.get("cdhash") and per_arch["cdhash"] != short:
        fail(f"gputest: CDHash {short} != artifact manifest {per_arch['cdhash']}")
    exe_sha = sha256_file(binary)
    if per_arch.get("executable_sha256") and per_arch["executable_sha256"] != exe_sha:
        fail("gputest: executable sha256 mismatch with artifact manifest")
    plist_sha = sha256_file(plist)

    print(
        f"gputest: cdhash={short} sha256={exe_sha} minos={versions.get('minos')} "
        f"sdk={versions.get('sdk')}"
    )
    return {
        "architecture": "arm64",
        "bin": "bin/in2020-gputest",
        "daemons_binary": "daemons/in2020-gputest",
        "daemon_plist": "daemons/in2020-gputest.plist",
        "cdhash": short,
        "cdhash_full": full,
        "sha256": {"executable": exe_sha, "daemon_plist": plist_sha},
        "executable_bytes": os.path.getsize(binary),
        "minos": versions.get("minos", ""),
        "sdk": versions.get("sdk", ""),
        "label": daemon.get("Label", ""),
        "program": GPUTEST_PROGRAM,
        "log": GPUTEST_LOG,
        "output_prefix": "[in2020-gputest]",
        "daemon": {
            key: daemon.get(key)
            for key in (
                "Label",
                "ProgramArguments",
                "RunAtLoad",
                "KeepAlive",
                "ThrottleInterval",
                "StandardOutPath",
                "StandardErrorPath",
            )
        },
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
        "    bin/in2020-gputest                   Metal 探测程序（arm64，launchd 跑）",
        "    daemons/in2020-gputest               bin/ 下同一份签名二进制（同 cdhash），按 daemons 目录投放用",
        "    daemons/in2020-gputest.plist         launchd 作业（RunAtLoad，日志 /var/log/in2020-gputest.log）",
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
        "",
        "## 校验",
        "",
        "    shasum -a 256 -c SHA256SUMS",
        "    codesign --verify --strict arm64/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict arm64e/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict bin/in2020-gputest",
        "",
        "## gputest",
        "",
        "launchd 在 `/private/var/ngpu/bin/in2020-gputest` 启动它，stdout/stderr 都进",
        "`/var/log/in2020-gputest.log`；每行前缀 `[in2020-gputest]`，最后一行 `done rc=N`，",
        "手动跑同一条命令也能在串口看到同样的输出。",
        "",
        "它调 `MTLCreateSystemDefaultDevice`（这就是触发插件发现的那一步）、打印",
        "class/name/registryID/supportsFamily、试 `newCommandQueue` 与从 MSL 源码建",
        "compute pipeline；device 为 nil 时，上面的 `[NativeAdrenoMetal]` 行给出原因。",
        "`daemons/in2020-gputest` 与 `bin/in2020-gputest` 是同一份签名二进制（同 cdhash）；",
        "plist 里的 ProgramArguments 仍指向 `/private/var/ngpu/bin/in2020-gputest`。",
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

    # The probe and its launchd job travel beside the bundles (payload layout: bin/ and
    # daemons/ under the addon root, cf. make-gpu-addon.py).
    os.makedirs(os.path.join(stage, "bin"), exist_ok=True)
    os.makedirs(os.path.join(stage, "daemons"), exist_ok=True)
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "gputest", "bin",
                     "in2020-gputest"),
        os.path.join(stage, "bin", "in2020-gputest"),
    )
    # A second copy under daemons/ for pipelines that drop the whole directory into the
    # addons daemons location; it is the same signed bytes (same cdhash), and the plist
    # keeps pointing at the canonical bin/ path.
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "gputest", "bin",
                     "in2020-gputest"),
        os.path.join(stage, "daemons", "in2020-gputest"),
    )
    shutil.copy2(
        os.path.join(args.dist, GPUTEST_ARTIFACT, "build", "gputest", "daemons",
                     "in2020-gputest.plist"),
        os.path.join(stage, "daemons", "in2020-gputest.plist"),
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
        "notes": (
            "Both slices and in2020-gputest are ad-hoc signed with 4 KiB pages; the "
            "kernel side (ufs187) decides the final Metal lookup path and trusts the "
            "cdhashes, including the probe daemon's."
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
