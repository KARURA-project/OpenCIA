# openCIA

[English](README.md)

[![CI](https://github.com/KARURA-project/OpenCIA/actions/workflows/ci.yml/badge.svg)](https://github.com/KARURA-project/OpenCIA/actions/workflows/ci.yml)
[![MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
[![Release](https://img.shields.io/github/v/release/KARURA-project/OpenCIA)](https://github.com/KARURA-project/OpenCIA/releases)

openCIA は、色と形を指定して画像から物体を検出する C++ ライブラリです。
赤いマーカーや三角コーン、標識の青い矢印などを検出し、位置と形の一致度を返します。
候補を除外した理由も確認できます。

![2 本の三角コーンを検出し、オレンジのボールは不採用](docs/images/orange_cone_result.jpg)

OpenCV で HSV の範囲に合う画素を抽出し、連結成分ごとに幾何モデルを当てはめます。
学習データは不要です。小型ロボットや CanSat 向けに開発し、Raspberry Pi Zero 2 W でも動作します。

[開発に参加する](CONTRIBUTING.md) · [脆弱性の報告](SECURITY.md) · [変更履歴](CHANGELOG.md)

[ローカルでのパッケージ作成](packaging/README.md) · [依存ライブラリのライセンス](THIRD_PARTY.md)

- C++17、OpenCV 4.6.0 以降（OpenCV 5.x を含む）
- CI で Linux、macOS、Windows を検証します。ROS には依存しませんが、colcon でビルドできます
- 標準で扱える形: 円、楕円、三角形、長方形、頂点数を指定した凸多角形、立った三角コーン。そのほかの
  形は見本画像と比べて探せます。色だけで探すこともできます
- コマンドラインツール、対話型の調整ツール、7 本のサンプルプログラム付き

## 目次

- [CLI のインストール](#cli-のインストール)
- [5 分で試す](#5-分で試す)
- [自分のプロジェクトで使う](#自分のプロジェクトで使う)
- [コマンドラインツール](#コマンドラインツール)
- [サンプルプログラム](#サンプルプログラム)
- [パラメータの決め方](#パラメータの決め方)
- [ドキュメント](#ドキュメント)
- [リポジトリの構成](#リポジトリの構成)
- [ライセンス](#ライセンス)

## CLI のインストール

以下からいずれかの方法を選び、インストール後に新しいターミナルで `opencia_cli version` を実行してください。

### Windows x64

```powershell
winget install --exact --id KARURA.OpenCIA --source winget
```

WinGet を使わない場合は、[リリースページ](https://github.com/KARURA-project/OpenCIA/releases/latest) の `windows-x64.zip` で終わるファイルを展開し、DLL と実行ファイルを同じフォルダに置いてください。

### macOS

```sh
brew install karura-project/tap/opencia
```

### Ubuntu 24.04 (AMD64 / ARM64)

最初に [署名鍵と APT の取得先](https://github.com/KARURA-project/opencia-apt#readme) を登録してください。C++ の開発用ファイルも一緒に入ります。

```sh
sudo apt update
sudo apt install opencia
```

### Cargo / uv (Linux / macOS)

どちらもソースからビルドします。CMake、C++17 対応コンパイラ、OpenCV 4.6 以降の共有ライブラリと開発用ヘッダーを用意し、Cargo（Rust 1.75 以降）か uv（Python 3.9 以降）を選んでください。

```sh
cargo install --locked --git https://github.com/KARURA-project/OpenCIA.git --tag v1.0.0 opencia-cli
```

```sh
uv tool install https://github.com/KARURA-project/OpenCIA/releases/download/v1.0.0/opencia_cli-1.0.0.tar.gz
```

## 5 分で試す

Ubuntu か Raspberry Pi OS の場合:

```bash
sudo apt install cmake g++ libopencv-dev
```

```bash
git clone https://github.com/KARURA-project/OpenCIA.git
```

```bash
cd OpenCIA && cmake -S . -B build && cmake --build build -j4
```

付属のサンプル画像で検出してみます。

```bash
build/opencia_cli detect samples/red_markers.jpg --config config/red_ellipses.yaml --save
```

```text
samples/red_markers.jpg: 1280x720 4 detection(s), 15.6 ms
  #1 ellipse 97.9% (330, 540) box=(268, 500, 124, 80) area=7875 offset=(-310.0, -180.0)
  #2 ellipse 97.5% (960, 560) box=(896, 519, 128, 83) area=8320 offset=(+320.1, -200.1)
  #3 ellipse 97.3% (360, 240) box=(312, 210, 96, 60) area=4574 offset=(-280.0, +120.0)
  #4 ellipse 96.9% (929, 255) box=(884, 226, 92, 58) area=4225 offset=(+289.9, +104.9)
```

各行には、順位、形、スコア、重心、バウンディングボックス、面積、画像中心からのずれが並びます。
x は右、y は上が正です。`--save` を付けると、検出結果を描き込んだ画像を
`samples/red_markers_opencia.jpg` に保存します。

除外した候補も出力と画像に含めるには、`--rejected` を追加してください。
中央の赤い箱は楕円としてのスコアが 80.2% で、しきい値の 88% を下回るため、
灰色で描かれ、`low_score` と表示されます。

![赤いマーカー 4 個と、除外された赤い箱](docs/images/red_markers_result.jpg)

`ctest --test-dir build --output-on-failure` で、ライブラリの動作、CLI の引数処理、
一部の[サンプル画像](samples/README.md)の検出数を確認できます。

## 自分のプロジェクトで使う

### git submodule として使う（おすすめ）

```bash
git submodule add https://github.com/KARURA-project/OpenCIA.git third_party/opencia
```

```cmake
add_subdirectory(third_party/opencia)
target_link_libraries(my_robot PRIVATE opencia::opencia)
```

`add_subdirectory` で取り込んだ場合、openCIA はライブラリだけをビルドします。ツール・テスト・
サンプルはビルドせず、install のルールも作らず、親プロジェクトのコンパイルオプションやビルド
タイプにも手を触れません。親プロジェクトですでに `find_package(OpenCV)` を呼んでいれば、その
OpenCV をそのまま使います。必要なものは、`add_subdirectory` の前に
`set(OPENCIA_BUILD_TOOLS ON)` のようにオプションを設定すればビルドされます。

ターゲットは 2 つあります。

| ターゲット | 中身 | 必要なもの |
| --- | --- | --- |
| `opencia::opencia` | 検出器、描画、ファイル入出力、カメラの幾何計算 | OpenCV の core、imgproc、imgcodecs |
| `opencia::gui` | HSV ピッカー、対話型の調整ツール、結果ビューア | OpenCV の highgui と画面 |

機体に載せるソフトウェアは `opencia::opencia` だけをリンクしてください。`add_subdirectory` の後は、
変数 `OPENCIA_HAVE_GUI` で `opencia::gui` が使えるかどうかを確かめられます。

あなたのプロジェクトを clone する人は、`git clone --recurse-submodules` を使うか、普通に clone した
後で `git submodule update --init` を実行する必要があります。

### ROS 2 のワークスペースで使う

リポジトリには `<build_type>cmake</build_type>` を指定した `package.xml` が入っています。colcon の
ワークスペースの中に置けば（submodule でも普通の clone でも）、`colcon build` がほかのパッケージと
同じようにビルドしてインストールします。ROS のパッケージ側では `<depend>opencia</depend>` を書き、
次のように使います。

```cmake
find_package(opencia REQUIRED)
target_link_libraries(my_node opencia::opencia)
```

openCIA のログを ROS のロガーに流す方法は、ガイドの
[ログとデバッグ画像](docs/guide.ja.md#ログとデバッグ画像)を見てください。

### システムにインストールして使う

```bash
cmake -S . -B build && cmake --build build -j4 && sudo cmake --install build
```

インストール後は、どの CMake プロジェクトからでも `find_package(opencia REQUIRED)` で使えます。

### 最初のプログラム

```cpp
#include <opencia/opencia.hpp>

int main() {
    opencia::DetectorParams params;
    params.color.ranges = {opencia::presets::orange()};
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kColorCone);

    opencia::Detector detector(params);  // 作り直さずに使い回すと、バッファも再利用されます。
    const opencia::DetectionResult result = detector.detect_file("frame.jpg");

    if (const opencia::Detection* cone = result.best()) {
        // 画像中心から右へ何画素ずれているか。そのまま操舵の制御に使えます。
        double error_px = cone->offset_px.x;
    }
}
```

`result.detections` には採用した物体がよい順に、`result.rejected` には不採用の候補が理由
（`reject_reason`）付きで入ります。位置はすべて元画像の画素単位です。

## コマンドラインツール

普段の作業は `opencia_cli` でひととおりできます。オプションの一覧は `opencia_cli --help` で
表示されます。

| コマンド | 内容 |
| --- | --- |
| `detect <画像またはフォルダ>` | 検出して結果を表示します。`--save` で注釈付き画像を保存、`--show` でウィンドウ表示、`--json` で機械が読みやすい形式で出力します。 |
| `pick <画像>` | 目標をクリックして HSV の範囲を求めます。 |
| `tune <画像>` | 色・スコア・面積をトラックバーで変えながら、結果を確かめます。 |
| `hu <画像>` | 最大のブロブの Hu モーメントを表示します（任意の形を探すときに使います）。 |
| `bench <画像>` | 処理の各段階にかかる時間を表示します。 |
| `config <ファイル>` | たたき台になるパラメータファイルを書き出します。 |
| `capture <ファイル>` | 撮影します（Raspberry Pi では rpicam、それ以外では OpenCV）。解像度を指定する場合は、`--width` と `--height` の両方に正の整数を指定してください。 |
| `brightness <画像>` | 平均の明るさを表示します。昼夜の判定などに使えます。 |

ほとんどの設定はコマンドラインでもパラメータファイル（YAML・JSON・XML）でも指定でき、両方に
あればコマンドラインが優先されます。

```bash
build/opencia_cli detect photos/ --shape cone --color orange --scale 0.5 --save
```

## サンプルプログラム

`examples/` には、1 つの仕事だけをする短いプログラムが入っています。公開 API しか使っていない
ので、自分のプロジェクトにコピーして出発点にできます。ビルドすると `build/examples/` にできます。

| プログラム | 内容 |
| --- | --- |
| `detect_image.cpp` | 画像ファイルから検出し、結果を表示して注釈付き画像を保存する |
| `pick_hsv.cpp` | 目標をクリックして HSV の範囲を求める（画面が必要） |
| `hsv_from_region.cpp` | 画面なしで、目標上の 1 点のまわりから HSV の範囲を求める |
| `tune_detector.cpp` | トラックバーでパラメータを調整して保存する（画面が必要） |
| `camera_loop.cpp` | 撮影と検出を繰り返し、目標への方位を計算する |
| `marker_altitude.cpp` | 地面に置いた 4 個のマーカーからカメラの高度を推定する |
| `custom_shape.cpp` | 見本画像を使って任意の形（矢印）を探す |

たとえば次のように実行します。

```bash
build/examples/example_marker_altitude samples/markers_from_above.jpg
```

```text
altitude: 2.999 m (median of 4 edges: 3.001 2.998 3.002 2.996)
```

このサンプル画像はマーカーの 3.0 m 上から撮った想定で作っているので、誤差はおよそ 1 mm です。

## パラメータの決め方

サンプル画像は付属の設定で検出できますが、実際のカメラと照明には、それに合った設定が必要です。
次の順で進めるのがおすすめです。

1. 本番と同じ条件で写真を撮ります。カメラも照明も、目標までの距離も本番に合わせます。
2. `opencia_cli pick photo.jpg --out mine.yaml` で色を決めます。目標の明るい所と影の所の両方を
   クリックしてください。
3. `opencia_cli tune photo.jpg --config mine.yaml --out mine.yaml` を実行し、ブロブをクリックして
   採用・不採用の理由を確かめます。
4. `opencia_cli detect photos/ --config mine.yaml --save --rejected` でフォルダ全体を確認します。

各パラメータの意味とスコアの読み方は、ガイドの
[パラメータの選び方](docs/guide.ja.md#パラメータの選び方)で説明しています。

## ドキュメント

- [docs/guide.ja.md](docs/guide.ja.md): 検出の仕組み、各形とパラメータ、デバッグ、速度、カメラの
  幾何計算、旧 openCIA からの移行
- [samples/README.md](samples/README.md): サンプル画像と、それぞれで得られる結果
- [CHANGELOG.md](CHANGELOG.md): バージョンごとの変更点
- 公開関数の説明は `include/opencia/` のヘッダファイルにあります（英語）

## リポジトリの構成

| パス | 中身 |
| --- | --- |
| `include/opencia/` | 公開ヘッダ。`opencia.hpp` でコア API 全体を読み込めます |
| `src/` | 実装 |
| `tools/` | `opencia_cli` と、サンプル画像を作るプログラム |
| `examples/` | サンプルプログラム |
| `samples/` | サンプル画像 |
| `config/` | パラメータファイルの例 |
| `test/` | 単体テストと、サンプル画像の結果の確認 |
| `docs/` | 英語と日本語のガイド |

## ライセンス

MIT ライセンスです（[LICENSE](LICENSE)）。サンプル画像は `tools/make_samples.cpp` で生成したもので、
同じライセンスで使えます。

リポジトリ直下で `doxygen Doxyfile` を実行すると、[C++ API](docs/api.md) のリファレンスを `build-docs/html/index.html` で閲覧できます。
