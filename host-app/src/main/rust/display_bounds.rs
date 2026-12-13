//! Wire-level display frame validation. No allocation and no dereference of
//! untrusted memory beyond the fixed C ABI frame fields.
use core::ffi::c_int;

const MAGIC: u32 = 0x564d4631;
const MAX_BYTES: u64 = 64 * 1024 * 1024;

#[repr(C)]
pub struct VmDisplayFrame {
    pub magic: u32,
    pub version: u32,
    pub width: u32,
    pub height: u32,
    pub stride: u32,
    pub format: u32,
    pub sequence: u64,
    pub offset: u64,
    pub bytes: u64,
    pub token: [u8; 32],
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_display_dimensions(frame: *const VmDisplayFrame) -> c_int {
    if frame.is_null() {
        return 0;
    }
    let f = &*frame;
    if f.magic != MAGIC
        || f.version != 1
        || f.format != 1
        || f.sequence == 0
        || f.width == 0
        || f.height == 0
        || f.width > 4096
        || f.height > 4096
        || f.stride < f.width
        || f.stride > 8192
        || f.offset > MAX_BYTES
        || f.bytes > MAX_BYTES
    {
        return 0;
    }
    let rows = match (f.height as u64).checked_sub(1) {
        Some(v) => v,
        None => return 0,
    };
    let needed = match rows
        .checked_mul(f.stride as u64)
        .and_then(|v| v.checked_add(f.width as u64))
        .and_then(|v| v.checked_mul(4))
    {
        Some(v) => v,
        None => return 0,
    };
    if needed > f.bytes {
        return 0;
    }
    match f.offset.checked_add(f.bytes) {
        Some(end) if end <= MAX_BYTES => 1,
        _ => 0,
    }
}
