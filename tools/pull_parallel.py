#!/usr/bin/env python3
"""
并行分段下载 Redroid layer（8 线程），利用 registry 的 Range 支持。
"""
from pathlib import Path
import os, sys, time, json, urllib.request, hashlib
from concurrent.futures import ThreadPoolExecutor, as_completed

REGISTRY = "https://docker.1ms.run"
REPO = "redroid/redroid"
DIGEST = "sha256:698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
TOTAL = 693612895
CHUNKS = 8
OUT = str(Path(__file__).resolve().parents[1] / 'redroid15/rootfs.tar.gz')
PARTS = str(Path(__file__).resolve().parents[1] / 'redroid15/parts')
EXPECTED_SHA = "698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"

def get_token():
    url = REGISTRY + "/openapi/v1/auth/token?service=docker.1ms.run&scope=repository:redroid/redroid:pull"
    with urllib.request.urlopen(url, timeout=30) as r:
        d = json.load(r)
    return d.get("token", d.get("access_token", ""))

def download_part(idx, start, end, token, progress):
    partfile = f"{PARTS}/part.{idx:02d}"
    have = os.path.getsize(partfile) if os.path.exists(partfile) else 0
    size = end - start + 1
    if have == size:
        progress[idx] = size
        return idx, size
    mode = "ab" if have else "wb"
    req = urllib.request.Request(
        REGISTRY + "/v2/" + REPO + "/blobs/" + DIGEST)
    req.add_header("Authorization", "Bearer " + token)
    req.add_header("Range", f"bytes={start+have}-{end}")
    with urllib.request.urlopen(req, timeout=180) as resp:
        status = resp.status
        if status != 206:
            raise RuntimeError(f"part {idx}: expected 206, got {status}")
        with open(partfile, mode) as f:
            while True:
                buf = resp.read(256 * 1024)
                if not buf:
                    break
                f.write(buf)
                progress[idx] += len(buf)
    return idx, size

def main():
    os.makedirs(PARTS, exist_ok=True)
    token = get_token()
    print(f"token len={len(token)}", flush=True)
    chunk_size = TOTAL // CHUNKS
    ranges = []
    for i in range(CHUNKS):
        start = i * chunk_size
        end = (TOTAL - 1) if i == CHUNKS - 1 else (start + chunk_size - 1)
        ranges.append((i, start, end))
        pf = f"{PARTS}/part.{i:02d}"
        if os.path.exists(pf):
            print(f"  part {i}: resume from {os.path.getsize(pf)}/{end-start+1}", flush=True)

    progress = [0] * CHUNKS
    t0 = time.time()
    with ThreadPoolExecutor(max_workers=CHUNKS) as ex:
        futures = [ex.submit(download_part, i, s, e, token, progress)
                   for i, s, e in ranges]
        while True:
            done = sum(progress)
            elapsed = time.time() - t0
            speed = done / elapsed / 1048576 if elapsed else 0
            print(f"progress: {done/1048576:.0f}/{TOTAL/1048576:.0f} MB "
                  f"({done*100/TOTAL:.1f}%)  {speed:.2f} MB/s", flush=True)
            if all(f.done() for f in futures):
                break
            time.sleep(10)
        for f in futures:
            try:
                f.result()
            except Exception as e:
                print(f"ERROR: {e}", flush=True)
                sys.exit(1)

    print("assembling...", flush=True)
    with open(OUT, "wb") as out:
        for i, s, e in ranges:
            with open(f"{PARTS}/part.{i:02d}", "rb") as f:
                while True:
                    b = f.read(4 * 1024 * 1024)
                    if not b:
                        break
                    out.write(b)
    print(f"size={os.path.getsize(OUT)}", flush=True)
    h = hashlib.sha256()
    with open(OUT, "rb") as f:
        for b in iter(lambda: f.read(4 * 1024 * 1024), b""):
            h.update(b)
    ok = h.hexdigest() == EXPECTED_SHA
    print(f"sha256={h.hexdigest()} expected={EXPECTED_SHA} {'OK' if ok else 'MISMATCH'}", flush=True)
    sys.exit(0 if ok else 1)

if __name__ == "__main__":
    main()
