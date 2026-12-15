#!/usr/bin/env python3
"""Assemble the injected-backboardd payload from build/bbd.

Inputs (written by the gpu-bbd-ios16 workflow):
  build/bbd/inject-report.json      insertion details
  build/bbd/sign.json               signing outcome (entitlements or fallback) + errors
  build/bbd/backboardd              injected, signed binary (only if signing verified)
  build/bbd/entitlements.xml        original entitlements (when codesign could export them)
  build/bbd/otool-L.txt, otool-hv.txt, codesign-dvvv.txt, codesign-verify.txt
  build/bbd/entitlements.err.txt    extraction stderr

The binary is only put in the payload when codesign --verify --strict passed; a failed
signing produces a payload without backboardd and with SIGNING-FAILED.md, never a fake.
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

VARIANT = "NativeAdrenoMetal-bbd-ios16.5"
DYLD_PATH = "/System/Library/Extensions/libhackios-gl.dylib"


def fail(message: str):
    raise SystemExit(f"package-bbd: FAIL: {message}")


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def read_json(path: str, default):
    if not os.path.exists(path):
        return default
    try:
        return json.load(open(path, encoding="utf-8"))
    except (OSError, ValueError):
        return default


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "bbd")
    payload_root = os.path.join(root, "build", "bbd-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(stage, exist_ok=True)

    inject = read_json(os.path.join(work, "inject-report.json"), {})
    sign = read_json(os.path.join(work, "sign.json"),
                     {"status": "failed", "detail": "sign.json missing"})
    binary = os.path.join(work, "backboardd")
    signed_ok = False
    entry = {}
    otool_l = ""
    otool_hv = ""
    codesign_text = ""

    if sign.get("status") == "signed" and os.path.exists(binary):
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", binary],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("backboardd: codesign --verify failed in the package step")
        shutil.copy2(binary, os.path.join(stage, "backboardd"))
        staged = os.path.join(stage, "backboardd")
        detail = subprocess.run(["codesign", "-dvvv", staged], text=True, capture_output=True)
        codesign_text = detail.stdout + detail.stderr
        open(os.path.join(stage, "codesign-dvvv.txt"), "w", encoding="utf-8").write(codesign_text)
        short = re.search(r"^CDHash=([0-9a-f]+)$", codesign_text, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", codesign_text,
                         re.MULTILINE)
        links = subprocess.run(["otool", "-L", staged], text=True, capture_output=True)
        otool_l = links.stdout
        open(os.path.join(stage, "otool-L.txt"), "w", encoding="utf-8").write(otool_l)
        hv = subprocess.run(["otool", "-hv", staged], text=True, capture_output=True)
        otool_hv = hv.stdout
        open(os.path.join(stage, "otool-hv.txt"), "w", encoding="utf-8").write(otool_hv)
        if os.path.exists(os.path.join(work, "codesign-verify.txt")):
            shutil.copy2(os.path.join(work, "codesign-verify.txt"),
                         os.path.join(stage, "codesign-verify.txt"))
        required = inject.get("dylibs") or [DYLD_PATH]
        missing_dylibs = [dylib for dylib in required if dylib not in otool_l]
        if missing_dylibs:
            fail(f"otool -L of the signed backboardd does not list {missing_dylibs}")
        entry = {
            "file": "backboardd",
            "cdhash": short.group(1) if short else "",
            "cdhash_full": full.group(1) if full else "",
            "sha256": sha256_file(staged),
            "bytes": os.path.getsize(staged),
            "otool_l": [line.strip() for line in otool_l.splitlines() if line.strip()],
            "otool_hv": [line.strip() for line in otool_hv.splitlines() if line.strip()],
            "codesign_identifiers": {
                "identifier": re.search(r"^Identifier=(.+)$", codesign_text, re.MULTILINE).group(1).strip()
                if re.search(r"^Identifier=(.+)$", codesign_text, re.MULTILINE) else "",
                "signature": re.search(r"^Signature=(.+)$", codesign_text, re.MULTILINE).group(1).strip()
                if re.search(r"^Signature=(.+)$", codesign_text, re.MULTILINE) else "",
                "cdhash": short.group(1) if short else "",
            },
        }
        signed_ok = True

    ent_src = os.path.join(work, "entitlements.xml")
    ent_info = {"extracted": sign.get("entitlements_extracted", False),
                "extraction_error": sign.get("entitlements_error", ""),
                "embedded_in_signature": sign.get("entitlements_embedded", False),
                "mode": sign.get("entitlements_mode", "none")}
    if ent_info["extracted"] and os.path.exists(ent_src):
        shutil.copy2(ent_src, os.path.join(stage, "entitlements.xml"))
        ent_info["sha256"] = sha256_file(os.path.join(stage, "entitlements.xml"))
        ent_info["bytes"] = os.path.getsize(os.path.join(stage, "entitlements.xml"))
        ent_info["file"] = "entitlements.xml"
    if os.path.exists(os.path.join(work, "entitlements.err.txt")):
        shutil.copy2(os.path.join(work, "entitlements.err.txt"),
                     os.path.join(stage, "entitlements.err.txt"))

    for name in ("inject-report.json",):
        if os.path.exists(os.path.join(work, name)):
            shutil.copy2(os.path.join(work, name), os.path.join(stage, name))

    source = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
                    f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
    }
    manifest = {
        "format": 1,
        "kind": "backboardd-injected",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "source": source,
        "input": {
            "asset": ".github/assets/backboardd.bin",
            "sha256": inject.get("input_sha256", ""),
            "bytes": inject.get("input_size", 0),
        },
        "injection": {
            "inserted": inject.get("inserted", False),
            "already_present": inject.get("already_present", False),
            "dylib": inject.get("dylib", DYLD_PATH),
            "dylibs": inject.get("dylibs", [DYLD_PATH]),
            "insertions": inject.get("insertions", []),
            "cmd": "LC_LOAD_DYLIB (0xC)",
            "command_size": inject.get("new_command_size", 0),
            "insert_offset": inject.get("insert_offset", 0),
            "ncmds_before": inject.get("ncmds_before", 0),
            "ncmds_after": inject.get("ncmds_after", 0),
            "sizeofcmds_before": inject.get("sizeofcmds_before", 0),
            "sizeofcmds_after": inject.get("sizeofcmds_after", 0),
            "first_section_offset": inject.get("first_section_offset", 0),
            "header_padding_free": inject.get("header_padding_free", 0),
            "header_padding_left": inject.get("header_padding_left", 0),
        },
        "signing": {
            "status": sign.get("status", "failed"),
            "detail": sign.get("detail", ""),
            "identifier": "com.apple.backboardd",
            "ad_hoc": True,
            "pagesize": 4096,
            "entitlements_with_sign": sign.get("entitlements_with_sign", False),
            "entitlements_attempt_error": sign.get("entitlements_attempt_error", ""),
            "fallback_without_entitlements": sign.get("fallback_without_entitlements", False),
            "fallback_error": sign.get("fallback_error", ""),
        },
        "entitlements": ent_info,
        "backboardd": entry,
        "missing": [],
    }
    if not signed_ok:
        manifest["missing"].append({
            "component": "signed backboardd",
            "step": "sign",
            "detail": sign.get("detail", "signing failed"),
        })

    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        if signed_ok:
            handle.write("# entry  cdhash(20B, AMFI)  sha256  file\n")
            handle.write(f"backboardd  {entry['cdhash']}  {entry['sha256']}  backboardd\n")
        else:
            handle.write("# signing failed; no backboardd produced\n")

    notes = ["# 注入版 backboardd 说明", ""]
    if signed_ok:
        notes += [f"- 输入：`.github/assets/backboardd.bin` sha256 `{inject.get('input_sha256','')}`",
                  f"- 注入：在 offset {inject.get('insert_offset',0)} 追加 LC_LOAD_DYLIB "
                  f"`{inject.get('dylib', DYLD_PATH)}`（{inject.get('new_command_size',0)} 字节，"
                  f"ncmds {inject.get('ncmds_before',0)}→{inject.get('ncmds_after',0)}，"
                  f"sizeofcmds {inject.get('sizeofcmds_before',0)}→{inject.get('sizeofcmds_after',0)}，"
                  f"header padding 剩余 {inject.get('header_padding_left',0)} 字节）",
                  f"- 签名：ad-hoc，4 KiB 页，identifier `com.apple.backboardd`，"
                  f"entitlements 模式 `{sign.get('entitlements_mode','none')}`，"
                  f"cdhash `{entry['cdhash']}`，sha256 `{entry['sha256']}`",
                  "- 安装前提：注入版与原版 backboardd 同等受信任（owner trust / trust cache），",
                  "  并把 libhackios-gl.dylib、libhackios.dylib 与 libOSMesa.8.dylib 放到 /System/Library/Extensions/。"]
        if sign.get("fallback_without_entitlements"):
            notes += ["", f"**注意**：带 entitlements 的签名失败，artifact 里的是无 entitlements 版本：",
                      f"`{sign.get('entitlements_attempt_error','')}`"]
        if not ent_info["extracted"]:
            notes += ["", "**注意**：未能从原二进制导出 entitlements，原因："
                      f"`{ent_info['extraction_error']}`；注入版按 "
                      f"`{ent_info['mode']}` 签名。"]
    else:
        notes += [f"- 签名失败，未产出 backboardd：`{sign.get('detail','')}`"]
    open(os.path.join(stage, "README.md"), "w", encoding="utf-8").write("\n".join(notes) + "\n")

    if not signed_ok:
        open(os.path.join(stage, "SIGNING-FAILED.md"), "w", encoding="utf-8").write(
            f"# 签名失败，未产出注入版 backboardd\n\n- step: `sign`\n- detail: "
            f"{sign.get('detail','')}\n- entitlements 尝试错误: {sign.get('entitlements_attempt_error','')}\n")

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

    print(f"signing status: {sign.get('status')} mode={sign.get('entitlements_mode')}")
    if signed_ok:
        print(f"backboardd: cdhash={entry['cdhash']} sha256={entry['sha256']} bytes={entry['bytes']}")
        print("otool -L has " + ", ".join(inject.get("dylibs") or [DYLD_PATH]) + ": yes")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    print("PASS: injected backboardd payload assembled with cdhash and otool -L"
          if signed_ok else "PARTIAL: signing failed; payload carries the evidence only")
    return 0


if __name__ == "__main__":
    sys.exit(main())
