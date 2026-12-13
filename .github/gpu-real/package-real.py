#!/usr/bin/env python3
"""Assemble the real-plugin payload from the built bundles and the Turnip attempt.

Inputs (all written by the workflow in this checkout):
  build/arm64/NativeAdrenoMetal.bundle        built by .github/addon/build.sh
  build/arm64e/NativeAdrenoMetal.bundle       built by .github/addon/build.sh
  build/gpu-real/turnip.json                  status of the official Turnip attempt
  build/gpu-real/libvulkan_freedreno.dylib    present only when that attempt succeeded
  build/gpu-real/logs/turnip.log, pins.json

If Turnip built, the dylib is signed ad-hoc (4 KiB pages) and placed inside the arm64
bundle before the bundle itself is re-signed, which is the reference order (the bundle's
resource seal covers the final dylib bytes). If it failed, the archives still ship the
bundles plus the exact failure (step, command, log tail) and a MISSING-DEPS.md -- the
manifest never claims a dylib that is not there.

Output: build/gpu-real-payload/NativeAdrenoMetal-gpuaddon-ios16.5-real.tar.gz
"""
from __future__ import annotations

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
VARIANT = "NativeAdrenoMetal-gpuaddon-ios16.5-real"
DEPLOYMENT_TARGET = "16.5"
TURNIP_DYLIB = "libvulkan_freedreno.dylib"
M2V_PINS_REL = "scripts/data/gpu-metal-vulkan-inputs.json"


def fail(message: str):
    raise SystemExit(f"package-real: FAIL: {message}")


def run(*command: str) -> str:
    result = subprocess.run(command, text=True, capture_output=True)
    if result.returncode != 0:
        fail(f"{' '.join(command)} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout + result.stderr


def try_run(*command: str) -> bool:
    return subprocess.run(command, text=True, capture_output=True).returncode == 0


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def cdhashes(target: str) -> tuple[str, str]:
    detail = run("codesign", "--display", "--verbose=4", target)
    short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
    full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
    if not short:
        fail(f"{target}: codesign printed no CDHash")
    return short.group(1), full.group(1) if full else ""


def build_version(binary: str) -> dict:
    out = run("otool", "-l", binary)
    version: dict = {}
    inside = False
    for line in out.splitlines():
        flat = line.strip()
        if "cmd LC_BUILD_VERSION" in flat:
            inside = True
            continue
        if not inside:
            continue
        match = re.match(r"(platform|minos|sdk)\s+(\S+)", flat)
        if match:
            version[match.group(1)] = match.group(2)
        if "platform" in version and "minos" in version and "sdk" in version:
            break
    return version


def bundle_files(bundle: str) -> list[dict]:
    files = []
    for root, _dirs, names in os.walk(bundle):
        for name in names:
            path = os.path.join(root, name)
            files.append(
                {"path": os.path.relpath(path, bundle).replace(os.sep, "/"),
                 "size": os.path.getsize(path)}
            )
    return sorted(files, key=lambda entry: entry["path"])


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "gpu-real")
    payload_root = os.path.join(root, "build", "gpu-real-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(stage, exist_ok=True)

    turnip_path = os.path.join(work, "turnip.json")
    turnip = json.load(open(turnip_path)) if os.path.exists(turnip_path) else {
        "status": "failed", "step": "unknown", "detail": "turnip.json was not produced"}
    turnip_built = turnip.get("status") == "built"
    dylib_src = os.path.join(work, TURNIP_DYLIB)
    if turnip_built and not os.path.exists(dylib_src):
        turnip_built = False
        turnip["status"] = "failed"
        turnip["detail"] = "status said built but the dylib copy is missing"

    architectures = {}
    payload_turnip: dict | None = None
    for arch in ARCHS:
        built = os.path.join(root, "build", arch, BUNDLE)
        if not os.path.isdir(built):
            fail(f"missing {built}; build the bundles first")
        destination = os.path.join(stage, arch, BUNDLE)
        os.makedirs(os.path.dirname(destination), exist_ok=True)
        shutil.copytree(built, destination, symlinks=True)
        executable = os.path.join(destination, PLUGIN)

        embedded_dylib = None
        if arch == "arm64" and turnip_built:
            # Reference order: dylib signed first, then the bundle, so the resource seal
            # covers the exact dylib bytes.
            embedded_dir = os.path.join(destination, TURNIP_DYLIB)
            shutil.copy2(dylib_src, embedded_dir)
            # The build script already signed it; a copy keeps a valid signature. Only
            # re-sign if that is not the case, so the bytes (and cdhash) stay identical.
            if not try_run("codesign", "--verify", "--strict", "--verbose=2", embedded_dir):
                run("codesign", "--force", "--sign", "-", "--pagesize", "4096",
                    "--identifier", "org.blu-sharky.turnip", "--timestamp=none", embedded_dir)
                run("codesign", "--verify", "--strict", "--verbose=2", embedded_dir)
            embedded_dylib = embedded_dir

        run("codesign", "--force", "--sign", "-", "--pagesize", "4096",
            "--identifier", "org.blu-sharky.NativeAdrenoMetal", "--timestamp=none",
            destination)
        run("codesign", "--verify", "--strict", "--verbose=2", destination)
        archs = run("lipo", "-archs", executable).strip()
        if archs != arch:
            fail(f"{arch}: lipo reports {archs!r}")
        with open(os.path.join(destination, "Info.plist"), "rb") as handle:
            info = plistlib.load(handle)
        versions = build_version(executable)
        if versions.get("minos") != DEPLOYMENT_TARGET:
            fail(f"{arch}: minos is {versions.get('minos')!r}")
        short, full = cdhashes(destination)
        entry = {
            "bundle": f"{arch}/{BUNDLE}",
            "cdhash": short,
            "cdhash_full": full,
            "sha256": {
                "executable": sha256_file(executable),
                "info_plist": sha256_file(os.path.join(destination, "Info.plist")),
            },
            "minos": versions.get("minos", ""),
            "sdk": versions.get("sdk", ""),
            "files": bundle_files(destination),
            "info_plist": {
                key: info.get(key)
                for key in ("CFBundleIdentifier", "CFBundleExecutable",
                            "CFBundlePackageType", "MinimumOSVersion",
                            "MetalPluginName", "MetalPluginClassName", "NSPrincipalClass",
                            "CFBundleSupportedPlatforms")
            },
        }
        if embedded_dylib:
            entry["turnip"] = {
                "dylib": f"{arch}/{BUNDLE}/{TURNIP_DYLIB}",
                "cdhash": cdhashes(embedded_dylib)[0],
                "sha256": sha256_file(embedded_dylib),
                "bytes": os.path.getsize(embedded_dylib),
                "minos": build_version(embedded_dylib).get("minos", ""),
                "sdk": build_version(embedded_dylib).get("sdk", ""),
            }
            if turnip.get("dylib_sha256") and turnip["dylib_sha256"] != entry["turnip"]["sha256"]:
                fail("embedded dylib sha256 does not match the build status")
        architectures[arch] = entry

    # Turnip / metal2vulkan sections of the manifest (honest about what is missing).
    if turnip_built:
        payload_turnip = dict(turnip)
        payload_turnip["embedded_in"] = f"arm64/{BUNDLE}/{TURNIP_DYLIB}"
        payload_turnip["arch"] = "arm64"
        payload_turnip["note"] = (
            "Turnip built with the official UniXNU recipe (Mesa pin + patches/mesa), "
            "retargeted from arm64-apple-ios17.0 to arm64-apple-ios16.5; arm64 only, so "
            "it is embedded in the arm64 bundle only.")
    else:
        payload_turnip = dict(turnip)
        payload_turnip["embedded_in"] = None
        payload_turnip["note"] = (
            "Turnip did not build in CI; see step/detail and logs/turnip.log. The "
            "bundles in this payload are the CI skeleton plugin without the Vulkan lib.")

    m2v_pins = {}
    pins_path = os.path.join(work, "work", "unixnu", M2V_PINS_REL)
    if os.path.exists(pins_path):
        try:
            pins = json.load(open(pins_path))
            m2v_pins = {
                "repository": pins.get("translator", {}).get("repository", ""),
                "commit": pins.get("translator", {}).get("commit", ""),
                "status": "not-built",
                "reason": (
                    "our plugin source does not call the metal2vulkan bridge yet; the "
                    "bridge needs the pinned Rust crate plus a rustup "
                    "aarch64-apple-ios target, so it is staged for the next increment"),
            }
        except (OSError, ValueError):
            m2v_pins = {}

    source = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (
            f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
            f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
    }
    manifest = {
        "format": 2,
        "kind": "real-plugin-attempt",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "name": PLUGIN,
        "bundle_name": BUNDLE,
        "metal_plugin_name": PLUGIN,
        "metal_plugin_class": CLASS_NAME,
        "ios_deployment_target": DEPLOYMENT_TARGET,
        "kernel_abi": {
            "version_selector": 0, "capabilities_selector": 1, "abi_version": 1,
            "reply_size": 32, "header": "NativeAdrenoMetalABI.h", "open_types": [0, 0x4147],
        },
        "source": source,
        "build": {
            "xcode": turnip.get("xcode", ""),
            "iphoneos_sdk": turnip.get("iphoneos_sdk", ""),
            "turnip_command": turnip.get("build_command", ""),
            "turnip_step": turnip.get("step", ""),
        },
        "architectures": architectures,
        "turnip": payload_turnip,
        "metal2vulkan": m2v_pins,
        "missing": [] if turnip_built else [{
            "component": "turnip (libvulkan_freedreno.dylib)",
            "step": turnip.get("step", ""),
            "detail": turnip.get("detail", ""),
            "log": "logs/turnip.log",
        }],
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhash_lines = ["# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)"]
    for arch in ARCHS:
        entry = architectures[arch]
        cdhash_lines.append(f"{arch}  {entry['cdhash']}  {entry['cdhash_full']}")
    if turnip_built:
        cdhash_lines.append(
            f"turnip  {payload_turnip.get('dylib_cdhash','')}  {payload_turnip.get('dylib_cdhash_full','')}")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhash_lines) + "\n")

    shutil.copy2(os.path.join(root, ".github", "addon", "NativeAdrenoMetalABI.h"),
                 os.path.join(stage, "NativeAdrenoMetalABI.h"))
    os.makedirs(os.path.join(stage, "logs"), exist_ok=True)
    for name in ("turnip.log",):
        source_log = os.path.join(work, "logs", name)
        if os.path.exists(source_log):
            shutil.copy2(source_log, os.path.join(stage, "logs", name))
    shutil.copy2(os.path.join(work, "pins.json"), os.path.join(stage, "pins.json"))
    with open(os.path.join(stage, "turnip.json"), "w", encoding="utf-8") as handle:
        json.dump(turnip, handle, indent=2)
        handle.write("\n")

    readme = [
        f"# {PLUGIN} real-plugin payload for iOS {DEPLOYMENT_TARGET}",
        "",
        "这个包是“真实 Metal 插件”CI 的产物：插件 bundle + Turnip（libvulkan_freedreno.dylib）",
        "的构建结果。Turnip 用官方 UniXNU 配方（Mesa pin + patches/mesa）构建；若构建失败，",
        "包内仍有两个 bundle 与失败证据（turnip.json、logs/turnip.log、manifest.missing）。",
        "",
        "## 内容",
        "",
        "    arm64/NativeAdrenoMetal.bundle        arm64 插件（Turnip 成功时内含 libvulkan_freedreno.dylib）",
        "    arm64e/NativeAdrenoMetal.bundle       arm64e 插件",
        "    manifest.json                         cdhash/sha256/arch/Turnip 状态/缺失项",
        "    cdhashes.txt                          AMFI 用的 CDHash 清单",
        "    pins.json                             Mesa/patches 的 pin",
        "    turnip.json                           Turnip 构建状态（step/detail/命令/依赖版本）",
        "    logs/turnip.log                       完整构建日志",
        "    NativeAdrenoMetalABI.h                插件↔内核 selector 0/1 约定",
        "    SHA256SUMS                            以上文件的 sha256",
        "",
        "## Turnip 状态",
        "",
        f"    status={turnip.get('status','failed')} step={turnip.get('step','')}",
        f"    {turnip.get('detail','')}",
        "",
        "成功时 dylib 在 arm64 bundle 内（4 KiB 页 ad-hoc 签名，bundle 最后签名）；",
        "失败时 manifest.missing 与 logs/turnip.log 给出缺的依赖与确切断言。",
        "",
        "## 校验",
        "",
        "    shasum -a 256 -c SHA256SUMS",
        "    codesign --verify --strict arm64/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict arm64e/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict arm64/NativeAdrenoMetal.bundle/libvulkan_freedreno.dylib",
        "",
    ]
    with open(os.path.join(stage, "UNPACK.md"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(readme))

    if not turnip_built:
        missing = [
            "# Turnip 未构建：缺失/失败项",
            "",
            f"- step: `{turnip.get('step','')}`",
            f"- detail: {turnip.get('detail','')}",
            f"- command: `{turnip.get('build_command','')}`",
            f"- log: `logs/turnip.log`（完整日志）",
            "",
            "## 复现",
            "",
            "```sh",
            f"# UniXNU {turnip.get('unixnu_commit','<commit>')} / Mesa {turnip.get('mesa_commit','<commit>')}",
            f"{turnip.get('build_command','python3 unixnu/scripts/build-turnip-darwin-ios16.py --target ios')}",
            "```",
            "",
            "## 已确认的输入",
            "",
            f"- Mesa: {turnip.get('mesa_repository_used') or turnip.get('mesa_mirror_pin','')} @ {turnip.get('mesa_commit','')} (tree pin {turnip.get('mesa_tree_pin','')})",
            f"- patches: {turnip.get('patches_applied','0')}/{turnip.get('patches_total','0')} applied",
            f"- target: {turnip.get('target_triple','')} (official ios triple is arm64-apple-ios17.0)",
            f"- tools: meson {turnip.get('meson_version','?')}, bison {turnip.get('bison','?')}, glslang {turnip.get('glslang','?')}",
            "",
        ]
        with open(os.path.join(stage, "MISSING-DEPS.md"), "w", encoding="utf-8") as handle:
            handle.write("\n".join(missing))

    sums = []
    for root_dir, _dirs, names in os.walk(stage):
        for name in sorted(names):
            path = os.path.join(root_dir, name)
            if os.path.basename(path) == "SHA256SUMS":
                continue
            sums.append(f"{sha256_file(path)}  {os.path.relpath(path, stage).replace(os.sep, '/')}")
    sums.sort(key=lambda line: line.split("  ", 1)[1])
    with open(os.path.join(stage, "SHA256SUMS"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(sums) + "\n")

    archive = os.path.join(payload_root, f"{VARIANT}.tar.gz")
    with tarfile.open(archive, "w:gz") as tar:
        tar.add(stage, arcname=VARIANT)
    archive_sha = sha256_file(archive)
    with open(archive + ".sha256", "w", encoding="utf-8") as handle:
        handle.write(f"{archive_sha}  {os.path.basename(archive)}\n")

    print(f"turnip status: {turnip.get('status')} (step {turnip.get('step','')})")
    for arch in ARCHS:
        print(f"{arch}: cdhash={architectures[arch]['cdhash']} "
              f"sha256={architectures[arch]['sha256']['executable']}")
    if turnip_built:
        print(f"turnip: cdhash={payload_turnip.get('dylib_cdhash')} "
              f"sha256={payload_turnip.get('dylib_sha256')} "
              f"minos={payload_turnip.get('dylib_minos')}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    print("PASS: real-plugin payload assembled" if turnip_built
          else "PARTIAL: payload assembled without Turnip; missing dependency recorded")
    return 0


if __name__ == "__main__":
    sys.exit(main())
