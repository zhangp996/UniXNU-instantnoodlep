#!/usr/bin/env python3
"""Assemble the ufs289 minimal SpringBoard display/activation inject payload.

Deliverables under build/sb-payload/NativeAdrenoMetal-sb-inject-ios16.5/:
  addons/libhackios-sb.dylib     arm64 iOS 16.5, install_name
                                 /System/Library/Extensions/libhackios-sb.dylib, 4 KiB ad-hoc
  manifest.json                  cdhash(full)/sha256/size/minos/sdk/otool/source checks
  cdhashes.txt, SHA256SUMS, otool-L.txt, otool-hv.txt, codesign-dvvv.txt, README.md, logs/
  NativeAdrenoMetal-sb-inject-ios16.5.tar.gz (+ .sha256)

Input: build/sb-inject (scripts/build-hackios-inject-sb-ci.sh). If the library was not built
or verified, the manifest "missing" list and MISSING-DEPS.md say so; no fake binary/hash.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time

VARIANT = "NativeAdrenoMetal-sb-inject-ios16.5"
PREFIX = "/System/Library/Extensions"
LIB = f"{PREFIX}/libhackios-sb.dylib"


def fail(message: str):
    raise SystemExit(f"package-sb-inject: FAIL: {message}")


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_json(path: str, default):
    if not os.path.exists(path):
        return default
    try:
        return json.load(open(path, encoding="utf-8"))
    except (OSError, ValueError):
        return default


def run(*command: str) -> str:
    result = subprocess.run(command, text=True, capture_output=True)
    return result.stdout + result.stderr


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "sb-inject")
    payload_root = os.path.join(root, "build", "sb-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    for sub in ("addons", "logs"):
        os.makedirs(os.path.join(stage, sub), exist_ok=True)

    meta = load_json(os.path.join(work, "out", "libhackios-sb.json"),
                     {"status": "failed", "step": "build", "detail": "build/sb-inject/out/libhackios-sb.json missing"})
    binary = os.path.join(work, "addons", "libhackios-sb.dylib")
    missing = []
    library: dict = {"status": "missing"}
    if meta.get("status") == "built" and os.path.exists(binary):
        staged = os.path.join(stage, "addons", "libhackios-sb.dylib")
        shutil.copy2(binary, staged)
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("libhackios-sb.dylib: codesign verify failed")
        detail = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
        ident = re.search(r"^Identifier=(.+)$", detail, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        hv_text = run("otool", "-hv", staged)
        ids = run("otool", "-D", staged).strip().splitlines()
        if len(ids) < 2 or ids[1].strip() != LIB:
            fail(f"libhackios-sb.dylib: install_name is {ids[1:] if len(ids) > 1 else '?'}, expected {LIB}")
        load = run("otool", "-l", staged)
        minos = re.search(r"^ +minos (\S+)", load, re.MULTILINE)
        sdk = re.search(r"^ +sdk (\S+)", load, re.MULTILINE)
        expected_sha = (meta.get("library") or {}).get("sha256", "")
        actual_sha = sha256_file(staged)
        if expected_sha and actual_sha != expected_sha:
            fail("libhackios-sb.dylib: sha256 does not match the build status")
        expected_cd = (meta.get("library") or {}).get("cdhash", "")
        if expected_cd and short and short.group(1) != expected_cd:
            fail("libhackios-sb.dylib: cdhash does not match the build status")
        for name, content in (("otool-L.txt", links_text), ("otool-hv.txt", hv_text),
                              ("codesign-dvvv.txt", detail)):
            open(os.path.join(stage, name), "w", encoding="utf-8").write(content)
        library = {
            "status": "built",
            "file": "addons/libhackios-sb.dylib",
            "on_device_path": LIB,
            "install_name": LIB,
            "identifier": ident.group(1).strip() if ident else (meta.get("library") or {}).get("identifier", ""),
            "ad_hoc": "Signature=adhoc" in detail,
            "pagesize": 4096,
            "cdhash": short.group(1) if short else "",
            "cdhash_full": full.group(1) if full else "",
            "sha256": actual_sha,
            "bytes": os.path.getsize(staged),
            "minos": minos.group(1) if minos else "",
            "sdk": sdk.group(1) if sdk else "",
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "otool_hv": [line.strip() for line in hv_text.splitlines() if line.strip()],
            "source_file": meta.get("source_file", ""),
            "source_sha256": meta.get("source_sha256", ""),
            "source_origin": meta.get("source_origin", ""),
            "source_checks": meta.get("source_checks", {}),
            "build_flags": meta.get("build_flags", ""),
            "build_command": meta.get("build_command", ""),
        }
    else:
        library = {"status": "missing", "detail": meta.get("detail", "not built")}
        missing.append({"component": "libhackios-sb.dylib",
                        "step": meta.get("step", "build"),
                        "detail": meta.get("detail", "not built"),
                        "log": "logs/inject.log"})

    for src_name, dst_name in ((os.path.join(work, "logs", "inject.log"), "inject.log"),
                               (os.path.join(work, "out", "libhackios-sb.json"), "libhackios-sb.json")):
        if os.path.exists(src_name):
            shutil.copy2(src_name, os.path.join(stage, "logs", dst_name))

    source_info = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
                    f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
    }
    manifest = {
        "format": 1,
        "kind": "sb-inject-real",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "target": "arm64-apple-ios16.5",
        "ios_deployment_target": "16.5",
        "install_prefix": PREFIX,
        "addon_dir": "addons/ -> /System/Library/Extensions/ (bindfs mount)",
        "source": source_info,
        "pins": {
            "source_file": meta.get("source_file", "scripts/hackios-inject-sb-v3.c"),
            "source_sha256": meta.get("source_sha256", ""),
            "upstream": "hackios userland inject_sb.c iOS 16.5 historical pin (display/activation minimal, v3/ufs292)",
            "hooks": {
                "SBLockdownManager -_setupActivationState": "0x1c4bc8dfcUL -> state=2 (logs CALLED prev=)",
                "SBSetupManager -_setSetupRequiredReason:": "0x1c4cdd3a4UL -> reason 0 (logs CALLED reason=)",
                "XBApplicationSnapshotManifestImpl +_outputFormatForSnapshot:": "0x1f1c91480UL -> 3 (JPEG) for opaque snapshots else 0 (PNG)",
                "UIScreen logs": "deferred to main queue at t+5s and t+10s (bounds/nativeBounds/scale, @try/@catch, mainScreen nil defense); constructor never calls UIScreen",
                "BSUIVibrancyEffectViewDisabled": "YES via CFPreferences (plain vibrancy fallback)",
                "unlock": "2 s then 1 s retry up to 120 attempts -> SBLockScreenManager unlockUIFromSource:withOptions: (source 24); autounlock=0 opts out",
            },
            "constructor_check": meta.get("constructor_check", {}),
            "excluded": ["HID/touch", "media", "cellular/status bar", "tweaks", "battery",
                         "poster switcher", "layer dump", "long-press hooks"],
            "ci_adaptations": meta.get("ci_adaptations", []),
        },
        "library": library,
        "missing": missing,
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhashes = ["# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)  sha256  file"]
    if library.get("status") == "built":
        cdhashes.append(f"libhackios-sb  {library['cdhash']}  {library['cdhash_full']}  "
                        f"{library['sha256']}  addons/libhackios-sb.dylib")
    else:
        cdhashes.append("# library not built; no cdhash")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhashes) + "\n")

    readme = [
        f"# {VARIANT} (ufs292: SpringBoard display/activation inject library v3)",
        "",
        "    addons/libhackios-sb.dylib   arm64 iOS 16.5, install_name",
        "                                 /System/Library/Extensions/libhackios-sb.dylib,",
        "                                 ad-hoc 4 KiB signed (identifier com.apple.SpringBoard)",
        "    manifest.json                cdhash(full)/sha256/size/minos/sdk/otool/hooks/checks",
        "    cdhashes.txt / SHA256SUMS / otool-L.txt / otool-hv.txt / codesign-dvvv.txt",
        "    logs/                        build log + libhackios-sb.json",
        "",
        "Hooks (only display/activation, v3):",
        "  - SBLockdownManager -_setupActivationState -> activation state = 2 (CALLED log)",
        "  - SBSetupManager -_setSetupRequiredReason: -> reason 0 (no setup assistant, CALLED log)",
        "  - XBApplicationSnapshotManifestImpl +_outputFormatForSnapshot: -> 3 (JPEG) for opaque",
        "    snapshots, else 0 (PNG)",
        "  - BSUIVibrancyEffectViewDisabled=YES (plain vibrancy fallback)",
        "  - constructor does only runtime hooks / CFPreferences / bootarg / dispatch_after;",
        "    UIScreen bounds/nativeBounds/scale and lock-screen state logs run on the main queue",
        "    at t+5s and t+10s under @try/@catch (mainScreen nil is logged and skipped)",
        "  - after 2 s: SBLockScreenManager unlockUIFromSource:withOptions: (source 24), retried",
        "    every 1 s up to 120 attempts; boot-arg autounlock=0 leaves the lock screen alone.",
        "No HID/touch, media, cellular/status bar, tweaks, battery or other hooks.",
        "",
        "On device: stage the dylib under /System/Library/Extensions (addon addons/), inject into",
        "SpringBoard via its launchd plist DYLD_INSERT_LIBRARIES (or LC_LOAD_DYLIB re-sign), append",
        "the cdhash to owner trust, and allow SpringBoard under the exact launch constraint",
        "(hackios-gles=1).",
        "",
    ]
    with open(os.path.join(stage, "README.md"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(readme))

    if missing:
        lines = ["# 缺失/未构建项（CI 明确记录，不是伪造）", ""]
        for item in missing:
            lines += [f"- **{item['component']}**  step=`{item['step']}`", f"  - {item['detail']}",
                      f"  - log: `{item['log']}`"]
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

    if library.get("status") == "built":
        print(f"libhackios-sb: cdhash={library['cdhash']} full={library['cdhash_full']} "
              f"sha256={library['sha256']} bytes={library['bytes']} minos={library['minos']} "
              f"id={library['install_name']} identifier={library['identifier']}")
        print(f"otool_l: {library['otool_l']}")
    else:
        print(f"libhackios-sb: MISSING ({library.get('detail')})")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    print("PASS: SpringBoard minimal inject payload assembled with cdhash and otool -L"
          if library.get("status") == "built"
          else "PARTIAL: payload assembled without the library; see MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
