# Python API / Python からの検出

Install from the checkout with Python 3.9+, CMake 3.18+, C++17 and shared
OpenCV 4.6+ development files. Set `OpenCV_DIR` if CMake cannot locate them.
Use the following commands from the repository root. The root `uv tool install .`
installs the CLI separately.

Python 3.9 以降と OpenCV の開発用ファイルを用意し、リポジトリ直下で実行します。
Python 版は CLI とは別のパッケージです。システムの OpenCV を使用します。

```sh
uv venv
uv pip install ./bindings/python
uv run --no-project python bindings/python/test_api.py
```

```python
import opencia

detector = opencia.Detector("config/red_ellipses.yaml")
for obj in detector.detect_file("samples/red_markers.jpg"):
    print(obj.shape, obj.score, obj.centroid)
```

Pass UTF-8 path strings. Use `Detector()` for default parameters. The returned
list contains accepted detections in rank order. The centroid is an (x, y)
tuple in original pixels. An empty list means no match. Invalid configuration
raises ValueError and a file detection failure raises RuntimeError.
Build wheels on each target with `uv build --wheel bindings/python`.
To rebuild from a standalone source distribution, install the openCIA CMake
package first. The wheel needs a compatible local OpenCV runtime.

引数には UTF-8 のパス文字列を渡してください。引数なしの `Detector()` で既定設定を使えます。
重心は元画像の画素座標です。検出対象がない場合は空のリストを返し、設定ファイルの誤りや
画像の読み込み失敗は例外で通知します。
