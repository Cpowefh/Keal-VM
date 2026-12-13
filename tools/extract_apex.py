#!/usr/bin/env python3
"""把 Redroid 15 的 APEX（zip 包着 ext2 img）展开到 rootfs/apex/<name>。
使用本地 debugfs，无需挂载或 Root。"""
from pathlib import Path
import os, sys, zipfile, subprocess, shutil, glob

ROOTFS = sys.argv[1] if len(sys.argv) > 1 else str(Path(__file__).resolve().parents[1] / 'redroid15/fullroot')
APEXDIR = os.path.join(ROOTFS, "system", "apex")
OUT = os.path.join(ROOTFS, "apex")
IMG = "/tmp/_vb_apex_payload.img"

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r

def extract_one(apex):
    name = os.path.basename(apex).replace(".apex", "")
    dest = os.path.join(OUT, name)
    if os.path.exists(os.path.join(dest, ".expanded")):
        return name, "cached"
    os.makedirs(dest, exist_ok=True)
    try:
        with zipfile.ZipFile(apex) as z:
            if "apex_payload.img" not in z.namelist():
                return name, "no payload"
            with open(IMG, "wb") as f:
                f.write(z.read("apex_payload.img"))
    except Exception as e:
        return name, f"zip err: {e}"
    # ext2 镜像直接 rdump（不用 mount / root）
    r = run(["debugfs", "-R", "rdump / " + dest, IMG])
    if r.returncode != 0 and not os.path.exists(os.path.join(dest, "bin")):
        return name, f"debugfs err: {r.stderr[:80]}"
    open(os.path.join(dest, ".expanded"), "w").close()
    return name, "ok"

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    apexes = sorted(glob.glob(os.path.join(APEXDIR, "*.apex")))
    print(f"found {len(apexes)} APEX files")
    ok = 0
    for a in apexes:
        name, status = extract_one(a)
        ok += status in ("ok", "cached")
        print(f"  {name}: {status}")
    print(f"expand result: {ok}/{len(apexes)}")
