#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 解包 Redroid 15 rootfs.tar.gz
set -euo pipefail
SRC="${PROJECT_ROOT}/redroid15/rootfs.tar.gz"
DST="${PROJECT_ROOT}/redroid15/rootfs"
mkdir -p "$DST"

echo "=== 1. 列出 layer 顶层结构 ==="
tar -tzf "$SRC" | awk -F/ '{print $1}' | sort -u | head -40

echo "=== 2. 列出关键路径 ==="
tar -tzf "$SRC" | grep -E '^(system/bin/(servicemanager|linker64|app_process64|sh)|system/lib64/(libc\.so|libbinder\.so|libutils\.so|libcutils\.so|libbase\.so)|apex/com.android.runtime/)' | head -40

echo "=== 3. 完整解包 ==="
echo "目标: $DST"
tar -xzf "$SRC" -C "$DST"
echo "完成，占用空间:"
du -sh "$DST"
