//! The app's Rust library: qt/rust/README.md. Its C API is `include/xqt_rust.h`; each feature is a cargo feature with
//! a module of its own, so one can go without the others.

mod guard;

#[cfg(feature = "typst")]
pub mod engine;
#[cfg(feature = "typst")]
mod ffi;
#[cfg(feature = "typst")]
pub mod ide;
#[cfg(feature = "typst")]
mod places;
#[cfg(feature = "typst")]
pub use places::{Place, Spot};

/// Changes with every incompatible change of `xqt_rust.h`; the app takes the version it was made for and no other.
pub const ABI_VERSION: u32 = 5;

#[no_mangle]
pub extern "C" fn xqt_rust_abi_version() -> u32 {
    ABI_VERSION
}
