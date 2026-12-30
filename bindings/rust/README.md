# Native Rust API / Rust からの検出

Use a path dependency on this directory. The crate builds the core from the
checkout with CMake. It needs Rust 1.75+, CMake 3.16+, C++17 and shared OpenCV
4.6+ on Linux or macOS. The existing root Cargo package installs the CLI.
This crate calls the detector in process and owns the returned results.

リポジトリ内のこのディレクトリを依存関係に指定します。CLI を別プロセスで起動せず、
C++ の検出処理を直接呼び出します。Linux と macOS の共有版 OpenCV が対象です。

```toml
[dependencies]
opencia = { path = "../OpenCIA/bindings/rust" }
```

```rust
fn main() {
    let objects = opencia::detect_file("samples/red_markers.jpg",
        Some("config/red_ellipses.yaml")).expect("detection failed");
    for object in objects {
        println!("{} {:?} {}", object.shape, object.centroid, object.score);
    }
}
```

Use UTF-8 paths relative to the working directory. Pass `None` for defaults.
An empty vector indicates no matches. Errors distinguish invalid paths containing
NUL, parameter file failures, detection failures and native exceptions.
From the repository root run `cargo test --manifest-path bindings/rust/Cargo.toml`.
If OpenCV is outside the system paths, set `OpenCV_DIR` and ensure its shared
libraries are on the runtime loader path.

パスは実行時の作業ディレクトリを基準に UTF-8 で指定します。`None` は既定設定を使います。
検出対象がない場合は空のベクトルを返します。画像や設定を読み込めない場合はエラーを返します。

For example, when using an OpenCV build directory on macOS, set
`OpenCV_DIR` to the build directory and `DYLD_LIBRARY_PATH` to its `lib`
directory when running a downstream executable. On Linux the corresponding
variable is `LD_LIBRARY_PATH`. These environment settings are unnecessary
when the loader can already find OpenCV.
