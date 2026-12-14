#!/usr/bin/env python3
"""Assemble the GLES payload: Mesa 25.0.7 OSMesa + libhackios-gl for iOS 16.5.

Inputs from build/gles (written by .github/gles/build-gles.sh):
  status.json, out/libOSMesa.8.dylib, out/libhackios-gl.dylib, out/exported-gl.txt,
  out/gl.xml, logs/gles.log

If a phase failed, the archive still ships whatever was produced plus status.json,
logs and a MISSING-DEPS.md that names the failing step -- never a fabricated dylib.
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


def fail(message: str):
    raise SystemExit(f"package-gles: FAIL: {message}")


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    work = os.path.join(root, "build", "gles")
    out = os.path.join(work, "out")
    payload_root = os.path.join(root, "build", "gles-payload")
    stage = os.path.join(payload_root, VARIANT)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "lib"), exist_ok=True)
    os.makedirs(os.path.join(stage, "logs"), exist_ok=True)

    status_path = os.path.join(work, "status.json")
    status = {"status": "failed", "step": "build", "detail": "status.json missing"}
    if os.path.exists(status_path):
        try:
            status = json.load(open(status_path, encoding="utf-8"))
        except (OSError, ValueError):
            status = {"status": "failed", "step": "status", "detail": "unreadable status.json"}

    missing = []
    deliverables = {}
    for key, filename, identifier in (
        ("osmesa", "libOSMesa.8.dylib", "org.blu-sharky.osmesa"),
        ("eagl", "libhackios-gl.dylib", "org.blu-sharky.hackios-gl"),
    ):
        entry = dict(status.get(key) or {})
        source = os.path.join(out, filename)
        if entry.get("status") == "built" and os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, "lib", filename))
            staged = os.path.join(stage, "lib", filename)
            verify = subprocess.run(
                ["codesign", "--verify", "--strict", "--verbose=2", staged],
                text=True, capture_output=True)
            if verify.returncode != 0:
                fail(f"{filename}: codesign verify failed")
            detail = subprocess.run(["codesign", "-dvvv", staged], text=True,
                                    capture_output=True)
            detail_text = detail.stdout + detail.stderr
            short = re.search(r"^CDHash=([0-9a-f]+)$", detail_text, re.MULTILINE)
            full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail_text,
                             re.MULTILINE)
            otool = subprocess.run(["otool", "-l", staged], text=True,
                                   capture_output=True).stdout
            minos = re.search(r"^ +minos (\S+)", otool, re.MULTILINE)
            sdk = re.search(r"^ +sdk (\S+)", otool, re.MULTILINE)
            links = subprocess.run(["otool", "-L", staged], text=True,
                                   capture_output=True).stdout
            entry.update({
                "file": f"lib/{filename}",
                "identifier": identifier,
                "cdhash": short.group(1) if short else entry.get("cdhash", ""),
                "cdhash_full": full.group(1) if full else "",
                "sha256": sha256_file(staged),
                "bytes": os.path.getsize(staged),
                "minos": minos.group(1) if minos else entry.get("minos", ""),
                "sdk": sdk.group(1) if sdk else entry.get("sdk", ""),
                "linked": [line.strip().split(" ")[0] for line in links.splitlines()[1:] if line.strip()],
            })
            if entry.get("sha256") and status.get(key, {}).get("sha256") and \
                    entry["sha256"] != status[key]["sha256"]:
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

    for name in ("exported-gl.txt", "gl.xml"):
        source = os.path.join(out, name)
        if os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, name))
    shutil.copy2(os.path.join(work, "logs", "gles.log"),
                 os.path.join(stage, "logs", "gles.log"))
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
        "format": 1,
        "kind": "gles-real",
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "target": status.get("target", f"arm64-apple-ios{DEPLOYMENT_TARGET}"),
        "ios_deployment_target": DEPLOYMENT_TARGET,
        "install_prefix": status.get("install_prefix", "/private/var/ngpu/lib"),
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
    with open(os.path.join(stage, "cdhashes.txt"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(cdhashes) + "\n")

    if missing:
        lines = ["# 缺失/未构建项（CI 明确记录，不是伪造）", ""]
        for item in missing:
            lines += [f"- **{item['component']}**  step=`{item['step']}`", f"  - {item['detail']}",
                      f"  - log: `{item['log']}`"]
        lines += ["", "## 替代方案", "",
                  "- 本 CI 用 Xcode 的 iPhoneOS SDK + clang 取代 HackiOS 的 theos/cctools 交叉工具链；",
                  "  若在上面某个 step 失败，日志里有确切原因。",
                  "- Mesa 25.0.7 OSMesa 走的是 userland tools/mk-mesa.sh 的配方（softpipe + freedreno、",
                  "  freedreno-kmds=msm 经 tools/mesa/freedreno-darwin.patch 的 annibale-drm 替换 libdrm）。",
                  "- libhackios-gl 用 tools/macdev/glbuild 的 eagl.c + gl_osmesa.c + mkeagl.py 生成。",
                  "",
                  "## 本 run 的记录",
                  "",
                  f"- Mesa {status.get('mesa_version','')} tarball sha256 {status.get('mesa_tarball_sha256','')}",
                  f"- patches applied {status.get('mesa_patches_applied','')}/{status.get('mesa_patches','')}, skipped: {status.get('mesa_patches_skipped','none')}",
                  "- 这个 userland 分支的部分 root patches 与 pinned 25.0.7 tarball 的上下文不符；",
                  "  可选的替代基线：同一工具的 26.2.5 + REBASE=26（`VERSION=26.2.5 SHA256=794b3d1… REBASE=26 tools/mk-mesa.sh`），",
                  "  或换一个 tools/mesa patches 仍按 25.0.7 生成的 userland commit，或用 HackiOS 的",
                  "  hackios-dev 容器（theos/cctools 工具链）原样跑 mk-mesa.sh/glbuild。"]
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
                  f"minos={entry.get('minos')} id={entry.get('install_name')}")
    print(f"missing: {len(missing)}")
    print(f"archive: {archive} ({os.path.getsize(archive)} B) sha256 {archive_sha}")
    complete = not missing
    print("PASS: GLES payload assembled with OSMesa and libhackios-gl"
          if complete else "PARTIAL: GLES payload assembled; missing pieces are in MISSING-DEPS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
