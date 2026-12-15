#!/usr/bin/env python3
"""Assemble the ufs290 SpringBoard inject payload (re-signed injected SpringBoard).

Deliverables under build/springboard-payload/NativeAdrenoMetal-springboard-inject-ios16.5/:
  springboard/SpringBoard                      re-signed injected copy (LC_LOAD_DYLIB
                                               /System/Library/Extensions/libhackios-sb.dylib,
                                               ad-hoc 4 KiB, identifier com.apple.SpringBoard)
  springboard/SpringBoard.entitlements.plist   original entitlements (when extracted)
  manifest.json                                cdhash(full)/sha256/size/otool -L/hv,
                                               entitlements summary, SpringBoard.injected
                                               verification info
  cdhashes.txt (full), SHA256SUMS, otool-L.txt, otool-hv.txt, codesign-dvvv.txt,
  README.md, logs/ (inject.log, sign.json, inputs.json)
  NativeAdrenoMetal-springboard-inject-ios16.5.tar.gz (+ .sha256)

Input: build/springboard (scripts/build-springboard-inject-ci.sh). A failed signing or
verification leaves "missing" entries and MISSING-DEPS.md, never a fake binary or hash.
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

VARIANT = "NativeAdrenoMetal-springboard-inject-ios16.5"
EXPECT_DYLIB = "/System/Library/Extensions/libhackios-sb.dylib"


def fail(message: str):
    raise SystemExit(f"package-springboard: FAIL: {message}")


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
    work = os.path.join(root, "build", "springboard")
    payload_root = os.path.join(root, "build", "springboard-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    for sub in ("springboard", "logs"):
        os.makedirs(os.path.join(stage, sub), exist_ok=True)

    sign = load_json(os.path.join(work, "sign.json"),
                     {"status": "failed", "step": "build", "detail": "build/springboard/sign.json missing"})
    inputs = load_json(os.path.join(work, "inputs.json"), {})
    missing = []
    sb_entry: dict = {"status": "missing"}
    signing = dict(sign.get("signing") or {})

    source_binary = os.path.join(work, "springboard", "SpringBoard")
    if sign.get("status") == "signed" and signing.get("status") == "signed" and os.path.exists(source_binary):
        staged = os.path.join(stage, "springboard", "SpringBoard")
        shutil.copy2(source_binary, staged)
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("springboard/SpringBoard: codesign verify failed")
        detail = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
        ident = re.search(r"^Identifier=(.+)$", detail, re.MULTILINE)
        sig = re.search(r"^Signature=(.+)$", detail, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        hv_text = run("otool", "-hv", staged)
        load = run("otool", "-l", staged)
        minos = re.search(r"^ +minos (\S+)", load, re.MULTILINE)
        sdk = re.search(r"^ +sdk (\S+)", load, re.MULTILINE)
        if EXPECT_DYLIB not in links_text:
            fail(f"springboard/SpringBoard: otool -L does not list {EXPECT_DYLIB}")
        m = re.search(r"MH_MAGIC_64\s+\S+\s+\S+\s+\S+\s+\S+\s+(\d+)\s+(\d+)", hv_text)
        if not m or int(m.group(1)) != 22 or int(m.group(2)) != 1408:
            fail(f"springboard/SpringBoard: otool -hv is not ncmds 22 / sizeofcmds 1408: {hv_text}")
        reported = sign.get("springboard") or {}
        if reported.get("sha256") and reported["sha256"] != sha256_file(staged):
            fail("springboard/SpringBoard: sha256 does not match the signing status")
        for name, content in (("otool-L.txt", links_text), ("otool-hv.txt", hv_text),
                              ("codesign-dvvv.txt", detail)):
            open(os.path.join(stage, name), "w", encoding="utf-8").write(content)
        ent_src = os.path.join(work, "SpringBoard.entitlements.plist")
        ent_file = None
        if os.path.exists(ent_src):
            shutil.copy2(ent_src, os.path.join(stage, "springboard", "SpringBoard.entitlements.plist"))
            ent_file = "springboard/SpringBoard.entitlements.plist"
        sb_entry = {
            "status": "built",
            "file": "springboard/SpringBoard",
            "on_device_path": "/System/Library/CoreServices/SpringBoard.app/SpringBoard",
            "cdhash": short.group(1) if short else "",
            "cdhash_full": full.group(1) if full else "",
            "sha256": sha256_file(staged),
            "bytes": os.path.getsize(staged),
            "identifier": ident.group(1).strip() if ident else "",
            "signature": sig.group(1).strip() if sig else "",
            "ad_hoc": bool(sig and sig.group(1).strip() == "adhoc"),
            "pagesize": 4096,
            "ncmds": int(m.group(1)),
            "sizeofcmds": int(m.group(2)),
            "minos": minos.group(1) if minos else "",
            "sdk": sdk.group(1) if sdk else "",
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "otool_hv": [line.strip() for line in hv_text.splitlines() if line.strip()],
            "lc_load_dylib": EXPECT_DYLIB,
            "lc_load_dylib_present": True,
        }
    else:
        sb_entry = {"status": "missing", "detail": sign.get("detail", "not signed")}
        missing.append({"component": "springboard/SpringBoard (re-signed)",
                        "step": sign.get("step", "sign"),
                        "detail": sign.get("detail", "not signed"),
                        "log": "logs/inject.log"})

    for src, dst in ((os.path.join(work, "logs", "inject.log"), "inject.log"),
                     (os.path.join(work, "sign.json"), "sign.json"),
                     (os.path.join(work, "inputs.json"), "inputs.json")):
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(stage, "logs", dst))

    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        pass  # placeholder so the write below is a single JSON document

    manifest = {
        "format": 1,
        "kind": "springboard-inject-real",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "target": "arm64-apple-ios16.5",
        "ios_deployment_target": "16.5",
        "source": {
            "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
            "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
            "commit": os.environ.get("GITHUB_SHA", "local"),
            "run": os.environ.get("GITHUB_RUN_ID", "local"),
            "run_url": (f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
                        f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
        },
        "inputs": {
            "original": {
                "asset": ".github/assets/springboard/SpringBoard.bin",
                "sha256": (inputs.get("original") or {}).get("sha256", sign.get("original", {}).get("sha256", "")),
                "bytes": (inputs.get("original") or {}).get("bytes", sign.get("original", {}).get("bytes", "")),
                "ncmds": (inputs.get("original") or {}).get("ncmds", 21),
                "sizeofcmds": (inputs.get("original") or {}).get("sizeofcmds", 1336),
                "header_end": (inputs.get("original") or {}).get("header_end", 1368),
                "first_section_offset": (inputs.get("original") or {}).get("first_section_offset", 0x3FA8),
            },
            "injected": {
                "asset": ".github/assets/springboard/SpringBoard.injected",
                "sha256": (inputs.get("injected") or {}).get("sha256", sign.get("injected", {}).get("sha256", "")),
                "bytes": (inputs.get("injected") or {}).get("bytes", sign.get("injected", {}).get("bytes", "")),
                "ncmds": (inputs.get("injected") or {}).get("ncmds", 22),
                "sizeofcmds": (inputs.get("injected") or {}).get("sizeofcmds", 1408),
                "header_end": (inputs.get("injected") or {}).get("header_end", 1440),
                "first_section_offset": (inputs.get("injected") or {}).get("first_section_offset", 0x3FA8),
                "lc_load_dylib": EXPECT_DYLIB,
                "lc_load_dylib_present": EXPECT_DYLIB in ((inputs.get("injected") or {}).get("dylibs") or []),
            },
            "verification": inputs.get("verification", {}),
            "verified": inputs.get("ok", False),
        },
        "signing": {
            "status": signing.get("status", "failed"),
            "detail": signing.get("detail", sign.get("detail", "")),
            "identifier": signing.get("identifier", "com.apple.SpringBoard"),
            "ad_hoc": signing.get("ad_hoc", False),
            "pagesize": 4096,
            "entitlements_extracted": signing.get("entitlements_extracted", False),
            "entitlements_keys": signing.get("entitlements_keys", ""),
            "entitlements_sha256": signing.get("entitlements_sha256", ""),
            "entitlements_bytes": signing.get("entitlements_bytes", ""),
            "entitlements_mode": signing.get("entitlements_mode", "none"),
            "entitlements_embedded": signing.get("entitlements_embedded", False),
            "entitlements_roundtrip_equal": signing.get("entitlements_roundtrip_equal", None),
            "entitlements_attempt_error": signing.get("entitlements_attempt_error", ""),
            "fallback_without_entitlements": signing.get("fallback_without_entitlements", False),
            "fallback_error": signing.get("fallback_error", ""),
            "entitlements_file": ("springboard/SpringBoard.entitlements.plist"
                                  if os.path.exists(os.path.join(stage, "springboard",
                                                                 "SpringBoard.entitlements.plist")) else ""),
        },
        "springboard": sb_entry,
        "missing": missing,
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhashes = ["# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)  sha256  file"]
    if sb_entry.get("status") == "built":
        cdhashes.append(f"SpringBoard  {sb_entry['cdhash']}  {sb_entry['cdhash_full']}  "
                        f"{sb_entry['sha256']}  springboard/SpringBoard")
    else:
        cdhashes.append("# not re-signed; no cdhash")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhashes) + "\n")

    readme = [
        f"# {VARIANT} (ufs290: re-signed injected SpringBoard)",
        "",
        "    springboard/SpringBoard                    LC_LOAD_DYLIB",
        "                                               /System/Library/Extensions/libhackios-sb.dylib,",
        "                                               ad-hoc 4 KiB signed, identifier com.apple.SpringBoard",
        "    springboard/SpringBoard.entitlements.plist original entitlements (when extracted)",
        "    manifest.json                              cdhash(full)/sha256/size/otool -L/-hv,",
        "                                               entitlements summary, input verification",
        "    cdhashes.txt / SHA256SUMS / otool-L.txt / otool-hv.txt / codesign-dvvv.txt",
        "    logs/                                      inject.log, sign.json, inputs.json",
        "",
        "Inputs (pinned): SpringBoard.bin sha256 7926a1ba... (ncmds 21, sizeofcmds 1336,",
        "header_end 1368), SpringBoard.injected sha256 2ed047e2... (ncmds 22, sizeofcmds 1408,",
        "LC_LOAD_DYLIB libhackios-sb.dylib, 72 header-padding bytes inserted, sections unchanged).",
        "",
        "On device: place as /System/Library/CoreServices/SpringBoard.app/SpringBoard (union overlay),",
        "append the cdhash to owner trust, and keep the SpringBoard launch allow; libhackios-sb.dylib",
        "must be in /System/Library/Extensions.",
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

    if sb_entry.get("status") == "built":
        print(f"SpringBoard: cdhash={sb_entry['cdhash']} full={sb_entry['cdhash_full']} "
              f"sha256={sb_entry['sha256']} bytes={sb_entry['bytes']} "
              f"identifier={sb_entry['identifier']} ent_mode={signing.get('entitlements_mode')} "
              f"ent_keys={signing.get('entitlements_keys')} roundtrip={signing.get('entitlements_roundtrip_equal')}")
        print(f"otool -L has {EXPECT_DYLIB}: yes; ncmds={sb_entry['ncmds']} sizeofcmds={sb_entry['sizeofcmds']}")
    else:
        print(f"SpringBoard: MISSING ({sb_entry.get('detail')})")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    print("PASS: re-signed SpringBoard payload assembled with full cdhash and otool -L"
          if sb_entry.get("status") == "built"
          else "PARTIAL: payload assembled without the re-signed SpringBoard; see MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
