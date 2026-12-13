use core::ffi::{c_char, c_int, c_long};

const SYS_RENAMEAT2: c_long = 276;
const AT_FDCWD: c_long = -100;
const RENAME_NOREPLACE: c_long = 1;

unsafe extern "C" {
    fn syscall(number: c_long, ...) -> c_long;
}

/// Rust implementation of the small atomic publish primitive used by the
/// native host. The JNI/error-code adapter remains in C; this function only
/// performs the Android/Linux renameat2 syscall and returns 0 or -1.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_publish_noreplace_rust(
    source: *const c_char,
    target: *const c_char,
) -> c_int {
    if source.is_null() || target.is_null() || *source == 0 || *target == 0 {
        return -1;
    }
    let result = syscall(
        SYS_RENAMEAT2,
        AT_FDCWD,
        source,
        AT_FDCWD,
        target,
        RENAME_NOREPLACE,
    );
    if result == 0 {
        0
    } else {
        -1
    }
}
