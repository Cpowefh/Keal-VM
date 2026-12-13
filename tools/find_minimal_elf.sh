#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 从 Redroid rootfs 里找出servicemanager及其依赖，用于最小 ELF 验证
set -euo pipefail
ROOT=${1:-"${PROJECT_ROOT}/redroid15/rootfs"}
OUT="${PROJECT_ROOT}/minimal-elf"
mkdir -p "$OUT"

echo "=== 1. 关键可执行文件 ==="
for f in system/bin/servicemanager system/bin/hwservicemanager vendor/bin/vndservicemanager \
         system/bin/app_process64 system/bin/linker64 system/bin/sh; do
  if [ -f "$ROOT/$f" ]; then
    printf "  %-40s %s\n" "$f" "$(du -h "$ROOT/$f" | cut -f1)"
  fi
done

echo "=== 2. servicemanager 的动态依赖 ==="
NDK_READELF="${PROJECT_ROOT}/.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/llvm-readelf"
if [ -f "$ROOT/system/bin/servicemanager" ]; then
  $NDK_READELF -d "$ROOT/system/bin/servicemanager" 2>/dev/null | grep NEEDED
fi

echo "=== 3. 依赖库搜索 ==="
for lib in $( $NDK_READELF -d "$ROOT/system/bin/servicemanager" 2>/dev/null | grep NEEDED | sed 's/.*\[\(.*\)\]/\1/' ); do
  found=$(find "$ROOT" -name "$lib" -type f 2>/dev/null | head -3)
  echo "  $lib -> ${found:-NOT FOUND}"
done

echo "=== 4. APEX 布局 ==="
find "$ROOT/apex" -maxdepth 2 -type d 2>/dev/null | head -30
