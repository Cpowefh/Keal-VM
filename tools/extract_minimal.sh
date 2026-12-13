#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 从 Redroid layer 中只解出最小 ELF 验证所需文件
set -euo pipefail
SRC="${PROJECT_ROOT}/redroid15/rootfs.tar.gz"
DST="${PROJECT_ROOT}/redroid15/minrootfs"
mkdir -p "$DST"

echo "=== 解出关键目录（system/bin 子集 + lib64 + apex runtime）==="
tar -xzf "$SRC" -C "$DST" \
  system/bin/servicemanager \
  system/bin/linker64 \
  system/bin/sh \
  system/bin/logd \
  system/lib64/ \
  system/apex/com.android.runtime.apex \
  apex/ 2>/dev/null || true

echo "=== 解包后大小 ==="
du -sh "$DST"
echo "=== 关键文件 ==="
for f in system/bin/servicemanager system/bin/linker64 system/bin/sh; do
  [ -f "$DST/$f" ] && echo "OK $f ($(stat -c %s "$DST/$f") bytes)" || echo "MISSING $f"
done

echo "=== servicemanager 依赖 (llvm-readelf) ==="
RE="${PROJECT_ROOT}/.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/llvm-readelf"
$RE -d "$DST/system/bin/servicemanager" 2>/dev/null | grep NEEDED || true

echo "=== linker64 ELF 头 ==="
$RE -h "$DST/system/bin/linker64" 2>/dev/null | grep -E 'Type:|Machine:' | head -3
echo "=== servicemanager ELF 头 ==="
$RE -h "$DST/system/bin/servicemanager" 2>/dev/null | grep -E 'Type:|Machine:' | head -3
