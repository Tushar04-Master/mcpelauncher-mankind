use std::env;
use std::path::PathBuf;

// Generates the C++ header for the launcher's HTTP/auth service with cbindgen
// and writes it into OUT_DIR + the workspace target include dir, exactly like
// mcpelauncher-services/build.rs does for the scaffold. The header is never
// committed, so it always matches the staticlib that was just built.
fn main() {
    let crate_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let header = out_dir.join("mcpelauncher_http.h");

    cbindgen::Builder::new()
        .with_crate(&crate_dir)
        .with_language(cbindgen::Language::Cxx)
        .with_namespace("mcpelauncher_http")
        .with_include_guard("MCPELAUNCHER_HTTP_H")
        .with_documentation(true)
        .generate()
        .expect("cbindgen could not generate mcpelauncher_http.h")
        .write_to_file(&header);

    let target_dir = env::var_os("CARGO_TARGET_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| crate_dir.parent().unwrap().join("target"));
    let include_dir = target_dir.join("include");
    std::fs::create_dir_all(&include_dir).expect("could not create the include directory");
    std::fs::copy(&header, include_dir.join("mcpelauncher_http.h"))
        .expect("could not copy the generated header");

    println!("cargo:rerun-if-changed=src/lib.rs");
    println!("cargo:rerun-if-changed=build.rs");
    println!(
        "cargo:rustc-env=MCPELAUNCHER_HTTP_HEADER={}",
        header.display()
    );
}