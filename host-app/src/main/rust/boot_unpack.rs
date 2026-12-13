//! Streaming USTAR decoder. Stack buffers, checked slices and arithmetic;
//! owned file/gzip handles close on every Result error path. No std or alloc.
use core::ffi::{c_char, c_int, c_uint, c_ulong, c_void};
use core::ptr;

const EIO: c_int = 5;
const EEXIST: c_int = 17;
const EINVAL: c_int = 22;
const EFBIG: c_int = 27;
const ENAMETOOLONG: c_int = 36;
const ENOTSUP: c_int = 95;
const ECANCELED: c_int = 125;
const EINTR: c_int = 4;
const O_DIRECTORY: c_int = 0x10000;
const O_NOFOLLOW: c_int = 0x20000;
const O_CLOEXEC: c_int = 0x80000;
const O_WRONLY: c_int = 1;
const O_CREAT: c_int = 0x40;
const O_EXCL: c_int = 0x80;
type Outcome<T> = Result<T, c_int>;

unsafe extern "C" {
    fn __errno() -> *mut c_int;
    fn close(fd: c_int) -> c_int;
    fn dup(fd: c_int) -> c_int;
    fn openat(fd: c_int, path: *const c_char, flags: c_int, ...) -> c_int;
    fn mkdirat(fd: c_int, path: *const c_char, mode: c_uint) -> c_int;
    fn fchmod(fd: c_int, mode: c_uint) -> c_int;
    fn write(fd: c_int, data: *const u8, size: usize) -> isize;
    fn gzread(file: *mut c_void, out: *mut u8, size: c_uint) -> c_int;
    fn gzerror(file: *mut c_void, error: *mut c_int) -> *const c_char;
    fn gzeof(file: *mut c_void) -> c_int;
    fn gzclose(file: *mut c_void) -> c_int;
    fn crc32(crc: c_ulong, data: *const u8, length: c_uint) -> c_ulong;
    fn keal_vm_unpack_cancelled() -> c_int;
}
fn errno() -> c_int {
    unsafe { *__errno() }
}
fn cancelled() -> Outcome<()> {
    if unsafe { keal_vm_unpack_cancelled() } != 0 {
        Err(ECANCELED)
    } else {
        Ok(())
    }
}

struct Fd(c_int);
impl Drop for Fd {
    fn drop(&mut self) {
        unsafe {
            let saved = *__errno();
            close(self.0);
            *__errno() = saved;
        }
    }
}
impl Fd {
    fn open(parent: c_int, name: &[u8], flags: c_int, mode: c_uint) -> Outcome<Self> {
        if name.last() != Some(&0) {
            return Err(EINVAL);
        }
        let fd = unsafe { openat(parent, name.as_ptr().cast(), flags, mode) };
        if fd < 0 {
            Err(errno())
        } else {
            Ok(Self(fd))
        }
    }
    fn finish(self) -> Outcome<()> {
        let result = unsafe { close(self.0) };
        core::mem::forget(self); // close was attempted once; never retry close.
        if result == 0 {
            Ok(())
        } else {
            Err(EIO)
        }
    }
}
struct Gzip {
    raw: *mut c_void,
    crc: c_ulong,
    bytes: u64,
}
impl Drop for Gzip {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe {
                let saved = *__errno();
                gzclose(self.raw);
                *__errno() = saved;
            }
        }
    }
}
impl Gzip {
    fn chunk(&mut self, out: &mut [u8]) -> Outcome<usize> {
        if out.len() > c_uint::MAX as usize {
            return Err(EFBIG);
        }
        let n = unsafe { gzread(self.raw, out.as_mut_ptr(), out.len() as c_uint) };
        let mut error = 0;
        unsafe {
            gzerror(self.raw, &mut error);
        }
        if n < 0 || (error != 0 && error != 1) {
            return Err(EIO);
        }
        let n = n as usize;
        if n > out.len() {
            return Err(EIO);
        }
        if n != 0 {
            self.crc = unsafe { crc32(self.crc, out.as_ptr(), n as c_uint) };
            self.bytes = self.bytes.checked_add(n as u64).ok_or(EFBIG)?;
        }
        Ok(n)
    }
    fn exact(&mut self, mut out: &mut [u8]) -> Outcome<()> {
        while !out.is_empty() {
            cancelled()?;
            let size = out.len().min(65536);
            let n = self.chunk(&mut out[..size])?;
            if n == 0 {
                return Err(EIO);
            }
            out = &mut out[n..];
        }
        Ok(())
    }
    fn finish(mut self) -> Outcome<()> {
        let result = unsafe { gzclose(self.raw) };
        self.raw = ptr::null_mut();
        if result == 0 {
            Ok(())
        } else {
            Err(EIO)
        }
    }
}

pub fn octal(bytes: &[u8]) -> Outcome<u64> {
    let mut value = 0u64;
    for &byte in bytes {
        // Preserve the previous accepted octal profile exactly.
        if byte == 0 || byte == b' ' {
            continue;
        }
        if !(b'0'..=b'7').contains(&byte) {
            return Err(EINVAL);
        }
        value = value
            .checked_mul(8)
            .and_then(|n| n.checked_add((byte - b'0') as u64))
            .ok_or(EINVAL)?;
    }
    Ok(value)
}
fn field(bytes: &[u8]) -> &[u8] {
    &bytes[..bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len())]
}
pub fn safe_name(name: &[u8]) -> bool {
    if name.is_empty() || name[0] == b'/' || name.contains(&b'\\') || name.contains(&0) {
        return false;
    }
    let trimmed = name.strip_suffix(b"/").unwrap_or(name);
    !trimmed.is_empty()
        && trimmed
            .split(|&b| b == b'/')
            .all(|p| !p.is_empty() && p != b"." && p != b"..")
}
fn name(header: &[u8; 512], out: &mut [u8; 512]) -> Outcome<usize> {
    let base = field(&header[..100]);
    let prefix = field(&header[345..500]);
    let slash = usize::from(!prefix.is_empty());
    let size = prefix
        .len()
        .checked_add(slash)
        .and_then(|n| n.checked_add(base.len()))
        .ok_or(EINVAL)?;
    if size >= out.len() {
        return Err(EINVAL);
    }
    out[..prefix.len()].copy_from_slice(prefix);
    if slash != 0 {
        out[prefix.len()] = b'/';
    }
    out[prefix.len() + slash..size].copy_from_slice(base);
    out[size] = 0;
    if !safe_name(&out[..size]) {
        return Err(EINVAL);
    }
    Ok(size)
}
fn mkdir(parent: c_int, component: &[u8], dir_error: bool) -> Outcome<()> {
    let result = unsafe { mkdirat(parent, component.as_ptr().cast(), 0o700) };
    if result == 0 || errno() == EEXIST {
        Ok(())
    } else if dir_error {
        Err(EINVAL)
    } else {
        Err(errno())
    }
}
fn parent(root: c_int, path: &[u8], leaf: &mut [u8; 256]) -> Outcome<Fd> {
    let raw = unsafe { dup(root) };
    if raw < 0 {
        return Err(errno());
    }
    let mut current = Fd(raw);
    let path = path.strip_suffix(b"/").unwrap_or(path);
    let mut parts = path.split(|&b| b == b'/').peekable();
    while let Some(part) = parts.next() {
        if part.len() >= leaf.len() {
            return Err(ENAMETOOLONG);
        }
        leaf[..part.len()].copy_from_slice(part);
        leaf[part.len()] = 0;
        if parts.peek().is_none() {
            return Ok(current);
        }
        mkdir(current.0, &leaf[..=part.len()], false)?;
        current = Fd::open(
            current.0,
            &leaf[..=part.len()],
            O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW,
            0,
        )?;
    }
    Err(EINVAL)
}
fn all_write(fd: c_int, mut bytes: &[u8]) -> Outcome<()> {
    while !bytes.is_empty() {
        let n = unsafe { write(fd, bytes.as_ptr(), bytes.len()) };
        if n < 0 && errno() == EINTR {
            continue;
        }
        if n < 0 {
            return Err(errno());
        }
        if n == 0 {
            return Err(EIO);
        }
        let n = n as usize;
        if n > bytes.len() {
            return Err(EIO);
        }
        bytes = &bytes[n..];
    }
    Ok(())
}
fn decode(root: &Fd, stream: &mut Gzip, footer: &[u8; 8]) -> Outcome<c_int> {
    let mut header = [0u8; 512];
    let mut buffer = [0u8; 65536];
    let mut total = 0u64;
    let mut count = 0;
    let mut entries = 0u32;
    loop {
        stream.exact(&mut header)?;
        if header.iter().all(|&b| b == 0) {
            stream.exact(&mut header)?;
            if header.iter().any(|&b| b != 0) {
                return Err(EINVAL);
            }
            let mut trailer = 0usize;
            loop {
                let n = stream.chunk(&mut buffer)?;
                if n == 0 {
                    break;
                }
                cancelled()?;
                trailer = trailer.checked_add(n).ok_or(EFBIG)?;
                if trailer > 1048576 {
                    return Err(EFBIG);
                }
                if buffer[..n].iter().any(|&b| b != 0) {
                    return Err(EINVAL);
                }
            }
            let mut error = 0;
            unsafe {
                gzerror(stream.raw, &mut error);
            }
            if (error != 0 && error != 1) || unsafe { gzeof(stream.raw) } == 0 {
                return Err(EIO);
            }
            let expected_crc = u32::from_le_bytes(footer[..4].try_into().map_err(|_| EINVAL)?);
            let expected_bytes = u32::from_le_bytes(footer[4..].try_into().map_err(|_| EINVAL)?);
            if stream.crc as u32 != expected_crc || stream.bytes as u32 != expected_bytes {
                return Err(EIO);
            }
            return Ok(count);
        }
        let expected = octal(&header[148..156])?;
        let size = octal(&header[124..136])?;
        let mode = octal(&header[100..108])?;
        let checksum: u64 = header
            .iter()
            .enumerate()
            .map(|(i, &b)| {
                if (148..156).contains(&i) {
                    b' ' as u64
                } else {
                    b as u64
                }
            })
            .sum();
        if expected != checksum || &header[257..262] != b"ustar" {
            return Err(EINVAL);
        }
        entries = entries.checked_add(1).ok_or(EFBIG)?;
        if size > 536870912
            || total.checked_add(size).ok_or(EFBIG)? > 4294967296
            || entries > 100000
        {
            return Err(EFBIG);
        }
        let mut path = [0u8; 512];
        let length = name(&header, &mut path)?;
        let kind = header[156];
        if kind != 0 && kind != b'0' && kind != b'5' {
            return Err(ENOTSUP);
        }
        let mut leaf = [0u8; 256];
        let dir = parent(root.0, &path[..length], &mut leaf)?;
        let leaf_len = leaf.iter().position(|&b| b == 0).ok_or(ENAMETOOLONG)?;
        if kind == b'5' {
            if size != 0 {
                return Err(EINVAL);
            }
            mkdir(dir.0, &leaf[..=leaf_len], true)?;
            let _verified = Fd::open(
                dir.0,
                &leaf[..=leaf_len],
                O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC,
                0,
            )?;
            continue;
        }
        let file = Fd::open(
            dir.0,
            &leaf[..=leaf_len],
            O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
            0o600,
        )?;
        drop(dir);
        let mut left = size;
        while left != 0 {
            let n = left.min(buffer.len() as u64) as usize;
            stream.exact(&mut buffer[..n])?;
            all_write(file.0, &buffer[..n])?;
            left -= n as u64;
        }
        if unsafe { fchmod(file.0, if mode & 0o111 != 0 { 0o500 } else { 0o400 }) } != 0 {
            return Err(EIO);
        }
        file.finish()?;
        let padding = ((512 - size % 512) % 512) as usize;
        stream.exact(&mut buffer[..padding])?;
        total += size;
        count += 1;
    }
}

/// Takes ownership of root_fd and gzip (even on failure); footer points to
/// exactly eight readable bytes. C is responsible for validating ABI inputs.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn keal_vm_decode_boot_archive(
    root_fd: c_int,
    gzip: *mut c_void,
    footer: *const u8,
) -> c_int {
    let root = Fd(root_fd);
    let mut stream = Gzip {
        raw: gzip,
        crc: crc32(0, ptr::null(), 0),
        bytes: 0,
    };
    if gzip.is_null() || footer.is_null() || root_fd < 0 {
        *__errno() = EINVAL;
        return -1;
    }
    let footer: &[u8; 8] = &*footer.cast();
    let result = decode(&root, &mut stream, footer);
    let close_result = stream.finish();
    drop(root);
    match (result, close_result) {
        (_, Err(error)) | (Err(error), _) => {
            *__errno() = error;
            -1
        }
        (Ok(count), Ok(())) => count,
    }
}
