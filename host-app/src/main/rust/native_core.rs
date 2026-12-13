#![no_std]

use core::panic::PanicInfo;
unsafe extern "C" {
    fn abort() -> !;
}
#[panic_handler]
fn panic(_: &PanicInfo<'_>) -> ! {
    unsafe { abort() }
}

#[cfg(keal_vm_host)]
mod atomic_publish;
#[cfg(keal_vm_host)]
mod boot_unpack;
#[cfg(keal_vm_guest)]
mod bounded_paths;
#[cfg(keal_vm_guest)]
mod installd_owner;
mod display_bounds;
#[cfg(keal_vm_host)]
mod display_copy;

#[unsafe(no_mangle)]
pub extern "C" fn keal_vm_native_core_abi_version() -> u32 {
    2
}
