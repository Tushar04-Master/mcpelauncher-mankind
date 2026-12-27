use std::env;
use std::path::PathBuf;

// Generates the C header for the launcher's C++ side with cbindgen and writes it
// both into OUT_DIR and next to the cargo artifacts (see the services crate's
// build.rs for the reasoning).
fn main() {
    let crate_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let header = out_dir.join("mcpelauncher_assets.h");

    cbindgen::Builder::new()
        .with_crate(&crate_dir)
        .with_language(cbindgen::Language::Cxx)
        .with_namespace("mcpelauncher_assets")
        .with_include_guard("MCPELAUNCHER_ASSETS_H")
        .with_documentation(true)
        .generate()
        .expect("cbindgen could not generate mcpelauncher_assets.h")
        .write_to_file(&header);

    let target_dir = env::var_os("CARGO_TARGET_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| crate_dir.parent().unwrap().join("target"));
    let include_dir = target_dir.join("include");
    std::fs::create_dir_all(&include_dir).expect("could not create the include directory");
    std::fs::copy(&header, include_dir.join("mcpelauncher_assets.h"))
        .expect("could not copy the generated header");

    println!("cargo:rerun-if-changed=src/lib.rs");
    println!("cargo:rerun-if-changed=build.rs");
}