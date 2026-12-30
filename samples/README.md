# Sample pictures / サンプル画像

Try openCIA without a camera using these synthetic images. They include uneven
lighting, shadows, background texture, blur and JPEG artifacts.
Run `build/opencia_make_samples samples` to regenerate them. CTest checks
the detection counts in [these cases](../test/check_samples.cmake).
Scores and altitude estimates below are examples.

カメラがなくても試せるよう、照明のむらや影、背景の質感、ぼけ、JPEG 圧縮の影響を再現した
合成画像を用意しました。`build/opencia_make_samples samples` で再生成できます。
CTest では[テスト対象の画像](../test/check_samples.cmake)の検出数を確認します。
表のスコアと推定高度は実行例です。

| Picture / 画像 | Try / 実行例 | Result / 結果 |
| --- | --- | --- |
| `red_markers.jpg` | `opencia_cli detect samples/red_markers.jpg --config config/red_ellipses.yaml --rejected` | 4 red markers (97-98 %); the red box is rejected (80 %), the small red flowers are noise. 赤いマーカー 4 個（97〜98 %）。赤い箱は不採用（80 %）、小さな赤い花はノイズ扱い。 |
| `orange_cone.jpg` | `opencia_cli detect samples/orange_cone.jpg --config config/orange_cone.yaml --max-results 3 --rejected` | 2 cones (92 %, 84 %), each found whole despite the white bands; the orange ball is rejected. コーン 2 本（92 %、84 %）。白い帯があっても 1 本として検出。オレンジのボールは不採用。 |
| `shapes.jpg` | `opencia_cli detect samples/shapes.jpg --shape triangle --color blue` | One of each shape for trying every `--shape`: e.g. triangle 96 %, hexagon (`--shape polygon --vertices 6 --color green`) 99 %. 各形が 1 つずつあり、すべての `--shape` を試せます。例: 三角形 96 %、六角形 99 %。 |
| `arrow_reference.png`, `arrow_scene.jpg` | `example_custom_shape samples/arrow_reference.png samples/arrow_scene.jpg` | The arrow is found rotated and smaller (99 %). 回転・縮小した矢印を検出（99 %）。 |
| `markers_from_above.jpg` | `example_marker_altitude samples/markers_from_above.jpg` | Altitude 2.999 m (rendered at 3.0 m, 90 degree field of view, 0.85 m square). 高度 2.999 m（3.0 m・水平画角 90 度・一辺 0.85 m の正方形を想定して生成）。 |

Use the sample settings as a starting point. Check them with images from your
camera under the lighting conditions you expect in the field.

サンプルの設定をもとに、実際に使うカメラで現場の照明条件に近い画像を撮影し、検出結果を確認してください。
