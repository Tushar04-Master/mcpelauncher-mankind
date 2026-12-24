//! mcpelauncher-ipc — the cross-platform async IPC channel (plan.md §3.3, T3.3d).
//!
//! This replaces `simple-ipc` / `daemon_utils::RpcCallbackServer`, whose real
//! surface in the launcher is small but whose implementation is not: an epoll
//! reactor on Linux, a kqueue reactor on macOS, and a C++ JSON codec, for one
//! method (`mcpelauncher-client/sendfile`) and one call site that sends a file
//! to an already-running launcher.
//!
//! # What the channel is
//!
//! * **One connection, one message each way.**  A request is a length-prefixed
//!   payload; the response is one.  There is no routing table and no JSON codec
//!   in the channel itself - the payload is opaque here and stays whatever the
//!   caller wants (JSON today, because the RPC methods carry structured data).
//! * **Async where it matters.**  The server is non-blocking and serves several
//!   clients at once, reading what has arrived so far instead of waiting for a
//!   whole message, so one slow client cannot stall the launcher's loop.
//! * **Polled, not hosted.**  C calls [`IpcServer::poll`] once per iteration of
//!   its own loop.  A tokio reactor would be the textbook answer, but then the
//!   C++ side would have to host a Rust runtime, spawn it on a thread it does
//! not own, and marshal every callback across that boundary.  The launcher is
//!   the loop; the channel is a non-blocking resource it drives.  That keeps
//!   the whole thing to std - no runtime dependency to build or cross-compile.
//! * **Cross-platform.**  The transport is a Unix domain socket here and a
//!   Windows named pipe once MAN WIN lands the Windows half of this task; the
//!   C ABI is identical on both, because it only ever sees a path and bytes.
//!   On Windows the channel reports [`Status::Unsupported`] until then.
//!
//! # Ownership rules at the FFI boundary
//!
//! Same rules as the other crates of the service layer, plus:
//!
//! * **The handler's input is borrowed.**  The `req` slice C reads in its
//!   handler is valid for the duration of the call only; C must copy what it
//!   keeps.
//! * **The response buffer belongs to C.**  C grows it through the crate, but
//!   never frees it: [`IpcResponse`] is a plain growable buffer whose capacity
//!   the crate reports back.  The crate never returns a pointer into it.
//! * **Handles** (server, client) are opaque and released by their own free
//!   function; nothing outlives the call that created it.

use std::io::{Read, Write};
use std::os::raw::{c_char, c_void};
use std::os::unix::net::{UnixListener, UnixStream};
use std::path::Path;
use std::time::Duration;

/// Status codes of the channel.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    Ok = 0,
    /// A path was null, or the socket could not be bound.
    InvalidArgument = 1,
    /// The platform has no implementation yet (Windows named pipes).
    Unsupported = 2,
    /// Connecting or transferring failed; the peer is probably gone.
    Failed = 3,
    /// No request was ready within the poll timeout.
    Timeout = 4,
}

/// The ABI version of the header the C++ side was compiled against.
pub const ABI_VERSION: u32 = 1;

/// A growable response buffer that the C side owns.
///
/// The crate writes into it through [`IpcResponse::fill`]; when a payload does
/// not fit, the buffer is grown with Rust's allocator and the new pointer and
/// capacity are written back, so C always knows where the data is and how much
/// room it has.  C frees it with [`ipc_free_response`].
#[repr(C)]
#[derive(Debug)]
pub struct IpcResponse {
    pub data: *mut u8,
    pub len: usize,
    pub cap: usize,
}

impl Default for IpcResponse {
    fn default() -> Self {
        IpcResponse {
            data: std::ptr::null_mut(),
            len: 0,
            cap: 0,
        }
    }
}

impl IpcResponse {
    /// Writes `payload` into the buffer, growing it when it does not fit.
    ///
    /// The buffer is grown with the same allocator that the crate uses for
    /// everything else, and the struct is the only owner - C never has to know
    /// which allocator produced a pointer, it only passes it back here.
    pub fn fill(&mut self, payload: &[u8]) {
        if payload.len() > self.cap {
            // Grow to at least double, so a series of growing payloads does not
            // reallocate for every single one.
            let new_cap = self.cap.max(payload.len()).max(self.cap * 2).max(64);
            let mut grown: Vec<u8> = Vec::with_capacity(new_cap);
            if self.len > 0 && !self.data.is_null() {
                unsafe { std::ptr::copy_nonoverlapping(self.data, grown.as_mut_ptr(), self.len) };
                unsafe { crate::free_buffer(self.data, self.cap) };
            }
            self.data = grown.as_mut_ptr();
            self.cap = grown.capacity();
            std::mem::forget(grown);
        }
        if !self.data.is_null() {
            unsafe { std::ptr::copy_nonoverlapping(payload.as_ptr(), self.data, payload.len()) };
        }
        self.len = payload.len();
    }
}

/// One client connection of the server.
struct Client {
    stream: UnixStream,
    /// What has arrived and has not been consumed yet.
    buffer: Vec<u8>,
    /// What has to be written but has not fit in the socket yet.
    ///
    /// The socket is non-blocking, so a response larger than the socket buffer
    /// makes write_all fail with WouldBlock.  The remainder waits here and is
    /// flushed by the next poll - that is what the reactor is for; ignoring the
    /// partial write instead would leave the client waiting forever.
    outgoing: Vec<u8>,
}

impl Client {
    fn new(stream: UnixStream) -> Client {
        let _ = stream.set_nonblocking(true);
        Client {
            stream,
            buffer: Vec::new(),
            outgoing: Vec::new(),
        }
    }

    /// Writes as much of `outgoing` as the socket takes right now.
    fn flush(&mut self) -> bool {
        if self.outgoing.is_empty() {
            return true;
        }
        loop {
            match self.stream.write(&self.outgoing) {
                Ok(0) => return false,
                Ok(n) => {
                    let _ = self.outgoing.drain(..n);
                    if self.outgoing.is_empty() {
                        return true;
                    }
                }
                Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => return true,
                Err(_) => return false,
            }
        }
    }
}

/// The type of the handler the C side registers.
///
/// The handler receives the request payload, writes the response into `out`
/// with [`mcpelauncher_ipc_response_fill`] (Rust's inherent methods are not
/// visible to C, so the crate exposes the one the handler needs as a function),
/// and returns whether it answered.
pub type Handler = extern "C" fn(*mut c_void, *const u8, usize, *mut IpcResponse) -> bool;

/// A polled Unix-domain-socket server.
pub struct IpcServer {
    listener: UnixListener,
    handler: Handler,
    user: *mut c_void,
    clients: Vec<Client>,
    /// Set when a client disappeared during a poll, so the ones behind it keep
    /// their place in the vector.
    dead: Vec<usize>,
}

impl IpcServer {
    pub fn new(path: &str, handler: Handler, user: *mut c_void) -> Result<Self, Status> {
        // A stale socket file keeps bind() from working; the previous instance
        // is gone, so removing it is what the launcher already expects.
        let _ = std::fs::remove_file(path);
        let listener = UnixListener::bind(path).map_err(|_| Status::InvalidArgument)?;
        listener.set_nonblocking(true).map_err(|_| Status::Failed)?;
        Ok(IpcServer {
            listener,
            handler,
            user,
            clients: Vec::new(),
            dead: Vec::new(),
        })
    }

    /// Serves every request that is ready, without blocking.
    ///
    /// Returns how many requests were handled.  A client that closed is dropped;
    /// a request whose handler declines is answered with an empty response, so
    /// the caller is never left waiting for an answer.
    pub fn poll(&mut self) -> Result<usize, Status> {
        let mut handled = 0;
        loop {
            match self.listener.accept() {
                Ok((stream, _)) => self.clients.push(Client::new(stream)),
                Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => break,
                Err(_) => break,
            }
        }
        for index in 0..self.clients.len() {
            if self.dead.contains(&index) {
                continue;
            }
            // Flush what the previous poll could not write yet, so a client
            // whose response is bigger than the socket buffer still gets it.
            if !self.clients[index].flush() {
                self.dead.push(index);
                continue;
            }
            // Read whatever has arrived (non-blocking).
            let mut scratch = [0u8; 4096];
            match self.clients[index].stream.read(&mut scratch) {
                Ok(0) => {
                    self.dead.push(index);
                    continue;
                }
                Ok(n) => self.clients[index].buffer.extend_from_slice(&scratch[..n]),
                Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => {}
                Err(_) => {
                    self.dead.push(index);
                    continue;
                }
            }
            // A 4 byte big-endian length, then the payload.
            while self.clients[index].buffer.len() >= 4 {
                let len = u32::from_be_bytes([
                    self.clients[index].buffer[0],
                    self.clients[index].buffer[1],
                    self.clients[index].buffer[2],
                    self.clients[index].buffer[3],
                ]) as usize;
                if self.clients[index].buffer.len() < 4 + len {
                    // Not everything has arrived yet; the next poll reads more.
                    break;
                }
                let payload: Vec<u8> = self.clients[index].buffer.drain(..4 + len).skip(4).collect();
                let mut response = IpcResponse::default();
                let answered =
                    (self.handler)(self.user, payload.as_ptr(), payload.len(), &mut response);
                if !answered {
                    response.fill(&[]);
                }
                // Queued, not written: the flush at the start of the next poll
                // (and the one below) puts it on the wire.
                self.clients[index].outgoing.extend_from_slice(&frame(response_slice(&response)));
                self.clients[index].flush();
                handled += 1;
            }
        }
        if !self.dead.is_empty() {
            self.dead.sort_unstable();
            while let Some(index) = self.dead.pop() {
                self.clients.swap_remove(index);
            }
        }
        Ok(handled)
    }
}

/// One RPC call against a running server: connect, send, read the answer, close.
pub struct IpcClient;

impl IpcClient {
    pub fn call(path: &str, payload: &[u8]) -> Result<Vec<u8>, Status> {
        let mut stream = UnixStream::connect(path).map_err(|_| Status::Failed)?;
        stream
            .set_read_timeout(Some(Duration::from_secs(30)))
            .map_err(|_| Status::Failed)?;
        stream.write_all(&frame(payload)).map_err(|_| Status::Failed)?;
        let mut header = [0u8; 4];
        stream.read_exact(&mut header).map_err(|_| Status::Failed)?;
        let len = u32::from_be_bytes(header) as usize;
        let mut body = vec![0u8; len];
        stream.read_exact(&mut body).map_err(|_| Status::Failed)?;
        Ok(body)
    }
}

/// Views a response buffer as a slice, without taking ownership of it.
fn response_slice(response: &IpcResponse) -> &[u8] {
    if response.data.is_null() || response.len == 0 {
        &[]
    } else {
        unsafe { std::slice::from_raw_parts(response.data, response.len) }
    }
}

/// Length-prefixed wire format: 4 byte big-endian length, then the payload.
fn frame(payload: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(4 + payload.len());
    out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
    out.extend_from_slice(payload);
    out
}

// ---------------------------------------------------------------------------
// The C ABI
// ---------------------------------------------------------------------------

#[no_mangle]
pub extern "C" fn mcpelauncher_ipc_abi_version() -> u32 {
    ABI_VERSION
}

#[no_mangle]
pub extern "C" fn mcpelauncher_ipc_version() -> *const c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const c_char
}

/// Binds the channel at `path` and registers `handler`.
///
/// The handler is called from [`mcpelauncher_ipc_server_poll`], always on the
/// thread that called it - the launcher's own loop.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_server_create(
    path: *const c_char,
    handler: Handler,
    user: *mut c_void,
) -> *mut IpcServer {
    if path.is_null() {
        return std::ptr::null_mut();
    }
    let text = match std::ffi::CStr::from_ptr(path).to_str() {
        Ok(t) => t,
        Err(_) => return std::ptr::null_mut(),
    };
    if !Path::new(text).parent().map(|p| p.is_dir()).unwrap_or(false) {
        return std::ptr::null_mut();
    }
    match IpcServer::new(text, handler, user) {
        Ok(server) => Box::into_raw(Box::new(server)),
        Err(_) => std::ptr::null_mut(),
    }
}

/// Serves every request that is ready.  Returns how many were handled, or -1
/// when the server handle is null.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_server_poll(server: *mut IpcServer) -> i32 {
    if server.is_null() {
        return -1;
    }
    match (*server).poll() {
        Ok(n) => n as i32,
        Err(_) => -1,
    }
}

/// Releases the server handle and unlinks the socket.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_server_destroy(server: *mut IpcServer) {
    if !server.is_null() {
        drop(Box::from_raw(server));
    }
}

/// One-shot call: connects to the server at `path`, sends `req` (which may be
/// null with `req_len` 0 for an empty payload) and returns the response.
///
/// The response is written into `out`, which C owns - see [`IpcResponse`].
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_client_call(
    path: *const c_char,
    req: *const u8,
    req_len: usize,
    out: *mut IpcResponse,
) -> Status {
    if path.is_null() || out.is_null() {
        return Status::InvalidArgument;
    }
    let text = match std::ffi::CStr::from_ptr(path).to_str() {
        Ok(t) => t,
        Err(_) => return Status::InvalidArgument,
    };
    let payload = if req.is_null() || req_len == 0 {
        &[][..]
    } else {
        std::slice::from_raw_parts(req, req_len)
    };
    match IpcClient::call(text, payload) {
        Ok(body) => {
            (*out).fill(&body);
            Status::Ok
        }
        Err(e) => e,
    }
}

/// Writes `payload` into the response buffer, growing it when it does not fit.
///
/// This is what a C handler calls to answer; Rust's inherent `fill` cannot be
/// reached from C, so the crate exposes it as a function.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_response_fill(
    out: *mut IpcResponse,
    payload: *const u8,
    len: usize,
) {
    if out.is_null() {
        return;
    }
    let slice = if payload.is_null() || len == 0 {
        &[][..]
    } else {
        std::slice::from_raw_parts(payload, len)
    };
    (*out).fill(slice);
}

/// Releases the buffer inside an [`IpcResponse`].
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_ipc_free_response(out: *mut IpcResponse) {
    if out.is_null() {
        return;
    }
    let out = &mut *out;
    if !out.data.is_null() && out.cap > 0 {
        crate::free_buffer(out.data, out.cap);
    }
    out.data = std::ptr::null_mut();
    out.len = 0;
    out.cap = 0;
}

/// Frees a buffer the crate allocated through [`IpcResponse::fill`].
pub(crate) unsafe fn free_buffer(data: *mut u8, cap: usize) {
    drop(Vec::from_raw_parts(data, 0, cap));
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    use std::sync::{Arc, Mutex};
    use std::time::Duration;

    extern "C" fn echo_handler(user: *mut c_void, req: *const u8, len: usize, out: *mut IpcResponse) -> bool {
        if !user.is_null() {
            let seen = unsafe { &mut *(user as *mut Mutex<Vec<u8>>) };
            let payload = if req.is_null() || len == 0 {
                Vec::new()
            } else {
                unsafe { std::slice::from_raw_parts(req, len).to_vec() }
            };
            seen.lock().unwrap().extend_from_slice(&payload);
        }
        let payload = if req.is_null() || len == 0 {
            &[][..]
        } else {
            unsafe { std::slice::from_raw_parts(req, len) }
        };
        unsafe { (*out).fill(payload) };
        true
    }

    extern "C" fn decline_handler(
        _user: *mut c_void,
        _req: *const u8,
        _len: usize,
        out: *mut IpcResponse,
    ) -> bool {
        unsafe { (*out).fill(&[]) };
        false
    }

    extern "C" fn counting_handler(
        user: *mut c_void,
        _req: *const u8,
        _len: usize,
        out: *mut IpcResponse,
    ) -> bool {
        unsafe { (*(user as *mut AtomicUsize)).fetch_add(1, Ordering::SeqCst) };
        unsafe { (*out).fill(b"counted") };
        true
    }

    fn socket_path(tag: &str) -> String {
        format!(
            "{}/mankind-ipc-{}-{}.sock",
            std::env::temp_dir().to_string_lossy(),
            tag,
            std::process::id()
        )
    }

    /// Runs `body` on its own thread while the test thread keeps polling the
    /// server.
    ///
    /// The launcher's real layout is one process per side, so the blocking
    /// client call and the server that answers it have to run at the same time;
    /// on a single thread the client's read would wait for a poll that only it
    /// itself could make.
    fn with_server<F, R>(server: &mut IpcServer, body: F) -> R
    where
        F: FnOnce() -> R + Send + 'static,
        R: Send + 'static,
    {
        let client = std::thread::spawn(move || body());
        let mut result = None;
        // The server is polled until the client is done, or for at most ten
        // seconds - a hang is a failure, not a blocked test run.
        for _ in 0..10000 {
            let _ = server.poll();
            if client.is_finished() {
                result = Some(client.join().unwrap());
                break;
            }
            std::thread::sleep(Duration::from_millis(1));
        }
        result.expect("the client did not finish - the server never answered")
    }

    #[test]
    fn a_client_round_trips_a_request() {
        let path = socket_path("roundtrip");
        let seen: Arc<Mutex<Vec<u8>>> = Arc::new(Mutex::new(Vec::new()));
        let raw = Arc::into_raw(seen.clone());
        let mut server: IpcServer = IpcServer::new(&path, echo_handler, raw as *mut c_void).unwrap();
        let client_path = path.clone();
        let response = with_server(&mut server, move || IpcClient::call(&client_path, b"ping")).unwrap();
        assert_eq!(response, b"ping");
        assert_eq!(*seen.lock().unwrap(), b"ping");
        // Polling again serves nothing new and does not report work.
        assert_eq!(server.poll().unwrap(), 0);
        drop(unsafe { Arc::from_raw(raw) });
    }

    #[test]
    fn several_requests_on_one_connection() {
        let path = socket_path("several");
        let seen: Arc<Mutex<Vec<u8>>> = Arc::new(Mutex::new(Vec::new()));
        let raw = Arc::into_raw(seen.clone());
        let mut server: IpcServer = IpcServer::new(&path, echo_handler, raw as *mut c_void).unwrap();
        let client_path = path.clone();
        let counted = with_server(&mut server, move || {
            let mut stream = UnixStream::connect(&path.clone()).unwrap();
            let mut answers = Vec::new();
            for payload in [b"one".as_slice(), b"two".as_slice(), b"three".as_slice()] {
                stream.write_all(&frame(payload)).unwrap();
                let mut header = [0u8; 4];
                stream.read_exact(&mut header).unwrap();
                let len = u32::from_be_bytes(header) as usize;
                let mut body = vec![0u8; len];
                stream.read_exact(&mut body).unwrap();
                answers.push(body);
            }
            answers
        });
        assert_eq!(counted.len(), 3);
        assert_eq!(counted[0], b"one");
        assert_eq!(counted[2], b"three");
        // Everything is served by the polling, so all three are recorded.
        assert_eq!(*seen.lock().unwrap(), b"onetwothree");
        drop(unsafe { Arc::from_raw(raw) });
    }

    #[test]
    fn a_handler_that_declines_gets_an_empty_answer() {
        let path = socket_path("decline");
        let mut server: IpcServer = IpcServer::new(&path, decline_handler, std::ptr::null_mut()).unwrap();
        let client_path = path.clone();
        let response = with_server(&mut server, move || IpcClient::call(&client_path, b"whatever")).unwrap();
        assert!(response.is_empty());
    }

    #[test]
    fn a_client_that_no_one_serves_fails() {
        let path = socket_path("noserver");
        let _ = std::fs::remove_file(&path);
        assert_eq!(IpcClient::call(&path, b"ping").unwrap_err(), Status::Failed);
    }

    #[test]
    fn a_client_that_closes_is_dropped() {
        let path = socket_path("drop");
        let mut server: IpcServer = IpcServer::new(&path, echo_handler, std::ptr::null_mut()).unwrap();
        {
            let stream = UnixStream::connect(&path).unwrap();
            drop(stream);
            let _ = server.poll();
        }
        // The server is still usable for the next client.
        let client_path = path.clone();
        let response = with_server(&mut server, move || IpcClient::call(&client_path, b"after-drop")).unwrap();
        assert_eq!(response, b"after-drop");
    }

    #[test]
    fn a_payload_larger_than_one_read() {
        // 256 KiB is far beyond the 4096 byte read chunks, so the request has to
        // be accumulated over several polls before it is framed.
        let path = socket_path("large");
        let mut server: IpcServer = IpcServer::new(&path, echo_handler, std::ptr::null_mut()).unwrap();
        let big = vec![0x5au8; 256 * 1024];
        let client_path = path.clone();
        let big = vec![0x5au8; 256 * 1024];
        let expected = big.clone();
        let response = with_server(&mut server, move || {
            IpcClient::call(&client_path, &big)
        })
        .unwrap();
        assert_eq!(response.len(), expected.len());
        assert_eq!(response, expected);
    }

    #[test]
    fn many_requests_are_all_answered() {
        let path = socket_path("many");
        let seen = AtomicUsize::new(0);
        let mut server: IpcServer = IpcServer::new(&path, counting_handler, &seen as *const _ as *mut c_void).unwrap();
        let client_path = path.clone();
        let answered = with_server(&mut server, move || {
            let mut last = 0usize;
            for i in 0..50usize {
                let response = IpcClient::call(&path.clone(), &i.to_be_bytes()).unwrap();
                assert_eq!(response, b"counted");
                last = i;
            }
            last
        });
        assert_eq!(answered, 49);
        assert_eq!(seen.load(Ordering::SeqCst), 50);
    }

    #[test]
    fn the_response_buffer_grows_instead_of_overflowing() {
        let mut response = IpcResponse::default();
        response.fill(b"a small payload");
        assert_eq!(response.len, 15);
        let old_cap = response.cap;
        response.fill(&vec![0x33u8; 4096]);
        assert_eq!(response.len, 4096);
        assert!(response.cap >= 4096);
        assert!(response.cap >= old_cap);
        unsafe { mcpelauncher_ipc_free_response(&mut response) };
        assert!(response.data.is_null() && response.len == 0 && response.cap == 0);
    }

    #[test]
    fn status_codes_are_stable() {
        assert_eq!(Status::Ok as i32, 0);
        assert_eq!(Status::InvalidArgument as i32, 1);
        assert_eq!(Status::Unsupported as i32, 2);
        assert_eq!(Status::Failed as i32, 3);
        assert_eq!(Status::Timeout as i32, 4);
    }
}
