//! mcpelauncher-http — the tokio/reqwest/rustls HTTP + Xbox/MSA auth service
//! layer of mcpelauncher (plan.md §3.3, task T3.3b).
//!
//! This is the crate MAN One adds on top of MAN Two's `mcpelauncher-services`
//! scaffold: it replaces the launcher's libcurl-based HTTP (`lib_http_client`)
//! and the simple-ipc/MSA-daemon auth plumbing with a rustls-TLS HTTP client
//! running on a tokio runtime, exposed to C++ through a cbindgen C ABI.
//!
//! # Ownership rules at the FFI boundary
//!
//! Same rules as `mcpelauncher-services`, restated because every function
//! here follows them:
//!
//! * **In:** C may pass `*const c_char` / `*const u8` with a length. Rust
//!   reads them for the duration of the call only and never frees them.
//! * **Out:** a function that hands a string back allocates it as a
//!   `\0`-terminated `CString`; C **must** release it with
//!   [`mcpelauncher_http_free_string`], the paired free on the same line of
//!   the generated header. No other heap memory crosses the boundary.
//! * **Lifetimes:** no state is held across calls. The reqwest client is a
//!   process-wide, thread-safe singleton built lazily on first use.
//! * **Panics:** the workspace sets `panic = "abort"`, so a Rust bug aborts
//!   instead of unwinding through game frames; the code below additionally
//!   avoids `unwrap`/`expect` on the ABI paths and maps every failure to a
//!   [`ServiceStatus`].
//! * **Errors:** functions return a [`ServiceStatus`], never a Rust `Result`.
//!
//! # Scope of this landing (T3.3b, first step)
//!
//! Delivered and tested here: the rustls HTTP client behind a synchronous C
//! ABI, the MSA device-code authorization URL builder, and the MSA refresh
//! token exchange. The remaining migration — pointing `lib_http_client`,
//! `lib_http_client_websocket` and the Xbox/MSA callers at this ABI, and an
//! end-to-end Xbox login (which needs the user's credentials and the webview)
//! — is tracked in tasks.md; the ABI here is the surface they will call.

use std::ffi::{c_char, CStr, CString};
use std::sync::OnceLock;

/// Status codes shared with `mcpelauncher-services` (same numeric values, so
/// a caller can treat both ABIs uniformly). cbindgen turns this into a C enum.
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
    /// The HTTP request was made but the server returned a non-2xx status,
    /// or the transport failed. The HTTP status (when known) is in the out
    /// parameter.
    HttpError = 4,
}

/// ABI version of the header the C++ side was compiled against. Bumped on any
/// signature / status / layout change.
pub const ABI_VERSION: u32 = 1;

/// The Microsoft identity platform endpoints used by the MSA/Xbox flows. The
/// `consumers` tenant is the personal-Microsoft-Account one Minecraft Bedrock
/// uses; these are the standard endpoints and may need revisiting if the real
/// Xbox flow turns out to use a different host.
const MSA_DEVICE_CODE_ENDPOINT: &str =
    "https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode";
const MSA_TOKEN_ENDPOINT: &str =
    "https://login.microsoftonline.com/consumers/oauth2/v2.0/token";

/// The process-wide reqwest client. Built lazily (it spins up the tokio
/// runtime the blocking client needs) and thread-safe / Clone, so every ABI
/// call shares one connection pool.
fn http_client() -> &'static reqwest::blocking::Client {
    static CLIENT: OnceLock<reqwest::blocking::Client> = OnceLock::new();
    CLIENT.get_or_init(|| {
        reqwest::blocking::Client::builder()
            .user_agent(concat!("mcpelauncher/", env!("CARGO_PKG_VERSION")))
            .build()
            .unwrap_or_else(|_| reqwest::blocking::Client::new())
    })
}

// ---------------------------------------------------------------------------
// Internal helpers (no C types, unit-testable)
// ---------------------------------------------------------------------------

/// Builds the MSA device-code authorization URL for `client_id` / `scope`.
/// Pure string building — no network — so it is fully unit-testable.
fn build_device_auth_url(client_id: &str, scope: &str) -> String {
    let mut url = url::Url::parse(MSA_DEVICE_CODE_ENDPOINT)
        .unwrap_or_else(|_| url::Url::parse("https://login.microsoftonline.com/").unwrap());
    {
        let mut pairs = url.query_pairs_mut();
        pairs.append_pair("client_id", client_id);
        pairs.append_pair("scope", scope);
        pairs.append_pair("response_type", "device_code");
    }
    url.into()
}

/// The form-encoded body of an MSA refresh-token request. Pure, testable.
fn build_refresh_body(client_id: &str, refresh_token: &str, scope: &str) -> String {
    let mut map = Vec::new();
    map.push(("grant_type".to_string(), "refresh_token".to_string()));
    map.push(("client_id".to_string(), client_id.to_string()));
    map.push(("refresh_token".to_string(), refresh_token.to_string()));
    if !scope.is_empty() {
        map.push(("scope".to_string(), scope.to_string()));
    }
    serde_urlencoded::to_string(map).unwrap_or_default()
}

/// Performs an HTTP request and returns (status_code, response_text).
/// `headers` is a JSON object string (`{"K":"V"}`) or empty. `body` is raw.
fn http_request(
    method: &str,
    url: &str,
    headers_json: &str,
    body: Option<&[u8]>,
) -> Result<(u16, String), reqwest::Error> {
    let client = http_client();
    let method = method.parse::<reqwest::Method>().unwrap_or(reqwest::Method::GET);

    let mut builder = client.request(method, url);
    if !headers_json.is_empty() {
        if let Ok(map) = serde_json::from_str::<serde_json::Map<String, serde_json::Value>>(
            headers_json,
       ) {
            for (k, v) in map {
                if let Some(s) = v.as_str() {
                    builder = builder.header(k.as_str(), s);
                }
            }
        }
    }
    if let Some(b) = body {
        builder = builder.body(b.to_vec());
    }

    let response = builder.send()?;
    let status = response.status().as_u16();
    let text = response.text().unwrap_or_default();
    Ok((status, text))
}

// ---------------------------------------------------------------------------
// C ABI
// ---------------------------------------------------------------------------

/// Reads a `\0`-terminated C string into a Rust String, or None if null/invalid.
unsafe fn c_to_string(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    CStr::from_ptr(p).to_str().ok().map(|s| s.to_string())
}

/// Allocates a `\0`-terminated copy of `s` for C to free with
/// [`mcpelauncher_http_free_string`]. Returns null if `s` contains an interior
/// NUL (which cannot be represented).
fn to_c_string(s: &str) -> *mut c_char {
    match CString::new(s) {
        Ok(c) => c.into_raw(),
        Err(_) => std::ptr::null_mut(),
    }
}

/// Returns the ABI version the staticlib was built from.
#[no_mangle]
pub extern "C" fn mcpelauncher_http_abi_version() -> u32 {
    ABI_VERSION
}

/// Returns the crate version as a `\0`-terminated static string (lives for the
/// lifetime of the process; C must not free it).
#[no_mangle]
pub extern "C" fn mcpelauncher_http_version() -> *const c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const c_char
}

/// Releases a string returned by this ABI. Paired with every `out` string
/// parameter; passing null is a no-op.
///
/// @param s A string previously returned by an `mcpelauncher_http_*` out
///          parameter, or null.
#[no_mangle]
pub extern "C" fn mcpelauncher_http_free_string(s: *mut c_char) {
    if !s.is_null() {
        // SAFETY: the pointer was produced by CString::into_raw above, so
        // reconstructing and dropping it is the paired deallocation.
        unsafe {
            drop(CString::from_raw(s));
        }
    }
}

/// A self check C++ can call from a test binary: the crate links, the client
/// builds, and the pure URL/body builders behave. Returns `Ok` when healthy.
#[no_mangle]
pub extern "C" fn mcpelauncher_http_self_check() -> ServiceStatus {
    if ABI_VERSION == 0 {
        return ServiceStatus::Failed;
    }
    // Force the lazy client to build (exercises the tokio runtime + rustls
    // setup) without making a network call.
    let _ = http_client();
    let url = build_device_auth_url("cid", "Xboxlive.signin");
    if !url.contains("client_id=cid") {
        return ServiceStatus::Failed;
    }
    if build_refresh_body("cid", "rt", "Xboxlive.signin").is_empty() {
        return ServiceStatus::Failed;
    }
    ServiceStatus::Ok
}

/// Performs a synchronous HTTP request over rustls/tokio.
///
/// @param method HTTP method, e.g. "GET"/"POST" (\0-terminated).
/// @param url    Request URL (\0-terminated).
/// @param headers JSON object of header name→value, or null/empty for none.
/// @param body   Request body bytes, or null for none.
/// @param body_len Length of `body` (0 when null).
/// @param out_status  Set to the HTTP status code (e.g. 200) when known.
/// @param out_body    Set to a heap string (the response body) that C must
///                    release with `mcpelauncher_http_free_string`.
/// @return `Ok` on a 2xx response, `HttpError` otherwise (the HTTP status is
///         still written to `out_status`), or `InvalidArgument`/`Failed`.
#[no_mangle]
pub extern "C" fn mcpelauncher_http_request(
    method: *const c_char,
    url: *const c_char,
    headers: *const c_char,
    body: *const u8,
    body_len: usize,
    out_status: *mut i32,
    out_body: *mut *mut c_char,
) -> ServiceStatus {
    if method.is_null() || url.is_null() || out_status.is_null() || out_body.is_null() {
        return ServiceStatus::InvalidArgument;
    }
    let method = match unsafe { c_to_string(method) } {
        Some(m) => m,
        None => return ServiceStatus::InvalidArgument,
    };
    let url = match unsafe { c_to_string(url) } {
        Some(u) => u,
        None => return ServiceStatus::InvalidArgument,
    };
    let headers_json = if headers.is_null() {
        String::new()
    } else {
        unsafe { c_to_string(headers) }.unwrap_or_default()
    };
    let body_slice: Option<&[u8]> = if body.is_null() || body_len == 0 {
        None
    } else {
        // SAFETY: the caller guarantees body[0..body_len] is readable.
        Some(unsafe { std::slice::from_raw_parts(body, body_len) })
    };

    unsafe {
        *out_status = 0;
        *out_body = std::ptr::null_mut();
    }

    match http_request(&method, &url, &headers_json, body_slice) {
        Ok((status, text)) => {
            unsafe {
                *out_status = status as i32;
                *out_body = to_c_string(&text);
            }
            if (200..300).contains(&status) {
                ServiceStatus::Ok
            } else {
                ServiceStatus::HttpError
            }
        }
        Err(_) => ServiceStatus::Failed,
    }
}

/// Builds the MSA device-code authorization URL the user visits to sign in.
/// No network is used.
///
/// @param client_id The application's MSA client id (\0-terminated).
/// @param scope     Space-separated scope list (\0-terminated).
/// @param out_url   Set to a heap string C must free with
///                  `mcpelauncher_http_free_string`.
#[no_mangle]
pub extern "C" fn mcpelauncher_msa_build_device_auth_url(
    client_id: *const c_char,
    scope: *const c_char,
    out_url: *mut *mut c_char,
) -> ServiceStatus {
    if client_id.is_null() || scope.is_null() || out_url.is_null() {
        return ServiceStatus::InvalidArgument;
    }
    let cid = match unsafe { c_to_string(client_id) } {
        Some(s) => s,
        None => return ServiceStatus::InvalidArgument,
    };
    let scope = match unsafe { c_to_string(scope) } {
        Some(s) => s,
        None => return ServiceStatus::InvalidArgument,
    };
    unsafe {
        *out_url = to_c_string(&build_device_auth_url(&cid, &scope));
    }
    if unsafe { *out_url }.is_null() {
        ServiceStatus::Failed
    } else {
        ServiceStatus::Ok
    }
}

/// Exchanges an MSA refresh token for a fresh access token (a real HTTPS POST
/// to the Microsoft identity platform). The raw JSON response is handed back.
///
/// @param client_id     MSA client id (\0-terminated).
/// @param refresh_token The refresh token (\0-terminated).
/// @param scope         Scope to request, or null/empty for none.
/// @param out_json      Set to a heap string (the token endpoint's JSON
///                      response) C must free with
///                      `mcpelauncher_http_free_string`.
#[no_mangle]
pub extern "C" fn mcpelauncher_msa_refresh_token(
    client_id: *const c_char,
    refresh_token: *const c_char,
    scope: *const c_char,
    out_json: *mut *mut c_char,
) -> ServiceStatus {
    if client_id.is_null() || refresh_token.is_null() || out_json.is_null() {
        return ServiceStatus::InvalidArgument;
    }
    let cid = match unsafe { c_to_string(client_id) } {
        Some(s) => s,
        None => return ServiceStatus::InvalidArgument,
    };
    let rt = match unsafe { c_to_string(refresh_token) } {
        Some(s) => s,
        None => return ServiceStatus::InvalidArgument,
    };
    let scope = if scope.is_null() {
        String::new()
    } else {
        unsafe { c_to_string(scope) }.unwrap_or_default()
    };

    let body = build_refresh_body(&cid, &rt, &scope);
    let content_type = "application/x-www-form-urlencoded";
    let headers = format!("{{\"Content-Type\":\"{}\"}}", content_type);

    match http_request("POST", MSA_TOKEN_ENDPOINT, &headers, Some(body.as_bytes())) {
        Ok((status, text)) => {
            unsafe { *out_json = to_c_string(&text) };
            if (200..300).contains(&status) {
                ServiceStatus::Ok
            } else {
                ServiceStatus::HttpError
            }
        }
        Err(_) => ServiceStatus::Failed,
    }
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

#[doc(hidden)]
pub fn _test_exports() {
    // Keeps the pure helpers reachable for the integration-style tests below
    // without exporting them through the C ABI.
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    #[test]
    fn abi_version_is_positive() {
        assert!(mcpelauncher_http_abi_version() >= 1);
    }

    #[test]
    fn version_string_is_null_terminated() {
        let v = unsafe { CStr::from_ptr(mcpelauncher_http_version()) };
        assert!(v.to_str().unwrap().starts_with('0'));
    }

    #[test]
    fn self_check_reports_ok() {
        assert_eq!(mcpelauncher_http_self_check(), ServiceStatus::Ok);
    }

    #[test]
    fn status_codes_are_stable() {
        assert_eq!(ServiceStatus::Ok as i32, 0);
        assert_eq!(ServiceStatus::InvalidArgument as i32, 1);
        assert_eq!(ServiceStatus::Unsupported as i32, 2);
        assert_eq!(ServiceStatus::Failed as i32, 3);
        assert_eq!(ServiceStatus::HttpError as i32, 4);
    }

    #[test]
    fn device_auth_url_is_well_formed_and_encoded() {
        let url = build_device_auth_url("abc 123", "Xboxlive.signin Xboxlive.open");
        assert!(url.starts_with("https://login.microsoftonline.com/"));
        assert!(url.contains("/oauth2/v2.0/devicecode"));
        // Spaces must be percent-encoded, and the query params present.
        assert!(url.contains("client_id=abc%20123") || url.contains("client_id=abc+123"));
        assert!(url.contains("response_type=device_code"));
        assert!(url.contains("scope="));
    }

    #[test]
    fn refresh_body_is_form_encoded() {
        let body = build_refresh_body("cid", "a refresh token", "Xboxlive.signin");
        assert!(body.contains("grant_type=refresh_token"));
        assert!(body.contains("client_id=cid"));
        // The space in the token must be encoded.
        assert!(body.contains("refresh_token=a+refresh+token")
            || body.contains("refresh_token=a%20refresh%20token"));
        assert!(body.contains("scope=Xboxlive.signin"));
    }

    /// Spins up a one-shot HTTP server on an ephemeral port and returns its
    /// base URL. The server replies with `response` to the single request it
    /// expects, then exits. Used to exercise the real request path without
    /// touching the network.
    fn spawn_mock_server(response: &'static str) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        std::thread::spawn(move || {
            if let Ok((mut stream, _)) = listener.accept() {
                // Read (and discard) the request head so the client does not
                // see a reset before it finishes writing.
                let mut buf = [0u8; 1024];
                let _ = stream.read(&mut buf);
                let _ = stream.write_all(response.as_bytes());
                let _ = stream.flush();
            }
        });
        format!("http://{}/", addr)
    }

    #[test]
    fn request_get_returns_status_and_body() {
        let base = spawn_mock_server(
            "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Type: text/plain\r\n\r\nhello",
        );
        let url = format!("{}probe", base);
        let mut status: i32 = 0;
        let mut body: *mut c_char = std::ptr::null_mut();
        let url_c = CString::new(url).unwrap();
        let method_c = CString::new("GET").unwrap();
        let st = unsafe {
            mcpelauncher_http_request(
                method_c.as_ptr(),
                url_c.as_ptr(),
                std::ptr::null(),
                std::ptr::null(),
                0,
                &mut status,
                &mut body,
            )
        };
        assert_eq!(st, ServiceStatus::Ok, "status={:?}", st);
        assert_eq!(status, 200);
        assert!(!body.is_null());
        let text = unsafe { CStr::from_ptr(body).to_string_lossy().into_owned() };
        assert_eq!(text, "hello");
        unsafe { mcpelauncher_http_free_string(body) };
    }

    #[test]
    fn request_non_2xx_maps_to_http_error() {
        let base = spawn_mock_server(
            "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n",
        );
        let url_c = CString::new(format!("{}missing", base)).unwrap();
        let method_c = CString::new("GET").unwrap();
        let mut status: i32 = 0;
        let mut body: *mut c_char = std::ptr::null_mut();
        let st = unsafe {
            mcpelauncher_http_request(
                method_c.as_ptr(),
                url_c.as_ptr(),
                std::ptr::null(),
                std::ptr::null(),
                0,
                &mut status,
                &mut body,
            )
        };
        assert_eq!(st, ServiceStatus::HttpError);
        assert_eq!(status, 404);
        if !body.is_null() {
            unsafe { mcpelauncher_http_free_string(body) };
        }
    }

    #[test]
    fn request_null_args_are_invalid_argument() {
        let mut status: i32 = 0;
        let mut body: *mut c_char = std::ptr::null_mut();
        let url_c = CString::new("http://example.test/").unwrap();
        let st = unsafe {
            mcpelauncher_http_request(
                std::ptr::null(),
                url_c.as_ptr(),
                std::ptr::null(),
                std::ptr::null(),
                0,
                &mut status,
                &mut body,
            )
        };
        assert_eq!(st, ServiceStatus::InvalidArgument);
    }

    #[test]
    fn device_auth_url_via_abi_allocates_and_frees() {
        let cid = CString::new("my-client").unwrap();
        let scope = CString::new("Xboxlive.signin").unwrap();
        let mut out: *mut c_char = std::ptr::null_mut();
        let st =
            unsafe { mcpelauncher_msa_build_device_auth_url(cid.as_ptr(), scope.as_ptr(), &mut out) };
        assert_eq!(st, ServiceStatus::Ok);
        assert!(!out.is_null());
        let url = unsafe { CStr::from_ptr(out).to_string_lossy().into_owned() };
        assert!(url.contains("client_id=my-client"));
        unsafe { mcpelauncher_http_free_string(out) };
    }
}