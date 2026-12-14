#!/usr/bin/env python3
"""Assemble the real-plugin payload: plugin bundles + Turnip dylibs + metal2vulkan archive.

Inputs (written by this workflow in the same checkout):
  build/arm64/NativeAdrenoMetal.bundle        plugin (bridge-linked when that worked)
  build/arm64e/NativeAdrenoMetal.bundle       plugin
  build/gpu-real/turnip.json                  per-slice Turnip status and hashes
  build/gpu-real/libvulkan_freedreno-<arch>.dylib
  build/gpu-real/m2v.json                     metal2vulkan bridge status
  build/gpu-real/libadreno_metal_bridge.a     when the bridge built
  build/gpu-real/bridge-link.json             whether the bridge was linked into the plugin
  build/gpu-real/logs/*.log, pins.json

Every arch's dylib is embedded in that arch's bundle (signed before the bundle, reference
order). The bridge archive travels in addons/ as a static archive; the plugin logs its
absence or runs the bridge self-test. Missing pieces are listed in manifest.missing and
MISSING-DEPS.md -- no component is ever reported built without an artifact.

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
BRIDGE_ARCHIVE = "libadreno_metal_bridge.a"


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
            files.append({"path": os.path.relpath(path, bundle).replace(os.sep, "/"),
                          "size": os.path.getsize(path)})
    return sorted(files, key=lambda entry: entry["path"])


def load(path: str) -> dict:
    if not os.path.exists(path):
        return {"status": "failed", "step": "missing", "detail": f"{os.path.basename(path)} missing"}
    try:
        return json.load(open(path, encoding="utf-8"))
    except (OSError, ValueError):
        return {"status": "failed", "step": "unreadable", "detail": f"{path} is not JSON"}


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "gpu-real")
    payload_root = os.path.join(root, "build", "gpu-real-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(stage, exist_ok=True)

    turnip = load(os.path.join(work, "turnip.json"))
    m2v = load(os.path.join(work, "m2v.json"))
    bridge_link = load(os.path.join(work, "bridge-link.json"))
    slices = turnip.get("slices", {}) if isinstance(turnip.get("slices"), dict) else {}

    architectures = {}
    missing = []
    for arch in ARCHS:
        built = os.path.join(root, "build", arch, BUNDLE)
        if not os.path.isdir(built):
            fail(f"missing {built}; build the bundles first")
        destination = os.path.join(stage, arch, BUNDLE)
        os.makedirs(os.path.dirname(destination), exist_ok=True)
        shutil.copytree(built, destination, symlinks=True)
        executable = os.path.join(destination, PLUGIN)

        slice_info = slices.get(arch, {})
        dylib_src = os.path.join(work, f"libvulkan_freedreno-{arch}.dylib")
        embedded = None
        if slice_info.get("status") == "built" and os.path.exists(dylib_src):
            embedded = os.path.join(destination, TURNIP_DYLIB)
            shutil.copy2(dylib_src, embedded)
            if not try_run("codesign", "--verify", "--strict", "--verbose=2", embedded):
                run("codesign", "--force", "--sign", "-", "--pagesize", "4096",
                    "--identifier", "org.blu-sharky.turnip", "--timestamp=none", embedded)
                run("codesign", "--verify", "--strict", "--verbose=2", embedded)
        elif arch == "arm64":
            missing.append({"component": f"turnip dylib ({arch})",
                            "step": turnip.get("step", ""),
                            "detail": turnip.get("detail", "dylib not produced"),
                            "log": "logs/turnip.log"})
        else:
            missing.append({"component": f"turnip dylib ({arch})",
                            "step": slice_info.get("step", turnip.get("step", "")),
                            "detail": slice_info.get("detail", "dylib not produced"),
                            "log": slice_info.get("log", "logs/turnip.log")})

        run("codesign", "--force", "--sign", "-", "--pagesize", "4096",
            "--identifier", "org.blu-sharky.NativeAdrenoMetal", "--timestamp=none", destination)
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
            "sha256": {"executable": sha256_file(executable),
                       "info_plist": sha256_file(os.path.join(destination, "Info.plist"))},
            "minos": versions.get("minos", ""),
            "sdk": versions.get("sdk", ""),
            "files": bundle_files(destination),
            "info_plist": {
                key: info.get(key)
                for key in ("CFBundleIdentifier", "CFBundleExecutable", "CFBundlePackageType",
                            "MinimumOSVersion", "MetalPluginName", "MetalPluginClassName",
                            "NSPrincipalClass", "CFBundleSupportedPlatforms")
            },
        }
        if embedded:
            entry["turnip"] = {
                "dylib": f"{arch}/{BUNDLE}/{TURNIP_DYLIB}",
                "cdhash": cdhashes(embedded)[0],
                "sha256": sha256_file(embedded),
                "bytes": os.path.getsize(embedded),
                "minos": build_version(embedded).get("minos", ""),
                "sdk": build_version(embedded).get("sdk", ""),
            }
            if slice_info.get("sha256") and slice_info["sha256"] != entry["turnip"]["sha256"]:
                fail(f"{arch}: embedded dylib sha256 does not match the slice status")
        architectures[arch] = entry

    # metal2vulkan bridge: static archive under addons/ plus the link status of the plugin.
    m2v_entry = dict(m2v)
    archive_src = os.path.join(work, BRIDGE_ARCHIVE)
    if m2v.get("status") == "built" and os.path.exists(archive_src):
        os.makedirs(os.path.join(stage, "addons"), exist_ok=True)
        archive_dst = os.path.join(stage, "addons", BRIDGE_ARCHIVE)
        shutil.copy2(archive_src, archive_dst)
        m2v_entry.update({
            "archive": f"addons/{BRIDGE_ARCHIVE}",
            "sha256": sha256_file(archive_dst),
            "bytes": os.path.getsize(archive_dst),
            "linked_into_plugin": bridge_link,
            "note": ("Built with the official build-adreno-metal-bridge.py recipe "
                     "(Rust + aarch64-apple-ios, pinned metal2vulkan, iOS deployment target "
                     "retargeted 17.0 -> 16.5). The archive is shipped in addons/ and "
                     "force-loaded into the arm64 bundle when the link succeeded."),
        })
        if bridge_link.get("status") != "linked":
            missing.append({"component": "metal2vulkan bridge link into the plugin",
                            "step": "bridge-link",
                            "detail": bridge_link.get("detail", ""),
                            "log": "logs/bridge-link.log"})
    else:
        m2v_entry["missing"] = True
        missing.append({"component": "metal2vulkan bridge archive",
                        "step": m2v.get("step", ""),
                        "detail": m2v.get("detail", "archive not produced"),
                        "log": "logs/m2v.log"})

    # in2020-unlock: the finite SpringBoardServices unlock request from the odin recipe.
    unlock_dir = os.path.join(root, "build", "unlock")
    unlock_entry = None
    unlock_manifest = os.path.join(unlock_dir, "addon-manifest.json")
    unlock_binary = os.path.join(unlock_dir, "bin", "in2020-unlock")
    unlock_plist = os.path.join(unlock_dir, "daemons", "org.blu-sharky.in2020-unlock.plist")
    if os.path.exists(unlock_manifest) and os.path.exists(unlock_binary):
        built_unlock = load(unlock_manifest)
        os.makedirs(os.path.join(stage, "bin"), exist_ok=True)
        os.makedirs(os.path.join(stage, "daemons"), exist_ok=True)
        shutil.copy2(unlock_binary, os.path.join(stage, "bin", "in2020-unlock"))
        shutil.copy2(unlock_plist, os.path.join(stage, "daemons",
                                                "org.blu-sharky.in2020-unlock.plist"))
        staged_bin = os.path.join(stage, "bin", "in2020-unlock")
        run("codesign", "--verify", "--strict", "--verbose=2", staged_bin)
        if run("lipo", "-archs", staged_bin).strip() != "arm64":
            fail("unlock: lipo reports the wrong architecture")
        versions = build_version(staged_bin)
        if versions.get("minos") != DEPLOYMENT_TARGET:
            fail(f"unlock: minos is {versions.get('minos')!r}")
        short, full = cdhashes(staged_bin)
        unlock_entry = {
            "binary": "bin/in2020-unlock",
            "daemon_plist": "daemons/org.blu-sharky.in2020-unlock.plist",
            "label": "org.blu-sharky.in2020-unlock",
            "program": "/private/var/ngpu/bin/in2020-unlock",
            "cdhash": short,
            "cdhash_full": full,
            "sha256": {
                "executable": sha256_file(staged_bin),
                "daemon_plist": sha256_file(
                    os.path.join(stage, "daemons", "org.blu-sharky.in2020-unlock.plist")),
            },
            "bytes": os.path.getsize(staged_bin),
            "minos": versions.get("minos", ""),
            "sdk": versions.get("sdk", ""),
        }
        if built_unlock.get("cdhash") and built_unlock["cdhash"] != short:
            fail("unlock: CDHash does not match the build manifest")
    else:
        missing.append({"component": "in2020-unlock helper",
                        "step": "build-unlock",
                        "detail": "build/unlock/addon-manifest.json missing",
                        "log": "build.log"})

    turnip_entry = dict(turnip)
    turnip_entry["slices"] = slices
    turnip_entry["built_slices"] = sorted(a for a, s in slices.items() if s.get("status") == "built")

    source = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
                    f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
    }
    manifest = {
        "format": 3,
        "kind": "real-plugin",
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
            "bridge_command": m2v.get("build_command", ""),
        },
        "architectures": architectures,
        "turnip": turnip_entry,
        "metal2vulkan": m2v_entry,
        "unlock": unlock_entry,
        "missing": missing,
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhash_lines = ["# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)"]
    for arch in ARCHS:
        entry = architectures[arch]
        cdhash_lines.append(f"{arch}  {entry['cdhash']}  {entry['cdhash_full']}")
        if "turnip" in entry:
            cdhash_lines.append(
                f"turnip-{arch}  {entry['turnip']['cdhash']}  {cdhashes(os.path.join(stage, entry['turnip']['dylib']))[1]}")
    if os.path.exists(os.path.join(stage, "addons", BRIDGE_ARCHIVE)):
        cdhash_lines.append(f"metal2vulkan  (static archive, sha256 {m2v_entry['sha256']})")
    if unlock_entry:
        cdhash_lines.append(f"unlock  {unlock_entry['cdhash']}  {unlock_entry['cdhash_full']}")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhash_lines) + "\n")

    shutil.copy2(os.path.join(root, ".github", "addon", "NativeAdrenoMetalABI.h"),
                 os.path.join(stage, "NativeAdrenoMetalABI.h"))
    os.makedirs(os.path.join(stage, "logs"), exist_ok=True)
    for name in os.listdir(os.path.join(work, "logs")):
        source_log = os.path.join(work, "logs", name)
        if os.path.isfile(source_log):
            shutil.copy2(source_log, os.path.join(stage, "logs", name))
    for name in ("pins.json", "turnip.json", "m2v.json", "bridge-link.json"):
        source_meta = os.path.join(work, name)
        if os.path.exists(source_meta):
            shutil.copy2(source_meta, os.path.join(stage, name))

    readme = [
        f"# {PLUGIN} real-plugin payload for iOS {DEPLOYMENT_TARGET}",
        "",
        "插件 bundle + Turnip（每架构一份）+ metal2vulkan 桥（静态库/可选链接）的 CI 产物。",
        "明细看 manifest.json：turnip.slices、metal2vulkan、missing、每项 cdhash/sha256。",
        "",
        "## 内容",
        "",
        "    arm64/NativeAdrenoMetal.bundle        arm64 插件（Turnip 构建成功时内含 libvulkan_freedreno.dylib）",
        "    arm64e/NativeAdrenoMetal.bundle       arm64e 插件（同上）",
        "    addons/libadreno_metal_bridge.a       metal2vulkan 桥静态库（构建成功时）",
        "    bin/in2020-unlock                     SpringBoardServices 解锁请求 helper",
        "    daemons/org.blu-sharky.in2020-unlock.plist  它的 launchd job（RunAtLoad）",
        "    manifest.json                         cdhash/sha256/arch/Turnip 切片/桥状态/缺失项",
        "    cdhashes.txt                          AMFI 用的 CDHash 清单",
        "    turnip.json / m2v.json / bridge-link.json  各阶段状态",
        "    pins.json                             Mesa/metal2vulkan 的 pin",
        "    logs/                                 完整构建日志",
        "    NativeAdrenoMetalABI.h                插件↔内核 selector 0/1 约定",
        "    SHA256SUMS                            以上文件的 sha256",
        "",
        "## 校验",
        "",
        "    shasum -a 256 -c SHA256SUMS",
        "    codesign --verify --strict arm64/NativeAdrenoMetal.bundle",
        "    codesign --verify --strict arm64e/NativeAdrenoMetal.bundle",
        "",
    ]
    with open(os.path.join(stage, "UNPACK.md"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(readme))

    if missing:
        lines = ["# 缺失/未链接项（CI 明确记录，不是伪造）", ""]
        for item in missing:
            lines += [f"- **{item['component']}**  step=`{item['step']}`",
                      f"  - {item['detail']}", f"  - log: `{item['log']}`"]
        with open(os.path.join(stage, "MISSING-DEPS.md"), "w", encoding="utf-8") as handle:
            handle.write("\n".join(lines) + "\n")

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

    print(f"turnip status: {turnip.get('status')} slices={turnip_entry['built_slices']}")
    print(f"metal2vulkan status: {m2v.get('status')} link={bridge_link.get('status')}")
    for arch in ARCHS:
        print(f"{arch}: cdhash={architectures[arch]['cdhash']} "
              f"sha256={architectures[arch]['sha256']['executable']}")
        if "turnip" in architectures[arch]:
            print(f"turnip-{arch}: cdhash={architectures[arch]['turnip']['cdhash']} "
                  f"sha256={architectures[arch]['turnip']['sha256']}")
    if os.path.exists(os.path.join(stage, "addons", BRIDGE_ARCHIVE)):
        print(f"metal2vulkan: sha256={m2v_entry['sha256']} bytes={m2v_entry['bytes']}")
    if unlock_entry:
        print(f"unlock: cdhash={unlock_entry['cdhash']} sha256={unlock_entry['sha256']['executable']}")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    complete = (not missing and all("turnip" in architectures[a] for a in ARCHS)
                and m2v.get("status") == "built")
    print("PASS: real-plugin payload assembled" if complete
          else "PARTIAL: payload assembled; missing pieces are listed in MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
