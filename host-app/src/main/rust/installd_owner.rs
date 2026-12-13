//! Single-UID installd ownership compatibility policy. Never changes kernel
//! credentials. C verifies an existing no-symlink inode owned by the real UID.
use core::{ffi::c_int, slice};

fn permits(
    role: bool,
    uid: u32,
    owner: u32,
    wanted_uid: u32,
    wanted_gid: u32,
    path: &[u8],
) -> bool {
    if !role || uid < 10000 || owner != uid || wanted_uid != 1000 || wanted_gid != 9997 {
        return false;
    }
    if path.contains(&0)
        || path
            .split(|b| *b == b'/')
            .skip(1)
            .any(|p| p.is_empty() || p == b"." || p == b"..")
    {
        return false;
    }
    [
        b"/data/misc/user".as_slice(),
        b"/data/misc/installd",
        b"/data/app",
        b"/data/user",
        b"/data/user_de",
    ]
    .iter()
    .any(|prefix| {
        path == *prefix || (path.starts_with(prefix) && path.get(prefix.len()) == Some(&b'/'))
    })
}

/// `path` is a validated read-only allocation of `len` bytes, relative to the
/// guest root (leading slash). Rejects null/empty/oversized ranges; allocation validity is the C caller contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_installd_owner_permitted(
    role: c_int,
    uid: u32,
    owner: u32,
    wanted_uid: u32,
    wanted_gid: u32,
    path: *const u8,
    len: usize,
) -> c_int {
    if path.is_null() || len == 0 || len > 4096 {
        return 0;
    }
    let bytes = unsafe { slice::from_raw_parts(path, len) };
    c_int::from(permits(
        role == 1,
        uid,
        owner,
        wanted_uid,
        wanted_gid,
        bytes,
    ))
}
