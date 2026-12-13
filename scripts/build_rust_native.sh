#!/data/data/com.termux/files/usr/bin/bash
# Build only no_std/core Rust native primitives; no APK/boot changes.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MODE="${1:?usage: build_rust_native.sh host|guest output.a [NDK-prebuilt]}"
OUTPUT="${2:?output archive required}"
NDK="${3:-${ANDROID_SDK_ROOT:-$ROOT/.toolchain/android-sdk}/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64}"
case "$MODE" in host|guest) ;; *) echo 'Unknown Rust native role' >&2; exit 2;; esac
CC="$NDK/bin/aarch64-linux-android35-clang"
RUSTC="${RUSTC:-$(command -v rustc)}"
mkdir -p "$(dirname "$OUTPUT")"
OUTDIR="$(cd "$(dirname "$OUTPUT")" && pwd)"
OUTPUT="$OUTDIR/$(basename "$OUTPUT")"
TMP="$OUTDIR/rust-tmp-$MODE"
mkdir -p "$TMP"
# LTO imports only reachable core code into our object. Without it the
# prebuilt unwind-enabled core object is pulled in wholesale and leaves
# rust_eh_personality undefined, even though THIS crate is panic=abort.
# Never add a fake personality or silently enable unwinding to hide that.
TMPDIR="$TMP" "$RUSTC" --edition=2021 --crate-name "keal_vm_native_$MODE" \
 --crate-type staticlib --target aarch64-linux-android --emit=link \
 --cfg "keal_vm_$MODE" --check-cfg 'cfg(keal_vm_host)' --check-cfg 'cfg(keal_vm_guest)' \
 -D warnings -C panic=abort -C opt-level=2 -C relocation-model=pic \
 -C lto=fat -C codegen-units=1 \
 -C linker="$CC" -C link-arg=--sysroot="$NDK/sysroot" \
 -C link-arg=-L"$NDK/sysroot/usr/lib/aarch64-linux-android/35" \
 -C link-arg=-Wl,-Bdynamic "$ROOT/host-app/src/main/rust/native_core.rs" -o "$OUTPUT"
# An archive of Rust objects is not static libc. The final ELF link remains
# NDK/Bionic dynamic; check symbols without a pipefail/SIGPIPE false positive.
nm -g --defined-only "$OUTPUT" > "$OUTPUT.symbols"
for symbol in keal_vm_native_core_abi_version keal_vm_display_dimensions; do
 grep -F " T $symbol" "$OUTPUT.symbols" >/dev/null || { echo "Missing $symbol" >&2; exit 1; }
done
if [ "$MODE" = host ];then
 for symbol in keal_vm_publish_noreplace_rust keal_vm_decode_boot_archive;do
  grep -F " T $symbol" "$OUTPUT.symbols" >/dev/null || exit 1
 done
else
 grep -F ' T keal_vm_normalize_path' "$OUTPUT.symbols" >/dev/null || exit 1
fi
printf 'RUST_NATIVE_OK role=%s output=%s\n' "$MODE" "$OUTPUT"
