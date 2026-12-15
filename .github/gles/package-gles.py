#!/usr/bin/env python3
"""Assemble the GLES payload for iOS 16.5: OSMesa + libhackios-gl + injected backboardd.

Layout (install prefix /System/Library/Extensions, which the addon's addons/ directory is
bindfs-mounted onto):

  addons/libOSMesa.8.dylib        install_name /System/Library/Extensions/libOSMesa.8.dylib
  addons/libhackios-gl.dylib      install_name /System/Library/Extensions/libhackios-gl.dylib,
                                  LC_LOAD_DYLIB /System/Library/Extensions/libOSMesa.8.dylib
  backboardd/backboardd           original backboardd + LC_LOAD_DYLIB
                                  /System/Library/Extensions/libhackios-gl.dylib, ad-hoc
                                  re-signed with its 74 original entitlements
  backboardd/entitlements.xml     the exported original entitlements
  manifest.json                   cdhash/sha256/install_name/otool -L for all three
  logs/, cdhashes.txt, SHA256SUMS, README.md

Inputs: build/gles (build-gles.sh) and build/bbd (inject_dylib.py + sign_bbd.py).
Anything not actually built/signed is listed under "missing" and MISSING-DEPS.md; no
fabricated binary or hash is ever written.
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

VARIANT = "NativeAdrenoMetal-gles-ios16.5"
DEPLOYMENT_TARGET = "16.5"
PREFIX = "/System/Library/Extensions"
LIB_OSMESA = f"{PREFIX}/libOSMesa.8.dylib"
LIB_HACKIOS = f"{PREFIX}/libhackios-gl.dylib"
LIB_HACKIOS_GPU = f"{PREFIX}/libhackios.dylib"
OLD_PREFIX = "/private/var/ngpu/lib"


def fail(message: str):
    raise SystemExit(f"package-gles: FAIL: {message}")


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


def first_token_lines(text: str) -> list[str]:
    return [line.strip().split(" ")[0] for line in text.splitlines()[1:] if line.strip()]


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "gles")
    out = os.path.join(work, "out")
    bbd_work = os.path.join(root, "build", "bbd")
    payload_root = os.path.join(root, "build", "gles-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "addons"), exist_ok=True)
    os.makedirs(os.path.join(stage, "logs"), exist_ok=True)

    status_path = os.path.join(work, "status.json")
    status = {"status": "failed", "step": "build", "detail": "status.json missing"}
    if os.path.exists(status_path):
        status = load_json(status_path, status)

    missing = []
    deliverables = {}
    for key, filename, expected_id, identifier in (
        ("osmesa", "libOSMesa.8.dylib", LIB_OSMESA, "org.blu-sharky.osmesa"),
        ("eagl", "libhackios-gl.dylib", LIB_HACKIOS, "org.blu-sharky.hackios-gl"),
    ):
        entry = dict(status.get(key) or {})
        source = os.path.join(out, filename)
        if entry.get("status") == "built" and os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, "addons", filename))
            staged = os.path.join(stage, "addons", filename)
            verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                    text=True, capture_output=True)
            if verify.returncode != 0:
                fail(f"{filename}: codesign verify failed")
            detail_text = run("codesign", "-dvvv", staged)
            short = re.search(r"^CDHash=([0-9a-f]+)$", detail_text, re.MULTILINE)
            full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail_text,
                             re.MULTILINE)
            load = run("otool", "-l", staged)
            minos = re.search(r"^ +minos (\S+)", load, re.MULTILINE)
            sdk = re.search(r"^ +sdk (\S+)", load, re.MULTILINE)
            links_text = run("otool", "-L", staged)
            links = first_token_lines(links_text)
            install_name = run("otool", "-D", staged).strip().splitlines()
            if len(install_name) < 2 or install_name[1].strip() != expected_id:
                fail(f"{filename}: install_name is {install_name[1:] if len(install_name) > 1 else '?'}, "
                     f"expected {expected_id}")
            if expected_id not in links:
                fail(f"{filename}: otool -L does not contain {expected_id}")
            if key == "eagl" and LIB_OSMESA not in links:
                fail(f"libhackios-gl.dylib: otool -L does not depend on {LIB_OSMESA} "
                     f"(linked: {links})")
            entry.update({
                "file": f"addons/{filename}",
                "on_device_path": expected_id,
                "identifier": identifier,
                "cdhash": short.group(1) if short else entry.get("cdhash", ""),
                "cdhash_full": full.group(1) if full else "",
                "sha256": sha256_file(staged),
                "bytes": os.path.getsize(staged),
                "minos": minos.group(1) if minos else entry.get("minos", ""),
                "sdk": sdk.group(1) if sdk else entry.get("sdk", ""),
                "install_name": expected_id,
                "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
                "linked": links,
                "otool_l_checked": True,
            })
            if status.get(key, {}).get("sha256") and entry["sha256"] != status[key]["sha256"]:
                fail(f"{filename}: sha256 does not match the build status")
            deliverables[key] = entry
        else:
            deliverables[key] = entry
            missing.append({
                "component": filename,
                "step": entry.get("step", status.get("step", "")),
                "detail": entry.get("detail", status.get("detail", "not built")),
                "log": "logs/gles.log",
            })

    # libhackios.dylib: GPU/display hooks (scripts/hackios-inject-gpu.c), built by
    # scripts/build-hackios-inject-ci.sh.
    inj_meta = load_json(os.path.join(root, "build", "inject", "out", "libhackios.json"),
                         {"status": "failed", "detail": "build/inject/out/libhackios.json missing"})
    inj_bin = os.path.join(root, "build", "inject", "addons", "libhackios.dylib")
    hackios_entry: dict = {"status": "missing"}
    if inj_meta.get("status") == "built" and os.path.exists(inj_bin):
        shutil.copy2(inj_bin, os.path.join(stage, "addons", "libhackios.dylib"))
        staged = os.path.join(stage, "addons", "libhackios.dylib")
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("libhackios.dylib: codesign verify failed")
        detail_text = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail_text, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail_text, re.MULTILINE)
        load = run("otool", "-l", staged)
        minos = re.search(r"^ +minos (\S+)", load, re.MULTILINE)
        sdk = re.search(r"^ +sdk (\S+)", load, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        links = first_token_lines(links_text)
        ids = run("otool", "-D", staged).strip().splitlines()
        if len(ids) < 2 or ids[1].strip() != LIB_HACKIOS_GPU:
            fail(f"libhackios.dylib: install_name is {ids[1:] if len(ids) > 1 else '?'}, expected {LIB_HACKIOS_GPU}")
        hackios_entry = dict(inj_meta.get("libhackios") or {})
        hackios_entry.update({
            "status": "built",
            "file": "addons/libhackios.dylib",
            "on_device_path": LIB_HACKIOS_GPU,
            "cdhash": short.group(1) if short else hackios_entry.get("cdhash", ""),
            "cdhash_full": full.group(1) if full else "",
            "sha256": sha256_file(staged),
            "bytes": os.path.getsize(staged),
            "minos": minos.group(1) if minos else hackios_entry.get("minos", ""),
            "sdk": sdk.group(1) if sdk else hackios_entry.get("sdk", ""),
            "install_name": LIB_HACKIOS_GPU,
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "linked": links,
            "otool_l_checked": True,
            "source": inj_meta.get("source_origin", ""),
            "source_sha256": inj_meta.get("source_sha256", ""),
            "upstream_inject_sha256": inj_meta.get("upstream_inject_sha256", ""),
            "source_checks": inj_meta.get("source_checks", {}),
        })
    else:
        missing.append({"component": "libhackios.dylib",
                        "step": inj_meta.get("step", "build-inject"),
                        "detail": inj_meta.get("detail", "not built"),
                        "log": "logs/inject.log"})

    # backboardd: injected LC_LOAD_DYLIB and ad-hoc re-signed with the original 74 entitlements.
    bbd_sign = load_json(os.path.join(bbd_work, "sign.json"),
                         {"status": "failed", "detail": "build/bbd/sign.json missing"})
    bbd_inject = load_json(os.path.join(bbd_work, "inject-report.json"), {})
    bbd_entry: dict = {
        "status": bbd_sign.get("status", "failed"),
        "dylib_load_path": LIB_HACKIOS,
        "path_change": {"from": f"{OLD_PREFIX}/libhackios-gl.dylib", "to": LIB_HACKIOS},
        "injection": {
            "dylib": bbd_inject.get("dylib", ""),
            "inserted": bbd_inject.get("inserted", False),
            "insert_offset": bbd_inject.get("insert_offset", 0),
            "command_size": bbd_inject.get("new_command_size", 0),
            "ncmds_before": bbd_inject.get("ncmds_before", 0),
            "ncmds_after": bbd_inject.get("ncmds_after", 0),
            "sizeofcmds_before": bbd_inject.get("sizeofcmds_before", 0),
            "sizeofcmds_after": bbd_inject.get("sizeofcmds_after", 0),
            "header_padding_free": bbd_inject.get("header_padding_free", 0),
            "header_padding_left": bbd_inject.get("header_padding_left", 0),
        },
    }
    bbd_binary = os.path.join(bbd_work, "backboardd")
    if bbd_sign.get("status") == "signed" and os.path.exists(bbd_binary):
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", bbd_binary],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("backboardd: codesign --verify failed")
        if bbd_inject.get("dylib") != LIB_HACKIOS:
            fail(f"backboardd: injected path is {bbd_inject.get('dylib')!r}, expected {LIB_HACKIOS}")
        os.makedirs(os.path.join(stage, "backboardd"), exist_ok=True)
        staged = os.path.join(stage, "backboardd", "backboardd")
        shutil.copy2(bbd_binary, staged)
        detail_text = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail_text, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail_text, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        links = first_token_lines(links_text)
        for needed in (LIB_HACKIOS, LIB_HACKIOS_GPU):
            if needed not in links:
                fail(f"backboardd: otool -L does not list {needed}")
        reported = bbd_inject.get("dylibs")
        if reported is not None and (LIB_HACKIOS not in reported or LIB_HACKIOS_GPU not in reported):
            fail(f"backboardd: inject-report dylibs {reported} do not cover both "
                 f"{LIB_HACKIOS} and {LIB_HACKIOS_GPU}")
        bbd_entry.update({
            "status": "signed",
            "file": "backboardd/backboardd",
            "cdhash": short.group(1) if short else "",
            "cdhash_full": full.group(1) if full else "",
            "sha256": sha256_file(staged),
            "bytes": os.path.getsize(staged),
            "identifier": "com.apple.backboardd",
            "ad_hoc": True,
            "pagesize": 4096,
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "otool_l_has_hackios": True,
            "otool_l_checked": True,
            "entitlements": {
                "mode": bbd_sign.get("entitlements_mode", "none"),
                "extracted": bbd_sign.get("entitlements_extracted", False),
                "with_sign": bbd_sign.get("entitlements_with_sign", False),
                "embedded": bbd_sign.get("entitlements_embedded", False),
                "roundtrip_equal": bbd_sign.get("entitlements_roundtrip_equal", None),
                "keys": len(bbd_sign.get("entitlements", [])),
            },
        })
        ent_src = os.path.join(bbd_work, "entitlements.xml")
        if os.path.exists(ent_src):
            shutil.copy2(ent_src, os.path.join(stage, "backboardd", "entitlements.xml"))
            bbd_entry["entitlements"]["file"] = "backboardd/entitlements.xml"
            bbd_entry["entitlements"]["sha256"] = sha256_file(
                os.path.join(stage, "backboardd", "entitlements.xml"))
        for name in ("inject-report.json", "sign.json"):
            src = os.path.join(bbd_work, name)
            if os.path.exists(src):
                shutil.copy2(src, os.path.join(stage, "backboardd", name))
    else:
        bbd_entry["status"] = "failed"
        bbd_entry["detail"] = bbd_sign.get("detail", "backboardd not signed")
        missing.append({"component": "backboardd (injected)",
                        "step": "bbd-sign",
                        "detail": bbd_entry["detail"],
                        "log": "backboardd/sign.json"})

    for name in ("exported-gl.txt", "gl.xml"):
        source = os.path.join(out, name)
        if os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, name))
    shutil.copy2(os.path.join(work, "logs", "gles.log"),
                 os.path.join(stage, "logs", "gles.log"))
    for name in ("sign.json", "inject-report.json"):
        src = os.path.join(bbd_work, name)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(stage, "logs", f"bbd-{name}"))
    with open(os.path.join(stage, "status.json"), "w", encoding="utf-8") as handle:
        json.dump(status, handle, indent=2)

    source_info = {
        "repository": os.environ.get("GITHUB_REPOSITORY", "zhangp996/UniXNU-instantnoodlep"),
        "branch": os.environ.get("GITHUB_REF_NAME", "gpu-ios16-ci"),
        "commit": os.environ.get("GITHUB_SHA", "local"),
        "run": os.environ.get("GITHUB_RUN_ID", "local"),
        "run_url": (f"https://github.com/{os.environ.get('GITHUB_REPOSITORY', 'zhangp996/UniXNU-instantnoodlep')}"
                    f"/actions/runs/{os.environ.get('GITHUB_RUN_ID', 'local')}"),
    }
    manifest = {
        "format": 2,
        "kind": "gles-real+bbd",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "target": status.get("target", f"arm64-apple-ios{DEPLOYMENT_TARGET}"),
        "ios_deployment_target": DEPLOYMENT_TARGET,
        "install_prefix": PREFIX,
        "addon_dir": "addons/ -> /System/Library/Extensions/ (bindfs mount)",
        "path_change": (f"libraries and the backboardd LC_LOAD_DYLIB moved from "
                        f"{OLD_PREFIX}/ to {PREFIX}/ because backboardd's sandbox cannot read "
                        f"/private/var/ngpu/lib"),
        "source": source_info,
        "userland": {
            "repository": status.get("userland_repository", ""),
            "ref": status.get("userland_ref", ""),
            "commit": status.get("userland_commit", ""),
        },
        "mesa": {
            "version": status.get("mesa_version", ""),
            "tarball_sha256": status.get("mesa_tarball_sha256", ""),
            "patches": status.get("mesa_patches", ""),
            "patches_applied": status.get("mesa_patches_applied", ""),
            "patches_skipped": status.get("mesa_patches_skipped", "none"),
        },
        "toolchain": status.get("toolchain", {}),
        "build_command": status.get("build_command", ""),
        "osmesa": deliverables["osmesa"],
        "eagl": deliverables["eagl"],
        "libhackios": hackios_entry,
        "backboardd": bbd_entry,
        "missing": missing,
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhashes = ["# entry  cdhash(20B, AMFI)  sha256  file"]
    for key in ("osmesa", "eagl"):
        entry = deliverables[key]
        if entry.get("status") == "built":
            cdhashes.append(f"{key}  {entry.get('cdhash','')}  {entry.get('sha256','')}  {entry.get('file','')}")
    if hackios_entry.get("status") == "built":
        cdhashes.append(f"libhackios  {hackios_entry['cdhash']}  {hackios_entry['sha256']}  {hackios_entry['file']}")
    if bbd_entry.get("status") == "signed":
        cdhashes.append(f"backboardd  {bbd_entry['cdhash']}  {bbd_entry['sha256']}  {bbd_entry['file']}")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhashes) + "\n")

    readme = [
        f"# {VARIANT}",
        "",
        "三个产物都按 `/System/Library/Extensions/` 路径构建（backboardd 的沙盒不允许读",
        "`/private/var/ngpu/lib`）；该目录由 addon 的 `addons/` 目录 bindfs 挂载。",
        "",
        "    addons/libOSMesa.8.dylib        -> /System/Library/Extensions/libOSMesa.8.dylib",
        "    addons/libhackios-gl.dylib      -> /System/Library/Extensions/libhackios-gl.dylib",
        "    addons/libhackios.dylib         -> /System/Library/Extensions/libhackios.dylib",
        "                                       (GPU/display hooks, built from scripts/hackios-inject-gpu.c)",
        "                                       (LC_LOAD_DYLIB /System/Library/Extensions/libOSMesa.8.dylib)",
        "    backboardd/backboardd           LC_LOAD_DYLIB /System/Library/Extensions/libhackios-gl.dylib,",
        "                                       ad-hoc 重签（74 个原 entitlements 内嵌）",
        "    backboardd/entitlements.xml     导出的原版 entitlements",
        "    manifest.json                   cdhash/sha256/install_name/otool -L",
        "    cdhashes.txt / SHA256SUMS / logs/",
        "",
        "校验：",
        "",
        "    otool -L addons/libhackios-gl.dylib | grep /System/Library/Extensions/",
        "    otool -L backboardd/backboardd      | grep libhackios-gl",
        "    codesign --verify --strict addons/libOSMesa.8.dylib addons/libhackios-gl.dylib backboardd/backboardd",
        "",
        "上机：把 addons/ 两个 dylib 放到 addon addons/ 根（=/System/Library/Extensions/）；",
        "backboardd 放入 owner trust/trust cache 并用 bindfs 覆盖 /usr/libexec/backboardd；",
        "GLES 在 backboardd 内运行，OSMESA_SOFTWARE=1 走 softpipe，否则 freedreno FD650。",
        "",
    ]
    with open(os.path.join(stage, "README.md"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(readme) + "\n")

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

    print(f"status: {status.get('status')} step={status.get('step','')}")
    for key in ("osmesa", "eagl"):
        entry = deliverables[key]
        if entry.get("status") == "built":
            print(f"{key}: cdhash={entry.get('cdhash')} sha256={entry.get('sha256')} "
                  f"id={entry.get('install_name')} minos={entry.get('minos')}")
    if hackios_entry.get("status") == "built":
        print(f"libhackios: cdhash={hackios_entry['cdhash']} sha256={hackios_entry['sha256']} "
              f"id={hackios_entry['install_name']} minos={hackios_entry['minos']}")
    if bbd_entry.get("status") == "signed":
        print(f"backboardd: cdhash={bbd_entry['cdhash']} sha256={bbd_entry['sha256']} "
              f"dylib={bbd_entry['dylib_load_path']} ent_mode={bbd_entry['entitlements']['mode']}")
        print(f"backboardd otool -L has both dylibs: {bbd_entry['otool_l_has_hackios']}")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    complete = (not missing and all(deliverables[k].get("status") == "built"
                                    for k in ("osmesa", "eagl"))
                and hackios_entry.get("status") == "built"
                and bbd_entry.get("status") == "signed")
    print("PASS: GLES payload assembled with OSMesa, libhackios-gl and injected backboardd"
          if complete else "PARTIAL: payload assembled; missing pieces are in MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
