# Dependencies and redistribution / 依存関係と再配布

The [MIT license](LICENSE) covers openCIA. Keep its copyright and permission
notice with copies. The MIT license does not replace the licenses of dependencies.

openCIA の複製物には [MIT ライセンス](LICENSE)の著作権表示と許諾文を同梱してください。
依存ライブラリにはそれぞれのライセンスが適用されます。

- [OpenCV](https://opencv.org/license/) 4.6 and later uses the
  [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).
  The standard Linux, Homebrew, Cargo and uv recipes use a separately installed
  shared OpenCV. Its codecs and other dependencies vary by build.
- The Windows ZIP includes the OpenCV runtime. Include its license, applicable
  NOTICE and third-party notices, check redistribution terms for the exact DLL,
  and identify any changes. A file check cannot verify the rights to a binary.
- The sample generator in [tools/make_samples.cpp](tools/make_samples.cpp)
  draws synthetic scenes. The annotated examples in docs/images show detection
  results on those scenes. No YOLO weights or runtime are required.

通常の Linux、Homebrew、Cargo、uv の手順では、別途インストールした OpenCV の共有ライブラリを使います。
Windows の ZIP には OpenCV の DLL を含めるため、使用したビルドのコーデックなども含めて再配布条件を確認し、
ライセンス、該当する NOTICE、第三者の権利表示を同梱してください。変更した場合はその旨も明記してください。
サンプルはプログラムで生成した合成画像で、YOLO の学習済みモデルは不要です。
