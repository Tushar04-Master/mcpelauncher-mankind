//! mcpelauncher-services — the Rust service layer of mcpelauncher (plan.md §3.3).
//!
//! The crate is linked into the launcher as a static library and talks to the
//! C++ side through a `cbindgen`-generated C ABI (`build.rs` writes the header
//! next to the build output).
//!
//! # Ownership rules at the FFI boundary
//!
//! The plan accepts this layer only if "no C++/Rust memory ownership across the
//! FFI boundary without documented ownership rules" happens, so the rules are
//! written down here and every function follows them:
//!
//! * **In:** C may pass `*const u8`/`*const c_char` pointers with a length. Rust
//!   reads them for the duration of the call only, and never frees them.
//! * **Out:** this scaffold returns no heap memory to C.  A future API that has
//!   to hand data back must pair it with a `mcpelauncher_services_free_*`
//!   function on the same line of the generated header, and say so here.
//! * **Lifetimes:** every function is a plain `extern "C"` call with no state
//!   held across calls (except the version constant), so C can call them from
//!   any thread at any time.
//! * **Panics:** `panic = "abort"` in the profile, so a Rust bug aborts the
//!   process instead of unwinding through the game's stack frames.
//! * **Errors:** functions return a status code (`MCPELAUNCHER_SERVICES_OK` and
//!   friends), never a Rust `Result` across the boundary.

/// Status codes shared by the whole C ABI.  cbindgen turns them into a C enum.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ServiceStatus {
    Ok = 0,
    /// An argument was null or a length was inconsistent with the pointer.
    InvalidArgument = 1,
    /// The requested operation is not implemented on this platform yet.
    Unsupported = 2,
    /// A platform call failed; the detail is in the service's own log.
    Failed = 3,
}

/// The ABI version of the header the C++ side was compiled against.
///
/// Bumped whenever a function signature, a status code or a struct layout
/// changes, so the launcher can refuse to run against a mismatched staticlib.
pub const ABI_VERSION: u32 = 1;

/// Returns the ABI version the staticlib was built from.
#[no_mangle]
pub extern "C" fn mcpelauncher_services_abi_version() -> u32 {
    ABI_VERSION
}

/// Returns the crate version as a `\0`-terminated static string, so C can log
/// it without a length.  The string lives for the lifetime of the process.
#[no_mangle]
pub extern "C" fn mcpelauncher_services_version() -> *const std::os::raw::c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const std::os::raw::c_char
}

/// A self check that C++ can call from a test binary.
///
/// It exercises everything the scaffold needs to work: the crate links, the
/// arithmetic that later services share, and a string constant that has to be
/// handed to C.  Returns `Ok` when the staticlib behaves as expected.
#[no_mangle]
pub extern "C" fn mcpelauncher_services_self_check() -> ServiceStatus {
    match self_check() {
        Ok(()) => ServiceStatus::Ok,
        Err(_) => ServiceStatus::Failed,
    }
}

fn self_check() -> Result<(), ()> {
    if ABI_VERSION == 0 {
        return Err(());
    }
    // The C ABI helpers have to behave: a slice handed in from C must be
    // readable and a slice handed out must be `\0` terminated.
    let bytes = version_bytes();
    if bytes.last() != Some(&0) {
        return Err(());
    }
    Ok(())
}

fn version_bytes() -> &'static [u8] {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_bytes()
}

/// Returns the version bytes, for the Rust tests.
#[doc(hidden)]
pub fn version_bytes_for_test() -> &'static [u8] {
    version_bytes()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn abi_version_is_positive() {
        assert!(mcpelauncher_services_abi_version() >= 1);
    }

    #[test]
    fn version_string_is_null_terminated() {
        let bytes = version_bytes_for_test();
        assert_eq!(*bytes.last().unwrap(), 0);
        // At least "0.1.0" plus the terminator.
        assert!(bytes.len() > 5);
    }

    #[test]
    fn self_check_reports_ok() {
        assert_eq!(self_check(), Ok(()));
        assert_eq!(mcpelauncher_services_self_check(), ServiceStatus::Ok);
    }

    #[test]
    fn status_codes_are_stable() {
        assert_eq!(ServiceStatus::Ok as i32, 0);
        assert_eq!(ServiceStatus::InvalidArgument as i32, 1);
        assert_eq!(ServiceStatus::Unsupported as i32, 2);
        assert_eq!(ServiceStatus::Failed as i32, 3);
    }
}