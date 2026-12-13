#!/usr/bin/env python3
"""把 tiny rootfs + Android shim 打入 App assets，供首次启动解包到 files/guest/rootfs。"""
from pathlib import Path
import os, zipfile, tarfile, io, hashlib

TINY = str(Path(__file__).resolve().parents[1] / 'redroid15/tinyrootfs')
SHIM = str(Path(__file__).resolve().parents[1] / 'tests/libguestshim-android.so')
OUTDIR = str(Path(__file__).resolve().parents[1] / 'host-app/src/main/assets')
os.makedirs(OUTDIR, exist_ok=True)

# 1. tiny rootfs -> tar.gz（保持符号链接/权限）
tgz = os.path.join(OUTDIR, "guest_rootfs.tar.gz")
with tarfile.open(tgz, "w:gz") as tf:
    tf.add(TINY, arcname=".")
print("rootfs asset: %d bytes" % os.path.getsize(tgz))

# 2. Android shim -> assets
shimout = os.path.join(OUTDIR, "libguestshim.so")
with open(SHIM, "rb") as f, open(shimout, "wb") as o:
    o.write(f.read())
print("shim asset: %d bytes" % os.path.getsize(shimout))

# 3. manifest：文件清单 + 校验
manifest = []
for root, dirs, files in os.walk(TINY):
    for name in files:
        p = os.path.join(root, name)
        rel = os.path.relpath(p, TINY)
        with open(p, "rb") as f:
            sha = hashlib.sha256(f.read()).hexdigest()[:16]
        manifest.append("%s %d %s" % (rel, os.path.getsize(p), sha))
manifest.sort()
with open(os.path.join(OUTDIR, "guest_manifest.txt"), "w") as f:
    f.write("\n".join(manifest) + "\n")
print("manifest: %d entries" % len(manifest))
