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
