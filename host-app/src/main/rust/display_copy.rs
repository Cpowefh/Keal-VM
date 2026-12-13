//! Bounded padded-RGBA to tightly-packed copy used by the production host sink.
//! C owns mapping/allocation lifetime; Rust owns dimension/offset arithmetic and
//! slice ranges. Caller must provide readable/writable non-overlapping regions.
use core::ffi::c_int;

#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_copy_rgba_rows(
    source: *const u8,
    source_bytes: usize,
    destination: *mut u8,
    destination_bytes: usize,
    width: u32,
    height: u32,
    stride: u32,
) -> c_int {
    if source.is_null()
        || destination.is_null()
        || width == 0
        || height == 0
        || width > 4096
        || height > 4096
        || stride < width
        || stride > 8192
        || source_bytes > 64 * 1024 * 1024
        || destination_bytes > 64 * 1024 * 1024
    {
        return 22;
    }
    let row = match (width as usize).checked_mul(4) {
        Some(v) => v,
        None => return 75,
    };
    let step = match (stride as usize).checked_mul(4) {
        Some(v) => v,
        None => return 75,
    };
    let output = match row.checked_mul(height as usize) {
        Some(v) => v,
        None => return 75,
    };
    let needed = match (height as usize - 1)
        .checked_mul(step)
        .and_then(|v| v.checked_add(row))
    {
        Some(v) => v,
        None => return 75,
    };
    if needed > source_bytes || output > destination_bytes {
        return 22;
    }
    let source_start = source as usize;
    let destination_start = destination as usize;
    let source_end = match source_start.checked_add(needed) {
        Some(v) => v,
        None => return 75,
    };
    let destination_end = match destination_start.checked_add(output) {
        Some(v) => v,
        None => return 75,
    };
    if source_start < destination_end && destination_start < source_end {
        return 22;
    }
    let input = unsafe { core::slice::from_raw_parts(source, needed) };
    let target = unsafe { core::slice::from_raw_parts_mut(destination, output) };
    for y in 0..height as usize {
        target[y * row..(y + 1) * row].copy_from_slice(&input[y * step..y * step + row]);
    }
    0
}
