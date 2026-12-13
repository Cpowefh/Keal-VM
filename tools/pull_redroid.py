#!/usr/bin/env python3
"""
从 Docker registry 镜像源拉取 Redroid 15 arm64 镜像 layer。
支持断点续传、进度显示、sha256 校验。
"""
from pathlib import Path
import json, os, sys, time, hashlib, urllib.request, urllib.error

REGISTRY = os.environ.get("REGISTRY", "https://docker.m.daocloud.io")
REPO = "redroid/redroid"
TAG = "15.0.0_64only-latest"
OUTDIR = os.environ.get("OUTDIR", str(Path(__file__).resolve().parents[1] / 'redroid15'))
ARM64_DIGEST = "sha256:dc2024a999dd0acb1112a23cddc9537ec8cb60a0dbe5a87ce9fbd75a2f5e94d2"

def api(path, token=None, headers=None):
    req = urllib.request.Request(REGISTRY + path)
    if token:
        req.add_header("Authorization", "Bearer " + token)
    for k, v in (headers or {}).items():
        req.add_header(k, v)
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read(), dict(r.headers)

def get_token():
    url = (REGISTRY + "/auth/token?service=" + REGISTRY.split("//")[1]
           + "&scope=repository:" + REPO + ":pull")
    with urllib.request.urlopen(url, timeout=30) as r:
        return json.load(r)["token"]

def main():
    os.makedirs(OUTDIR, exist_ok=True)
    token = get_token()
    print("token obtained, len=%d" % len(token), flush=True)

    manifest_path = os.path.join(OUTDIR, "arm64-manifest.json")
    if not os.path.exists(manifest_path):
        data, _ = api("/v2/%s/manifests/%s" % (REPO, ARM64_DIGEST), token,
                      {"Accept": "application/vnd.oci.image.manifest.v1+json"})
        with open(manifest_path, "wb") as f:
            f.write(data)
    manifest = json.load(open(manifest_path))
    layer = manifest["layers"][0]
    digest = layer["digest"].split(":")[1]
    total = layer["size"]
    print("layer digest=%s size=%d (%.1f MB)" % (digest, total, total/1048576), flush=True)

    outfile = os.path.join(OUTDIR, "rootfs.tar.gz")
    mode = "ab" if os.path.exists(outfile) else "wb"
    done = os.path.getsize(outfile) if mode == "ab" else 0
    if done == total:
        print("already downloaded", flush=True)
    else:
        print("downloading from offset %d..." % done, flush=True)
        req = urllib.request.Request(
            REGISTRY + "/v2/%s/blobs/%s" % (REPO, "sha256:" + digest))
        req.add_header("Authorization", "Bearer " + token)
        if done:
            req.add_header("Range", "bytes=%d-" % done)
        with urllib.request.urlopen(req, timeout=120) as resp, open(outfile, mode) as f:
            if done and resp.status != 206:
                print("WARNING: server ignored Range, restarting", flush=True)
                f.close()
                os.remove(outfile)
                return main()
            chunk = 1024 * 1024
            last = time.time()
            last_bytes = done
            while True:
                buf = resp.read(chunk)
                if not buf:
                    break
                f.write(buf)
                done += len(buf)
                now = time.time()
                if now - last >= 5:
                    speed = (done - last_bytes) / (now - last) / 1048576
                    print("progress: %.1f/%.1f MB (%.1f%%)  %.2f MB/s" %
                          (done/1048576, total/1048576, done*100/total, speed), flush=True)
                    last, last_bytes = now, done
        print("download complete: %d bytes" % os.path.getsize(outfile), flush=True)

    # sha256 校验
    print("verifying sha256...", flush=True)
    h = hashlib.sha256()
    with open(outfile, "rb") as f:
        for block in iter(lambda: f.read(4*1024*1024), b""):
            h.update(block)
    actual = h.hexdigest()
    print("sha256=%s expected=%s %s" %
          (actual, digest, "OK" if actual == digest else "MISMATCH"), flush=True)
    if actual != digest:
        sys.exit(1)

if __name__ == "__main__":
    main()
