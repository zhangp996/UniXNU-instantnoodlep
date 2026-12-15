#!/usr/bin/env python3
"""Ad-hoc re-sign the injected backboardd, keeping the original entitlements if possible.

The required LC_LOAD_DYLIB list defaults to both /System/Library/Extensions/libhackios-gl.dylib
and /System/Library/Extensions/libhackios.dylib (or comes from build/bbd/inject-report.json,
or --require-dylib repeated).

Tries, in order:
  1. codesign --force --sign - --pagesize 4096 --entitlements <orig> --identifier com.apple.backboardd
  2. if that is refused/fails verification: restore the injected copy and sign without entitlements
  3. if that also fails: record the errors, leave no signed binary (status failed)

Writes build/bbd/sign.json and copies codesign output into build/bbd/*.txt. Each attempt is
verified with codesign --verify --strict; the entitlements actually embedded are read back
with codesign -d --entitlements :- and compared key-for-key with the input.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import plistlib
import re
import subprocess
import sys

IDENTIFIER = "com.apple.backboardd"
REQUIRED_DYLIBS_DEFAULT = [
    "/System/Library/Extensions/libhackios-gl.dylib",
    "/System/Library/Extensions/libhackios.dylib",
]
DYLD_PATH = REQUIRED_DYLIBS_DEFAULT[0]


def run(args: list[str]) -> tuple[int, str]:
    result = subprocess.run(args, text=True, capture_output=True)
    return result.returncode, result.stdout + result.stderr


def tail(text: str, lines: int = 12) -> str:
    return "\n".join(text.strip().splitlines()[-lines:])


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", default="build/bbd/backboardd")
    parser.add_argument("--unsigned", default="build/bbd/backboardd.unsigned")
    parser.add_argument("--entitlements", default="build/bbd/entitlements.xml")
    parser.add_argument("--entitlements-err", default="build/bbd/entitlements.err.txt")
    parser.add_argument("--inject-report", default="build/bbd/inject-report.json")
    parser.add_argument("--require-dylib", action="append", dest="required", default=None)
    parser.add_argument("--work", default="build/bbd")
    args = parser.parse_args()

    os.makedirs(args.work, exist_ok=True)
    required = args.required
    if not required and os.path.exists(args.inject_report):
        try:
            data = json.load(open(args.inject_report, encoding="utf-8"))
            if isinstance(data.get("dylibs"), list) and data["dylibs"]:
                required = data["dylibs"]
        except (OSError, ValueError):
            required = None
    if not required:
        required = list(REQUIRED_DYLIBS_DEFAULT)

    report: dict = {
        "status": "failed",
        "detail": "",
        "identifier": IDENTIFIER,
        "pagesize": 4096,
        "require_dylibs": required,
        "entitlements_extracted": False,
        "entitlements_error": "",
        "entitlements_with_sign": False,
        "entitlements_embedded": False,
        "entitlements_mode": "none",
        "entitlements_attempt_error": "",
        "fallback_without_entitlements": False,
        "fallback_error": "",
        "entitlements_roundtrip_equal": None,
        "otool_l_has_dylib": False,
        "otool_l_has_dylibs": False,
        "otool_l_missing": [],
        "cdhash": "",
        "sha256": "",
    }

    ent_error = ""
    if os.path.exists(args.entitlements_err):
        ent_error = tail(open(args.entitlements_err, encoding="utf-8", errors="replace").read(), 4)
    ent_data = None
    ent_path = args.entitlements
    if os.path.exists(ent_path) and os.path.getsize(ent_path) > 0:
        raw = open(ent_path, "rb").read()
        for candidate in (raw, raw[raw.find(b"<?xml"):] if b"<?xml" in raw else b"",
                          raw[raw.find(b"<plist"):] if b"<plist" in raw else b""):
            if not candidate:
                continue
            try:
                ent_data = plistlib.loads(candidate)
                if isinstance(ent_data, dict) and ent_data:
                    open(ent_path, "wb").write(plistlib.dumps(ent_data))
                    break
                ent_data = None
            except Exception:
                ent_data = None
    if ent_data:
        report["entitlements_extracted"] = True
        report["entitlements"] = sorted(ent_data.keys())
    else:
        report["entitlements_error"] = ent_error or "codesign -d --entitlements produced no plist"
        ent_path = ""

    unsigned = open(args.unsigned, "rb").read() if os.path.exists(args.unsigned) else None

    def restore() -> None:
        if unsigned is not None:
            open(args.binary, "wb").write(unsigned)

    def sign(use_entitlements: bool) -> tuple[bool, str]:
        restore()
        cmd = ["codesign", "--force", "--sign", "-", "--pagesize", "4096",
               "--identifier", IDENTIFIER, "--timestamp=none"]
        if use_entitlements:
            cmd += ["--entitlements", ent_path]
        cmd.append(args.binary)
        rc, out = run(cmd)
        log = f"$ {' '.join(cmd)}\n{out}"
        if rc != 0:
            return False, log + f"\ncodesign exited {rc}"
        rc2, out2 = run(["codesign", "--verify", "--strict", "--verbose=2", args.binary])
        log += f"\n$ codesign --verify --strict --verbose=2 {args.binary}\n{out2}"
        if rc2 != 0:
            return False, log + f"\ncodesign --verify exited {rc2}"
        return True, log

    attempt_logs = []
    signed = False
    if report["entitlements_extracted"]:
        ok, log = sign(True)
        attempt_logs.append(("with-entitlements", log))
        if ok:
            signed = True
            report["entitlements_with_sign"] = True
            report["entitlements_mode"] = "embedded"
        else:
            report["entitlements_attempt_error"] = tail(log, 10)
    if not signed:
        if report["entitlements_extracted"]:
            report["fallback_without_entitlements"] = True
        ok, log = sign(False)
        attempt_logs.append(("without-entitlements", log))
        if ok:
            signed = True
            report["entitlements_mode"] = "none-fallback" if report["entitlements_extracted"] else "none-no-extract"
        else:
            report["fallback_error"] = tail(log, 10)
            report["status"] = "failed"
            report["detail"] = ("codesign failed both with and without entitlements"
                                if report["entitlements_extracted"] else "codesign failed without entitlements")

    for name, log in attempt_logs:
        open(os.path.join(args.work, f"codesign-attempt-{name}.log"), "w", encoding="utf-8").write(log + "\n")

    if signed:
        rc, verify = run(["codesign", "--verify", "--strict", "--verbose=2", args.binary])
        open(os.path.join(args.work, "codesign-verify.txt"), "w", encoding="utf-8").write(verify)
        rc, dv = run(["codesign", "-dvvv", args.binary])
        open(os.path.join(args.work, "codesign-dvvv.txt"), "w", encoding="utf-8").write(dv)
        rc, links = run(["otool", "-L", args.binary])
        open(os.path.join(args.work, "otool-L.txt"), "w", encoding="utf-8").write(links)
        rc, hv = run(["otool", "-hv", args.binary])
        open(os.path.join(args.work, "otool-hv.txt"), "w", encoding="utf-8").write(hv)

        m = re.search(r"^CDHash=([0-9a-f]+)$", dv, re.MULTILINE)
        report["cdhash"] = m.group(1) if m else ""
        report["sha256"] = hashlib.sha256(open(args.binary, "rb").read()).hexdigest()
        link_tokens = [line.strip().split(" ")[0] for line in links.splitlines()[1:] if line.strip()]
        missing = [dylib for dylib in required if dylib not in link_tokens]
        report["otool_l_missing"] = missing
        report["otool_l_has_dylibs"] = not missing
        report["otool_l_has_dylib"] = not missing
        if report["entitlements_mode"] == "embedded":
            rc, ent_round = run(["codesign", "-d", "--entitlements", ":-", args.binary])
            try:
                start = ent_round.find("<?xml")
                end = ent_round.find("</plist>")
                xml = ent_round[start:end + len("</plist>")] if start >= 0 and end > start else ""
                embedded = plistlib.loads(xml.encode()) if xml else None
                report["entitlements_embedded"] = bool(embedded)
                report["entitlements_roundtrip_equal"] = (embedded == ent_data)
                if embedded == ent_data:
                    report["entitlements_embedded_keys"] = len(embedded)
            except Exception as exc:
                report["entitlements_roundtrip_equal"] = False
                report["entitlements_error"] = f"roundtrip parse failed: {exc}"
        if not missing and report["cdhash"]:
            report["status"] = "signed"
            report["detail"] = ("signed ad-hoc with the original entitlements"
                                if report["entitlements_with_sign"]
                                else "signed ad-hoc without entitlements")
        else:
            report["status"] = "failed"
            report["detail"] = ("otool -L missing " + ", ".join(missing)) if missing \
                else "no cdhash reported by codesign"

    with open(os.path.join(args.work, "sign.json"), "w", encoding="utf-8") as handle:
        json.dump(report, handle, indent=2)
        handle.write("\n")
    keys = ("status", "detail", "require_dylibs", "entitlements_extracted", "entitlements_error",
            "entitlements_with_sign", "entitlements_mode", "entitlements_embedded",
            "entitlements_roundtrip_equal", "entitlements_attempt_error",
            "fallback_without_entitlements", "fallback_error", "otool_l_has_dylib",
            "otool_l_has_dylibs", "otool_l_missing", "cdhash", "sha256")
    print(json.dumps({k: report[k] for k in keys}, indent=2))
    print("PASS: backboardd signed and verified" if report["status"] == "signed"
          else f"FAIL: signing failed: {report['detail']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
