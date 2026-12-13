//! Bounded path parsing: unsafe exists only at the C ABI boundary. Parsing
//! and normalization use checked slices; no global mutable state or heap.
use core::ffi::{c_char, c_int};
use core::slice;

const EINVAL: c_int = 22;
const EACCES: c_int = 13;
const ENAMETOOLONG: c_int = 36;
unsafe extern "C" {
    fn __errno() -> *mut c_int;
}

pub fn normalize(input: &[u8], output: &mut [u8]) -> Result<usize, c_int> {
    if input.first() != Some(&b'/') {
        return Err(EINVAL);
    }
    if output.len() < 2 {
        return Err(ENAMETOOLONG);
    }
    let mut used = 1;
    output[0] = b'/';
    output[1] = 0;
    for part in input.split(|byte| *byte == b'/') {
        if part.is_empty() || part == b"." {
            continue;
        }
        if part == b".." {
            if used == 1 {
                return Err(EACCES);
            }
            while used > 1 && output[used - 1] != b'/' {
                used -= 1;
            }
            if used > 1 {
                used -= 1;
            }
        } else {
            if part.contains(&0) {
                return Err(EINVAL);
            }
            let slash = usize::from(used > 1);
            let end = used
                .checked_add(slash)
                .and_then(|n| n.checked_add(part.len()))
                .ok_or(ENAMETOOLONG)?;
            if end >= output.len() {
                return Err(ENAMETOOLONG);
            }
            if slash != 0 {
                output[used] = b'/';
                used += 1;
            }
            output[used..end].copy_from_slice(part);
            used = end;
        }
        output[used] = 0;
    }
    Ok(used)
}

/// C contract: input is a valid C string, output is a writable allocation of
/// capacity bytes, and the ranges do not overlap. scan_bound is provided by C
/// strnlen; no unbounded strlen or fabricated 4096-byte Rust input slice.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_normalize_path(
    input: *const c_char,
    input_len: usize,
    output: *mut c_char,
    capacity: usize,
) -> c_int {
    if input.is_null() || output.is_null() || input_len > 4096 || capacity > isize::MAX as usize {
        *__errno() = EINVAL;
        return -1;
    }
    let source = slice::from_raw_parts(input.cast(), input_len);
    let destination = slice::from_raw_parts_mut(output.cast(), capacity);
    match normalize(source, destination) {
        Ok(_) => 0,
        Err(error) => {
            *__errno() = error;
            -1
        }
    }
}
