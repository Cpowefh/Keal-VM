#![no_std]
#![no_main]

use core::panic::PanicInfo;

unsafe extern "C" {
    fn write(fd: i32, buffer: *const u8, count: usize) -> isize;
    fn _exit(status: i32) -> !;
}

#[panic_handler]
fn panic(_: &PanicInfo<'_>) -> ! {
    unsafe { _exit(127) }
}

#[unsafe(no_mangle)]
pub extern "C" fn main() -> i32 {
    static MESSAGE: &[u8] = b"Hello World from Rust on Android Bionic\n";
    unsafe {
        let _ = write(1, MESSAGE.as_ptr(), MESSAGE.len());
    }
    0
}
