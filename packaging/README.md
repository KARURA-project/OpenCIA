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

### LLVM-MinGW x64

For the cross-built CLI, put the tested executable, `libopencv_world510.dll`,
`libc++.dll`, `libunwind.dll` and `libwinpthread-1.dll` together. Inspect the PE
imports for additional dependencies. Add the matching `LLVM-LICENSE` and
`winpthreads-COPYING` to the third-party notices. The following command verifies
the PE architecture and stages a ZIP and a manifest without an MSVC dependency.

LLVM-MinGW 版は実行ファイルと上記 DLL を同じ場所に置き、依存 DLL と権利表示を確認してください。
Wine でのテスト後、Windows 上でも ZIP を展開し、CLI の起動と WinGet の検証を行います。

```sh
python3 packaging/windows/mingw.py path/to/binaries path/to/notices out/windows
```

## Install from a checkout / ソースからのインストール

On Ubuntu 24.04 or Debian 12 install `cmake g++ libopencv-dev` with APT.
On macOS run `brew install cmake opencv`. Use a private prefix to keep the
installation separate from system packages. Set `CMAKE_PREFIX_PATH` to that
prefix for C++ applications. To uninstall, remove only the dedicated prefix.

Ubuntu 24.04 または Debian 12 では `sudo apt install cmake g++ libopencv-dev`、
macOS では `brew install cmake opencv` を実行します。次の例では専用ディレクトリに
インストールします。C++ アプリケーションのビルド時は、そのパスを
`CMAKE_PREFIX_PATH` に指定します。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$HOME/.local/opencia"
export PATH="$HOME/.local/opencia/bin:$PATH"
opencia_cli detect samples/red_markers.jpg --config config/red_ellipses.yaml
```

On Windows x64, install Visual Studio with C++ tools and CMake. Extract the
official OpenCV Windows package. Adjust the OpenCV directory and add the
matching x64 DLL directory to PATH before testing.

Windows x64 では Visual Studio の C++ ツールと CMake を用意します。OpenCV を展開して、
対応する x64 DLL のディレクトリを PATH に追加します。

```powershell
cmake -S . -B build -A x64 -DOpenCV_DIR=C:/opencv/build
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$HOME/opencia"
& "$HOME/opencia/bin/opencia_cli.exe" version
```

## Distribution checks / 配布物の検証

Use Python 3.11+, Git, Docker and Syft. Run on the commit being reviewed.
The Docker script builds from tracked files, runs CTest, installs the package
and compiles a separate CMake consumer. Keep Debian and Ubuntu packages in
separate repositories, even when their CPU architectures match.

対象コミットで以下を実行します。Docker 内でビルド、テスト、インストール、外部プロジェクト
からの利用を確認します。同じ CPU 向けでも、Ubuntu と Debian のパッケージは分けてください。

```sh
packaging/docker-check.sh linux/amd64 ubuntu:24.04
packaging/docker-check.sh linux/arm64 ubuntu:24.04
packaging/docker-check.sh linux/arm64 debian:bookworm
python3 packaging/check.py
python3 packaging/test_privacy.py
python3 packaging/preflight.py out/noble out/ubuntu-24.04-*/opencia_*.deb
python3 packaging/preflight.py out/bookworm out/debian-bookworm-*/opencia_*.deb
(cd out/noble && shasum -a 256 -c SHA256SUMS)
```

Preflight checks ZIP and wheel contents for common home directory paths
and macOS per-user temporary paths. A wheel linked to OpenCV in a temporary
directory can stop working when that directory is removed.
Build in a neutral directory such as /build, including dependencies like OpenCV.
Inspect other package formats separately.

ZIP と wheel にホームディレクトリや macOS のユーザー別一時ディレクトリへのパスが残っていると検査で停止します。
OpenCV などの依存ライブラリも /build などの個人名を含まない場所でビルドしてください。
ほかの形式は別途確認してください。

Use a new output directory each time. Pass a reviewed Windows ZIP as another
input for the WinGet manifest. The script records the commit, stages the source
archive, generates a formula and CycloneDX inventories, and computes SHA-256
checksums. It does not sign, upload or register anything. Syft may miss native
libraries. Review DLLs and associated licenses manually. Rebuild from the
final commit and verify the exact bytes before publishing.

出力先には新しいディレクトリを指定します。Windows ZIP を加えると WinGet 用の定義も作成します。
SBOM に検出されないネイティブライブラリは別途確認してください。署名や公開、登録は行いません。
マージ後のコミットから再ビルドし、配布するファイルのハッシュを再確認してください。

## Published packages / 公開済みパッケージ

[Installation and prerequisites](../README.md#install-the-cli) · [インストール方法と前提条件](../README.ja.md#cli-のインストール)

| Channel | Install | Remove |
| --- | --- | --- |
| APT (configured source) | `sudo apt install opencia` | `sudo apt remove opencia` |
| Homebrew | `brew install karura-project/tap/opencia` | `brew uninstall opencia` |
| WinGet | `winget install --exact --id KARURA.OpenCIA --source winget` | `winget uninstall --exact --id KARURA.OpenCIA` |
| Cargo | `cargo install --locked --git https://github.com/KARURA-project/OpenCIA.git --tag v1.0.0 opencia-cli` | `cargo uninstall opencia-cli` |
| uv | `uv tool install https://github.com/KARURA-project/OpenCIA/releases/download/v1.0.0/opencia_cli-1.0.0.tar.gz` | `uv tool uninstall opencia-cli` |

Run `opencia_cli version` after installation. Install only one CLI on PATH at a time.
複数の方法で同じ名前の CLI をインストールした場合は、PATH の優先順位を確認してください。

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

## Release automation / 配布物の自動生成

The **Release packages** workflow runs on version tags, manual dispatch and
packaging pull requests. Download the `release-assets` artifact from the run
for the release tag and run `sha256sum -c SHA256SUMS` after extraction.
It builds and tests Ubuntu 24.04 AMD64 and ARM64 packages and a Windows x64
portable ZIP. It also prepares the source archives, Cargo crate, Python sdist,
Homebrew Formula, WinGet bundle and manifests, checksums and CycloneDX files.
The WinGet bundle includes a launcher that resolves symbolic links before
starting the CLI beside its DLL. Only use that bundle for WinGet.

The workflow has read-only repository access. Review the contents and notices,
validate the WinGet manifest against the published URL, and sign APT metadata
outside CI. No registry credentials or APT private keys are required by the job.

**Release packages** はバージョンタグの作成時、手動実行時、配布関連の PR で動きます。
リリースタグの実行結果から `release-assets` を取得し、展開後に
`sha256sum -c SHA256SUMS` で検証してください。Ubuntu 24.04 の AMD64・ARM64 用 deb、
Windows x64 用 ZIP、ソース、crate、sdist、Formula、WinGet 用 ZIP とマニフェスト、
ハッシュと部品表を生成します。WinGet にはリンクを解決する専用ランチャー付き ZIP を使います。
公開前に内容と権利表示を確認し、配布 URL で WinGet を検証してください。
APT 署名は CI の外で行います。ワークフローに公開権限や秘密鍵は不要です。

## Updating distribution channels / 配布先の更新

Attach all files before publishing a stable release. **Prepare channel updates**
checks the files against `SHA256SUMS` and saves an unsigned `channel-updates`
artifact for review. To retry, run the workflow on the release tag.

安定版の公開前にすべての配布ファイルを添付してください。公開時に **Prepare channel updates**
が SHA-256 を照合し、確認用の未署名ファイルを `channel-updates` にまとめます。
再実行する場合は、対象のタグを選んでください。

Use the reviewed release checkout, Python 3.10+, authenticated GitHub CLI and
`dpkg-deb` or Docker. Use a new directory each time. Review the preview before
running the second command. Submission requires GnuPG, the local APT signing
key, write access to both KARURA distribution repositories and a personal
fork of `microsoft/winget-pkgs`.

対象のリリースのコード、Python 3.10 以降、認証済みの GitHub CLI、
`dpkg-deb` または Docker を用意します。毎回新しい出力先を指定し、
1 行目の結果を確認してから 2 行目を実行してください。2 行目には GnuPG、手元の APT 署名鍵、
KARURA の両配布リポジトリへの書き込み権限、個人アカウントの
`microsoft/winget-pkgs` フォークが必要です。

```sh
python3 packaging/update_channels.py out/preview
GNUPGHOME="$HOME/.local/share/opencia-apt-signing" python3 packaging/update_channels.py out/submission --submit
```

`--submit` verifies a fresh download, signs the APT index locally and opens
separate PRs for Homebrew, APT and WinGet. Each repository handles its own
review and merge. Keep the signing key off GitHub. Cargo and uv use the Git tag
and source archive directly. Update version examples in both READMEs and this
guide with each release. Run **Published packages** after the catalogs update.
It also runs every Monday at 03:23 UTC.

`--submit` は配布物を再取得して検証し、手元で APT の索引に署名してから、
Homebrew、APT、WinGet にそれぞれ更新 PR を作成します。マージは各配布先で行います。
署名鍵は GitHub にアップロードしないでください。Cargo と uv は Git タグとソース配布物を
直接使います。リリースごとに日英の README とこの文書のバージョン例を更新してください。
配布先への反映後に **Published packages** を実行すると、インストールと画像検出を確認できます。
毎週月曜の日本時間 12 時 23 分にも実行されます。
