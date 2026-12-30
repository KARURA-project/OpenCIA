# openCIA ガイド

[English](guide.md) · [README に戻る](../README.ja.md)

このガイドでは、openCIA が何を根拠に「見つけた」と判断するのか、各パラメータが何をするのか、
そして検出できた・できなかった理由をどう調べるのかを説明します。インストールと最初の実行は
README を見てください。

- [検出の仕組み](#検出の仕組み)
- [形とスコア](#形とスコア)
- [パラメータの選び方](#パラメータの選び方)
- [パラメータ一覧](#パラメータ一覧)
- [ログとデバッグ画像](#ログとデバッグ画像)
- [速度](#速度)
- [カメラの幾何計算](#カメラの幾何計算)
- [わかっている限界](#わかっている限界)
- [各プラットフォームでのビルド](#各プラットフォームでのビルド)
- [旧 openCIA からの移行](#旧-opencia-からの移行)

## 検出の仕組み

どの画像も、次の 8 つの段階を順に通ります（図は英語版にあります）。

1. 縮小（任意）: `processing_scale` が 1 より小さいとき、面積平均で画像を縮めます。JPEG は 1/2・
   1/4・1/8 のサイズで直接デコードするので、デコード時間の大半を省けます。
2. HSV マスク: 色相・彩度・明度が、設定したいずれかの範囲に入る画素を前景とします。
3. オープン / クローズ（任意）: モルフォロジーのオープンで小さな点を消し、クローズで細いすき間を
   つなぎます。
4. ブロブ: つながった前景の画素（8 近傍）を 1 つのブロブとします。1 回の走査で、各ブロブの画素数、
   外接矩形、重心がわかります。
5. 面積フィルタ: `min_area_px` より小さいブロブはノイズとして捨てます。残りのうち大きい順に
   `max_candidates` 個だけを、次の形の判定に回します。
6. 形の判定: ブロブの外接矩形の中だけで外側の輪郭をたどり、穴を埋めてシルエットにし、形のモデルを
   あてはめて採点します（次の節）。不合格のブロブには理由（`reject_reason`）が付きます。
7. 大きなブロブ: 形の判定に落ちても、`large_area_px` 以上の画素があるブロブは `kLargeBlob` として
   報告します。カメラのすぐ前にある目標はたいてい画像の端で切れてしまいますが、そこにあること自体は
   知りたいからです。
8. 順位付け: 大きなブロブを先頭に、残りはスコア順（または面積順）に並べます。YOLO と同じように、
   より上位の検出の枠にほとんど収まってしまう検出は重複（`duplicate`）として外します。上位
   `max_results` 個を返し、残りには `ranked_out` が付きます。

結果の位置・枠・面積は、`processing_scale` がいくつであっても、常に元画像の画素単位です。

## 形とスコア

幾何的な形のスコアは、ブロブのシルエットと、あてはめたモデルを画素に描いたものとの IoU（共通部分
÷ 和集合）です。1.0 なら完全に一致し、0 なら重なりがありません。シルエットは穴を埋めてあるので、
物体の中のハイライトや印刷された文字、縞模様はスコアを下げません。また、輪郭は端の画素の中心を
通るため、そのままだとモデルが半画素小さくなり、形が完璧でも小さい物体ほどスコアが下がります。
これを避けるため、モデルを半画素だけ外へ広げてから比べています。

| 形（`type`） | モデル | そのほかの条件 | `min_score` の既定値 |
| --- | --- | --- | --- |
| `any` | なし（色だけ） | 縦横比 | 0 |
| `circle` | 最小二乗楕円と同じ中心・同じ面積の円 | 縦横比 1.5 以下 | 0.88 |
| `ellipse` | 最小二乗楕円（`cv::fitEllipse`） | 縦横比 3 以下 | 0.88 |
| `triangle` | 最小の外接三角形 | どの角も 10〜160 度 | 0.80 |
| `rectangle` | 最小の回転矩形 | 縦横比（正方形なら 1〜1.2 に設定） | 0.85 |
| `polygon` | 頂点が `polygon_vertices` 個の凸多角形 | どの角も 20〜170 度。頂点が 1 つ少ない多角形より 0.03 以上よく合うこと | 0.85 |
| `color_cone` | 頂点が上を向いた最小の外接三角形 | 角は 10〜92 度、底辺の傾きは 25 度以内 | 0.75 |
| `template` | なし（Hu モーメントを見本と比較） | 縦横比 | 0.80 |

これらの値にした理由は次のとおりです。

- 正方形と円の IoU は、円をどう選んでも最大 0.838 です。長方形と楕円でも同じ値になります。一方、
  直径 20 画素以上のきれいな円は 0.95 を超えます。しきい値 0.88 は、その間に置いています。
- `polygon` では、まず凸包を単純化して頂点を選びます。ただ、その点は実物の角の丸まった先端に
  乗っていて、角を切り落としてしまいます。そこで各頂点を、両側の辺にあてはめた直線どうしの交点へ
  移します。また「頂点が 1 つ少ない多角形より明らかによく合うこと」という条件がないと、頂点を増やす
  ほど必ずよく合うので、先の丸い三角形が四角形として合格してしまいます。
- `color_cone` は、白い反射帯で分断された三角コーンのオレンジの帯をつなぎ合わせます
  （`merge_stacked_blobs`）。2 つの帯が横方向に重なり、下の帯が上の帯より狭くなく、すき間が短い方の
  帯の高さの `max_stack_gap` 倍以下なら、同じコーンとみなします。どの条件も比で決めているので、
  コーンが近くても遠くても働きます。固定サイズのクローズ処理ではこうはいきません。
- `template` のスコアは `1 / (1 + d)` です。`d` は `cv::matchShapes` の I1 距離です。同じ形を回転・
  拡大縮小したものは 0.9〜0.99 程度になります。ただし Hu モーメントの識別力は高くありません。
  `samples/arrow_scene.jpg` では、青い長方形も矢印の見本に対して 0.87 になります。同じ色の別の形が
  近くにあるときは、`min_score` を上げてください。
- 縦横比は、ブロブを囲む最小の回転矩形の長辺を短辺で割った値です。

## パラメータの選び方

まず `ShapeParams::defaults_for(形)`（コマンドラインなら `--shape`）で目的の形の既定値から始め、
次の点を順に決めていきます。

目標は写真の中で何色に写っているか。`opencia_cli pick` を使い、目標の明るい所と影の所をクリック
します。ピッカーは、クリックした点をすべて含む最小の範囲に、色相で 5、彩度と明度で 30 の余裕を
足して提案します。色相は円になっているので、`h_min: 170, h_max: 8` のような範囲は 0 をまたぎます。
赤を選ぶにはこれが必要です。画面がない環境では、`example_hsv_from_region` で指定した点から同じ
ことができます。

目標はどのくらいの大きさか。`min_area_px` を、検出したい最小の大きさより小さく設定します（元画像の
画素数で指定します）。目標が 40 画素程度より大きいなら、`processing_scale` を 0.5 にすると、処理する画素数が約 4 分の 1 に減ります。処理時間は実機で測定してください。

形の判定はどのくらい厳しくするか。`opencia_cli tune` を実行してブロブをクリックします。本物の目標が
わずかに届かないなら `min_score` を下げ、違う物が通ってしまうなら上げます。0.02 程度ずつ変えるのが
目安です。

目標が画面いっぱいに写ることはあるか。あるなら、`large_area_px` を画像の面積の 1/10 程度に設定して
おくと、カメラに近づいて端が切れた目標も報告されます。

目標はいくつあるか。`max_results` に設定します。同じマーカーが複数あるときは、`rank_by: area` に
するとフレームごとの順番が安定します。

決めた値は `--out` か `save_params()` で保存し、ロボットでは `load_params()` で読み込みます。

## パラメータ一覧

パラメータファイルは YAML・JSON・XML のどれでも書けます。書かなかったキーは既定値のままです。
`shape` の節では、`type` に応じた既定値が使われます。[`config/`](../config/) にコメント付きの例が
あります。

| キー | 既定値 | 意味 |
| --- | --- | --- |
| `processing_scale` | 1.0 | この倍率で解析します（0 < 倍率 <= 1）。 |
| `min_area_px` | 50 | これより小さいブロブはノイズとして無視します。 |
| `large_area_px` | 0（無効） | 形の判定に落ちても、この大きさ以上なら報告します。 |
| `max_candidates` | 10 | 大きい順にこの数だけ形を判定します。 |
| `max_results` | 1 | 返す検出の数です。 |
| `rank_by` | `score` | 結果の並べ方。`score` か `area` です。 |
| `max_box_overlap` | 0.5 | 重複の除去。より上位の検出の枠に入ってよい割合です（1 で無効）。 |
| `color.ranges` | 赤 | `{h_min, h_max, s_min, s_max, v_min, v_max}` か `{preset: orange}` のリスト。どれか 1 つに入れば前景です。 |
| `color.open_kernel_px` | 0 | 小さな点を消すオープン処理の大きさです。 |
| `color.close_kernel_px` | 0 | すき間をつなぐクローズ処理の大きさです。 |
| `shape.type` | `ellipse` | `any`、`circle`、`ellipse`、`triangle`、`rectangle`、`polygon`、`color_cone`、`template` のどれか。 |
| `shape.min_score` | 0.88 | 採用する最低のスコアです。 |
| `shape.min_aspect_ratio`、`max_aspect_ratio` | 1、3 | 許す細長さの範囲です。 |
| `shape.min_angle_deg`、`max_angle_deg` | 10、170 | 許す角の大きさ（三角形・多角形・コーン）です。 |
| `shape.max_tilt_deg` | 25 | コーンのみ。底辺の傾きの上限です。 |
| `shape.merge_stacked_blobs` | 1 | `true` / `false` または 1 / 0。コーンのみ。白い帯で分かれた部分をつなぎます。 |
| `shape.max_stack_gap` | 1.0 | コーンのみ。帯どうしのすき間の上限（短い方の帯の高さに対する比）です。 |
| `shape.polygon_vertices` | 6 | 多角形のみ。頂点の数です。 |
| `shape.template_hu_moments` | 空 | テンプレートのみ。`opencia_cli hu` で得た 7 つの値です。 |
| `shape.hu_method` | `i1` | テンプレートのみ。`cv::matchShapes` と同じ `i1`・`i2`・`i3` です。 |
| `debug.log_level` | `warn` | 次の節を見てください。 |
| `debug.output_dir` | 空 | デバッグ画像の保存先。なければ作ります。空なら入力ファイルと同じフォルダです。 |

HSV の値は OpenCV の 8 ビットの尺度で、色相は 0〜179（度を 2 で割った値）、彩度と明度は 0〜255 です。
面積とカーネルの大きさは元画像の画素単位です。色のプリセットは `red`、`orange`、`yellow`、`green`、
`blue`、`white` ですが、あくまで出発点として使ってください。

## ログとデバッグ画像

表示する内容と保存するデバッグ画像は、`debug.log_level` という 1 つの設定でまとめて決めます。

| レベル | 表示する内容 | 保存する画像 |
| --- | --- | --- |
| `off`、`error`、`warn` | エラーと警告 | なし |
| `info` | 1 画像につき 1 行の要約 | なし |
| `debug` | 全候補のスコアと不採用の理由、段階ごとの処理時間 | 注釈付き画像 `<名前>_opencia.jpg` |
| `trace` | さらに solidity、circularity、Hu モーメント | さらに `<名前>_mask.png` と、候補ごとの `<名前>_cand<番号>_<理由>.png` |

`debug` では毎フレーム JPEG を書き出すので、機体では `warn` のままにしておいてください。

メッセージは標準エラー出力に出ます。ROS 2 のノードの中では、次のようにノードのロガーへ渡せます。

```cpp
opencia::set_log_sink([logger = node->get_logger()](opencia::LogLevel level,
                                                    const std::string& text) {
    if (level <= opencia::LogLevel::kWarn) {
        RCLCPP_WARN(logger, "%s", text.c_str());
    } else {
        RCLCPP_INFO(logger, "%s", text.c_str());
    }
});
```

結果を自分で描くときは `opencia::annotate(image, result)` を使います。`#1 ellipse 97.9% (330, 540)`
のような枠とラベルを描いたコピーを返し、縮小した画像にも描けます。ラベルは互いに重ならない位置に
置き、場所が足りないときは不採用の候補のラベルを省きます。

## 速度

旧 openCIA（`openCIA::DetectObject`）と現在の版を、同じ JPEG ファイルと同じ課題（赤い点 300 個と
赤い箱の中から、赤い楕円を最大 4 個探す）で比べました。x86-64 のマシン 1 台（4 コア）で 15 回ずつ
実行した中央値で、ファイルのデコード時間を含みます。

| 画像 | 旧版・既定（デバッグ画像を保存） | 旧版・デバッグ画像なし | 現在・倍率 1.0 | 現在・倍率 0.5 | 現在・倍率 0.25 |
| --- | --- | --- | --- | --- | --- |
| 2304 x 1296 | 74.2 ms | 54.0 ms | 30.5 ms | 13.4 ms | 9.0 ms |
| 4608 x 2592 | 290.0 ms | 216.8 ms | 122.1 ms | 49.8 ms | 33.6 ms |

どの条件でも、同じ 4 個の楕円を検出しました。倍率 1.0 で速くなったのは、画像全体ではなく各ブロブの
枠の中だけで処理するようにしたことと、既定では画像を書き出さなくなったためです。自分の機材では
`opencia_cli bench` で測ってください。Raspberry Pi Zero 2 W ではまだ測っていません。

さらに速くするには:

- 目標が大きいときは `processing_scale` を下げます。JPEG を縮小サイズでデコードできるので、
  小さなボードではこれがいちばん効きます。
- `Detector` はカメラごとに 1 つ作り、使い続けます。
- 目標と同じ色のブロブが多い場面では、`max_candidates` を小さくします。

## カメラの幾何計算

`opencia/geometry.hpp` は、画素の位置を角度や距離に変換します。`CameraModel` は、普通のレンズ
（ピンホール、`r = f tan θ`）と魚眼レンズ（等距離射影、`r = f θ`）に対応しています。歪みの補正は
含みません。

| 関数 | 用途 |
| --- | --- |
| `CameraModel::from_field_of_view(size, fov, projection)` | 水平画角からカメラモデルを作る |
| `camera.horizontal_angle(pixel)` | 目標への方位（右が正） |
| `camera.vertical_angle(pixel)` | 目標の仰角（上が正） |
| `estimate_range_from_width(width_px, real_width, camera)` | 幅のわかっている物体までの距離 |
| `estimate_altitude_from_markers(markers, side, camera)` | 辺の長さがそろった多角形の頂点に置いたマーカーから、真下を向いたカメラの高度を求める |

高度の推定では、マーカーを中心のまわりの角度順に並べ、辺ごとに高度を計算して、その中央値を返します。
マーカーが 1 つずれていても結果は大きく崩れません。`example_marker_altitude` は、3.0 m の高さを想定
して作った画像で 2.999 m と推定します。

## わかっている限界

実写の写真とサンプル画像で確認したものです。

- 小さな物体はスコアが下がります。差し渡し 10 画素のブロブでは、輪郭の 1 画素が面積の大きな割合を
  占めるためです。トランプの 10 x 14 画素のダイヤは 0.74〜0.80 で、4 倍の大きさにすると 0.92〜0.94
  でした。`min_score` を下げるか、高い解像度で解析してください。
- 濃い影までは色で追えません。オレンジの影になった側はくすんだ茶灰色なので、照らされた部分だけが
  ブロブになります。HSV の範囲は、本番と同じ光で撮った写真で決めてください。
- よく似た形の区別は苦手です。正八角形は円として 0.96 になります。区別が必要なら、頂点 8 個の
  `polygon` を使ってください。Hu モーメントのテンプレートも識別力はそこそこです
  （[形とスコア](#形とスコア)を参照）。
- グレースケールの画像には色がないので、どの色相でもよく彩度が低い範囲（黒・灰・白の物体）でしか
  見つかりません。

## 各プラットフォームでのビルド

| 環境 | OpenCV | 補足 |
| --- | --- | --- |
| Ubuntu 24.04、Raspberry Pi OS Bookworm | `sudo apt install libopencv-dev`（4.6.0） | Pi Zero 2 W（512 MB）では `-j2` でビルドしてください。 |
| macOS | `brew install opencv` | |
| Windows | vcpkg の `opencv4`、または公式リリースと `-DOpenCV_DIR=C:/opencv/build` | `cmake --build build --config Release` の後、`ctest --test-dir build -C Release` でテストします。 |
| ソースからビルドした OpenCV 5.x | `-DOpenCV_DIR=<prefix>/lib/cmake/opencv5` | OpenCV 5 では形の関数が新しい `geometry` モジュールに移りましたが、openCIA が自動でリンクします。 |

CMake のオプション:

| オプション | 既定値 | 意味 |
| --- | --- | --- |
| `OPENCIA_BUILD_TOOLS` | 単独ビルドのとき有効 | `opencia_cli` とサンプル画像の生成プログラム |
| `OPENCIA_BUILD_EXAMPLES` | 単独ビルドのとき有効 | `examples/` のプログラム |
| `OPENCIA_BUILD_TESTS` | 単独ビルドのとき有効 | 単体テストとサンプル画像の確認 |
| `OPENCIA_INSTALL` | 単独ビルドのとき有効 | install のルールと CMake パッケージ |
| `OPENCIA_BUILD_GUI` | 有効 | `opencia::gui`（OpenCV に highgui があるとき） |
| `OPENCIA_WITH_VIDEOIO` | 有効 | `capture_still()` で OpenCV のカメラを使う経路 |

「単独ビルド」とは、`add_subdirectory` 経由ではなく、このリポジトリだけをビルドする場合のことです。
Linux では OpenCV 4.6.0 と 5.0.0 で動作を確認しています。
[CI](../.github/workflows/ci.yml) の対象は Ubuntu、macOS、Windows です。
Windows では実行時に OpenCV の DLL が見つかるよう、対応する `bin` ディレクトリを
`PATH` に追加してください。

## 旧 openCIA からの移行

openCIA 1.0.0 では API を一新しました。移行の際は以下の対応表を参照してください。

| 旧 | 新 |
| --- | --- |
| `openCIA::DetectObject(result, param)` | `opencia::Detector(params).detect_file(path)` |
| `shape_t::QUAD_ELLIPSE` | `Shape::kEllipse` と `max_results = 4`（`config/red_ellipses.yaml`） |
| `COLORCONE`、`RECTANGLE`、`CIRCLE`、`ELSE` | `kColorCone`、`kRectangle`、`kCircle`、`kTemplate`（すべて実装済み） |
| `bigsize_threshold`、`openCIA_object_case_t::BIG` | `large_area_px`、`DetectionKind::kLargeBlob` |
| `size_min`、`num_max`、`max_ar` | `min_area_px`、`max_candidates`、`shape.max_aspect_ratio` |
| `min_accuracy`、`max_accuracy`（面積比） | `shape.min_score`（IoU） |
| `resized_img_width`、`resized_img_hegiht` | `processing_scale`（縦横比は保たれます） |
| `savemask`、`saveresultmask`、`saveeliminatedobject`、`outputdebugcomment` | `debug.log_level` |
| `object_result.x`、`y` | `Detection::offset_px`。画素の位置は `centroid_px` |
| `GetValue` | `mean_brightness(image)` |
| `GetHuMoments` | `compute_hu_moments(mask)` または `opencia_cli hu` |
| `TakePicture` | `capture_still(path)` |
| `PickupHSV` | `run_hsv_picker()`、`opencia_cli pick`、`examples/pick_hsv.cpp` |
| `PickupObjectStatus` | `run_detection_tuner()`、`opencia_cli tune`、`examples/tune_detector.cpp` |
| `CalculateAltitudeFromImage` | `estimate_altitude_from_markers()`、`examples/marker_altitude.cpp` |

スコアは旧版の accuracy とは別物です。旧版の面積比では、IoU なら落ちる形も通っていました（長方形が
楕円として合格するなど）。しきい値は旧版の値を写さず、`min_score` を改めて調整してください。

旧版にあった以下の不具合を修正しました。

- ブロブの番号を 8 ビットの整数に入れていたため、256 番目以降のブロブで番号が一周していました。
  マーカーの上に点が 400 個ある画像では、旧版は何も見つけられませんでした。
- `ELLIPSE` の経路は、物体を 1 個見つけたと報告するのに、`object_results` に何も入れていません
  でした。
- エラー値 -1 を符号なし 8 ビットの変数に入れていました。また `CalculateAltitudeFromImage` は結果を
  入れる変数を値渡しで受け取っていたため、計算結果が失われていました。
- `PickupObjectStatus` は x 座標を y に入れていました。大きな物体を扱う経路の 1 つは、別のブロブの
  統計を読んでいました。
- `GetHuMoments` と `GetSizeAccuracy` は値を返していませんでした。
- `TakePicture` はファイル名を引用符なしでシェルに渡していました。また `M_PI` のせいで Windows では
  ビルドできませんでした。
