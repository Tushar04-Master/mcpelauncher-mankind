use std::env;
use std::path::PathBuf;

// Generates the C header for the launcher's C++ side with cbindgen and writes it
// into OUT_DIR, from where the root CMakeLists.txt installs it next to the other
// headers the client includes.
//
// The header is generated at build time and never committed, so it cannot drift
// from the crate: the header always describes exactly the staticlib that was
// just linked against.
fn main() {
    let crate_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let header = out_dir.join("mcpelauncher_services.h");

    cbindgen::Builder::new()
        .with_crate(&crate_dir)
        // The launcher's headers use namespaces and include guards rather than
        // the C style cbindgen produces on its own, so the generated header
        // follows that style.
        .with_language(cbindgen::Language::Cxx)
        .with_namespace("mcpelauncher_services")
        .with_include_guard("MCPELAUNCHER_SERVICES_H")
        .with_documentation(true)
        .generate()
        .expect("cbindgen could not generate mcpelauncher_services.h")
        .write_to_file(&header);

    // Also copy it into the workspace's target directory, next to the artifacts,
    // so the build system can find it without globbing: the cargo target dir
    // (honouring CARGO_TARGET_DIR, which CMake sets) plus "include".
    let target_dir = env::var_os("CARGO_TARGET_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| crate_dir.parent().unwrap().join("target"));
    let include_dir = target_dir.join("include");
    std::fs::create_dir_all(&include_dir).expect("could not create the include directory");
    std::fs::copy(&header, include_dir.join("mcpelauncher_services.h"))
        .expect("could not copy the generated header");

    // Regenerate whenever the source or the manifest changes.
    println!("cargo:rerun-if-changed=src/lib.rs");
    println!("cargo:rerun-if-changed=build.rs");
    println!(
        "cargo:rustc-env=MCPELAUNCHER_SERVICES_HEADER={}",
        header.display()
    );
}