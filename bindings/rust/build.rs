use std::{env, fs, path::PathBuf, process::Command};
fn main() {
    let os = env::var("CARGO_CFG_TARGET_OS").unwrap();
    assert!(
        matches!(os.as_str(), "linux" | "macos") && env::var("HOST") == env::var("TARGET"),
        "native Linux and macOS builds only"
    );
    for path in [
        "../../src",
        "../../include",
        "../../CMakeLists.txt",
        "bridge.cpp",
        "CMakeLists.txt",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    for key in ["OpenCV_DIR", "CMAKE_PREFIX_PATH"] {
        println!("cargo:rerun-if-env-changed={key}");
    }
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    let build = out.join("native-build");
    assert!(Command::new("cmake")
        .args(["-S", ".", "-B"])
        .arg(&build)
        .args([
            "-UOpenCV_DIR",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"
        ])
        .arg(format!(
            "-DCMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE={}",
            out.display()
        ))
        .status()
        .unwrap()
        .success());
    assert!(Command::new("cmake")
        .arg("--build")
        .arg(&build)
        .args([
            "--config",
            "Release",
            "--target",
            "opencia_bridge",
            "--parallel",
            &env::var("NUM_JOBS").unwrap()
        ])
        .status()
        .unwrap()
        .success());
    println!("cargo:rustc-link-search=native={}", out.display());
    let mut paths = std::collections::BTreeSet::new();
    for line in fs::read_to_string(build.join("links-Release.txt"))
        .unwrap()
        .lines()
    {
        if line.starts_with('/') {
            if paths.insert(line.to_owned()) {
                println!("cargo:rustc-link-search=native={line}");
                // Make this crate's own test binaries work with a private OpenCV prefix.
                println!("cargo:rustc-link-arg=-Wl,-rpath,{line}");
            }
        } else {
            println!("cargo:rustc-link-lib={line}");
        }
    }
    println!(
        "cargo:rustc-link-lib={}",
        if os == "macos" { "c++" } else { "stdc++" }
    );
}
