use std::{env, fs, path::PathBuf, process::Command};

fn run(cmd: &mut Command) {
    assert!(
        cmd.status().expect("CMake is required").success(),
        "failed: {cmd:?}"
    );
}

fn main() {
    assert_eq!(env::var("HOST"), env::var("TARGET"), "use a native build");
    let os = env::var("CARGO_CFG_TARGET_OS").unwrap();
    assert!(
        os == "linux" || os == "macos",
        "Cargo builds support Linux and macOS"
    );
    let dir = PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("build");
    for path in [
        "CMakeLists.txt",
        "packaging/rust",
        "include",
        "src",
        "tools/opencia_cli.cpp",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    for key in ["OpenCV_DIR", "CMAKE_PREFIX_PATH"] {
        println!("cargo:rerun-if-env-changed={key}");
    }
    run(Command::new("cmake")
        .args(["-S", "packaging/rust", "-B"])
        .arg(&dir)
        .args([
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_POSITION_INDEPENDENT_CODE=ON",
            "-UOpenCV_DIR",
        ]));
    run(Command::new("cmake").arg("--build").arg(&dir).args([
        "--config",
        "Release",
        "--target",
        "cli",
        "--parallel",
        &env::var("NUM_JOBS").unwrap(),
    ]));
    let mut paths = std::collections::BTreeSet::new();
    for file in fs::read_to_string(dir.join("links-Release.txt"))
        .unwrap()
        .lines()
    {
        let path = PathBuf::from(file);
        // Link native archives before the Rust toolchain's system libraries.
        // Late linker arguments can leave glibc symbols unresolved on Linux ARM64.
        if file.ends_with(".a") {
            let stem = path.file_stem().unwrap().to_str().unwrap();
            println!(
                "cargo:rustc-link-search=native={}",
                path.parent().unwrap().display()
            );
            println!(
                "cargo:rustc-link-lib=static={}",
                stem.strip_prefix("lib").unwrap()
            );
            continue;
        }
        println!("cargo:rustc-link-arg={file}");
        if paths.insert(path.parent().unwrap().to_owned()) {
            println!(
                "cargo:rustc-link-arg=-Wl,-rpath,{}",
                path.parent().unwrap().display()
            );
        }
    }
    println!(
        "cargo:rustc-link-arg={}",
        if os == "macos" { "-lc++" } else { "-lstdc++" }
    );
}
