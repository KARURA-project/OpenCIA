# Contributing / 開発への参加

For bug reports, include a minimal example and the output of `opencia_cli version`.
Use synthetic images when possible. Report vulnerabilities [privately](SECURITY.md).

不具合の報告には、最小限の再現例と `opencia_cli version` の出力を添えてください。
画像は可能であれば合成画像を使い、脆弱性は[メールで報告](SECURITY.md)してください。

## Build and test / ビルドとテスト

```sh
cmake -S . -B build
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

Format changed C++ files with clang-format 18. Add a regression test for bug
fixes and update both language editions when behavior changes.

変更した C++ ファイルは clang-format 18 で整形してください。不具合の修正には回帰テストを追加し、
動作を変更した場合は日英両方のドキュメントを更新してください。

## Compatibility / 互換性

Starting with 1.0.0, we aim to keep public C++ source and documented CLI options
compatible within each major version. Rebuild applications after upgrading.
Binary compatibility and identical scores across OpenCV versions are not guaranteed.

1.0.0 以降は、同じメジャーバージョン内で公開 C++ API のソース互換性と文書化した CLI オプションの
互換性を保つ方針です。更新後はアプリケーションを再ビルドしてください。バイナリ互換性や
OpenCV のバージョン間でのスコアの一致は保証しません。

## Coverage / カバレッジ

On Linux, install GCC, gcovr 7+ and the usual build dependencies. Run
`test/coverage.sh` from the checkout. Open `build-coverage/index.html` for line
and branch details or use the Cobertura report in `build-coverage/coverage.xml`.
The report covers library sources, public headers and the CLI. It includes
enabled camera and GUI code even when no device or display is available.
`opencia_tools_test` runs that code against the scripted `highgui` and `videoio`
headers in `test/fakes`; the real windows and devices still need a manual check.

Linux で GCC と gcovr 7 以降を用意し、`test/coverage.sh` を実行します。
`build-coverage/index.html` で行と分岐の実行状況を確認できます。
カメラと GUI の有効・無効を揃えて比較してください。通常ビルドの設定には影響しません。
カメラと GUI のコードは、`opencia_tools_test` が `test/fakes` の擬似 `highgui`・`videoio` ヘッダーを使って
実行します。実際のウィンドウとカメラの動作は、別途手動で確認してください。
