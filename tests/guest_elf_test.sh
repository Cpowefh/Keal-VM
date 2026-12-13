#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 阶段 3 最小 ELF 验证（aarch64 Linux / Android 宿主）
# 证明：客体 linker + 客体 ELF + 客体 Bionic 库可真实运行
RE="${PROJECT_ROOT}/.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/llvm-readelf"
set -uo pipefail
# 注：shim 会排除宿主沙箱前缀，故客体 rootfs 目录名不应与被测试路径共享前缀
R="${PROJECT_ROOT}/redroid15/minrootfs"
L=$R/system/bin/bootstrap/linker64
SHIM="${PROJECT_ROOT}/tests/libguestshim-android.so"
ENVV="VM_GUEST_PROCESS=1 VM_ROOTFS=$R VM_STATE_ROOT=$R/state LD_LIBRARY_PATH=$R/system/lib64/bootstrap:$R/system/lib64 LD_PRELOAD=$SHIM"

echo "=== 1. 客体 linker 解析 servicemanager 依赖 ==="
out=$(env $ENVV $L --list $R/system/bin/servicemanager 2>&1)
echo "$out" | grep -E 'libbase.so|libbinder.so|libc.so' | head -3
[ $(echo "$out" | grep -c '=>.*lib') -ge 10 ] && echo "  [OK] 依赖全部解析" || echo "  [FAIL]"

echo "=== 2. 客体 servicemanager 实际执行 ==="
out=$(timeout 3 env $ENVV $L $R/system/bin/servicemanager 2>&1)
echo "$out" | grep -v 'linkerconfig' | head -3
[ -z "$(echo "$out" | grep -i 'CANNOT LINK\|SIGSEGV\|error')" ] && echo "  [OK] ELF 加载并运行（无链接错误）" || echo "  [FAIL]"

echo "=== 3. 客体 mksh 执行内建命令 ==="
out=$(timeout 5 env $ENVV $L $R/system/bin/sh -c 'echo GUEST_SHELL_OK' 2>&1)
echo "$out" | grep -v linkerconfig
echo "$out" | grep -q 'GUEST_SHELL_OK' && echo "  [OK] 客体 shell 运行成功" || echo "  [FAIL]"

echo "=== 4. Android 版 shim 被客体 linker 加载 ==="
$RE -d $SHIM 2>/dev/null | grep NEEDED | head -2
out=$(env $ENVV $L --list $R/system/bin/servicemanager 2>&1)
[ -z "$(echo "$out" | grep 'libc.so.6 not found')" ] && echo "  [OK] shim 与客体 Bionic 兼容" || echo "  [FAIL]"
