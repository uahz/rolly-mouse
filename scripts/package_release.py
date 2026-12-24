#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Package a Windows release zip for Rolly Mouse (GitHub Release asset).

Usage:
  python3 scripts/package_release.py
  python3 scripts/package_release.py --exe dist/奶酪轮上的小鼠.exe --out dist/RollyMouse-v3.1.0-Windows-x64.zip

Zip layout (matches official v3.1 release):
  奶酪轮上的小鼠/奶酪轮上的小鼠.exe
  奶酪轮上的小鼠/使用说明.txt
  奶酪轮上的小鼠/使用说明与玩法指南.md
  奶酪轮上的小鼠/自测报告.txt            (if available)
  奶酪轮上的小鼠/预览截图/*.jpg
"""
import argparse
import hashlib
import os
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description="Package Rolly Mouse Windows release zip")
    ap.add_argument("--exe", default=os.path.join(ROOT, "dist", "奶酪轮上的小鼠.exe"))
    ap.add_argument("--out", default=os.path.join(ROOT, "dist", "RollyMouse-v3.1.0-Windows-x64.zip"))
    ap.add_argument("--version", default="v3.1.0", help="Used for SHA256SUMS naming")
    args = ap.parse_args()

    exe = os.path.abspath(args.exe)
    out = os.path.abspath(args.out)
    if not os.path.isfile(exe):
        raise SystemExit(f"Executable not found: {exe} (build with scripts/build_windows_mingw.sh first)")
    os.makedirs(os.path.dirname(out), exist_ok=True)

    prefix = "奶酪轮上的小鼠"
    written = []
    with zipfile.ZipFile(out, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        def add_file(src, rel):
            z.write(src, f"{prefix}/{rel}")
            written.append(rel)

        add_file(exe, "奶酪轮上的小鼠.exe")
        for fn in ("使用说明.txt", "使用说明与玩法指南.md"):
            p = os.path.join(ROOT, "packaging", fn)
            if os.path.isfile(p):
                add_file(p, fn)
        rep = os.path.join(ROOT, "docs", "selftest_report_v3.1.txt")
        if os.path.isfile(rep):
            add_file(rep, "自测报告.txt")
        shot_dir = os.path.join(ROOT, "docs", "screenshots")
        if os.path.isdir(shot_dir):
            for fn in sorted(os.listdir(shot_dir)):
                if fn.lower().endswith((".jpg", ".png")):
                    add_file(os.path.join(shot_dir, fn), f"预览截图/{fn}")

    digest = sha256_file(out)
    sums_path = os.path.join(os.path.dirname(out), "SHA256SUMS.txt")
    with open(sums_path, "w", encoding="utf-8") as f:
        f.write(f"{digest}  {os.path.basename(out)}\n")

    print(f"Created: {out} ({os.path.getsize(out):,} bytes)")
    print(f"SHA256:  {digest}")
    print(f"Sums:    {sums_path} ({len(written)} files inside zip)")


if __name__ == "__main__":
    main()
