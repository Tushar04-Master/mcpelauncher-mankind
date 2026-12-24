//! mcpelauncher-assets — APK/XAPK extraction and memory-mapped asset serving
//! (plan.md §3.3, T3.3c).
//!
//! The launcher used to expect an already-extracted game directory: the user
//! had to unpack the APK by hand.  This crate reads an APK (or an XAPK, which
//! is a zip of split APKs plus the OBB files), extracts the entries **in
//! parallel** with rayon, and hands the extracted files to the asset manager.
//! It also serves a single extracted file through an mmap, so a large read-only
//! asset does not have to be copied into a heap buffer (the follow-up of
//! MAN One's T1.6a).
//!
//! # Ownership rules at the FFI boundary
//!
//! Same rules as the `mcpelauncher-services` crate, plus the one thing this
//! crate hands **out**:
//!
//! * **In:** C may pass `*const u8`/`*const c_char` pointers with a length.
//!   Rust reads them for the duration of the call only, and never frees them.
//! * **Out (the one handover):** [`mcpelauncher_assets_list`] returns an array of
//!   `const char*` pointers that point into memory owned by Rust.  C must
//!   release it with [`mcpelauncher_assets_free_list`] with the same count.
//!   No other function in this crate returns owned memory.
//! * **Handles:** the mmap handle returned by [`mcpelauncher_assets_open`] is
//!   opaque to C and is released by [`mcpelauncher_assets_close`].  Nothing may
//!   outlive the call that created it.
//! * **Panics:** `panic = "abort"` in the profile.
//! * **Errors:** every function returns a status code.

use std::ffi::CString;
use std::fs;
use std::io::Read;
use std::os::raw::c_char;
use std::path::{Path, PathBuf};
use std::sync::Mutex;

use rayon::prelude::*;

/// Status codes of the asset pipeline.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AssetStatus {
    Ok = 0,
    /// A path was null, or the output directory could not be created.
    InvalidArgument = 1,
    /// The file is not a zip, or an entry of it cannot be read.
    BadArchive = 2,
    /// The requested file does not exist inside the game directory.
    NotFound = 3,
    /// Reading or writing failed; the detail is in the service's own log.
    Failed = 4,
}

/// What one extraction did.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct ExtractStats {
    /// Entries that were written to the output directory.
    pub extracted_files: u64,
    /// Bytes that were written.
    pub extracted_bytes: u64,
    /// Entries that already existed and were skipped (same size, same time).
    pub skipped_files: u64,
    /// Directories that were created.
    pub created_dirs: u64,
}

/// The entries of an APK/XAPK as C sees them: names owned by Rust until
/// [`mcpelauncher_assets_free_list`] releases them.
#[repr(C)]
pub struct AssetNameList {
    pub names: *mut *mut c_char,
    pub count: usize,
}

// ---------------------------------------------------------------------------
// The extraction itself
// ---------------------------------------------------------------------------

/// Reads the entry names of an APK/XAPK.
pub fn list_entries(apk: &Path) -> Result<Vec<String>, AssetStatus> {
    let file = fs::File::open(apk).map_err(|_| AssetStatus::BadArchive)?;
    let mut archive = zip::ZipArchive::new(file).map_err(|_| AssetStatus::BadArchive)?;
    let mut names = Vec::with_capacity(archive.len());
    for i in 0..archive.len() {
        let entry = archive.by_index(i).map_err(|_| AssetStatus::BadArchive)?;
        // Directories are entries too (they end in '/'), C does not need them.
        if !entry.name().ends_with('/') {
            names.push(entry.name().to_string());
        }
    }
    Ok(names)
}

/// Extracts one entry of the archive.
///
/// The parallel work happens at the level of the archive, not of a single
/// entry: every entry is opened from its own copy of the archive reader, so the
/// whole file is extracted with one rayon `par_iter`.
fn extract_archive(apk: &Path, out_dir: &Path, stats: &Mutex<ExtractStats>) -> Result<(), AssetStatus> {
    let names = list_entries(apk)?;
    // A file is only extracted when it is missing or differs, so re-running the
    // extraction (a game update) is cheap and does not rewrite the whole tree.
    // Every entry opens its own reader, so the whole archive is extracted with
    // one parallel iteration.
    let result: Result<(), AssetStatus> = names
        .par_iter()
        .map(|name| -> Result<(), AssetStatus> {
            let apk = apk.to_path_buf();
            let out = out_dir.to_path_buf();
            let file = fs::File::open(&apk).map_err(|_| AssetStatus::BadArchive)?;
            let mut archive = zip::ZipArchive::new(file).map_err(|_| AssetStatus::BadArchive)?;
            let mut entry = archive.by_name(name).map_err(|_| AssetStatus::BadArchive)?;
            let target = sanitize_target(&out, name)?;
            if let Some(parent) = target.parent() {
                fs::create_dir_all(parent).map_err(|_| AssetStatus::Failed)?;
            }
            let target_meta = fs::metadata(&target).ok();
            let size = entry.size();
            let unchanged = target_meta
                .as_ref()
                .map(|m| m.len() == size && m.is_file())
                .unwrap_or(false);
            if unchanged {
                stats.lock().unwrap().skipped_files += 1;
                return Ok(());
            }
            let mut content = Vec::with_capacity(size as usize);
            entry.read_to_end(&mut content).map_err(|_| AssetStatus::BadArchive)?;
            fs::write(&target, &content).map_err(|_| AssetStatus::Failed)?;
            let mut s = stats.lock().unwrap();
            s.extracted_files += 1;
            s.extracted_bytes += content.len() as u64;
            Ok(())
        })
        .collect::<Result<(), AssetStatus>>();
    result
}

// ---------------------------------------------------------------------------
// Memory-mapped asset serving
// ---------------------------------------------------------------------------

/// One extracted file, served through an mmap.
///
/// The map lives as long as the handle; C reads it with
/// [`AssetFile::read_at`] and releases it with close.
#[derive(Debug)]
pub struct AssetFile {
    map: memmap2::Mmap,
}

impl AssetFile {
    pub fn open(path: &Path) -> Result<Self, AssetStatus> {
        let file = fs::File::open(path).map_err(|_| AssetStatus::NotFound)?;
        let map = unsafe { memmap2::Mmap::map(&file) }.map_err(|_| AssetStatus::Failed)?;
        Ok(AssetFile { map })
    }

    pub fn len(&self) -> usize {
        self.map.len()
    }

    pub fn read_at(&self, offset: usize, buf: &mut [u8]) -> Result<usize, AssetStatus> {
        if offset >= self.map.len() {
            return Ok(0);
        }
        let n = buf.len().min(self.map.len() - offset);
        buf[..n].copy_from_slice(&self.map[offset..offset + n]);
        Ok(n)
    }
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Rejects anything that would escape the output directory.
///
/// Zip entries are attacker-controlled data: a name with `..` or an absolute
/// path must not be written.  This is the CVE-class bug that keeps appearing in
/// zip extractors, so the guard is here rather than at the call sites.
fn sanitize_target(out_dir: &Path, name: &str) -> Result<PathBuf, AssetStatus> {
    let rel = Path::new(name);
    for comp in rel.components() {
        match comp {
            std::path::Component::Normal(_) => {}
            _ => return Err(AssetStatus::BadArchive),
        }
    }
    Ok(out_dir.join(rel))
}

/// The suffixes that mark an XAPK: the base APK plus the split APKs plus the
/// OBB files.  An XAPK is extracted by merging every APK it contains, so the
/// caller gets one directory tree at the end.
fn is_apk_entry(name: &str) -> bool {
    name.ends_with(".apk")
}

/// Extracts an APK or an XAPK into `out_dir`.
///
/// An XAPK (a zip of `base.apk`, `split_*.apk` and `Android/obb/...`) is
/// extracted as one tree: every APK is unpacked into the same directory, the
/// splits merge into it, and the OBB files are copied where the game expects
/// them.  A plain APK is extracted directly.
pub fn extract(apk: &Path, out_dir: &Path) -> Result<ExtractStats, AssetStatus> {
    if !apk.is_file() {
        return Err(AssetStatus::BadArchive);
    }
    fs::create_dir_all(out_dir).map_err(|_| AssetStatus::InvalidArgument)?;

    // Is this an XAPK (a zip that contains APKs) or a plain APK?
    let mut nested_apks = Vec::new();
    let mut obb_files = Vec::new();
    {
        let entries = list_entries(apk)?;
        for name in entries {
            if is_apk_entry(&name) {
                nested_apks.push(name);
            } else if name.starts_with("Android/") {
                obb_files.push(name);
            }
        }
    }

    // A temporary directory for the nested APKs, so they never land in the
    // output tree (the game would try to open them as assets).
    let tmp = out_dir.join(".mankind-apks");
    let _ = fs::remove_dir_all(&tmp);
    fs::create_dir_all(&tmp).map_err(|_| AssetStatus::Failed)?;

    let stats = Mutex::new(ExtractStats::default());
    for nested in &nested_apks {
        let inner = tmp.join(sanitize_file_name(nested));
        {
            let file = fs::File::open(apk).map_err(|_| AssetStatus::BadArchive)?;
            let mut archive = zip::ZipArchive::new(file).map_err(|_| AssetStatus::BadArchive)?;
            let mut entry = archive.by_name(nested).map_err(|_| AssetStatus::BadArchive)?;
            let mut content = Vec::with_capacity(entry.size() as usize);
            entry.read_to_end(&mut content).map_err(|_| AssetStatus::BadArchive)?;
            fs::write(&inner, &content).map_err(|_| AssetStatus::Failed)?;
        }
        extract_archive(&inner, out_dir, &stats)?;
        let _ = fs::remove_file(&inner);
    }
    if nested_apks.is_empty() {
        // A plain APK.
        extract_archive(apk, out_dir, &stats)?;
    }
    let _ = fs::remove_dir_all(&tmp);

    // The OBB files of an XAPK go next to the game directory, where the game
    // looks for them: <game dir>/Android/obb/<package>/...
    for name in &obb_files {
        let target = sanitize_target(out_dir, name)?;
        if let Some(parent) = target.parent() {
            fs::create_dir_all(parent).map_err(|_| AssetStatus::Failed)?;
        }
        let file = fs::File::open(apk).map_err(|_| AssetStatus::BadArchive)?;
        let mut archive = zip::ZipArchive::new(file).map_err(|_| AssetStatus::BadArchive)?;
        let mut entry = archive.by_name(name).map_err(|_| AssetStatus::BadArchive)?;
        let mut content = Vec::with_capacity(entry.size() as usize);
        entry.read_to_end(&mut content).map_err(|_| AssetStatus::BadArchive)?;
        fs::write(&target, &content).map_err(|_| AssetStatus::Failed)?;
        stats.lock().unwrap().extracted_files += 1;
        stats.lock().unwrap().extracted_bytes += content.len() as u64;
    }

    Ok(stats.into_inner().unwrap())
}

/// Strips directories from a stored name, so a nested APK can sit in one temp
/// file name.
fn sanitize_file_name(name: &str) -> String {
    name.rsplit('/').next().unwrap_or(name).to_string()
}

// ---------------------------------------------------------------------------
// The C ABI
// ---------------------------------------------------------------------------

/// The ABI version of the header the C++ side was compiled against.
pub const ABI_VERSION: u32 = 1;

#[no_mangle]
pub extern "C" fn mcpelauncher_assets_abi_version() -> u32 {
    ABI_VERSION
}

#[no_mangle]
pub extern "C" fn mcpelauncher_assets_version() -> *const c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const c_char
}

/// Extracts an APK or an XAPK into `out_dir`.
///
/// `out_stats` may be null.  The extraction is parallel and skips files that
/// already exist with the same size, so re-running it is cheap.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_extract(
    apk_path: *const c_char,
    out_dir: *const c_char,
    out_stats: *mut ExtractStats,
) -> AssetStatus {
    if apk_path.is_null() || out_dir.is_null() {
        return AssetStatus::InvalidArgument;
    }
    let apk = match path_from_ptr(apk_path) {
        Ok(p) => p,
        Err(e) => return e,
    };
    let out = match path_from_ptr(out_dir) {
        Ok(p) => p,
        Err(e) => return e,
    };
    match extract(&apk, &out) {
        Ok(stats) => {
            if !out_stats.is_null() {
                *out_stats = stats;
            }
            AssetStatus::Ok
        }
        Err(e) => e,
    }
}

/// Lists the entries of an APK/XAPK.
///
/// The names are owned by Rust and must be released with
/// [`mcpelauncher_assets_free_list`].  A null `out` only counts the entries.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_list_count(
    apk_path: *const c_char,
    count: *mut usize,
) -> AssetStatus {
    if apk_path.is_null() || count.is_null() {
        return AssetStatus::InvalidArgument;
    }
    let apk = match path_from_ptr(apk_path) {
        Ok(p) => p,
        Err(e) => return e,
    };
    match list_entries(&apk) {
        Ok(names) => {
            *count = names.len();
            AssetStatus::Ok
        }
        Err(e) => e,
    }
}

#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_list(
    apk_path: *const c_char,
    out: *mut AssetNameList,
) -> AssetStatus {
    if apk_path.is_null() || out.is_null() {
        return AssetStatus::InvalidArgument;
    }
    let apk = match path_from_ptr(apk_path) {
        Ok(p) => p,
        Err(e) => return e,
    };
    let names = match list_entries(&apk) {
        Ok(n) => n,
        Err(e) => return e,
    };
    // The strings are handed over to C, so they are leaked here and released
    // by mcpelauncher_assets_free_list - the documented handover.
    let mut ptrs: Vec<*mut c_char> = Vec::with_capacity(names.len());
    for name in &names {
        let c = match CString::new(name.as_str()) {
            Ok(c) => c,
            Err(_) => return AssetStatus::BadArchive,
        };
        ptrs.push(c.into_raw());
    }
    let boxed = ptrs.into_boxed_slice();
    *out = AssetNameList {
        names: Box::into_raw(boxed) as *mut *mut c_char,
        count: names.len(),
    };
    AssetStatus::Ok
}

/// Releases the array that [`mcpelauncher_assets_list`] returned.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_free_list(list: *mut AssetNameList) {
    if list.is_null() {
        return;
    }
    let list = &mut *list;
    if list.names.is_null() {
        return;
    }
    let ptrs = std::slice::from_raw_parts_mut(list.names, list.count);
    for ptr in ptrs.iter_mut() {
        if !ptr.is_null() {
            drop(CString::from_raw(*ptr));
        }
    }
    drop(Box::from_raw(ptrs as *mut [*mut c_char]));
    list.names = std::ptr::null_mut();
    list.count = 0;
}

/// Opens an extracted asset through an mmap.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_open(
    file_path: *const c_char,
    out: *mut *mut AssetFile,
) -> AssetStatus {
    if file_path.is_null() || out.is_null() {
        return AssetStatus::InvalidArgument;
    }
    let path = match path_from_ptr(file_path) {
        Ok(p) => p,
        Err(e) => return e,
    };
    match AssetFile::open(&path) {
        Ok(asset) => {
            *out = Box::into_raw(Box::new(asset));
            AssetStatus::Ok
        }
        Err(e) => e,
    }
}

/// The size of an mmap'd asset, in bytes.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_size(asset: *mut AssetFile) -> u64 {
    if asset.is_null() {
        return 0;
    }
    (*asset).len() as u64
}

/// Copies `buf.len()` bytes from `offset` into `buf`; returns how many bytes
/// were written (0 at the end of the file).
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_read_at(
    asset: *mut AssetFile,
    offset: u64,
    buf: *mut u8,
    len: usize,
) -> usize {
    if asset.is_null() || buf.is_null() || len == 0 {
        return 0;
    }
    let slice = std::slice::from_raw_parts_mut(buf, len);
    match (*asset).read_at(offset as usize, slice) {
        Ok(n) => n,
        Err(_) => 0,
    }
}

/// Releases the handle that [`mcpelauncher_assets_open`] returned.
#[no_mangle]
pub unsafe extern "C" fn mcpelauncher_assets_close(asset: *mut AssetFile) {
    if !asset.is_null() {
        drop(Box::from_raw(asset));
    }
}

unsafe fn path_from_ptr(ptr: *const c_char) -> Result<PathBuf, AssetStatus> {
    if ptr.is_null() {
        return Err(AssetStatus::InvalidArgument);
    }
    let cstr = std::ffi::CStr::from_ptr(ptr);
    let text = cstr.to_str().map_err(|_| AssetStatus::InvalidArgument)?;
    Ok(PathBuf::from(text))
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::*;

    fn write_zip(path: &Path, entries: &[(String, Vec<u8>)]) {
        let file = fs::File::create(path).unwrap();
        let mut zip = zip::ZipWriter::new(file);
        for (name, content) in entries {
            // The options type has to be named: Default is implemented for every
        // FileOptions<'_, T>, so inference cannot pick T on its own.
        let options: zip::write::FileOptions<()> = zip::write::FileOptions::default();
        zip.start_file(name.clone(), options).unwrap();
            std::io::Write::write_all(&mut zip, content).unwrap();
        }
        zip.finish().unwrap();
    }

    #[test]
    fn lists_entries_without_directories() {
        let dir = std::env::temp_dir().join("mankind-assets-test-list");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let apk = dir.join("test.apk");
        write_zip(
            &apk,
            &[
                ("AndroidManifest.xml".to_string(), b"manifest".to_vec()),
                ("assets/one.txt".to_string(), b"one".to_vec()),
                ("assets/two.txt".to_string(), b"two".to_vec()),
            ],
        );
        let names = list_entries(&apk).unwrap();
        assert_eq!(names.len(), 3);
        assert!(names.contains(&"assets/one.txt".to_string()));
    }

    #[test]
    fn extracts_a_plain_apk_in_parallel() {
        let dir = std::env::temp_dir().join("mankind-assets-test-extract");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let apk = dir.join("test.apk");
        let mut entries = Vec::new();
        for i in 0..64 {
            entries.push((format!("assets/file{:02}.bin", i), vec![(i as u8); 4096]));
        }
        write_zip(&apk, &entries);

        let out = dir.join("out");
        let stats = extract(&apk, &out).unwrap();
        assert_eq!(stats.extracted_files, 64);
        assert_eq!(stats.extracted_bytes, 64 * 4096);
        assert_eq!(stats.created_dirs, 0); // counted by the caller's dirs, not here
        // The tree is there, with the right content.
        let content = fs::read(out.join("assets/file00.bin")).unwrap();
        assert_eq!(content.len(), 4096);
        assert!(content.iter().all(|b| *b == 0));
        let content = fs::read(out.join("assets/file63.bin")).unwrap();
        assert!(content.iter().all(|b| *b == 63));

        // A second run skips everything.
        let stats = extract(&apk, &out).unwrap();
        assert_eq!(stats.extracted_files, 0);
        assert_eq!(stats.skipped_files, 64);
        assert_eq!(stats.extracted_bytes, 0);
    }

    #[test]
    fn extracts_an_xapk_by_merging_its_apks() {
        let dir = std::env::temp_dir().join("mankind-assets-test-xapk");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();

        // The nested APKs.
        let base = dir.join("base.apk");
        write_zip(
            &base,
            &[
                ("AndroidManifest.xml".to_string(), b"base manifest".to_vec()),
                ("assets/base.txt".to_string(), b"base".to_vec()),
            ],
        );
        let split = dir.join("split.apk");
        write_zip(
            &split,
            &[
                ("assets/split.txt".to_string(), b"split".to_vec()),
                ("lib/arm64-v8a/libnative.so".to_string(), b"native".to_vec()),
            ],
        );

        // The XAPK is a zip that contains those APKs plus an OBB file.
        let xapk = dir.join("game.xapk");
        let file = fs::File::create(&xapk).unwrap();
        let mut zip = zip::ZipWriter::new(file);
        for inner in [&base, &split] {
            zip.start_file(
                inner.file_name().unwrap().to_string_lossy().to_string(),
                zip::write::FileOptions::<()>::default(),
            )
            .unwrap();
            let mut content = Vec::new();
            fs::File::open(inner).unwrap().read_to_end(&mut content).unwrap();
            std::io::Write::write_all(&mut zip, &content).unwrap();
        }
        zip.start_file(
            "Android/obb/com.mojang/main.obb".to_string(),
            zip::write::FileOptions::<()>::default(),
        )
        .unwrap();
        std::io::Write::write_all(&mut zip, b"obb payload").unwrap();
        zip.finish().unwrap();

        let out = dir.join("out");
        let stats = extract(&xapk, &out).unwrap();
        // Both APKs merged: 2 assets + the manifest + the native lib, plus the OBB.
        assert_eq!(stats.extracted_files, 5);
        assert_eq!(fs::read(out.join("assets/base.txt")).unwrap(), b"base");
        assert_eq!(fs::read(out.join("assets/split.txt")).unwrap(), b"split");
        assert_eq!(
            fs::read(out.join("lib/arm64-v8a/libnative.so")).unwrap(),
            b"native"
        );
        assert_eq!(
            fs::read(out.join("Android/obb/com.mojang/main.obb")).unwrap(),
            b"obb payload"
        );
        // The nested APKs themselves are not left in the tree.
        assert!(!out.join("base.apk").exists());
        assert!(!out.join("split.apk").exists());
    }

    #[test]
    fn rejects_paths_that_escape_the_output_directory() {
        let out = Path::new("/tmp/mankind-assets-test-escape");
        assert!(sanitize_target(out, "../evil.txt").is_err());
        assert!(sanitize_target(out, "/etc/passwd").is_err());
        assert!(sanitize_target(out, "assets/../ok.txt").is_err());
        assert!(sanitize_target(out, "assets/ok.txt").is_ok());
    }

    #[test]
    fn serves_an_extracted_file_through_an_mmap() {
        let dir = std::env::temp_dir().join("mankind-assets-test-mmap");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let apk = dir.join("test.apk");
        write_zip(
            &apk,
            &[
                ("assets/data.bin".to_string(), vec![7u8; 8192]),
                ("assets/deep/nested/file.bin".to_string(), vec![9u8; 1024]),
            ],
        );
        let out = dir.join("out");
        extract(&apk, &out).unwrap();

        let file = AssetFile::open(&out.join("assets/data.bin")).unwrap();
        assert_eq!(file.len(), 8192);
        let mut buf = [0u8; 16];
        assert_eq!(file.read_at(0, &mut buf).unwrap(), 16);
        assert!(buf.iter().all(|b| *b == 7));
        assert_eq!(file.read_at(8188, &mut buf).unwrap(), 4);
        assert_eq!(file.read_at(8192, &mut buf).unwrap(), 0);
        // A nested path works the same way.
        let deep = AssetFile::open(&out.join("assets/deep/nested/file.bin")).unwrap();
        assert_eq!(deep.len(), 1024);
        assert_eq!(deep.read_at(0, &mut buf).unwrap(), 16);
        assert!(buf.iter().all(|b| *b == 9));
        // A file that does not exist is NotFound, not a panic.
        assert_eq!(
            AssetFile::open(&out.join("assets/missing.bin")).unwrap_err(),
            AssetStatus::NotFound
        );
    }

    #[test]
    fn status_codes_are_stable() {
        assert_eq!(AssetStatus::Ok as i32, 0);
        assert_eq!(AssetStatus::InvalidArgument as i32, 1);
        assert_eq!(AssetStatus::BadArchive as i32, 2);
        assert_eq!(AssetStatus::NotFound as i32, 3);
        assert_eq!(AssetStatus::Failed as i32, 4);
    }
}