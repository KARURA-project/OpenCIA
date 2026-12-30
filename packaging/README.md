# Local packaging / ローカルでのパッケージ作成

Run from the repository root. These commands build local packages only. No
registry, public tap, download URL or hosted APT repository is assumed to exist.
Use CMake 3.16+, C++17 and shared OpenCV 4.6+ with development files. Set
`OpenCV_DIR` to the directory containing `OpenCVConfig.cmake` if needed.

リポジトリ直下で実行してください。以下の操作で外部に公開されることはありません。
CMake 3.16 以降、C++17、OpenCV 4.6 以降の共有ライブラリと開発用ファイルが必要です。
自動検出できない場合は `OpenCVConfig.cmake` があるディレクトリを `OpenCV_DIR` に指定します。

## Cargo and uv / CLI のインストール

For the in-process API, see [Native Rust / Rust API](../bindings/rust/README.md).

Choose one command. Both install the native `opencia_cli` executable.
Cargo uses Rust to call the C++ entry point on Linux and macOS.
The wheel links to the local OpenCV installation. Rebuild it on each target
machine when the OpenCV ABI or installation path changes.

次のどちらかを選びます。どちらも既存の CLI をインストールします。Rust 版は Linux と macOS に対応します。
Rust や Python のライブラリ API は含みません。OpenCV の ABI やインストール先が変わったら再ビルドしてください。

```sh
cargo install --locked --path .
# or
uv tool install .
opencia_cli version
```

For Python imports, see [Python API / Python からの検出](../bindings/python/README.md).

To build archives locally, use `cargo package --locked` and `uv build`.
配布用ファイルの作成には `cargo package --locked` と `uv build` を使います。

## APT

Build on the target Ubuntu or Debian release and architecture. The package
includes the CLI, headers, static openCIA libraries and CMake configuration.
対象と同じ OS・アーキテクチャで作成します。CLI と C++ 開発用ファイルが入ります。

```sh
sudo apt install cmake g++ libopencv-dev dpkg-dev file
cmake -S . -B build-deb -DOPENCIA_DEB=ON -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-deb --parallel 4
ctest --test-dir build-deb --output-on-failure
(cd build-deb && cpack -G DEB)
sudo apt install ./build-deb/opencia_*.deb
```

For a signed flat repository, set `SIGNING_FINGERPRINT` to an existing GPG
signing key fingerprint. Use a new directory per distribution. Verify the
public key fingerprint independently before installing the key.

署名付きの APT リポジトリを作る場合は、GPG 署名鍵のフィンガープリントを指定してください。
ディストリビューションごとに出力先を分け、利用側では別経路で公開鍵を確認してください。

```sh
packaging/apt-repo.sh apt-local "$SIGNING_FINGERPRINT" build-deb/opencia_*.deb
# Example for a local directory readable by _apt, with a verified key.
sudo install -m 0644 apt-local/opencia.gpg /usr/share/keyrings/opencia.gpg
echo "deb [signed-by=/usr/share/keyrings/opencia.gpg] file:$PWD/apt-local ./" | sudo tee /etc/apt/sources.list.d/opencia.list
sudo apt update
sudo apt install opencia
```

## Homebrew

Create a source archive from the reviewed commit. Generate a formula for a
local tap with `--local`. Omit that flag for a future release and distribute
exactly the same archive. The generated file contains its SHA-256 digest.
確認済みのコミットからアーカイブを作成します。`--local` はローカル検証用です。
公開用はこの指定を外して生成し、同一のアーカイブを配布してください。

```sh
mkdir -p out
git archive --prefix=opencia-1.0.0/ -o out/opencia-1.0.0.tar.gz HEAD
python3 packaging/manifests.py brew out/opencia-1.0.0.tar.gz --local
# Copy out/Formula/opencia.rb into a local tap, then run
brew install --build-from-source "$TAP/opencia"
brew test "$TAP/opencia"
```

## WinGet

Use PowerShell 7 on Windows x64 after the Release configuration passes
CTest. Supply the matching DLL and a reviewed notices directory containing
`OpenCV-LICENSE`, any applicable NOTICE and a `third-party` subdirectory.
The manifest URL is reserved for the future ZIP. Test the ZIP on a clean
Windows machine with the Visual C++ redistributable before distribution.

Windows x64 で Release 構成のテスト後、PowerShell 7 で実行します。
対応する DLL と[権利表示](../THIRD_PARTY.md)を用意してください。
配布前には Visual C++ ランタイムを導入した別の Windows 環境でも動作を確認してください。

```powershell
./packaging/windows/package.ps1 -Executable build/Release/opencia_cli.exe -OpenCvDll $dll -Licenses $notices
python packaging/manifests.py winget out/opencia-1.0.0-windows-x64.zip
winget validate --manifest out/manifests/k/KARURA/OpenCIA/1.0.0
```

## Before publishing / 公開前の確認

- Confirm who owns the legacy implementation, contributor permissions and any
  organizational agreements covering the MIT grant. Record the decision privately.
  旧版の権利者、寄稿者の許諾、所属組織との契約を確認し、MIT で公開できる根拠を内部に記録してください。
- Check the package identifiers, third-party notices, architecture, checksums
  and actual download URLs. Run `python3 packaging/check.py` with Python 3.11+.
  名前の空き状況、権利表示、対象環境、ハッシュ、実際の配布先を確認してください。
- Test on target hardware. The synthetic samples do not cover all camera and lighting conditions.
  実機のカメラと現場の照明条件でも検証してください。

## vcpkg overlay / C++ ライブラリ

From a checkout, point `VCPKG_ROOT` at a bootstrapped vcpkg installation.
The overlay builds the static core with OpenCV 4, JPEG and PNG. GUI, camera
capture via videoio and CLI tools are disabled. It uses local source, so disable
binary caching and remove a previously installed opencia port before rebuilding
after source changes. No public vcpkg registration is required.

`VCPKG_ROOT` に vcpkg のインストール先を指定し、リポジトリ直下で実行します。
GUI と videoio、CLI を含まない静的ライブラリを作成します。ソースを変更した場合は
以前インストールした opencia を削除し、バイナリキャッシュを無効にして再ビルドしてください。

```sh
"$VCPKG_ROOT/vcpkg" install 'opencv4[core,jpeg,png]' opencia --overlay-ports="$PWD/packaging/vcpkg" --no-binarycaching
cmake -S test/consumer -B build-vcpkg \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build-vcpkg --config Release
```

Use `find_package(opencia CONFIG REQUIRED)` and link `opencia::opencia`.
