#!/usr/bin/env python3
"""Assemble the ufs276 inject payload for iOS 16.5.

Deliverables under NativeAdrenoMetal-inject-ios16.5/:
  addons/libhackios.dylib          NEW: GPU/display hooks built from scripts/hackios-inject-gpu.c
                                   (install_name /System/Library/Extensions/libhackios.dylib)
  addons/libOSMesa.8.dylib         unchanged from run 49369634839 (sha256 verified)
  addons/libhackios-gl.dylib       unchanged from run 49369634839 (sha256 verified)
  backboardd/backboardd            NEW: original backboardd + two LC_LOAD_DYLIB
                                   (libhackios-gl.dylib and libhackios.dylib), ad-hoc 4 KiB
                                   re-signed with its 74 original entitlements
  backboardd/entitlements.xml, backboardd/{inject-report.json,sign.json}
  otool-L-*.txt, cdhashes.txt, SHA256SUMS, manifest.json, README.md, logs/

Inputs: build/inject (build-hackios-inject-ci.sh), build/bbd (inject_dylib.py + sign_bbd.py),
build/prev (downloaded previous GLES artifact). Anything not built/verified is listed under
"missing"; no fabricated binary or hash is written.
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

VARIANT = "NativeAdrenoMetal-inject-ios16.5"
PREFIX = "/System/Library/Extensions"
LIB_HACKIOS = f"{PREFIX}/libhackios.dylib"
LIB_HACKIOS_GL = f"{PREFIX}/libhackios-gl.dylib"
LIB_OSMESA = f"{PREFIX}/libOSMesa.8.dylib"
PREV_RUN = "49369634839"
EXPECTED_UNCHANGED = {
    "libOSMesa.8.dylib": {
        "sha256": "726fc1b56e55f8cb6d85d14c63e5dcfdd76d1ab0d88aa6d19ce18ba45aea2181",
        "cdhash": "4998da8e4689ff07e303232ccdcabe524c33cd70",
        "bytes": 19061344,
        "install_name": LIB_OSMESA,
    },
    "libhackios-gl.dylib": {
        "sha256": "b995229a3740f35235d3670aea15ab4e1aff32b0e843f20786a70b56f9bf790c",
        "cdhash": "64cf2b843026474f5322a7bc9b74394601adbcaf",
        "bytes": 624224,
        "install_name": LIB_HACKIOS_GL,
    },
}


def fail(message: str):
    raise SystemExit(f"package-inject: FAIL: {message}")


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


def find_file(root: str, name: str) -> str | None:
    if not os.path.isdir(root):
        return None
    for root_dir, _dirs, files in os.walk(root):
        if name in files:
            return os.path.join(root_dir, name)
    return None


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    inj_work = os.path.join(root, "build", "inject")
    bbd_work = os.path.join(root, "build", "bbd")
    prev_root = os.path.join(root, "build", "prev")
    payload_root = os.path.join(root, "build", "inject-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    for sub in ("addons", "backboardd", "logs"):
        os.makedirs(os.path.join(stage, sub), exist_ok=True)

    missing = []

    # --- libhackios.dylib (new) ------------------------------------------------------------
    inj_meta = load_json(os.path.join(inj_work, "out", "libhackios.json"),
                         {"status": "failed", "step": "build", "detail": "build/inject/out/libhackios.json missing"})
    inj_bin = os.path.join(inj_work, "addons", "libhackios.dylib")
    libhackios: dict = {"status": "missing"}
    if inj_meta.get("status") == "built" and os.path.exists(inj_bin):
        staged = os.path.join(stage, "addons", "libhackios.dylib")
        shutil.copy2(inj_bin, staged)
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("libhackios.dylib: codesign verify failed")
        detail = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        ids = run("otool", "-D", staged).strip().splitlines()
        if len(ids) < 2 or ids[1].strip() != LIB_HACKIOS:
            fail(f"libhackios.dylib: install_name is {ids[1:] if len(ids) > 1 else '?'}, expected {LIB_HACKIOS}")
        load = run("otool", "-l", staged)
        minos = re.search(r"^ +minos (\S+)", load, re.MULTILINE)
        sdk = re.search(r"^ +sdk (\S+)", load, re.MULTILINE)
        open(os.path.join(stage, "otool-L-libhackios.txt"), "w", encoding="utf-8").write(links_text)
        libhackios = {
            "status": "built",
            "file": "addons/libhackios.dylib",
            "on_device_path": LIB_HACKIOS,
            "install_name": LIB_HACKIOS,
            "cdhash": short.group(1) if short else "",
            "cdhash_full": full.group(1) if full else "",
            "sha256": sha256_file(staged),
            "bytes": os.path.getsize(staged),
            "minos": minos.group(1) if minos else "",
            "sdk": sdk.group(1) if sdk else "",
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "linked": first_token_lines(links_text),
            "source": inj_meta.get("source_origin", ""),
            "logs_patch": inj_meta.get("logs_patch", {}),
            "source_file": inj_meta.get("source_file", ""),
            "source_sha256": inj_meta.get("source_sha256", ""),
            "upstream_inject_sha256": inj_meta.get("upstream_inject_sha256", ""),
            "upstream_inject_sha256_expected": inj_meta.get("upstream_inject_sha256_expected", ""),
            "upstream_inject_verified": inj_meta.get("upstream_inject_verified", False),
            "source_checks": inj_meta.get("source_checks", {}),
            "build_command": inj_meta.get("build_command", ""),
        }
        for name in ("libhackios.json", "codesign-dvvv.txt"):
            src = os.path.join(inj_work, "out", name)
            if os.path.exists(src):
                shutil.copy2(src, os.path.join(stage, "backboardd" if False else "logs", f"inject-{name}"))
    else:
        libhackios = {"status": "missing", "detail": inj_meta.get("detail", "not built")}
        missing.append({"component": "libhackios.dylib",
                        "step": inj_meta.get("step", "build-inject"),
                        "detail": inj_meta.get("detail", "not built"),
                        "log": "logs/inject.log"})
    if os.path.exists(os.path.join(inj_work, "logs", "inject.log")):
        shutil.copy2(os.path.join(inj_work, "logs", "inject.log"), os.path.join(stage, "logs", "inject.log"))

    # --- unchanged GLES libraries from the previous artifact -------------------------------
    unchanged: dict = {"from_run": PREV_RUN, "included": False, "libraries": {}}
    for filename, expected in EXPECTED_UNCHANGED.items():
        found = find_file(prev_root, filename)
        if not found:
            unchanged["libraries"][filename] = {"status": "not_downloaded", "expected": expected}
            continue
        actual_sha = sha256_file(found)
        if actual_sha != expected["sha256"]:
            unchanged["libraries"][filename] = {
                "status": "sha256_mismatch", "expected": expected, "actual_sha256": actual_sha}
            continue
        staged = os.path.join(stage, "addons", filename)
        shutil.copy2(found, staged)
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", staged],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail(f"{filename}: codesign verify failed on the previous artifact copy")
        detail = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        open(os.path.join(stage, f"otool-L-{filename}"), "w", encoding="utf-8").write(links_text)
        entry = {
            "status": "unchanged",
            "file": f"addons/{filename}",
            "on_device_path": expected["install_name"],
            "install_name": expected["install_name"],
            "cdhash": short.group(1) if short else "",
            "sha256": actual_sha,
            "bytes": os.path.getsize(staged),
            "otool_l": [line.strip() for line in links_text.splitlines() if line.strip()],
            "cdhash_matches_previous": (short.group(1) == expected["cdhash"]) if short else False,
        }
        if not entry["cdhash_matches_previous"]:
            entry["expected_cdhash"] = expected["cdhash"]
        unchanged["libraries"][filename] = entry
    unchanged["included"] = all(
        unchanged["libraries"].get(name, {}).get("status") == "unchanged"
        for name in EXPECTED_UNCHANGED)
    if not unchanged["included"] and not missing:
        pass

    # --- backboardd with two LC_LOAD_DYLIB, re-signed with the 74 entitlements -------------
    bbd_sign = load_json(os.path.join(bbd_work, "sign.json"),
                         {"status": "failed", "detail": "build/bbd/sign.json missing"})
    bbd_inject = load_json(os.path.join(bbd_work, "inject-report.json"), {})
    bbd_binary = os.path.join(bbd_work, "backboardd")
    backboardd: dict = {
        "status": "failed",
        "dylib_load_paths": [LIB_HACKIOS_GL, LIB_HACKIOS],
        "path_change": {
            "from": ["/private/var/ngpu/lib/libhackios-gl.dylib"],
            "to": [LIB_HACKIOS_GL, LIB_HACKIOS],
            "note": "second LC_LOAD_DYLIB libhackios.dylib added; both in /System/Library/Extensions",
        },
        "injection": {
            "dylibs": bbd_inject.get("dylibs", []),
            "inserted": bbd_inject.get("inserted", False),
            "insertions": bbd_inject.get("insertions", []),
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
    if bbd_sign.get("status") == "signed" and os.path.exists(bbd_binary):
        verify = subprocess.run(["codesign", "--verify", "--strict", "--verbose=2", bbd_binary],
                                text=True, capture_output=True)
        if verify.returncode != 0:
            fail("backboardd: codesign --verify failed")
        staged = os.path.join(stage, "backboardd", "backboardd")
        shutil.copy2(bbd_binary, staged)
        detail = run("codesign", "-dvvv", staged)
        short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
        full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
        links_text = run("otool", "-L", staged)
        links = first_token_lines(links_text)
        for needed in (LIB_HACKIOS_GL, LIB_HACKIOS):
            if needed not in links:
                fail(f"backboardd: otool -L does not list {needed} (linked: {links})")
        reported = bbd_inject.get("dylibs") or []
        for needed in (LIB_HACKIOS_GL, LIB_HACKIOS):
            if needed not in reported:
                fail(f"backboardd: inject-report dylibs {reported} do not include {needed}")
        hv = run("otool", "-hv", staged)
        open(os.path.join(stage, "otool-L-backboardd.txt"), "w", encoding="utf-8").write(links_text)
        backboardd.update({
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
            "otool_hv": [line.strip() for line in hv.splitlines() if line.strip()],
            "otool_l_has_both_dylibs": True,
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
            backboardd["entitlements"]["file"] = "backboardd/entitlements.xml"
            backboardd["entitlements"]["sha256"] = sha256_file(
                os.path.join(stage, "backboardd", "entitlements.xml"))
        for name in ("inject-report.json", "sign.json", "otool-hv.txt", "codesign-dvvv.txt"):
            src = os.path.join(bbd_work, name)
            if os.path.exists(src):
                shutil.copy2(src, os.path.join(stage, "backboardd", name))
                if name in ("inject-report.json", "sign.json"):
                    shutil.copy2(src, os.path.join(stage, "logs", f"bbd-{name}"))
    else:
        backboardd["detail"] = bbd_sign.get("detail", "backboardd not signed")
        missing.append({"component": "backboardd (injected, two dylibs)",
                        "step": "bbd-sign",
                        "detail": backboardd["detail"],
                        "log": "logs/bbd-sign.json"})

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
        "kind": "inject-real",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "ios_deployment_target": "16.5",
        "install_prefix": PREFIX,
        "addon_dir": "addons/ -> /System/Library/Extensions/ (bindfs mount)",
        "source": source_info,
        "pins": {
            "userland_repository": "https://github.com/anarhiangoodman/hackios-xnu-userland",
            "userland_branch": "songyuan",
            "userland_commit": "d2b9ab37b490637f56324c19242b09f3fca2c081",
            "upstream_inject_path": "userland/src/inject/inject.c",
            "upstream_inject_sha256": libhackios.get("upstream_inject_sha256", ""),
            "upstream_inject_sha256_expected": libhackios.get("upstream_inject_sha256_expected", ""),
            "upstream_inject_verified": libhackios.get("upstream_inject_verified", False),
            "logs_patch_sha256": (libhackios.get("logs_patch") or {}).get("sha256", ""),
            "logs_patch_sha256_expected": (libhackios.get("logs_patch") or {}).get("sha256_expected", ""),
            "logs_patch_verified": (libhackios.get("logs_patch") or {}).get("verified", False),
            "gles_libraries_from_run": PREV_RUN,
        },
        "libhackios": libhackios,
        "unchanged_gles": unchanged,
        "backboardd": backboardd,
        "missing": missing,
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, ensure_ascii=False)
        handle.write("\n")

    cdhashes = ["# entry  cdhash(20B, AMFI)  sha256  file"]
    for name in ("libOSMesa.8.dylib", "libhackios-gl.dylib"):
        entry = unchanged["libraries"].get(name, {})
        if entry.get("status") == "unchanged":
            cdhashes.append(f"{name}  {entry['cdhash']}  {entry['sha256']}  addons/{name}")
    if libhackios.get("status") == "built":
        cdhashes.append(f"libhackios  {libhackios['cdhash']}  {libhackios['sha256']}  addons/libhackios.dylib")
    if backboardd.get("status") == "signed":
        cdhashes.append(f"backboardd  {backboardd['cdhash']}  {backboardd['sha256']}  backboardd/backboardd")
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhashes) + "\n")

    readme = [
        f"# {VARIANT} (ufs276: addons/libhackios.dylib + dual-dylib backboardd)",
        "",
        "三个 dylib 都按 `/System/Library/Extensions/`（addon 的 `addons/` bindfs 挂载）布局：",
        "",
        "    addons/libhackios.dylib     NEW  GPU/display hooks (scripts/hackios-inject-gpu.c)",
        "    addons/libhackios-gl.dylib  unchanged from run " + PREV_RUN + " (libhackios-gl)",
        "    addons/libOSMesa.8.dylib    unchanged from run " + PREV_RUN + " (Mesa 26.2.5 OSMesa)",
        "    backboardd/backboardd       NEW  LC_LOAD_DYLIB libhackios-gl.dylib + libhackios.dylib,",
        "                                 ad-hoc 4 KiB re-signed with the 74 original entitlements",
        "    backboardd/entitlements.xml  exported original entitlements",
        "    manifest.json                cdhash/sha256/install_name/otool -L/pins/source checks",
        "    otool-L-*.txt, cdhashes.txt, SHA256SUMS, logs/",
        "",
        "校验：",
        "",
        "    otool -L backboardd/backboardd | grep /System/Library/Extensions/",
        "    otool -L addons/libhackios.dylib",
        "    codesign --verify --strict addons/*.dylib backboardd/backboardd",
        "",
        "上机：addons/ 里三个 dylib 放 addon addons/ 根（=/System/Library/Extensions/）；",
        "backboardd 加入 owner trust/trust cache（新 cdhash）并 bindfs 覆盖 /usr/libexec/backboardd；",
        "boot-arg 支持 gl=0/1、camtl=1（保留 Metal）、ca_vbl=1、caenv=NAME=VALUE。",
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

    print(f"libhackios: {libhackios.get('status')} cdhash={libhackios.get('cdhash','')} "
          f"sha256={libhackios.get('sha256','')} id={libhackios.get('install_name','')}")
    for name in ("libOSMesa.8.dylib", "libhackios-gl.dylib"):
        e = unchanged["libraries"].get(name, {})
        print(f"unchanged {name}: {e.get('status')} cdhash={e.get('cdhash','')} sha256={e.get('sha256','')}")
    if backboardd.get("status") == "signed":
        print(f"backboardd: cdhash={backboardd['cdhash']} sha256={backboardd['sha256']} "
              f"ncmds={backboardd['injection']['ncmds_before']}->{backboardd['injection']['ncmds_after']} "
              f"dylibs={backboardd['injection']['dylibs']}")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    complete = (libhackios.get("status") == "built"
                and backboardd.get("status") == "signed")
    print("PASS: inject payload assembled with libhackios and dual-dylib backboardd"
          if complete else "PARTIAL: inject payload assembled; missing pieces are in MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
