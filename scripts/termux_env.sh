# Source this file; it does not modify global shell configuration or LD variables.
export KEAL_VM_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$KEAL_VM_ROOT/.toolchain/android-sdk}"
export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/30.0.15729638"
